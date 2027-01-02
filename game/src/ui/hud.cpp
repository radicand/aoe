#include "../ui.hpp"

#include "../engine.hpp"
#include "../engine/assets.hpp"
#include "../world/entity_info.hpp"
#include "../world/production.hpp"
#include "building_gfx.hpp"
#include "../legacy/legacy.hpp"
#include "../legacy/limits.hpp"

#include <minmax.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include <tracy/Tracy.hpp>

namespace aoe {

namespace ui {

static std::string lang_text(unsigned id, const char *fallback) {
	return old_lang.find_id(id, fallback);
}

static std::string cost_help(const std::string &command, const Resources &cost) {
	std::string msg = command;
	std::string costs;
	auto add = [&](unsigned id, const char *fallback, int amount) {
		if (amount <= 0)
			return;
		if (!costs.empty())
			costs += "  ";
		costs += lang_text(id, fallback);
		costs += ": ";
		costs += std::to_string(amount);
	};
	add(4301, "Food", cost.food);
	add(4302, "Wood", cost.wood);
	add(4303, "Stone", cost.stone);
	add(4304, "Gold", cost.gold);
	if (!costs.empty()) {
		msg += " (";
		msg += costs;
		msg += ")";
	}
	return msg;
}

static unsigned build_command_id(EntityType type) {
	switch (type) {
	case EntityType::town_center: return 6255;
	case EntityType::barracks: return 6008;
	case EntityType::house: return 6119;
	case EntityType::granary: return 6107;
	case EntityType::storage_pit: return 6193;
	case EntityType::dock: return 6083;
	case EntityType::archery_range: return 6154;
	case EntityType::stable: return 6192;
	case EntityType::farm: return 6088;
	case EntityType::market: return 6132;
	case EntityType::academy: return 6002;
	case EntityType::siege_workshop: return 6162;
	case EntityType::temple: return 6195;
	case EntityType::government_center: return 6106;
	case EntityType::watch_tower: return 6300;
	case EntityType::sentry_tower: return 6160;
	case EntityType::guard_tower: return 6117;
	case EntityType::ballista_tower: return 6335;
	case EntityType::wall: return 6299;
	case EntityType::stone_wall: return 6298;
	case EntityType::fortified_wall: return 6297;
	case EntityType::wonder: return 6334;
	default: return 0;
	}
}

static unsigned train_command_id(EntityType type) {
	switch (type) {
	case EntityType::villager: return 6131;
	case EntityType::melee1: return 6183;
	case EntityType::axeman: return 6184;
	case EntityType::short_swordsman: return 6185;
	case EntityType::broad_swordsman: return 6186;
	case EntityType::long_swordsman: return 6187;
	case EntityType::legion: return 6340;
	case EntityType::bowman: return 6170;
	case EntityType::improved_bowman: return 6171;
	case EntityType::composite_bowman: return 6172;
	case EntityType::chariot_archer: return 6180;
	case EntityType::horse_archer: return 6178;
	case EntityType::heavy_horse_archer: return 6339;
	case EntityType::elephant_archer: return 6181;
	case EntityType::scout: return 6190;
	case EntityType::chariot: return 6179;
	case EntityType::cavalry: return 6176;
	case EntityType::heavy_cavalry: return 6177;
	case EntityType::cataphract: return 6341;
	case EntityType::war_elephant: return 6182;
	case EntityType::hoplite: return 6188;
	case EntityType::phalanx: return 6189;
	case EntityType::centurion: return 6342;
	case EntityType::ballista: return 6173;
	case EntityType::helepolis: return 6337;
	case EntityType::stone_thrower: return 6174;
	case EntityType::catapult: return 6175;
	case EntityType::heavy_catapult: return 6338;
	case EntityType::priest: return 6153;
	case EntityType::fishing_ship: return 6010;
	case EntityType::trade_ship: return 6012;
	case EntityType::transport_ship: return 6013;
	case EntityType::scout_ship: return 6015;
	case EntityType::war_galley: return 6016;
	case EntityType::trireme: return 6017;
	default: return 0;
	}
}

static unsigned build_help_id(EntityType type) {
	switch (type) {
	case EntityType::town_center: return 39719;
	case EntityType::barracks: return 39472;
	case EntityType::house: return 39583;
	case EntityType::granary: return 39570;
	case EntityType::storage_pit: return 39657;
	case EntityType::dock: return 39547;
	case EntityType::archery_range: return 39618;
	case EntityType::stable: return 39656;
	case EntityType::farm: return 39552;
	case EntityType::market: return 39596;
	case EntityType::academy: return 39465;
	case EntityType::siege_workshop: return 39626;
	case EntityType::temple: return 39659;
	case EntityType::government_center: return 39569;
	case EntityType::watch_tower: return 39764;
	case EntityType::sentry_tower: return 39624;
	case EntityType::guard_tower: return 39581;
	case EntityType::ballista_tower: return 39607;
	case EntityType::wall: return 39763;
	case EntityType::stone_wall: return 39762;
	case EntityType::fortified_wall: return 39761;
	case EntityType::wonder: return 39798;
	default: return 0;
	}
}

static char build_hotkey_char(EntityType type) {
	switch (type) {
	case EntityType::house: return 'E';
	case EntityType::barracks: return 'B';
	case EntityType::granary: return 'G';
	case EntityType::storage_pit: return 'S';
	case EntityType::dock: return 'D';
	case EntityType::market: return 'M';
	case EntityType::archery_range: return 'A';
	case EntityType::stable: return 'L';
	case EntityType::academy: return 'C';
	case EntityType::siege_workshop: return 'K';
	case EntityType::temple: return 'P';
	case EntityType::government_center: return 'V';
	case EntityType::watch_tower:
	case EntityType::sentry_tower:
	case EntityType::guard_tower:
	case EntityType::ballista_tower: return 'T';
	case EntityType::wall:
	case EntityType::stone_wall:
	case EntityType::fortified_wall: return 'W';
	case EntityType::farm: return 'F';
	case EntityType::town_center: return 'N';
	case EntityType::wonder: return 'O';
	default: return 0;
	}
}

static char train_hotkey_char(EntityType type) {
	switch (type) {
	case EntityType::villager: return 'C';
	case EntityType::melee1:
	case EntityType::axeman:
	case EntityType::short_swordsman:
	case EntityType::broad_swordsman:
	case EntityType::long_swordsman:
	case EntityType::legion: return 'T';
	case EntityType::slinger: return 'S';
	case EntityType::bowman:
	case EntityType::improved_bowman:
	case EntityType::composite_bowman: return 'A';
	case EntityType::chariot_archer: return 'C';
	case EntityType::horse_archer:
	case EntityType::heavy_horse_archer: return 'H';
	case EntityType::elephant_archer: return 'E';
	case EntityType::scout: return 'S';
	case EntityType::chariot:
	case EntityType::scythe_chariot: return 'C';
	case EntityType::camel_rider: return 'M';
	case EntityType::cavalry:
	case EntityType::heavy_cavalry:
	case EntityType::cataphract: return 'V';
	case EntityType::war_elephant:
	case EntityType::armored_elephant: return 'E';
	case EntityType::hoplite:
	case EntityType::phalanx:
	case EntityType::centurion: return 'H';
	case EntityType::stone_thrower:
	case EntityType::catapult:
	case EntityType::heavy_catapult: return 'C';
	case EntityType::ballista:
	case EntityType::helepolis: return 'B';
	case EntityType::priest: return 'P';
	case EntityType::fishing_ship: return 'F';
	case EntityType::trade_ship: return 'R';
	case EntityType::transport_ship: return 'T';
	case EntityType::scout_ship:
	case EntityType::war_galley:
	case EntityType::trireme: return 'S';
	case EntityType::fire_galley: return 'G';
	default: return 0;
	}
}

static std::string with_hotkey(char hk, const std::string &base) {
	if (!hk)
		return base;
	std::string out("[");
	out.push_back(hk);
	out += "] ";
	out += base;
	return out;
}

static std::string build_help_text(EntityType type, const std::string &base) {
	std::string prefixed = with_hotkey(build_hotkey_char(type), base);
	unsigned hid = build_help_id(type);
	if (!hid)
		return prefixed;
	std::string desc = old_lang.find_id(hid, "");
	if (desc.empty())
		return prefixed;
	size_t dash = desc.find(" - ");
	if (dash != std::string::npos && dash + 3 < desc.size())
		desc = desc.substr(dash + 3);
	return prefixed + " - " + desc;
}

static std::string research_command(const TechInfo &tech) {
	if (tech.id == 101)
		return lang_text(8063, "Advance to Tool Age");
	if (tech.id == 102)
		return lang_text(8064, "Advance to Bronze Age");
	if (tech.id == 103)
		return lang_text(8065, "Advance to Iron Age");
	std::string want = std::string("Research ") + tech.name;
	for (unsigned id = 8000; id <= 8100; ++id) {
		std::string s = old_lang.find_id(id, "");
		if (s == want || s.rfind(want, 0) == 0)
			return s;
	}
	return want;
}

static std::string shortage_text(const Resources &have, const Resources &need) {
	if (have.food < need.food)
		return lang_text(3001, "Not enough food.") + " Need " + std::to_string(need.food - have.food) + " more.";
	if (have.wood < need.wood)
		return lang_text(3002, "Not enough wood.") + " Need " + std::to_string(need.wood - have.wood) + " more.";
	if (have.stone < need.stone)
		return lang_text(3003, "Not enough stone.") + " Need " + std::to_string(need.stone - have.stone) + " more.";
	if (have.gold < need.gold)
		return lang_text(3004, "Not enough gold.") + " Need " + std::to_string(need.gold - have.gold) + " more.";
	return {};
}

static bool age_tech(unsigned id) {
	return id == 101 || id == 102 || id == 103;
}

static unsigned age_building_count_view(const GameView &gv, unsigned player, unsigned age) {
	auto has = [&](EntityType t) {
		for (const Entity &ent : gv.entities)
			if (ent.playerid == player && ent.is_alive() && ent.type == t && ent.built)
				return true;
		return false;
	};
	unsigned n = 0;
	if (age <= 1) {
		n += has(EntityType::dock);
		n += has(EntityType::granary);
		n += has(EntityType::storage_pit);
		n += has(EntityType::barracks);
	} else if (age == 2) {
		n += has(EntityType::market);
		n += has(EntityType::archery_range);
		n += has(EntityType::stable);
	} else {
		n += has(EntityType::temple);
		n += has(EntityType::government_center);
		n += has(EntityType::siege_workshop);
		n += has(EntityType::academy);
	}
	return n;
}

static bool mouse_over(float x, float y, float w, float h) {
	ImGuiIO &io = ImGui::GetIO();
	return io.MousePos.x >= x && io.MousePos.x < x + w && io.MousePos.y >= y && io.MousePos.y < y + h;
}

void UICache::idle(Engine &e) {
	ZoneScoped;

	this->e = &e;
	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGuiIO &io = ImGui::GetIO();

	scale = std::max(1.0f, e.font_scaling ? io.DisplaySize.y / WINDOW_HEIGHT_MAX : 1.0f);
	if (e.menu_state != MenuState::multiplayer_game && e.menu_state != MenuState::singleplayer_game)
		zoom = zoom_target = 1.0f;
	update_origin();

	bkg = ImGui::GetBackgroundDrawList();
	gui = &io;
	aoe::ui::vp = vp;
}

void UICache::update_origin() {
	ImGuiViewport *vp = ImGui::GetMainViewport();
	// snap to screen pixels, not world pixels, so scrolling stays smooth when zoomed in
	left = (vp->WorkPos.x + vp->WorkSize.x / 2 - floor(e->cam_x * zoom)) / zoom;
	top = (vp->WorkPos.y + vp->WorkSize.y / 2 - floor(e->cam_y * zoom)) / zoom;
}

void UICache::zoom_step(int dir) noexcept {
	static constexpr float levels[] = { 0.7f, 0.85f, 1.0f, 1.25f, 1.5f, 1.75f, 2.0f };
	static constexpr int count = (int)(sizeof levels / sizeof levels[0]);
	int best = 0;
	for (int i = 1; i < count; ++i)
		if (std::fabs(levels[i] - zoom_target) < std::fabs(levels[best] - zoom_target))
			best = i;
	zoom_target = levels[std::clamp(best + dir, 0, count - 1)];
}

void UICache::update_zoom() {
	ImGuiIO &io = ImGui::GetIO();
	if (!io.WantCaptureMouse && io.MouseWheel != 0.0f)
		zoom_step(io.MouseWheel > 0.0f ? 1 : -1);
	if (zoom == zoom_target)
		return;

	float old = zoom;
	zoom += (zoom_target - zoom) * (1.0f - std::exp(-std::min(io.DeltaTime, 0.1f) * 16.0f));
	if (std::fabs(zoom - zoom_target) < 0.004f)
		zoom = zoom_target;

	// keep the spot below the cursor in place
	ImGuiViewport *vp = ImGui::GetMainViewport();
	if (!point_in_hud(io.MousePos.x, io.MousePos.y) && ImGui::IsMousePosValid()) {
		float mx = io.MousePos.x - (vp->WorkPos.x + vp->WorkSize.x / 2);
		float my = io.MousePos.y - (vp->WorkPos.y + vp->WorkSize.y / 2);
		e->cam_x += mx * (1.0f / old - 1.0f / zoom);
		e->cam_y += my * (1.0f / old - 1.0f / zoom);
	}
}

ImVec2 UICache::screen_mouse() const {
	const ImVec2 &p = ImGui::GetIO().MousePos;
	return ImVec2(p.x * world_scale, p.y * world_scale);
}

bool UICache::clear_selection() {
	if (selected.empty())
		return false;
	selected.clear();
	build_menu = -1;
	return true;
}

void UICache::save_group(unsigned idx) {
	if (idx >= group_count)
		return;

	std::vector<IdPoolRef> own;
	for (IdPoolRef ref : selected) {
		const Entity *ent = e->gv.try_get(ref);
		if (ent && ent->is_alive() && ent->playerid == player_index())
			own.emplace_back(ref);
	}
	if (own.empty()) {
		show_notice("Select some units first, then press Ctrl+" + std::to_string(idx + 1) + ".");
		play_sfx(SfxId::invalid_select);
		return;
	}

	show_notice("Group " + std::to_string(idx + 1) + " saved (" + std::to_string(own.size()) + "). Press " + std::to_string(idx + 1) + " to select it.");
	groups[idx] = std::move(own);
	last_group = group_count;
	play_sfx(SfxId::hud_click);
}

void UICache::select_group(unsigned idx) {
	if (idx >= group_count)
		return;

	std::vector<IdPoolRef> found;
	float cx = 0.0f, cy = 0.0f;
	for (IdPoolRef ref : groups[idx]) {
		const Entity *ent = e->gv.try_get(ref);
		if (!ent || !ent->is_alive() || ent->playerid != player_index())
			continue;
		found.emplace_back(ref);
		cx += ent->x;
		cy += ent->y;
	}
	if (found.empty()) {
		show_notice("Group " + std::to_string(idx + 1) + " is empty. Select units and press Ctrl+" + std::to_string(idx + 1) + ".");
		play_sfx(SfxId::invalid_select);
		return;
	}
	cx /= found.size();
	cy /= found.size();

	const double now = ImGui::GetTime();
	const bool again = last_group == idx && now - last_group_time <= 0.6 && selected == found;
	last_group = idx;
	last_group_time = now;

	placing = -1;
	build_menu = -1;
	selected = std::move(found);
	show_notice("Group " + std::to_string(idx + 1) + " selected (" + std::to_string(selected.size()) + ").");

	if (!again) {
		play_select_sfx(*e->gv.try_get(selected.front()));
		return;
	}

	// the middle of a scattered group may be empty land, so go to the member closest to it
	const Entity *best = nullptr;
	float best_d = 0.0f;
	for (IdPoolRef ref : selected) {
		const Entity *ent = e->gv.try_get(ref);
		float dx = ent->x - cx, dy = ent->y - cy, d = dx * dx + dy * dy;
		if (!best || d < best_d) {
			best = ent;
			best_d = d;
		}
	}
	focus_camera(*best);
}

void UICache::clear_groups() {
	for (auto &g : groups)
		g.clear();
	last_group = group_count;
	clear_commands();
}

size_t UICache::selection_count(EntityType type) {
	return (size_t)std::count_if(selected.begin(), selected.end(), [&](IdPoolRef ref) {
		const Entity *ent = e->gv.try_get(ref);
		return ent && ent->is_alive() && ent->type == type;
	});
}

bool UICache::select_all(EntityType type) {
	selected.clear();
	for (const Entity &ent : e->gv.entities)
		if (ent.is_alive() && ent.playerid == player_index() && ent.type == type)
			selected.emplace_back(ent.ref);
	return !selected.empty();
}

void UICache::idle_editor(Engine &e) {
	e.gv.try_read(scn_game);
}

void UICache::play_sfx(SfxId id, int loops) {
	e->sfx.play_sfx(id, loops);
}

void UICache::play_world_sfx(SfxId id, float wx, float wy, unsigned owner_pid) {
	if (owner_pid != e->cv.playerindex && tile_fog((int)wx, (int)wy) < 2)
		return;
	float tw = (float)std::max(32, e->tw);
	float th = (float)std::max(16, e->th);
	float px = (tw * 0.5f) * (wx + wy);
	float py = (th * 0.5f) * (wx - wy);
	float dx = (px - e->cam_x) / 640.0f;
	float dy = (py - e->cam_y) / 440.0f;
	float dist = std::sqrt(dx * dx + dy * dy);
	if (dist > 2.5f)
		return;
	float gain = dist <= 0.85f ? 1.0f : (1.0f - (dist - 0.85f) / 1.65f);
	gain *= gain;
	float pan = std::clamp(dx * 0.55f, -0.65f, 0.65f);
	e->sfx.play_sfx_spatial(id, gain, pan, 0);
}

void UICache::idle_game() {
	ZoneScoped;

	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGuiIO &io = ImGui::GetIO();

	scale = std::max(1.0f, e->font_scaling ? io.DisplaySize.y / WINDOW_HEIGHT_MAX : 1.0f);

	float old_left = left, old_top = top, old_zoom = zoom;

	update_zoom();
	update_origin();

	// adjust selection area if the camera is moving
	float dx = left - old_left, dy = top - old_top;

	if (zoom != old_zoom) {
		// the box is in world pixels, so it has to follow the cursor's new scale
		start_x = start_x * old_zoom / zoom;
		start_y = start_y * old_zoom / zoom;
	} else if (fabs(dx) > 0.5f || fabs(dy) > 0.5f) {
		start_x += dx;
		start_y += dy;
	}

	bkg = ImGui::GetBackgroundDrawList();

	if (e->gv.entities.empty()) {
		cam_started = false;
		gameover_dismissed = false;
		last_age = 0;
		std::memset(last_techs, 0, sizeof last_techs);
	}

	if (e->cv.playerindex < e->gv.players.size()) {
		const PlayerView &pv = e->gv.players[e->cv.playerindex];
		unsigned cur_age = pv.age;
		bool aged_up = last_age > 0 && cur_age > last_age;
		if (aged_up)
			play_sfx(SfxId::age_advance);

		if (last_age > 0 && !aged_up) {
			bool new_tech = false;
			for (int w = 0; w < 4; ++w) {
				uint32_t added = pv.techs[w] & ~last_techs[w];
				if (w == 3)
					added &= ~((1u << (101 - 96)) | (1u << (102 - 96)) | (1u << (103 - 96)));
				if (added)
					new_tech = true;
			}
			if (new_tech)
				play_sfx(SfxId::research_complete);
		}
		last_age = cur_age;
		std::memcpy(last_techs, pv.techs, sizeof last_techs);
	}

	if (!cam_started) {
		for (const Entity &ent : e->gv.entities) {
			if (ent.playerid == e->cv.playerindex && ent.type == EntityType::town_center && ent.is_alive()) {
				focus_camera(ent);
				break;
			}
		}
	}

	auto &spawned = e->gv.entities_spawned;

	for (IdPoolRef ref : spawned) {
		auto it = e->gv.entities.find(ref);
		if (it == e->gv.entities.end())
			continue;

		const Entity &ent = *it;
		if (ent.type == EntityType::wonder) {
			play_sfx(SfxId::wonder_started);
			const char *pname = ent.playerid < e->gv.players.size() ? e->gv.players[ent.playerid].init.name.c_str() : "A player";
			char wmsg[96];
			snprintf(wmsg, sizeof wmsg, "%s has started building a Wonder!", pname);
			show_notice(wmsg);
		}
		if (ent.playerid != e->cv.playerindex)
			continue;
		if (!pending_builders.empty() && ent.type == pending_place_type
			&& (int)ent.x == pending_place_tx && (int)ent.y == pending_place_ty) {
			if (e->client) {
				for (IdPoolRef bref : pending_builders)
					e->client->entity_infer(bref, ent.ref);
			}
			pending_builders.clear();
			pending_place_type = EntityType::max;
		}
		auto sfx = spawn_sfx.find(ent.type);
		if (sfx == spawn_sfx.end()) {
			if (!is_building(ent.type))
				LOGF(stderr, "%s: unknown spawn sfx for entity %u\n", __func__, (unsigned)ent.type);
		} else
			play_sfx(sfx->second);
	}

	spawned.clear();

	auto &completed = e->gv.buildings_completed;
	for (const EntityView &bv : completed) {
		if (bv.type == EntityType::wonder) {
			play_sfx(SfxId::wonder_completed);
			const char *pname = bv.playerid < e->gv.players.size() ? e->gv.players[bv.playerid].init.name.c_str() : "A player";
			char wmsg[112];
			snprintf(wmsg, sizeof wmsg, "%s has completed a Wonder! 2000 years to victory.", pname);
			show_notice(wmsg);
		} else if (bv.playerid == e->cv.playerindex && bv.type != EntityType::farm && !is_wall(bv.type)) {
			play_world_sfx(SfxId::building_complete, bv.x, bv.y, bv.playerid);
		}
	}
	completed.clear();

	auto &converted = e->gv.entities_converted;
	for (const ConversionEvent &cv : converted) {
		if (cv.old_pid == e->cv.playerindex || cv.new_pid == e->cv.playerindex)
			play_sfx(SfxId::conversion_done);
		else
			play_world_sfx(SfxId::conversion_done, cv.x, cv.y, cv.new_pid);
	}
	converted.clear();

	auto &killed = e->gv.entities_killed;

	for (const EntityView &ev : killed) {
		if (ev.type == EntityType::farm) {
			if (ev.playerid == e->cv.playerindex)
				play_sfx(SfxId::farm_expired);
			continue;
		}
		if (ev.type == EntityType::wonder) {
			play_sfx(SfxId::wonder_destroyed);
			const char *pname = ev.playerid < e->gv.players.size() ? e->gv.players[ev.playerid].init.name.c_str() : "A player";
			char wmsg[96];
			snprintf(wmsg, sizeof wmsg, "%s's Wonder has been destroyed!", pname);
			show_notice(wmsg);
			continue;
		}
		if (is_building(ev.type)) {
			play_world_sfx(SfxId::bld_die_random, ev.x, ev.y, ev.playerid);
			continue;
		}
		if (is_boat(ev.type)) {
			play_world_sfx(SfxId::ship_die, ev.x, ev.y, ev.playerid);
			continue;
		}
		if (is_fauna(ev.type)) {
			play_world_sfx(ev.type == EntityType::wild_elephant ? SfxId::elephant_die : SfxId::animal_die, ev.x, ev.y, ev.playerid);
			continue;
		}
		switch (ev.type) {
		case EntityType::ballista:
		case EntityType::helepolis:
		case EntityType::stone_thrower:
		case EntityType::catapult:
		case EntityType::heavy_catapult:
			play_world_sfx(SfxId::siege_die, ev.x, ev.y, ev.playerid);
			break;
		case EntityType::war_elephant:
		case EntityType::armored_elephant:
		case EntityType::elephant_archer:
			play_world_sfx(SfxId::elephant_die, ev.x, ev.y, ev.playerid);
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
			play_world_sfx(SfxId::cavalry_die, ev.x, ev.y, ev.playerid);
			break;
		default:
			play_world_sfx(SfxId::villager_die_random, ev.x, ev.y, ev.playerid);
			break;
		}
	}

	killed.clear();

	for (unsigned pos : e->gv.players_died) {
		if (pos >= e->gv.players.size())
			continue;
		PlayerView &pv = e->gv.players[pos];
		std::string fmt = lang_text(pv.resigned ? 3013 : 3014, pv.resigned ? "%s resigned." : "%s defeated.");
		size_t p = fmt.find("%s");
		if (p != std::string::npos)
			fmt.replace(p, 2, pv.init.name);
		else
			fmt = pv.init.name + (pv.resigned ? " resigned." : " defeated.");
		e->add_chat_text(fmt);
		if (pos == e->cv.playerindex) {
			selected.clear();
			build_menu = -1;
			placing = -1;
			gameover_dismissed = false;
		} else {
			play_sfx(SfxId::player_resign);
		}
	}
	e->gv.players_died.clear();
}

void UICache::try_kill_first_entity() {
	ZoneScoped;
	if (!selected.empty() && e->client)
		e->client->entity_kill(*selected.begin());
}

void UICache::image(const gfx::ImageRef &ref, float x, float y, float scale) {
	bkg->AddImage(e->tex1, ImVec2(x, y), ImVec2(x + ref.bnds.w * scale, y + ref.bnds.h * scale), ImVec2(ref.s0, ref.t0), ImVec2(ref.s1, ref.t1));
}

std::optional<Entity> UICache::first_selected_entity() {
	ZoneScoped;
	if (selected.empty())
		return std::nullopt;

	// some of them may be inside a tower or ship
	for (IdPoolRef ref : selected)
		if (Entity *ent = e->gv.try_get(ref))
			return *ent;
	return std::nullopt;
}

std::optional<Entity> UICache::first_selected_building() {
	ZoneScoped;
	if (selected.empty())
		return std::nullopt;

	for (const IdPoolRef &ref : selected) {
		Entity *ent = e->gv.try_get(ref);
		if (ent && is_building(ent->type))
			return *ent;
	}

	return std::nullopt;
}

std::optional<Entity> UICache::first_selected_worker() {
	ZoneScoped;
	if (selected.empty())
		return std::nullopt;

	for (const IdPoolRef &ref : selected) {
		Entity *ent = e->gv.try_get(ref);
		if (ent && is_worker(ent->type))
			return *ent;
	}

	return std::nullopt;
}

bool UICache::try_select(EntityType type, unsigned playerid) {
	for (VisualEntity &v : entities) {
		Entity *ent = e->gv.try_get(v.ref);
		if (!ent || ent->playerid != playerid || !ent->is_alive())
			continue;

		if (ent->is_type(type)) {
			selected.clear();
			selected.emplace_back(ent->ref);
			focus_camera(*ent);
			return true;
		}
	}

	return false;
}

bool UICache::find_idle_villager(unsigned playerid, bool focus_immediately) {
	std::vector<const Entity *> idles;
	for (const Entity &ent : e->gv.entities) {
		if (ent.is_alive() && ent.playerid == playerid && is_worker(ent.type) && ent.state == EntityState::alive)
			idles.push_back(&ent);
	}
	if (idles.empty())
		return false;

	std::sort(idles.begin(), idles.end(), [](const Entity *a, const Entity *b) {
		return a->ref < b->ref;
	});

	size_t last_idx = idles.size();
	for (size_t i = 0; i < idles.size(); ++i) {
		if (idles[i]->ref == last_idle_ref) {
			last_idx = i;
			break;
		}
	}

	const double now = ImGui::GetTime();
	const bool within_double_tap = (now - last_idle_time <= 2.0);
	const bool all_selected = selected.size() == idles.size() && std::all_of(idles.begin(), idles.end(), [&](const Entity *v) {
		return std::find(selected.begin(), selected.end(), v->ref) != selected.end();
	});

	size_t target_idx = 0;
	bool should_focus = false;

	if (focus_immediately) {
		target_idx = (last_idx < idles.size()) ? ((last_idx + 1) % idles.size()) : (idle_cycle_idx % idles.size());
		should_focus = true;
	} else if (last_idx < idles.size() && !last_idle_focused && (all_selected || within_double_tap)) {
		// Second hit: jump camera to the selected idle villagers.
		target_idx = last_idx;
		should_focus = true;
	} else if (last_idx < idles.size() && last_idle_focused && all_selected && within_double_tap) {
		// Subsequent quick hit: cycle camera to the next idle villager while keeping all selected.
		target_idx = (last_idx + 1) % idles.size();
		should_focus = true;
	} else {
		// First hit: select all idle villagers in the background WITHOUT moving the camera.
		target_idx = (last_idx < idles.size()) ? ((last_idx + 1) % idles.size()) : (idle_cycle_idx % idles.size());
		should_focus = false;
	}

	const Entity *target = idles[target_idx];
	selected.clear();
	selected.reserve(idles.size());
	for (const Entity *v : idles)
		selected.emplace_back(v->ref);
	if (should_focus)
		focus_camera(*target);

	last_idle_ref = target->ref;
	last_idle_time = now;
	last_idle_focused = should_focus;
	idle_cycle_idx = (unsigned)((target_idx + 1) % idles.size());
	return true;
}

void UICache::focus_camera(const Entity &ent) {
	float x = ent.x + (is_building(ent.type) ? 1.f : 0.f);
	float y = ent.y;
	unsigned tx = (unsigned)std::max(0.f, ent.x);
	unsigned ty = (unsigned)std::max(0.f, ent.y);
	uint8_t h = e->gv.t.h_at(tx, ty);

	e->cam_x = (e->tw / 2.f) * (x + y);
	e->cam_y = (e->th / 2.f) * (x - y - h);
	cam_started = true;
}

void UICache::try_open_build_menu() {
	if (state != HudState::worker)
		return;

	std::optional<Entity> ent = first_selected_worker();
	if (!ent.has_value())
		return;

	play_sfx(SfxId::hud_click);
	build_menu = 0;
}

bool UICache::try_build_hotkey(char key) {
	if (build_menu < 0)
		return false;

	std::optional<Entity> ent = first_selected_worker();
	if (!ent.has_value())
		return false;

	EntityType target = EntityType::max;
	switch (key) {
	case 'e': case 'E': target = EntityType::house; break;
	case 'b': case 'B': target = EntityType::barracks; break;
	case 'g': case 'G': target = EntityType::granary; break;
	case 's': case 'S': target = EntityType::storage_pit; break;
	case 'd': case 'D': target = EntityType::dock; break;
	case 'm': case 'M': target = EntityType::market; break;
	case 'a': case 'A': target = EntityType::archery_range; break;
	case 'l': case 'L': target = EntityType::stable; break;
	case 'c': case 'C': target = EntityType::academy; break;
	case 'k': case 'K': target = EntityType::siege_workshop; break;
	case 'p': case 'P': target = EntityType::temple; break;
	case 'v': case 'V': target = EntityType::government_center; break;
	case 't': case 'T': target = EntityType::watch_tower; break;
	case 'w': case 'W': target = EntityType::wall; break;
	case 'f': case 'F': target = EntityType::farm; break;
	case 'n': case 'N': target = EntityType::town_center; break;
	case 'o': case 'O': target = EntityType::wonder; break;
	default: return false;
	}

	if (ent->playerid >= e->gv.players.size())
		return false;
	const PlayerView &pv = e->gv.players[ent->playerid];
	auto has_required = [&](EntityType cand) {
		for (const BuildRule &rule : build_rules()) {
			if (rule.building != cand || rule.requires_building == EntityType::max)
				continue;
			bool found = false;
			for (const Entity &other : e->gv.entities)
				if (other.playerid == ent->playerid && other.type == rule.requires_building && other.is_alive() && other.built)
					found = true;
			if (!found)
				return false;
		}
		return true;
	};
	// If the requested tower/wall tier is upgraded, select the highest unlocked tier.
	if (target == EntityType::watch_tower) {
		for (EntityType cand : {EntityType::ballista_tower, EntityType::guard_tower, EntityType::sentry_tower, EntityType::watch_tower})
			if (!build_block(pv.init.civ, pv.age, pv.techs, cand, has_required(cand))[0]) { target = cand; break; }
	} else if (target == EntityType::wall) {
		for (EntityType cand : {EntityType::fortified_wall, EntityType::stone_wall, EntityType::wall})
			if (!build_block(pv.init.civ, pv.age, pv.techs, cand, has_required(cand))[0]) { target = cand; break; }
	}

	const char *why = build_block(pv.init.civ, pv.age, pv.techs, target, has_required(target));
	if (why[0])
		return false;

	const EntityInfo &binfo = entity_info.at((unsigned)target);
	const Resources bcost = civ_building_cost(pv.init.civ, target);
	play_sfx(SfxId::hud_click);
	if (!pv.res.can_afford(bcost))
		show_notice(shortage_text(pv.res, bcost));
	else {
		placing = (int)target;
		build_menu = -1;
	}
	return true;
}

bool UICache::try_train_hotkey(char key) {
	if (build_menu >= 0)
		return false;

	std::optional<Entity> ent = first_selected_building();
	if (!ent.has_value() || ent->playerid != e->cv.playerindex || !ent->built)
		return false;

	char upper = (key >= 'a' && key <= 'z') ? (char)(key - 'a' + 'A') : key;
	if (ent->playerid >= e->gv.players.size())
		return false;
	const PlayerView &pv = e->gv.players[ent->playerid];

	for (const TrainRule &rule : train_rules()) {
		if (rule.building != ent->type)
			continue;
		if (train_hotkey_char(rule.unit) != upper)
			continue;
		if (!civ_allows(rule.civs, pv.init.civ))
			continue;
		const char *why = train_block(pv.init.civ, pv.age, pv.techs, ent->type, rule.unit, pv.pop, pv.pop_cap);
		bool pop_full = why[0] && std::string(why) == "Need more houses";
		if (why[0] && !pop_full)
			continue;

		const EntityInfo &trained = entity_info.at((unsigned)rule.unit);
		const Resources ucost = civ_unit_cost(pv.init.civ, rule.unit);
		play_sfx(SfxId::hud_click);
		if (pop_full)
			show_notice(lang_text(3005, "You need to build more houses."));
		else if (!pv.res.can_afford(ucost))
			show_notice(shortage_text(pv.res, ucost));
		else if (ent->research_id)
			show_notice("Cannot train while researching.");
		else if (ent->train_count >= train_queue_max)
			show_notice("Training queue is full (" + std::to_string(train_queue_max) + " max).");
		else if (e->client)
			e->client->entity_train(ent->ref, rule.unit);
		return true;
	}
	return false;
}

void UICache::show_status_line(float menubar_left, float top) {
	expire_notice();
	const std::string &line = notice_line.empty() ? help_line : notice_line;
	if (line.empty() || !bkg)
		return;
	ImFont *font = ImGui::GetFont();
	float fsize = ImGui::GetFontSize();
	float max_w = vp ? std::max(180.0f, vp->WorkSize.x - 24 * scale) : 800.0f;
	float x = menubar_left + 8 * scale;
	std::vector<std::string> lines;
	const char *p = line.c_str();
	const char *end = p + line.size();
	while (p < end) {
		const char *wrap = font->CalcWordWrapPositionA(1.0f, p, end, max_w);
		if (wrap == p)
			wrap = end;
		while (wrap > p && (*wrap == ' ' || *wrap == '\t'))
			--wrap;
		std::string part(p, wrap);
		if (!part.empty())
			lines.push_back(std::move(part));
		p = wrap;
		while (p < end && (*p == ' ' || *p == '\t' || *p == '\n'))
			++p;
	}
	if (lines.empty())
		return;
	float line_h = fsize + 2 * scale;
	float box_w = 0.0f;
	for (const std::string &l : lines)
		box_w = std::max(box_w, ImGui::CalcTextSize(l.c_str()).x);
	float box_h = line_h * lines.size();
	float y = top - box_h - 6 * scale;
	if (vp && x + box_w + 8 * scale > vp->WorkPos.x + vp->WorkSize.x)
		x = std::max(vp->WorkPos.x + 8 * scale, vp->WorkPos.x + vp->WorkSize.x - box_w - 8 * scale);
	bkg->AddRectFilled(ImVec2(x - 4 * scale, y - 2 * scale), ImVec2(x + box_w + 4 * scale, y + box_h + 2 * scale), IM_COL32(0, 0, 0, 190));
	for (size_t i = 0; i < lines.size(); ++i)
		str2(ImVec2(x, y + i * line_h), lines[i].c_str(), true);
}

void UICache::show_target_flashes() {
	if (!bkg || target_flashes.empty())
		return;
	double now = ImGui::GetTime();
	for (auto it = target_flashes.begin(); it != target_flashes.end();) {
		double elapsed = now - it->started;
		if (elapsed >= it->duration || elapsed < 0.0) {
			it = target_flashes.erase(it);
			continue;
		}
		float tx = it->x, ty = it->y;
		float span = 1.0f;
		if (Entity *te = e->gv.try_get(it->ref)) {
			tx = te->x;
			ty = te->y;
			if (is_building(te->type))
				span = std::max(1.0f, (float)entity_info.at((unsigned)te->type).size);
		}
		uint8_t h = e->gv.t.h_at((unsigned)std::clamp((int)tx, 0, (int)e->gv.t.w - 1), (unsigned)std::clamp((int)ty, 0, (int)e->gv.t.h - 1));
		ImVec2 pos = e->mappos(tx, ty, left, top, h);
		float frac = (float)(elapsed / it->duration);
		// Two quick subtle pulses fading out cleanly
		float pulse = 0.5f + 0.5f * std::sin(frac * 3.14159f * 3.0f);
		int alpha = (int)((1.0f - frac) * (150.0f + 90.0f * pulse));
		ImU32 col = it->attack ? IM_COL32(255, 84, 68, std::clamp(alpha, 0, 255))
			: IM_COL32(110, 245, 130, std::clamp(alpha, 0, 255));
		ImU32 fill = it->attack ? IM_COL32(255, 72, 56, std::clamp(alpha / 5, 0, 60))
			: IM_COL32(90, 235, 120, std::clamp(alpha / 5, 0, 60));
		float rx = (18.0f + 10.0f * span) * (0.9f + 0.25f * frac);
		float ry = rx * 0.5f;
		ImVec2 pts[4] = {
			ImVec2(pos.x, pos.y - ry),
			ImVec2(pos.x + rx, pos.y),
			ImVec2(pos.x, pos.y + ry),
			ImVec2(pos.x - rx, pos.y),
		};
		bkg->AddConvexPolyFilled(pts, 4, fill);
		bkg->AddPolyline(pts, 4, col, ImDrawFlags_Closed, 2.0f);
		++it;
	}
}

bool UICache::try_rally(bool clear) {
	if (selected.size() != 1 || !e->client)
		return false;
	Entity *bld = e->gv.try_get(selected.front());
	if (!bld || !bld->is_alive() || !bld->built || bld->playerid != player_index() || !trains_units(bld->type))
		return false;

	ImGuiIO &io = ImGui::GetIO();
	std::vector<IdPoolRef> hits;
	collect(hits, io.MousePos.x, io.MousePos.y);
	Entity *hit = hits.empty() ? nullptr : e->gv.try_get(hits.front());

	if (hit && hit->ref == bld->ref) {
		if (!clear || !bld->has_rally)
			return false;
		e->client->entity_rally(bld->ref, false, 0, 0);
		show_notice("Rally point removed.");
		play_sfx(SfxId::hud_click);
		return true;
	}
	if (hit && !is_resource(hit->type))
		return false;

	int tx = 0, ty = 0;
	if (hit) {
		tx = (int)hit->x;
		ty = (int)hit->y;
	} else if (!pick_tile(io.MousePos.x, io.MousePos.y, tx, ty)) {
		return false;
	}
	e->client->entity_rally(bld->ref, true, (unsigned)tx, (unsigned)ty);
	target_flashes.push_back({ hit ? hit->ref : invalid_ref, tx + 0.5f, ty + 0.5f, ImGui::GetTime(), 0.65, false });
	show_notice("Rally point set.");
	play_sfx(SfxId::hud_click);
	return true;
}

void UICache::show_rally() {
	if (!bkg)
		return;
	for (IdPoolRef ref : selected) {
		Entity *ent = e->gv.try_get(ref);
		if (!ent || !ent->has_rally || !ent->is_alive() || ent->playerid != player_index())
			continue;
		unsigned gx = std::min<unsigned>(ent->rally_x, e->gv.t.w - 1), gy = std::min<unsigned>(ent->rally_y, e->gv.t.h - 1);
		ImVec2 p = e->mappos(gx + 0.5f, gy + 0.5f, left, top, e->gv.t.h_at(gx, gy));
		ImVec2 b = building_pos(ent->type, ent->x, ent->y);

		float dx = p.x - b.x, dy = p.y - b.y, len = std::sqrt(dx * dx + dy * dy);
		for (float d = 0.0f; d < len; d += 12.0f) {
			float d2 = std::min(len, d + 7.0f);
			bkg->AddLine(ImVec2(b.x + dx * d / len, b.y + dy * d / len), ImVec2(b.x + dx * d2 / len, b.y + dy * d2 / len), IM_COL32(255, 236, 150, 170), 1.6f);
		}

		float wave = (float)std::sin(ImGui::GetTime() * 5.0) * 1.5f;
		bkg->AddEllipseFilled(p, ImVec2(9.0f, 4.5f), IM_COL32(0, 0, 0, 90));
		bkg->AddLine(p, ImVec2(p.x, p.y - 30.0f), IM_COL32(40, 26, 12, 255), 4.0f);
		bkg->AddLine(p, ImVec2(p.x, p.y - 30.0f), IM_COL32(190, 146, 84, 255), 2.0f);
		ImVec2 f0(p.x + 1.0f, p.y - 30.0f), f1(p.x + 19.0f, p.y - 24.0f + wave), f2(p.x + 1.0f, p.y - 17.0f);
		bkg->AddTriangleFilled(f0, f1, f2, IM_COL32(64, 200, 84, 255));
		bkg->AddTriangle(f0, f1, f2, IM_COL32(16, 60, 24, 255), 1.3f);
	}
}

/** Names below the resource counters, and the speed and zoom controls. */
void UICache::show_resource_strip(float menubar_left, float y) {
	struct Label { float x; const char *name, *help; };
	static const Label labels[] = {
		{ 4.0f, "Wood", "Wood: chop trees" },
		{ 71.0f, "Food", "Food: berries, hunting, fishing and farms" },
		{ 138.0f, "Gold", "Gold: mine gold" },
		{ 206.0f, "Stone", "Stone: mine stone" },
		{ 262.0f, "People", "People: population / housing limit" },
	};
	const float h = std::ceil(ImGui::GetTextLineHeight()) + 4.0f * scale;
	const float right = menubar_left + 322.0f * scale;

	bkg->AddRectFilled(ImVec2(menubar_left, y), ImVec2(right, y + h), IM_COL32(22, 18, 12, 205));
	bkg->AddLine(ImVec2(menubar_left, y + h), ImVec2(right, y + h), IM_COL32(180, 152, 98, 220));
	for (unsigned i = 0; i < 5; ++i) {
		const Label &l = labels[i];
		float x0 = menubar_left + l.x * scale, x1 = i < 4 ? menubar_left + labels[i + 1].x * scale : right;
		bkg->AddText(ImVec2(x0 + 2 * scale, y + 2 * scale), IM_COL32(255, 232, 160, 255), l.name);
		if (mouse_over(x0, gmb_top.y, x1 - x0, y + h - gmb_top.y))
			help_line = l.help;
	}
	hud_overlay_rects.push_back({ (int)menubar_left, (int)y, (int)(right - menubar_left), (int)h });

	if (!e->client)
		return;

	// speed and zoom
	const BackgroundColors col = e->assets->bkg_cols.at(io::DrsId::bkg_editor_menu);
	float x = right + 8.0f * scale;
	auto control = [&](const char *name, const char *value, const char *id_dec, const char *id_inc, const char *help) -> int {
		const float btn = h, pad = 5.0f * scale;
		const float name_w = ImGui::CalcTextSize(name).x, value_w = ImGui::CalcTextSize("Paused").x;
		const float w = pad + name_w + pad + btn + pad + value_w + pad + btn;
		const float bx0 = x + pad + name_w + pad, bx1 = x + w - btn;
		int dir = 0;
		bkg->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), IM_COL32(22, 18, 12, 205));
		bkg->AddText(ImVec2(x + pad, y + 2 * scale), IM_COL32(255, 232, 160, 255), name);
		ImVec2 vsz = ImGui::CalcTextSize(value);
		bkg->AddText(ImVec2(bx0 + btn + pad + (value_w - vsz.x) * 0.5f, y + 2 * scale), IM_COL32_WHITE, value);
		for (int i = 0; i < 2; ++i) {
			float bx = i ? bx1 : bx0;
			const char *id = i ? id_inc : id_dec;
			bool hov = mouse_over(bx, y, btn, h);
			bkg->AddRectFilled(ImVec2(bx, y), ImVec2(bx + btn, y + h), hov ? IM_COL32(120, 92, 44, 255) : IM_COL32(74, 56, 28, 255));
			bkg->AddRect(ImVec2(bx, y), ImVec2(bx + btn, y + h), IM_COL32(215, 178, 86, 230));
			float cx = std::floor(bx + btn * 0.5f), cy = std::floor(y + h * 0.5f), r = std::floor(h * 0.24f);
			bkg->AddRectFilled(ImVec2(cx - r, cy - scale), ImVec2(cx + r, cy + scale), IM_COL32_WHITE);
			if (i)
				bkg->AddRectFilled(ImVec2(cx - scale, cy - r), ImVec2(cx + scale, cy + r), IM_COL32_WHITE);
			hud_buttons.push_back({ id, bx, y, btn, h, true, false });
			if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
				dir = i ? 1 : -1;
		}
		if (mouse_over(x, y, w, h))
			help_line = help;
		hud_overlay_rects.push_back({ (int)x, (int)y, (int)w, (int)h });
		x += w + 8.0f * scale;
		return dir;
	};

