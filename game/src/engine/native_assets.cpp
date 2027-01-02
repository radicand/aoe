#include "native_assets.hpp"

#include "../core/ci_file.h"
#include "../ui/building_gfx.hpp"
#include "../world/entity_info.hpp"
#include "../world/production.hpp"
#include "../external/perlin_noise.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

namespace aoe {

namespace {

// Exact 9-slot x 8-shade player color ramps from retail pal_default (50500).
// Slot 0 = Gaia (slate/periwinkle), Slots 1..8 = Players 1..8 (Blue, Red, Yellow, Brown, Orange, Green, White, Teal).
struct Rgb { uint8_t r, g, b; };

static constexpr Rgb PLAYER_RAMPS[MAX_PLAYERS][8] = {
	// 0: Gaia
	{{199,199,231},{179,183,223},{159,167,211},{143,151,203},{127,131,183},{115,119,167},{99,103,151},{87,87,135}},
	// 1: Blue
	{{227,247,255},{187,215,235},{147,187,215},{115,155,199},{87,123,179},{63,95,159},{39,63,143},{23,39,123}},
	// 2: Red
	{{255,239,239},{255,191,191},{255,143,143},{255,95,95},{255,47,47},{227,11,0},{199,23,0},{143,31,0}},
	// 3: Yellow
	{{255,255,199},{255,255,159},{255,255,0},{227,227,0},{223,207,15},{195,163,27},{163,115,23},{135,103,39}},
	// 4: Brown
	{{243,219,187},{231,195,115},{207,163,67},{183,139,43},{163,115,79},{139,91,55},{115,71,39},{95,51,27}},
	// 5: Orange
	{{255,219,179},{255,195,111},{251,159,31},{247,139,23},{243,119,15},{239,99,7},{207,67,0},{159,51,0}},
	// 6: Green
	{{175,207,147},{155,183,111},{139,159,79},{127,139,55},{99,123,47},{75,107,43},{55,95,39},{27,67,27}},
	// 7: White / Silver
	{{254,254,254},{235,235,235},{219,219,219},{199,199,199},{179,179,179},{143,143,143},{107,107,107},{71,71,71}},
	// 8: Teal
	{{235,255,239},{159,231,187},{95,211,159},{43,191,147},{0,171,147},{0,131,123},{0,111,107},{0,79,79}},
};

static Rgb sample_player_ramp(unsigned player, float lum01) {
	const auto &ramp = PLAYER_RAMPS[player % MAX_PLAYERS];
	// lum01: 1.0 = brightest highlight (index 0), 0.0 = deepest shadow (index 7)
	float pos = std::clamp(1.0f - lum01, 0.0f, 1.0f) * 7.0f;
	int i0 = std::clamp((int)pos, 0, 7);
	int i1 = std::min(7, i0 + 1);
	float f = pos - (float)i0;
	return Rgb{
		(uint8_t)std::lround(ramp[i0].r * (1.0f - f) + ramp[i1].r * f),
		(uint8_t)std::lround(ramp[i0].g * (1.0f - f) + ramp[i1].g * f),
		(uint8_t)std::lround(ramp[i0].b * (1.0f - f) + ramp[i1].b * f),
	};
}

static std::string trim(const std::string &s) {
	size_t a = 0, b = s.size();
	while (a < b && std::isspace((unsigned char)s[a])) ++a;
	while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
	if (b >= a + 2 && ((s[a] == '"' && s[b - 1] == '"') || (s[a] == '\'' && s[b - 1] == '\''))) {
		++a; --b;
	}
	return s.substr(a, b - a);
}

static bool file_exists_ci(const std::string &path) {
	CI_fstream cf;
	return cf.try_open(path.c_str()) == CI_OK;
}

static std::vector<uint8_t> read_binary_file(const std::string &path) {
	CI_fstream cf;
	if (cf.try_open(path.c_str()) != CI_OK)
		return {};
	off_t end = 0;
	if (cf.try_seek(end, SEEK_END) != CI_OK || end <= 0)
		return {};
	off_t zero = 0;
	if (cf.try_seek(zero, SEEK_SET) != CI_OK)
		return {};
	std::vector<uint8_t> buf((size_t)end);
	int in = (int)end;
	if (cf.try_read(buf.data(), in) != CI_OK || in != (int)end)
		return {};
	return buf;
}

static NativeAssetAdapter::SectionMap parse_ini_clean(const std::string &path) {
	NativeAssetAdapter::SectionMap out;
	std::vector<uint8_t> raw = read_binary_file(path);
	if (raw.empty())
		return out;
	std::string content(reinterpret_cast<const char*>(raw.data()), raw.size());

	std::istringstream ss(content);
	std::string line, section;
	while (std::getline(ss, line)) {
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		std::string t = trim(line);
		if (t.empty() || t[0] == '#' || t[0] == ';')
			continue;
		if (t.front() == '[' && t.back() == ']') {
			section = trim(t.substr(1, t.size() - 2));
			continue;
		}
		size_t eq = t.find('=');
		if (eq == std::string::npos)
			continue;
		std::string k = trim(t.substr(0, eq));
		std::string v = t.substr(eq + 1);
		// strip trailing unquoted comment
		bool in_q = false;
		for (size_t i = 0; i < v.size(); ++i) {
			if (v[i] == '"') in_q = !in_q;
			else if (!in_q && (v[i] == ';' || (v[i] == '#' && (i == 0 || std::isspace((unsigned char)v[i - 1]))))) {
				v.resize(i);
				break;
			}
		}
		out[section][k] = trim(v);
	}
	return out;
}

static bool parse_hex_color(const std::string &s, SDL_Color &out) {
	std::string t = trim(s);
	if (!t.empty() && t[0] == '#')
		t.erase(0, 1);
	if (t.size() != 6)
		return false;
	unsigned v = 0;
	if (std::sscanf(t.c_str(), "%x", &v) != 1)
		return false;
	out.r = (uint8_t)((v >> 16) & 0xff);
	out.g = (uint8_t)((v >> 8) & 0xff);
	out.b = (uint8_t)(v & 0xff);
	out.a = 255;
	return true;
}

static gfx::Surface make_rgba(int w, int h) {
	gfx::Surface s(SDL_CreateSurface(std::max(1, w), std::max(1, h), SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
	if (!s)
		throw std::runtime_error(std::string("SDL_CreateSurface failed: ") + SDL_GetError());
	std::memset(s->pixels, 0, (size_t)s->pitch * s->h);
	return s;
}

static inline uint32_t pack_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
	uint32_t px = 0;
	uint8_t *p = reinterpret_cast<uint8_t*>(&px);
	p[0] = r; p[1] = g; p[2] = b; p[3] = a;
	return px;
}

static inline void unpack_rgba(uint32_t px, uint8_t &r, uint8_t &g, uint8_t &b, uint8_t &a) {
	const uint8_t *p = reinterpret_cast<const uint8_t*>(&px);
	r = p[0]; g = p[1]; b = p[2]; a = p[3];
}

static inline void put_px(SDL_Surface *s, int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
	if (x < 0 || y < 0 || x >= s->w || y >= s->h)
		return;
	uint32_t *row = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(s->pixels) + y * s->pitch);
	row[x] = pack_rgba(r, g, b, a);
}

static inline void blend_px(SDL_Surface *s, int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
	if (x < 0 || y < 0 || x >= s->w || y >= s->h || a == 0)
		return;
	uint32_t *row = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(s->pixels) + y * s->pitch);
	uint8_t dr, dg, db, da;
	unpack_rgba(row[x], dr, dg, db, da);
	if (a == 255 || da == 0) {
		row[x] = pack_rgba(r, g, b, a);
		return;
	}
	float af = a / 255.0f;
	uint8_t nr = (uint8_t)std::clamp((int)std::lround(r * af + dr * (1.0f - af)), 0, 255);
	uint8_t ng = (uint8_t)std::clamp((int)std::lround(g * af + dg * (1.0f - af)), 0, 255);
	uint8_t nb = (uint8_t)std::clamp((int)std::lround(b * af + db * (1.0f - af)), 0, 255);
	uint8_t na = (uint8_t)std::clamp((int)std::lround(a + da * (1.0f - af)), 0, 255);
	row[x] = pack_rgba(nr, ng, nb, na);
}

static void compute_logical_mask(SDL_Surface *surf, float pixel_scale, std::vector<std::pair<int, int>> &mask) {
	mask.clear();
	if (!surf || surf->w <= 0 || surf->h <= 0)
		return;
	float sc = pixel_scale > 0.01f ? pixel_scale : 1.0f;
	int lw = sc == 1.0f ? surf->w : std::max(1, (int)std::lround(surf->w / sc));
	int lh = sc == 1.0f ? surf->h : std::max(1, (int)std::lround(surf->h / sc));

	bool rectangular = true;
	mask.reserve((size_t)lh);

	for (int ly = 0; ly < lh; ++ly) {
		int py0 = std::clamp((int)std::floor(ly * sc), 0, surf->h - 1);
		int py1 = std::clamp((int)std::ceil((ly + 1) * sc), py0 + 1, surf->h);
		int first_px = surf->w, last_px = -1;
		for (int py = py0; py < py1; ++py) {
			const uint32_t *row = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(surf->pixels) + py * surf->pitch);
			for (int px = 0; px < surf->w; ++px) {
				uint8_t r, g, b, a;
				unpack_rgba(row[px], r, g, b, a);
				if (a > 16) {
					if (px < first_px) first_px = px;
					if (px > last_px) last_px = px;
				}
			}
		}
		if (last_px < first_px) {
			mask.emplace_back(0, 0);
			rectangular = false;
		} else {
			int l0 = std::clamp((int)std::floor(first_px / sc), 0, lw);
			int l1 = std::clamp((int)std::ceil((last_px + 1) / sc), l0, lw);
			if (l0 > 0 || l1 < lw)
				rectangular = false;
			mask.emplace_back(l0, l1);
		}
	}
	if (rectangular)
		mask.clear();
}

static bool is_magenta_key(uint8_t r, uint8_t g, uint8_t b, uint8_t a, float &lum_out) {
	if (a <= 16)
		return false;
	if (r >= 72 && b >= 72 && (int)r > (int)g + 38 && (int)b > (int)g + 38 && std::abs((int)r - (int)b) <= 75) {
		int peak = std::max((int)r, (int)b);
		lum_out = std::clamp((peak - 65) / 185.0f, 0.0f, 1.0f);
		return true;
	}
	return false;
}

static gfx::Surface crop_subrect(SDL_Surface *src, int sx, int sy, int sw, int sh, SDL_Color tint = {255,255,255,255}) {
	if (!src || src->w <= 0 || src->h <= 0)
		return make_rgba(1, 1);
	sx = std::clamp(sx, 0, src->w - 1);
	sy = std::clamp(sy, 0, src->h - 1);
	sw = std::max(1, std::min(sw, src->w - sx));
	sh = std::max(1, std::min(sh, src->h - sy));
	gfx::Surface dst = make_rgba(sw, sh);
	const bool has_tint = tint.r != 255 || tint.g != 255 || tint.b != 255;
	for (int y = 0; y < sh; ++y) {
		const uint32_t *srow = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(src->pixels) + (sy + y) * src->pitch) + sx;
		uint32_t *drow = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(dst->pixels) + y * dst->pitch);
		if (!has_tint) {
			std::memcpy(drow, srow, (size_t)sw * 4);
		} else {
			for (int x = 0; x < sw; ++x) {
				uint8_t r, g, b, a;
				unpack_rgba(srow[x], r, g, b, a);
				float dummy = 0.0f;
				if (!is_magenta_key(r, g, b, a, dummy)) {
					r = (uint8_t)((r * tint.r) / 255);
					g = (uint8_t)((g * tint.g) / 255);
					b = (uint8_t)((b * tint.b) / 255);
				}
				drow[x] = pack_rgba(r, g, b, a);
			}
		}
	}
	return dst;
}

static gfx::Surface resize_bilinear(SDL_Surface *src, int dw, int dh) {
	dw = std::max(1, dw);
	dh = std::max(1, dh);
	gfx::Surface dst = make_rgba(dw, dh);
	for (int y = 0; y < dh; ++y) {
		float fy = ((y + 0.5f) * src->h / (float)dh) - 0.5f;
		int y0 = std::clamp((int)std::floor(fy), 0, src->h - 1);
		int y1 = std::clamp(y0 + 1, 0, src->h - 1);
		float wy = std::clamp(fy - y0, 0.0f, 1.0f);
		const uint32_t *r0 = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(src->pixels) + y0 * src->pitch);
		const uint32_t *r1 = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(src->pixels) + y1 * src->pitch);
		uint32_t *drow = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(dst->pixels) + y * dst->pitch);
		for (int x = 0; x < dw; ++x) {
			float fx = ((x + 0.5f) * src->w / (float)dw) - 0.5f;
			int x0 = std::clamp((int)std::floor(fx), 0, src->w - 1);
			int x1 = std::clamp(x0 + 1, 0, src->w - 1);
			float wx = std::clamp(fx - x0, 0.0f, 1.0f);
			uint8_t c00[4], c10[4], c01[4], c11[4];
			unpack_rgba(r0[x0], c00[0], c00[1], c00[2], c00[3]);
			unpack_rgba(r0[x1], c10[0], c10[1], c10[2], c10[3]);
			unpack_rgba(r1[x0], c01[0], c01[1], c01[2], c01[3]);
			unpack_rgba(r1[x1], c11[0], c11[1], c11[2], c11[3]);
			uint8_t out[4];
			for (int k = 0; k < 4; ++k) {
				float top = c00[k] * (1.0f - wx) + c10[k] * wx;
				float bot = c01[k] * (1.0f - wx) + c11[k] * wx;
				out[k] = (uint8_t)std::clamp((int)std::lround(top * (1.0f - wy) + bot * wy), 0, 255);
			}
			drow[x] = pack_rgba(out[0], out[1], out[2], out[3]);
		}
	}
	return dst;
}

