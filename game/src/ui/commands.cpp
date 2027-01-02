#include "../ui.hpp"

#include "../engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

/*
 * Buttons, hotkeys and signs for orders that are given to groups: formations, attack-move and hiding in towers.
 * This only sends a GroupOrder, see world/orders.cpp for what units do with it.
 */

namespace aoe {

namespace ui {

// Holding A moves the camera, a short tap starts attack-move.
static constexpr double attack_tap_time = 0.25;

static bool mouse_over(float x, float y, float w, float h) {
	ImGuiIO &io = ImGui::GetIO();
	return io.MousePos.x >= x && io.MousePos.x < x + w && io.MousePos.y >= y && io.MousePos.y < y + h;
}

static const char *resource_name(const Entity &ent) {
	switch (ent.type) {
	case EntityType::worker_gold: return "gold";
	case EntityType::worker_stone: return "stone";
	case EntityType::worker_berries: return "berries or farms";
	case EntityType::worker_fish: return "fish";
	case EntityType::worker_hunt: return "animals";
	default: return "trees";
	}
}

std::vector<IdPoolRef> UICache::selected_units(bool (*filter)(EntityType)) {
	std::vector<IdPoolRef> refs;
	for (IdPoolRef ref : selected) {
		const Entity *ent = e->gv.try_get(ref);
		if (ent && ent->is_alive() && ent->playerid == player_index() && is_unit(ent->type) && (!filter || filter(ent->type)))
			refs.emplace_back(ref);
	}
	return refs;
}

static bool worker_filter(EntityType t) { return is_worker(t); }
static bool combat_filter(EntityType t) { return is_combat_unit(t); }

FormationMode UICache::formation() {
	const std::vector<IdPoolRef> refs = selected_units();
	for (IdPoolRef ref : refs)
		if (auto it = unit_formation.find(ref); it != unit_formation.end())
			return it->second;
	// villagers have no use for a battle line
	return selected_units(combat_filter).empty() ? FormationMode::clump : FormationMode::line;
}

AttackPriority UICache::priority() {
	for (IdPoolRef ref : selected_units())
		if (auto it = unit_priority.find(ref); it != unit_priority.end())
			return it->second;
	return AttackPriority::units_first;
}

void UICache::set_formation(FormationMode mode) {
	for (IdPoolRef ref : selected_units())
		unit_formation[ref] = mode;
	show_notice(std::string("Formation: ") + formation_name(mode) + " (from the next move on).");
}

void UICache::set_priority(AttackPriority p) {
	for (IdPoolRef ref : selected_units())
		unit_priority[ref] = p;
	show_notice(p == AttackPriority::any ? std::string("Attack-move: closest enemy first.") : std::string("Attack-move: ") + (p == AttackPriority::units_first ? "enemy units" : "enemy buildings") + " first.");
}

void UICache::clear_commands() {
	unit_formation.clear();
	unit_priority.clear();
	attack_arming = false;
	seek_failed_seen.clear();
	sheltering_seen = false;
}

void UICache::play_move_sfx(EntityType type) {
	if (is_worker(type)) play_sfx(SfxId::villager_move);
	else if (is_boat(type)) play_sfx(SfxId::ship_move);
	else if (type == EntityType::priest) play_sfx(SfxId::priest_move);
	else if (type == EntityType::war_elephant || type == EntityType::armored_elephant || type == EntityType::elephant_archer) play_sfx(SfxId::elephant_move);
	else if (type >= EntityType::ballista && type <= EntityType::heavy_catapult) play_sfx(SfxId::siege_move);
	else if (type == EntityType::chariot_archer || type == EntityType::horse_archer || type == EntityType::heavy_horse_archer || (type >= EntityType::scout && type <= EntityType::scythe_chariot)) play_sfx(SfxId::cavalry_move);
	else if (type >= EntityType::slinger && type <= EntityType::composite_bowman) play_sfx(SfxId::archer_move);
	else play_sfx(SfxId::military_move);
}

bool UICache::order_move(unsigned tx, unsigned ty, bool attack) {
	GroupOrder o;
	o.refs = selected_units();
	if (o.refs.empty() || !e->client)
		return false;
	if (o.refs.size() > GroupOrder::max_refs)
		o.refs.resize(GroupOrder::max_refs);

	const Entity *first = e->gv.try_get(o.refs.front());
	if (first)
		play_move_sfx(first->type);

	if (o.refs.size() == 1 && !attack) {
		e->client->entity_move(o.refs.front(), (float)tx, (float)ty);
		return true;
	}
	o.type = attack ? GroupOrderType::attack_move : GroupOrderType::move;
	o.player = player_index();
	o.formation = formation();
	o.priority = priority();
	o.flags = match_speed ? GroupOrder::match_speed_flag : 0;
	o.x = tx;
	o.y = ty;
	e->client->send_group_order(o);
	return true;
}

void UICache::arm_attack_move() {
	if (selected_units(combat_filter).empty())
		return;
	attack_arming = true;
	placing = -1;
	build_menu = -1;
	play_sfx(SfxId::hud_click);
}

bool UICache::cancel_attack_move() {
	const bool was = attack_arming;
	attack_arming = false;
	return was;
}

/** Left click after attack-move has been chosen. */
void UICache::attack_move_click() {
	ImGuiIO &io = ImGui::GetIO();
	attack_arming = false;

	std::vector<IdPoolRef> hits;
	collect(hits, io.MousePos.x, io.MousePos.y);
	for (IdPoolRef ref : hits) {
		const Entity *target = e->gv.try_get(ref);
		if (!target || !target->is_alive() || target->playerid == Player::gaia || target->playerid >= e->gv.players.size() || player_index() >= e->gv.players.size())
			continue;
		if (target->playerid == player_index() || e->gv.players[target->playerid].init.team == e->gv.players[player_index()].init.team)
			continue;
		// clicked on an enemy: that one it is
		for (IdPoolRef unit : selected_units())
			e->client->entity_infer(unit, ref);
		target_flashes.push_back({ ref, target->x, target->y, ImGui::GetTime(), 0.65, true });
		if (const Entity *first = e->gv.try_get(selected.front()))
			play_move_sfx(first->type);
		return;
	}

	int tx = 0, ty = 0;
	if (!pick_tile(io.MousePos.x, io.MousePos.y, tx, ty)) {
		play_sfx(SfxId::invalid_select);
		return;
	}
	if (order_move((unsigned)tx, (unsigned)ty, true))
		target_flashes.push_back({ invalid_ref, tx + 0.5f, ty + 0.5f, ImGui::GetTime(), 0.65, true });
}

/** Selected villagers, or everybody if nothing is selected. */
void UICache::order_shelter(bool everybody) {
	GroupOrder o;
	o.type = GroupOrderType::shelter;
	o.player = player_index();
	if (!everybody)
		o.refs = selected_units(worker_filter);
	if (!everybody && o.refs.empty())
		return;

	unsigned towers = 0, room = 0, villagers = (unsigned)o.refs.size();
	for (const Entity &ent : e->gv.entities) {
		if (!ent.is_alive() || ent.playerid != player_index())
			continue;
		if (everybody && is_worker(ent.type))
			++villagers;
		if (is_tower(ent.type) && ent.built) {
			++towers;
			room += garrison_capacity - std::min<unsigned>(garrison_capacity, ent.garrison);
		}
	}
	if (!towers || !room || !villagers) {
		show_notice(!towers ? "You need a tower to hide in." : !room ? "All towers are full." : "There are no villagers outside.");
		play_sfx(SfxId::invalid_select);
		return;
	}
	if (!e->client)
		return;
	e->client->send_group_order(o);
	sheltering_seen = true; // no need to tell the player what they just did
	char buf[128];
	if (villagers > room)
		snprintf(buf, sizeof buf, "Only %u of %u villagers fit in. Press R to let them out.", room, villagers);
	else
		snprintf(buf, sizeof buf, "Villagers are taking shelter. Press R to let them out.");
	show_notice(buf);
	play_sfx(SfxId::villager_move);
}

/** Selected towers, or all of them if none is selected. */
void UICache::order_ungarrison(bool everybody) {
	GroupOrder o;
	o.type = GroupOrderType::ungarrison;
	o.player = player_index();
	if (!everybody)
		for (IdPoolRef ref : selected)
			if (const Entity *ent = e->gv.try_get(ref); ent && ent->is_alive() && is_tower(ent->type) && ent->playerid == player_index())
				o.refs.emplace_back(ref);
	if (!e->client)
		return;
	e->client->send_group_order(o);
	show_notice("Villagers are going back to work.");
	play_sfx(SfxId::villager_random);
}

void UICache::send_settings(bool smart_seek, bool auto_shelter) {
	if (!e->client)
		return;
	GroupOrder o;
	o.type = GroupOrderType::settings;
	o.player = player_index();
	o.flags = (smart_seek ? GroupOrder::seek_flag : 0) | (auto_shelter ? GroupOrder::shelter_flag : 0);
	e->client->send_group_order(o);
}

bool UICache::try_unit_hotkey(char key, bool repeat) {
	switch (key) {
	case 'a':
		if (!repeat && !selected_units(combat_filter).empty())
			attack_key_time = ImGui::GetTime();
		return false; // the camera needs it too
	case 'f':
		if (selected_units().empty())
			return false;
		if (!repeat)
			set_formation((FormationMode)(((unsigned)formation() + 1) % (unsigned)FormationMode::max));
		return true;
	case 'q':
		if (selected_units(combat_filter).empty())
			return false;
		if (!repeat)
			set_priority((AttackPriority)(((unsigned)priority() + 1) % (unsigned)AttackPriority::max));
		return true;
	case 'g': {
		const bool workers = !selected_units(worker_filter).empty();
		if (!workers && !selected.empty())
			return false;
		if (!repeat)
			order_shelter(!workers);
		return true;
	}
	case 'r':
		if (!repeat)
			order_ungarrison(false);
		return true;
	}
	return false;
}

void UICache::unit_hotkey_up(char key) {
	if (key != 'a' || attack_key_time < 0)
		return;
	if (ImGui::GetTime() - attack_key_time <= attack_tap_time)
		arm_attack_move();
	attack_key_time = -1;
}

bool UICache::attack_key_pending() const {
	return attack_key_time >= 0 && ImGui::GetTime() - attack_key_time <= attack_tap_time;
}

bool UICache::command_button(const char *name, const char *label, float x, float y, float w, float h, bool active, const char *help) {
	const BackgroundColors col = e->assets->bkg_cols.at(io::DrsId::bkg_editor_menu);
	const bool hov = mouse_over(x, y, w, h);
	bkg->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), active ? IM_COL32(96, 74, 30, 235) : hov ? IM_COL32(62, 48, 26, 225) : IM_COL32(26, 20, 12, 205));
	const bool clicked = frame_btn(col, label, x, y, w, h, 1, true);
	if (active)
		bkg->AddRect(ImVec2(x, y), ImVec2(x + w, y + h), IM_COL32(248, 206, 72, 255), 0.0f, 0, 2.0f);
	hud_buttons.push_back({ name, x, y, w, h, true, false });
	if (hov)
		help_line = help;
	if (clicked)
		play_sfx(SfxId::hud_click);
	return clicked;
}