	char buf[32];
	unsigned steps = e->client->gamespeed_steps();

	// pause
	{
		const char *name = steps ? "Pause" : "Resume";
		const float w = ImGui::CalcTextSize("Resume").x + 14.0f * scale;
		const ImVec2 sz = ImGui::CalcTextSize(name);
		const bool hov = mouse_over(x, y, w, h);
		bkg->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), hov ? IM_COL32(120, 92, 44, 255) : IM_COL32(74, 56, 28, 255));
		bkg->AddRect(ImVec2(x, y), ImVec2(x + w, y + h), IM_COL32(215, 178, 86, 230));
		bkg->AddText(ImVec2(std::floor(x + (w - sz.x) * 0.5f), y + 2 * scale), IM_COL32_WHITE, name);
		hud_buttons.push_back({ name, x, y, w, h, true, false });
		hud_overlay_rects.push_back({ (int)x, (int)y, (int)w, (int)h });
		if (hov) {
			help_line = steps ? "Pause the game (F3)" : "Resume the game (F3)";
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
				play_sfx(SfxId::ui_click);
				e->client->send_gamespeed_control(NetGamespeedType::toggle_pause);
			}
		}
		x += w + 8.0f * scale;
	}
	if (!steps && !e->cv.gameover && e->menu_state == MenuState::singleplayer_game) { // multiplayer has its own sign
		FontGuard fg(fnt.copper2);
		const char *txt = "Game Paused";
		ImVec2 sz = ImGui::CalcTextSize(txt);
		ImVec2 p(std::floor(vp->WorkPos.x + (vp->WorkSize.x - sz.x) * 0.5f), std::floor(vp->WorkPos.y + vp->WorkSize.y * 0.3f));
		bkg->AddRectFilled(ImVec2(p.x - 20, p.y - 10), ImVec2(p.x + sz.x + 20, p.y + sz.y + 10), IM_COL32(22, 18, 12, 205), 4.0f);
		bkg->AddRect(ImVec2(p.x - 20, p.y - 10), ImVec2(p.x + sz.x + 20, p.y + sz.y + 10), IM_COL32(215, 178, 86, 230), 4.0f, 0, 1.5f);
		bkg->AddText(p, IM_COL32(255, 232, 160, 255), txt);
	}

	if (steps)
		snprintf(buf, sizeof buf, "%.2fx", steps * World::gamespeed_step);
	else
		snprintf(buf, sizeof buf, "Paused");
	if (int dir = control("Speed", buf, "Slower", "Faster", "Game speed, 0.50x to 2.00x. Keys: - and +, F3 to pause")) {
		play_sfx(SfxId::ui_click);
		e->client->send_gamespeed_control(dir > 0 ? NetGamespeedType::increase : NetGamespeedType::decrease);
	}
	snprintf(buf, sizeof buf, "%d%%", (int)std::lround(zoom_target * 100.0f));
	if (int dir = control("Zoom", buf, "Zoom Out", "Zoom In", "Zoom. You can also use the mouse wheel")) {
		play_sfx(SfxId::ui_click);
		zoom_step(dir);
	}
}

