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
	left = vp->WorkPos.x + vp->WorkSize.x / 2 - floor(e.cam_x);
	top = vp->WorkPos.y + vp->WorkSize.y / 2 - floor(e.cam_y);

	bkg = ImGui::GetBackgroundDrawList();
	gui = &io;
	aoe::ui::vp = vp;
}

void UICache::idle_editor(Engine &e) {
	e.gv.try_read(scn_game);
}

void UICache::play_sfx(SfxId id, int loops) {
	e->sfx.play_sfx(id, loops);
}

void UICache::idle_game() {
	ZoneScoped;

	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGuiIO &io = ImGui::GetIO();

	scale = std::max(1.0f, e->font_scaling ? io.DisplaySize.y / WINDOW_HEIGHT_MAX : 1.0f);

	float old_left = left, old_top = top;

	left = vp->WorkPos.x + vp->WorkSize.x / 2 - floor(e->cam_x);
	top = vp->WorkPos.y + vp->WorkSize.y / 2 - floor(e->cam_y);

	// adjust selection area if the camera is moving
	float dx = left - old_left, dy = top - old_top;

	if (fabs(dx) > 0.5f || fabs(dy) > 0.5f) {
		start_x += dx;
		start_y += dy;
	}

	bkg = ImGui::GetBackgroundDrawList();

	if (e->gv.entities.empty()) {
		cam_started = false;
		gameover_dismissed = false;
		last_age = 0;
	}

	if (e->cv.playerindex < e->gv.players.size()) {
		unsigned cur_age = e->gv.players[e->cv.playerindex].age;
		if (last_age > 0 && cur_age > last_age)
			play_sfx(SfxId::gameover_victory);
		last_age = cur_age;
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
		if (ent.playerid != e->cv.playerindex)
			continue;
		if (!pending_builders.empty() && ent.type == pending_place_type
			&& (int)ent.x == pending_place_tx && (int)ent.y == pending_place_ty) {
			for (IdPoolRef bref : pending_builders)
				e->client->entity_infer(bref, ent.ref);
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

	auto &killed = e->gv.entities_killed;

	for (const EntityView &ev : killed) {
		if (ev.playerid != e->cv.playerindex)
			continue;
		// TODO filter if out of camera range
		if (is_building(ev.type)) {
			play_sfx(SfxId::bld_die_random);
			continue;
		}

		switch (ev.type) {
		default:
			play_sfx(SfxId::villager_die_random);
			break;
		}
	}

	killed.clear();

	for (unsigned pos : e->gv.players_died) {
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
			build_menu = 0;
			placing = 0;
			gameover_dismissed = false;
		} else {
			play_sfx(SfxId::player_resign);
		}
	}
}

void UICache::try_kill_first_entity() {
	ZoneScoped;
	if (!selected.empty())
		e->client->entity_kill(*selected.begin());
}

void UICache::image(const gfx::ImageRef &ref, float x, float y, float scale) {
	bkg->AddImage(e->tex1, ImVec2(x, y), ImVec2(x + ref.bnds.w * scale, y + ref.bnds.h * scale), ImVec2(ref.s0, ref.t0), ImVec2(ref.s1, ref.t1));
}

std::optional<Entity> UICache::first_selected_entity() {
	ZoneScoped;
	if (selected.empty())
		return std::nullopt;

	IdPoolRef ref = *selected.begin();
	Entity *ent = e->gv.try_get(ref);
	return ent ? *ent : std::optional<Entity>(std::nullopt);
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

bool UICache::find_idle_villager(unsigned playerid) {
	bool changed = false;

	for (VisualEntity &v : entities) {
		Entity *ent = e->gv.try_get(v.ref);
		if (!ent || ent->playerid != playerid || !is_worker(ent->type))
			continue;

		if (ent->state == EntityState::alive) {
			if (!changed) {
				changed = true;
				selected.clear();
			}
			selected.emplace_back(ent->ref);
			if (selected.size() == 1)
				focus_camera(*ent);
		}
	}

	return changed;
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

	const PlayerView &pv = e->gv.players.at(ent->playerid);
	bool required = true;
	for (const BuildRule &rule : build_rules()) {
		if (rule.building != target || rule.requires_building == EntityType::max)
			continue;
		required = false;
		for (const Entity &other : e->gv.entities)
			if (other.playerid == ent->playerid && other.type == rule.requires_building && other.is_alive() && other.built)
				required = true;
	}
	// If the requested tower/wall tier is upgraded, select the highest unlocked tier.
	if (target == EntityType::watch_tower) {
		for (EntityType cand : {EntityType::ballista_tower, EntityType::guard_tower, EntityType::sentry_tower, EntityType::watch_tower})
			if (!build_block(pv.init.civ, pv.age, pv.techs, cand, required)[0]) { target = cand; break; }
	} else if (target == EntityType::wall) {
		for (EntityType cand : {EntityType::fortified_wall, EntityType::stone_wall, EntityType::wall})
			if (!build_block(pv.init.civ, pv.age, pv.techs, cand, required)[0]) { target = cand; break; }
	}

	const char *why = build_block(pv.init.civ, pv.age, pv.techs, target, required);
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
	const PlayerView &pv = e->gv.players.at(ent->playerid);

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
		else if (ent->train_count && ent->train_type != rule.unit)
			show_notice("Already training a different unit.");
		else if (ent->train_count >= 5)
			show_notice("Training queue is full (5 max).");
		else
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

void UICache::show_idle_villager_badge() {
	if (!bkg || !vp || e->menu_state == MenuState::editor_scenario)
		return;
	const unsigned me = e->cv.playerindex;
	unsigned idle_count = 0;
	for (const Entity &ent : e->gv.entities) {
		if (ent.is_alive() && ent.playerid == me && is_worker(ent.type) && ent.state == EntityState::alive)
			idle_count++;
	}
	if (!idle_count)
		return;

	char lbl[48];
	snprintf(lbl, sizeof lbl, "Idle Villagers: %u", idle_count);
	ImVec2 tsz = ImGui::CalcTextSize(lbl);
	float pad_x = 10.0f * scale, pad_y = 5.0f * scale;
	float bw = tsz.x + pad_x * 2.0f;
	float bh = tsz.y + pad_y * 2.0f;
	float bx = vp->WorkPos.x + vp->WorkSize.x - bw - 12.0f * scale;
	float by = vp->WorkPos.y + 30.0f * scale;
	bool hov = mouse_over(bx, by, bw, bh);

	bkg->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + bh), hov ? IM_COL32(58, 42, 18, 225) : IM_COL32(22, 18, 12, 195), 4.0f);
	bkg->AddRect(ImVec2(bx, by), ImVec2(bx + bw, by + bh), hov ? IM_COL32(255, 212, 92, 245) : IM_COL32(215, 178, 86, 200), 4.0f, 0, 1.5f);
	bkg->AddText(ImVec2(bx + pad_x + 1, by + pad_y + 1), IM_COL32(0, 0, 0, 220), lbl);
	bkg->AddText(ImVec2(bx + pad_x, by + pad_y), IM_COL32(255, 228, 130, 255), lbl);

	if (hov) {
		help_line = "Click (or press '.') to select next idle villager";
		if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			if (find_idle_villager(me))
				play_sfx(SfxId::villager_random);
		}
	}
}