static void build_animation_from_frames(
	std::vector<gfx::Surface> &base_frames,
	const std::vector<gfx::Surface> *mask_frames,
	const std::vector<std::pair<int, int>> &hotspots,
	float pixel_scale,
	const std::string &pc_mode,
	Animation &out_anim
) {
	const unsigned n = (unsigned)base_frames.size();
	if (!n)
		return;

	bool has_pc = false;
	if (pc_mode != "none") {
		for (unsigned i = 0; i < n && !has_pc; ++i) {
			SDL_Surface *s = base_frames[i].get();
			SDL_Surface *m = (mask_frames && i < mask_frames->size()) ? (*mask_frames)[i].get() : nullptr;
			for (int y = 0; y < s->h && !has_pc; ++y) {
				const uint32_t *row = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(s->pixels) + y * s->pitch);
				const uint32_t *mrow = (m && y < m->h) ? reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(m->pixels) + y * m->pitch) : nullptr;
				for (int x = 0; x < s->w; ++x) {
					uint8_t r, g, b, a;
					unpack_rgba(row[x], r, g, b, a);
					if (a <= 16) continue;
					if (mrow && x < m->w) {
						uint8_t mr, mg, mb, ma;
						unpack_rgba(mrow[x], mr, mg, mb, ma);
						if (mr > 16 && ma > 16) { has_pc = true; break; }
					} else if (pc_mode != "mask") {
						float lum = 0.0f;
						if (is_magenta_key(r, g, b, a, lum)) { has_pc = true; break; }
					}
				}
			}
		}
	}

	out_anim.image_count = n;
	out_anim.dynamic = has_pc;
	out_anim.all_count = has_pc ? n * MAX_PLAYERS : n;
	out_anim.images.reset(new gfx::Image[out_anim.all_count]);

	std::vector<std::vector<std::pair<int, int>>> masks(n);
	for (unsigned i = 0; i < n; ++i)
		compute_logical_mask(base_frames[i].get(), pixel_scale, masks[i]);

	if (!has_pc) {
		for (unsigned i = 0; i < n; ++i) {
			gfx::Image &dst = out_anim.images[i];
			dst.surface = std::move(base_frames[i]);
			dst.hotspot_x = hotspots[i].first;
			dst.hotspot_y = hotspots[i].second;
			dst.pixel_scale = pixel_scale;
			dst.mask = std::move(masks[i]);
		}
		return;
	}

	for (unsigned p = 0; p < MAX_PLAYERS; ++p) {
		for (unsigned i = 0; i < n; ++i) {
			SDL_Surface *src = base_frames[i].get();
			SDL_Surface *msk = (mask_frames && i < mask_frames->size()) ? (*mask_frames)[i].get() : nullptr;
			gfx::Surface col_surf = make_rgba(src->w, src->h);
			for (int y = 0; y < src->h; ++y) {
				const uint32_t *srow = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(src->pixels) + y * src->pitch);
				const uint32_t *mrow = (msk && y < msk->h) ? reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(msk->pixels) + y * msk->pitch) : nullptr;
				uint32_t *drow = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(col_surf->pixels) + y * col_surf->pitch);
				for (int x = 0; x < src->w; ++x) {
					uint8_t r, g, b, a;
					unpack_rgba(srow[x], r, g, b, a);
					if (a <= 16) {
						drow[x] = 0;
						continue;
					}
					bool recolored = false;
					float lum = 0.5f;
					if (mrow && x < msk->w) {
						uint8_t mr, mg, mb, ma;
						unpack_rgba(mrow[x], mr, mg, mb, ma);
						if (mr > 16 && ma > 16) {
							lum = mr / 255.0f;
							recolored = true;
						}
					} else if (pc_mode != "mask") {
						recolored = is_magenta_key(r, g, b, a, lum);
					}
					if (recolored) {
						Rgb pr = sample_player_ramp(p, lum);
						drow[x] = pack_rgba(pr.r, pr.g, pr.b, a);
					} else {
						drow[x] = srow[x];
					}
				}
			}
			gfx::Image &dst = out_anim.images[p * n + i];
			dst.surface = std::move(col_surf);
			dst.hotspot_x = hotspots[i].first;
			dst.hotspot_y = hotspots[i].second;
			dst.pixel_scale = pixel_scale;
			dst.mask = masks[i];
		}
	}
}

static BackgroundColors default_bevel_for(io::DrsId id) {
	auto mk = [](uint32_t c0, uint32_t c1, uint32_t c2, uint32_t c3, uint32_t c4, uint32_t c5) {
		BackgroundColors out{};
		const uint32_t cs[6] = {c0, c1, c2, c3, c4, c5};
		for (int i = 0; i < 6; ++i)
			out.border[i] = SDL_Color{(uint8_t)((cs[i]>>16)&0xff), (uint8_t)((cs[i]>>8)&0xff), (uint8_t)(cs[i]&0xff), 255};
		return out;
	};
	switch (id) {
	case io::DrsId::bkg_main_menu:    return mk(0xFFDE7B, 0xF4BD63, 0xD38939, 0xD38939, 0x945229, 0x423110);
	case io::DrsId::bkg_singleplayer: return mk(0x733B00, 0x3B1A03, 0x220A01, 0x130500, 0x3B0D02, 0x2C1806);
	case io::DrsId::bkg_multiplayer:  return mk(0xE3D09F, 0xC59D81, 0xB6825D, 0x89624A, 0x685539, 0x432D22);
	case io::DrsId::bkg_editor_menu:  return mk(0xA27635, 0x634821, 0x493418, 0x493518, 0x2D210F, 0x030201);
	case io::DrsId::bkg_victory:      return mk(0x7B6352, 0x725228, 0x5A5242, 0x4E4631, 0x3B160E, 0x212121);
	case io::DrsId::bkg_defeat:       return mk(0x8C6535, 0x7B4418, 0x633900, 0x633900, 0x632900, 0x392100);
	case io::DrsId::bkg_mission:      return mk(0xE4D4B0, 0xB69F64, 0xAF8750, 0x886241, 0x734E2D, 0x533411);
	case io::DrsId::bkg_achievements: return mk(0x73735A, 0x6B6B42, 0x6B5A42, 0x524A4A, 0x4A421C, 0x423918);
	default:                          return mk(0xA27635, 0x634821, 0x493418, 0x493518, 0x2D210F, 0x030201);
	}
}

static bool is_legacy_color_overlay_slp(int id) {
	if (id >= 229 && id <= 237)
		return true;
	for (int off : {0, 44, 88, 144, 9000}) {
		for (int c : {34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 50})
			if (id == c + off)
				return true;
	}
	return false;
}

static bool is_wall_shadow_slp(int id) {
	if (id == 602) return true;
	for (int off : {0, 44, 88, 144, 9000})
		if (id == 56 + off || id == 57 + off)
			return true;
	return false;
}

// Synthesize procedural stone/parchment background (512x384 scaled to logical 1024x768 -> tiny atlas footprint!).
static gfx::Surface synth_background_surface(io::DrsId id) {
	siv::PerlinNoise noise((uint32_t)id * 2654435761u);
	Rgb base{62, 48, 34};
	switch (id) {
	case io::DrsId::bkg_main_menu:    base = {74, 54, 32}; break;
	case io::DrsId::bkg_singleplayer: base = {58, 42, 28}; break;
	case io::DrsId::bkg_multiplayer:  base = {64, 54, 40}; break;
	case io::DrsId::bkg_editor_menu:  base = {52, 46, 38}; break;
	case io::DrsId::bkg_victory:      base = {82, 66, 34}; break;
	case io::DrsId::bkg_defeat:       base = {44, 32, 30}; break;
	case io::DrsId::bkg_achievements: base = {48, 44, 36}; break;
	default: break;
	}
	gfx::Surface s = make_rgba(512, 384);
	for (int y = 0; y < 384; ++y) {
		float vy = (y - 192.0f) / 192.0f;
		for (int x = 0; x < 512; ++x) {
			float vx = (x - 256.0f) / 256.0f;
			float vig = std::clamp(1.12f - 0.42f * (vx * vx + vy * vy), 0.45f, 1.15f);
			float n = (float)noise.octave2D_01(x * 0.025, y * 0.025, 3);
			float shade = vig * (0.82f + 0.36f * n);
			put_px(s.get(), x, y,
				(uint8_t)std::clamp((int)(base.r * shade), 0, 255),
				(uint8_t)std::clamp((int)(base.g * shade), 0, 255),
				(uint8_t)std::clamp((int)(base.b * shade), 0, 255), 255);
		}
	}
	return s;
}

static void draw_bevel_box(SDL_Surface *s, int x0, int y0, int w, int h, Rgb fill, Rgb hi, Rgb lo) {
	for (int y = y0; y < y0 + h; ++y)
		for (int x = x0; x < x0 + w; ++x)
			put_px(s, x, y, fill.r, fill.g, fill.b, 255);
	for (int x = x0; x < x0 + w; ++x) {
		put_px(s, x, y0, hi.r, hi.g, hi.b, 255);
		put_px(s, x, y0 + h - 1, lo.r, lo.g, lo.b, 255);
	}
	for (int y = y0; y < y0 + h; ++y) {
		put_px(s, x0, y, hi.r, hi.g, hi.b, 255);
		put_px(s, x0 + w - 1, y, lo.r, lo.g, lo.b, 255);
	}
}

static void draw_iso_diamond(SDL_Surface *s, int cx, int cy, int rx, int ry, Rgb fill, Rgb edge, uint8_t alpha = 255) {
	for (int dy = -ry; dy <= ry; ++dy) {
		int span = rx * (ry - std::abs(dy)) / std::max(1, ry);
		for (int dx = -span; dx <= span; ++dx) {
			bool border = std::abs(dx) >= span - 1;
			Rgb c = border ? edge : fill;
			blend_px(s, cx + dx, cy + dy, c.r, c.g, c.b, alpha);
		}
	}
}

// Build a small PCM 16-bit mono 22050 Hz WAV file in memory for zero-token foley SFX fallback.
static std::vector<uint8_t> synth_wav_clip(int kind, unsigned seed) {
	constexpr int rate = 22050;
	float dur = 0.14f;
	if (kind == 4) dur = 0.55f;      // fanfare/sting
	else if (kind == 3) dur = 0.35f; // collapse/rumble
	else if (kind == 2) dur = 0.20f; // voice/horn/attack

	int samples = std::max(64, (int)(rate * dur));
	std::vector<int16_t> pcm((size_t)samples, 0);
	uint32_t rng = seed * 747796405u + 2891336453u;
	auto next_noise = [&]() -> float {
		rng = rng * 1664525u + 1013904223u;
		return ((int)(rng >> 16) - 32768) / 32768.0f;
	};

	float base_f = 180.0f + (seed % 11) * 28.0f;
	for (int i = 0; i < samples; ++i) {
		float t = i / (float)rate;
		float env = std::exp(-t * (kind == 4 ? 3.5f : (kind == 3 ? 6.5f : 18.0f)));
		float v = 0.0f;
		if (kind == 0) { // crisp UI click
			v = std::sin(2.0f * 3.14159265f * (720.0f - t * 2400.0f) * t) * std::exp(-t * 45.0f);
		} else if (kind == 1) { // wood/stone/melee impact
			v = (0.55f * std::sin(2.0f * 3.14159265f * base_f * t) + 0.45f * next_noise()) * env;
		} else if (kind == 3) { // building collapse rumble
			v = (0.7f * next_noise() + 0.3f * std::sin(2.0f * 3.14159265f * 75.0f * t)) * env;
		} else if (kind == 4) { // victory/defeat chord
			float f1 = (seed & 1) ? 261.6f : 220.0f;
			float f2 = (seed & 1) ? 329.6f : 261.6f;
			float f3 = (seed & 1) ? 392.0f : 329.6f;
			v = 0.33f * (std::sin(6.28318f * f1 * t) + std::sin(6.28318f * f2 * t) + std::sin(6.28318f * f3 * t)) * env;
		} else { // unit ack / horn / bow
			v = (0.75f * std::sin(2.0f * 3.14159265f * (base_f + 35.0f * std::sin(18.0f * t)) * t) + 0.15f * next_noise()) * env;
		}
		pcm[(size_t)i] = (int16_t)std::clamp((int)(v * 14000.0f), -32000, 32000);
	}

	uint32_t data_bytes = (uint32_t)pcm.size() * 2u;
	uint32_t riff_bytes = 36u + data_bytes;
	std::vector<uint8_t> wav(44u + data_bytes);
	auto w16 = [&](size_t o, uint16_t v) { wav[o] = (uint8_t)(v & 0xff); wav[o+1] = (uint8_t)(v >> 8); };
	auto w32 = [&](size_t o, uint32_t v) { for (int k = 0; k < 4; ++k) wav[o+k] = (uint8_t)((v >> (8*k)) & 0xff); };
	std::memcpy(&wav[0], "RIFF", 4); w32(4, riff_bytes); std::memcpy(&wav[8], "WAVEfmt ", 8);
	w32(16, 16); w16(20, 1); w16(22, 1); w32(24, rate); w32(28, rate * 2); w16(32, 2); w16(34, 16);
	std::memcpy(&wav[36], "data", 4); w32(40, data_bytes);
	std::memcpy(&wav[44], pcm.data(), data_bytes);
	return wav;
}

} // namespace

bool NativeAssetAdapter::has_legacy_drs(const std::string &dir) {
	if (dir.empty())
		return false;
	return file_exists_ci(dir + "/data/Interfac.drs");
}

bool NativeAssetAdapter::has_native_pack(const std::string &dir) {
	if (dir.empty())
		return false;
	return file_exists_ci(dir + "/manifest.ini") || file_exists_ci(dir + "/native_assets.ini");
}