void UICache::show_idle_villager_badge() {
	hud_overlay_rects.clear();
	if (!bkg || !vp || e->menu_state == MenuState::editor_scenario)
		return;
	const unsigned me = e->cv.playerindex;
	unsigned idle_count = 0;
	for (const Entity &ent : e->gv.entities) {
		if (ent.is_alive() && ent.playerid == me && is_worker(ent.type) && ent.state == EntityState::alive)
			idle_count++;
	}
	float wonder_y = vp->WorkPos.y + 30.0f * scale;
	if (idle_count) {
		char lbl[48];
		snprintf(lbl, sizeof lbl, "Idle Villagers: %u", idle_count);
		ImVec2 tsz = ImGui::CalcTextSize(lbl);
		float pad_x = 10.0f * scale, pad_y = 5.0f * scale;
		float bw = tsz.x + pad_x * 2.0f;
		float bh = tsz.y + pad_y * 2.0f;
		float bx = vp->WorkPos.x + vp->WorkSize.x - bw - 12.0f * scale;
		float by = wonder_y;
		wonder_y = by + bh + 6.0f * scale;
		hud_overlay_rects.push_back({ (int)bx, (int)by, (int)bw, (int)bh });
		bool hov = mouse_over(bx, by, bw, bh);

		bkg->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + bh), hov ? IM_COL32(58, 42, 18, 225) : IM_COL32(22, 18, 12, 195), 4.0f);
		bkg->AddRect(ImVec2(bx, by), ImVec2(bx + bw, by + bh), hov ? IM_COL32(255, 212, 92, 245) : IM_COL32(215, 178, 86, 200), 4.0f, 0, 1.5f);
		bkg->AddText(ImVec2(bx + pad_x + 1, by + pad_y + 1), IM_COL32(0, 0, 0, 220), lbl);
		bkg->AddText(ImVec2(bx + pad_x, by + pad_y), IM_COL32(255, 228, 130, 255), lbl);

		if (hov) {
			help_line = "Click (or press '.') to select all idle villagers";
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
				select_started = false;
				multi_select = false;
				if (find_idle_villager(me, true))
					play_sfx(SfxId::villager_random);
			}
		}
	}

	wonder_y = show_town_bell(wonder_y);

	// Wonder Victory countdown banner(s) for any completed Wonder on the map.
	const unsigned my_team = me < e->gv.players.size() ? e->gv.players[me].init.team : 0u;
	for (const Entity &ent : e->gv.entities) {
		if (!ent.is_alive() || !ent.built || ent.type != EntityType::wonder || ent.food_left == 0)
			continue;
		const char *pname = ent.playerid < e->gv.players.size() ? e->gv.players[ent.playerid].init.name.c_str() : "Player";
		const bool friendly = ent.playerid < e->gv.players.size() && e->gv.players[ent.playerid].init.team == my_team;
		char wlbl[96];
		snprintf(wlbl, sizeof wlbl, "%s Wonder: %u years", pname, ent.food_left);
		ImVec2 wsz = ImGui::CalcTextSize(wlbl);
		float pad_x = 10.0f * scale, pad_y = 5.0f * scale;
		float bw = wsz.x + pad_x * 2.0f;
		float bh = wsz.y + pad_y * 2.0f;
		float bx = vp->WorkPos.x + vp->WorkSize.x - bw - 12.0f * scale;
		float by = wonder_y;
		wonder_y = by + bh + 6.0f * scale;
		hud_overlay_rects.push_back({ (int)bx, (int)by, (int)bw, (int)bh });
		bool hov = mouse_over(bx, by, bw, bh);
		ImU32 bg = friendly ? IM_COL32(28, 36, 18, 215) : IM_COL32(48, 16, 14, 215);
		ImU32 bd = friendly ? IM_COL32(235, 198, 72, 235) : IM_COL32(235, 86, 68, 235);
		ImU32 fg = friendly ? IM_COL32(255, 234, 140, 255) : IM_COL32(255, 178, 158, 255);
		bkg->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + bh), bg, 4.0f);
		bkg->AddRect(ImVec2(bx, by), ImVec2(bx + bw, by + bh), bd, 4.0f, 0, 1.8f);
		bkg->AddText(ImVec2(bx + pad_x + 1, by + pad_y + 1), IM_COL32(0, 0, 0, 220), wlbl);
		bkg->AddText(ImVec2(bx + pad_x, by + pad_y), fg, wlbl);
		if (hov) {
			help_line = "Click to center camera on Wonder";
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
				select_started = false;
				multi_select = false;
				focus_camera(ent);
			}
		}
	}
}

