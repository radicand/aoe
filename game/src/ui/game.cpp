#include "../engine.hpp"

#include "../legacy/limits.hpp"
#include "../world/production.hpp"
#include "menu_theme.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace aoe {

using namespace ui;

void UICache::draw_tile(uint16_t id, uint8_t h, int x, int y, const ImVec2 &size, ImU32 col) {
	const gfx::ImageRef &img = imgtile(id);

	ImVec2 tpos(e->tilepos(x, y, left, top, h));

	float x0 = tpos.x - img.hotspot_x;
	float y0 = tpos.y - img.hotspot_y;

	float x1 = x0 + img.bnds.w;
	float y1 = y0 + img.bnds.h;

	if (x1 >= 0 && x0 < size.x && y1 >= 0 && y0 < size.y) {
		if (x == 0 && y == 0)
			--tpos.x;

		display_area.emplace_back(x, y, SDL_Rect{ (int)x0, (int)y0, (int)img.bnds.w + 1, (int)img.bnds.h + 1 });

		// The soft edges of the tiles leave thin dark lines when zoomed, so let neighbours overlap a bit.
		const float gx = zoom != 1.0f ? 1.5f : 0.0f, gy = gx * 0.5f;
		bkg->AddImage(e->tex1, ImVec2(x0 - gx, y0 - gy), ImVec2(x1 + gx, y1 + gy), ImVec2(img.s0, img.t0), ImVec2(img.s1, img.t1), col);
	}
}

void UICache::show_terrain() {
	ZoneScoped;

	Assets &a = *e->assets.get();
	ImGuiIO &io = ImGui::GetIO();

	GameView &gv = e->gv;

	display_area.clear();

	for (int y = 0; y < gv.t.h; ++y) {
		for (int x = 0; x < gv.t.w; ++x) {
			ImU32 col = IM_COL32_WHITE;

			uint16_t id = gv.t.tile_at(x, y);
			uint8_t h = gv.t.h_at(x, y);
			uint8_t f = tile_fog(x, y);
			if (!id || f == 0) {
				// draw black tile (unexplored shroud)
				col = IM_COL32_BLACK;
			} else if (f == 1) {
				// explored fog of war
				col = IM_COL32(130, 130, 130, 255);
			}

			if (Terrain::tile_hasoverlay(id)) {
				TileType base = Terrain::tile_base(id);
				unsigned meta = Terrain::tile_img(id);
				unsigned bits = meta >> (12 - 3);
				unsigned img = meta & ~0x1e00;

				unsigned base_id = Terrain::tile_id(base, img);
				draw_tile(base_id, h, x, y, io.DisplaySize, col);

				TileType t = Terrain::tile_type(id);

				assert(bits);

				if (bits & 1)
					draw_tile(Terrain::tile_id(t, 0), h, x, y, io.DisplaySize, col);
				if (bits & 2)
					draw_tile(Terrain::tile_id(t, 1), h, x, y, io.DisplaySize, col);
				if (bits & 4)
					draw_tile(Terrain::tile_id(t, 2), h, x, y, io.DisplaySize, col);
				if (bits & 8)
					draw_tile(Terrain::tile_id(t, 3), h, x, y, io.DisplaySize, col);
			} else {
				draw_tile(id, h, x, y, io.DisplaySize, col);
			}
		}
	}
}

void UICache::show_world() {
	ZoneScoped;
	update_fog();

	// The world is drawn and clicked in unzoomed pixels. What was drawn is scaled up or down afterwards.
	ImGuiIO &io = ImGui::GetIO();
	ImDrawList *lst = ImGui::GetBackgroundDrawList();
	const ImVec2 size = io.DisplaySize, mouse = io.MousePos;
	const int first_vtx = lst->VtxBuffer.Size;
	const bool zoomed = zoom != 1.0f;

	if (zoomed) {
		world_scale = zoom;
		io.DisplaySize = ImVec2(size.x / zoom, size.y / zoom);
		io.MousePos = ImVec2(mouse.x / zoom, mouse.y / zoom);
		lst->PushClipRect(ImVec2(0, 0), ImVec2(std::max(size.x, io.DisplaySize.x), std::max(size.y, io.DisplaySize.y)), false);
	}

	show_terrain();
	show_entities();
	show_projectiles();
	show_selections();
	show_rally();
	show_target_flashes();
	show_building_progress();
	show_unit_signs();
	show_particles();
	show_placement();
	tick_ambience();

	if (zoomed) {
		for (int i = first_vtx; i < lst->VtxBuffer.Size; ++i) {
			ImVec2 &p = lst->VtxBuffer[i].pos;
			p.x *= zoom;
			p.y *= zoom;
		}
		lst->PopClipRect();
		io.DisplaySize = size;
		io.MousePos = mouse;
		world_scale = 1.0f;
	}
}