gfx::Surface NativeAssetAdapter::load_png_file(const std::string &path) {
	if (path.empty())
		return gfx::Surface(nullptr, SDL_DestroySurface);
	SDL_Surface *raw = SDL_LoadPNG(path.c_str());
	if (!raw)
		return gfx::Surface(nullptr, SDL_DestroySurface);
	gfx::Surface rgba(SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
	SDL_DestroySurface(raw);
	return rgba;
}

NativeAssetAdapter::NativeAssetAdapter(const std::string &primary_path, bool legacy_present)
	: root(), active(false), standalone(!legacy_present), manifest(), png_cache()
{
	if (const char *ov = std::getenv("AOE_NATIVE_OVERLAY"); ov && ov[0] && has_native_pack(ov)) {
		root = ov;
		active = true;
	} else if (has_native_pack(primary_path) || !legacy_present) {
		root = primary_path;
		active = true;
	}

	if (!active || root.empty())
		return;

	if (file_exists_ci(root + "/manifest.ini"))
		manifest = parse_ini_clean(root + "/manifest.ini");
	else if (file_exists_ci(root + "/native_assets.ini"))
		manifest = parse_ini_clean(root + "/native_assets.ini");
}

SDL_Surface *NativeAssetAdapter::load_cached_png(const std::string &rel_path) {
	if (rel_path.empty())
		return nullptr;
	std::string full = (rel_path[0] == '/' || (rel_path.size() > 1 && rel_path[1] == ':'))
		? rel_path : (root + "/" + rel_path);
	auto it = png_cache.find(full);
	if (it != png_cache.end())
		return it->second.get();

	SDL_Surface *raw = SDL_LoadPNG(full.c_str());
	if (!raw)
		raw = SDL_LoadBMP(full.c_str());
	if (!raw)
		return nullptr;

	gfx::Surface rgba(SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
	SDL_DestroySurface(raw);
	if (!rgba)
		return nullptr;

	SDL_Surface *ptr = rgba.get();
	png_cache.emplace(full, std::move(rgba));
	return ptr;
}

const std::map<std::string, std::string> *NativeAssetAdapter::find_spec(int id, const char *prefix, int depth) const {
	if (!active || depth > 6)
		return nullptr;
	std::string key = std::string(prefix) + "." + std::to_string(id);
	auto it = manifest.find(key);
	if (it == manifest.end())
		it = manifest.find(std::to_string(id));
	if (it == manifest.end())
		return nullptr;
	auto ait = it->second.find("alias");
	if (ait != it->second.end() && !ait->second.empty()) {
		int target = std::atoi(ait->second.c_str());
		if (target > 0 && target != id) {
			if (const auto *aliased = find_spec(target, prefix, depth + 1))
				return aliased;
		}
	}
	return &it->second;
}

bool NativeAssetAdapter::try_load_background(io::DrsId id, gfx::Image &out_img, BackgroundColors &out_cols, bool synthesize_if_missing) {
	if (!active)
		return false;

	out_cols = default_bevel_for(id);
	const auto *spec = find_spec((int)id, "bkg");
	if (!spec)
		spec = find_spec((int)id, "slp");

	SDL_Surface *src = nullptr;
	SDL_Rect crop{0, 0, 0, 0};
	if (spec) {
		if (auto bit = spec->find("bevel"); bit != spec->end()) {
			std::istringstream ss(bit->second);
			std::string tok;
			int idx = 0;
			while (idx < 6 && std::getline(ss, tok, ',')) {
				SDL_Color c{};
				if (parse_hex_color(tok, c))
					out_cols.border[idx++] = c;
			}
		}
		if (auto fit = spec->find("file"); fit != spec->end()) {
			src = load_cached_png(fit->second);
			if (src) {
				int cols = spec->count("cols") ? std::max(1, std::atoi(spec->at("cols").c_str())) : 1;
				int rows = spec->count("rows") ? std::max(1, std::atoi(spec->at("rows").c_str())) : 1;
				int cell = spec->count("cell") ? std::max(0, std::atoi(spec->at("cell").c_str())) : 0;
				int cx = cell % cols;
				int cy = std::min(cell / cols, rows - 1);
				int cw = std::max(1, src->w / cols), ch = std::max(1, src->h / rows);
				crop = {cx * cw, cy * ch, cw, ch};
			}
		}
	}
	if (!src) {
		std::string conv = "backgrounds/" + std::to_string((int)id) + ".png";
		if ((src = load_cached_png(conv)) != nullptr)
			crop = {0, 0, src->w, src->h};
	}

	if (src) {
		out_img.surface = crop_subrect(src, crop.x, crop.y, crop.w, crop.h);
		out_img.hotspot_x = 0;
		out_img.hotspot_y = 0;
		// Map any resolution background onto logical 1024x768 layout coordinates.
		out_img.pixel_scale = out_img.surface->w / 1024.0f;
		if (out_img.pixel_scale < 0.1f)
			out_img.pixel_scale = 1.0f;
		out_img.mask.clear();
		return true;
	}

	if (!synthesize_if_missing)
		return false;

	out_img.surface = synth_background_surface(id);
	out_img.hotspot_x = 0;
	out_img.hotspot_y = 0;
	out_img.pixel_scale = 0.5f; // 512x384 -> logical 1024x768
	out_img.mask.clear();
	return true;
}

static int classify_unit_anim_kind(int id_i) {
	if (id_i == 473 || id_i == 639 || id_i == 647 || id_i == 691 || id_i == 692 || id_i == 693 || id_i == 791) return 11; // ship
	if (id_i == 417 || id_i == 420 || id_i == 421 || id_i == 9750 || id_i == 9760) return 0; // parked wooden siege engines stay rock-solid
	if (id_i == 656 || id_i == 659 || id_i == 660 || id_i == 650 || id_i == 665 || id_i == 794 || id_i == 9751 || id_i == 9761) return 12; // wheeled roll (siege & chariots)
	if (id_i == 207 || id_i == 208 || id_i == 629 || id_i == 9752 || id_i == 9762) return 13; // siege recoil fire
	if (id_i == 679 || id_i == 684 || id_i == 9741) return 14; // pike_move
	if (id_i == 221 || id_i == 9742) return 15; // pike_attack
	if (id_i == 651 || id_i == 661 || id_i == 662 || id_i == 663 || id_i == 666 || id_i == 669
		|| id_i == 789 || id_i == 790 || id_i == 9721 || id_i == 9731
		|| id_i == 478 || id_i == 480 || id_i == 667 || id_i == 680 || id_i == 528 || id_i == 673) return 16; // gallop
	if (id_i == 210 || id_i == 211 || id_i == 216 || id_i == 227 || id_i == 760 || id_i == 761 || id_i == 9732) return 17; // cavalry_attack
	if (id_i == 9710 || id_i == 9720 || id_i == 9730 || id_i == 9740) return 1; // elite stand
	if (id_i == 9711) return 2; // elite move
	if (id_i == 9712 || id_i == 9722) return 3; // elite attack
	if (id_i == 9713 || id_i == 9723 || id_i == 9733 || id_i == 9743 || id_i == 9753 || id_i == 9763) return 8; // elite die
	if (id_i == 479 || id_i == 428 || id_i == 497) return 10; // graze
	if (id_i == 625 || id_i == 627) return 4; // chop
	if (id_i == 633) return 5; // mine
	if (id_i == 628) return 6; // build
	if (id_i == 632) return 7; // forage
	if ((id_i >= 650 && id_i <= 685) || id_i == 796) return 2; // move
	if ((id_i >= 202 && id_i <= 227) || id_i == 624 || id_i == 629 || id_i == 631 || id_i == 634
		|| id_i == 764 || id_i == 766) return 3; // attack
	if ((id_i >= 308 && id_i <= 343) || id_i == 768 || id_i == 769 || id_i == 771 || id_i == 773) return 8; // die
	if (id_i >= 373 && id_i <= 402 && id_i != 386 && id_i != 392) return 9; // decay
	if ((id_i >= 412 && id_i <= 445) || id_i == 776 || id_i == 777 || id_i == 781 || id_i == 783) return 1; // stand
	return 0;
}

std::string NativeAssetAdapter::canonical_anim_key(io::DrsId id) const {
	if (!active)
		return {};
	int iid = (int)id;
	if (is_legacy_color_overlay_slp(iid))
		return "stub_1x1";
	if (is_wall_shadow_slp(iid))
		return "wall_shadow_3f";
	const auto *spec = find_spec(iid, "slp");
	if (!spec || !spec->count("file"))
		return {};
	auto get = [&](const char *k) -> std::string {
		auto it = spec->find(k);
		return it != spec->end() ? it->second : "";
	};
	int ak = (get("cols") == "1" && get("rows") == "5") ? classify_unit_anim_kind(iid) : 0;
	return get("file") + "|" + get("cols") + "|" + get("rows") + "|" + get("cell")
		+ "|" + get("row_start") + "|" + get("row_count") + "|" + get("col_start") + "|" + get("col_count")
		+ "|" + get("tint") + "|" + get("logical_w") + "|" + get("logical_h")
		+ "|" + get("scale") + "|" + get("hotspot_x") + "|" + get("hotspot_y") + "|" + std::to_string(ak);
}

bool NativeAssetAdapter::try_load_animation(io::DrsId id, Animation &out_anim, bool synthesize_if_missing) {
	if (!active)
		return false;

	const int iid = (int)id;
	const auto *spec = find_spec(iid, "slp");

	SDL_Surface *src = nullptr;
	std::string file_rel;
	if (spec && spec->count("file")) {
		file_rel = spec->at("file");
		src = load_cached_png(file_rel);
	}
	if (!src) {
		std::string conv = "sprites/" + std::to_string(iid) + ".png";
		if ((src = load_cached_png(conv)) != nullptr)
			file_rel = conv;
	}

	if (src) {
		int cols = (spec && spec->count("cols")) ? std::max(1, std::atoi(spec->at("cols").c_str())) : 1;
		int rows = (spec && spec->count("rows")) ? std::max(1, std::atoi(spec->at("rows").c_str())) : 1;
		if (spec && spec->count("frames") && cols == 1 && rows == 1)
			cols = std::max(1, std::atoi(spec->at("frames").c_str()));

		int r0 = (spec && spec->count("row_start")) ? std::max(0, std::atoi(spec->at("row_start").c_str())) : 0;
		int rc = (spec && spec->count("row_count")) ? std::max(1, std::atoi(spec->at("row_count").c_str())) : (rows - r0);
		int c0 = (spec && spec->count("col_start")) ? std::max(0, std::atoi(spec->at("col_start").c_str())) : 0;
		int cc = (spec && spec->count("col_count")) ? std::max(1, std::atoi(spec->at("col_count").c_str())) : (cols - c0);
		if (spec && spec->count("cell")) {
			int cell = std::max(0, std::atoi(spec->at("cell").c_str()));
			r0 = cell / cols; rc = 1;
			c0 = cell % cols; cc = 1;
		}
		r0 = std::min(r0, rows - 1);
		c0 = std::min(c0, cols - 1);
		rc = std::min(rc, rows - r0);
		cc = std::min(cc, cols - c0);

		SDL_Color tint{255, 255, 255, 255};
		if (spec && spec->count("tint"))
			parse_hex_color(spec->at("tint"), tint);

		float scale = (spec && spec->count("scale")) ? std::max(0.1f, (float)std::atof(spec->at("scale").c_str())) : 1.0f;
		int cell_w = std::max(1, src->w / cols);
		int cell_h = std::max(1, src->h / rows);
		int target_lw = (spec && spec->count("logical_w")) ? std::atoi(spec->at("logical_w").c_str()) : 0;
		int target_lh = (spec && spec->count("logical_h")) ? std::atoi(spec->at("logical_h").c_str()) : 0;
		if (target_lw > 0 && (spec == nullptr || !spec->count("scale")))
			scale = (float)cell_w / (float)target_lw;

		std::string pc_mode = (spec && spec->count("player_color")) ? spec->at("player_color") : "auto";
		SDL_Surface *mask_src = nullptr;
		if (spec && spec->count("mask_file")) {
			mask_src = load_cached_png(spec->at("mask_file"));
		} else if (file_rel.size() > 4) {
			std::string stem = file_rel.substr(0, file_rel.size() - 4);
			mask_src = load_cached_png(stem + "_mask.png");
		}

		std::string anchor = (spec && spec->count("anchor")) ? spec->at("anchor") : "ground";
		int lw = std::max(1, (int)std::lround(cell_w / scale));
		int lh = std::max(1, (int)std::lround(cell_h / scale));
		int hx = lw / 2, hy = (int)std::lround(lh * 0.82f);
		if (anchor == "topleft" || (iid >= 50000 && iid != 50405)) { hx = 0; hy = 0; }
		else if (anchor == "center" || iid == 50405) { hx = lw / 2; hy = lh / 2; }
		else if (anchor == "footprint_1x1") { hx = lw / 2; hy = lh - 16; }
		else if (anchor == "footprint_2x2") { hx = lw / 2; hy = lh - 32; }
		else if (anchor == "footprint_3x3") { hx = lw / 2; hy = lh - 48; }
		else if (anchor == "footprint_5x5") { hx = lw / 2; hy = lh - 80; }
		if (spec && spec->count("hotspot_x")) hx = std::atoi(spec->at("hotspot_x").c_str());
		if (spec && spec->count("hotspot_y")) hy = std::atoi(spec->at("hotspot_y").c_str());

		std::vector<gfx::Surface> frames;
		std::vector<gfx::Surface> mframes;
		std::vector<std::pair<int, int>> hotspots;
		const float max_atlas_scale = 1.4f;
		const bool cap_scale = (iid < 50000 && scale > max_atlas_scale && !mask_src && !(target_lw > 0 && target_lh > 0));
		for (int r = r0; r < r0 + rc; ++r) {
			for (int c = c0; c < c0 + cc; ++c) {
				int fhx = hx, fhy = hy;
				gfx::Surface sub = crop_subrect(src, c * cell_w, r * cell_h, cell_w, cell_h, tint);
				if (target_lw > 0 && target_lh > 0 && std::abs((float)cell_w / cell_h - (float)target_lw / target_lh) > 0.08f) {
					sub = resize_bilinear(sub.get(), target_lw, target_lh);
					fhx = (int)std::lround((float)hx * (float)target_lw / (float)lw);
					fhy = (int)std::lround((float)hy * (float)target_lh / (float)lh);
					scale = 1.0f;
				} else if (cap_scale) {
					int nw = std::max(1, (int)std::lround(cell_w * (max_atlas_scale / scale)));
					int nh = std::max(1, (int)std::lround(cell_h * (max_atlas_scale / scale)));
					sub = resize_bilinear(sub.get(), nw, nh);
				}
				frames.push_back(std::move(sub));
				if (mask_src && mask_src->w == src->w && mask_src->h == src->h)
					mframes.push_back(crop_subrect(mask_src, c * cell_w, r * cell_h, cell_w, cell_h));
				hotspots.emplace_back(fhx, fhy);
			}
		}
		if (cap_scale)
			scale = max_atlas_scale;

		// Synthesize crisp multi-frame articulated animations from 1x5 (S, SW, W, NW, N) unit/fauna/ship turnarounds
		// while keeping ground shadow pinned stationary and passing through any hand-authored multi-column sheets untouched.
		if (cc == 1 && rc == 5 && frames.size() == 5 && mframes.empty() && iid < 50000) {
			enum class AnimKind {
				none, stand, move, gallop, pike_move,
				attack, cavalry_attack, pike_attack,
				work_chop, work_mine, work_build, work_forage,
				die, decay, graze, ship, roll, siege_fire
			};
			auto classify = [&](int id_i) -> AnimKind {
				// Ships
				if (id_i == 473 || id_i == 639 || id_i == 647 || id_i == 691 || id_i == 692 || id_i == 693 || id_i == 791)
					return AnimKind::ship;
				// Parked wooden siege engines don't "breathe"
				if (id_i == 417 || id_i == 420 || id_i == 421 || id_i == 9750 || id_i == 9760)
					return AnimKind::none;
				// Wheeled siege engines & chariots roll smoothly on wheels (no bipedal leg-stride!)
				if (id_i == 656 || id_i == 659 || id_i == 660 || id_i == 650 || id_i == 665 || id_i == 794 || id_i == 9751 || id_i == 9761)
					return AnimKind::roll;
				// Siege firing uses mechanical carriage recoil (no melee sword-arc!)
				if (id_i == 207 || id_i == 208 || id_i == 629 || id_i == 9752 || id_i == 9762)
					return AnimKind::siege_fire;
				// Phalanx / Hoplite / Centurion disciplined march & sarissa/spear thrust
				if (id_i == 679 || id_i == 684 || id_i == 9741)
					return AnimKind::pike_move;
				if (id_i == 221 || id_i == 9742)
					return AnimKind::pike_attack;
				// Mounted cavalry, camel, elephant & quadruped gallop (no bipedal center-split!)
				if (id_i == 651 || id_i == 661 || id_i == 662 || id_i == 663 || id_i == 666 || id_i == 669
					|| id_i == 789 || id_i == 790 || id_i == 9721 || id_i == 9731
					|| id_i == 478 || id_i == 480 || id_i == 667 || id_i == 680 || id_i == 528 || id_i == 673)
					return AnimKind::gallop;
				// Mounted melee charge attack (rigid lunge + rider slash, no horse size distortion)
				if (id_i == 210 || id_i == 211 || id_i == 216 || id_i == 227 || id_i == 760 || id_i == 761 || id_i == 9732)
					return AnimKind::cavalry_attack;
				// Dedicated native elite upgraded unit SLPs
				if (id_i == 9710 || id_i == 9720 || id_i == 9730 || id_i == 9740) return AnimKind::stand;
				if (id_i == 9711) return AnimKind::move;
				if (id_i == 9712 || id_i == 9722) return AnimKind::attack;
				if (id_i == 9713 || id_i == 9723 || id_i == 9733 || id_i == 9743 || id_i == 9753 || id_i == 9763) return AnimKind::die;
				// Fauna grazing / idle
				if (id_i == 479 || id_i == 428 || id_i == 497)
					return AnimKind::graze;
				// Worker specialized actions
				if (id_i == 625 || id_i == 627) return AnimKind::work_chop;
				if (id_i == 633) return AnimKind::work_mine;
				if (id_i == 628) return AnimKind::work_build;
				if (id_i == 632) return AnimKind::work_forage;
				// Biped Move SLPs
				if ((id_i >= 650 && id_i <= 685) || id_i == 796)
					return AnimKind::move;
				// Attack SLPs
				if ((id_i >= 202 && id_i <= 227) || id_i == 624 || id_i == 629 || id_i == 631 || id_i == 634
					|| id_i == 764 || id_i == 766)
					return AnimKind::attack;
				// Die SLPs
				if ((id_i >= 308 && id_i <= 343) || id_i == 768 || id_i == 769 || id_i == 771 || id_i == 773)
					return AnimKind::die;
				// Decay SLPs (non-carcass units lie flat)
				if (id_i >= 373 && id_i <= 402 && id_i != 386 && id_i != 392)
					return AnimKind::decay;
				// Stand / idle
				if (id_i >= 412 && id_i <= 445)
					return AnimKind::stand;
				if (id_i == 776 || id_i == 777 || id_i == 781 || id_i == 783)
					return AnimKind::stand;
				return AnimKind::none;
			};

			AnimKind ak = classify(iid);
			if (ak != AnimKind::none) {
				const int mult = (ak == AnimKind::stand) ? 2 : (ak == AnimKind::decay ? 1 : 4);
				std::vector<gfx::Surface> exp_frames;
				std::vector<std::pair<int, int>> exp_hotspots;
				exp_frames.reserve(5u * (size_t)mult);
				exp_hotspots.reserve(5u * (size_t)mult);

				auto warp_frame = [&](SDL_Surface *src_f, int face_idx, int k) -> gfx::Surface {
					int w = src_f->w, h = src_f->h;
					gfx::Surface dst = make_rgba(w, h);
					int foot_y = std::clamp((int)std::lround(hy * scale), h / 2, h - 2);
					int shad_top = std::max(0, foot_y - std::max(6, (int)(h * 0.18f)));
					auto is_ground_shadow = [&](uint8_t r, uint8_t g, uint8_t b, uint8_t a, int py) {
						return py >= shad_top && a > 0 && a < 145 && r < 45 && g < 45 && b < 45;
					};
					float ph = (float)k / (float)std::max(1, mult) * 6.2831853f;
					// Facing forward vector in screen space for S(0), SW(1), W(2), NW(3), N(4)
					static constexpr float k_fwd_x[5] = { 0.0f, -0.78f, -1.0f, -0.78f,  0.0f };
					static constexpr float k_fwd_y[5] = { 0.72f, 0.42f,  0.0f, -0.42f, -0.72f };
					float dir_x = (face_idx == 0 || face_idx == 4) ? 0.0f : -1.0f;
					float fwd_x = k_fwd_x[std::clamp(face_idx, 0, 4)];
					float fwd_y = k_fwd_y[std::clamp(face_idx, 0, 4)];

					if (ak == AnimKind::die || ak == AnimKind::decay) {
						// Progressive topple onto the ground around foot pivot (0 -> 88 deg),
						// stripping ground shadows so fallen corpses lie flush on the terrain.
						float deg = (ak == AnimKind::decay) ? 86.0f : (float)(k + 1) * (86.0f / (float)mult);
						float rad = deg * (3.14159265f / 180.0f);
						float cs = std::cos(rad), sn = std::sin(rad);
						float piv_x = w * 0.5f, piv_y = (float)foot_y;
						for (int y = 0; y < h; ++y) {
							for (int x = 0; x < w; ++x) {
								float rx = x - piv_x, ry = (y - piv_y) * 1.15f;
								int sx = (int)std::lround(piv_x + rx * cs + ry * sn);
								int sy = (int)std::lround(piv_y - rx * sn + ry * cs);
								if (sx >= 0 && sx < w && sy >= 0 && sy <= foot_y) {
									const uint32_t *srow = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(src_f->pixels) + sy * src_f->pitch);
									uint8_t r, g, b, a;
									unpack_rgba(srow[sx], r, g, b, a);
									if (a > 16 && !is_ground_shadow(r, g, b, a, sy))
										put_px(dst.get(), x, y, (uint8_t)(r * 0.85f), (uint8_t)(g * 0.82f), (uint8_t)(b * 0.80f), a);
								}
							}
						}
						return dst;
					}

					// First copy the entire pinned ground shadow band stationary (never warped or split)
					for (int y = shad_top; y < h; ++y) {
						const uint32_t *srow = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(src_f->pixels) + y * src_f->pitch);
						for (int x = 0; x < w; ++x) {
							uint8_t r, g, b, a;
							unpack_rgba(srow[x], r, g, b, a);
							if (is_ground_shadow(r, g, b, a, y))
								put_px(dst.get(), x, y, r, g, b, a);
						}
					}

					// Articulated body pixel warp keeping stance feet firmly planted on the ground
					float bob = 0.0f;
					if (ak == AnimKind::ship) bob = std::sin(ph) * 1.4f;
					else if (ak == AnimKind::roll) bob = (k % 2 == 1) ? -0.5f : 0.0f; // subtle road rumble only

					const float half_w = w * 0.5f;
					const float body_r = std::max(8.0f, std::min(half_w * 0.75f, (float)foot_y * 0.24f));

					for (int y = 0; y < h; ++y) {
						float u = std::clamp((float)(foot_y - y) / (float)std::max(1, foot_y), 0.0f, 1.0f); // 0=feet, 1=head
						for (int x = 0; x < w; ++x) {
							float off_x = 0.0f, off_y = bob;
							if (ak == AnimKind::stand) {
								// Subtle breathing in upper torso only — feet remain locked to the ground
								off_y += (k == 1 ? -0.7f : 0.0f) * u;
							} else if (ak == AnimKind::roll) {
								// Smooth wheeled carriage roll: gentle terrain rock on chassis, zero leg-scissor!
								off_y += std::sin(ph) * 0.7f * u;
							} else if (ak == AnimKind::siege_fire) {
								// Mechanical wind-up (k=0) -> launch recoil rock-back (k=1..2) -> heavy settle (k=3)
								float recoil = (k == 0) ? 0.5f : (k == 1 ? -2.2f : (k == 2 ? -3.4f : -0.8f));
								off_x += recoil * (dir_x != 0.0f ? dir_x : 0.4f) * (0.35f + 0.65f * u);
								off_y += (k == 2 ? -1.4f : (k == 1 ? -0.8f : 0.0f));
							} else if (ak == AnimKind::gallop) {
								// Volume-preserving quadruped canter/gallop: zero center-split stretch or width pulsing!
								float nx = (x - half_w) / std::max(1.0f, half_w); // [-1, +1]
								if (face_idx == 0 || face_idx == 4) {
									// Front/back view: clean vertical canter bounce + alternating hoof lift only
									off_y += -std::abs(std::sin(ph)) * 1.8f;
									if (u < 0.26f) {
										float leg_u = 1.0f - u / 0.26f;
										float side = std::clamp(-nx * 2.5f, -1.0f, 1.0f);
										off_y -= std::max(0.0f, std::sin(ph) * side) * 1.8f * leg_u;
									}
								} else {
									// Side/diagonal view: rhythmic canter suspension + gentle front/hind pitch
									off_y += -std::sin(ph) * 1.5f;
									off_y += nx * std::cos(ph) * 1.35f * std::min(1.0f, 0.35f + u);
									// Phase-offset front/hind leg swing strictly in lower leg band, smoothly zero at belly center
									if (u < 0.28f) {
										float leg_u = 1.0f - u / 0.28f;
										float front_w = std::clamp((-nx - 0.12f) / 0.45f, 0.0f, 1.0f);
										float hind_w  = std::clamp(( nx - 0.12f) / 0.45f, 0.0f, 1.0f);
										float f_s = std::sin(ph);
										float h_s = std::sin(ph + 2.35f);
										off_x += (f_s * front_w + h_s * hind_w) * 2.2f * leg_u;
										off_y -= (std::max(0.0f, f_s) * front_w + std::max(0.0f, h_s) * hind_w) * 1.6f * leg_u;
									}
								}
							} else if (ak == AnimKind::cavalry_attack) {
								// Rigid forward charge lunge + subtle rider lean (preserves horse size 100%)
								float lunge = (k == 0) ? -1.8f : (k == 1 ? 2.4f : (k == 2 ? 4.8f : 1.0f));
								off_x += lunge * fwd_x;
								off_y += lunge * fwd_y * 0.65f + (k == 1 ? -1.2f : (k == 2 ? -0.6f : 0.0f));
								if (u > 0.55f) {
									float rider_u = (u - 0.55f) / 0.45f;
									off_x += lunge * 0.35f * fwd_x * rider_u;
								}
							} else if (ak == AnimKind::pike_move) {
								// Disciplined upright phalanx march: crisp central leg stride + steady march bounce, zero torso rock!
								float march_bob = -std::abs(std::sin(ph)) * 1.7f;
								off_y += march_bob;
								float dx_c = (float)x - half_w;
								if (u < 0.36f && std::abs(dx_c) < body_r * 1.35f) {
									float leg_u = 1.0f - u / 0.36f;
									float side = std::clamp(-dx_c / std::max(3.0f, body_r * 0.45f), -1.0f, 1.0f);
									float stride = std::sin(ph) * side;
									off_x += stride * 2.3f * leg_u;
									off_y -= std::max(0.0f, stride) * 2.0f * leg_u;
								} else if (std::abs(dx_c) > body_r) {
									// Subtle pike-tip march cadence without shearing the shaft
									off_y += std::sin(ph * 2.0f) * 0.7f * std::min(1.0f, (std::abs(dx_c) - body_r) / std::max(10.0f, half_w - body_r));
								}
							} else if (ak == AnimKind::pike_attack) {
								// True 4-frame sarissa/spear thrust along facing axis (coil -> lunge -> full thrust -> recover)
								float thrust = (k == 0) ? -3.6f : (k == 1 ? 4.2f : (k == 2 ? 9.5f : 1.6f));
								float dx_c = (float)x - half_w;
								bool on_pike = std::abs(dx_c) > body_r * 0.85f && u > 0.12f;
								float body_scale = on_pike ? 1.15f : (u > 0.25f ? 0.78f : 0.35f);
								off_x += thrust * fwd_x * body_scale;
								off_y += thrust * fwd_y * body_scale * 0.75f + (k == 0 ? 0.8f : (k == 2 ? -0.6f : 0.0f));
							} else if (ak == AnimKind::move) {
								// Grounded biped stride with smooth central taper (no center seam)
								off_y += -std::abs(std::sin(ph)) * 1.4f;
								float dx_c = (float)x - half_w;
								if (u < 0.36f) {
									float leg_u = 1.0f - u / 0.36f;
									float side = std::clamp(-dx_c / std::max(3.5f, body_r * 0.5f), -1.0f, 1.0f);
									float stride = std::sin(ph) * side;
									off_x += stride * 2.4f * leg_u;
									off_y -= std::max(0.0f, stride) * 1.5f * leg_u;
								} else {
									off_x += std::sin(ph) * 0.8f * (u - 0.36f);
								}
							} else if (ak == AnimKind::graze) {
								// Unmistakable quadruped head-dip grazing cycle (frames 1..2 dip down to nibble)
								float dip = (k == 1 || k == 2) ? 1.0f : (k == 3 ? 0.4f : 0.0f);
								float head_side = (face_idx == 0) ? 1.0f : (face_idx == 4 ? 0.2f : std::clamp((float)(w * 0.65f - x) / (w * 0.55f), 0.0f, 1.0f));
								off_y += dip * head_side * u * 9.5f;
								off_x -= dip * head_side * u * 3.5f * (face_idx == 0 ? 0.0f : 1.0f);
							} else if (ak == AnimKind::attack || ak == AnimKind::work_chop || ak == AnimKind::work_mine || ak == AnimKind::work_build || ak == AnimKind::work_forage) {
								// Crisp wind-up (k=0) -> strike lunge (k=1..2) -> recovery (k=3) in all 8 directions without height distortion
								float swing = (k == 0) ? -0.75f : (k == 1 ? 0.55f : (k == 2 ? 1.15f : 0.15f));
								if (ak == AnimKind::work_forage) {
									off_y += std::max(0.0f, swing) * u * 6.5f;
									off_x += std::max(0.0f, swing) * dir_x * u * 4.0f;
								} else {
									off_x += swing * fwd_x * (2.5f + 4.5f * u);
									off_y += swing * fwd_y * (2.0f + 3.0f * u) + (k == 2 ? 1.4f : (k == 0 ? -1.4f : 0.0f));
								}
							} else if (ak == AnimKind::ship) {
								// Gentle sail billow on upper half
								off_x += std::sin(ph) * 2.0f * u;
							}

							int sx = (int)std::lround(x - off_x);
							int sy = (int)std::lround(y - off_y);
							if (sx >= 0 && sx < w && sy >= 0 && sy < h) {
								const uint32_t *srow = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(src_f->pixels) + sy * src_f->pitch);
								uint8_t r, g, b, a;
								unpack_rgba(srow[sx], r, g, b, a);
								if (a > 16 && !is_ground_shadow(r, g, b, a, sy))
									blend_px(dst.get(), x, y, r, g, b, a);
							}
						}
					}

					// Crisp weapon motion VFX on strike frame (k == 2)
					if (k == 2 && ak == AnimKind::pike_attack) {
						// Linear metallic spear-thrust flash & glint along the exact pike direction
						float tip_dist = std::min((float)w * 0.40f, 36.0f);
						float tx = half_w + fwd_x * tip_dist;
						float ty = foot_y * 0.52f + fwd_y * tip_dist * 0.65f;
						for (int s = 0; s <= 14; ++s) {
							float t = (float)s / 14.0f;
							int px = (int)std::lround(tx - fwd_x * (1.0f - t) * 14.0f);
							int py = (int)std::lround(ty - fwd_y * (1.0f - t) * 9.0f);
							uint8_t a = (uint8_t)std::clamp((int)(230.0f * t), 30, 230);
							blend_px(dst.get(), px, py, 245, 248, 255, a);
							blend_px(dst.get(), px, py + 1, 215, 230, 255, (uint8_t)(a * 0.7f));
						}
					} else if ((k == 1 || k == 2) && (ak == AnimKind::work_chop || ak == AnimKind::work_mine || ak == AnimKind::work_build || ak == AnimKind::attack || ak == AnimKind::cavalry_attack)) {
						// Crisp weapon slash arc oriented along the unit's true facing vector (all 8 directions!)
						float reach = (ak == AnimKind::cavalry_attack) ? (w * 0.24f) : (w * 0.26f);
						float cx = half_w + fwd_x * reach;
						float cy = foot_y * (ak == AnimKind::cavalry_attack ? 0.36f : 0.48f) + fwd_y * (reach * 0.65f);
						Rgb arc_c = (ak == AnimKind::work_mine) ? Rgb{255, 224, 120}
							: (ak == AnimKind::work_build ? Rgb{235, 196, 128}
							: (ak == AnimKind::work_chop ? Rgb{235, 235, 225} : Rgb{245, 248, 255}));
						float base_ang = std::atan2(fwd_y, fwd_x);
						float sweep_r = (ak == AnimKind::cavalry_attack) ? 14.0f : 12.0f;
						int s0 = (k == 1) ? -8 : -4;
						int s1 = (k == 1) ? 2 : 9;
						for (int step = s0; step <= s1; ++step) {
							float ang = base_ang + step * 0.14f;
							int px = (int)std::lround(cx + std::cos(ang) * sweep_r);
							int py = (int)std::lround(cy + std::sin(ang) * sweep_r * 0.85f);
							float fade = (k == 2) ? 1.0f : 0.65f;
							uint8_t a = (uint8_t)std::clamp((int)((225 - std::abs(step - (k == 2 ? 2 : -3)) * 18) * fade), 35, 230);
							blend_px(dst.get(), px, py, arc_c.r, arc_c.g, arc_c.b, a);
							blend_px(dst.get(), px + 1, py, arc_c.r, arc_c.g, arc_c.b, (uint8_t)(a * 0.75f));
							blend_px(dst.get(), px, py + 1, arc_c.r, arc_c.g, arc_c.b, (uint8_t)(a * 0.6f));
						}
					}
					return dst;
				};

				for (int fi = 0; fi < 5; ++fi) {
					for (int k = 0; k < mult; ++k) {
						exp_frames.push_back(warp_frame(frames[(size_t)fi].get(), fi, k));
						exp_hotspots.emplace_back(hx, hy);
					}
				}
				frames = std::move(exp_frames);
				hotspots = std::move(exp_hotspots);
			}
		}

		build_animation_from_frames(frames, mframes.empty() ? nullptr : &mframes, hotspots, scale, pc_mode, out_anim);
		return true;
	}

	// Cultural building fallback: if culture 1/2/3/4 (+44/+88/+144/+9000) is missing, clone culture 0 (+0).
	for (int off : {44, 88, 144, 9000}) {
		int base_id = iid - off;
		if (base_id >= 15 && base_id <= 57 && !is_legacy_color_overlay_slp(iid)) {
			if (find_spec(base_id, "slp") || load_cached_png("sprites/" + std::to_string(base_id) + ".png")) {
				if (try_load_animation((io::DrsId)base_id, out_anim, false))
					return true;
			}
		}
	}

	if (!synthesize_if_missing)
		return false;

	// --- Standalone Procedural Synthesis Fallbacks (zero retail files required) ---
	std::vector<gfx::Surface> frames;
	std::vector<std::pair<int, int>> hotspots;
	std::string pc_mode = "auto";

	if (is_legacy_color_overlay_slp(iid)) {
		// Merged single-layer buildings embed player color directly; stub legacy overlay SLPs as 1x1 transparent.
		frames.push_back(make_rgba(1, 1));
		hotspots.emplace_back(0, 0);
		pc_mode = "none";
	} else if (id == io::DrsId::gif_menubar0) {
		// Frame 0: 1024x20 top resource bar; Frame 1: 1024x126 bottom HUD panel.
		gfx::Surface top = make_rgba(1024, 20);
		draw_bevel_box(top.get(), 0, 0, 1024, 20, {56, 44, 30}, {132, 104, 68}, {24, 18, 12});
		const Rgb res_cols[4] = {{132, 86, 42}, {204, 72, 56}, {232, 192, 48}, {148, 152, 158}};
		const int res_xs[4] = {10, 77, 144, 212};
		for (int k = 0; k < 4; ++k)
			draw_bevel_box(top.get(), res_xs[k], 3, 16, 14, res_cols[k], {230, 215, 185}, {30, 24, 18});
		frames.push_back(std::move(top));
		hotspots.emplace_back(0, 0);

		gfx::Surface bot = make_rgba(1024, 126);
		draw_bevel_box(bot.get(), 0, 0, 1024, 126, {52, 40, 28}, {128, 98, 62}, {22, 16, 10});
		draw_bevel_box(bot.get(), 6, 5, 127, 116, {24, 20, 16}, {32, 26, 20}, {98, 76, 48});
		frames.push_back(std::move(bot));
		hotspots.emplace_back(0, 0);
		pc_mode = "none";
	} else if (id == io::DrsId::gif_menu_btn_small0 || id == io::DrsId::gif_menu_btn_medium0) {
		int bw = (id == io::DrsId::gif_menu_btn_small0) ? 72 : 108;
		gfx::Surface up = make_rgba(bw, 20), dn = make_rgba(bw, 20);
		draw_bevel_box(up.get(), 0, 0, bw, 20, {82, 62, 40}, {164, 128, 80}, {32, 22, 14});
		draw_bevel_box(dn.get(), 0, 0, bw, 20, {64, 48, 30}, {32, 22, 14}, {144, 112, 70});
		frames.push_back(std::move(up)); hotspots.emplace_back(0, 0);
		frames.push_back(std::move(dn)); hotspots.emplace_back(0, 0);
		pc_mode = "none";
	} else if (id == io::DrsId::gif_hpbar) {
		for (int i = 0; i < 26; ++i) {
			gfx::Surface hp = make_rgba(50, 7);
			draw_bevel_box(hp.get(), 0, 0, 50, 7, {24, 18, 16}, {90, 80, 65}, {12, 10, 8});
			int fill = ((25 - i) * 48) / 25;
			Rgb fc = (i < 13) ? Rgb{56, 196, 72} : (i < 20 ? Rgb{228, 184, 42} : Rgb{216, 52, 42});
			for (int y = 1; y < 6; ++y)
				for (int x = 1; x < 1 + fill; ++x)
					put_px(hp.get(), x, y, fc.r, fc.g, fc.b, 255);
			frames.push_back(std::move(hp));
			hotspots.emplace_back(0, 0);
		}
		pc_mode = "none";
	} else if (id == io::DrsId::gif_cursors) {
		gfx::Surface cur = make_rgba(24, 24);
		for (int y = 0; y < 18; ++y) {
			int w = std::min(14, (y * 3) / 4 + 1);
			for (int x = 0; x <= w; ++x) {
				bool edge = (x == 0 || x == w || y == 17);
				put_px(cur.get(), x, y, edge ? 32 : 232, edge ? 24 : 198, edge ? 14 : 124, 255);
			}
		}
		frames.push_back(std::move(cur));
		hotspots.emplace_back(0, 0);
		pc_mode = "none";
	} else if (id == io::DrsId::gif_task_icons) {
		for (int i = 0; i < 3; ++i) {
			gfx::Surface ic = make_rgba(50, 50);
			draw_bevel_box(ic.get(), 0, 0, 50, 50, {38, 32, 26}, {152, 118, 72}, {18, 14, 10});
			// Hammer / trowel build glyph + magenta corner banner
			for (int y = 4; y < 14; ++y)
				for (int x = 36; x < 46; ++x)
					put_px(ic.get(), x, y, 220, 0, 220, 255);
			for (int d = 0; d < 22; ++d)
				for (int t = -2; t <= 2; ++t)
					put_px(ic.get(), 14 + d + t, 36 - d, 168, 118, 64, 255);
			draw_bevel_box(ic.get(), 24, 10, 14, 8, {192, 196, 204}, {235, 238, 244}, {110, 114, 122});
			frames.push_back(std::move(ic));
			hotspots.emplace_back(0, 0);
		}
	} else if (id == io::DrsId::gif_moveto) {
		for (int i = 0; i < 8; ++i) {
			gfx::Surface mv = make_rgba(36, 20);
			int r = 14 - i;
			draw_iso_diamond(mv.get(), 18, 10, std::max(3, r), std::max(2, r / 2), {90, 235, 115}, {230, 255, 235}, 210);
			frames.push_back(std::move(mv));
			hotspots.emplace_back(18, 10);
		}
		pc_mode = "none";
	} else if (is_wall_shadow_slp(iid) || iid == 241) {
		for (int f = 0; f < (iid == 241 ? 1 : 3); ++f) {
			gfx::Surface sh = make_rgba(40, 22);
			draw_iso_diamond(sh.get(), 20, 11, 16, 8, {0, 0, 0}, {0, 0, 0}, 105);
			frames.push_back(std::move(sh));
			hotspots.emplace_back(20, 11);
		}
		pc_mode = "none";
	} else if (iid == 9492) {
		// Animated waving player-colored building pennant (8 frames, 20x16, magenta for auto team-color recolor)
		for (int i = 0; i < 8; ++i) {
			gfx::Surface fl = make_rgba(20, 16);
			float ph = (float)i / 8.0f * 6.2831853f;
			// Vertical wooden flagpole at x=2
			for (int y = 2; y < 15; ++y)
				put_px(fl.get(), 2, y, 88, 62, 36, 255);
			// Waving swallowtail pennant x=3..17
			for (int x = 3; x <= 17; ++x) {
				float u = (float)(x - 3) / 14.0f;
				int wy = (int)std::lround(std::sin(ph - u * 4.2f) * (1.8f * u));
				int half_h = std::max(1, (int)std::lround(3.5f * (1.0f - u * 0.55f)));
				for (int dy = -half_h; dy <= half_h; ++dy) {
					int y = 5 + wy + dy;
					float shade = 0.85f + 0.15f * std::cos(ph - u * 4.2f);
					uint8_t m = (uint8_t)std::clamp((int)(235.0f * shade), 140, 255);
					put_px(fl.get(), x, y, m, 0, m, 255);
				}
			}
			frames.push_back(std::move(fl));
			hotspots.emplace_back(2, 14);
		}
		pc_mode = "auto";
	} else if (iid == 2 || iid == 3 || iid == 4 || iid == 347 || iid == 450 || iid == 452 || iid == 491 || iid == 409 || iid == 410) {
		const bool smoke = (iid == 491);
		const bool torch = (iid == 347);
		const bool boom = (iid == 409 || iid == 410);
		int fw = torch ? 12 : (smoke ? 22 : (boom ? 48 : (iid == 452 ? 26 : 36)));
		int fh = torch ? 20 : (smoke ? 34 : (boom ? 48 : (iid == 452 ? 32 : 42)));
		int nf = (boom || torch) ? 10 : (smoke ? 12 : 8);
		for (int i = 0; i < nf; ++i) {
			gfx::Surface fx = make_rgba(fw, fh);
			float phase = (float)i / (float)nf * 6.2831853f;
			if (smoke) {
				// Soft rising translucent smoke wisps
				for (int p = 0; p < 3; ++p) {
					float t = std::fmod((float)i / (float)nf + p * 0.333f, 1.0f);
					float cx = fw * 0.5f + std::sin(phase + p * 2.1f) * (1.5f + t * 2.5f);
					float cy = fh - 4.0f - t * (fh - 10.0f);
					float rad = 2.5f + t * 5.0f;
					float alpha_scale = (1.0f - t) * std::min(1.0f, t * 4.0f) * 110.0f;
					for (int y = (int)(cy - rad - 1); y <= (int)(cy + rad + 1); ++y) {
						for (int x = (int)(cx - rad - 1); x <= (int)(cx + rad + 1); ++x) {
							float dx = (x - cx) / rad, dy = (y - cy) / rad;
							float d2 = dx * dx + dy * dy;
							if (d2 < 1.0f) {
								float a = (1.0f - d2) * (1.0f - d2) * alpha_scale;
								blend_px(fx.get(), x, y, 185, 180, 172, (uint8_t)std::clamp(a, 0.0f, 180.0f));
							}
						}
					}
				}
			} else if (boom) {
				// Expanding radial explosion burst
				float t = (float)i / (float)(nf - 1);
				float rad = 5.0f + t * (fw * 0.42f);
				float fade = 1.0f - t * t;
				for (int y = 0; y < fh; ++y) {
					for (int x = 0; x < fw; ++x) {
						float dx = x - fw * 0.5f, dy = y - fh * 0.55f;
						float dist = std::sqrt(dx * dx + dy * dy);
						if (dist < rad) {
							float u = dist / rad;
							float a = (1.0f - u * u) * fade * 235.0f;
							uint8_t r = 255;
							uint8_t g = (uint8_t)std::clamp((1.0f - u * 0.75f) * 240.0f, 50.0f, 250.0f);
							uint8_t b = (uint8_t)std::clamp((1.0f - u * 1.4f) * 180.0f, 15.0f, 190.0f);
							blend_px(fx.get(), x, y, r, g, b, (uint8_t)std::clamp(a, 0.0f, 245.0f));
						}
					}
				}
			} else {
				// Tapered multi-tongue flickering flame (delicate torch for 347, roaring fire for damage SLPs)
				int tongues = torch ? 1 : (iid == 452 ? 2 : 3);
				for (int tg = 0; tg < tongues; ++tg) {
					float ox = (tongues == 1) ? 0.0f : (tg - (tongues - 1) * 0.5f) * (fw * 0.24f);
					float h_mul = (tg == tongues / 2) ? 1.0f : 0.78f;
					float base_w = torch ? 2.8f : (fw * 0.19f);
					float flame_h = (torch ? 11.5f : (fh * 0.68f)) * h_mul;
					float sway = std::sin(phase + tg * 2.0f) * (torch ? 1.0f : 2.2f);
					float pulse = 1.0f + 0.12f * std::sin(phase * 2.0f + tg * 1.7f);
					flame_h *= pulse;
					for (int y = 0; y < fh; ++y) {
						float h_from_bot = (float)(fh - 3 - y);
						if (h_from_bot < -1.0f || h_from_bot > flame_h + 2.0f)
							continue;
						float v = std::clamp(h_from_bot / flame_h, 0.0f, 1.0f);
						// Tear-drop taper: widest near bottom (v~0.2), sharp wispy tip at v=1
						float half_w = base_w * std::pow(1.0f - v, 0.72f) * (0.65f + 0.65f * std::sin(std::min(1.0f, v * 2.5f) * 1.5707f));
						if (half_w < 0.4f)
							continue;
						float cx = fw * 0.5f + ox + sway * v * v;
						for (int x = (int)(cx - half_w - 2); x <= (int)(cx + half_w + 2); ++x) {
							float dx = std::abs(x - cx) / (half_w + 0.6f);
							if (dx >= 1.25f)
								continue;
							float core = std::max(0.0f, 1.0f - dx * dx);
							float tip_fade = 1.0f - std::pow(v, 2.2f);
							float alpha = core * tip_fade * (torch ? 235.0f : 225.0f);
							if (alpha < 6.0f)
								continue;
							// White-hot core at base -> bright gold -> warm orange-red edge/tip
							float heat = core * (1.0f - v * 0.78f);
							uint8_t r = 255;
							uint8_t g = (uint8_t)std::clamp(75.0f + heat * 180.0f, 60.0f, 255.0f);
							uint8_t b = (uint8_t)std::clamp((heat - 0.55f) * 320.0f, 10.0f, 195.0f);
							blend_px(fx.get(), x, y, r, g, b, (uint8_t)std::clamp(alpha, 0.0f, 240.0f));
						}
					}
					// Occasional tiny rising spark ember above the flame tip
					int sx = (int)std::round(fw * 0.5f + ox + std::sin(phase * 1.5f + tg) * 2.0f);
					int sy = (int)std::round(fh - 4.0f - flame_h - std::fmod((float)i * 1.3f + tg * 3.0f, 4.0f));
					blend_px(fx.get(), sx, sy, 255, 210, 90, 175);
				}
			}
			frames.push_back(std::move(fx));
			hotspots.emplace_back(fw / 2, fh - 3);
		}
		pc_mode = "none";
	} else if (iid == 481 || iid == 622 || iid == 458 || iid == 594) {
		// Gold (481), Stone (622), Fish (458 shore, 594 deep)
		const bool fish = (iid == 458 || iid == 594);
		if (fish) {
			const bool shore = (iid == 458);
			const int fw = shore ? 64 : 72, fh = shore ? 42 : 48;
			const int nf = 8;
			for (int i = 0; i < nf; ++i) {
				gfx::Surface rs = make_rgba(fw, fh);
				float phase = (float)i / (float)nf * 6.2831853f;
				// Pale patch of churned water, so a school stands out from plain water at a glance
				for (int y = 0; y < fh; ++y) {
					for (int x = 0; x < fw; ++x) {
						float dx = (x - fw * 0.5f) / (fw * 0.44f);
						float dy = (y - fh * 0.52f) / (fh * 0.40f);
						float d = dx * dx + dy * dy;
						if (d < 1.0f)
							blend_px(rs.get(), x, y, 150, 222, 232, (uint8_t)((1.0f - d) * 105.0f));
					}
				}
				// Translucent concentric water ripple rings (no blocky diamond!)
				for (int ring = 0; ring < 2; ++ring) {
					float t = std::fmod((float)i / (float)nf + ring * 0.5f, 1.0f);
					float rx = 5.0f + t * (fw * 0.34f);
					float ry = rx * 0.48f;
					float alpha = (1.0f - t) * std::min(1.0f, t * 4.0f) * 190.0f;
					for (int y = 0; y < fh; ++y) {
						for (int x = 0; x < fw; ++x) {
							float dx = (x - fw * 0.5f) / rx;
							float dy = (y - fh * 0.52f) / ry;
							float d = std::abs(std::sqrt(dx * dx + dy * dy) - 1.0f);
							if (d < 0.14f) {
								uint8_t a = (uint8_t)std::clamp((1.0f - d / 0.14f) * alpha, 0.0f, 190.0f);
								blend_px(rs.get(), x, y, 235, 250, 252, a);
							}
						}
					}
				}
				// Silver fish with a dark outline circling at the water surface
				int nfish = shore ? 3 : 4;
				const float len = shore ? 7.0f : 8.0f, wid = shore ? 2.9f : 3.2f;
				for (int f = 0; f < nfish; ++f) {
					float ang = phase + f * (6.2831853f / nfish);
					float cx = fw * 0.5f + std::cos(ang) * (fw * 0.25f);
					float cy = fh * 0.52f + std::sin(ang) * (fh * 0.24f);
					float tx = -std::sin(ang), ty = std::cos(ang) * 0.6f;
					float tl = std::max(0.01f, std::sqrt(tx * tx + ty * ty));
					tx /= tl;
					ty /= tl;
					for (int y = 0; y < fh; ++y) {
						for (int x = 0; x < fw; ++x) {
							float dx = x - cx, dy = y - cy;
							float u = dx * tx + dy * ty, v = -dx * ty + dy * tx;
							// signed distance in pixels (negative is inside) to the body and the tail fin
							float body = (std::sqrt((u * u) / (len * len) + (v * v) / (wid * wid)) - 1.0f) * wid;
							float back = -u - len * 0.75f;
							float tail = std::max({ -back, back - 4.5f, std::fabs(v) - 0.6f - back * 0.75f });
							float d = std::min(body, tail);
							if (d >= 1.3f)
								continue;
							if (d > 0.0f) {
								blend_px(rs.get(), x, y, 14, 40, 62, (uint8_t)(std::min(1.0f, 1.3f - d) * 235.0f));
							} else if (body < 0.0f && dy < -0.6f) {
								blend_px(rs.get(), x, y, 96, 148, 176, 255); // back
							} else {
								blend_px(rs.get(), x, y, 226, 240, 246, 255); // silver belly
							}
						}
					}
				}
				frames.push_back(std::move(rs));
				hotspots.emplace_back(fw / 2, fh / 2);
			}
		} else {
			Rgb rc = (iid == 481) ? Rgb{226, 184, 44} : Rgb{154, 158, 166};
			for (int i = 0; i < 4; ++i) {
				gfx::Surface rs = make_rgba(48, 32);
				draw_iso_diamond(rs.get(), 24, 18, 18, 10, rc, {70, 64, 54}, 255);
				frames.push_back(std::move(rs));
				hotspots.emplace_back(24, 18);
			}
		}
		pc_mode = "none";
	} else {
		// Distinguish buildings vs units by checking building_slps(true).
		static const std::set<int> bld_set = building_slps(true);
		if (bld_set.count(iid)) {
			const bool is_wall_id = (iid == 599 || iid == 256 || (iid - 0) == 25 || (iid - 0) == 23
				|| (iid - 44) == 25 || (iid - 44) == 23 || (iid - 88) == 25 || (iid - 88) == 23
				|| (iid - 144) == 25 || (iid - 144) == 23);
			const bool is_wonder_id = (iid == 33 || iid == 77 || iid == 121 || iid == 177 || iid == 302);
			int span = is_wall_id ? 1 : (is_wonder_id ? 5 : ((iid == 218 || iid == 489 || iid == 258 || iid == 593 || iid == 688 || (iid % 44 == 21) || (iid % 44 == 31)) ? 2 : 3));
			int bw = span * 60, bh = span * 32 + 38;
			int nf = is_wall_id ? 3 : 3;
			for (int f = 0; f < nf; ++f) {
				gfx::Surface bs = make_rgba(bw, bh);
				int cx = bw / 2, cy = bh - span * 16;
				Rgb stone = {(uint8_t)(162 + (iid % 3) * 14), (uint8_t)(142 + (f * 8)), 112};
				draw_iso_diamond(bs.get(), cx, cy, span * 28, span * 14, stone, {86, 72, 54});
				// Extrude building walls + magenta player-color roof trim
				int wall_h = is_wall_id ? 22 : (20 + f * 5);
				for (int y = cy - wall_h; y < cy; ++y)
					for (int x = cx - span * 18; x <= cx + span * 18; ++x)
						put_px(bs.get(), x, y, (x < cx) ? stone.r : (uint8_t)(stone.r * 0.8f), (x < cx) ? stone.g : (uint8_t)(stone.g * 0.8f), (x < cx) ? stone.b : (uint8_t)(stone.b * 0.8f), 255);
				draw_iso_diamond(bs.get(), cx, cy - wall_h, span * 20, span * 10, {215, 0, 215}, {120, 0, 120});
				frames.push_back(std::move(bs));
				hotspots.emplace_back(cx, cy);
			}
		} else {
			// Unit 5-facing turnaround fallback (5 frames: S, SW, W, NW, N) with magenta player tunic
			const bool sail_slp = (iid == 583 || iid == 584);
			int faces = (iid == 693 || iid == 694 || iid == 584) ? 9 : 5;
			for (int face = 0; face < faces; ++face) {
				gfx::Surface us = make_rgba(40, 48);
				blend_px(us.get(), 20, 41, 0, 0, 0, 110);
				draw_iso_diamond(us.get(), 20, 41, 9, 4, {0, 0, 0}, {0, 0, 0}, 105);
				// Body / hull in magenta player color (or ivory for sails)
				for (int y = 18; y < 38; ++y) {
					for (int x = 13; x < 27; ++x) {
						uint8_t shade = (uint8_t)std::clamp(235 - (x - 13) * 7, 110, 250);
						if (sail_slp)
							put_px(us.get(), x, y - 6, shade, (uint8_t)(shade - 8), (uint8_t)(shade - 22), 255);
						else
							put_px(us.get(), x, y, shade, 0, shade, 255);
					}
				}
				// Head + facing direction indicator
				if (!sail_slp) {
					for (int y = 10; y < 18; ++y)
						for (int x = 16; x < 24; ++x)
							put_px(us.get(), x, y, 224, 182, 142, 255);
					int dx = (face == 1 || face == 2 || face == 3) ? -5 : 0;
					int dy = (face == 0) ? 4 : (face == 4 ? -4 : 0);
					draw_bevel_box(us.get(), 18 + dx, 22 + dy, 5, 10, {188, 194, 204}, {235, 240, 248}, {92, 96, 104});
				}
				frames.push_back(std::move(us));
				hotspots.emplace_back(20, 40);
			}
			if (sail_slp) pc_mode = "none";
		}
	}

	build_animation_from_frames(frames, nullptr, hotspots, 1.0f, pc_mode, out_anim);
	return true;
}

