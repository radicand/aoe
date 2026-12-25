#include "../terrain.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

#include <perlin_noise.hpp>

namespace aoe {

void Terrain::tgen_normal() {
	std::mt19937 rng(seed ? seed : 1u);
	std::fill(tiles.begin(), tiles.end(), Terrain::tile_id(TileType::water, 0));
	std::fill(hmap.begin(), hmap.end(), 0);

	if (w == 0 || h == 0)
		return;

	const int edge = (int)std::min<unsigned>(5u, std::min(w, h) / 6);
	const size_t target_land = (size_t)w * (size_t)h * 60u / 100u;

	std::vector<uint8_t> land((size_t)w * (size_t)h, 0);
	std::vector<uint8_t> queued((size_t)w * (size_t)h, 0);
	std::vector<std::pair<int, int>> frontier;
	frontier.reserve((size_t)w * (size_t)h / 2);

	auto push_nb = [&](int x, int y) {
		if (x < edge || y < edge || x >= (int)w - edge || y >= (int)h - edge)
			return;
		size_t idx = (size_t)y * w + (size_t)x;
		if (!land[idx] && !queued[idx]) {
			queued[idx] = 1;
			frontier.emplace_back(x, y);
		}
	};

	auto mark_land = [&](int x, int y) -> bool {
		if (x < edge || y < edge || x >= (int)w - edge || y >= (int)h - edge)
			return false;
		size_t idx = (size_t)y * w + (size_t)x;
		if (land[idx])
			return false;
		land[idx] = 1;
		push_nb(x - 1, y);
		push_nb(x + 1, y);
		push_nb(x, y - 1);
		push_nb(x, y + 1);
		return true;
	};

	// Seed a central landmass plus anchors for each player inside the border ocean margin.
	size_t land_count = 0;
	auto seed_blob = [&](int cx, int cy, int r) {
		for (int dy = -r; dy <= r; ++dy)
			for (int dx = -r; dx <= r; ++dx)
				if (dx * dx + dy * dy <= r * r && mark_land(cx + dx, cy + dy))
					land_count++;
	};

	const double cx = w * 0.5, cy = h * 0.5;
	seed_blob((int)cx, (int)cy, std::max(2, (int)std::min(w, h) / 14));

	unsigned anchors = std::max(4u, players > 1 ? players - 1 : 4u);
	std::uniform_real_distribution<double> ang_off(0.0, 2.0 * M_PI);
	double a0 = ang_off(rng);
	double rx = (w * 0.5 - edge) * 0.58;
	double ry = (h * 0.5 - edge) * 0.58;
	int blob_r = std::max(2, (int)std::min(w, h) / 18);
	for (unsigned i = 0; i < anchors; ++i) {
		double a = a0 + (2.0 * M_PI * i) / anchors;
		seed_blob((int)(cx + rx * std::cos(a)), (int)(cy + ry * std::sin(a)), blob_r);
	}

	// Organic randomized growth until reaching the WaterAndLand 60% land target.
	while (land_count < target_land && !frontier.empty()) {
		size_t pick = (size_t)(rng() % frontier.size());
		auto [x, y] = frontier[pick];
		frontier[pick] = frontier.back();
		frontier.pop_back();
		if (mark_land(x, y))
			land_count++;
	}

	// Smooth tiny 1-tile coastal pinholes.
	for (int pass = 0; pass < 2; ++pass) {
		std::vector<uint8_t> next = land;
		for (int y = edge; y < (int)h - edge; ++y) {
			for (int x = edge; x < (int)w - edge; ++x) {
				size_t idx = (size_t)y * w + (size_t)x;
				int n = land[idx - 1] + land[idx + 1] + land[idx - w] + land[idx + w];
				if (!land[idx] && n >= 3)
					next[idx] = 1;
				else if (land[idx] && n <= 1)
					next[idx] = 0;
			}
		}
		land.swap(next);
	}

	const siv::PerlinNoise perlin{ seed ? seed : 1u };
	const double freq = 3.0 / std::max(1u, std::min(w, h));
	for (unsigned y = 0; y < h; ++y) {
		for (unsigned x = 0; x < w; ++x) {
			size_t idx = (size_t)y * w + x;
			if (!land[idx])
				continue;
			double v = perlin.octave2D_01(x * freq, y * freq, 4);
			tiles[idx] = Terrain::tile_id(v > 0.45 ? TileType::grass : TileType::desert, rng() % 9);
		}
	}
}

}