void UICache::show_hud_selection(float menubar_left, float top, float menubar_h) {
	ZoneScoped;
	state = HudState::start;
	help_line.clear();
	hud_buttons.clear();

	std::optional<Entity> ent = first_selected_entity();
	if (!ent.has_value())
		return;

	// 5, 649 -> 5, 7
	bkg->AddRectFilled(ImVec2(menubar_left + 8 * scale, top + 7 * scale), ImVec2(menubar_left + 131 * scale, top + menubar_h - 7 * scale), IM_COL32_BLACK);

	// TODO determine description
	// 8, 650 -> 5, 8
	const EntityInfo &info = entity_info.at((unsigned)ent->type);

	unsigned civ = e->gv.players.at(ent->playerid).init.civ;
	unsigned age = e->gv.players.at(ent->playerid).age;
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
	} else if (ent->type == EntityType::fishing_ship && ent->state == EntityState::attack) {
		draw_work_bar(box_bar_x, box_bar_y, box_bar_w, box_bar_h, 1.0f, IM_COL32(56, 152, 208, 255), "Fishing");
	}

	if (e->cv.playerindex != ent->playerid)
		return;
	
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

		const PlayerView &pv = e->gv.players.at(ent->playerid);
		unsigned slot = 0;
		auto next_slot = [&](float &bx, float &by) {
			bx = x0 + (slot % 5) * 52 * scale;
			by = y0 + (slot / 5) * 58 * scale;
			slot++;
		};

		if (ent->built) {
			for (const TrainRule &rule : train_rules()) {
				if (rule.building != ent->type)
					continue;
				if (!civ_allows(rule.civs, pv.init.civ))
					continue;

				const char *why = train_block(pv.init.civ, pv.age, pv.techs, ent->type, rule.unit, pv.pop, pv.pop_cap);
				bool pop_full = why[0] && std::string(why) == "Need more houses";
				if (why[0] && !pop_full)
					continue;

				float bx, by;
				next_slot(bx, by);
				const EntityInfo &trained = entity_info.at((unsigned)rule.unit);
				const Resources ucost = civ_unit_cost(pv.init.civ, rule.unit);
				const gfx::ImageRef &img_unit = a.at(s_units.try_at(ent->playerid, trained.icon));
				float bw = img_unit.bnds.w * scale + 4, bh = img_unit.bnds.h * scale + 4;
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
					else if (ent->train_count && ent->train_type != rule.unit)
						show_notice("Already training a different unit.");
					else if (ent->train_count >= 5)
						show_notice("Training queue is full (5 max).");
					else
						e->client->entity_train(ent->ref, rule.unit);
				}
				bkg->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw - 4, by + bh - 4), IM_COL32(18, 16, 12, 255));
				image(img_unit, bx, by, scale);
				if (ent->train_count && ent->train_type == rule.unit) {
					// Highlight active queued unit button with progress bar and queue count badge.
					float bar_h = 5 * scale;
					bkg->AddRectFilled(ImVec2(bx, by + bh - 4 - bar_h), ImVec2(bx + bw - 4, by + bh - 4), IM_COL32(0, 0, 0, 200));
					bkg->AddRectFilled(ImVec2(bx, by + bh - 4 - bar_h), ImVec2(bx + (bw - 4) * active_pct, by + bh - 4), IM_COL32(64, 210, 96, 255));
					bkg->AddRect(ImVec2(bx - 2, by - 2), ImVec2(bx - 2 + bw, by - 2 + bh), IM_COL32(80, 230, 110, 255), 0.0f, 0, 2.0f);
					char badge[16];
					snprintf(badge, sizeof badge, "x%u", ent->train_count);
					ImVec2 bsz = ImGui::CalcTextSize(badge);
					float qx = bx - 2 + bw - bsz.x - 4 * scale;
					float qy = by;
					bkg->AddRectFilled(ImVec2(qx - 2, qy - 1), ImVec2(qx + bsz.x + 2, qy + bsz.y + 1), IM_COL32(0, 0, 0, 210));
					bkg->AddText(ImVec2(qx, qy), IM_COL32(130, 255, 145, 255), badge);
				}
				hud_buttons.push_back({trained.name, bx - 2, by - 2, bw, bh, true, false});
				if (mouse_over(bx - 2, by - 2, bw, bh))
					help_line = help;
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
				bool disabled = why[0] != 0;

				float bx, by;
				next_slot(bx, by);
				const gfx::ImageRef &img_tech = a.at(s_techs.try_at(ent->playerid, tech.icon));
				float bw = img_tech.bnds.w * scale + 4, bh = img_tech.bnds.h * scale + 4;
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
					else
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

			// Dedicated active research / training queue strip so progress and queue count are unmistakable.
			if (ent->research_id || ent->train_count) {
				float strip_x = slot > 5 ? x0 + 5 * 52 * scale + 12 * scale : x0;
				float strip_y = slot > 5 ? y0 + 2 * scale : y0 + 62 * scale;
				if (ent->research_id) {
					const TechInfo *tech = tech_info(ent->research_id);
					const gfx::ImageRef &it = a.at(s_techs.try_at(ent->playerid, tech ? tech->icon : 0));
					float isz = 40 * scale;
					ImU32 rcol = is_age_research ? IM_COL32(232, 170, 32, 255) : IM_COL32(60, 160, 232, 255);
					bkg->AddRectFilled(ImVec2(strip_x - 2, strip_y - 2), ImVec2(strip_x + isz + 2, strip_y + isz + 2), IM_COL32(0, 0, 0, 210));
					bkg->AddImage(e->tex1, ImVec2(strip_x, strip_y), ImVec2(strip_x + isz, strip_y + isz), ImVec2(it.s0, it.t0), ImVec2(it.s1, it.t1));
					bkg->AddRect(ImVec2(strip_x - 2, strip_y - 2), ImVec2(strip_x + isz + 2, strip_y + isz + 2), rcol, 0.0f, 0, 2.0f);
					const char *prefix = is_age_research ? "Advancing to" : "Researching";
					char title[96];
					snprintf(title, sizeof title, "%s %s", prefix, tech ? tech->name : "Research");
					ImVec2 tsz = ImGui::CalcTextSize(title);
					float tx = strip_x + isz + 10 * scale, ty = strip_y + 1 * scale;
					bkg->AddRectFilled(ImVec2(tx - 4, ty - 1), ImVec2(tx + tsz.x + 4, ty + tsz.y + 1), IM_COL32(18, 12, 6, 200));
					bkg->AddText(ImVec2(tx, ty), IM_COL32_WHITE, title);
					char pbuf[48];
					snprintf(pbuf, sizeof pbuf, "%u%% - %us left", (unsigned)(active_pct * 100.0f), active_secs);
					draw_work_bar(tx, strip_y + 20 * scale, 220 * scale, 18 * scale, active_pct, rcol, pbuf);
				} else if (ent->train_count) {
					const EntityInfo &trained = entity_info.at((unsigned)ent->train_type);
					const gfx::ImageRef &iu = a.at(s_units.try_at(ent->playerid, trained.icon));
					float isz = 34 * scale;
					float gap = 5 * scale;
					char hdr[64];
					snprintf(hdr, sizeof hdr, "Queue: %s (%u/5) - %us", trained.name.c_str(), ent->train_count, active_secs);
					ImVec2 hsz = ImGui::CalcTextSize(hdr);
					float hx = strip_x, hy = strip_y - 2 * scale;
					bkg->AddRectFilled(ImVec2(hx - 2, hy - 1), ImVec2(hx + hsz.x + 3, hy + hsz.y + 1), IM_COL32(18, 12, 6, 185));
					bkg->AddText(ImVec2(hx, hy), IM_COL32_WHITE, hdr);
					float qy = strip_y + 14 * scale;
					unsigned show_n = std::min(ent->train_count, 5u);
					for (unsigned qi = 0; qi < show_n; ++qi) {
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
							char nbuf[8];
							snprintf(nbuf, sizeof nbuf, "%u", qi + 1);
							bkg->AddText(ImVec2(qx + 3 * scale, qy + 1 * scale), IM_COL32_WHITE, nbuf);
						}
						if (qhov) {
							bkg->AddRectFilled(ImVec2(qx, qy), ImVec2(qx + isz, qy + isz), IM_COL32(120, 12, 12, 120));
							bkg->AddLine(ImVec2(qx + 4 * scale, qy + 4 * scale), ImVec2(qx + isz - 4 * scale, qy + isz - 4 * scale), IM_COL32(255, 64, 64, 255), 3.0f);
							bkg->AddLine(ImVec2(qx + isz - 4 * scale, qy + 4 * scale), ImVec2(qx + 4 * scale, qy + isz - 4 * scale), IM_COL32(255, 64, 64, 255), 3.0f);
							help_line = "Click to cancel " + trained.name + " (refunds cost)";
							if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
								play_sfx(SfxId::hud_click);
								e->client->entity_cancel_train(ent->ref);
							}
						}
					}
				}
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
			if (frame_btn(col, "build 1", x0 - 2, y0 - 2, img_build.bnds.w * scale + 4, img_build.bnds.h * scale + 4, 1)) {
				play_sfx(SfxId::hud_click);
				build_menu = 0; // TODO open build menu
			}

			bkg->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + img_build.bnds.w * scale, y0 + img_build.bnds.h * scale), IM_COL32(18, 16, 12, 255));
			image(img_build, x0, y0, scale);
		} else {
			state = HudState::buildmenu;
			const PlayerView &pv = e->gv.players.at(ent->playerid);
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
				const gfx::ImageRef &icon = a.at(s_bld.at(p, building_icon(rule.building, pv.age)));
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
	}
}

}

}
