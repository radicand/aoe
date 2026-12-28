#include "../world/game/game_settings.hpp"

namespace aoe {

ScenarioSettings::ScenarioSettings()
	: players(), owners()
	, fixed_start(true), explored(false), all_technologies(false), cheating(true)
	, square(true), wrap(false), restricted(true), reorder(false), width(120), height(120)
	, popcap(100)
	, age(1), seed(1), villagers(3), difficulty(1), type(TerrainType::normal)
	, res(200, 200, 0, 150)
{
	players.emplace_back("Gaia", 0, 0, Resources());
	players[0].slot_kind = SlotKind::cpu;
	players[0].type = PlayerType::cpu;
}

void ScenarioSettings::remove(IdPoolRef ref) {
	owners.erase(ref);
}

}
