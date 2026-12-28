#pragma once

#include <array>
#include <string>
#include <vector>
#include <map>

#include <idpool.hpp>

#include "../resources.hpp"
#include "../terrain.hpp"

namespace aoe {

static constexpr unsigned max_players = UINT8_MAX + 1u;

static constexpr unsigned first_player_idx = 1, first_team_idx = 1;

static constexpr unsigned max_legacy_players = 8 + first_player_idx; // gaia

static constexpr unsigned min_popcap = 5, max_popcap = 500;

enum class PlayerType {
	human,
	cpu,
};

enum class SlotKind : uint8_t {
	open = 0,
	cpu = 1,
	closed = 2,
};

class PlayerSetting final {
public:
	std::string name;
	unsigned color; // player
	int civ;
	unsigned team;
	Resources res;
	bool active;
	PlayerType type;
	SlotKind slot_kind;

	PlayerSetting();
	PlayerSetting(const std::string &name, int civ, unsigned team, Resources res);
	PlayerSetting(const PlayerSetting&) = default;
};

class ScenarioSettings final {
public:
	std::vector<PlayerSetting> players; // TODO change to array
	std::map<IdPoolRef, unsigned> owners; // refs to player setting
	bool fixed_start;
	bool explored;
	bool all_technologies;
	bool cheating;
	bool square;
	bool wrap;
	bool restricted; // allow other players to also change settings
	bool reorder; // allow to move players up and down in the list
	unsigned width, height;
	unsigned popcap;
	int age;
	unsigned seed;
	unsigned villagers;
	unsigned difficulty;
	TerrainType type;

	Resources res;

	static constexpr unsigned min_villagers = 1, max_villagers = 20;

	ScenarioSettings();

	void remove(IdPoolRef);
};

// TODO merge this into ScenarioSettings: sp_settings
extern unsigned sp_player_count, sp_player_ui_count;
extern std::array<PlayerSetting, max_legacy_players> sp_players;
extern bool sp_randomize_teams;

void sp_game_settings_randomize();
void sp_setup_singleplayer(bool reroll_civs);
void sp_prepare_start();
void sp_apply_resource_level();
const char *sp_civ_name(int civ);
const char *sp_map_size_name();
const char *sp_age_name();
const char *sp_resource_name();
const char *sp_difficulty_name();

extern ScenarioSettings sp_scn;
extern bool sp_death_match;
extern bool sp_setup_ready;
extern unsigned sp_resource_level;
extern unsigned sp_difficulty;
extern int sp_age_choice; // -1 default, otherwise 1-4
extern bool sp_pin_seed;

}