void UICache::tick_ambience() {
	if (!e || !e->client || !e->client->is_running() || display_area.empty())
		return;

	double now = SDL_GetTicks() * 0.001;
	if (next_ambience_time <= 0.0) {
		next_ambience_time = now + 2.8;
		return;
	}
	if (now < next_ambience_time)
		return;
	next_ambience_time = now + 4.6 + (std::rand() % 2400) * 0.001;

	ImGuiIO &io = ImGui::GetIO();
	float sw = std::max(1.0f, io.DisplaySize.x);
	float sh = std::max(1.0f, io.DisplaySize.y);

	GameView &gv = e->gv;
	size_t stride = std::max<size_t>(1, display_area.size() / 96);
	unsigned sampled = 0, water_n = 0, desert_n = 0;
	float water_x = 0.0f, desert_x = 0.0f;

	for (size_t i = 0; i < display_area.size(); i += stride) {
		const VisualTile &vt = display_area[i];
		if (tile_fog(vt.tx, vt.ty) == 0)
			continue;
		uint16_t id = gv.t.tile_at(vt.tx, vt.ty);
		if (!id)
			continue;
		++sampled;
		TileType tt = Terrain::tile_hasoverlay(id) ? Terrain::tile_type(id) : Terrain::tile_base(id);
		TileType bt = Terrain::tile_base(id);
		float cx = vt.bnds.x + vt.bnds.w * 0.5f;
		if (is_water(tt) || is_water(bt)) {
			++water_n;
			water_x += cx;
		} else if (bt == TileType::desert) {
			++desert_n;
			desert_x += cx;
		}
	}
	if (sampled == 0)
		return;

	unsigned tree_n = 0;
	float tree_x = 0.0f;
	for (const Entity &ent : gv.entities) {
		if (!is_tree(ent.type) || is_stump(ent.type) || !ent.is_alive())
			continue;
		if (tile_fog((int)ent.x, (int)ent.y) == 0)
			continue;
		uint8_t h = gv.t.h_at((int)ent.x, (int)ent.y);
		ImVec2 p = e->tilepos(ent.x, ent.y, left, top, h);
		if (p.x >= -32.0f && p.x <= sw + 32.0f && p.y >= -32.0f && p.y <= sh + 32.0f) {
			++tree_n;
			tree_x += p.x;
		}
	}

	float water_ratio = (float)water_n / (float)sampled;
	float desert_ratio = (float)desert_n / (float)sampled;

	if (water_ratio >= 0.14f) {
		float pan = std::clamp(((water_x / std::max(1u, water_n)) / sw - 0.5f) * 0.85f, -0.45f, 0.45f);
		float gain = std::clamp(0.28f + water_ratio * 0.32f, 0.28f, 0.52f);
		e->sfx.play_sfx_spatial(SfxId::amb_water, gain, pan, 0);
	} else if (tree_n >= 4) {
		float pan = std::clamp(((tree_x / (float)tree_n) / sw - 0.5f) * 0.80f, -0.42f, 0.42f);
		float gain = std::clamp(0.26f + std::min(20u, tree_n) * 0.011f, 0.26f, 0.48f);
		e->sfx.play_sfx_spatial(SfxId::amb_forest, gain, pan, 0);
	} else if (desert_ratio >= 0.45f) {
		float pan = std::clamp(((desert_x / std::max(1u, desert_n)) / sw - 0.5f) * 0.70f, -0.35f, 0.35f);
		float gain = std::clamp(0.24f + desert_ratio * 0.20f, 0.24f, 0.44f);
		e->sfx.play_sfx_spatial(SfxId::amb_wind, gain, pan, 0);
	}
}

