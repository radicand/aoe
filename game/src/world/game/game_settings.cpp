#include "game_settings.hpp"

#include "../../engine/assets.hpp"

#include <random>

namespace aoe {

bool sp_randomize_teams = true;

PlayerSetting::PlayerSetting()
	: name(), color(0), civ(0), team(0), res(), active(true), type(PlayerType::human), slot_kind(SlotKind::open) {}

PlayerSetting::PlayerSetting(const std::string &name, int civ, unsigned team, Resources res)
	: name(name), color(0), civ(civ), team(team), res(res)
	, active(true), type(PlayerType::human), slot_kind(SlotKind::open) {}

void sp_game_settings_randomize() {
	unsigned civs = old_lang.civ_names.size();

	if (civs < 1 || sp_player_count <= first_player_idx)
		return;

	std::random_device rd;
	std::mt19937 gen(rd());

	std::uniform_int_distribution<> rngCiv(0, civs - 1);
	std::uniform_int_distribution<> rngTeam(first_team_idx, sp_player_count - first_team_idx);

	for (unsigned i = first_player_idx, j = 1; i < sp_player_count; ++i, ++j) {
		PlayerSetting &ps = sp_players[i];

		ps.civ = rngCiv(gen);

		auto &names = old_lang.civs.at(old_lang.civ_names[ps.civ]);
		if (!names.empty()) {
			std::uniform_int_distribution<> rngName(0, names.size() - 1);
			ps.name = names[rngName(gen)];
		} else {
			ps.name = "Computer";
		}

		ps.team = sp_randomize_teams ? rngTeam(gen) : j;
	}
}

bool sp_death_match = false;
bool sp_setup_ready = false;
unsigned sp_resource_level = 0;
unsigned sp_difficulty = 1;
int sp_age_choice = -1;
bool sp_pin_seed = false;

const char *sp_civ_name(int civ) {
	if (civ >= 0 && (unsigned)civ < old_lang.civ_names.size())
		return old_lang.civ_names[(unsigned)civ].c_str();
	return "Random";
}

static unsigned map_span(unsigned size) {
	static const unsigned sizes[] = {72, 96, 120, 144, 200, 250};
	unsigned best = sizes[0];
	for (unsigned s : sizes)
		if (s <= size)
			best = s;
	return best;
}

const char *sp_map_size_name() {
	switch (map_span(sp_scn.width)) {
	case 72: return "Tiny";
	case 96: return "Small";
	case 120: return "Medium";
	case 144: return "Large";
	case 200: return "Huge";
	case 250: return "Gigantic";
	default: return "Medium";
	}
}

const char *sp_age_name() {
	switch (sp_age_choice) {
	case 2: return "Tool Age";
	case 3: return "Bronze Age";
	case 4: return "Iron Age";
	case 1: return "Stone Age";
	default: return "Default";
	}
}

const char *sp_resource_name() {
	if (sp_death_match)
		return "Death Match";
	switch (sp_resource_level) {
	case 1: return "Medium";
	case 2: return "High";
	default: return "Default";
	}
}

const char *sp_difficulty_name() {
	static const char *names[] = {"Easiest", "Easy", "Moderate", "Hard", "Hardest"};
	return names[sp_difficulty < 5 ? sp_difficulty : 1];
}

void sp_apply_resource_level() {
	if (sp_death_match) {
		sp_scn.res = Resources(20000, 20000, 10000, 5000);
		return;
	}
	switch (sp_resource_level) {
	case 1: sp_scn.res = Resources(500, 500, 0, 250); break;
	case 2: sp_scn.res = Resources(1000, 1000, 0, 750); break;
	default: sp_scn.res = Resources(200, 200, 0, 150); break;
	}
}

void sp_setup_singleplayer(bool reroll_civs) {
	unsigned civs = std::max(1u, (unsigned)old_lang.civ_names.size());
	std::random_device rd;
	std::mt19937 gen(rd());
	std::uniform_int_distribution<> rngCiv(0, (int)civs - 1);

	if (sp_player_ui_count < 2)
		sp_player_ui_count = 4;
	if (sp_player_ui_count > max_legacy_players - 1)
		sp_player_ui_count = max_legacy_players - 1;
	sp_player_count = sp_player_ui_count + 1;

	sp_players[0].name = "Gaia";
	sp_players[0].type = PlayerType::cpu;
	sp_players[0].team = 0;
	sp_players[0].active = true;

	for (unsigned i = first_player_idx, slot = 0; i < max_legacy_players; ++i, ++slot) {
		PlayerSetting &ps = sp_players[i];
		bool used = i < sp_player_count;
		ps.active = used;
		ps.color = slot;
		ps.team = 0;
		ps.type = slot == 0 ? PlayerType::human : PlayerType::cpu;
		ps.name = slot == 0 ? "You" : "Computer";
		if (reroll_civs || ps.civ < 0 || (unsigned)ps.civ >= civs)
			ps.civ = rngCiv(gen);
	}
	sp_setup_ready = true;
}

void sp_prepare_start() {
	if (!sp_setup_ready || sp_players[first_player_idx].name.empty())
		sp_setup_singleplayer(!sp_setup_ready);

	sp_player_count = sp_player_ui_count + 1;
	sp_scn.age = sp_age_choice < 0 ? 1 : sp_age_choice;
	sp_scn.difficulty = sp_difficulty < 5 ? sp_difficulty : 1;
	sp_apply_resource_level();

	std::random_device rd;
	std::mt19937 gen(rd());
	if (!sp_pin_seed)
		sp_scn.seed = std::max(1u, rd());

	for (unsigned i = first_player_idx; i < sp_player_count; ++i) {
		PlayerSetting &ps = sp_players[i];
		ps.active = true;
		ps.type = i == first_player_idx ? PlayerType::human : PlayerType::cpu;
		if (i != first_player_idx && (ps.name.empty() || ps.name == "Computer")) {
			if (ps.civ >= 0 && (unsigned)ps.civ < old_lang.civ_names.size()) {
				auto &names = old_lang.civs.at(old_lang.civ_names[(unsigned)ps.civ]);
				if (!names.empty()) {
					std::uniform_int_distribution<> rngName(0, (int)names.size() - 1);
					ps.name = names[(unsigned)rngName(gen)];
				}
			}
			if (ps.name.empty() || ps.name == "Computer")
				ps.name = "Computer";
		}
		if (ps.name.empty())
			ps.name = "You";
	}
}

}