bool NativeAssetAdapter::try_load_image(io::DrsId id, gfx::Image &out_img, bool synthesize_if_missing) {
	if (!active)
		return false;

	Animation anim;
	if (try_load_animation(id, anim, false) && anim.image_count > 0) {
		out_img = std::move(anim.images[0]);
		return true;
	}

	if (!synthesize_if_missing)
		return false;

	if (id == io::DrsId::img_editor) {
		out_img.surface = make_rgba(512, 384);
		draw_bevel_box(out_img.surface.get(), 0, 0, 512, 26, {58, 44, 30}, {132, 102, 64}, {22, 16, 10});
		draw_bevel_box(out_img.surface.get(), 0, 312, 512, 72, {58, 44, 30}, {132, 102, 64}, {22, 16, 10});
		out_img.hotspot_x = out_img.hotspot_y = 0;
		out_img.pixel_scale = 0.5f; // logical 1024x768
		return true;
	}
	if (id == io::DrsId::img_dialog0) {
		out_img.surface = make_rgba(80, 138);
		draw_bevel_box(out_img.surface.get(), 0, 0, 80, 138, {214, 194, 156}, {228, 210, 174}, {188, 168, 130});
		out_img.hotspot_x = out_img.hotspot_y = 0;
		return true;
	}
	if (id == io::DrsId::bld_debris) {
		out_img.surface = make_rgba(128, 68);
		draw_iso_diamond(out_img.surface.get(), 64, 36, 54, 26, {96, 82, 66}, {58, 48, 38});
		out_img.hotspot_x = 64; out_img.hotspot_y = 36;
		compute_logical_mask(out_img.surface.get(), 1.0f, out_img.mask);
		return true;
	}
	if (id == io::DrsId::ent_berries) {
		out_img.surface = make_rgba(38, 32);
		draw_iso_diamond(out_img.surface.get(), 19, 20, 15, 10, {56, 138, 48}, {34, 88, 28});
		put_px(out_img.surface.get(), 16, 17, 215, 42, 52, 255);
		put_px(out_img.surface.get(), 22, 19, 215, 42, 52, 255);
		put_px(out_img.surface.get(), 19, 22, 215, 42, 52, 255);
		out_img.hotspot_x = 19; out_img.hotspot_y = 25;
		compute_logical_mask(out_img.surface.get(), 1.0f, out_img.mask);
		return true;
	}
	// Trees / stumps
	const bool stump = (id == io::DrsId::ent_decay_tree || id == io::DrsId::ent_dead_tree1 || id == io::DrsId::ent_dead_tree2);
	if (stump) {
		out_img.surface = make_rgba(28, 22);
		draw_iso_diamond(out_img.surface.get(), 14, 14, 9, 5, {116, 82, 48}, {68, 46, 26});
		out_img.hotspot_x = 14; out_img.hotspot_y = 15;
	} else {
		const bool palm = ((int)id >= 463 && (int)id <= 466);
		out_img.surface = make_rgba(56, 68);
		draw_iso_diamond(out_img.surface.get(), 28, 58, 12, 6, {0, 0, 0}, {0, 0, 0}, 95);
		for (int y = 26; y < 58; ++y)
			for (int x = 25; x < 31; ++x)
				put_px(out_img.surface.get(), x, y, 118, 82, 46, 255);
		Rgb foliage = palm ? Rgb{86, 158, 54} : Rgb{48, 126, 46};
		for (int y = 6; y < 34; ++y)
			for (int x = 10; x < 46; ++x)
				if ((x - 28) * (x - 28) + (y - 20) * (y - 20) * 2 <= 260)
					put_px(out_img.surface.get(), x, y, foliage.r, foliage.g, foliage.b, 255);
		out_img.hotspot_x = 28; out_img.hotspot_y = 58;
	}
	compute_logical_mask(out_img.surface.get(), 1.0f, out_img.mask);
	return true;
}