void UICache::show_particles() {
	ZoneScoped;
	particles.clear();

	ImGuiViewport *vp = ImGui::GetMainViewport();
	Assets &a = *e->assets.get();

	for (const Particle &p : e->gv.particles) {
		float x = p.x, y = p.y;
		int ix = (int)x, iy = (int)y;
		if (tile_fog(ix, iy) < 2)
			continue;
		uint8_t h = e->gv.t.h_at(ix, iy);
		ImVec2 tpos(e->mappos(x, y, left, top, h));

		io::DrsId gif = io::DrsId::gif_moveto;

		switch (p.type) {
		case ParticleType::explode1: gif = io::DrsId::gif_explode1; break;
		case ParticleType::explode2: gif = io::DrsId::gif_explode2; break;
		case ParticleType::moveto:
			break;
		default:
			assert("bad type");
			break;
		}

		const ImageSet &s_gif = a.anim_at(gif);
		IdPoolRef imgref = s_gif.try_at(p.subimage);
		const gfx::ImageRef &tc = a.at(imgref);

		float x0 = tpos.x - tc.hotspot_x;
		float y0 = tpos.y - tc.hotspot_y;

		particles.emplace_back(p.ref, tc.ref, x0, y0, tc.bnds.w, tc.bnds.h, tc.s0, tc.t0, tc.s1, tc.t1, tpos.y, false);
	}

	std::sort(particles.begin(), particles.end(), [](const VisualEntity &lhs, const VisualEntity &rhs) { return lhs.z < rhs.z; });

	ImDrawList *lst = ImGui::GetBackgroundDrawList();

	for (VisualEntity &v : particles) {
		lst->AddImage(e->tex1, ImVec2((int)v.x, (int)v.y), ImVec2(int(v.x + v.w), int(v.y + v.h)), ImVec2(v.s0, v.t0), ImVec2(v.s1, v.t1));
	}
}

bool UICache::menu_btn(ImTextureID tex, const Assets &a, const char *lbl, float x, float scale, bool small) {
	ZoneScoped;
	const ImageSet &btns_s = a.anim_at(small ? io::DrsId::gif_menu_btn_small0 : io::DrsId::gif_menu_btn_medium0);

	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGuiIO &io = ImGui::GetIO();
	ImDrawList *lst = ImGui::GetBackgroundDrawList();
	const gfx::ImageRef &rbtns = a.at(btns_s.imgs[0]);

	float btn_w = rbtns.bnds.w * scale, btn_h = rbtns.bnds.h * scale;
	float y = vp->WorkPos.y + 2 * scale;

	float s0 = rbtns.s0, t0 = rbtns.t0, s1 = rbtns.s1, t1 = rbtns.t1;
	bool held = false, snd = false;

	if (io.MousePos.x >= x && io.MousePos.x < x + btn_w && io.MousePos.y >= vp->WorkPos.y && io.MousePos.y < vp->WorkPos.y + btn_h) {
		if (btnsel == lbl && io.MouseDown[0]) {
			auto &r = a.at(btns_s.imgs[1]);
			s0 = r.s0; t0 = r.t0; s1 = r.s1; t1 = r.t1;
			snd = true;
		}
		held = true;
	}

	lst->AddImage(tex, ImVec2(x, vp->WorkPos.y), ImVec2(x + btn_w, vp->WorkPos.y + btn_h), ImVec2(s0, t0), ImVec2(s1, t1));

	ImVec2 sz(ImGui::CalcTextSize(lbl));
	if (snd) { ++x; ++y; }
	str2(ImVec2(x + (btn_w - sz.x) / 2, y), lbl);

	if (held && io.MouseDown[0] && io.MouseDownDuration[0] <= 0.0f)
		btnsel = lbl;

	if (!io.MouseDown[0] && btnsel == lbl) {
		btnsel.clear();
		if (held)
			return true;
	}

	return false;
}

