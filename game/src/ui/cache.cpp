#include "../ui.hpp"

#include "../debug.hpp"
#include "../engine.hpp"
#include "../world/production.hpp"
#include "building_gfx.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace aoe {

namespace ui {

ImDrawList *bkg = nullptr;
ImGuiIO *gui = nullptr;
ImGuiViewport *vp = nullptr;

UICache::UICache()
	: civs(), e(nullptr), entities(), entities_deceased(), particles(), selected(), display_area()
	, left(0), top(0), scale(1)
	, btnsel()
	, t_imgs()
	, fd(), fd2(ImGuiFileBrowserFlags_EnterNewFilename)
	, scn(), scn_edit(), scn_game(), mem(), gmb_top(), gmb_bottom()
	, select_started(false), multi_select(false), btn_left(false)
	, build_menu(-1), placing(-1), start_x(0), start_y(0), cam_started(false)
	, help_line(), notice_line(), notice_until(0), hud_buttons(), state(HudState::start) {}

static double notice_now() {
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void UICache::expire_notice() const {
	if (!notice_line.empty() && notice_until > 0 && notice_now() >= notice_until)
		notice_line.clear();
}

const std::string &UICache::notice() const {
	expire_notice();
	return notice_line;
}

void UICache::show_notice(const std::string &text) {
	notice_line = text;
	// TMessagePanel hides bad messages after show_message_interval 8000 ms.
	notice_until = notice_now() + 8.0;
}

static constexpr bool point_in_rect(float x, float y, const SDL_Rect &rect)
{
	return x >= rect.x && y >= rect.y && x < rect.x + rect.w && y < rect.y + rect.h;
}

bool UICache::point_in_hud(float x, float y) const {
	if (point_in_rect(x, y, gmb_top) || point_in_rect(x, y, gmb_bottom))
		return true;
	for (const SDL_Rect &r : hud_overlay_rects) {
		if (point_in_rect(x, y, r))
			return true;
	}
	return false;
}

unsigned UICache::player_index() const {
	return e->cv.playerindex;
}

void UICache::filter_area_selection(std::vector<IdPoolRef> &refs) const {
	// filter all non controllable entities
	bool has_units = false, has_buildings = false;

	for (auto it = refs.begin(); it != refs.end();) {
		IdPoolRef ref = *it;
		Entity *ent = e->gv.try_get(ref);

		if (!ent || player_index() != ent->playerid) {
			it = refs.erase(it);
			continue;
		}

		if (is_building(ent->type))
			has_buildings = true;
		else if (!is_resource(ent->type))
			has_units = true;

		++it;
	}

	// prefer selecting units over buildings
	if (has_units) {
		for (auto it = refs.begin(); it != refs.end();) {
			IdPoolRef ref = *it;
			Entity *ent = e->gv.try_get(ref);

			if (!ent || is_building(ent->type) || is_resource(ent->type))
				it = refs.erase(it);
			else
				++it;
		}
	} else if (has_buildings) {
		for (auto it = refs.begin(); it != refs.end();) {
			IdPoolRef ref = *it;
			Entity *ent = e->gv.try_get(ref);

			if (!ent || !is_building(ent->type))
				it = refs.erase(it);
			else
				++it;
		}
	}
}

void UICache::update_hover_and_preview() {
	hovered = invalid_ref;
	drag_preview.clear();

	ImGuiIO &io = ImGui::GetIO();
	if (io.WantCaptureMouse || placing >= 0)
		return;

	if (multi_select) {
		SDL_Rect area;
		area.x = (int)std::min(start_x, io.MousePos.x);
		area.y = (int)std::min(start_y, io.MousePos.y);
		area.w = (int)std::max(start_x, io.MousePos.x) - area.x;
		area.h = (int)std::max(start_y, io.MousePos.y) - area.y;
		collect(drag_preview, area);
		filter_area_selection(drag_preview);
		return;
	}

	if (point_in_hud(io.MousePos.x, io.MousePos.y))
		return;

	std::vector<IdPoolRef> hits;
	collect(hits, io.MousePos.x, io.MousePos.y);
	if (!hits.empty())
		hovered = hits.front();
}

void UICache::mouse_left_process() {
	ZoneScoped;

	ImGuiIO &io = ImGui::GetIO();

	const bool pressed = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
	const bool released = ImGui::IsMouseReleased(ImGuiMouseButton_Left);
	const bool down = io.MouseDown[0];
	btn_left = down;

	if (minimap_left_input()) {
		select_started = false;
		multi_select = false;
		return;
	}

	if (pressed) {
		// ignore starting a map selection when clicking on the HUD bars or overlay badges
		if (!point_in_hud(io.MousePos.x, io.MousePos.y)) {
			select_started = true;
			multi_select = false;
			start_x = io.MousePos.x;
			start_y = io.MousePos.y;
		}
	}

	if (!select_started)
		return;

	// Use an 8px drag threshold so natural hand/trackpad micro-movement during a click doesn't trigger box-select.
	float dx = io.MousePos.x - start_x;
	float dy = io.MousePos.y - start_y;
	if (dx * dx + dy * dy >= 64.0f)
		multi_select = true;

	// Wait until release (also handles same-frame press+release taps cleanly).
	if (down && !released)
		return;

	bool select_area = multi_select;
	multi_select = select_started = false;

	if (placing >= 0) {
		int tx = 0, ty = 0;
		if (pick_tile(io.MousePos.x, io.MousePos.y, tx, ty)) {
			EntityType type = (EntityType)placing;
			std::optional<Entity> worker = first_selected_worker();
			if (e->client && worker.has_value() && placement_valid(type, tx, ty)) {
				pending_builders.clear();
				for (IdPoolRef ref : selected) {
					if (ref == worker->ref)
						continue;
					Entity *ent = e->gv.try_get(ref);
					if (ent && ent->is_alive() && is_worker(ent->type) && ent->playerid == player_index())
						pending_builders.push_back(ref);
				}
				pending_place_type = type;
				pending_place_tx = tx;
				pending_place_ty = ty;
				e->client->entity_place(worker->ref, type, (unsigned)tx, (unsigned)ty);
				placing = -1;
				play_sfx(SfxId::hud_click);
			} else {
				play_sfx(SfxId::invalid_select);
			}
		}
		return;
	}

	if (!select_area && point_in_hud(io.MousePos.x, io.MousePos.y))
		return;

	build_menu = -1;

	if (select_area) {
		SDL_Rect area;

		area.x = (int)std::min(start_x, io.MousePos.x);
		area.y = (int)std::min(start_y, io.MousePos.y);
		area.w = (int)std::max(start_x, io.MousePos.x) - area.x;
		area.h = (int)std::max(start_y, io.MousePos.y) - area.y;

		collect(this->selected, area);
		filter_area_selection(this->selected);
	} else {
		collect(this->selected, io.MousePos.x, io.MousePos.y);
		if (!this->selected.empty())
			this->selected.resize(1);
	}

	if (this->selected.empty())
		return;

	IdPoolRef ref = *this->selected.begin();
	Entity *ent = e->gv.try_get(ref);
	assert(ent);

	if (ent && player_index() == ent->playerid) {
		SfxId sfx = SfxId::ui_click;
		if (is_building(ent->type) && !ent->built)
			sfx = SfxId::bld_foundation;
		else if (is_worker(ent->type))
			sfx = SfxId::villager_random;
		else if (is_boat(ent->type))
			sfx = SfxId::ship_select;
		else if (is_tower(ent->type))
			sfx = SfxId::bld_tower;
		else if (is_wall(ent->type))
			sfx = SfxId::bld_wall;
		else {
			switch (ent->type) {
			case EntityType::town_center:       sfx = SfxId::towncenter; break;
			case EntityType::barracks:          sfx = SfxId::barracks; break;
			case EntityType::house:             sfx = SfxId::bld_house; break;
			case EntityType::granary:           sfx = SfxId::bld_granary; break;
			case EntityType::storage_pit:       sfx = SfxId::bld_storage; break;
			case EntityType::dock:              sfx = SfxId::bld_dock; break;
			case EntityType::market:            sfx = SfxId::bld_market; break;
			case EntityType::farm:              sfx = SfxId::bld_farm; break;
			case EntityType::archery_range:     sfx = SfxId::bld_archery; break;
			case EntityType::stable:            sfx = SfxId::bld_stable; break;
			case EntityType::academy:           sfx = SfxId::bld_academy; break;
			case EntityType::siege_workshop:    sfx = SfxId::bld_siege; break;
			case EntityType::temple:            sfx = SfxId::bld_temple; break;
			case EntityType::government_center: sfx = SfxId::bld_gov; break;
			case EntityType::wonder:            sfx = SfxId::bld_wonder; break;
			case EntityType::priest:            sfx = SfxId::priest; break;
			case EntityType::melee1:
			case EntityType::axeman:
			case EntityType::short_swordsman:
			case EntityType::broad_swordsman:
			case EntityType::long_swordsman:
			case EntityType::legion:
			case EntityType::hoplite:
			case EntityType::phalanx:
			case EntityType::centurion:
				sfx = SfxId::military_select;
				break;
			case EntityType::slinger:
			case EntityType::bowman:
			case EntityType::improved_bowman:
			case EntityType::composite_bowman:
				sfx = SfxId::archer_select;
				break;
			case EntityType::scout:
			case EntityType::cavalry:
			case EntityType::heavy_cavalry:
			case EntityType::cataphract:
			case EntityType::camel_rider:
			case EntityType::chariot:
			case EntityType::scythe_chariot:
			case EntityType::chariot_archer:
			case EntityType::horse_archer:
			case EntityType::heavy_horse_archer:
				sfx = SfxId::cavalry_select;
				break;
			case EntityType::war_elephant:
			case EntityType::armored_elephant:
			case EntityType::elephant_archer:
				sfx = SfxId::elephant_select;
				break;
			case EntityType::ballista:
			case EntityType::helepolis:
			case EntityType::stone_thrower:
			case EntityType::catapult:
			case EntityType::heavy_catapult:
				sfx = SfxId::siege_select;
				break;
			default:
				break;
			}
		}
		if (sfx != SfxId::ui_click)
			e->sfx.play_sfx(sfx);
	}
}

void UICache::mouse_right_process() {
	ZoneScoped;

	ImGuiIO &io = ImGui::GetIO();

	if (!(io.MouseDown[1] && io.MouseDownDuration[1] <= 0.0f))
		return;

	if (minimap_right_input())
		return;

	if (placing >= 0) {
		placing = -1;
		return;
	}

	if (point_in_hud(io.MousePos.x, io.MousePos.y))
		return;

	if (!e->client || selected.empty())
		return;

	// find visual tile
	Assets &a = *e->assets.get();
	const gfx::ImageRef &t0 = a.at(t_imgs[0].imgs[0]);
	const gfx::ImageRef &t1 = a.at(t_imgs[1].imgs[0]);
	const gfx::ImageRef &t2 = a.at(t_imgs[2].imgs[0]);
	const gfx::ImageRef &t3 = a.at(t_imgs[3].imgs[0]);

	const gfx::ImageRef tt[] = { t0, t1, t2, t3 };
	GameView &gv = e->gv;

	ImGuiViewport *vp = ImGui::GetMainViewport();

	float mx = io.MousePos.x, my = io.MousePos.y;

	//printf("right click at %.2f,%.2f\n", mx, my);

	if (!selected.empty()) {
		std::vector<IdPoolRef> targets;
		collect(targets, mx, my);

		if (!targets.empty()) {
			const unsigned me = e->cv.playerindex;
			bool has_priest_sel = false;
			for (IdPoolRef r : selected) {
				if (Entity *se = e->gv.try_get(r); se && se->playerid == me && se->type == EntityType::priest) {
					has_priest_sel = true;
					break;
				}
			}
			// Pick the first actionable target; ignore friendly non-building units unless healing with a Priest
			// so right-clicking onto a friendly unit group falls through to ground movement.
			IdPoolRef t = invalid_ref;
			for (IdPoolRef cand : targets) {
				if (Entity *ce = e->gv.try_get(cand)) {
					if (ce->playerid == me && !is_building(ce->type) && !is_resource(ce->type)) {
						if (has_priest_sel && ce->is_alive() && ce->stats.hp < ce->stats.maxhp) {
							t = cand;
							break;
						}
						continue;
					}
					t = cand;
					break;
				}
			}

			if (t != invalid_ref) {
				if (Entity *te = e->gv.try_get(t)) {
					bool is_atk = te->playerid != me && (te->playerid != Player::gaia || (is_fauna(te->type) && te->is_alive())) && !is_resource(te->type);
					target_flashes.push_back({t, te->x, te->y, ImGui::GetTime(), 0.65, is_atk});
				}

				bool played_cmd = false;
				for (IdPoolRef r : selected) {
					Entity *ent = e->gv.try_get(r);
					if (!ent)
						continue;
					e->client->entity_infer(ent->ref, t);
					if (!played_cmd && ent->playerid == me && !is_building(ent->type) && !is_resource(ent->type)) {
						played_cmd = true;
						if (is_worker(ent->type)) play_sfx(SfxId::villager_move);
						else if (is_boat(ent->type)) play_sfx(SfxId::ship_move);
						else if (ent->type == EntityType::priest) play_sfx(SfxId::priest_move);
						else if (ent->type == EntityType::war_elephant || ent->type == EntityType::armored_elephant || ent->type == EntityType::elephant_archer) play_sfx(SfxId::elephant_move);
						else if (ent->type >= EntityType::ballista && ent->type <= EntityType::heavy_catapult) play_sfx(SfxId::siege_move);
						else if (ent->type == EntityType::chariot_archer || ent->type == EntityType::horse_archer || ent->type == EntityType::heavy_horse_archer || (ent->type >= EntityType::scout && ent->type <= EntityType::scythe_chariot)) play_sfx(SfxId::cavalry_move);
						else if (ent->type >= EntityType::slinger && ent->type <= EntityType::composite_bowman) play_sfx(SfxId::archer_move);
						else play_sfx(SfxId::military_move);
					}
				}

				return;
			}
		}
	}

	// no entities found to interact with, search tiles front-to-back
	for (auto it = display_area.rbegin(); it != display_area.rend(); ++it) {
		VisualTile &vt = *it;
		if (mx >= vt.bnds.x && mx < vt.bnds.x + vt.bnds.w && my >= vt.bnds.y && my < vt.bnds.y + vt.bnds.h) {
			// get actual image
			uint16_t id = gv.t.tile_at(vt.tx, vt.ty);
			uint8_t h = gv.t.h_at(vt.tx, vt.ty);
			if (!id) {
				// TODO does not work yet :/
				// unexplored tiles should still be clickable
				// use dummy id, which may be sligthly inaccurate
				id = 0;
				continue;
			}
			if (Terrain::tile_hasoverlay(id))
				id = Terrain::tile_id(Terrain::tile_base(id), Terrain::tile_img(id) & ~0x1e00u);

			const gfx::ImageRef &r = imgtile(id);

			int y = (int)(my - vt.bnds.y);

			// ignore if out of range
			if (y < 0 || y >= r.mask.size())
				continue;

			auto row = r.mask.at(y);
			int x = (int)(mx - vt.bnds.x);

			// ignore if point not on line
			if (x < row.first || x >= row.second)
				continue;

			// TODO determine precise value, now we always use tile's center
			//printf("clicked on %d,%d\n", vt.tx, vt.ty);

			bool played_cmd = false;
			const unsigned me = e->cv.playerindex;
			for (IdPoolRef ref : selected) {
				Entity *ent = e->gv.try_get(ref);
				if (!ent)
					continue;

				e->client->entity_move(ent->ref, vt.tx, vt.ty);
				if (!played_cmd && ent->playerid == me && !is_building(ent->type) && !is_resource(ent->type)) {
					played_cmd = true;
					if (is_worker(ent->type)) play_sfx(SfxId::villager_move);
					else if (is_boat(ent->type)) play_sfx(SfxId::ship_move);
					else if (ent->type == EntityType::priest) play_sfx(SfxId::priest_move);
					else if (ent->type == EntityType::war_elephant || ent->type == EntityType::armored_elephant || ent->type == EntityType::elephant_archer) play_sfx(SfxId::elephant_move);
					else if (ent->type >= EntityType::ballista && ent->type <= EntityType::heavy_catapult) play_sfx(SfxId::siege_move);
					else if (ent->type == EntityType::chariot_archer || ent->type == EntityType::horse_archer || ent->type == EntityType::heavy_horse_archer || (ent->type >= EntityType::scout && ent->type <= EntityType::scythe_chariot)) play_sfx(SfxId::cavalry_move);
					else if (ent->type >= EntityType::slinger && ent->type <= EntityType::composite_bowman) play_sfx(SfxId::archer_move);
					else play_sfx(SfxId::military_move);
				}
			}
			return;
		}
	}

	//printf("nothing selected\n");
}

bool UICache::pick_tile(float mx, float my, int &tx, int &ty) {
	for (auto it = display_area.rbegin(); it != display_area.rend(); ++it) {
		VisualTile &vt = *it;
		if (mx < vt.bnds.x || mx >= vt.bnds.x + vt.bnds.w || my < vt.bnds.y || my >= vt.bnds.y + vt.bnds.h)
			continue;

		uint16_t id = e->gv.t.tile_at(vt.tx, vt.ty);
		if (!id)
			continue;
		if (Terrain::tile_hasoverlay(id))
			id = Terrain::tile_id(Terrain::tile_base(id), Terrain::tile_img(id) & ~0x1e00u);

		const gfx::ImageRef &r = imgtile(id);
		int y = (int)(my - vt.bnds.y);
		if (y < 0 || y >= (int)r.mask.size())
			continue;

		auto row = r.mask.at(y);
		int x = (int)(mx - vt.bnds.x);
		if (x < row.first || x >= row.second)
			continue;

		tx = vt.tx;
		ty = vt.ty;
		return true;
	}

	return false;
}

bool UICache::placement_valid(EntityType type, int tx, int ty) {
	if ((unsigned)type >= entity_info.size())
		return false;
	if (!e->gv.t.terrain_allows_building(type, tx, ty))
		return false;

	auto pv = e->gv.players.size() > player_index() ? &e->gv.players[player_index()] : nullptr;
	if (!pv || !pv->res.can_afford(civ_building_cost(pv->init.civ, type)))
		return false;
	bool required = true;
	for (const BuildRule &rule : build_rules()) {
		if (rule.building != type || rule.requires_building == EntityType::max)
			continue;
		required = false;
		for (const Entity &other : e->gv.entities)
			if (other.playerid == player_index() && other.type == rule.requires_building && other.is_alive() && other.built)
				required = true;
	}
	if (!can_build(pv->init.civ, pv->age, pv->techs, type, required))
		return false;

	int span = std::max(1, (int)entity_info.at((unsigned)type).size);
	int x0 = tx - span / 2, y0 = ty - span / 2;

	for (const Entity &other : e->gv.entities) {
		if (!other.is_alive() || is_stump(other.type) || other.type == EntityType::bird1)
			continue;
		if (other.playerid != player_index() && other.playerid != Player::gaia && tile_fog((int)other.x, (int)other.y) < 2)
			continue;
		if (other.playerid == player_index() && is_worker(other.type)
			&& std::find(selected.begin(), selected.end(), other.ref) != selected.end())
			continue;

		int ox = (int)other.x, oy = (int)other.y;
		if (ox >= x0 && oy >= y0 && ox < x0 + span && oy < y0 + span)
			return false;

		if (is_building(other.type)) {
			int ospan = std::max(1, (int)entity_info.at((unsigned)other.type).size);
			int ox0 = ox - ospan / 2, oy0 = oy - ospan / 2;
			if (x0 < ox0 + ospan && x0 + span > ox0 && y0 < oy0 + ospan && y0 + span > oy0)
				return false;
		}
	}

	return true;
}

void UICache::show_placement() {
	if (placing < 0 || player_index() >= e->gv.players.size())
		return;

	ImGuiIO &io = ImGui::GetIO();
	if (point_in_hud(io.MousePos.x, io.MousePos.y))
		return;
	int tx = 0, ty = 0;
	if (!pick_tile(io.MousePos.x, io.MousePos.y, tx, ty))
		return;

	EntityType type = (EntityType)placing;
	Assets &a = *e->assets.get();
	ImVec2 tpos(building_pos(type, tx, ty));
	ImU32 tint = placement_valid(type, tx, ty) ? IM_COL32(120, 255, 120, 180) : IM_COL32(255, 80, 80, 180);

	const PlayerView &owner = e->gv.players[player_index()];
	for (const BldLayer &layer : building_layers(type, owner.init.civ, owner.age, anim_seconds(), wall_facet(false, false, false, false), a.native_pack)) {
		const ImageSet &set = a.anim_at((io::DrsId)layer.slp);
		const gfx::ImageRef &img = a.at(set.try_at(player_index(), layer.frame < set.count() ? layer.frame : 0));
		float x0 = tpos.x + layer.dx - img.hotspot_x;
		float y0 = tpos.y + layer.dy - img.hotspot_y;
		bkg->AddImage(e->tex1, ImVec2(x0, y0), ImVec2(x0 + img.bnds.w, y0 + img.bnds.h), ImVec2(img.s0, img.t0), ImVec2(img.s1, img.t1), tint);
	}
}

}

}