bool NativeAssetAdapter::load_terrain_sets(
	Animation &trn_desert,
	Animation &trn_grass,
	Animation &trn_water,
	Animation &trn_deepwater,
	Animation &trn_water_desert,
	Animation &trn_desert_overlay,
	Animation &trn_water_overlay,
	bool force_if_no_files
) {
	if (!active)
		return false;

	// Allow individual SLP overrides if specified, otherwise auto-synthesize all 262 tiles from 4 flat square textures!
	SDL_Surface *atlas = load_cached_png("terrain/atlas.png");
	SDL_Surface *s_des = load_cached_png("terrain/desert.png");
	SDL_Surface *s_grs = load_cached_png("terrain/grass.png");
	SDL_Surface *s_wat = load_cached_png("terrain/water.png");
	SDL_Surface *s_dpw = load_cached_png("terrain/deepwater.png");

	if (!atlas && !s_des && !s_grs && !s_wat && !s_dpw && !force_if_no_files)
		return false;

	gfx::Surface tex[4] = {make_rgba(1,1), make_rgba(1,1), make_rgba(1,1), make_rgba(1,1)};
	if (atlas && atlas->w >= 64 && atlas->h >= 64) {
		int hw = atlas->w / 2, hh = atlas->h / 2;
		tex[0] = crop_subrect(atlas, 0, 0, hw, hh);
		tex[1] = crop_subrect(atlas, hw, 0, hw, hh);
		tex[2] = crop_subrect(atlas, 0, hh, hw, hh);
		tex[3] = crop_subrect(atlas, hw, hh, hw, hh);
	} else {
		SDL_Surface *given[4] = {s_des, s_grs, s_wat, s_dpw};
		const Rgb cols[4] = {{212, 178, 118}, {86, 146, 58}, {52, 138, 176}, {26, 78, 128}};
		for (int k = 0; k < 4; ++k) {
			if (given[k]) {
				tex[k] = crop_subrect(given[k], 0, 0, given[k]->w, given[k]->h);
			} else {
				siv::PerlinNoise pn(1337u + (unsigned)k * 977u);
				tex[k] = make_rgba(128, 128);
				for (int y = 0; y < 128; ++y) {
					for (int x = 0; x < 128; ++x) {
						// Tileable octave noise variation
						float n = (float)pn.octave2D_01(x * 0.09, y * 0.09, 3);
						float m = 0.84f + 0.32f * n;
						put_px(tex[k].get(), x, y,
							(uint8_t)std::clamp((int)(cols[k].r * m), 0, 255),
							(uint8_t)std::clamp((int)(cols[k].g * m), 0, 255),
							(uint8_t)std::clamp((int)(cols[k].b * m), 0, 255), 255);
					}
				}
			}
		}
	}

	auto sample_tex = [&](int kind, int x, int y, float shade = 1.0f) -> Rgb {
		SDL_Surface *t = tex[kind].get();
		int tx = ((x % t->w) + t->w) % t->w;
		int ty = ((y % t->h) + t->h) % t->h;
		const uint32_t *row = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(t->pixels) + ty * t->pitch);
		uint8_t r, g, b, a;
		unpack_rgba(row[tx], r, g, b, a);
		return Rgb{
			(uint8_t)std::clamp((int)std::lround(r * shade), 0, 255),
			(uint8_t)std::clamp((int)std::lround(g * shade), 0, 255),
			(uint8_t)std::clamp((int)std::lround(b * shade), 0, 255),
		};
	};

	// Cut 65x33 flat & 65x49 analytically-sheared hill-slope isometric diamonds!
	auto build_land_or_water = [&](int kind, unsigned count, bool with_slopes, Animation &out) {
		std::vector<gfx::Surface> frames;
		std::vector<std::pair<int, int>> hotspots;
		for (unsigned idx = 0; idx < count; ++idx) {
			// Subtle tile variation via tiny brightness shift instead of jarring UV jumps across seamless dunes/waves.
			float var_shade = (idx < 9) ? (0.97f + 0.015f * (float)(idx % 5)) : 1.0f;
			// Vertex height offsets (top, right, bottom, left) in pixels (negative = raised by 16px)
			int vt = 0, vr = 0, vb = 0, vl = 0;
			float shade = var_shade;
			int hy = 0;
			if (with_slopes && idx >= 9) {
				// Matches slope indices used by Terrain::smooth_slopes() and hotspot_y patch in legacy.cpp!
				switch (idx) {
				case 9:  vb = 0; vl = -16; vt = -16; vr = -16; shade = 1.08f; break;
				case 10: vt = -16; vr = 0; vb = 0; vl = 0; hy = 16; shade = 1.14f; break;
				case 11: vr = -16; vb = 0; vl = 0; vt = 0; shade = 0.88f; break;
				case 12: vl = -16; vt = 0; vr = 0; vb = 0; shade = 1.12f; break;
				case 14: vt = -16; vl = -16; vr = 0; vb = 0; hy = 16; shade = 1.16f; break;
				case 16: vt = -16; vr = -16; vl = 0; vb = 0; hy = 16; shade = 0.92f; break;
				case 22: vt = -16; vl = -16; vr = -16; vb = 0; hy = 16; shade = 1.05f; break;
				case 23: vb = 16; vt = 0; vl = 0; vr = 0; hy = 16; shade = 0.84f; break;
				default: break;
				}
			}

			int min_y = std::min({0, vt, 16 + vl, 16 + vr, 32 + vb});
			int max_y = std::max({32, vt, 16 + vl, 16 + vr, 32 + vb});
			int th = (max_y - min_y) + 1;
			gfx::Surface tile = make_rgba(65, th);

			// Iterate canonical diamond (u, v) in [0, 1]^2 and bilinearly interpolate sheared screen Y
			for (int dy = 0; dy < 33; ++dy) {
				int half = 16 - std::abs(dy - 16);
				int x0 = 32 - half * 2, x1 = 32 + half * 2;
				for (int dx = x0; dx <= x1; ++dx) {
					float nx = (dx - 32.0f) / 32.0f;
					float ny = (dy - 16.0f) / 16.0f;
					// Isometric UV in [0, 1]^2: top=(0,0), right=(1,0), left=(0,1), bottom=(1,1)
					float u = std::clamp(0.5f * (nx + ny + 1.0f), 0.0f, 1.0f);
					float v = std::clamp(0.5f * (ny - nx + 1.0f), 0.0f, 1.0f);
					float elev_off = (1.0f - u) * (1.0f - v) * vt
						+ u * (1.0f - v) * vr
						+ (1.0f - u) * v * vl
						+ u * v * vb;
					int sy = (int)std::lround(dy + elev_off) - min_y;
					Rgb c = sample_tex(kind, dx, dy, shade);
					put_px(tile.get(), dx, sy, c.r, c.g, c.b, 255);
					// Fill 1px vertical stretch gaps on steep upward slopes
					if (sy + 1 < th)
						blend_px(tile.get(), dx, sy + 1, c.r, c.g, c.b, 255);
				}
			}
			frames.push_back(std::move(tile));
			hotspots.emplace_back(0, hy - min_y);
		}
		build_animation_from_frames(frames, nullptr, hotspots, 1.0f, "none", out);
	};

	build_land_or_water(0, 25, true, trn_desert);
	build_land_or_water(1, 25, true, trn_grass);
	build_land_or_water(2, 20, false, trn_water);
	build_land_or_water(3, 20, false, trn_deepwater);

	// Shore transitions (trn_water_desert: 36 frames; active indices 0..11 in Terrain::smooth_water).
	// Uses a C0-continuous Euclidean signed-distance field d (0=water edge/corner, 1=land) so straight
	// edges (8..11), inner headlands (0..3), and outer coves (4..7) all meet seamlessly at d = 0.50.
	{
		std::vector<gfx::Surface> frames;
		std::vector<std::pair<int, int>> hotspots;
		for (int idx = 0; idx < 36; ++idx) {
			gfx::Surface tile = make_rgba(65, 33);
			for (int dy = 0; dy < 33; ++dy) {
				int half = 16 - std::abs(dy - 16);
				for (int dx = 32 - half * 2; dx <= 32 + half * 2; ++dx) {
					float nx = (dx - 32.0f) / 32.0f;
					float ny = (dy - 16.0f) / 16.0f;
					// Screen tilepos(x,y): +x is bottom-right (fx->1), +y is top-right (fy->1).
					float fx = std::clamp(0.5f * (nx + ny + 1.0f), 0.0f, 1.0f);
					float fy = std::clamp(0.5f * (nx - ny + 1.0f), 0.0f, 1.0f);
					// d = distance from water into land; d < 0.50 is water, d > 0.50 is sand
					float d = 1.0f;
					switch (idx) {
					// Inner corners (water on 2 adjacent edges, land at opposite corner)
					case 0:  d = 1.0f - std::hypot(1.0f - fx, 1.0f - fy); break; // nn[1](x-1) & nn[3](y-1)
					case 1:  d = 1.0f - std::hypot(1.0f - fx, fy); break;        // nn[1](x-1) & nn[0](y+1)
					case 2:  d = 1.0f - std::hypot(fx, 1.0f - fy); break;        // nn[2](x+1) & nn[3](y-1)
					case 3:  d = 1.0f - std::hypot(fx, fy); break;               // nn[2](x+1) & nn[0](y+1)
					// Outer corners (water at 1 diagonal corner -> smooth rounded cove)
					case 4:  d = std::hypot(fx, fy); break;                      // fdn[2](-1,-1)
					case 5:  d = std::hypot(fx, 1.0f - fy); break;               // fdn[0](-1,+1)
					case 6:  d = std::hypot(1.0f - fx, fy); break;               // fdn[3](+1,-1)
					case 7:  d = std::hypot(1.0f - fx, 1.0f - fy); break;        // fdn[1](+1,+1)
					// Straight edges (water on 1 cardinal neighbor)
					case 8:  d = fx; break;                                      // nn[1](x-1)
					case 9:  d = 1.0f - fx; break;                               // nn[2](x+1)
					case 10: d = fy; break;                                      // nn[3](y-1)
					case 11: d = 1.0f - fy; break;                               // nn[0](y+1)
					default: d = 0.65f; break;
					}
					// Subtle organic shoreline ripple (zero at tile edges so seams stay 100% continuous)
					float edge_env = 4.0f * fx * (1.0f - fx) * 4.0f * fy * (1.0f - fy);
					float wobble = 0.035f * std::sin(fx * 9.0f + fy * 7.0f) * edge_env;
					float ds = d + wobble;

					// Smooth transition: pure water (ds<=0.34) -> shallow water/wet sand blend -> damp sand -> dry sand (ds>=0.70)
					float land = std::clamp((ds - 0.34f) / 0.24f, 0.0f, 1.0f);
					land = land * land * (3.0f - 2.0f * land); // smoothstep
					Rgb cs = sample_tex(0, dx, dy);
					Rgb cw = sample_tex(2, dx, dy);

					// Wet-sand darkening right along the waterline (natural damp beach, no harsh white stripe!)
					float wet = std::exp(-std::pow((ds - 0.56f) / 0.11f, 2.0f));
					float s_mul = 1.0f - 0.16f * wet;
					float sr = cs.r * s_mul, sg = cs.g * s_mul, sb = cs.b * s_mul;

					// Very subtle frothy water sheen (max +18 brightness, organic, never solid white)
					float sheen = std::exp(-std::pow((ds - 0.45f) / 0.045f, 2.0f)) * (0.5f + 0.5f * std::sin(dx * 0.55f + dy * 0.7f));
					uint8_t r = (uint8_t)std::clamp((int)std::lround(cw.r * (1.0f - land) + sr * land + sheen * 16.0f), 0, 255);
					uint8_t g = (uint8_t)std::clamp((int)std::lround(cw.g * (1.0f - land) + sg * land + sheen * 20.0f), 0, 255);
					uint8_t b = (uint8_t)std::clamp((int)std::lround(cw.b * (1.0f - land) + sb * land + sheen * 18.0f), 0, 255);
					put_px(tile.get(), dx, dy, r, g, b, 255);
				}
			}
			frames.push_back(std::move(tile));
			hotspots.emplace_back(0, 0);
		}
		build_animation_from_frames(frames, nullptr, hotspots, 1.0f, "none", trn_water_desert);
	}

	// Edge blend overlays (trn_desert_overlay = sand fringe; trn_water_overlay = shallow water fringe; frames 0..3 active)
	auto build_overlay = [&](int tex_kind, Animation &out) {
		std::vector<gfx::Surface> frames;
		std::vector<std::pair<int, int>> hotspots;
		for (int idx = 0; idx < 4; ++idx) {
			gfx::Surface tile = make_rgba(65, 33);
			for (int dy = 0; dy < 33; ++dy) {
				int half = 16 - std::abs(dy - 16);
				for (int dx = 32 - half * 2; dx <= 32 + half * 2; ++dx) {
					float nx = (dx - 32.0f) / 32.0f;
					float ny = (dy - 16.0f) / 16.0f;
					float fx = std::clamp(0.5f * (nx + ny + 1.0f), 0.0f, 1.0f);
					float fy = std::clamp(0.5f * (nx - ny + 1.0f), 0.0f, 1.0f);
					// fix_grass_desert bits: 0=nn[1](x-1), 1=nn[0](y+1), 2=nn[3](y-1), 3=nn[2](x+1)
					float edge = (idx == 0) ? (1.0f - fx) : (idx == 1 ? fy : (idx == 2 ? (1.0f - fy) : fx));
					if (edge > 0.62f) {
						uint8_t a = (uint8_t)std::clamp((int)((edge - 0.62f) / 0.38f * 235.0f), 0, 235);
						Rgb c = sample_tex(tex_kind, dx + idx * 19, dy + idx * 11);
						put_px(tile.get(), dx, dy, c.r, c.g, c.b, a);
					}
				}
			}
			frames.push_back(std::move(tile));
			hotspots.emplace_back(0, 0);
		}
		build_animation_from_frames(frames, nullptr, hotspots, 1.0f, "none", out);
	};

	build_overlay(0, trn_desert_overlay);
	build_overlay(2, trn_water_overlay);
	return true;
}

