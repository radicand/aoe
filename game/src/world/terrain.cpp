#include "terrain.hpp"

#include <algorithm>
#include <cassert>

#include <tracy/Tracy.hpp>
#include <minmax.hpp>

#include "../game.hpp"

namespace aoe {

Terrain::Terrain() : tiles(), hmap(), obstructed(false), farms(false), resources(false), w(0), h(0), seed(0), players(0), wrap(false), type(TerrainType::normal) {}

void Terrain::resize(unsigned width, unsigned height, unsigned seed, unsigned players, bool wrap, TerrainType type) {
	ZoneScoped;

	this->w = width;
	this->h = height;
	this->seed = seed;
	this->players = players;
	this->wrap = wrap;
	this->type = type;

	size_t count = (size_t)w * h;

	tiles.resize(count, 0);
	hmap.resize(count, 0);
	obstructed.assign(count, false);
	farms.assign(count, false);
	resources.assign(count, false);
}

tile_t Terrain::tile_at(unsigned x, unsigned y) {
	return tiles.at(y * w + x);
}

uint8_t Terrain::h_at(unsigned x, unsigned y) const {
	x = std::clamp(x, 0u, w - 1);
	y = std::clamp(y, 0u, h - 1);
	return hmap.at(y * w + x);
}

static void building_bounds(EntityType t, int x, int y, int &x0, int &y0, int &x1, int &y1) {
	int span = std::max(1, (int)entity_info.at((unsigned)t).size);
	x0 = x - span / 2;
	y0 = y - span / 2;
	x1 = x0 + span;
	y1 = y0 + span;
}

static bool land_tile(TileType type) {
	return type == TileType::grass || type == TileType::desert || type == TileType::grass_desert;
}

void Terrain::add_building(EntityType t, unsigned x, unsigned y) {
	assert(is_building(t));

	int x0, y0, x1, y1;
	building_bounds(t, (int)x, (int)y, x0, y0, x1, y1);
	auto &grid = (t == EntityType::farm) ? farms : obstructed;

	for (int yy = y0; yy < y1; ++yy) {
		for (int xx = x0; xx < x1; ++xx) {
			if (xx < 0 || yy < 0 || (unsigned)xx >= w || (unsigned)yy >= h)
				continue;
			grid.at((size_t)yy * w + (unsigned)xx) = true;
		}
	}
}

void Terrain::remove_building(EntityType t, unsigned x, unsigned y) {
	assert(is_building(t));

	int x0, y0, x1, y1;
	building_bounds(t, (int)x, (int)y, x0, y0, x1, y1);
	auto &grid = (t == EntityType::farm) ? farms : obstructed;

	for (int yy = y0; yy < y1; ++yy) {
		for (int xx = x0; xx < x1; ++xx) {
			if (xx < 0 || yy < 0 || (unsigned)xx >= w || (unsigned)yy >= h)
				continue;
			grid.at((size_t)yy * w + (unsigned)xx) = false;
		}
	}
}

bool Terrain::occupied(unsigned x, unsigned y) const {
	if (x >= w || y >= h)
		return true;
	return obstructed.at((size_t)y * w + x);
}

bool Terrain::farm_at(unsigned x, unsigned y) const {
	if (x >= w || y >= h)
		return false;
	return farms.at((size_t)y * w + x);
}

void Terrain::add_resource(unsigned x, unsigned y) {
	if (x < w && y < h)
		resources.at((size_t)y * w + x) = true;
}

void Terrain::remove_resource(unsigned x, unsigned y) {
	if (x < w && y < h)
		resources.at((size_t)y * w + x) = false;
}

bool Terrain::resource_at(unsigned x, unsigned y) const {
	if (x >= w || y >= h)
		return true;
	return resources.at((size_t)y * w + x);
}

bool Terrain::terrain_allows_building(EntityType t, int x, int y) const {
	if (!is_placeable(t) && t != EntityType::town_center)
		return false;

	int x0, y0, x1, y1;
	building_bounds(t, x, y, x0, y0, x1, y1);

	if (x0 < 0 || y0 < 0 || x1 > (int)w || y1 > (int)h)
		return false;

	bool water = false, land = false;
	uint8_t height = h_at((unsigned)std::clamp(x, 0, (int)w - 1), (unsigned)std::clamp(y, 0, (int)h - 1));

	for (int yy = y0; yy < y1; ++yy) {
		for (int xx = x0; xx < x1; ++xx) {
			TileType type = tile_type(tiles.at((size_t)yy * w + (unsigned)xx));
			if (is_water(type) || type == TileType::water_desert)
				water = true;
			else if (land_tile(type))
				land = true;
			else
				return false;

			if (h_at((unsigned)xx, (unsigned)yy) != height)
				return false;
		}
	}

	if (t == EntityType::dock) {
		// original: only water and beach, the center is water and at least one tile next to it is beach
		auto beach = [&](int xx, int yy) {
			return xx >= 0 && yy >= 0 && (unsigned)xx < w && (unsigned)yy < h
				&& tile_type(tiles.at((size_t)yy * w + (unsigned)xx)) == TileType::water_desert;
		};
		return !land && is_water(tile_type(tiles.at((size_t)y * w + (unsigned)x)))
			&& (beach(x - 1, y) || beach(x + 1, y) || beach(x, y - 1) || beach(x, y + 1));
	}

	return land && !water;
}

bool Terrain::can_place_building(EntityType t, int x, int y) const {
	if (!terrain_allows_building(t, x, y))
		return false;

	int x0, y0, x1, y1;
	building_bounds(t, x, y, x0, y0, x1, y1);

	for (int yy = y0; yy < y1; ++yy)
		for (int xx = x0; xx < x1; ++xx)
			if (occupied((unsigned)xx, (unsigned)yy) || farm_at((unsigned)xx, (unsigned)yy) || resource_at((unsigned)xx, (unsigned)yy))
				return false;

	return true;
}

void Terrain::fetch(std::vector<uint16_t> &tt, std::vector<uint8_t> &hm, unsigned x0, unsigned y0, unsigned &w, unsigned &h) {
	tt.clear();
	hm.clear();

	assert(x0 < this->w && y0 < this->h);

	unsigned x1 = std::min(x0 + w, this->w), y1 = std::min(y0 + h, this->h);

	for (unsigned y = y0; y < y1; ++y) {
		for (unsigned x = x0; x < x1; ++x) {
			tt.emplace_back(tiles[y * this->w + x]);
			hm.emplace_back(hmap [y * this->w + x]);
		}
	}

	w = x1 - x0;
	h = y1 - y0;
}

void Terrain::set(const std::vector<uint16_t> &tt, const std::vector<uint8_t> &hm, unsigned x0, unsigned y0, unsigned w, unsigned h) {
	assert(x0 < this->w && y0 < this->h);

	unsigned x1 = std::min(x0 + w, this->w), y1 = std::min(y0 + h, this->h);

	for (unsigned y = y0, ty = 0; y < y1; ++y, ++ty) {
		for (unsigned x = x0, tx = 0; x < x1; ++x, ++tx) {
			tiles[y * this->w + x] = tt[ty * w + tx];
			hmap [y * this->w + x] = hm[ty * w + tx];
		}
	}
}

}