/** Commands for selected units, in columns from \a x0 to the right. */
void UICache::show_unit_commands(float x0, float y0) {
	const size_t count = selected_units().size();
	const bool workers = !selected_units(worker_filter).empty(), soldiers = !selected_units(combat_filter).empty();
	if (!count || player_index() >= e->gv.players.size())
		return;

	const PlayerView &pv = e->gv.players[player_index()];
	const float w = 116 * scale, h = 30 * scale, dx = 120 * scale, dy = 34 * scale;
	float x = x0;

	if (workers) {
		if (command_button("Seek Shelter", "Seek Shelter", x, y0, w, h, false, "[G] Hide the selected villagers in the nearest towers, 10 in each. You can also right-click a tower"))
			order_shelter(false);
		if (command_button("Smart Seek", pv.smart_seek ? "Smart Seek: On" : "Smart Seek: Off", x, y0 + dy, w, h, pv.smart_seek, "Villagers look for more of the same resource when theirs runs out"))
			send_settings(!pv.smart_seek, pv.auto_shelter);
		if (command_button("Auto Shelter", pv.auto_shelter ? "Auto Shelter: On" : "Auto Shelter: Off", x, y0 + 2 * dy, w, h, pv.auto_shelter, "Villagers run to a tower when they are attacked or enemy soldiers come close"))
			send_settings(pv.smart_seek, !pv.auto_shelter);
		x += dx;
	}
	if (soldiers) {
		const AttackPriority p = priority();
		char lbl[48];
		snprintf(lbl, sizeof lbl, "First: %s", priority_name(p));
		if (command_button("Attack Move", "Attack-Move", x, y0, w, h, attack_arming, "[A] Go somewhere and fight everything on the way. Tap A, then left-click the destination"))
			arm_attack_move();
		if (command_button("Target Priority", lbl, x, y0 + dy, w, h, false, "[Q] What to fight first during attack-move: units, buildings or any, whichever is closest"))
			set_priority((AttackPriority)(((unsigned)p + 1) % (unsigned)AttackPriority::max));
		if (command_button("Match Speed", match_speed ? "Same Speed: On" : "Same Speed: Off", x, y0 + 2 * dy, w, h, match_speed, "In a line, everybody walks as fast as the slowest unit"))
			match_speed = !match_speed;
		x += dx;
	}
	if (count > 1) {
		static const char *helps[] = {
			"[F] Line: wide rows that face where they are going",
			"[F] Staggered: lots of space between units, good against catapults",
			"[F] Clump: stay close together",
		};
		const FormationMode cur = formation();
		for (unsigned i = 0; i < (unsigned)FormationMode::max; ++i) {
			const char *name = formation_name((FormationMode)i);
			if (command_button(name, name, x, y0 + i * dy, w, h, cur == (FormationMode)i, helps[i]))
				set_formation((FormationMode)i);
		}
	}
}