static gfx::Surface frame_icon_50x50(SDL_Surface *subject, Rgb bg_tint, bool add_player_pennant) {
	gfx::Surface ic = make_rgba(50, 50);
	draw_bevel_box(ic.get(), 0, 0, 50, 50, bg_tint, {164, 132, 84}, {20, 16, 12});
	if (add_player_pennant) {
		for (int y = 3; y < 14; ++y)
			for (int x = 36; x < 47; ++x)
				if (x - 36 >= y - 3)
					put_px(ic.get(), x, y, (uint8_t)(235 - (y - 3) * 8), 0, (uint8_t)(235 - (y - 3) * 8), 255);
	}
	if (subject && subject->w > 1 && subject->h > 1) {
		float scale = std::min(42.0f / subject->w, 42.0f / subject->h);
		int dw = std::max(1, (int)std::lround(subject->w * scale));
		int dh = std::max(1, (int)std::lround(subject->h * scale));
		gfx::Surface scaled = resize_bilinear(subject, dw, dh);
		int ox = (50 - dw) / 2, oy = (50 - dh) / 2;
		for (int y = 0; y < dh; ++y) {
			const uint32_t *srow = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(scaled->pixels) + y * scaled->pitch);
			for (int x = 0; x < dw; ++x) {
				uint8_t r, g, b, a;
				unpack_rgba(srow[x], r, g, b, a);
				blend_px(ic.get(), ox + x, oy + y, r, g, b, a);
			}
		}
	}
	return ic;
}