bool UICache::frame_btn(const BackgroundColors &col, const char *lbl, float x, float y, float w, float h, float scale, bool invert) {
	ImGuiIO &io = ImGui::GetIO();

	float btn_w = w * scale, btn_h = h * scale;
	GLfloat right = x + btn_w, bottom = y + btn_h;

	// TODO select logic
	bool held = false, snd = false;

	if (io.MousePos.x >= x && io.MousePos.x < right && io.MousePos.y >= y && io.MousePos.y < bottom) {
		if (btnsel == lbl && io.MouseDown[0])
			snd = true;

		held = true;
	}

	SDL_Color coltbl[6];

	if (snd) {
		coltbl[0] = col.border[2];
		coltbl[1] = col.border[1];
		coltbl[2] = col.border[0];
		coltbl[3] = col.border[5];
		coltbl[4] = col.border[4];
		coltbl[5] = col.border[3];
	} else {
		coltbl[0] = col.border[0];
		coltbl[1] = col.border[1];
		coltbl[2] = col.border[2];
		coltbl[3] = col.border[3];
		coltbl[4] = col.border[4];
		coltbl[5] = col.border[5];
	}

	DrawLine(x, y, right, y, coltbl[0]);
	DrawLine(right - 1, y, right - 1, bottom - 1, coltbl[0]);

	DrawLine(x + 1, y + 1, right - 1, y + 1, coltbl[1]);
	DrawLine(right - 2, y + 1, right - 2, bottom - 2, coltbl[1]);

	DrawLine(x + 2, y + 2, right - 2, y + 2, coltbl[2]);
	DrawLine(right - 3, y + 2, right - 3, bottom - 3, coltbl[2]);

	DrawLine(x, y, x, bottom, coltbl[5]);
	DrawLine(x, bottom - 1, right, bottom - 1, coltbl[5]);

	DrawLine(x + 1, y + 1, x + 1, bottom - 1, coltbl[4]);
	DrawLine(x + 1, bottom - 2, right - 1, bottom - 2, coltbl[4]);

	DrawLine(x + 2, y + 2, x + 2, bottom - 2, coltbl[3]);
	DrawLine(x + 2, bottom - 3, right - 2, bottom - 3, coltbl[3]);

	ImVec2 sz(ImGui::CalcTextSize(lbl));
	if (snd) { ++x; ++y; }
	str2(ImVec2(x + (btn_w - sz.x) / 2, y + (btn_h - sz.y) / 2), lbl, invert);

	if (held && io.MouseDown[0] && io.MouseDownDuration[0] <= 0.0f)
		btnsel = lbl;

	bool activate = false;
	if (!io.MouseDown[0] && btnsel == lbl) {
		btnsel.clear();
		activate = held;
	}

	// A press and release can both arrive before the next frame samples the down edge.
	const ImVec2 &press = io.MouseClickedPos[0];
	float btn_left = right - btn_w, btn_top = bottom - btn_h;
	bool press_inside = press.x >= btn_left && press.x < right && press.y >= btn_top && press.y < bottom;
	if (!activate && held && press_inside && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
		activate = true;

	return activate;
}

void UICache::show_multiplayer_game() {
	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGuiIO &io = ImGui::GetIO();

	Assets &a = *e->assets.get();
	ImDrawList *lst = ImGui::GetBackgroundDrawList();

	// only use custom mouse if not hovering any imgui elements
	if (!io.WantCaptureMouse) {
		io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
		e->sdl->set_cursor(1);
	} else {
		io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
	}

	float menubar_bottom = vp->WorkPos.y;

	const ImageSet &s = a.anim_at(io::DrsId::gif_menubar0);
	const gfx::ImageRef &rtop = a.at(s.imgs[0]), &rbottom = a.at(s.imgs[1]);

	// TODO /scale/ui.scale/
	float scale = std::max(1.0f, e->font_scaling ? io.DisplaySize.y / WINDOW_HEIGHT_MAX : 1.0f);

	float menubar_left = vp->WorkPos.x;

	// align center if menubar smaller than screen dimensions
	float menubar_w = rtop.bnds.w * scale;
	float menubar_h = rtop.bnds.h * scale;

	if (vp->WorkSize.x > menubar_w)
		menubar_left = vp->WorkPos.x + (vp->WorkSize.x - menubar_w) / 2;

	if (e->cv.playerindex >= e->gv.players.size())
		return;
	PlayerView &p = e->gv.players[e->cv.playerindex];

	StrId age_id = StrId::age_stone;
	if (p.age == 2) age_id = StrId::age_tool;
	else if (p.age == 3) age_id = StrId::age_bronze;
	else if (p.age >= 4) age_id = StrId::age_iron;
	std::string age(e->txt(age_id));

	lst->AddImage(e->tex1, ImVec2(menubar_left, vp->WorkPos.y), ImVec2(menubar_left + menubar_w, vp->WorkPos.y + menubar_h), ImVec2(rtop.s0, rtop.t0), ImVec2(rtop.s1, rtop.t1));

	gmb_top.x = menubar_left;
	gmb_top.w = menubar_w;
	gmb_top.y = vp->WorkPos.y;
	gmb_top.h = menubar_h;

	float y = vp->WorkPos.y + 2 * scale;

	strnum(ImVec2(menubar_left + 32 * scale, y), p.res.wood);
	strnum(ImVec2(menubar_left + 99 * scale, y), p.res.food);
	strnum(ImVec2(menubar_left + 166 * scale, y), p.res.gold);
	strnum(ImVec2(menubar_left + 234 * scale, y), p.res.stone);

	// Check if the player is currently advancing to the next age so progress is always visible in the top bar.
	unsigned advancing_id = 0, advancing_left = 0;
	for (const Entity &ent : e->gv.entities) {
		if (ent.playerid == e->cv.playerindex && ent.is_alive() && is_building(ent.type) && ent.built && age_tech(ent.research_id)) {
			advancing_id = ent.research_id;
			advancing_left = ent.research_left;
			break;
		}
	}
	if (advancing_id) {
		const TechInfo *tech = tech_info(advancing_id);
		unsigned total = (tech ? std::max(1u, tech->seconds) : 1u) * DEFAULT_TICKS_PER_SECOND;
		float pct = std::clamp(1.0f - (float)advancing_left / (float)total, 0.0f, 1.0f);
		unsigned secs = (advancing_left + DEFAULT_TICKS_PER_SECOND - 1) / DEFAULT_TICKS_PER_SECOND;
		char abuf[96];
		snprintf(abuf, sizeof abuf, "%s %u%% (%us)", tech ? tech->name : "Next Age", (unsigned)(pct * 100.0f), secs);
		ImVec2 asz(ImGui::CalcTextSize(abuf));
		float ax = vp->WorkPos.x + (vp->WorkSize.x - asz.x) / 2;
		float ay = vp->WorkPos.y + 1 * scale;
		float bar_w = std::max(110.0f * scale, asz.x + 12 * scale);
		float bar_x = vp->WorkPos.x + (vp->WorkSize.x - bar_w) / 2;
		float bar_y = ay + asz.y + 1 * scale;
		float bar_h = 5 * scale;
		float pulse = 0.6f + 0.4f * (float)std::sin(anim_seconds() * 6.0);
		lst->AddRectFilled(ImVec2(bar_x, bar_y), ImVec2(bar_x + bar_w, bar_y + bar_h), IM_COL32(20, 16, 12, 230));
		lst->AddRectFilled(ImVec2(bar_x + 1, bar_y + 1), ImVec2(bar_x + 1 + (bar_w - 2) * pct, bar_y + bar_h - 1), IM_COL32(236, 178, 36, 255));
		lst->AddRect(ImVec2(bar_x, bar_y), ImVec2(bar_x + bar_w, bar_y + bar_h), IM_COL32(255, (int)(185 + 60 * pulse), 60, 255));
		str2(ImVec2(ax, ay), abuf);
	} else {
		ImVec2 sz(ImGui::CalcTextSize(age.c_str()));
		str2(ImVec2(vp->WorkPos.x + (vp->WorkSize.x - sz.x) / 2, y), age.c_str());
	}
	char pop[32];
	snprintf(pop, sizeof pop, "%u/%u", p.pop, p.pop_cap);
	str2(ImVec2(menubar_left + 280 * scale, y), pop);

	// draw menu button
	
	const ImageSet &btns_s = a.anim_at(io::DrsId::gif_menu_btn_small0);
	const gfx::ImageRef &rbtns = a.at(btns_s.imgs[0]);

	float menubar_right = std::min(io.DisplaySize.x, menubar_left + menubar_w);

	float btn_w = rbtns.bnds.w * scale;
	float btn_left = menubar_right - btn_w;

	const ImageSet &btnm_s = a.anim_at(io::DrsId::gif_menu_btn_medium0);
	const gfx::ImageRef &rbtnm = a.at(btnm_s.imgs[0]);

	bool open_quit_confirm = false, open_save = false;
	if (ImGui::BeginPopup("MenuPopup")) {
		if (e->menu_state == MenuState::singleplayer_game) {
			if (ImGui::MenuItem("Save Game", nullptr, false, e->can_save()))
				open_save = true;
			if (ImGui::MenuItem("Quick Save", "F5", false, e->can_save()))
				e->quick_save();
		}

		if (ImGui::MenuItem("Achievements"))
			e->m_show_achievements = !e->m_show_achievements;

		if (ImGui::MenuItem("Quit")) {
			open_quit_confirm = true;
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}

	e->show_save_dialog(open_save);

	if (open_quit_confirm)
		ImGui::OpenPopup("Confirm Quit");

	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (ImGui::BeginPopupModal("Confirm Quit", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
		ImGui::TextUnformatted("Are you sure you want to quit the current game?");
		ImGui::Spacing();
		if (e->can_save()) {
			if (ImGui::Button("Save and Quit", ImVec2(150, 0))) {
				e->sfx.play_sfx(SfxId::ui_click);
				if (e->save_game(save_path("Quick save"), "Quick save"))
					e->quit_game(MenuState::start);
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
		}
		if (ImGui::Button("Quit", ImVec2(110, 0))) {
			e->sfx.play_sfx(SfxId::ui_click);
			e->quit_game(e->cv.victory ? MenuState::victory : MenuState::defeat);
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2(110, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
			e->sfx.play_sfx(SfxId::ui_click);
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	// TODO convert into retained gui elements
	if (menu_btn(e->tex1, a, "Menu", btn_left, scale, true)) {
		e->sfx.play_sfx(SfxId::ui_click);
		ImGui::OpenPopup("MenuPopup");
	}

	btn_left -= rbtnm.bnds.w * scale;
	if (menu_btn(e->tex1, a, "Diplomacy", btn_left, scale, false)) {
		e->sfx.play_sfx(SfxId::ui_click);
		e->show_diplomacy = !e->show_diplomacy;
	}

	btn_left -= rbtns.bnds.w * scale;
	if (menu_btn(e->tex1, a, "Chat", btn_left, scale, true)) {
		e->sfx.play_sfx(SfxId::ui_click);
		e->show_chat_history = !e->show_chat_history;
		if (e->show_chat_history) {
			e->show_chat = false;
			e->chat_focus = true;
		}
	}

	menubar_bottom += menubar_h;
	const float strip_y = menubar_bottom;
	menubar_bottom += std::ceil(ImGui::GetTextLineHeight()) + 6.0f * scale;

	// Always draw fading on-screen chat messages (AoE1 TMessagePanel style)
	e->show_chat_overlay(menubar_left, menubar_bottom, scale);

	// Draw quick Enter chat bar or full scrollable Chat History dialog
	e->show_ingame_chat_ui(menubar_left, menubar_bottom, scale);

	menubar_w = rbottom.bnds.w * scale;
	menubar_h = rbottom.bnds.h * scale;

	float top = vp->WorkPos.y + vp->WorkSize.y - menubar_h;

	lst->AddImage(e->tex1, ImVec2(menubar_left, top), ImVec2(menubar_left + menubar_w, top + menubar_h), ImVec2(rbottom.s0, rbottom.t0), ImVec2(rbottom.s1, rbottom.t1));

	gmb_bottom.x = menubar_left;
	gmb_bottom.w = menubar_w;
	gmb_bottom.y = top;
	gmb_bottom.h = menubar_h;

	show_hud_selection(menubar_left, top, menubar_h);
	show_minimap(menubar_left, top, menubar_w, menubar_h);
	show_idle_villager_badge();
	show_resource_strip((float)gmb_top.x, strip_y);
	show_status_line(menubar_left, top);

	if (e->m_show_achievements)
		e->show_multiplayer_achievements();

	if (e->show_diplomacy)
		e->show_multiplayer_diplomacy();

	const PlayerView *local_pv = e->cv.playerindex < e->gv.players.size() ? &e->gv.players[e->cv.playerindex] : nullptr;
	const bool local_defeated = local_pv && !local_pv->alive;
	const bool show_end_state = e->cv.gameover || local_defeated;
	const bool is_victory = e->cv.gameover && e->cv.victory;

	if (show_end_state) {
		const char *headline = is_victory ? "You are victorious!" : "You were defeated!";
		if (!gameover_dismissed) {
			ImGuiIO &io = ImGui::GetIO();
			float pw = std::min(460.0f, io.DisplaySize.x - 40.0f);
			float ph = 166.0f;
			float px = (io.DisplaySize.x - pw) * 0.5f;
			float py = (io.DisplaySize.y - ph) * 0.5f;

			ImGui::SetNextWindowPos(ImVec2(px, py), ImGuiCond_Always);
			ImGui::SetNextWindowSize(ImVec2(pw, ph), ImGuiCond_Always);
			ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
				| ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse
				| ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground;

			if (ImGui::Begin("##end_game_banner", nullptr, flags)) {
				ImDrawList *dl = ImGui::GetWindowDrawList();
				const BackgroundColors &bcol = a.bkg_cols.at(is_victory ? io::DrsId::bkg_victory : io::DrsId::bkg_defeat);
				draw_beveled_panel(dl, px, py, pw, ph, bcol, 232);

				{
					FontGuard fg(fnt.copper2);
					ImVec2 hsz = ImGui::CalcTextSize(headline);
					ImVec2 hpos(px + (pw - hsz.x) * 0.5f, py + 22.0f);
					dl->AddText(ImVec2(hpos.x + 2, hpos.y + 2), IM_COL32(0, 0, 0, 220), headline);
					dl->AddText(hpos, is_victory ? IM_COL32(252, 214, 96, 255) : IM_COL32(236, 118, 92, 255), headline);
				}

				const char *sub = "The entire map has been revealed.";
				ImVec2 ssz = ImGui::CalcTextSize(sub);
				ImVec2 spos(px + (pw - ssz.x) * 0.5f, py + 72.0f);
				dl->AddText(ImVec2(spos.x + 1, spos.y + 1), IM_COL32(0, 0, 0, 200), sub);
				dl->AddText(spos, IM_COL32(230, 216, 188, 255), sub);

				float bw = (pw - 56.0f) * 0.5f;
				float bh = 38.0f;
				float by = py + ph - bh - 18.0f;
				if (classic_button("##end_watch", "Watch Map", px + 20.0f, by, bw, bh,
					bcol, e->sfx)) {
					gameover_dismissed = true;
				}
				if (classic_button("##end_quit", "Achievements", px + 36.0f + bw, by, bw, bh,
					bcol, e->sfx)) {
					e->quit_game(is_victory ? MenuState::victory : MenuState::defeat);
				}
			}
			ImGui::End();
		} else {
			// Unobtrusive spectating pill at top-center
			const char *tag = is_victory ? "Victory — Watching Map" : "Defeated — Watching Map";
			ImVec2 tsz = ImGui::CalcTextSize(tag);
			float tx = vp->WorkPos.x + (vp->WorkSize.x - tsz.x) * 0.5f;
			float ty = menubar_bottom + 6.0f;
			lst->AddRectFilled(ImVec2(tx - 10, ty - 3), ImVec2(tx + tsz.x + 10, ty + tsz.y + 3), IM_COL32(20, 15, 11, 205), 3.0f);
			lst->AddRect(ImVec2(tx - 10, ty - 3), ImVec2(tx + tsz.x + 10, ty + tsz.y + 3), IM_COL32(180, 146, 82, 220), 3.0f);
			str2(ImVec2(tx, ty), tag);
		}
	} else if (e->client && !e->client->is_running()) {
		str_scream("Game Paused");
	}
}

}