/** Commands for a selected tower. */
void UICache::show_tower_commands(const Entity &tower, float x0, float y0) {
	char buf[48];
	snprintf(buf, sizeof buf, "Villagers inside: %u / %u", tower.garrison, garrison_capacity);
	const ImVec2 sz = ImGui::CalcTextSize(buf);
	bkg->AddRectFilled(ImVec2(x0 - 4, y0 - 2), ImVec2(x0 + sz.x + 4, y0 + sz.y + 2), IM_COL32(18, 12, 6, 200));
	bkg->AddText(ImVec2(x0, y0), IM_COL32_WHITE, buf);
	if (tower.garrison && command_button("Return to Work", "Return to Work", x0, y0 + sz.y + 8 * scale, 130 * scale, 30 * scale, false, "[R] Let the villagers out, so they can continue what they were doing"))
		order_ungarrison(false);
}

/** Town bell in the corner of the screen, below the other badges. Returns where the next one goes. */
float UICache::show_town_bell(float y) {
	unsigned towers = 0, inside = 0;
	for (const Entity &ent : e->gv.entities) {
		if (!ent.is_alive() || ent.playerid != player_index() || !is_tower(ent.type) || !ent.built)
			continue;
		++towers;
		inside += ent.garrison;
	}
	if (!towers)
		return y;

	for (int i = 0; i < 2; ++i) {
		if (i && !inside)
			break;
		char lbl[48];
		if (i)
			snprintf(lbl, sizeof lbl, "Return to Work: %u", inside);
		else
			snprintf(lbl, sizeof lbl, "Town Bell");
		const ImVec2 sz = ImGui::CalcTextSize(lbl);
		const float px = 10.0f * scale, py = 5.0f * scale, w = sz.x + 2 * px, h = sz.y + 2 * py;
		const float x = vp->WorkPos.x + vp->WorkSize.x - w - 12.0f * scale;
		const bool hov = mouse_over(x, y, w, h);
		bkg->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), hov ? IM_COL32(58, 42, 18, 225) : IM_COL32(22, 18, 12, 195), 4.0f);
		bkg->AddRect(ImVec2(x, y), ImVec2(x + w, y + h), hov ? IM_COL32(255, 212, 92, 245) : IM_COL32(215, 178, 86, 200), 4.0f, 0, 1.5f);
		bkg->AddText(ImVec2(x + px, y + py), IM_COL32(255, 228, 130, 255), lbl);
		hud_overlay_rects.push_back({ (int)x, (int)y, (int)w, (int)h });
		hud_buttons.push_back({ i ? "All to Work" : "Town Bell", x, y, w, h, true, false });
		if (hov) {
			help_line = i ? "Let the villagers out of all towers (R)" : "Hide all villagers in towers (G if nothing is selected)";
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
				select_started = multi_select = false;
				if (i)
					order_ungarrison(true);
				else
					order_shelter(true);
			}
		}
		y += h + 6.0f * scale;
	}
	return y;
}

