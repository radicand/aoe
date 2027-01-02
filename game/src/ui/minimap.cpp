#include "../ui.hpp"

#include "../engine.hpp"
#include "../world/production.hpp"
#include "../engine/gl.hpp"
#include "../world/entity_info.hpp"
#include "../world/terrain.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace aoe {

namespace ui {

static constexpr int MM_TEX_W = 256;
static constexpr int MM_TEX_H = 128;

static void tile_to_mm(float tx, float ty, float map_w, float map_h, float cx, float cy, float hw, float hh, float &px, float &py) {
	float nx = tx / map_w;
	float ny = ty / map_h;
	px = cx + (nx + ny - 1.0f) * hw;
	py = cy + (nx - ny) * hh;
}

static bool mm_to_tile(float px, float py, float map_w, float map_h, float cx, float cy, float hw, float hh, float &tx, float &ty) {
	if (hw <= 0.0f || hh <= 0.0f)
		return false;
	float u = (px - cx) / hw;
	float v = (py - cy) / hh;
	if (std::fabs(u) + std::fabs(v) > 1.0f)
		return false;
	float nx = (u + v + 1.0f) * 0.5f;
	float ny = (u - v + 1.0f) * 0.5f;
	tx = std::clamp(nx * map_w, 0.0f, map_w - 0.01f);
	ty = std::clamp(ny * map_h, 0.0f, map_h - 0.01f);
	return true;
}

static ImU32 player_minimap_color(unsigned pid) {
	static const ImU32 cols[8] = {
		IM_COL32(255, 255, 255, 255), // gaia (unused)
		IM_COL32(60, 125, 255, 255),  // p1 blue
		IM_COL32(235, 52, 52, 255),   // p2 red
		IM_COL32(245, 225, 65, 255),  // p3 yellow
		IM_COL32(165, 115, 62, 255),  // p4 brown
		IM_COL32(245, 145, 42, 255),  // p5 orange
		IM_COL32(64, 196, 72, 255),   // p6 green
		IM_COL32(175, 175, 185, 255), // p7 grey
	};
	return cols[pid % 8];
}

static uint32_t terrain_rgba(TileType tt) {
	// Little-endian RGBA (R in lowest byte)
	switch (tt) {
	case TileType::desert:
	case TileType::grass_desert:    return 0xFF669EBEu; // warm tan (190,158,102)
	case TileType::grass:           return 0xFF2A7638u; // muted green (56,118,42)
	case TileType::water:
	case TileType::water_desert:    return 0xFFA8481Cu; // blue (28,72,168)
	case TileType::deepwater:
	case TileType::deepwater_water: return 0xFF762A10u; // dark blue (16,42,118)
	default:                        return 0xFF000000u; // unexplored black
	}
}

static uint32_t dim_rgba(uint32_t c) {
	uint32_t r = ((c >> 0) & 0xFFu) >> 1;
	uint32_t g = ((c >> 8) & 0xFFu) >> 1;
	uint32_t b = ((c >> 16) & 0xFFu) >> 1;
	return (c & 0xFF000000u) | (b << 16) | (g << 8) | r;
}

static int entity_los(EntityType t) noexcept {
	switch (t) {
	case EntityType::villager:
	case EntityType::worker_wood1:
	case EntityType::worker_wood2:
	case EntityType::worker_gold:
	case EntityType::worker_stone:
	case EntityType::worker_berries:
	case EntityType::worker_fish:
	case EntityType::worker_hunt:
		return 5;
	case EntityType::scout:
	case EntityType::scout_ship:
	case EntityType::war_galley:
	case EntityType::trireme:
	case EntityType::fishing_ship:
	case EntityType::trade_ship:
	case EntityType::transport_ship:
		return 8;
	case EntityType::watch_tower:
	case EntityType::sentry_tower:
		return 8;
	case EntityType::guard_tower:
	case EntityType::ballista_tower:
		return 9;
	case EntityType::stone_thrower:
	case EntityType::catapult:
	case EntityType::heavy_catapult:
	case EntityType::ballista:
	case EntityType::helepolis:
	case EntityType::priest:
		return 10;
	case EntityType::town_center:
		return 8;
	case EntityType::wall:
	case EntityType::stone_wall:
	case EntityType::fortified_wall:
		return 3;
	case EntityType::farm:
		return 3;
	default:
		if (is_building(t))
			return 6;
		return 6;
	}
}

void UICache::update_fog() {
	Terrain &t = e->gv.t;
	if (!t.w || !t.h)
		return;
	const unsigned me = e->cv.playerindex;
	const size_t n = (size_t)t.w * (size_t)t.h;
	bool reset_fog = (fog.size() != n || fog_w != t.w || fog_h != t.h || fog_seed != t.seed || fog_player != me);
	if (reset_fog) {
		fog.assign(n, 0);
		fog_w = t.w;
		fog_h = t.h;
		fog_seed = t.seed;
		fog_player = me;
		minimap_fog_hash = 0;
	}

	const PlayerView *pv = me < e->gv.players.size() ? &e->gv.players[me] : nullptr;
	const bool in_editor = e->menu_state == MenuState::editor_scenario;
	const bool local_defeated = !in_editor && pv && !pv->alive;
	const bool no_fog = in_editor || e->cv.gameover || local_defeated || (pv && pv->no_fog);
	const bool explored_all = in_editor || e->cv.gameover || local_defeated || (pv && pv->explored);

	if (no_fog) {
		std::fill(fog.begin(), fog.end(), 2);
	} else {
		for (uint8_t &v : fog) {
			if (v == 2)
				v = 1;
			else if (explored_all && v == 0)
				v = 1;
		}
		const int w = (int)t.w, h = (int)t.h;
		for (const Entity &ent : e->gv.entities) {
			if (!ent.is_alive())
				continue;
			if (ent.playerid != me && ent.type != EntityType::wonder)
				continue;
			// Wonders reveal only their own tile as explored (not live vision around enemy units).
			if (ent.type == EntityType::wonder && ent.playerid != me) {
				int cx = (int)ent.x, cy = (int)ent.y;
				if (cx >= 0 && cx < w && cy >= 0 && cy < h) {
					uint8_t &cell = fog[(size_t)cy * (size_t)w + (size_t)cx];
					if (cell < 1)
						cell = 1;
				}
				continue;
			}
			// Unbuilt foundations reveal only their footprint.
			int r = (is_building(ent.type) && !ent.built) ? 1 : (entity_los(ent.type) + (pv ? civ_los_bonus(pv->init.civ, ent.type) : 0));
			int cx = (int)ent.x, cy = (int)ent.y;
			int x0 = std::max(0, cx - r), x1 = std::min(w - 1, cx + r);
			int y0 = std::max(0, cy - r), y1 = std::min(h - 1, cy + r);
			int r2 = r * r;
			for (int y = y0; y <= y1; ++y) {
				int dy = y - cy;
				int dy2 = dy * dy;
				uint8_t *row = &fog[(size_t)y * (size_t)w];
				for (int x = x0; x <= x1; ++x) {
					int dx = x - cx;
					if (dx * dx + dy2 <= r2)
						row[x] = 2;
				}
			}
		}
	}

	// Fast FNV-1a hash of fog grid (sampled every 2 tiles) to detect minimap & snapshot updates cheaply.
	uint64_t h = 1469598103934665603ULL;
	for (size_t i = 0; i < n; i += 2) {
		h ^= (uint64_t)fog[i];
		h *= 1099511628211ULL;
	}
	uint64_t next_hash = h ? h : 1ULL;
	if (reset_fog || next_hash != fog_hash) {
		fog_hash = next_hash;
		std::lock_guard<std::mutex> lk(m_fog);
		fog_snapshot = fog;
		fog_snap_w = fog_w;
		fog_snap_h = fog_h;
	}
}

uint8_t UICache::tile_fog(int x, int y) const noexcept {
	if (fog.empty() || !fog_w || !fog_h)
		return 2;
	int cx = std::clamp(x, 0, (int)fog_w - 1);
	int cy = std::clamp(y, 0, (int)fog_h - 1);
	return fog[(size_t)cy * (size_t)fog_w + (size_t)cx];
}

uint8_t UICache::tile_fog_threadsafe(int x, int y) const noexcept {
	std::lock_guard<std::mutex> lk(m_fog);
	if (fog_snapshot.empty() || !fog_snap_w || !fog_snap_h)
		return 2;
	int cx = std::clamp(x, 0, (int)fog_snap_w - 1);
	int cy = std::clamp(y, 0, (int)fog_snap_h - 1);
	return fog_snapshot[(size_t)cy * (size_t)fog_snap_w + (size_t)cx];
}

static void rebuild_minimap_tex(Terrain &t, const std::vector<uint8_t> &fog, unsigned &tex_id, unsigned &cached_w, unsigned &cached_h, unsigned &cached_seed) {
	if (!t.w || !t.h)
		return;
	if (tex_id && (cached_w != t.w || cached_h != t.h || cached_seed != t.seed)) {
		GLuint old = (GLuint)tex_id;
		glDeleteTextures(1, &old);
		tex_id = 0;
	}
	if (!tex_id) {
		GLuint id = 0;
		glGenTextures(1, &id);
		tex_id = (unsigned)id;
		glBindTexture(GL_TEXTURE_2D, id);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	}

	std::vector<uint32_t> pixels((size_t)MM_TEX_W * MM_TEX_H, 0x00000000u);
	const float cx = MM_TEX_W * 0.5f;
	const float cy = MM_TEX_H * 0.5f;
	const float hw = MM_TEX_W * 0.5f - 1.0f;
	const float hh = MM_TEX_H * 0.5f - 1.0f;
	const bool has_fog = fog.size() == (size_t)t.w * (size_t)t.h;

	for (int py = 0; py < MM_TEX_H; ++py) {
		for (int px = 0; px < MM_TEX_W; ++px) {
			float tx = 0.0f, ty = 0.0f;
			if (!mm_to_tile((float)px + 0.5f, (float)py + 0.5f, (float)t.w, (float)t.h, cx, cy, hw, hh, tx, ty))
				continue;
			unsigned ux = (unsigned)tx, uy = (unsigned)ty;
			uint8_t f = has_fog ? fog[(size_t)uy * (size_t)t.w + (size_t)ux] : 2;
			if (f == 0) {
				pixels[(size_t)py * MM_TEX_W + (size_t)px] = 0xFF000000u;
				continue;
			}
			TileType tt = Terrain::tile_type(t.tile_at(ux, uy));
			uint32_t col = terrain_rgba(tt);
			if (f == 1)
				col = dim_rgba(col);
			pixels[(size_t)py * MM_TEX_W + (size_t)px] = col;
		}
	}

	glBindTexture(GL_TEXTURE_2D, (GLuint)tex_id);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, MM_TEX_W, MM_TEX_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
	cached_w = t.w;
	cached_h = t.h;
	cached_seed = t.seed;
}

bool UICache::minimap_left_input() {
	if (!minimap_rect.w || !minimap_rect.h || !e || !e->gv.t.w || !e->gv.t.h) {
		minimap_dragging = false;
		return false;
	}
	ImGuiIO &io = ImGui::GetIO();
	float cx = minimap_rect.x + minimap_rect.w * 0.5f;
	float cy = minimap_rect.y + minimap_rect.h * 0.5f;
	float hw = minimap_rect.w * 0.5f;
	float hh = minimap_rect.h * 0.5f;

	if (!io.MouseDown[0]) {
		bool was = minimap_dragging;
		minimap_dragging = false;
		return was;
	}

	float tx = 0.0f, ty = 0.0f;
	const ImVec2 mouse(screen_mouse());
	bool inside = mm_to_tile(mouse.x, mouse.y, (float)e->gv.t.w, (float)e->gv.t.h, cx, cy, hw, hh, tx, ty);
	if (!minimap_dragging && inside && io.MouseDownDuration[0] <= 0.0f && cancel_attack_move()) {
		order_move((unsigned)std::clamp((int)tx, 0, (int)e->gv.t.w - 1), (unsigned)std::clamp((int)ty, 0, (int)e->gv.t.h - 1), true);
		return true;
	}
	if (minimap_dragging || (inside && io.MouseDownDuration[0] <= 0.0f)) {
		minimap_dragging = true;
		// Clamp cursor to diamond while dragging smoothly.
		float u = std::clamp((mouse.x - cx) / hw, -1.0f, 1.0f);
		float v = std::clamp((mouse.y - cy) / hh, -1.0f, 1.0f);
		float mag = std::fabs(u) + std::fabs(v);
		if (mag > 1.0f) { u /= mag; v /= mag; }
		float nx = (u + v + 1.0f) * 0.5f;
		float ny = (u - v + 1.0f) * 0.5f;
		float gx = nx * e->gv.t.w;
		float gy = ny * e->gv.t.h;
		unsigned ix = (unsigned)std::clamp((int)gx, 0, (int)e->gv.t.w - 1);
		unsigned iy = (unsigned)std::clamp((int)gy, 0, (int)e->gv.t.h - 1);
		uint8_t h = e->gv.t.h_at(ix, iy);
		e->cam_x = (e->tw * 0.5f) * (gx + gy);
		e->cam_y = (e->th * 0.5f) * (gx - gy - h);
		return true;
	}
	return false;
}

bool UICache::minimap_right_input() {
	if (!minimap_rect.w || !minimap_rect.h || !e || !e->gv.t.w || !e->gv.t.h)
		return false;
	ImGuiIO &io = ImGui::GetIO();
	float cx = minimap_rect.x + minimap_rect.w * 0.5f;
	float cy = minimap_rect.y + minimap_rect.h * 0.5f;
	float hw = minimap_rect.w * 0.5f;
	float hh = minimap_rect.h * 0.5f;

	float tx = 0.0f, ty = 0.0f;
	const ImVec2 mouse(screen_mouse());
	if (!mm_to_tile(mouse.x, mouse.y, (float)e->gv.t.w, (float)e->gv.t.h, cx, cy, hw, hh, tx, ty))
		return false;

	if (!e->client)
		return true;
	unsigned gx = (unsigned)std::clamp((int)tx, 0, (int)e->gv.t.w - 1);
	unsigned gy = (unsigned)std::clamp((int)ty, 0, (int)e->gv.t.h - 1);
	order_move(gx, gy, false);
	return true;
}

void UICache::show_minimap(float menubar_left, float top, float menubar_w, float menubar_h) {
	Terrain &t = e->gv.t;
	if (!t.w || !t.h) {
		if (minimap_tex) {
			GLuint old = (GLuint)minimap_tex;
			glDeleteTextures(1, &old);
			minimap_tex = 0;
			minimap_w = minimap_h = minimap_seed = 0;
		}
		return;
	}
	if (!bkg || !vp)
		return;

	const double now = ImGui::GetTime();
	const bool map_changed = !minimap_tex || minimap_w != t.w || minimap_h != t.h || minimap_seed != t.seed;
	const bool fog_changed = minimap_fog_hash != fog_hash && now >= minimap_fog_next;
	if (map_changed || fog_changed) {
		rebuild_minimap_tex(t, fog, minimap_tex, minimap_w, minimap_h, minimap_seed);
		minimap_fog_hash = fog_hash;
		minimap_fog_next = now + 0.15;
	}

	float right_edge = std::min(menubar_left + menubar_w, vp->WorkPos.x + vp->WorkSize.x);
	float mw = 216.0f * scale;
	float mh = 108.0f * scale;
	float mx0 = right_edge - mw - 10.0f * scale;
	float my0 = top + (menubar_h - mh) * 0.5f;

	minimap_rect = { (int)mx0, (int)my0, (int)mw, (int)mh };

	float cx = mx0 + mw * 0.5f;
	float cy = my0 + mh * 0.5f;
	float hw = mw * 0.5f;
	float hh = mh * 0.5f;

	ImVec2 d_top(cx, my0);
	ImVec2 d_right(mx0 + mw, cy);
	ImVec2 d_bot(cx, my0 + mh);
	ImVec2 d_left(mx0, cy);

	// Diamond shadow/frame + cached isometric terrain texture.
	bkg->AddQuadFilled(d_top, d_right, d_bot, d_left, IM_COL32(0, 0, 0, 235));
	if (minimap_tex)
		bkg->AddImage((ImTextureID)(uintptr_t)minimap_tex, ImVec2(mx0, my0), ImVec2(mx0 + mw, my0 + mh));

	// Draw resources (skipping stumps and unexplored tiles).
	const float map_w = (float)t.w, map_h = (float)t.h;
	for (const Entity &ent : e->gv.entities) {
		if (!ent.is_alive() || is_stump(ent.type))
			continue;
		if (!is_resource(ent.type) && !is_fish(ent.type) && !is_tree(ent.type))
			continue;
		if (tile_fog((int)ent.x, (int)ent.y) == 0)
			continue;
		ImU32 col = 0;
		if (is_tree(ent.type))
			col = IM_COL32(28, 92, 24, 255);
		else if (ent.type == EntityType::gold)
			col = IM_COL32(250, 214, 48, 255);
		else if (ent.type == EntityType::stone)
			col = IM_COL32(190, 190, 195, 255);
		else if (ent.type == EntityType::berries)
			col = IM_COL32(210, 48, 56, 255);
		else if (is_fish(ent.type))
			col = IM_COL32(72, 210, 245, 255);
		if (!col)
			continue;
		float px = 0.0f, py = 0.0f;
		tile_to_mm(ent.x, ent.y, map_w, map_h, cx, cy, hw - 1.0f, hh - 1.0f, px, py);
		bkg->AddRectFilled(ImVec2(px - 1.0f, py - 1.0f), ImVec2(px + 1.0f, py + 1.0f), col);
	}

	// Draw enemy entities first, then local player entities on top.
	const unsigned me = e->cv.playerindex;
	for (int pass = 0; pass < 2; ++pass) {
		for (const Entity &ent : e->gv.entities) {
			if (!ent.is_alive() || ent.playerid == Player::gaia)
				continue;
			if (is_resource(ent.type) || is_fish(ent.type) || is_tree(ent.type) || ent.type == EntityType::bird1)
				continue;
			const bool mine = ent.playerid == me;
			if ((pass == 0 && mine) || (pass == 1 && !mine))
				continue;
			if (!mine) {
				uint8_t f = tile_fog((int)ent.x, (int)ent.y);
				if (f == 0 || (f == 1 && !is_building(ent.type)))
					continue;
			}
			float px = 0.0f, py = 0.0f;
			tile_to_mm(ent.x, ent.y, map_w, map_h, cx, cy, hw - 1.0f, hh - 1.0f, px, py);
			float r = is_building(ent.type) ? 2.2f : 1.4f;
			bkg->AddRectFilled(ImVec2(px - r, py - r), ImVec2(px + r, py + r), player_minimap_color(ent.playerid));
		}
	}

	// Camera viewport box (white quad clamped to minimap diamond).
	if (e->tw > 0 && e->th > 0) {
		auto cam_to_mm = [&](float sx, float sy) -> ImVec2 {
			float sum = sx / (e->tw * 0.5f);
			float diff = sy / (e->th * 0.5f);
			float tx = (sum + diff) * 0.5f;
			float ty = (sum - diff) * 0.5f;
			float px = 0.0f, py = 0.0f;
			tile_to_mm(tx, ty, map_w, map_h, cx, cy, hw - 1.0f, hh - 1.0f, px, py);
			float u = (px - cx) / hw;
			float v = (py - cy) / hh;
			float mag = std::fabs(u) + std::fabs(v);
			if (mag > 1.0f) {
				u /= mag;
				v /= mag;
				px = cx + u * hw;
				py = cy + v * hh;
			}
			return ImVec2(px, py);
		};
		float vhw = vp->WorkSize.x * 0.5f / zoom;
		float vhh = (vp->WorkSize.y - menubar_h) * 0.5f / zoom;
		float vcy = e->cam_y - menubar_h * 0.5f / zoom;
		ImVec2 c0 = cam_to_mm(e->cam_x - vhw, vcy - vhh);
		ImVec2 c1 = cam_to_mm(e->cam_x + vhw, vcy - vhh);
		ImVec2 c2 = cam_to_mm(e->cam_x + vhw, vcy + vhh);
		ImVec2 c3 = cam_to_mm(e->cam_x - vhw, vcy + vhh);
		bkg->AddQuad(c0, c1, c2, c3, IM_COL32(255, 255, 255, 235), 1.2f);
	}

	// Crisp diamond border matching the HUD palette.
	bkg->AddQuad(d_top, d_right, d_bot, d_left, IM_COL32(180, 152, 98, 255), 1.5f);
}

}

}