void UICache::show_hud_selection(float menubar_left, float top, float menubar_h) {
	ZoneScoped;
	state = HudState::start;
	help_line.clear();
	hud_buttons.clear();

	if (attack_arming && selected_units([](EntityType t) { return is_combat_unit(t); }).empty())
		attack_arming = false;
	if (attack_arming) {
		const ImVec2 m = ImGui::GetIO().MousePos;
		const ImU32 col = IM_COL32(255, 84, 68, 255);
		help_line = "Attack-move: left-click where to go. Right-click or Esc to cancel";
		bkg->AddCircle(m, 13.0f, IM_COL32(0, 0, 0, 200), 0, 4.0f);
		bkg->AddCircle(m, 13.0f, col, 0, 2.0f);
		for (int i = 0; i < 4; ++i) {
			const float dx = i == 0 ? 1.0f : i == 1 ? -1.0f : 0.0f, dy = i == 2 ? 1.0f : i == 3 ? -1.0f : 0.0f;
			bkg->AddLine(ImVec2(m.x + dx * 9, m.y + dy * 9), ImVec2(m.x + dx * 18, m.y + dy * 18), col, 2.0f);
		}
	}

	std::optional<Entity> ent = first_selected_entity();
	if (!ent.has_value())
		return;

	// 5, 649 -> 5, 7
	bkg->AddRectFilled(ImVec2(menubar_left + 8 * scale, top + 7 * scale), ImVec2(menubar_left + 131 * scale, top + menubar_h - 7 * scale), IM_COL32_BLACK);

	// TODO determine description
	// 8, 650 -> 5, 8
	const EntityInfo &info = entity_info.at((unsigned)ent->type);

	const PlayerView *owner_pv = ent->playerid < e->gv.players.size() ? &e->gv.players[ent->playerid] : nullptr;
	unsigned civ = owner_pv ? owner_pv->init.civ : 0;
	unsigned age = owner_pv ? owner_pv->age : 1;
	unsigned icon = is_building(ent->type) ? building_icon(ent->type, age) : info.icon;
	const char *name = info.name.c_str();

	static const char *civ_names[] = {
		"Egyptian", "Greek", "Babylonian", "Assyrian", "Minoan", "Hittite",
		"Phoenician", "Sumerian", "Persian", "Shang", "Yamato", "Choson",
		"Roman", "Carthaginian", "Palmyran", "Macedonian"
	};
	if (is_resource(ent->type) || ent->playerid == Player::gaia) {
		bkg->AddText(ImVec2(menubar_left + 10 * scale, top + 8 * scale), IM_COL32_WHITE, name);
	} else {
		bkg->AddText(ImVec2(menubar_left + 10 * scale, top + 8 * scale), IM_COL32_WHITE, civ < 16 ? civ_names[civ] : "Unknown");
		// 664 -> 22
		bkg->AddText(ImVec2(menubar_left + 10 * scale, top + 22 * scale), IM_COL32_WHITE, name);
	}

	Assets &a = *e->assets.get();
	const ImageSet &s_bld = a.anim_at(is_building(ent->type) ? (io::DrsId)building_icon_sheet(civ, a.native_pack) : io::DrsId::gif_unit_icons);
	const gfx::ImageRef &img = a.at(s_bld.try_at(ent->playerid, icon));

	// 8,679 -> 8,37
	float x0 = menubar_left + 10 * scale, y0 = top + 37 * scale;
	bkg->AddImage(e->tex1, ImVec2(x0, y0), ImVec2(x0 + img.bnds.w * scale, y0 + img.bnds.h * scale), ImVec2(img.s0, img.t0), ImVec2(img.s1, img.t1));

	// HP (hidden for resources which show a dedicated remaining-resource bar, and while constructing)
	const bool constructing = is_building(ent->type) && !ent->built;
	const bool resource_ent = is_resource(ent->type);
	char buf[96];

	if (!constructing && !resource_ent) {
		const ImageSet &s_hpbar = a.anim_at(io::DrsId::gif_hpbar);
		unsigned hp_max_idx = s_hpbar.count() > 0 ? s_hpbar.count() - 1 : 0;
		unsigned subimage = (ent->stats.maxhp && hp_max_idx) ? std::clamp(hp_max_idx * (ent->stats.maxhp - ent->stats.hp) / ent->stats.maxhp, 0u, hp_max_idx) : hp_max_idx;
		const gfx::ImageRef &hpimg = a.at(s_hpbar.try_at(subimage));

		x0 = menubar_left + 10 * scale, y0 = top + 89 * scale;
		bkg->AddImage(e->tex1, ImVec2(x0, y0), ImVec2(x0 + hpimg.bnds.w * scale, y0 + hpimg.bnds.h * scale), ImVec2(hpimg.s0, hpimg.t0), ImVec2(hpimg.s1, hpimg.t1));
	}

	if (!resource_ent) {
		// 8, 744 -> 8,102
		if (is_huntable(ent->type))
			snprintf(buf, sizeof buf, "%u/%u  Food %u", ent->stats.hp, ent->stats.maxhp, ent->food_left);
		else
			snprintf(buf, sizeof buf, "%u/%u", ent->stats.hp, ent->stats.maxhp);
		bkg->AddText(ImVec2(menubar_left + 10 * scale, top + (constructing ? 92 : 98) * scale), IM_COL32_WHITE, buf);
	}

	auto draw_work_bar = [&](float bx, float by, float bw, float bh, float pct, ImU32 fill_col, const char *label) {
		pct = std::clamp(pct, 0.0f, 1.0f);
		bkg->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + bh), IM_COL32(18, 18, 18, 235));
		if (pct > 0.0f)
			bkg->AddRectFilled(ImVec2(bx + 1, by + 1), ImVec2(bx + 1 + (bw - 2) * pct, by + bh - 1), fill_col);
		bkg->AddRect(ImVec2(bx, by), ImVec2(bx + bw, by + bh), IM_COL32(215, 205, 175, 220));
		if (label && label[0]) {
			ImVec2 tsz = ImGui::CalcTextSize(label);
			float tx = bx + std::max(2.0f, (bw - tsz.x) * 0.5f);
			float ty = by + std::max(0.0f, (bh - tsz.y) * 0.5f);
			bkg->AddText(ImVec2(tx + 1, ty + 1), IM_COL32(0, 0, 0, 220), label);
			bkg->AddText(ImVec2(tx, ty), IM_COL32_WHITE, label);
		}
	};

	const double anim_t = anim_seconds();
	const float pulse = 0.6f + 0.4f * (float)std::sin(anim_t * 6.0);
	const bool is_age_research = ent->research_id && age_tech(ent->research_id);
	const float box_bar_x = menubar_left + 10 * scale;
	const float box_bar_w = 116 * scale;
	const float box_bar_h = 14 * scale;
	const float box_bar_y = std::min(top + 114 * scale, top + menubar_h - 6 * scale - box_bar_h);

	float active_pct = 0.0f;
	unsigned active_secs = 0;
	if (constructing) {
		active_pct = ent->stats.maxhp ? (float)ent->stats.hp / (float)ent->stats.maxhp : 0.0f;
	} else if (ent->research_id) {
		const TechInfo *tech = tech_info(ent->research_id);
		unsigned total = (tech ? std::max(1u, tech->seconds) : 1u) * DEFAULT_TICKS_PER_SECOND;
		active_secs = (ent->research_left + DEFAULT_TICKS_PER_SECOND - 1) / DEFAULT_TICKS_PER_SECOND;
		active_pct = std::clamp(1.0f - (float)ent->research_left / (float)total, 0.0f, 1.0f);
		unsigned pct_i = (unsigned)(active_pct * 100.0f);
		snprintf(buf, sizeof buf, "%u%% (%us)", pct_i, active_secs);
		ImU32 col_bar = is_age_research ? IM_COL32(228, 168, 36, 255) : IM_COL32(56, 152, 224, 255);
		draw_work_bar(box_bar_x, box_bar_y, box_bar_w, box_bar_h, active_pct, col_bar, buf);
	} else if (ent->train_count) {
		unsigned total = std::max(1u, entity_info.at((unsigned)ent->train_type).build_time) * DEFAULT_TICKS_PER_SECOND;
		active_secs = (ent->train_left + DEFAULT_TICKS_PER_SECOND - 1) / DEFAULT_TICKS_PER_SECOND;
		active_pct = std::clamp(1.0f - (float)ent->train_left / (float)total, 0.0f, 1.0f);
		// The Queue strip to the right displays the active queue, progress bar, timer, and click-to-cancel slots.
	} else if (ent->type == EntityType::farm && ent->built) {
		const PlayerView *fpv = ent->playerid < e->gv.players.size() ? &e->gv.players[ent->playerid] : nullptr;
		unsigned max_food = std::max(ent->food_left, fpv ? civ_farm_food(fpv->init.civ, fpv->techs) : farm_max_food(nullptr));
		float fpct = std::clamp((float)ent->food_left / (float)max_food, 0.0f, 1.0f);
		snprintf(buf, sizeof buf, "Food: %u/%u", ent->food_left, max_food);
		draw_work_bar(box_bar_x, box_bar_y, box_bar_w, box_bar_h, fpct, IM_COL32(212, 168, 56, 255), buf);
	} else if (resource_ent) {
		const float res_bar_y = top + 96 * scale;
		if (is_fish(ent->type)) {
			float fpct = std::clamp((float)ent->food_left / (float)fish_base_food, 0.0f, 1.0f);
			snprintf(buf, sizeof buf, "Food: %u/%u", ent->food_left, fish_base_food);
			draw_work_bar(box_bar_x, res_bar_y, box_bar_w, box_bar_h, fpct, IM_COL32(72, 168, 212, 255), buf);
		} else if (ent->type == EntityType::berries) {
			unsigned max_r = std::max(1u, ent->stats.maxhp);
			float rpct = std::clamp((float)ent->stats.hp / (float)max_r, 0.0f, 1.0f);
			snprintf(buf, sizeof buf, "Food: %u/%u", ent->stats.hp, max_r);
			draw_work_bar(box_bar_x, res_bar_y, box_bar_w, box_bar_h, rpct, IM_COL32(212, 140, 56, 255), buf);
		} else if (ent->type == EntityType::gold) {
			unsigned max_r = std::max(1u, ent->stats.maxhp);
			float rpct = std::clamp((float)ent->stats.hp / (float)max_r, 0.0f, 1.0f);
			snprintf(buf, sizeof buf, "Gold: %u/%u", ent->stats.hp, max_r);
			draw_work_bar(box_bar_x, res_bar_y, box_bar_w, box_bar_h, rpct, IM_COL32(216, 178, 42, 255), buf);
		} else if (ent->type == EntityType::stone) {
			unsigned max_r = std::max(1u, ent->stats.maxhp);
			float rpct = std::clamp((float)ent->stats.hp / (float)max_r, 0.0f, 1.0f);
			snprintf(buf, sizeof buf, "Stone: %u/%u", ent->stats.hp, max_r);
			draw_work_bar(box_bar_x, res_bar_y, box_bar_w, box_bar_h, rpct, IM_COL32(150, 154, 162, 255), buf);
		} else if (is_tree(ent->type)) {
			unsigned max_r = std::max(1u, ent->stats.maxhp);
			unsigned left = is_stump(ent->type) ? 0u : ent->stats.hp;
			float rpct = std::clamp((float)left / (float)max_r, 0.0f, 1.0f);
			snprintf(buf, sizeof buf, "Wood: %u/%u", left, max_r);
			draw_work_bar(box_bar_x, res_bar_y, box_bar_w, box_bar_h, rpct, IM_COL32(96, 164, 72, 255), buf);
		}
	} else if (ent->type == EntityType::wonder && ent->built && ent->food_left > 0) {
		float wpct = std::clamp(1.0f - (float)ent->food_left / 2000.0f, 0.0f, 1.0f);
		snprintf(buf, sizeof buf, "Victory: %u yrs", ent->food_left);
		draw_work_bar(box_bar_x, box_bar_y, box_bar_w, box_bar_h, wpct, IM_COL32(232, 188, 48, 255), buf);
	} else if (ent->type == EntityType::fishing_ship && ent->state == EntityState::attack) {
		draw_work_bar(box_bar_x, box_bar_y, box_bar_w, box_bar_h, 1.0f, IM_COL32(56, 152, 208, 255), "Fishing");
	} else if (ent->type == EntityType::trade_ship) {
		unsigned tphase = (ent->train_count >> 8) & 0xffu;
		unsigned tres = ent->train_count & 0xffu;
		static const char *res_names[3] = { "Wood", "Food", "Stone" };
		const char *rname = tres < 3 ? res_names[tres] : "Wood";
		if (tphase == 2 && ent->food_left > 0) {
			snprintf(buf, sizeof buf, "Cargo: %u Gold", ent->food_left);
			draw_work_bar(box_bar_x, box_bar_y, box_bar_w, box_bar_h, 1.0f, IM_COL32(224, 184, 48, 255), buf);
		} else if (tphase == 1) {
			snprintf(buf, sizeof buf, "Trading %s", rname);
			draw_work_bar(box_bar_x, box_bar_y, box_bar_w, box_bar_h, 0.5f, IM_COL32(72, 168, 212, 255), buf);
		} else {
			snprintf(buf, sizeof buf, "Goods: %s", rname);
			draw_work_bar(box_bar_x, box_bar_y, box_bar_w, box_bar_h, 0.0f, IM_COL32(120, 120, 120, 255), buf);
		}
	} else if (ent->type == EntityType::transport_ship) {
		unsigned cap = (owner_pv && tech_known(owner_pv->techs, 8)) ? 10u : 5u;
		unsigned count = ent->train_count;
		float cpct = cap ? std::clamp((float)count / (float)cap, 0.0f, 1.0f) : 0.0f;
		snprintf(buf, sizeof buf, "Cargo: %u/%u", count, cap);
		draw_work_bar(box_bar_x, box_bar_y, box_bar_w, box_bar_h, cpct, IM_COL32(72, 168, 212, 255), buf);
	}

	if (e->cv.playerindex != ent->playerid)
		return;

	if (ent->type == EntityType::transport_ship) {
		if (ent->train_count > 0) {
			float tx = menubar_left + 144 * scale;
			float ty = top + 20 * scale;
			const char *hint = "Right-click land to unload";
			ImVec2 hsz = ImGui::CalcTextSize(hint);
			bkg->AddRectFilled(ImVec2(tx - 4, ty - 2), ImVec2(tx + hsz.x + 4, ty + hsz.y + 2), IM_COL32(18, 12, 6, 200));
			bkg->AddText(ImVec2(tx, ty), IM_COL32_WHITE, hint);
		}
		return;
	}

	if (ent->type == EntityType::trade_ship) {
		BackgroundColors col = a.bkg_cols.at(io::DrsId::bkg_editor_menu);
		unsigned cur_res = ent->train_count & 0xffu;
		static const char *labels[3] = { "Trade Wood", "Trade Food", "Trade Stone" };
		static const char *helps[3] = {
			"Trade 20 Wood at a foreign Dock for Gold (right-click another player's Dock)",
			"Trade 20 Food at a foreign Dock for Gold (right-click another player's Dock)",
			"Trade 20 Stone at a foreign Dock for Gold (right-click another player's Dock)"
		};
		float bx0 = menubar_left + 144 * scale;
		float by0 = top + 16 * scale;
		float bw = 96 * scale, bh = 32 * scale, gap = 8 * scale;
		for (unsigned r = 0; r < 3; ++r) {
			float bx = bx0 + r * (bw + gap);
			if (frame_btn(col, labels[r], bx, by0, bw, bh, 1)) {
				play_sfx(SfxId::hud_click);
				if (e->client) {
					for (IdPoolRef sref : selected) {
						if (Entity *se = e->gv.try_get(sref); se && se->type == EntityType::trade_ship && se->playerid == ent->playerid)
							e->client->entity_research(se->ref, r);
					}
				}
			}
			if (cur_res == r)
				bkg->AddRect(ImVec2(bx, by0), ImVec2(bx + bw, by0 + bh), IM_COL32(248, 206, 72, 255), 0.0f, 0, 2.0f);
			hud_buttons.push_back({labels[r], bx, by0, bw, bh, true, false});
			if (mouse_over(bx, by0, bw, bh))
				help_line = helps[r];
		}
		return;
	}
	
	if (is_building(info.type)) {
		if (!ent->built) {
			unsigned pct_i = ent->stats.maxhp ? ent->stats.hp * 100 / ent->stats.maxhp : 0;
			char title[64];
			snprintf(title, sizeof title, "Constructing %s", info.name.c_str());
			ImVec2 tsz = ImGui::CalcTextSize(title);
			float tx = menubar_left + 144 * scale;
			float ty = top + 20 * scale;
			bkg->AddRectFilled(ImVec2(tx - 4, ty - 2), ImVec2(tx + tsz.x + 4, ty + tsz.y + 2), IM_COL32(18, 12, 6, 200));
			bkg->AddText(ImVec2(tx, ty), IM_COL32_WHITE, title);
			char pbuf[32];
			snprintf(pbuf, sizeof pbuf, "%u%% (%u/%u HP)", pct_i, ent->stats.hp, ent->stats.maxhp);
			draw_work_bar(tx, top + 42 * scale, 220 * scale, 18 * scale, active_pct, IM_COL32(72, 178, 84, 255), pbuf);
		}

		const ImageSet &s_units = a.anim_at(io::DrsId::gif_unit_icons);
		const ImageSet &s_techs = a.anim_at(io::DrsId::gif_tech_icons);

		x0 = menubar_left + 140 * scale;
		y0 = top + 10 * scale;

		BackgroundColors col = a.bkg_cols.at(io::DrsId::bkg_editor_menu);

		if (ent->playerid >= e->gv.players.size())
			return;
		const PlayerView &pv = e->gv.players[ent->playerid];
		unsigned slot = 0;
		auto next_slot = [&](float &bx, float &by) {
			bx = x0 + (slot % 5) * 52 * scale;
			by = y0 + (slot / 5) * 58 * scale;
			slot++;
		};

		if (ent->built) {
			struct BuildingCmd {
				bool is_train = false;
				const TrainRule *train = nullptr;
				bool pop_full = false;
				const TechInfo *tech = nullptr;
				bool researching_this = false;
				bool disabled = false;
			};
			std::vector<BuildingCmd> cmds;

			for (const TrainRule &rule : train_rules()) {
				if (rule.building != ent->type)
					continue;
				if (!civ_allows(rule.civs, pv.init.civ))
					continue;

				const char *why = train_block(pv.init.civ, pv.age, pv.techs, ent->type, rule.unit, pv.pop, pv.pop_cap);
				bool pop_full = why[0] && std::string(why) == "Need more houses";
				if (why[0] && !pop_full)
					continue;

				BuildingCmd cmd;
				cmd.is_train = true;
				cmd.train = &rule;
				cmd.pop_full = pop_full;
				cmds.push_back(cmd);
			}

			for (const TechInfo &tech : all_techs()) {
				if (!tech.researchable || tech.building != ent->type || !civ_allows(tech.civs, pv.init.civ))
					continue;
				if (tech_known(pv.techs, tech.id))
					continue;

				const bool researching_this = ent->research_id == tech.id;
				const char *why = research_block(pv.init.civ, pv.age, pv.techs, ent->type, tech.id);
				bool show_age = age_tech(tech.id) && pv.age < 4 && tech.age == pv.age;
				if (why[0] && !show_age && !researching_this)
					continue;

				BuildingCmd cmd;
				cmd.is_train = false;
				cmd.tech = &tech;
				cmd.researching_this = researching_this;
				cmd.disabled = why[0] != 0;
				cmds.push_back(cmd);
			}

			if (is_tower(ent->type))
				show_tower_commands(*ent, cmds.empty() ? x0 : x0 + 270 * scale, y0);

			// 2 rows x 5 columns = 10 slots so building commands never overflow below the HUD bar.
			static IdPoolRef cmd_page_ref = invalid_ref;
			static unsigned cmd_page = 0;
			if (cmd_page_ref != ent->ref) {
				cmd_page_ref = ent->ref;
				cmd_page = 0;
			}
			constexpr unsigned cols = 5;
			constexpr unsigned max_slots = 10;
			const bool paginate = cmds.size() > max_slots;
			const unsigned per_page = paginate ? (max_slots - 1) : max_slots;
			const unsigned pages = std::max(1u, (unsigned)((cmds.size() + per_page - 1) / per_page));
			if (cmd_page >= pages)
				cmd_page = 0;

			const unsigned start_idx = cmd_page * per_page;
			const unsigned end_idx = std::min((unsigned)cmds.size(), start_idx + per_page);
			float page_btn_w = 50.0f * scale, page_btn_h = 50.0f * scale;

			for (unsigned idx = start_idx; idx < end_idx; ++idx) {
				const BuildingCmd &cmd = cmds[idx];
				float bx, by;
				next_slot(bx, by);

				if (cmd.is_train) {
					const TrainRule &rule = *cmd.train;
					const bool pop_full = cmd.pop_full;
					const EntityInfo &trained = entity_info.at((unsigned)rule.unit);
					const Resources ucost = civ_unit_cost(pv.init.civ, rule.unit);
					const gfx::ImageRef &img_unit = a.at(s_units.try_at(ent->playerid, trained.icon));
					float bw = img_unit.bnds.w * scale + 4, bh = img_unit.bnds.h * scale + 4;
					page_btn_w = bw;
					page_btn_h = bh;
					std::string help = with_hotkey(train_hotkey_char(rule.unit), cost_help(lang_text(train_command_id(rule.unit), trained.name.c_str()), ucost));

					char lbl[32];
					snprintf(lbl, sizeof lbl, "train %u", slot);
					if (frame_btn(col, lbl, bx - 2, by - 2, bw, bh, 1)) {
						play_sfx(SfxId::hud_click);
						if (pop_full)
							show_notice(lang_text(3005, "You need to build more houses."));
						else if (!pv.res.can_afford(ucost))
							show_notice(shortage_text(pv.res, ucost));
						else if (ent->research_id)
							show_notice("Cannot train while researching.");
						else if (ent->train_count >= train_queue_max)
							show_notice("Training queue is full (" + std::to_string(train_queue_max) + " max).");
						else if (e->client)
							e->client->entity_train(ent->ref, rule.unit);
					}
					bkg->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw - 4, by + bh - 4), IM_COL32(18, 16, 12, 255));
					image(img_unit, bx, by, scale);
					if (unsigned queued = ent->queued_count(rule.unit)) {
						const float unit_pct = ent->train_type == rule.unit ? active_pct : 0.0f;
						// Highlight active queued unit button with progress bar and queue count badge.
						float bar_h = 5 * scale;
						bkg->AddRectFilled(ImVec2(bx, by + bh - 4 - bar_h), ImVec2(bx + bw - 4, by + bh - 4), IM_COL32(0, 0, 0, 200));
						bkg->AddRectFilled(ImVec2(bx, by + bh - 4 - bar_h), ImVec2(bx + (bw - 4) * unit_pct, by + bh - 4), IM_COL32(64, 210, 96, 255));
						bkg->AddRect(ImVec2(bx - 2, by - 2), ImVec2(bx - 2 + bw, by - 2 + bh), IM_COL32(80, 230, 110, 255), 0.0f, 0, 2.0f);
						char badge[16];
						snprintf(badge, sizeof badge, "x%u", queued);
						ImVec2 bsz = ImGui::CalcTextSize(badge);
						float qx = bx - 2 + bw - bsz.x - 4 * scale;
						float qy = by;
						bkg->AddRectFilled(ImVec2(qx - 2, qy - 1), ImVec2(qx + bsz.x + 2, qy + bsz.y + 1), IM_COL32(0, 0, 0, 210));
						bkg->AddText(ImVec2(qx, qy), IM_COL32(130, 255, 145, 255), badge);
					}
					hud_buttons.push_back({trained.name, bx - 2, by - 2, bw, bh, true, false});
					if (mouse_over(bx - 2, by - 2, bw, bh))
						help_line = help;
				} else {
					const TechInfo &tech = *cmd.tech;
					const bool researching_this = cmd.researching_this;
					const bool disabled = cmd.disabled;
					const gfx::ImageRef &img_tech = a.at(s_techs.try_at(ent->playerid, tech.icon));
					float bw = img_tech.bnds.w * scale + 4, bh = img_tech.bnds.h * scale + 4;
					page_btn_w = bw;
					page_btn_h = bh;
					std::string help = cost_help(research_command(tech), tech.cost);
					if (const char *desc = tech_description(tech.id); desc && desc[0]) {
						help += " - ";
						help += desc;
					}
					if (age_tech(tech.id)) {
						unsigned have_b = age_building_count_view(e->gv, ent->playerid, tech.age);
						if (have_b < 2)
							help += " (need " + std::to_string(2 - have_b) + " more)";
					}
					char lbl[32];
					snprintf(lbl, sizeof lbl, "tech %u", tech.id);
					if (!disabled && frame_btn(col, lbl, bx - 2, by - 2, bw, bh, 1)) {
						play_sfx(SfxId::hud_click);
						if (!pv.res.can_afford(tech.cost))
							show_notice(shortage_text(pv.res, tech.cost));
						else if (ent->train_count || ent->research_id)
							show_notice("Building is busy.");
						else if (e->client)
							e->client->entity_research(ent->ref, tech.id);
					}
					bkg->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw - 4, by + bh - 4), IM_COL32(18, 16, 12, 255));
					image(img_tech, bx, by, scale);
					if (researching_this) {
						// Rising progress overlay + pulsing glow border on active tech/age-up icon.
						float fill_h = (bh - 4) * active_pct;
						bkg->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw - 4, by + bh - 4 - fill_h), IM_COL32(0, 0, 0, 145));
						ImU32 border = is_age_research
							? IM_COL32(255, (int)(175 + 65 * pulse), 40, 255)
							: IM_COL32(80, (int)(175 + 60 * pulse), 255, 255);
						bkg->AddRect(ImVec2(bx - 2, by - 2), ImVec2(bx - 2 + bw, by - 2 + bh), border, 0.0f, 0, 2.5f);
						char ptxt[16];
						snprintf(ptxt, sizeof ptxt, "%u%%", (unsigned)(active_pct * 100.0f));
						ImVec2 psz = ImGui::CalcTextSize(ptxt);
						float px = bx + ((bw - 4) - psz.x) * 0.5f;
						float py = by + ((bh - 4) - psz.y) * 0.5f;
						bkg->AddRectFilled(ImVec2(px - 2, py - 1), ImVec2(px + psz.x + 2, py + psz.y + 1), IM_COL32(0, 0, 0, 195));
						bkg->AddText(ImVec2(px, py), IM_COL32_WHITE, ptxt);
					} else if (disabled) {
						bkg->AddRectFilled(ImVec2(bx - 2, by - 2), ImVec2(bx - 2 + bw, by - 2 + bh), IM_COL32(0, 0, 0, 120));
					}
					hud_buttons.push_back({tech.name, bx - 2, by - 2, bw, bh, true, disabled || researching_this});
					if (mouse_over(bx - 2, by - 2, bw, bh))
						help_line = help;
				}
			}

			if (paginate) {
				float bx = x0 + (cols - 1) * 52 * scale;
				float by = y0 + 58 * scale;
				const bool has_next = (cmd_page + 1) < pages;
				const char *plbl = has_next ? "More >" : "< Back";
				if (frame_btn(col, plbl, bx - 2, by - 2, page_btn_w, page_btn_h, 1)) {
					play_sfx(SfxId::hud_click);
					cmd_page = (cmd_page + 1) % pages;
				}
				char phelp[64];
				snprintf(phelp, sizeof phelp, "%s (Page %u/%u)", has_next ? "More Commands" : "Previous Commands", cmd_page + 1, pages);
				hud_buttons.push_back({has_next ? "More Commands" : "Previous Commands", bx - 2, by - 2, page_btn_w, page_btn_h, true, false});
				if (mouse_over(bx - 2, by - 2, page_btn_w, page_btn_h))
					help_line = phelp;
			}

			// Dedicated active research / training queue strip so progress and queue count are unmistakable.
			// Clamp/compact against the minimap left edge so it never overlaps at 800x600.
			if (ent->research_id || ent->train_count) {
				const bool uses_row2 = paginate || (end_idx - start_idx) > 5;
				float strip_x = uses_row2 ? x0 + 5 * 52 * scale + 12 * scale : x0;
				float strip_y = uses_row2 ? y0 + 2 * scale : y0 + 62 * scale;
				float right_edge = vp ? (vp->WorkPos.x + vp->WorkSize.x) : ImGui::GetIO().DisplaySize.x;
				if (gmb_bottom.w > 0)
					right_edge = std::min(right_edge, (float)(gmb_bottom.x + gmb_bottom.w));
				float mm_left = right_edge - 226.0f * scale; // matches show_minimap: 216*scale + 10*scale margin
				if (minimap_rect.w > 0 && minimap_rect.x > (int)(menubar_left + 140 * scale))
					mm_left = std::min(mm_left, (float)minimap_rect.x);
				const float strip_max_x = mm_left - 8.0f * scale;
				const float avail_w = std::max(80.0f * scale, strip_max_x - strip_x);

				bkg->PushClipRect(ImVec2(strip_x - 2, strip_y - 4 * scale), ImVec2(strip_max_x + 2, top + menubar_h), true);
				if (ent->research_id) {
					const TechInfo *tech = tech_info(ent->research_id);
					const gfx::ImageRef &it = a.at(s_techs.try_at(ent->playerid, tech ? tech->icon : 0));
					ImU32 rcol = is_age_research ? IM_COL32(232, 170, 32, 255) : IM_COL32(60, 160, 232, 255);
					const char *prefix = is_age_research ? "Advancing to" : "Researching";
					char title[96];
					snprintf(title, sizeof title, "%s %s", prefix, tech ? tech->name : "Research");
					char pbuf[48];
					snprintf(pbuf, sizeof pbuf, "%u%% - %us left", (unsigned)(active_pct * 100.0f), active_secs);
					if (avail_w < 210.0f * scale) {
						float isz = 30.0f * scale;
						bkg->AddRectFilled(ImVec2(strip_x - 2, strip_y - 2), ImVec2(strip_x + isz + 2, strip_y + isz + 2), IM_COL32(0, 0, 0, 210));
						bkg->AddImage(e->tex1, ImVec2(strip_x, strip_y), ImVec2(strip_x + isz, strip_y + isz), ImVec2(it.s0, it.t0), ImVec2(it.s1, it.t1));
						bkg->AddRect(ImVec2(strip_x - 2, strip_y - 2), ImVec2(strip_x + isz + 2, strip_y + isz + 2), rcol, 0.0f, 0, 2.0f);
						float tx = strip_x + isz + 6 * scale, ty = strip_y + 2 * scale;
						ImVec2 tsz = ImGui::CalcTextSize(tech ? tech->name : "Research");
						float tw = std::min(tsz.x, std::max(0.0f, strip_max_x - tx - 2));
						bkg->AddRectFilled(ImVec2(tx - 3, ty - 1), ImVec2(tx + tw + 3, ty + tsz.y + 1), IM_COL32(18, 12, 6, 200));
						bkg->AddText(ImVec2(tx, ty), IM_COL32_WHITE, tech ? tech->name : "Research");
						draw_work_bar(strip_x, strip_y + isz + 8 * scale, avail_w, 18 * scale, active_pct, rcol, pbuf);
					} else {
						float isz = 40 * scale;
						bkg->AddRectFilled(ImVec2(strip_x - 2, strip_y - 2), ImVec2(strip_x + isz + 2, strip_y + isz + 2), IM_COL32(0, 0, 0, 210));
						bkg->AddImage(e->tex1, ImVec2(strip_x, strip_y), ImVec2(strip_x + isz, strip_y + isz), ImVec2(it.s0, it.t0), ImVec2(it.s1, it.t1));
						bkg->AddRect(ImVec2(strip_x - 2, strip_y - 2), ImVec2(strip_x + isz + 2, strip_y + isz + 2), rcol, 0.0f, 0, 2.0f);
						ImVec2 tsz = ImGui::CalcTextSize(title);
						float tx = strip_x + isz + 10 * scale, ty = strip_y + 1 * scale;
						float tw = std::min(tsz.x, std::max(0.0f, strip_max_x - tx - 4));
						bkg->AddRectFilled(ImVec2(tx - 4, ty - 1), ImVec2(tx + tw + 4, ty + tsz.y + 1), IM_COL32(18, 12, 6, 200));
						bkg->AddText(ImVec2(tx, ty), IM_COL32_WHITE, title);
						float bar_w = std::min(220.0f * scale, std::max(60.0f * scale, strip_max_x - tx));
						draw_work_bar(tx, strip_y + 20 * scale, bar_w, 18 * scale, active_pct, rcol, pbuf);
					}
				} else if (ent->train_count) {
					const EntityInfo &trained = entity_info.at((unsigned)ent->train_type);
					// One icon for each run of equal units, in the order they will be trained.
					struct QueueRun { EntityType type; unsigned first, count; };
					std::vector<QueueRun> runs;
					for (unsigned i = 0; i < ent->train_count && i < train_queue_max; ++i) {
						EntityType t = ent->queued_type(i);
						if (runs.empty() || runs.back().type != t)
							runs.push_back({ t, i, 1 });
						else
							++runs.back().count;
					}
					const unsigned show_n = (unsigned)runs.size();
					const float cols = (float)std::max(5u, show_n);
					float gap = (avail_w < 190.0f * scale || show_n > 5) ? std::max(2.0f * scale, std::floor(avail_w * 0.01f)) : 5.0f * scale;
					float isz = std::min(34.0f * scale, std::floor((avail_w - (cols - 1.0f) * gap) / cols));
					isz = std::max(10.0f * scale, isz);
					char hdr[64];
					if (avail_w < 190.0f * scale)
						snprintf(hdr, sizeof hdr, "%s (%u/%u) %us", trained.name.c_str(), ent->train_count, train_queue_max, active_secs);
					else
						snprintf(hdr, sizeof hdr, "Queue: %s (%u/%u) - %us", trained.name.c_str(), ent->train_count, train_queue_max, active_secs);
					ImVec2 hsz = ImGui::CalcTextSize(hdr);
					float hx = strip_x, hy = strip_y - 2 * scale;
					float hw = std::min(hsz.x, std::max(0.0f, strip_max_x - hx - 3));
					bkg->AddRectFilled(ImVec2(hx - 2, hy - 1), ImVec2(hx + hw + 3, hy + hsz.y + 1), IM_COL32(18, 12, 6, 185));
					bkg->AddText(ImVec2(hx, hy), IM_COL32_WHITE, hdr);
					float qy = strip_y + 14 * scale;
					for (unsigned qi = 0; qi < show_n; ++qi) {
						const QueueRun &run = runs[qi];
						const EntityInfo &queued = entity_info.at((unsigned)run.type);
						const gfx::ImageRef &iu = a.at(s_units.try_at(ent->playerid, queued.icon));
						float qx = strip_x + qi * (isz + gap);
						bool qhov = mouse_over(qx - 1, qy - 1, isz + 2, isz + 2);
						bkg->AddRectFilled(ImVec2(qx - 1, qy - 1), ImVec2(qx + isz + 1, qy + isz + 1), IM_COL32(18, 16, 12, 245));
						bkg->AddImage(e->tex1, ImVec2(qx, qy), ImVec2(qx + isz, qy + isz), ImVec2(iu.s0, iu.t0), ImVec2(iu.s1, iu.t1));
						if (qi == 0) {
							float fill_h = isz * active_pct;
							bkg->AddRectFilled(ImVec2(qx, qy), ImVec2(qx + isz, qy + isz - fill_h), IM_COL32(0, 0, 0, 125));
							bkg->AddRectFilled(ImVec2(qx, qy + isz - 4 * scale), ImVec2(qx + isz * active_pct, qy + isz), IM_COL32(64, 215, 96, 255));
							bkg->AddRect(ImVec2(qx - 1, qy - 1), ImVec2(qx + isz + 1, qy + isz + 1), qhov ? IM_COL32(255, 72, 72, 255) : IM_COL32(90, 235, 115, 255), 0.0f, 0, 1.5f);
						} else {
							bkg->AddRectFilled(ImVec2(qx, qy), ImVec2(qx + isz, qy + isz), IM_COL32(0, 0, 0, 75));
							bkg->AddRect(ImVec2(qx - 1, qy - 1), ImVec2(qx + isz + 1, qy + isz + 1), qhov ? IM_COL32(255, 72, 72, 255) : IM_COL32(180, 180, 180, 180), 0.0f, 0, 1.5f);
						}
						if (run.count > 1) {
							char nbuf[16];
							snprintf(nbuf, sizeof nbuf, "x%u", run.count);
							ImVec2 nsz = ImGui::CalcTextSize(nbuf);
							float nx = qx + isz - nsz.x - 1 * scale;
							bkg->AddRectFilled(ImVec2(nx - 1, qy), ImVec2(qx + isz, qy + nsz.y), IM_COL32(0, 0, 0, 190));
							bkg->AddText(ImVec2(nx, qy), IM_COL32(150, 255, 165, 255), nbuf);
						}
						if (qhov) {
							bkg->AddRectFilled(ImVec2(qx, qy), ImVec2(qx + isz, qy + isz), IM_COL32(120, 12, 12, 120));
							bkg->AddLine(ImVec2(qx + 4 * scale, qy + 4 * scale), ImVec2(qx + isz - 4 * scale, qy + isz - 4 * scale), IM_COL32(255, 64, 64, 255), 3.0f);
							bkg->AddLine(ImVec2(qx + isz - 4 * scale, qy + 4 * scale), ImVec2(qx + 4 * scale, qy + isz - 4 * scale), IM_COL32(255, 64, 64, 255), 3.0f);
							help_line = "Click to cancel one " + queued.name + " (refunds cost)";
							if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
								play_sfx(SfxId::hud_click);
								if (e->client)
									e->client->entity_cancel_train(ent->ref, run.first + run.count - 1);
							}
						}
					}
				}
				bkg->PopClipRect();
			}
		}
	} else if (is_worker(ent->type)) {
		state = HudState::worker;

		const ImageSet &s_task = a.anim_at(io::DrsId::gif_task_icons);
		const gfx::ImageRef &img_build = a.at(s_task.try_at(ent->playerid, s_task.count() > 2 ? 2u : 0u));

		BackgroundColors col = a.bkg_cols.at(io::DrsId::bkg_editor_menu);

		x0 = menubar_left + 140 * scale;
		y0 = top + 10 * scale;

		if (build_menu < 0) {
			float bw = img_build.bnds.w * scale + 4;
			float bh = img_build.bnds.h * scale + 4;
			if (frame_btn(col, "build 1", x0 - 2, y0 - 2, bw, bh, 1)) {
				play_sfx(SfxId::hud_click);
				build_menu = 0; // TODO open build menu
			}

			bkg->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + img_build.bnds.w * scale, y0 + img_build.bnds.h * scale), IM_COL32(18, 16, 12, 255));
			image(img_build, x0, y0, scale);
			hud_buttons.push_back({"Build", x0 - 2, y0 - 2, bw, bh, true, false});
			if (mouse_over(x0 - 2, y0 - 2, bw, bh))
				help_line = "[B] Build";
			show_unit_commands(x0 + bw + 6 * scale, y0 - 2);
		} else {
			state = HudState::buildmenu;
			if (ent->playerid >= e->gv.players.size())
				return;
			const PlayerView &pv = e->gv.players[ent->playerid];
			const ImageSet &s_bld = a.anim_at((io::DrsId)building_icon_sheet(pv.init.civ, a.native_pack));
			unsigned p = ent->playerid;
			float margin = 4;

			std::vector<const BuildRule *> avail;
			for (const BuildRule &rule : build_rules()) {
				if (!civ_allows(rule.civs, pv.init.civ))
					continue;
				bool required = true;
				if (rule.requires_building != EntityType::max) {
					required = false;
					for (const Entity &other : e->gv.entities)
						if (other.playerid == ent->playerid && other.type == rule.requires_building && other.is_alive() && other.built)
							required = true;
				}
				const char *why = build_block(pv.init.civ, pv.age, pv.techs, rule.building, required);
				if (why[0])
					continue;
				avail.push_back(&rule);
			}

			// 2 rows x 5 columns = 10 slots so build icons stay clear of the minimap and HUD bottom.
			constexpr unsigned cols = 5;
			constexpr unsigned max_slots = 10;
			const bool paginate = avail.size() > max_slots;
			const unsigned per_page = paginate ? (max_slots - 1) : max_slots;
			const unsigned pages = std::max(1u, (unsigned)((avail.size() + per_page - 1) / per_page));
			if (build_menu >= (int)pages)
				build_menu = 0;

			const unsigned start_idx = (unsigned)build_menu * per_page;
			const unsigned end_idx = std::min((unsigned)avail.size(), start_idx + per_page);
			float slot_w = 50.0f * scale, slot_h = 50.0f * scale;

			unsigned i = 0;
			for (unsigned idx = start_idx; idx < end_idx; ++idx) {
				const BuildRule &rule = *avail[idx];
				const EntityInfo &binfo = entity_info.at((unsigned)rule.building);
				const Resources bcost = civ_building_cost(pv.init.civ, rule.building);
				const gfx::ImageRef &icon = a.at(s_bld.try_at(p, building_icon(rule.building, pv.age)));
				float w = icon.bnds.w * scale, h = icon.bnds.h * scale;
				slot_w = w;
				slot_h = h;
				float bx = x0 + (i % cols) * (w + margin + 4);
				float by = y0 + (i / cols) * (h + margin + 4);
				i++;
				std::string help = build_help_text(rule.building, cost_help(lang_text(build_command_id(rule.building), binfo.name.c_str()), bcost));

				char lbl[32];
				snprintf(lbl, sizeof lbl, "build %u", i);
				if (frame_btn(col, lbl, bx - 2, by - 2, w + margin, h + margin, 1)) {
					play_sfx(SfxId::hud_click);
					if (!pv.res.can_afford(bcost))
						show_notice(shortage_text(pv.res, bcost));
					else {
						placing = (int)rule.building;
						build_menu = -1;
					}
				}
				image(icon, bx, by, scale);
				hud_buttons.push_back({binfo.name, bx - 2, by - 2, w + margin, h + margin, true, false});
				if (mouse_over(bx - 2, by - 2, w + margin, h + margin))
					help_line = help;
			}

			if (paginate) {
				float bx = x0 + (cols - 1) * (slot_w + margin + 4);
				float by = y0 + (slot_h + margin + 4);
				const bool has_next = (unsigned)(build_menu + 1) < pages;
				const char *plbl = has_next ? "More >" : "< Back";
				if (frame_btn(col, plbl, bx - 2, by - 2, slot_w + margin, slot_h + margin, 1)) {
					play_sfx(SfxId::hud_click);
					build_menu = (build_menu + 1) % (int)pages;
				}
				char phelp[64];
				snprintf(phelp, sizeof phelp, "%s (Page %d/%u)", has_next ? "More Buildings" : "Previous Buildings", build_menu + 1, pages);
				hud_buttons.push_back({"More Buildings", bx - 2, by - 2, slot_w + margin, slot_h + margin, true, false});
				if (mouse_over(bx - 2, by - 2, slot_w + margin, slot_h + margin))
					help_line = phelp;
			}
		}
	} else if (is_unit(ent->type)) {
		show_unit_commands(menubar_left + 140 * scale, top + 8 * scale);
	}
}

}

}