void NativeAssetAdapter::derive_missing_icons(
	const std::map<io::DrsId, Animation*> &loaded_anims,
	const std::map<io::DrsId, gfx::Image*> &loaded_imgs,
	Animation (&building_icons)[5],
	bool (&has_bld_icons)[5],
	Animation &unit_icons,
	bool &has_unit_icons,
	Animation &tech_icons,
	bool &has_tech_icons
) {
	if (!active)
		return;

	auto find_surf = [&](io::DrsId id, unsigned pref_frame) -> SDL_Surface* {
		if (auto it = loaded_anims.find(id); it != loaded_anims.end() && it->second && it->second->image_count > 0) {
			unsigned f = std::min(pref_frame, it->second->image_count - 1);
			// If dynamic, player 1 (Blue) starts at index image_count; grab frame from slot 1 or 0
			return it->second->images[f].surface.get();
		}
		if (auto it = loaded_imgs.find(id); it != loaded_imgs.end() && it->second && it->second->surface)
			return it->second->surface.get();
		return nullptr;
	};

	if (!has_unit_icons) {
		std::vector<gfx::Surface> frames;
		frames.reserve(61);
		std::vector<std::pair<int, int>> hotspots(61, {0, 0});
		for (int i = 0; i < 61; ++i)
			frames.push_back(frame_icon_50x50(nullptr, {36, 32, 28}, true));

		for (const EntityInfo &ei : entity_info) {
			if (is_building(ei.type) || ei.icon >= 61)
				continue;
			SDL_Surface *subj = nullptr;
			if (is_resource(ei.type)) {
				if (ei.type == EntityType::berries) subj = find_surf(io::DrsId::ent_berries, 0);
				else if (ei.type == EntityType::gold) subj = find_surf(io::DrsId::gif_gold, 0);
				else if (ei.type == EntityType::stone) subj = find_surf(io::DrsId::gif_stone, 0);
				else if (is_tree(ei.type)) subj = find_surf(io::DrsId::ent_grass_tree1, 0);
				else if (is_fish(ei.type)) subj = find_surf(io::DrsId::gif_fish, 0);
			} else {
				io::DrsId icon_slp = io::DrsId::ent_berries;
				bool has_icon_slp = false;
				// Match dedicated native elite upgrade SLPs so HUD buttons & portraits reflect each upgraded tier.
				switch (ei.type) {
				case EntityType::long_swordsman:     icon_slp = (io::DrsId)9710; has_icon_slp = true; break;
				case EntityType::heavy_horse_archer: icon_slp = (io::DrsId)9720; has_icon_slp = true; break;
				case EntityType::cataphract:         icon_slp = (io::DrsId)9730; has_icon_slp = true; break;
				case EntityType::centurion:          icon_slp = (io::DrsId)9740; has_icon_slp = true; break;
				case EntityType::helepolis:          icon_slp = (io::DrsId)9750; has_icon_slp = true; break;
				case EntityType::heavy_catapult:     icon_slp = (io::DrsId)9760; has_icon_slp = true; break;
				default: break;
				}
				if (!has_icon_slp) {
					for (const EntityImgInfo &ii : entity_img_info) {
						if (ii.type == ei.type) {
							icon_slp = ii.slp_alive;
							has_icon_slp = true;
							break;
						}
					}
				}
				if (has_icon_slp) {
					// Face 1 (SW) is the classic RTS 3/4 portrait angle
					auto ait = loaded_anims.find(icon_slp);
					unsigned sw_frame = (ait != loaded_anims.end() && ait->second && ait->second->image_count >= 5)
						? (ait->second->image_count / 5) : 0u;
					subj = find_surf(icon_slp, sw_frame);
				}
			}
			if (subj)
				frames[ei.icon] = frame_icon_50x50(subj, {34, 38, 44}, !is_resource(ei.type));
		}
		build_animation_from_frames(frames, nullptr, hotspots, 1.0f, "auto", unit_icons);
		has_unit_icons = true;
	}

	static const unsigned culture_rep_civ[5] = {0, 1, 2, 9, 12}; // Egyptian, Greek, Babylonian, Shang, Roman
	for (int c = 0; c < 5; ++c) {
		if (has_bld_icons[c])
			continue;
		std::vector<gfx::Surface> frames;
		frames.reserve(50);
		std::vector<std::pair<int, int>> hotspots(50, {0, 0});
		for (int i = 0; i < 50; ++i)
			frames.push_back(frame_icon_50x50(nullptr, {40, 34, 26}, true));

		for (unsigned t = 0; t < (unsigned)EntityType::max; ++t) {
			EntityType et = (EntityType)t;
			if (!is_building(et))
				continue;
			for (unsigned age = 1; age <= 4; ++age) {
				unsigned idx = building_icon(et, age);
				if (idx >= 50)
					continue;
				auto layers = building_layers(et, culture_rep_civ[c], age, 0.0, 0, true);
				for (const BldLayer &ly : layers) {
					if (!ly.ground && !is_legacy_color_overlay_slp(ly.slp)) {
						if (SDL_Surface *subj = find_surf((io::DrsId)ly.slp, ly.frame))
							frames[idx] = frame_icon_50x50(subj, {42, 34, 26}, true);
						break;
					}
				}
			}
		}
		build_animation_from_frames(frames, nullptr, hotspots, 1.0f, "auto", building_icons[c]);
		has_bld_icons[c] = true;
	}

	if (!has_tech_icons) {
		std::vector<gfx::Surface> frames;
		frames.reserve(101);
		std::vector<std::pair<int, int>> hotspots(101, {0, 0});
		for (int i = 0; i < 101; ++i) {
			Rgb dom{(uint8_t)(48 + (i * 19) % 50), (uint8_t)(42 + (i * 31) % 45), (uint8_t)(36 + (i * 13) % 50)};
			gfx::Surface ic = frame_icon_50x50(nullptr, dom, true);
			draw_iso_diamond(ic.get(), 25, 27, 13, 13, {218, 176, 78}, {120, 88, 34});
			frames.push_back(std::move(ic));
		}
		for (const TechInfo &ti : all_techs()) {
			if (ti.icon >= 101)
				continue;
			Rgb dom{48, 52, 64};
			if (ti.building == EntityType::town_center) dom = {92, 68, 28};
			else if (ti.building == EntityType::market) dom = {42, 76, 46};
			else if (ti.building == EntityType::storage_pit || ti.building == EntityType::barracks) dom = {82, 38, 34};
			else if (ti.building == EntityType::temple) dom = {68, 48, 86};
			gfx::Surface ic = frame_icon_50x50(nullptr, dom, true);
			draw_iso_diamond(ic.get(), 25, 26, 14, 14, {228, 188, 88}, {132, 96, 38});
			frames[ti.icon] = std::move(ic);
		}
		build_animation_from_frames(frames, nullptr, hotspots, 1.0f, "auto", tech_icons);
		has_tech_icons = true;
	}
}

