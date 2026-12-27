#include "entity_info.hpp"

#include <stdexcept>

namespace aoe {

using namespace io;

static DrsId sid(int id) { return (DrsId)id; }

#define UNIT(type, alive, moving, atk_f, die_f, stand, move, atk, die) \
	{EntityType::type, alive, die_f, (die_f) ? (die_f) - 1 : 0, 1, atk_f, (atk_f) ? (atk_f) - 1 : 0, moving, moving, \
	 sid(die), sid(die), sid(atk), sid(move), sid(move), sid(stand)}
#define SHIP(type, stand) \
	{EntityType::type, 1, 1, 0, 1, 1, 0, 1, 1, \
	 sid(stand), sid(stand), sid(stand), sid(stand), sid(stand), sid(stand)}

const std::vector<EntityImgInfo> entity_img_info {
	{EntityType::bird1, 12, 12, 0, 12, 12, 0, 12, 12, DrsId::gif_bird1, DrsId::gif_bird1, DrsId::gif_bird1, DrsId::gif_bird1, DrsId::gif_bird1, DrsId::gif_bird1},
	{EntityType::villager, 6, 10, 10-1, 6, 15, 15-1, 15, 15, DrsId::gif_villager_die1, DrsId::gif_villager_decay, DrsId::gif_villager_attack, DrsId::gif_villager_move, DrsId::gif_villager_move, DrsId::gif_villager_stand},
	{EntityType::worker_wood1, 6, 10, 10-1, 6, 11, 11-1, 15, 15, DrsId::gif_worker_wood_die, DrsId::gif_worker_wood_decay, DrsId::gif_worker_wood_attack1, DrsId::gif_worker_wood_move, DrsId::gif_worker_wood_move, DrsId::gif_worker_wood_stand},
	{EntityType::worker_wood2, 6, 10, 10-1, 6, 11, 11-1, 15, 15, DrsId::gif_worker_wood_die, DrsId::gif_worker_wood_decay, DrsId::gif_worker_wood_attack2, DrsId::gif_worker_wood_move, DrsId::gif_worker_wood_move, DrsId::gif_worker_wood_stand},
	{EntityType::worker_gold, 6, 10, 10-1, 6, 11, 11-1, 15, 15, DrsId::gif_worker_miner_die, DrsId::gif_worker_miner_decay, DrsId::gif_worker_miner_attack, DrsId::gif_worker_miner_move, DrsId::gif_worker_miner_move, DrsId::gif_worker_miner_stand},
	{EntityType::worker_stone, 6, 10, 10-1, 6, 11, 11-1, 15, 15, DrsId::gif_worker_miner_die, DrsId::gif_worker_miner_decay, DrsId::gif_worker_miner_attack, DrsId::gif_worker_miner_move, DrsId::gif_worker_miner_move, DrsId::gif_worker_miner_stand},
	{EntityType::worker_berries, 6, 10, 10-1, 6, 27, 19, 15, 15, DrsId::gif_villager_die1, DrsId::gif_villager_decay, DrsId::gif_worker_berries_attack, DrsId::gif_villager_move, DrsId::gif_villager_move, DrsId::gif_villager_stand},
	{EntityType::worker_fish, 6, 10, 10-1, 6, 16, 10, 15, 15, DrsId::gif_worker_fish_die, DrsId::gif_worker_fish_decay, DrsId::gif_worker_fish_attack, DrsId::gif_worker_fish_move, DrsId::gif_worker_fish_move, DrsId::gif_worker_fish_stand},
	{EntityType::melee1, 6, 10, 10-1, 6, 15, 15-1, 15, 15, DrsId::gif_melee1_die, DrsId::gif_melee1_decay, DrsId::gif_melee1_attack, DrsId::gif_melee1_move, DrsId::gif_melee1_move, DrsId::gif_melee1_stand},
	UNIT(axeman, 8, 15, 15, 10, 415, 654, 205, 311),
	UNIT(short_swordsman, 8, 10, 15, 10, 416, 655, 206, 312),
	UNIT(broad_swordsman, 4, 10, 15, 10, 437, 678, 220, 334),
	UNIT(long_swordsman, 8, 10, 15, 10, 436, 677, 219, 333),
	UNIT(legion, 8, 10, 15, 10, 436, 677, 219, 333),
	UNIT(slinger, 10, 15, 15, 15, 783, 796, 766, 773),
	UNIT(bowman, 5, 10, 10, 10, 413, 652, 203, 308),
	UNIT(improved_bowman, 5, 10, 10, 10, 414, 653, 204, 309),
	UNIT(composite_bowman, 5, 10, 10, 10, 439, 681, 223, 337),
	UNIT(chariot_archer, 13, 10, 13, 14, 412, 650, 202, 310),
	UNIT(horse_archer, 8, 10, 10, 13, 422, 661, 209, 318),
	UNIT(heavy_horse_archer, 8, 10, 10, 13, 422, 661, 209, 318),
	UNIT(elephant_archer, 10, 8, 10, 15, 427, 666, 214, 323),
	UNIT(scout, 9, 10, 9, 18, 445, 651, 227, 343),
	UNIT(chariot, 13, 10, 14, 15, 426, 665, 213, 322),
	UNIT(cavalry, 13, 10, 13, 13, 424, 663, 211, 320),
	UNIT(heavy_cavalry, 13, 10, 13, 13, 423, 662, 210, 319),
	UNIT(cataphract, 13, 10, 13, 13, 423, 662, 210, 319),
	UNIT(war_elephant, 10, 8, 10, 15, 429, 669, 216, 325),
	UNIT(camel_rider, 12, 17, 12, 15, 777, 790, 761, 769),
	UNIT(scythe_chariot, 13, 10, 15, 20, 781, 794, 764, 771),
	UNIT(armored_elephant, 10, 8, 10, 15, 776, 789, 760, 768),
	UNIT(hoplite, 5, 10, 15, 10, 442, 684, 225, 340),
	UNIT(phalanx, 7, 10, 15, 10, 438, 679, 221, 335),
	UNIT(centurion, 7, 10, 15, 10, 438, 679, 221, 335),
	UNIT(ballista, 1, 4, 25, 4, 417, 656, 207, 313),
	UNIT(helepolis, 1, 4, 25, 4, 417, 656, 207, 313),
	UNIT(stone_thrower, 1, 4, 8, 4, 421, 660, 629, 317),
	UNIT(catapult, 1, 4, 8, 4, 420, 659, 208, 316),
	UNIT(heavy_catapult, 1, 4, 8, 4, 420, 659, 208, 316),
	{EntityType::priest, 10, 10, 10-1, 6, 10, 10-1, 15, 15, DrsId::gif_priest_die, DrsId::gif_priest_decay, DrsId::gif_priest_attack, DrsId::gif_priest_move, DrsId::gif_priest_move, DrsId::gif_priest_stand},
	SHIP(fishing_ship, 473),
	SHIP(trade_ship, 639),
	SHIP(transport_ship, 647),
	SHIP(scout_ship, 692),
	SHIP(war_galley, 691),
	SHIP(trireme, 693),
	SHIP(fire_galley, 791),
};

#undef UNIT
#undef SHIP

const std::vector<EntityInfo> entity_info {
	{EntityType::town_center, 3, 600, 0, 0, (unsigned)BldIcon::towncenter1, "Town Center", Resources(200, 0, 0, 0), 60},
	{EntityType::barracks, 3, 350, 0, 0, (unsigned)BldIcon::barracks1, "Barracks", Resources(125, 0, 0, 0), 30},
	{EntityType::house, 2, 75, 0, 0, (unsigned)BldIcon::house1, "House", Resources(30, 0, 0, 0), 20},
	{EntityType::granary, 3, 350, 0, 0, (unsigned)BldIcon::granary1, "Granary", Resources(120, 0, 0, 0), 30},
	{EntityType::storage_pit, 3, 350, 0, 0, (unsigned)BldIcon::storage1, "Storage Pit", Resources(120, 0, 0, 0), 30},
	{EntityType::dock, 3, 350, 0, 0, (unsigned)BldIcon::dock1, "Dock", Resources(100, 0, 0, 0), 50},
	{EntityType::archery_range, 3, 350, 0, 0, (unsigned)BldIcon::archery1, "Archery Range", Resources(150, 0, 0, 0), 40},
	{EntityType::stable, 3, 350, 0, 0, (unsigned)BldIcon::stable2, "Stable", Resources(150, 0, 0, 0), 40},
	{EntityType::farm, 3, 50, 0, 0, (unsigned)BldIcon::farm, "Farm", Resources(75, 0, 0, 0), 30},
	{EntityType::market, 3, 350, 0, 0, (unsigned)BldIcon::market1, "Market", Resources(150, 0, 0, 0), 40},
	{EntityType::academy, 3, 350, 0, 0, (unsigned)BldIcon::academy, "Academy", Resources(200, 0, 0, 0), 60},
	{EntityType::siege_workshop, 3, 350, 0, 0, (unsigned)BldIcon::siege_workshop, "Siege Workshop", Resources(200, 0, 0, 0), 60},
	{EntityType::temple, 3, 350, 0, 0, (unsigned)BldIcon::temple1, "Temple", Resources(200, 0, 0, 0), 60},
	{EntityType::government_center, 3, 350, 0, 0, (unsigned)BldIcon::government1, "Government Center", Resources(175, 0, 0, 0), 60},
	{EntityType::watch_tower, 2, 100, 3, 3, (unsigned)BldIcon::tower1, "Watch Tower", Resources(0, 0, 0, 150), 80},
	{EntityType::sentry_tower, 2, 150, 4, 4, (unsigned)BldIcon::tower2, "Sentry Tower", Resources(0, 0, 0, 150), 80},
	{EntityType::guard_tower, 2, 200, 6, 6, (unsigned)BldIcon::tower3, "Guard Tower", Resources(0, 0, 0, 150), 80},
	{EntityType::ballista_tower, 2, 200, 20, 20, (unsigned)BldIcon::tower4, "Ballista Tower", Resources(0, 0, 0, 150), 80},
	{EntityType::wall, 1, 200, 0, 0, (unsigned)BldIcon::wall1, "Small Wall", Resources(0, 0, 0, 5), 7},
	{EntityType::stone_wall, 1, 300, 0, 0, (unsigned)BldIcon::wall2, "Medium Wall", Resources(0, 0, 0, 5), 7},
	{EntityType::fortified_wall, 1, 400, 0, 0, (unsigned)BldIcon::wall3, "Fortified Wall", Resources(0, 0, 0, 5), 7},
	{EntityType::wonder, 5, 500, 0, 0, (unsigned)BldIcon::wonder, "Wonder", Resources(1000, 0, 1000, 1000), 8000},
	{EntityType::bird1, 5, 1, 0, 0, (unsigned)UnitIcon::villager, "Bird", Resources(0, 0, 0, 0), 0},
	{EntityType::villager, 5, 25, 3, 1, (unsigned)UnitIcon::villager, "Villager", Resources(0, 50, 0, 0), 20},
	{EntityType::worker_wood1, 5, 25, 3, 1, (unsigned)UnitIcon::villager, "Lumberjack", Resources(0, 50, 0, 0), 0},
	{EntityType::worker_wood2, 5, 25, 1, 1, (unsigned)UnitIcon::villager, "Lumberjack", Resources(0, 50, 0, 0), 0},
	{EntityType::worker_gold, 5, 25, 1, 1, (unsigned)UnitIcon::villager, "Gold Miner", Resources(0, 50, 0, 0), 0},
	{EntityType::worker_stone, 5, 25, 1, 1, (unsigned)UnitIcon::villager, "Stone Miner", Resources(0, 50, 0, 0), 0},
	{EntityType::worker_berries, 5, 25, 1, 1, (unsigned)UnitIcon::villager, "Forager", Resources(0, 50, 0, 0), 0},
	{EntityType::worker_fish, 5, 25, 1, 1, (unsigned)UnitIcon::villager, "Fisherman", Resources(0, 50, 0, 0), 0},
	{EntityType::melee1, 5, 40, 3, 1, (unsigned)UnitIcon::melee1, "Clubman", Resources(0, 50, 0, 0), 26},
	{EntityType::axeman, 5, 50, 5, 1, (unsigned)UnitIcon::melee2, "Axeman", Resources(0, 50, 0, 0), 26},
	{EntityType::short_swordsman, 5, 60, 7, 2, (unsigned)UnitIcon::melee3, "Short Swordsman", Resources(0, 35, 15, 0), 26},
	{EntityType::broad_swordsman, 5, 70, 9, 2, (unsigned)UnitIcon::melee4, "Broad Swordsman", Resources(0, 35, 15, 0), 26},
	{EntityType::long_swordsman, 5, 80, 11, 3, (unsigned)UnitIcon::melee5, "Long Swordsman", Resources(0, 35, 15, 0), 26},
	{EntityType::legion, 5, 160, 13, 3, (unsigned)UnitIcon::melee6, "Legion", Resources(0, 35, 15, 0), 26},
	{EntityType::slinger, 5, 25, 2, 1, (unsigned)UnitIcon::slinger, "Slinger", Resources(0, 40, 0, 10), 24},
	{EntityType::bowman, 5, 35, 3, 1, (unsigned)UnitIcon::archer1, "Bowman", Resources(20, 40, 0, 0), 30},
	{EntityType::improved_bowman, 5, 40, 4, 1, (unsigned)UnitIcon::archer2, "Improved Bowman", Resources(0, 40, 20, 0), 30},
	{EntityType::composite_bowman, 5, 45, 5, 1, (unsigned)UnitIcon::archer3, "Composite Bowman", Resources(0, 40, 20, 0), 30},
	{EntityType::chariot_archer, 5, 70, 4, 1, (unsigned)UnitIcon::archer4, "Chariot Archer", Resources(70, 40, 0, 0), 40},
	{EntityType::horse_archer, 5, 60, 7, 1, (unsigned)UnitIcon::archer5, "Horse Archer", Resources(0, 50, 70, 0), 40},
	{EntityType::heavy_horse_archer, 5, 90, 8, 1, (unsigned)UnitIcon::archer6, "Heavy Horse Archer", Resources(0, 50, 70, 0), 40},
	{EntityType::elephant_archer, 5, 600, 5, 2, (unsigned)UnitIcon::heavy_archer, "Elephant Archer", Resources(0, 180, 60, 0), 50},
	{EntityType::scout, 5, 60, 3, 1, (unsigned)UnitIcon::cavalry1, "Scout", Resources(0, 100, 0, 0), 30},
	{EntityType::chariot, 5, 100, 7, 2, (unsigned)UnitIcon::chariot, "Chariot", Resources(60, 40, 0, 0), 40},
	{EntityType::cavalry, 5, 150, 8, 2, (unsigned)UnitIcon::horse, "Cavalry", Resources(0, 70, 80, 0), 40},
	{EntityType::heavy_cavalry, 5, 150, 10, 2, (unsigned)UnitIcon::cavalry2, "Heavy Cavalry", Resources(0, 70, 80, 0), 40},
	{EntityType::cataphract, 5, 180, 12, 3, (unsigned)UnitIcon::cavalry3, "Cataphract", Resources(0, 70, 80, 0), 40},
	{EntityType::war_elephant, 5, 600, 15, 4, (unsigned)UnitIcon::elephant, "War Elephant", Resources(0, 170, 40, 0), 50},
	{EntityType::camel_rider, 5, 125, 6, 2, (unsigned)UnitIcon::camel_rider, "Camel Rider", Resources(0, 70, 60, 0), 30},
	{EntityType::scythe_chariot, 5, 120, 9, 2, (unsigned)UnitIcon::scythe_chariot, "Scythe Chariot", Resources(60, 40, 0, 0), 40},
	{EntityType::armored_elephant, 5, 600, 18, 5, (unsigned)UnitIcon::armored_elephant, "Armored Elephant", Resources(0, 170, 40, 0), 50},
	{EntityType::hoplite, 5, 120, 17, 2, (unsigned)UnitIcon::heavy_melee1, "Hoplite", Resources(0, 60, 40, 0), 36},
	{EntityType::phalanx, 5, 120, 20, 2, (unsigned)UnitIcon::heavy_melee2, "Phalanx", Resources(0, 60, 40, 0), 36},
	{EntityType::centurion, 5, 160, 30, 3, (unsigned)UnitIcon::heavy_melee3, "Centurion", Resources(0, 60, 40, 0), 36},
	{EntityType::ballista, 5, 55, 40, 40, (unsigned)UnitIcon::siege3, "Ballista", Resources(100, 0, 80, 0), 50},
	{EntityType::helepolis, 5, 55, 40, 40, (unsigned)UnitIcon::siege4, "Helepolis", Resources(100, 0, 80, 0), 50},
	{EntityType::stone_thrower, 5, 75, 50, 50, (unsigned)UnitIcon::siege1, "Stone Thrower", Resources(180, 0, 80, 0), 60},
	{EntityType::catapult, 5, 75, 60, 60, (unsigned)UnitIcon::siege2, "Catapult", Resources(180, 0, 80, 0), 60},
	{EntityType::heavy_catapult, 5, 150, 60, 60, (unsigned)UnitIcon::siege5, "Heavy Catapult", Resources(180, 0, 80, 0), 60},
	{EntityType::priest, 5, 25, 0, 0, (unsigned)UnitIcon::priest, "Priest", Resources(0, 0, 125, 0), 50},
	{EntityType::fishing_ship, 5, 45, 0, 0, (unsigned)UnitIcon::fisher1, "Fishing Ship", Resources(50, 0, 0, 0), 40},
	{EntityType::trade_ship, 5, 200, 0, 0, (unsigned)UnitIcon::tradeboat1, "Trade Ship", Resources(100, 0, 0, 0), 50},
	{EntityType::transport_ship, 5, 150, 0, 0, (unsigned)UnitIcon::transport1, "Transport", Resources(150, 0, 0, 0), 75},
	{EntityType::scout_ship, 5, 120, 5, 5, (unsigned)UnitIcon::warship1, "Scout Ship", Resources(135, 0, 0, 0), 60},
	{EntityType::war_galley, 5, 160, 8, 8, (unsigned)UnitIcon::warship2, "War Galley", Resources(135, 0, 0, 0), 60},
	{EntityType::trireme, 5, 120, 12, 12, (unsigned)UnitIcon::warship4, "Trireme", Resources(135, 0, 75, 0), 90},
	{EntityType::fire_galley, 5, 200, 24, 24, (unsigned)UnitIcon::fire_galley, "Fire Galley", Resources(115, 0, 40, 0), 60},
	{EntityType::berries, 8, 150, 0, 0, (unsigned)UnitIcon::food, "Berry Bush", Resources(0, 0, 0, 0), 0},
	{EntityType::gold, 12, 400, 0, 0, (unsigned)UnitIcon::gold, "Gold", Resources(0, 0, 0, 0), 0},
	{EntityType::stone, 12, 250, 0, 0, (unsigned)UnitIcon::stone, "Stone", Resources(0, 0, 0, 0), 0},
	{EntityType::desert_tree1, 5, 75, 0, 0, (unsigned)UnitIcon::wood, "Tree - Palm", Resources(0, 0, 0, 0), 0},
	{EntityType::desert_tree2, 5, 75, 0, 0, (unsigned)UnitIcon::wood, "Tree - Palm", Resources(0, 0, 0, 0), 0},
	{EntityType::desert_tree3, 5, 75, 0, 0, (unsigned)UnitIcon::wood, "Tree - Palm", Resources(0, 0, 0, 0), 0},
	{EntityType::desert_tree4, 5, 75, 0, 0, (unsigned)UnitIcon::wood, "Tree - Palm", Resources(0, 0, 0, 0), 0},
	{EntityType::grass_tree1, 5, 40, 0, 0, (unsigned)UnitIcon::wood, "Tree - Forest", Resources(0, 0, 0, 0), 0},
	{EntityType::grass_tree2, 5, 40, 0, 0, (unsigned)UnitIcon::wood, "Tree - Forest", Resources(0, 0, 0, 0), 0},
	{EntityType::grass_tree3, 5, 40, 0, 0, (unsigned)UnitIcon::wood, "Tree - Forest", Resources(0, 0, 0, 0), 0},
	{EntityType::grass_tree4, 5, 40, 0, 0, (unsigned)UnitIcon::wood, "Tree - Forest", Resources(0, 0, 0, 0), 0},
	{EntityType::dead_tree1, 5, 30, 0, 0, (unsigned)UnitIcon::wood, "Tree", Resources(0, 0, 0, 0), 0},
	{EntityType::dead_tree2, 5, 30, 0, 0, (unsigned)UnitIcon::wood, "Tree", Resources(0, 0, 0, 0), 0},
	{EntityType::fish_shore, 8, fish_base_food, 0, 0, (unsigned)UnitIcon::fish, "Shore Fish", Resources(0, 0, 0, 0), 0},
	{EntityType::fish_tuna, 8, fish_base_food, 0, 0, (unsigned)UnitIcon::fish, "Fish - Tuna", Resources(0, 0, 0, 0), 0},
	{EntityType::fish_salmon, 8, fish_base_food, 0, 0, (unsigned)UnitIcon::fish, "Fish - Salmon", Resources(0, 0, 0, 0), 0},
};

const EntityInfo &info_of(EntityType t) {
	unsigned i = (unsigned)t;
	if (i >= entity_info.size() || entity_info[i].type != t)
		throw std::runtime_error("entity info mismatch");
	return entity_info[i];
}

}
