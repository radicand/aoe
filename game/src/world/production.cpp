#include "production.hpp"

#include <cstring>

namespace aoe {

static constexpr EntityType none = EntityType::max;

static const std::vector<TechInfo> techs {
	{0, "Dock", none, 0, Resources(), 1, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{1, "Light Transport", EntityType::dock, 0, Resources(), 2, civ_all, {101,0,-1,-1}, 2, false, 21},
	{2, "Catapult Tower", EntityType::granary, 150, Resources(0, 1800, 0, 750), 4, 0x8ef, {15,106,103,-1}, 3, true, 89},
	{3, "Small War Ship", EntityType::dock, 0, Resources(), 2, civ_all, {101,0,-1,-1}, 2, false, 24},
	{4, "Fishing Ship", EntityType::dock, 30, Resources(100, 50, 0, 0), 3, 0xfdf, {0,102,-1,-1}, 2, true, 20},
	{5, "Medium War Ship", EntityType::dock, 75, Resources(75, 150, 0, 0), 3, civ_all, {0,102,-1,-1}, 2, true, 24},
	{6, "Merchant Ship", EntityType::dock, 60, Resources(75, 200, 0, 0), 3, 0xf7f, {0,102,-1,-1}, 2, true, 23},
	{7, "Trireme", EntityType::dock, 100, Resources(100, 250, 0, 0), 4, 0xddb, {5,103,-1,-1}, 2, true, 26},
	{8, "Heavy Transport", EntityType::dock, 75, Resources(125, 150, 0, 0), 4, 0x0553, {0,103,-1,-1}, 2, true, 25},
	{9, "Trireme with Catapult", EntityType::dock, 100, Resources(100, 300, 0, 0), 4, 0x0553, {7,103,-1,-1}, 2, true, 27},
	{10, "Granary", none, 0, Resources(), 1, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{11, "Stone Wall", EntityType::granary, 10, Resources(0, 50, 0, 0), 2, civ_all, {10,101,-1,-1}, 2, true, 29},
	{12, "Sentry Tower", EntityType::granary, 30, Resources(0, 120, 0, 50), 3, civ_all, {102,16,-1,-1}, 2, true, 49},
	{13, "Medium Wall", EntityType::granary, 60, Resources(0, 180, 0, 100), 3, civ_all, {11,102,-1,-1}, 2, true, 31},
	{14, "Fortifications", EntityType::granary, 75, Resources(0, 300, 0, 175), 4, 0xbef, {13,103,-1,-1}, 2, true, 35},
	{15, "Guard Tower", EntityType::granary, 75, Resources(0, 300, 0, 100), 4, 0xbef, {12,103,-1,-1}, 2, true, 77},
	{16, "Watch Tower", EntityType::granary, 10, Resources(0, 50, 0, 0), 2, civ_all, {10,101,-1,-1}, 2, true, 34},
	{17, "Temple", none, 0, Resources(), 3, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{18, "Afterlife", EntityType::temple, 75, Resources(0, 0, 275, 0), 4, 0x0f4f, {17,103,-1,-1}, 2, true, 10},
	{19, "Monotheism", EntityType::temple, 75, Resources(0, 0, 350, 0), 4, 0x0b4d, {17,103,-1,-1}, 2, true, 63},
	{20, "Fanaticism", EntityType::temple, 60, Resources(0, 0, 150, 0), 4, 0x0b4f, {17,103,-1,-1}, 2, true, 8},
	{21, "Mysticism", EntityType::temple, 50, Resources(0, 0, 120, 0), 3, 0x0bcf, {17,102,-1,-1}, 2, true, 15},
	{22, "Astrology", EntityType::temple, 50, Resources(0, 0, 150, 0), 3, 0x0b6f, {17,102,-1,-1}, 2, true, 62},
	{23, "Jihad", EntityType::temple, 60, Resources(0, 0, 120, 0), 4, 0x0b4d, {17,103,-1,-1}, 2, true, 13},
	{24, "Polytheism", EntityType::temple, 50, Resources(0, 0, 120, 0), 3, 0x0fdf, {17,102,-1,-1}, 2, true, 64},
	{25, "Juggernaught", EntityType::dock, 180, Resources(900, 2000, 0, 0), 4, 0x0553, {9,35,103,-1}, 3, true, 83},
	{26, "Market", none, 0, Resources(), 2, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{27, "Helepolis", EntityType::siege_workshop, 150, Resources(1000, 1500, 0, 0), 4, 0x0a9a, {58,110,103,-1}, 3, true, 84},
	{28, "Wheel", EntityType::market, 75, Resources(75, 175, 0, 0), 3, 0x0eff, {26,102,-1,-1}, 2, true, 14},
	{30, "Coinage", EntityType::market, 60, Resources(0, 200, 100, 0), 4, 0x0c7e, {108,103,-1,-1}, 2, true, 16},
	{31, "Plow", EntityType::market, 75, Resources(75, 250, 0, 0), 3, 0x0eff, {81,102,-1,-1}, 2, true, 32},
	{32, "Artisanship", EntityType::market, 80, Resources(150, 170, 0, 0), 3, 0x0eff, {107,102,-1,-1}, 2, true, 72},
	{33, "Government", none, 0, Resources(), 3, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{34, "Nobility", EntityType::government_center, 70, Resources(0, 175, 120, 0), 3, 0x07f7, {33,102,-1,-1}, 2, true, 3},
	{35, "Engineering", EntityType::government_center, 70, Resources(100, 200, 0, 0), 4, 0x05f7, {33,103,-1,-1}, 2, true, 5},
	{36, "Heavy Catapult Upgrade", EntityType::siege_workshop, 150, Resources(900, 1800, 0, 0), 4, 0x0be, {54,111,103,-1}, 3, true, 82},
	{37, "Alchemy", EntityType::government_center, 100, Resources(0, 250, 200, 0), 4, 0x05f7, {33,103,-1,-1}, 2, true, 9},
	{38, "Heavy Horse Archer", EntityType::archery_range, 150, Resources(0, 1750, 800, 0), 4, 0x7a0, {60,49,103,-1}, 3, true, 79},
	{39, "Storage Pit", none, 0, Resources(), 1, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{40, "Leather Armor Infantry", EntityType::storage_pit, 30, Resources(0, 75, 0, 0), 2, civ_all, {39,101,-1,-1}, 2, true, 37},
	{41, "Leather Armor Archers", EntityType::storage_pit, 30, Resources(0, 100, 0, 0), 2, civ_all, {39,101,-1,-1}, 2, true, 38},
	{42, "Leather Armor Cavalry", EntityType::storage_pit, 30, Resources(0, 125, 0, 0), 2, civ_all, {39,101,-1,-1}, 2, true, 39},
	{43, "Scale Armor Infantry", EntityType::storage_pit, 60, Resources(0, 100, 50, 0), 3, civ_all, {40,102,-1,-1}, 2, true, 40},
	{44, "Scale Armor Archers", EntityType::storage_pit, 60, Resources(0, 125, 50, 0), 3, civ_all, {41,102,-1,-1}, 2, true, 41},
	{45, "Scale Armor Cavalry", EntityType::storage_pit, 60, Resources(0, 150, 50, 0), 3, civ_all, {42,102,-1,-1}, 2, true, 42},
	{46, "Toolworking", EntityType::storage_pit, 40, Resources(0, 100, 0, 0), 2, civ_all, {101,39,-1,-1}, 2, true, 69},
	{47, "Bronze Shield", EntityType::storage_pit, 50, Resources(0, 150, 180, 0), 3, 0x0ff6, {102,39,-1,-1}, 2, true, 19},
	{48, "Chain Mail Infantry", EntityType::storage_pit, 75, Resources(0, 125, 100, 0), 4, 0x07b3, {43,103,-1,-1}, 2, true, 43},
	{49, "Chain Mail Archers", EntityType::storage_pit, 75, Resources(0, 150, 100, 0), 4, 0x07b3, {44,103,-1,-1}, 2, true, 44},
	{50, "Chain Mail Cavalry", EntityType::storage_pit, 75, Resources(0, 175, 100, 0), 4, 0x07b3, {45,103,-1,-1}, 2, true, 28},
	{51, "Metalworking", EntityType::storage_pit, 75, Resources(0, 200, 120, 0), 3, civ_all, {46,102,-1,-1}, 2, true, 33},
	{52, "Metallurgy", EntityType::storage_pit, 100, Resources(0, 300, 180, 0), 4, 0x0f39, {51,103,-1,-1}, 2, true, 36},
	{53, "Siege Workshop", none, 0, Resources(), 3, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{54, "Heavy Catapult", EntityType::siege_workshop, 100, Resources(250, 300, 0, 0), 4, 0x03be, {53,103,-1,-1}, 2, true, 59},
	{55, "Archery Range", none, 0, Resources(), 2, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{56, "Improved Bow", EntityType::archery_range, 60, Resources(80, 140, 0, 0), 3, 0xf55, {55,102,-1,-1}, 2, true, 51},
	{57, "Composite Bow", EntityType::archery_range, 100, Resources(100, 180, 0, 0), 3, 0x0777, {56,102,-1,-1}, 2, true, 52},
	{58, "Ballista", EntityType::siege_workshop, 0, Resources(), 4, 0xa1a, {53,103,-1,-1}, 2, false, 53},
	{59, "Chariot Archer", EntityType::archery_range, 0, Resources(), 3, 0x2ed, {55,102,28,-1}, 3, false, 54},
	{60, "Horse Archer", EntityType::archery_range, 0, Resources(), 4, 0xfac, {55,103,-1,-1}, 2, false, 55},
	{61, "Elephant Archer", EntityType::archery_range, 0, Resources(), 4, 0x161, {55,103,-1,-1}, 2, false, 56},
	{62, "Barracks", none, 0, Resources(), 1, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{63, "Axe", EntityType::barracks, 40, Resources(0, 100, 0, 0), 2, civ_all, {62,101,-1,-1}, 2, true, 45},
	{64, "Short Sword", EntityType::barracks, 50, Resources(0, 120, 50, 0), 3, civ_all, {63,102,-1,-1}, 2, true, 46},
	{65, "Broad Sword", EntityType::barracks, 80, Resources(0, 140, 50, 0), 3, 0xbfc, {64,102,-1,-1}, 2, true, 47},
	{66, "Long Sword", EntityType::barracks, 90, Resources(0, 160, 50, 0), 4, 0x09de, {65,103,-1,-1}, 2, true, 48},
	{67, "Stable", none, 0, Resources(), 2, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{68, "Chariot", EntityType::stable, 0, Resources(), 3, 0x2ed, {67,102,28,-1}, 3, false, 54},
	{69, "Cavalry", EntityType::stable, 0, Resources(), 3, 0xf7e, {67,102,-1,-1}, 2, false, 55},
	{70, "War Elephant", EntityType::stable, 0, Resources(), 4, 0x1e1, {67,103,-1,-1}, 2, false, 56},
	{71, "Heavy Cavalry", EntityType::stable, 90, Resources(0, 350, 125, 0), 4, 0xf0a, {67,103,-1,-1}, 2, true, 57},
	{72, "Academy", none, 0, Resources(), 3, 0xeff, {-1,-1,-1,-1}, 0, false, 69},
	{73, "Phalanx", EntityType::academy, 90, Resources(0, 300, 100, 0), 4, 0x4f2, {72,103,-1,-1}, 2, true, 61},
	{74, "Tool Age buildings", none, 0, Resources(), 1, civ_all, {0,10,39,62}, 2, false, 0},
	{75, "Bronze Age buildings", none, 0, Resources(), 2, civ_all, {26,55,67,-1}, 2, false, 0},
	{76, "Iron Age buildings", none, 0, Resources(), 3, civ_all, {17,33,53,72}, 2, false, 0},
	{77, "Legion", EntityType::barracks, 150, Resources(0, 1400, 600, 0), 4, 0x94c, {66,20,103,-1}, 3, true, 80},
	{78, "Cataphract", EntityType::stable, 150, Resources(0, 2000, 850, 0), 4, 0xf08, {71,52,103,-1}, 3, true, 85},
	{79, "Centurion", EntityType::academy, 150, Resources(0, 1800, 700, 0), 4, 0x05f2, {73,113,103,-1}, 3, true, 81},
	{80, "Irrigation", EntityType::market, 100, Resources(100, 300, 0, 0), 4, civ_all, {31,103,-1,-1}, 2, true, 91},
	{81, "Domestication", EntityType::market, 40, Resources(50, 200, 0, 0), 2, civ_all, {26,101,-1,-1}, 2, true, 90},
	{88, "Enable Granary", none, 0, Resources(), 1, civ_all, {105,-1,-1,-1}, 1, false, 0},
	{89, "Enable Storage Pit", none, 0, Resources(), 1, civ_all, {105,-1,-1,-1}, 1, false, 0},
	{90, "Enable Dock", none, 0, Resources(), 1, civ_all, {105,-1,-1,-1}, 1, false, 0},
	{91, "Enable Barracks", none, 0, Resources(), 1, civ_all, {105,-1,-1,-1}, 1, false, 0},
	{92, "Enable Academy", none, 0, Resources(), 3, 0xeff, {102,67,-1,-1}, 2, false, 0},
	{93, "Enable Government Center", none, 0, Resources(), 3, civ_all, {102,26,-1,-1}, 2, false, 0},
	{94, "Enable Market", none, 0, Resources(), 2, civ_all, {101,10,-1,-1}, 2, false, 0},
	{95, "Enable Archery Range", none, 0, Resources(), 2, civ_all, {101,62,-1,-1}, 2, false, 0},
	{96, "Enable Siege Workshop", none, 0, Resources(), 3, civ_all, {102,55,-1,-1}, 2, false, 0},
	{97, "Enable Stable", none, 0, Resources(), 2, civ_all, {101,62,-1,-1}, 2, false, 0},
	{98, "Enable Temple", none, 0, Resources(), 3, civ_all, {102,26,-1,-1}, 2, false, 0},
	{100, "Stone Age", none, 0, Resources(), 1, civ_all, {-1,-1,-1,-1}, 0, false, 70},
	{101, "Tool Age", EntityType::town_center, 120, Resources(0, 500, 0, 0), 1, civ_all, {74,100,-1,-1}, 2, true, 65},
	{102, "Bronze Age", EntityType::town_center, 140, Resources(0, 800, 0, 0), 2, civ_all, {75,101,-1,-1}, 2, true, 66},
	{103, "Iron Age", EntityType::town_center, 160, Resources(0, 1000, 800, 0), 3, civ_all, {76,102,-1,-1}, 2, true, 67},
	{105, "Stone buildings", none, 0, Resources(), 1, civ_all, {-1,-1,-1,-1}, 0, false, 0},
	{106, "Ballistics", EntityType::government_center, 60, Resources(0, 200, 50, 0), 4, 0x0cff, {33,103,-1,-1}, 2, true, 53},
	{107, "Woodworking", EntityType::market, 60, Resources(75, 120, 0, 0), 2, civ_all, {26,101,-1,-1}, 2, true, 76},
	{108, "Gold Mining", EntityType::market, 50, Resources(100, 120, 0, 0), 2, civ_all, {26,101,-1,-1}, 2, true, 74},
	{109, "Stone Mining", EntityType::market, 30, Resources(0, 100, 0, 50), 2, civ_all, {26,101,-1,-1}, 2, true, 17},
	{110, "Craftsmanship", EntityType::market, 100, Resources(200, 240, 0, 0), 4, 0x0e7f, {32,103,-1,-1}, 2, true, 73},
	{111, "Siegecraft", EntityType::market, 60, Resources(0, 190, 0, 100), 4, 0x0cbe, {109,103,-1,-1}, 2, true, 60},
	{112, "Architecture", EntityType::government_center, 50, Resources(175, 150, 0, 0), 3, 0x0fb7, {33,102,-1,-1}, 2, true, 75},
	{113, "Aristocracy", EntityType::government_center, 60, Resources(0, 175, 150, 0), 4, 0x04f7, {33,103,-1,-1}, 2, true, 71},
	{114, "Writing", EntityType::government_center, 60, Resources(0, 200, 75, 0), 3, civ_all, {33,102,-1,-1}, 2, true, 4},
	{115, "Town Center rebuild", none, 0, Resources(), 3, civ_all, {33,-1,-1,-1}, 1, false, 0},
	{116, "Wonder", none, 0, Resources(), 4, civ_all, {103,-1,-1,-1}, 1, false, 0},
	{117, "Iron Shield", EntityType::storage_pit, 75, Resources(0, 200, 320, 0), 4, 0x077b, {103,47,-1,-1}, 2, true, 58},
};

static const std::vector<TrainRule> trains {
	{EntityType::villager, EntityType::town_center, -1, 1, civ_all},
	{EntityType::melee1, EntityType::barracks, -1, 1, civ_all},
	{EntityType::axeman, EntityType::barracks, 63, 2, civ_all},
	{EntityType::short_swordsman, EntityType::barracks, 64, 3, civ_all},
	{EntityType::broad_swordsman, EntityType::barracks, 65, 3, 0xbfc},
	{EntityType::long_swordsman, EntityType::barracks, 66, 4, 0x09de},
	{EntityType::legion, EntityType::barracks, 77, 4, 0x94c},
	{EntityType::bowman, EntityType::archery_range, -1, 2, civ_all},
	{EntityType::improved_bowman, EntityType::archery_range, 56, 3, 0xf55},
	{EntityType::composite_bowman, EntityType::archery_range, 57, 3, 0x0777},
	{EntityType::chariot_archer, EntityType::archery_range, 59, 3, 0x2ed},
	{EntityType::horse_archer, EntityType::archery_range, 60, 4, 0xfac},
	{EntityType::heavy_horse_archer, EntityType::archery_range, 38, 4, 0x7a0},
	{EntityType::elephant_archer, EntityType::archery_range, 61, 4, 0x161},
	{EntityType::scout, EntityType::stable, -1, 2, civ_all},
	{EntityType::chariot, EntityType::stable, 68, 3, 0x2ed},
	{EntityType::cavalry, EntityType::stable, 69, 3, 0xf7e},
	{EntityType::heavy_cavalry, EntityType::stable, 71, 4, 0xf0a},
	{EntityType::cataphract, EntityType::stable, 78, 4, 0xf08},
	{EntityType::war_elephant, EntityType::stable, 70, 4, 0x1e1},
	{EntityType::hoplite, EntityType::academy, -1, 3, 0xeff},
	{EntityType::phalanx, EntityType::academy, 73, 4, 0x4f2},
	{EntityType::centurion, EntityType::academy, 79, 4, 0x05f2},
	{EntityType::stone_thrower, EntityType::siege_workshop, -1, 3, civ_all},
	{EntityType::catapult, EntityType::siege_workshop, 54, 4, 0x3be},
	{EntityType::heavy_catapult, EntityType::siege_workshop, 36, 4, 0x0be},
	{EntityType::ballista, EntityType::siege_workshop, 58, 4, 0xa1a},
	{EntityType::helepolis, EntityType::siege_workshop, 27, 4, 0x0a9a},
	{EntityType::priest, EntityType::temple, -1, 3, civ_all},
	{EntityType::fishing_ship, EntityType::dock, -1, 1, civ_all},
	{EntityType::trade_ship, EntityType::dock, 6, 3, 0xf7f},
	{EntityType::transport_ship, EntityType::dock, 1, 2, civ_all},
	{EntityType::scout_ship, EntityType::dock, 3, 2, civ_all},
	{EntityType::war_galley, EntityType::dock, 5, 3, civ_all},
	{EntityType::trireme, EntityType::dock, 7, 4, 0xddb},
};

static const std::vector<BuildRule> builds {
	{EntityType::town_center, 115, 3, civ_all, EntityType::max},
	{EntityType::house, -1, 1, civ_all, EntityType::max},
	{EntityType::barracks, 91, 1, civ_all, EntityType::town_center},
	{EntityType::granary, 88, 1, civ_all, EntityType::town_center},
	{EntityType::storage_pit, 89, 1, civ_all, EntityType::town_center},
	{EntityType::dock, 90, 1, civ_all, EntityType::town_center},
	{EntityType::archery_range, 95, 2, civ_all, EntityType::barracks},
	{EntityType::stable, 97, 2, civ_all, EntityType::barracks},
	{EntityType::farm, 26, 2, civ_all, EntityType::max},
	{EntityType::market, 94, 2, civ_all, EntityType::granary},
	{EntityType::academy, 92, 3, 0xeff, EntityType::stable},
	{EntityType::siege_workshop, 96, 3, civ_all, EntityType::archery_range},
	{EntityType::temple, 98, 3, civ_all, EntityType::market},
	{EntityType::government_center, 93, 3, civ_all, EntityType::market},
	{EntityType::watch_tower, 16, 2, civ_all, EntityType::granary},
	{EntityType::sentry_tower, 12, 3, civ_all, EntityType::granary},
	{EntityType::guard_tower, 15, 4, 0xbef, EntityType::granary},
	{EntityType::ballista_tower, 2, 4, 0x8ef, EntityType::granary},
	{EntityType::wall, -1, 2, civ_all, EntityType::granary},
	{EntityType::stone_wall, 11, 2, civ_all, EntityType::granary},
	{EntityType::fortified_wall, 13, 3, civ_all, EntityType::granary},
	{EntityType::wonder, 116, 4, civ_all, EntityType::max},
};

const TechInfo *tech_info(unsigned id) {
	for (const TechInfo &t : techs)
		if (t.id == id)
			return &t;
	return nullptr;
}

const char *tech_description(unsigned id) {
	switch (id) {
	case 2: return "Upgrades Guard Towers to Ballista Towers";
	case 4: return "Enables Fishing Ship (+food gather rate)";
	case 5: return "Upgrades Scout Ship to War Galley";
	case 6: return "Enables Merchant Ship";
	case 7: return "Upgrades War Galley to Trireme";
	case 8: return "Upgrades Light Transport to Heavy Transport";
	case 9: return "Enables Catapult Trireme";
	case 11: return "Upgrades Small Wall to Medium Wall";
	case 12: return "Upgrades Watch Tower to Sentry Tower";
	case 13: return "Upgrades Medium Wall to Fortified Wall";
	case 14: return "Upgrades Wall and Tower defenses";
	case 15: return "Upgrades Sentry Tower to Guard Tower";
	case 16: return "Enables Watch Tower construction";
	case 18: return "Priests +3 range";
	case 19: return "Priests can convert enemy priests and buildings";
	case 20: return "Legion +50% HP and attack bonus";
	case 21: return "Doubles Priest HP";
	case 22: return "Improves Priest conversion chance";
	case 23: return "Villagers faster and stronger, hold less resources";
	case 24: return "Priests move faster";
	case 25: return "Upgrades Catapult Trireme to Juggernaught";
	case 27: return "Upgrades Ballista to Helepolis";
	case 28: return "Villagers move +30% faster; enables Chariots";
	case 30: return "Increases gold gather rate and enables tribute";
	case 31: return "+75 Farm food";
	case 32: return "+2 wood carry and +1 archer/tower range";
	case 34: return "Cavalry and Chariots +15% HP";
	case 35: return "+2 range for Siege units";
	case 36: return "Upgrades Catapult to Heavy Catapult";
	case 37: return "+1 attack for ranged and siege units";
	case 38: return "Upgrades Horse Archer to Heavy Horse Archer";
	case 40: return "+2 infantry armor";
	case 41: return "+2 archer armor";
	case 42: return "+2 cavalry armor";
	case 43: return "+2 infantry armor";
	case 44: return "+2 archer armor";
	case 45: return "+2 cavalry armor";
	case 46: return "+2 melee attack";
	case 47: return "+1 pierce armor";
	case 48: return "+2 infantry armor";
	case 49: return "+2 archer armor";
	case 50: return "+2 cavalry armor";
	case 51: return "+2 melee attack";
	case 52: return "+3 melee attack";
	case 54: return "Upgrades Stone Thrower to Catapult";
	case 56: return "Upgrades Bowman to Improved Bowman";
	case 57: return "Upgrades Improved Bowman to Composite Bowman";
	case 63: return "Upgrades Clubman to Axeman";
	case 64: return "Upgrades Axeman to Short Swordsman";
	case 65: return "Upgrades Short Swordsman to Broad Swordsman";
	case 66: return "Upgrades Broad Swordsman to Long Swordsman";
	case 71: return "Upgrades Cavalry to Heavy Cavalry";
	case 73: return "Upgrades Hoplite to Phalanx";
	case 77: return "Upgrades Long Swordsman to Legion";
	case 78: return "Upgrades Heavy Cavalry to Cataphract";
	case 79: return "Upgrades Phalanx to Centurion";
	case 80: return "+125 Farm food";
	case 81: return "+75 Farm food";
	case 101: return "Advance to Tool Age";
	case 102: return "Advance to Bronze Age";
	case 103: return "Advance to Iron Age";
	case 106: return "Ranged units lead moving targets";
	case 107: return "+2 wood carry and +1 archer/tower range";
	case 108: return "+3 gold carry and faster gold mining";
	case 109: return "+3 stone carry and faster stone mining";
	case 110: return "+2 wood carry and +1 archer/tower range";
	case 111: return "+3 stone carry and +1 range vs towers";
	case 112: return "Buildings +20% HP and build +33% faster";
	case 113: return "Academy units move +25% faster";
	case 114: return "Shares line of sight with allies";
	case 117: return "+1 pierce armor";
	default: return "";
	}
}

unsigned farm_max_food(const uint32_t *techs) {
	unsigned total = farm_base_food;
	if (techs) {
		if (tech_known(techs, 81)) total += 75;
		if (tech_known(techs, 31)) total += 75;
		if (tech_known(techs, 80)) total += 125;
	}
	return total;
}

const std::vector<TechInfo> &all_techs() { return techs; }
const std::vector<TrainRule> &train_rules() { return trains; }
const std::vector<BuildRule> &build_rules() { return builds; }

bool civ_allows(uint16_t mask, unsigned civ) {
	if (civ >= 12)
		return false;
	return (mask & (1u << civ)) != 0;
}

bool tech_known(const uint32_t *techs, unsigned id) {
	if (id >= tech_count)
		return false;
	return (techs[id / 32] & (1u << (id % 32))) != 0;
}

void tech_set(uint32_t *techs, unsigned id) {
	if (id < tech_count)
		techs[id / 32] |= 1u << (id % 32);
}

void tech_clear_all(uint32_t *techs) {
	techs[0] = techs[1] = techs[2] = techs[3] = 0;
}

unsigned housing_of(EntityType t) {
	return (t == EntityType::house || t == EntityType::town_center) ? 4u : 0u;
}

unsigned pop_of(EntityType t) {
	return is_building(t) || is_resource(t) || t == EntityType::bird1 ? 0u : 1u;
}

static bool prereqs_met(const uint32_t *techs, const TechInfo &t) {
	unsigned have = 0, listed = 0;
	for (int p : t.prereq) {
		if (p < 0)
			continue;
		listed++;
		if (tech_known(techs, (unsigned)p))
			have++;
	}
	unsigned need = t.req ? t.req : listed;
	return have >= need;
}

bool can_build(unsigned civ, unsigned age, const uint32_t *techs, EntityType building, bool has_required) {
	for (const BuildRule &r : builds) {
		if (r.building != building)
			continue;
		if (!civ_allows(r.civs, civ) || age < r.age)
			return false;
		if (r.tech >= 0 && !tech_known(techs, (unsigned)r.tech))
			return false;
		if (r.requires_building != EntityType::max && !has_required)
			return false;
		return true;
	}
	return false;
}

bool can_train(unsigned civ, unsigned age, const uint32_t *techs, EntityType building, EntityType unit) {
	for (const TrainRule &r : trains) {
		if (r.unit != unit)
			continue;
		if (r.building != building || !civ_allows(r.civs, civ) || age < r.age)
			return false;
		if (r.tech >= 0 && !tech_known(techs, (unsigned)r.tech))
			return false;
		return true;
	}
	return false;
}

bool can_research(unsigned civ, unsigned age, const uint32_t *techs, EntityType building, unsigned tech) {
	const TechInfo *t = tech_info(tech);
	if (!t || !t->researchable || t->building != building)
		return false;
	if (tech_known(techs, tech) || !civ_allows(t->civs, civ) || age < t->age)
		return false;
	return prereqs_met(techs, *t);
}

const char *research_block(unsigned civ, unsigned age, const uint32_t *techs, EntityType building, unsigned tech) {
	const TechInfo *t = tech_info(tech);
	if (!t || t->building != building)
		return "Wrong building";
	if (tech_known(techs, tech))
		return "Already researched";
	if (!civ_allows(t->civs, civ))
		return "Unavailable to this civilization";
	if (age < t->age)
		return "Requires a later age";
	if (!prereqs_met(techs, *t))
		return "Missing prerequisite";
	return "";
}

const char *train_block(unsigned civ, unsigned age, const uint32_t *techs, EntityType building, EntityType unit, unsigned pop, unsigned pop_cap) {
	for (const TrainRule &r : trains) {
		if (r.unit != unit)
			continue;
		if (r.building != building)
			return "Wrong building";
		if (!civ_allows(r.civs, civ))
			return "Unavailable to this civilization";
		if (age < r.age)
			return "Requires a later age";
		if (r.tech >= 0 && !tech_known(techs, (unsigned)r.tech))
			return "Requires research";
		if (pop >= pop_cap)
			return "Need more houses";
		return "";
	}
	return "Cannot train";
}

const char *build_block(unsigned civ, unsigned age, const uint32_t *techs, EntityType building, bool has_required) {
	for (const BuildRule &r : builds) {
		if (r.building != building)
			continue;
		if (!civ_allows(r.civs, civ))
			return "Unavailable to this civilization";
		if (age < r.age)
			return "Requires a later age";
		if (r.tech >= 0 && !tech_known(techs, (unsigned)r.tech))
			return "Requires research or prerequisite";
		if (r.requires_building != EntityType::max && !has_required)
			return "Requires prerequisite building";
		return "";
	}
	return "Cannot build";
}

EntityType upgrade_unit(EntityType from, unsigned tech) {
	switch (tech) {
	case 63: return from == EntityType::melee1 ? EntityType::axeman : from;
	case 64: return from == EntityType::axeman ? EntityType::short_swordsman : from;
	case 65: return from == EntityType::short_swordsman ? EntityType::broad_swordsman : from;
	case 66: return from == EntityType::broad_swordsman ? EntityType::long_swordsman : from;
	case 77: return from == EntityType::long_swordsman ? EntityType::legion : from;
	case 56: return from == EntityType::bowman ? EntityType::improved_bowman : from;
	case 57: return from == EntityType::improved_bowman ? EntityType::composite_bowman : from;
	case 38: return from == EntityType::horse_archer ? EntityType::heavy_horse_archer : from;
	case 71: return from == EntityType::cavalry ? EntityType::heavy_cavalry : from;
	case 78: return from == EntityType::heavy_cavalry ? EntityType::cataphract : from;
	case 73: return from == EntityType::hoplite ? EntityType::phalanx : from;
	case 79: return from == EntityType::phalanx ? EntityType::centurion : from;
	case 54: return from == EntityType::stone_thrower ? EntityType::catapult : from;
	case 36: return from == EntityType::catapult ? EntityType::heavy_catapult : from;
	case 27: return from == EntityType::ballista ? EntityType::helepolis : from;
	case 5: return from == EntityType::scout_ship ? EntityType::war_galley : from;
	case 7: return from == EntityType::war_galley ? EntityType::trireme : from;
	default: return from;
	}
}

EntityType upgrade_building(EntityType from, unsigned tech) {
	switch (tech) {
	case 12: return from == EntityType::watch_tower ? EntityType::sentry_tower : from;
	case 15: return from == EntityType::sentry_tower ? EntityType::guard_tower : from;
	case 2: return from == EntityType::guard_tower ? EntityType::ballista_tower : from;
	case 11: return from == EntityType::wall ? EntityType::stone_wall : from;
	case 13: return from == EntityType::stone_wall ? EntityType::fortified_wall : from;
	case 14: return from == EntityType::stone_wall || from == EntityType::fortified_wall ? EntityType::fortified_wall : from;
	default: return from;
	}
}

unsigned age_tech(unsigned age) {
	if (age <= 1) return 100;
	if (age == 2) return 101;
	if (age == 3) return 102;
	return 103;
}

void start_techs(uint32_t *mask, unsigned age, bool all, unsigned civ) {
	tech_clear_all(mask);
	tech_set(mask, 100);
	if (age >= 2) tech_set(mask, 101);
	if (age >= 3) tech_set(mask, 102);
	if (age >= 4) tech_set(mask, 103);
	if (!all)
		return;
	for (const TechInfo &t : techs)
		if (civ_allows(t.civs, civ))
			tech_set(mask, t.id);
}

}