void NativeAssetAdapter::load_strings(io::LanguageData &lang, bool populate_defaults) {
	if (populate_defaults) {
		lang.civs.clear();
		lang.civ_names.clear();
		lang.tbl.clear();
		lang.age_names = {"Nomad", "Stone Age", "Tool Age", "Bronze Age", "Iron Age", "Post-Iron Age"};

		static const std::pair<unsigned, const char*> defaults[] = {
			{1001, "Dawn of Antiquity"}, {1002, "Exit"}, {2001, "Error"},
			{3001, "Not enough food."}, {3002, "Not enough wood."}, {3003, "Not enough stone."}, {3004, "Not enough gold."},
			{3005, "You need to build more houses."}, {3013, "%s resigned."}, {3014, "%s defeated."},
			{4113, "Chat"}, {4114, "Diplomacy"}, {4115, "Menu"}, {4131, "Score"},
			{4201, "Stone Age"}, {4202, "Tool Age"}, {4203, "Bronze Age"}, {4204, "Iron Age"}, {4205, "Post-Iron Age"}, {4206, "Nomad"},
			{4301, "Food"}, {4302, "Wood"}, {4303, "Stone"}, {4304, "Gold"},
			{9001, "Game Paused"}, {9004, "You are Victorious!"}, {9005, "You have been Defeated!"},
			{9202, "Single Player"}, {9203, "Multiplayer"}, {9205, "Help"}, {9206, "Scenario Builder"}, {9207, "Exit"},
			{9220, "Single Player"}, {9221, "Scenario"}, {9223, "Saved Game"}, {9224, "Campaign"}, {9225, "Cancel"},
			{9226, "Random Map"}, {9227, "Death Match"},
			{9241, "Open Asset Edition"}, {9243, ""}, {9244, ""}, {9253, ""},
			{9261, "Scenario Builder"}, {9262, "Create Scenario"}, {9263, "Edit Scenario"}, {9264, "Cancel"}, {9265, "Campaign Editor"},
			{9417, "Delete"}, {9472, "Start Game"}, {9611, "Multiplayer"}, {9632, "Join"}, {9634, "Create"},
			{9646, "ID"}, {9647, "Team"}, {9663, "Ready"}, {9678, "Multiplayer Setup"}, {9679, "Random Map Setup"},
			{9680, "Player"}, {9681, "Civilization"}, {9682, "Settings"}, {9683, "Computer"}, {9687, "Chat"}, {9688, "Players"},
			{9710, "Start Game"}, {9727, "Players"}, {9750, "Scenario Settings"}, {9858, "OK"}, {9884, "Close"},
			{9886, "Achievements"}, {9944, "Timeline"}, {9946, "Back"},
			{10349, "You"}, {8063, "Advance to Tool Age"}, {8064, "Advance to Bronze Age"}, {8065, "Advance to Iron Age"},
		};
		for (const auto &kv : defaults)
			lang.tbl[(StrId)kv.first] = kv.second;

		struct CivDef { StrId id; const char *name; const char *rulers[3]; };
		static const CivDef civ_defs[16] = {
			{StrId::civ_egyptian,     "Egyptian",     {"Ramesses", "Ptolemy", "Hatshepsut"}},
			{StrId::civ_greek,        "Greek",        {"Pericles", "Leonidas", "Themistocles"}},
			{StrId::civ_babylonian,   "Babylonian",   {"Hammurabi", "Nebuchadnezzar", "Nabopolassar"}},
			{StrId::civ_assyrian,     "Assyrian",     {"Ashurbanipal", "Tiglath-Pileser", "Sargon II"}},
			{StrId::civ_minoan,       "Minoan",       {"Minos", "Sarpedon", "Idomeneus"}},
			{StrId::civ_hittite,      "Hittite",      {"Suppiluliuma", "Mursili", "Hattusili"}},
			{StrId::civ_phoenician,   "Phoenician",   {"Hiram", "Ithobaal", "Pygmalion"}},
			{StrId::civ_sumerian,     "Sumerian",     {"Gilgamesh", "Ur-Nammu", "Sargon"}},
			{StrId::civ_persian,      "Persian",      {"Cyrus", "Darius", "Xerxes"}},
			{StrId::civ_shang,        "Shang",        {"Tang", "Wu Ding", "Pan Geng"}},
			{StrId::civ_yamato,       "Yamato",       {"Jimmu", "Suiko", "Shotoku"}},
			{StrId::civ_choson,       "Choson",       {"Dangun", "Wiman", "Gwanggaeto"}},
			{StrId::civ_roman,        "Roman",        {"Julius Caesar", "Augustus", "Trajan"}},
			{StrId::civ_carthaginian, "Carthaginian", {"Hannibal", "Hamilcar", "Dido"}},
			{StrId::civ_palmyran,     "Palmyran",     {"Zenobia", "Odaenathus", "Longinus"}},
			{StrId::civ_macedonian,   "Macedonian",   {"Alexander", "Philip II", "Seleucus"}},
		};
		for (const CivDef &cd : civ_defs) {
			lang.tbl[cd.id] = cd.name;
			lang.civ_names.emplace_back(cd.name);
			auto &vec = lang.civs[cd.name];
			for (const char *r : cd.rulers)
				vec.emplace_back(r);
		}
	}

	if (!active || root.empty())
		return;

	if (file_exists_ci(root + "/strings.ini")) {
		auto ini = parse_ini_clean(root + "/strings.ini");
		for (const auto &sec : ini) {
			if (sec.first == "strings" || sec.first.empty()) {
				for (const auto &kv : sec.second) {
					unsigned sid = (unsigned)std::strtoul(kv.first.c_str(), nullptr, 10);
					if (sid > 0)
						lang.tbl[(StrId)sid] = kv.second;
				}
			}
		}
	}
	lang.ensure_ror_civs();
}

bool NativeAssetAdapter::try_load_sfx(Audio &audio, SfxId sfx_id, io::DrsId drs_id, bool synthesize_if_missing) {
	if (!active)
		return false;

	if (!root.empty()) {
		for (const char *ext : { ".ogg", ".wav" }) {
			std::string p1 = root + "/sfx/" + std::to_string((unsigned)drs_id) + ext;
			std::vector<uint8_t> raw = read_binary_file(p1);
			if (!raw.empty()) {
				audio.load_sfx(sfx_id, raw);
				return true;
			}
		}
	}

	if (!synthesize_if_missing)
		return false;

	int kind = 2;
	if (sfx_id == SfxId::ui_click || sfx_id == SfxId::hud_click || sfx_id == SfxId::chat || sfx_id == SfxId::queue_error)
		kind = 0;
	else if (sfx_id == SfxId::gameover_victory || sfx_id == SfxId::gameover_defeat)
		kind = 4;
	else if (sfx_id >= SfxId::bld_die1 && sfx_id <= SfxId::bld_die3)
		kind = 3;
	else if (sfx_id >= SfxId::villager_attack1 && sfx_id <= SfxId::ship_attack)
		kind = 1;

	audio.load_sfx(sfx_id, synth_wav_clip(kind, (unsigned)drs_id));
	return true;
}

bool NativeAssetAdapter::try_load_taunt(Audio &audio, TauntId taunt_id, unsigned index_1based, bool synthesize_if_missing) {
	if (!active)
		return false;

	if (!root.empty()) {
		char buf[48];
		static const char *fmts[] = {
			"/taunts/taunt%03u.ogg",
			"/taunts/taunt%03u.wav",
			"/sound/Taunt%03u.ogg",
			"/sound/Taunt%03u.wav",
			nullptr
		};
		for (int i = 0; fmts[i]; ++i) {
			std::snprintf(buf, sizeof buf, fmts[i], index_1based);
			std::vector<uint8_t> raw = read_binary_file(root + buf);
			if (!raw.empty()) {
				audio.load_taunt(taunt_id, raw);
				return true;
			}
		}
	}

	if (!synthesize_if_missing)
		return false;

	audio.load_taunt(taunt_id, synth_wav_clip(2, 9000u + index_1based));
	return true;
}

void NativeAssetAdapter::load_audio_manifest(Audio &audio) {
	if (!active || root.empty())
		return;
	std::string ini_path = root + "/audio.ini";
	if (!file_exists_ci(ini_path))
		return;

	SectionMap aini = parse_ini_clean(ini_path);
	for (const auto &sec_kv : aini) {
		const std::string &sec = sec_kv.first;
		const auto &props = sec_kv.second;

		if (sec.rfind("sfx.", 0) == 0) {
			std::string cue = sec.substr(4);
			auto maybe_id = Audio::sfx_id_from_name(cue);
			if (!maybe_id.has_value())
				continue;
			SfxId id = *maybe_id;

			float gain = props.count("gain") ? std::max(0.0f, (float)std::atof(props.at("gain").c_str())) : -1.0f;
			float jitter = props.count("pitch_jitter") ? std::clamp((float)std::atof(props.at("pitch_jitter").c_str()), 0.0f, 0.35f) : -1.0f;
			Uint64 cd_ms = props.count("cooldown_ms") ? (Uint64)std::max(0, std::atoi(props.at("cooldown_ms").c_str())) : UINT64_MAX;
			std::optional<SfxId> fb = std::nullopt;
			if (props.count("fallback"))
				fb = Audio::sfx_id_from_name(props.at("fallback"));

			auto fit = props.find("files");
			if (fit == props.end())
				fit = props.find("file");
			if (fit != props.end() && !fit->second.empty()) {
				std::vector<std::vector<uint8_t>> loaded;
				std::istringstream ss(fit->second);
				std::string item;
				while (std::getline(ss, item, ',')) {
					std::string rel = trim(item);
					if (rel.empty())
						continue;
					std::vector<uint8_t> raw = read_binary_file(root + "/" + rel);
					if (!raw.empty())
						loaded.push_back(std::move(raw));
				}
				if (!loaded.empty()) {
					audio.clear_sfx_bank(id);
					for (const auto &raw : loaded)
						audio.add_sfx_variation(id, raw);
				}
			}
			audio.configure_sfx_bank(id, gain, jitter, cd_ms, fb);
		} else if (sec.rfind("taunt.", 0) == 0) {
			unsigned idx = (unsigned)std::strtoul(sec.substr(6).c_str(), nullptr, 10);
			auto fit = props.find("file");
			if (fit == props.end() || fit->second.empty())
				continue;
			std::vector<uint8_t> raw = read_binary_file(root + "/" + trim(fit->second));
			if (raw.empty())
				continue;
			if (idx == 999)
				audio.load_taunt(TauntId::max, raw);
			else if (idx >= 1 && idx <= (unsigned)TauntId::max)
				audio.load_taunt((TauntId)(idx - 1), raw);
		}
	}
}

void NativeAssetAdapter::configure_music(Audio &audio) {
	if (!active || root.empty())
		return;
	for (const char *sf : { "/music/antiquity_gm.sf3", "/music/antiquity_gm.sf2", "/music/soundfont.sf3", "/music/soundfont.sf2" }) {
		std::string full_sf = root + sf;
		if (file_exists_ci(full_sf)) {
			audio.set_soundfont(full_sf);
			break;
		}
	}
	struct Slot { MusicId id; const char *cands[5]; };
	static const Slot slots[] = {
		{MusicId::menu,    {"/music/open.ogg",   "/music/open.wav",   "/music/open.mid",   "/sound/OPEN.MID",   nullptr}},
		{MusicId::success, {"/music/won.ogg",    "/music/won.wav",    "/music/won.mid",    "/sound/WON.MID",    nullptr}},
		{MusicId::fail,    {"/music/lost.ogg",   "/music/lost.wav",   "/music/lost.mid",   "/sound/LOST.MID",   nullptr}},
		{MusicId::game,    {"/music/music1.ogg", "/music/music1.wav", "/music/music1.mid", "/sound/MUSIC1.MID", nullptr}},
	};
	for (const Slot &s : slots) {
		for (int i = 0; s.cands[i]; ++i) {
			std::string full = root + s.cands[i];
			if (file_exists_ci(full)) {
				audio.jukebox[s.id] = full;
				break;
			}
		}
	}
}

} // namespace aoe
