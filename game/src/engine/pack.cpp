#include "gfx.hpp"

#include <climits>
#include <cmath>

#define STB_RECT_PACK_IMPLEMENTATION
#include "stb_rect_pack.h"

#include <tracy/Tracy.hpp>

namespace aoe {
namespace gfx {

ImageRef::ImageRef(IdPoolRef ref, const SDL_Rect &bnds, SDL_Surface *surf, int hotspot_x, int hotspot_y, float pixel_scale) : ImageRef(ref, bnds, surf, hotspot_x, hotspot_y, 0.0f, 1.0f, 0.0f, 1.0f, pixel_scale) {}

ImageRef::ImageRef(IdPoolRef ref, const SDL_Rect &bnds, SDL_Surface *surf, const std::vector<std::pair<int, int>> &mask, int hotspot_x, int hotspot_y, float pixel_scale) : ImageRef(ref, bnds, surf, mask, hotspot_x, hotspot_y, 0.0f, 1.0f, 0.0f, 1.0f, pixel_scale) {}

ImageRef::ImageRef(IdPoolRef ref, const SDL_Rect &bnds, SDL_Surface *surf, int hotspot_x, int hotspot_y, GLfloat s0, GLfloat t0, GLfloat s1, GLfloat t1, float pixel_scale)
	: ref(ref), bnds(bnds)
	, hotspot_x(hotspot_x), hotspot_y(hotspot_y), pixel_scale(pixel_scale), mask(), s0(s0), t0(t0), s1(s1), t1(t1), surf(surf) {}

ImageRef::ImageRef(IdPoolRef ref, const SDL_Rect &bnds, SDL_Surface *surf, const std::vector<std::pair<int, int>> &mask, int hotspot_x, int hotspot_y, GLfloat s0, GLfloat t0, GLfloat s1, GLfloat t1, float pixel_scale)
	: ref(ref), bnds(bnds)
	, hotspot_x(hotspot_x), hotspot_y(hotspot_y), pixel_scale(pixel_scale), mask(mask), s0(s0), t0(t0), s1(s1), t1(t1), surf(surf) {}

ImagePacker::ImagePacker() : images() {}

IdPoolRef ImagePacker::add_img(int hotspot_x, int hotspot_y, SDL_Surface *surf, float pixel_scale) {
	std::vector<std::pair<int, int>> m;
	return add_img(hotspot_x, hotspot_y, surf, m, pixel_scale);
}

IdPoolRef ImagePacker::add_img(int hotspot_x, int hotspot_y, SDL_Surface *surf, const std::vector<std::pair<int,int>> &mask, float pixel_scale) {
	ZoneScoped;

	assert(surf->w >= 0 && surf->h >= 0);
	unsigned w = surf->w, h = surf->h;

	if (w > UINT16_MAX || h > UINT16_MAX)
		throw std::runtime_error("image too big");

	float sc = pixel_scale > 0.01f ? pixel_scale : 1.0f;
	auto ins = images.emplace(SDL_Rect{ 0, 0, 0, 0 }, surf, mask, hotspot_x, hotspot_y, sc);
	if (!ins.second)
		throw std::runtime_error("cannot add image");

	return ins.first->first;
}

/**
 * Give transparent pixels next to visible ones the same color, but keep them transparent.
 * Otherwise scaling blends their black into the edges, which shows up as dark outlines.
 */
static void bleed_edges(uint32_t *px, int w, int h, int pitch) {
	const uint32_t rgb = SDL_BYTEORDER == SDL_LIL_ENDIAN ? 0x00ffffffu : 0xffffff00u;
	const uint32_t alpha = ~rgb;

	for (int y = 0; y < h; ++y) {
		uint32_t *row = px + (size_t)y * pitch;
		const uint32_t *up = y ? row - pitch : row, *down = y + 1 < h ? row + pitch : row;
		for (int x = 0; x < w; ++x) {
			if (row[x] & alpha)
				continue;
			const uint32_t l = x ? row[x - 1] : 0, r = x + 1 < w ? row[x + 1] : 0;
			const uint32_t src = (l & alpha) ? l : (r & alpha) ? r : (up[x] & alpha) ? up[x] : (down[x] & alpha) ? down[x] : 0;
			if (src)
				row[x] = src & rgb;
		}
	}
}

Tileset ImagePacker::collect(int w, int h) {
	ZoneScoped;

	if (w < 1 || h < 1)
		throw std::runtime_error("dimensions must be positive");

	// limit pack size to stbrp limits
	int max_size = std::min(STBRP__MAXVAL, INT_MAX);

	if (w > max_size || h > max_size)
		throw std::runtime_error("target texture too big");

	stbrp_context ctx{ 0 };

	std::vector<IdPoolRef> id_to_ref; // keep track of refs
	std::vector<stbrp_rect> rects;

	rects.reserve(w);

	static constexpr int pad = 1;

	// add all rects to be packed (1px clamped border on all sides eliminates GL_LINEAR atlas bleeding)
	for (auto kv : images) {
		ImageRef &ref = kv.second;
		stbrp_rect rect{ id_to_ref.size(), ref.surf->w + 2 * pad, ref.surf->h + 2 * pad, 0, 0, 0 };
		rects.push_back(rect);
		id_to_ref.emplace_back(kv.first);
	}

	{
		ZoneScopedN("pack");
		std::vector<stbrp_node> nodes(w);
		stbrp_init_target(&ctx, w, h, nodes.data(), nodes.size());

		stbrp_setup_heuristic(&ctx, STBRP_HEURISTIC_Skyline_BF_sortHeight);
		stbrp_setup_allow_out_of_mem(&ctx, 0);

		// do pack magic
		if (!stbrp_pack_rects(&ctx, rects.data(), rects.size()))
			throw std::runtime_error("cannot fit images in texture");
	}

	Tileset ts;

	{
		ZoneScopedN("resize");
		w = h = 0;

		// adjust w and h to ensure all images are inclosed in a minimal rectangle
		for (stbrp_rect &r : rects) {
			w = std::max<unsigned>(w, r.x + r.w);
			h = std::max<unsigned>(h, r.y + r.h);
		}
	}

	{
		ZoneScopedN("restore refs");
		// traverse result to restore refs
		for (size_t i = 0; i < rects.size(); ++i) {
			stbrp_rect &r = rects[i];
			const int sw = r.w - 2 * pad;
			const int sh = r.h - 2 * pad;
			const int ix = r.x + pad;
			const int iy = r.y + pad;

			// compute texture coordinates of the exact interior inside the 1px extruded gutter
			GLfloat s0 = (GLfloat)ix / w, t0 = (GLfloat)iy / h;
			GLfloat s1 = (GLfloat)(ix + sw) / w, t1 = (GLfloat)(iy + sh) / h;

			const ImageRef &ref = images.at(id_to_ref[i]);
			float sc = ref.pixel_scale > 0.01f ? ref.pixel_scale : 1.0f;
			int lw = sc == 1.0f ? sw : std::max(1, (int)std::lround(sw / sc));
			int lh = sc == 1.0f ? sh : std::max(1, (int)std::lround(sh / sc));

			ts.imgs.emplace(id_to_ref[i], SDL_Rect{ ix, iy, lw, lh }, nullptr, ref.mask, ref.hotspot_x, ref.hotspot_y, s0, t0, s1, t1, sc);
		}
	}

	{
		ZoneScopedN("copy");
		ts.surf.reset(SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32));
		if (!ts.surf)
			throw std::runtime_error(std::string("cannot create atlas surface: ") + SDL_GetError());
		std::memset(ts.surf->pixels, 0, (size_t)ts.surf->pitch * h);

		std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> tmp(nullptr, SDL_DestroySurface);

		// traverse again to copy data to big surface + extrude 1px clamped border on all 4 sides
		for (const ImageRef &r : ts.imgs) {
			SDL_Surface *surf = images.at(r.ref).surf;
			tmp.reset(SDL_ConvertSurface(surf, SDL_PIXELFORMAT_RGBA32));
			if (!tmp)
				throw std::runtime_error("cannot convert image");
			if (tmp->w <= 0 || tmp->h <= 0)
				continue;

			uint32_t *pixels1 = (uint32_t*)ts.surf->pixels;
			const uint32_t *pixels0 = (const uint32_t*)tmp->pixels;

			int p1 = ts.surf->pitch >> 2, p0 = tmp->pitch >> 2;
			int sw = tmp->w, sh = tmp->h;
			int ix = r.bnds.x, iy = r.bnds.y;

			bleed_edges((uint32_t*)tmp->pixels, sw, sh, p0);

			// copy interior rows + left/right 1px clamped border
			for (int y0 = 0; y0 < sh; ++y0) {
				uint32_t *dst_row = &pixels1[(iy + y0) * p1 + ix];
				const uint32_t *src_row = &pixels0[y0 * p0];
				memcpy(dst_row, src_row, 4 * (size_t)sw);
				dst_row[-1] = src_row[0];
				dst_row[sw] = src_row[sw - 1];
			}
			// top & bottom 1px clamped rows (including all 4 corners)
			memcpy(&pixels1[(iy - 1) * p1 + (ix - 1)], &pixels1[iy * p1 + (ix - 1)], 4 * (size_t)(sw + 2));
			memcpy(&pixels1[(iy + sh) * p1 + (ix - 1)], &pixels1[(iy + sh - 1) * p1 + (ix - 1)], 4 * (size_t)(sw + 2));
		}
	}

	return ts;
}

}
}