/** Small signs above villagers and towers on the map. Also tells the player about villagers in trouble. */
void UICache::show_unit_signs() {
	if (!bkg || e->menu_state == MenuState::editor_scenario)
		return;
	const ImVec2 disp = ImGui::GetIO().DisplaySize;
	const std::set<IdPoolRef> sel(selected.begin(), selected.end());
	std::set<IdPoolRef> failed;
	const Entity *news = nullptr;
	bool sheltering = false;

	for (const Entity &ent : e->gv.entities) {
		if (!ent.is_alive() || ent.playerid != player_index())
			continue;

		if (is_tower(ent.type) && ent.built && (ent.garrison || sel.count(ent.ref))) {
			char buf[16];
			snprintf(buf, sizeof buf, "%u / %u", ent.garrison, garrison_capacity);
			const ImVec2 sz = ImGui::CalcTextSize(buf), pos = building_pos(ent.type, ent.x, ent.y);
			const float span = std::max(1.0f, (float)entity_info.at((unsigned)ent.type).size);
			const ImVec2 p(std::floor(pos.x - sz.x * 0.5f), std::floor(pos.y - (span * 14.0f + 96.0f)));
			bkg->AddRectFilled(ImVec2(p.x - 6, p.y - 2), ImVec2(p.x + sz.x + 6, p.y + sz.y + 2), IM_COL32(22, 18, 12, 220), 3.0f);
			bkg->AddRect(ImVec2(p.x - 6, p.y - 2), ImVec2(p.x + sz.x + 6, p.y + sz.y + 2), IM_COL32(215, 178, 86, 230), 3.0f);
			bkg->AddText(p, ent.garrison >= garrison_capacity ? IM_COL32(255, 150, 120, 255) : IM_COL32(255, 232, 160, 255), buf);
			continue;
		}
		if (!is_worker(ent.type))
			continue;

		if (ent.flags & flag_seek_failed) {
			failed.emplace(ent.ref);
			if (!seek_failed_seen.count(ent.ref))
				news = &ent;
		}
		sheltering |= (ent.flags & flag_sheltering) != 0;
		if (!(ent.flags & (flag_seeking | flag_sheltering)))
			continue;

		ImVec2 p = unit_pos(ent);
		p.y -= 44.0f;
		if (p.x < 0 || p.y < 0 || p.x > disp.x || p.y > disp.y)
			continue;
		if (ent.flags & flag_sheltering) {
			// house
			const ImU32 col = IM_COL32(255, 120, 90, 240);
			bkg->AddCircleFilled(p, 9.0f, IM_COL32(18, 12, 6, 190));
			bkg->AddTriangleFilled(ImVec2(p.x - 6, p.y), ImVec2(p.x, p.y - 6), ImVec2(p.x + 6, p.y), col);
			bkg->AddRectFilled(ImVec2(p.x - 4, p.y), ImVec2(p.x + 4, p.y + 5), col);
		} else {
			// magnifying glass
			const ImU32 col = IM_COL32(255, 226, 120, 230);
			bkg->AddCircleFilled(p, 9.0f, IM_COL32(18, 12, 6, 170));
			bkg->AddCircle(ImVec2(p.x - 1, p.y - 1), 3.5f, col, 0, 1.6f);
			bkg->AddLine(ImVec2(p.x + 1.5f, p.y + 1.5f), ImVec2(p.x + 5, p.y + 5), col, 2.0f);
		}
	}

	if (news)
		show_notice(std::string("No more ") + resource_name(*news) + " nearby. A villager is waiting for orders.");
	seek_failed_seen = std::move(failed);

	if (sheltering && !sheltering_seen)
		show_notice("Enemies! Villagers run to a tower. Press R to let them out.");
	if (sheltering)
		sheltering_time = ImGui::GetTime();
	if (sheltering || ImGui::GetTime() - sheltering_time > 3.0)
		sheltering_seen = sheltering;
}

}

}
