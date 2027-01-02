#include "production.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace aoe {

static constexpr EntityType none = EntityType::max;

// Rise of Rome (1998) tech tree extracted deterministically from DATA2/EMPIRES.DAT (VER 3.7, 16 civs, 127 techs).
// Civ bit order (0..15): Egyptian, Greek, Babylonian, Assyrian, Minoan, Hittite, Phoenician, Sumerian,
// Persian, Shang, Yamato, Choson, Roman, Carthaginian, Palmyran, Macedonian.
static const std::vector<TechInfo> techs {
	{0, "Dock", none, 0, Resources(), 1, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{1, "Light Transport", EntityType::dock, 0, Resources(), 2, civ_all, {101,0,-1,-1}, 2, false, 21},
	{2, "Catapult Tower", EntityType::granary, 150, Resources(0, 1800, 0, 750), 4, 0xe8ef, {15,106,103,-1}, 3, true, 89},
	{3, "Small War Ship", EntityType::dock, 0, Resources(), 2, civ_all, {101,0,-1,-1}, 2, false, 24},
	{4, "Fishing Ship", EntityType::dock, 30, Resources(100, 50, 0, 0), 3, 0xffdf, {0,102,-1,-1}, 2, true, 20},
	{5, "War Galley", EntityType::dock, 75, Resources(75, 150, 0, 0), 3, civ_all, {0,102,-1,-1}, 2, true, 24},
	{6, "Merchant Ship", EntityType::dock, 60, Resources(75, 200, 0, 0), 3, civ_all, {0,102,-1,-1}, 2, true, 23},
	{7, "Trireme", EntityType::dock, 100, Resources(100, 250, 0, 0), 4, 0xfddb, {5,103,-1,-1}, 2, true, 26},
	{8, "Heavy Transport", EntityType::dock, 75, Resources(125, 150, 0, 0), 4, 0xb553, {0,103,-1,-1}, 2, false, 25},
	{9, "Trireme with Catapult", EntityType::dock, 100, Resources(100, 300, 0, 0), 4, 0x9553, {7,103,-1,-1}, 2, false, 27},
	{10, "Granary", none, 0, Resources(), 1, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{11, "Small Wall", EntityType::granary, 10, Resources(0, 50, 0, 0), 2, civ_all, {10,101,-1,-1}, 2, true, 29},
	{12, "Sentry Tower", EntityType::granary, 30, Resources(0, 120, 0, 50), 3, civ_all, {102,16,-1,-1}, 2, true, 49},
	{13, "Medium Wall", EntityType::granary, 60, Resources(0, 180, 0, 100), 3, civ_all, {11,102,-1,-1}, 2, true, 31},
	{14, "Fortifications", EntityType::granary, 75, Resources(0, 300, 0, 175), 4, 0x5bef, {13,103,-1,-1}, 2, true, 35},
	{15, "Guard Tower", EntityType::granary, 75, Resources(0, 300, 0, 100), 4, 0xebef, {12,103,-1,-1}, 2, true, 77},
	{16, "Watch Tower", EntityType::granary, 10, Resources(0, 50, 0, 0), 2, civ_all, {10,101,-1,-1}, 2, true, 34},
	{17, "Temple", none, 0, Resources(), 3, 0x7fff, {-1,-1,-1,-1}, 0, false, 69},
	{18, "Afterlife", EntityType::temple, 75, Resources(0, 0, 275, 0), 4, 0x6f4f, {17,103,-1,-1}, 2, true, 10},
	{19, "Monotheism", EntityType::temple, 75, Resources(0, 0, 350, 0), 4, 0x1b4d, {17,103,-1,-1}, 2, true, 63},
	{20, "Fanaticism", EntityType::temple, 60, Resources(0, 0, 150, 0), 4, 0x5b4f, {17,103,-1,-1}, 2, true, 8},
	{21, "Mysticism", EntityType::temple, 50, Resources(0, 0, 120, 0), 3, 0x3bcf, {17,102,-1,-1}, 2, true, 15},
	{22, "Astrology", EntityType::temple, 50, Resources(0, 0, 150, 0), 3, 0x4b6f, {17,102,-1,-1}, 2, true, 62},
	{23, "Jihad", EntityType::temple, 60, Resources(0, 0, 120, 0), 4, 0x7b4d, {17,103,-1,-1}, 2, true, 13},
	{24, "Polytheism", EntityType::temple, 50, Resources(0, 0, 120, 0), 3, 0x3fdf, {17,102,-1,-1}, 2, true, 64},
	{25, "Juggernaught", EntityType::dock, 180, Resources(900, 2000, 0, 0), 4, 0x1553, {9,35,103,-1}, 3, false, 83},
	{26, "Market", none, 0, Resources(), 2, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{27, "Helepolis", EntityType::siege_workshop, 150, Resources(1000, 1500, 0, 0), 4, 0x3a1a, {58,110,103,-1}, 3, true, 84},
	{28, "Wheel", EntityType::market, 75, Resources(75, 175, 0, 0), 3, 0x7eff, {26,102,-1,-1}, 2, true, 14},
	{30, "Coinage", EntityType::market, 60, Resources(0, 200, 100, 0), 4, 0xbc7e, {108,103,-1,-1}, 2, true, 16},
	{31, "Plow", EntityType::market, 75, Resources(75, 250, 0, 0), 3, 0xbeff, {81,102,-1,-1}, 2, true, 32},
	{32, "Artisanship", EntityType::market, 80, Resources(150, 170, 0, 0), 3, 0xfeff, {107,102,-1,-1}, 2, true, 72},
	{33, "Government", none, 0, Resources(), 3, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{34, "Nobility", EntityType::government_center, 70, Resources(0, 175, 120, 0), 3, 0x77f7, {33,102,-1,-1}, 2, true, 3},
	{35, "Engineering", EntityType::government_center, 70, Resources(100, 200, 0, 0), 4, 0x35f7, {33,103,-1,-1}, 2, true, 5},
	{36, "Heavy Catapult Upgrade", EntityType::siege_workshop, 150, Resources(900, 1800, 0, 0), 4, 0x50be, {54,111,103,-1}, 3, true, 82},
	{37, "Alchemy", EntityType::government_center, 100, Resources(0, 250, 200, 0), 4, 0xe5f7, {33,103,-1,-1}, 2, true, 9},
	{38, "Heavy Horse Archer", EntityType::archery_range, 150, Resources(0, 1750, 800, 0), 4, 0xc7a0, {60,49,103,-1}, 3, true, 79},
	{39, "Storage Pit", none, 0, Resources(), 1, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{40, "Leather Armor Infantry", EntityType::storage_pit, 30, Resources(0, 75, 0, 0), 2, civ_all, {39,101,-1,-1}, 2, true, 37},
	{41, "Leather Armor Archers", EntityType::storage_pit, 30, Resources(0, 100, 0, 0), 2, civ_all, {39,101,-1,-1}, 2, true, 38},
	{42, "Leather Armor Cavalry", EntityType::storage_pit, 30, Resources(0, 125, 0, 0), 2, civ_all, {39,101,-1,-1}, 2, true, 39},
	{43, "Scale Armor Infantry", EntityType::storage_pit, 60, Resources(0, 100, 50, 0), 3, civ_all, {40,102,-1,-1}, 2, true, 40},
	{44, "Scale Armor Archers", EntityType::storage_pit, 60, Resources(0, 125, 50, 0), 3, civ_all, {41,102,-1,-1}, 2, true, 41},
	{45, "Scale Armor Cavalry", EntityType::storage_pit, 60, Resources(0, 150, 50, 0), 3, civ_all, {42,102,-1,-1}, 2, true, 42},
	{46, "Toolworking", EntityType::storage_pit, 40, Resources(0, 100, 0, 0), 2, civ_all, {101,39,-1,-1}, 2, true, 69},
	{47, "Bronze Shield", EntityType::storage_pit, 50, Resources(0, 150, 180, 0), 3, 0xfff6, {102,39,-1,-1}, 2, true, 19},
	{48, "Chain Mail Infantry", EntityType::storage_pit, 75, Resources(0, 125, 100, 0), 4, 0xd7b3, {43,103,-1,-1}, 2, true, 43},
	{49, "Chain Mail Archers", EntityType::storage_pit, 75, Resources(0, 150, 100, 0), 4, 0xd7b3, {44,103,-1,-1}, 2, true, 44},
	{50, "Chain Mail Cavalry", EntityType::storage_pit, 75, Resources(0, 175, 100, 0), 4, 0xd7b3, {45,103,-1,-1}, 2, true, 28},
	{51, "Metalworking", EntityType::storage_pit, 75, Resources(0, 200, 120, 0), 3, civ_all, {46,102,-1,-1}, 2, true, 33},
	{52, "Metallurgy", EntityType::storage_pit, 100, Resources(0, 300, 180, 0), 4, 0x9f39, {51,103,-1,-1}, 2, true, 36},
	{53, "Siege Workshop", none, 0, Resources(), 3, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{54, "Catapult", EntityType::siege_workshop, 100, Resources(250, 300, 0, 0), 4, 0x53be, {53,103,-1,-1}, 2, true, 59},
	{55, "Archery Range", none, 0, Resources(), 2, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{56, "Improved Bow", EntityType::archery_range, 60, Resources(80, 140, 0, 0), 3, 0xff55, {55,102,-1,-1}, 2, true, 51},
	{57, "Composite Bow", EntityType::archery_range, 100, Resources(100, 180, 0, 0), 3, 0xc755, {56,102,-1,-1}, 2, true, 52},
	{58, "Ballista", EntityType::siege_workshop, 0, Resources(), 4, 0xfa1a, {53,103,-1,-1}, 2, false, 53},
	{59, "Chariot Archer", EntityType::archery_range, 0, Resources(), 3, 0x42ed, {55,102,28,-1}, 3, false, 54},
	{60, "Horse Archer", EntityType::archery_range, 0, Resources(), 4, 0xefac, {55,103,-1,-1}, 2, false, 55},
	{61, "Elephant Archer", EntityType::archery_range, 0, Resources(), 4, 0x2161, {55,103,-1,-1}, 2, false, 56},
	{62, "Barracks", none, 0, Resources(), 1, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{63, "Axe", EntityType::barracks, 40, Resources(0, 100, 0, 0), 2, civ_all, {62,101,-1,-1}, 2, true, 45},
	{64, "Short Sword", EntityType::barracks, 50, Resources(0, 120, 50, 0), 3, civ_all, {63,102,-1,-1}, 2, true, 46},
	{65, "Broad Sword", EntityType::barracks, 80, Resources(0, 140, 50, 0), 3, 0xfbfc, {64,102,-1,-1}, 2, true, 47},
	{66, "Long Sword", EntityType::barracks, 90, Resources(0, 160, 50, 0), 4, 0x39dc, {65,103,-1,-1}, 2, true, 48},
	{67, "Stable", none, 0, Resources(), 2, civ_all, {-1,-1,-1,-1}, 0, false, 69},
	{68, "Chariot", EntityType::stable, 0, Resources(), 3, 0x52ed, {67,102,28,-1}, 3, false, 54},
	{69, "Cavalry", EntityType::stable, 0, Resources(), 3, 0xff7e, {67,102,-1,-1}, 2, false, 55},
	{70, "War Elephant", EntityType::stable, 0, Resources(), 4, 0xe1e1, {67,103,-1,-1}, 2, false, 56},
	{71, "Heavy Cavalry", EntityType::stable, 90, Resources(0, 350, 125, 0), 4, 0xef0a, {67,103,-1,-1}, 2, true, 57},
	{72, "Academy", none, 0, Resources(), 3, 0xfeff, {-1,-1,-1,-1}, 0, false, 69},
	{73, "Phalanx", EntityType::academy, 90, Resources(0, 300, 100, 0), 4, 0xf4f2, {72,103,-1,-1}, 2, true, 61},
	{74, "Tool Age buildings", none, 0, Resources(), 1, civ_all, {0,10,39,62}, 2, false, 0},
	{75, "Bronze Age buildings", none, 0, Resources(), 2, civ_all, {26,55,67,-1}, 2, false, 0},
	{76, "Iron Age buildings", none, 0, Resources(), 3, civ_all, {17,33,53,72}, 2, false, 0},
	{77, "Legion", EntityType::barracks, 150, Resources(0, 1400, 600, 0), 4, 0x194c, {66,20,103,-1}, 3, true, 80},
	{78, "Cataphract", EntityType::stable, 150, Resources(0, 2000, 850, 0), 4, 0x8f08, {71,52,103,-1}, 3, true, 85},
	{79, "Centurion", EntityType::academy, 150, Resources(0, 1800, 700, 0), 4, 0xb4f2, {73,113,103,-1}, 3, true, 81},
	{80, "Irrigation", EntityType::market, 100, Resources(100, 300, 0, 0), 4, 0xaeff, {31,103,-1,-1}, 2, true, 91},
	{81, "Domestication", EntityType::market, 40, Resources(50, 200, 0, 0), 2, civ_all, {26,101,-1,-1}, 2, true, 90},
	{88, "Enable Granary", none, 0, Resources(), 1, civ_all, {105,-1,-1,-1}, 1, false, 0},
	{89, "Enable Storage Pit", none, 0, Resources(), 1, civ_all, {105,-1,-1,-1}, 1, false, 0},
	{90, "Enable Dock", none, 0, Resources(), 1, civ_all, {105,-1,-1,-1}, 1, false, 0},
	{91, "Enable Barracks", none, 0, Resources(), 1, civ_all, {105,-1,-1,-1}, 1, false, 0},
	{92, "Enable Academy", none, 0, Resources(), 3, 0xfeff, {102,67,-1,-1}, 2, false, 0},
	{93, "Enable Government Center", none, 0, Resources(), 3, civ_all, {102,26,-1,-1}, 2, false, 0},
	{94, "Enable Market", none, 0, Resources(), 2, civ_all, {101,10,-1,-1}, 2, false, 0},
	{95, "Enable Archery Range", none, 0, Resources(), 2, civ_all, {101,62,-1,-1}, 2, false, 0},
	{96, "Enable Siege Workshop", none, 0, Resources(), 3, civ_all, {102,55,-1,-1}, 2, false, 0},
	{97, "Enable Stable", none, 0, Resources(), 2, civ_all, {101,62,-1,-1}, 2, false, 0},
	{98, "Enable Temple", none, 0, Resources(), 3, 0x7fff, {102,26,-1,-1}, 2, false, 0},
	{100, "Stone Age", none, 0, Resources(), 1, civ_all, {-1,-1,-1,-1}, 0, false, 70},
	{101, "Tool Age", EntityType::town_center, 120, Resources(0, 500, 0, 0), 1, civ_all, {74,100,-1,-1}, 2, true, 65},
	{102, "Bronze Age", EntityType::town_center, 140, Resources(0, 800, 0, 0), 2, civ_all, {75,101,-1,-1}, 2, true, 66},
	{103, "Iron Age", EntityType::town_center, 160, Resources(0, 1000, 800, 0), 3, civ_all, {76,102,-1,-1}, 2, true, 67},
	{105, "Stone buildings", none, 0, Resources(), 1, civ_all, {-1,-1,-1,-1}, 0, false, 0},
	{106, "Ballistics", EntityType::government_center, 60, Resources(0, 200, 50, 0), 4, 0xfcff, {33,103,-1,-1}, 2, true, 53},
	{107, "Woodworking", EntityType::market, 60, Resources(75, 120, 0, 0), 2, civ_all, {26,101,-1,-1}, 2, true, 76},
	{108, "Gold Mining", EntityType::market, 50, Resources(100, 120, 0, 0), 2, civ_all, {26,101,-1,-1}, 2, true, 74},
	{109, "Stone Mining", EntityType::market, 30, Resources(0, 100, 0, 50), 2, civ_all, {26,101,-1,-1}, 2, true, 17},
	{110, "Craftsmanship", EntityType::market, 100, Resources(200, 240, 0, 0), 4, 0x3e7f, {32,103,-1,-1}, 2, true, 73},
	{111, "Siegecraft", EntityType::market, 60, Resources(0, 190, 0, 100), 4, 0x5cbe, {109,103,-1,-1}, 2, true, 60},
	{112, "Architecture", EntityType::government_center, 50, Resources(175, 150, 0, 0), 3, 0xffb7, {33,102,-1,-1}, 2, true, 75},
	{113, "Aristocracy", EntityType::government_center, 60, Resources(0, 175, 150, 0), 4, 0xb4f7, {33,103,-1,-1}, 2, true, 71},
	{114, "Writing", EntityType::government_center, 60, Resources(0, 200, 75, 0), 3, civ_all, {33,102,-1,-1}, 2, true, 4},
	{115, "Town Center rebuild", none, 0, Resources(), 3, civ_all, {33,-1,-1,-1}, 1, false, 0},
	{116, "Wonder", none, 0, Resources(), 4, civ_all, {103,-1,-1,-1}, 1, false, 0},
	{117, "Iron Shield", EntityType::storage_pit, 75, Resources(0, 200, 320, 0), 4, 0xf772, {103,47,-1,-1}, 2, true, 58},
	// Rise of Rome (1998) expansion techs 118..126
	{118, "Fire Galley", EntityType::dock, 0, Resources(), 4, 0x62ac, {0,103,5,-1}, 3, false, 0},
	{119, "Medicine", EntityType::temple, 50, Resources(0, 0, 150, 0), 4, 0x3bdf, {17,103,-1,-1}, 2, true, 97},
	{120, "Martyrdom", EntityType::temple, 100, Resources(0, 0, 600, 0), 4, 0x3bcd, {17,103,-1,-1}, 2, true, 95},
	{121, "Logistics", EntityType::government_center, 60, Resources(0, 180, 100, 0), 3, 0xbfff, {33,102,-1,-1}, 2, true, 96},
	{122, "Tower Shield", EntityType::storage_pit, 100, Resources(0, 250, 400, 0), 4, 0xb372, {103,47,117,-1}, 3, true, 98},
	{123, "Slinger", EntityType::barracks, 0, Resources(), 2, 0xffd7, {101,-1,-1,-1}, 1, false, 0},
	{124, "Camel Rider", EntityType::stable, 0, Resources(), 3, 0x63fd, {102,-1,-1,-1}, 1, false, 0},
	{125, "Armored Elephant", EntityType::stable, 150, Resources(0, 1000, 1200, 0), 4, 0xe160, {67,70,103,117}, 4, true, 99},
	{126, "Scythe Chariot", EntityType::stable, 150, Resources(1200, 0, 800, 0), 4, 0x52e5, {67,68,103,34}, 4, true, 100},
};

static const std::vector<TrainRule> trains {
	{EntityType::villager, EntityType::town_center, -1, 1, civ_all},
	{EntityType::melee1, EntityType::barracks, -1, 1, civ_all},
	{EntityType::axeman, EntityType::barracks, 63, 2, civ_all},
	{EntityType::short_swordsman, EntityType::barracks, 64, 3, civ_all},
	{EntityType::broad_swordsman, EntityType::barracks, 65, 3, 0xfbfc},
	{EntityType::long_swordsman, EntityType::barracks, 66, 4, 0x39dc},
	{EntityType::legion, EntityType::barracks, 77, 4, 0x194c},
	{EntityType::slinger, EntityType::barracks, 123, 2, 0xffd7},
	{EntityType::bowman, EntityType::archery_range, -1, 2, civ_all},
	{EntityType::improved_bowman, EntityType::archery_range, 56, 3, 0xff55},
	{EntityType::composite_bowman, EntityType::archery_range, 57, 3, 0xc755},
	{EntityType::chariot_archer, EntityType::archery_range, 59, 3, 0x42ed},
	{EntityType::horse_archer, EntityType::archery_range, 60, 4, 0xefac},
	{EntityType::heavy_horse_archer, EntityType::archery_range, 38, 4, 0xc7a0},
	{EntityType::elephant_archer, EntityType::archery_range, 61, 4, 0x2161},
	{EntityType::scout, EntityType::stable, -1, 2, civ_all},
	{EntityType::chariot, EntityType::stable, 68, 3, 0x52ed},
	{EntityType::scythe_chariot, EntityType::stable, 126, 4, 0x52e5},
	{EntityType::camel_rider, EntityType::stable, 124, 3, 0x63fd},
	{EntityType::cavalry, EntityType::stable, 69, 3, 0xff7e},
	{EntityType::heavy_cavalry, EntityType::stable, 71, 4, 0xef0a},
	{EntityType::cataphract, EntityType::stable, 78, 4, 0x8f08},
	{EntityType::war_elephant, EntityType::stable, 70, 4, 0xe1e1},
	{EntityType::armored_elephant, EntityType::stable, 125, 4, 0xe160},
	{EntityType::hoplite, EntityType::academy, -1, 3, 0xfeff},
	{EntityType::phalanx, EntityType::academy, 73, 4, 0xf4f2},
	{EntityType::centurion, EntityType::academy, 79, 4, 0xb4f2},
	{EntityType::stone_thrower, EntityType::siege_workshop, -1, 3, civ_all},
	{EntityType::catapult, EntityType::siege_workshop, 54, 4, 0x53be},
	{EntityType::heavy_catapult, EntityType::siege_workshop, 36, 4, 0x50be},
	{EntityType::ballista, EntityType::siege_workshop, 58, 4, 0xfa1a},
	{EntityType::helepolis, EntityType::siege_workshop, 27, 4, 0x3a1a},
	{EntityType::priest, EntityType::temple, -1, 3, 0x7fff},
	{EntityType::fishing_ship, EntityType::dock, -1, 1, civ_all},
	{EntityType::trade_ship, EntityType::dock, -1, 1, civ_all},
	{EntityType::transport_ship, EntityType::dock, 1, 2, civ_all},
	{EntityType::scout_ship, EntityType::dock, 3, 2, civ_all},
	{EntityType::war_galley, EntityType::dock, 5, 3, civ_all},
	{EntityType::trireme, EntityType::dock, 7, 4, 0xfddb},
	{EntityType::fire_galley, EntityType::dock, 118, 4, 0x62ac},
};

static const std::vector<BuildRule> builds {
	{EntityType::town_center, 115, 3, civ_all, EntityType::government_center},
	{EntityType::house, -1, 1, civ_all, EntityType::max},
	{EntityType::barracks, 91, 1, civ_all, EntityType::town_center},
	{EntityType::granary, 88, 1, civ_all, EntityType::town_center},
	{EntityType::storage_pit, 89, 1, civ_all, EntityType::town_center},
	{EntityType::dock, 90, 1, civ_all, EntityType::town_center},
	{EntityType::archery_range, 95, 2, civ_all, EntityType::barracks},
	{EntityType::stable, 97, 2, civ_all, EntityType::barracks},
	{EntityType::farm, 26, 2, civ_all, EntityType::market},
	{EntityType::market, 94, 2, civ_all, EntityType::granary},
	{EntityType::academy, 92, 3, 0xfeff, EntityType::stable},
	{EntityType::siege_workshop, 96, 3, civ_all, EntityType::archery_range},
	{EntityType::temple, 98, 3, 0x7fff, EntityType::market},
	{EntityType::government_center, 93, 3, civ_all, EntityType::market},
	{EntityType::watch_tower, 16, 2, civ_all, EntityType::granary},
	{EntityType::sentry_tower, 12, 3, civ_all, EntityType::granary},
	{EntityType::guard_tower, 15, 4, 0xebef, EntityType::granary},
	{EntityType::ballista_tower, 2, 4, 0xe8ef, EntityType::granary},
	{EntityType::wall, 11, 2, civ_all, EntityType::granary},
	{EntityType::stone_wall, 13, 3, civ_all, EntityType::granary},
	{EntityType::fortified_wall, 14, 4, 0x5bef, EntityType::granary},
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
	case 11: return "Enables Small Wall construction";
	case 12: return "Upgrades Watch Tower to Sentry Tower";
	case 13: return "Upgrades Small Wall to Medium Wall";
	case 14: return "Upgrades Medium Wall to Fortified Wall";
	case 15: return "Upgrades Sentry Tower to Guard Tower";
	case 16: return "Enables Watch Tower construction";
	case 18: return "Priests +3 range";
	case 19: return "Priests can convert enemy priests and buildings";
	case 20: return "Priests convert +50% faster";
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
	case 118: return "Enables Fire Galley";
	case 119: return "Priests heal +2x faster";
	case 120: return "Priests sacrifice to instantly convert target";
	case 121: return "Barracks units take 1/2 population";
	case 122: return "+1 pierce armor (total +3)";
	case 123: return "Enables Slinger at Barracks";
	case 124: return "Enables Camel Rider at Stable";
	case 125: return "Upgrades War Elephant to Armored Elephant";
	case 126: return "Upgrades Chariot to Scythe Chariot";
	default: return "";
	}
}

static const char *const civ_bonus_lines[16][3] = {
	{ "Chariot/Ch.Archer +33% HP", "Priests +3 range & LOS", "Gold Miners +20% gather" },
	{ "Academy units +30% speed", "Warships +30% speed", "" },
	{ "Walls & Towers 2x HP", "Stone Miners +20% gather", "Priests recharge faster" },
	{ "Villagers +30% speed", "Archers fire +25% faster", "" },
	{ "All ships -30% cost", "Composite Bow +2 range/LOS", "Farms +60 food" },
	{ "Catapult line 2x HP", "Archers +1 attack", "Warships +4 range & LOS" },
	{ "Elephants -25% cost", "Woodcutters +30% gather", "" },
	{ "Villagers +15 HP (40)", "Farms +250 food (2x)", "Catapults fire +30% faster" },
	{ "Elephants +50% speed", "Hunters +30% gather", "Farms -75 food" },
	{ "Villagers cost 35 food", "Walls 2x HP", "" },
	{ "Cavalry/HorseArch -25% cost", "Ships +30% HP", "Villagers +30% speed" },
	{ "Long Sword & Legion +80 HP", "Towers +2 range & LOS", "Priests -30% cost" },
	{ "Buildings -15% (not Wonder)", "Towers -50% cost", "Swordsmen attack faster" },
	{ "Elephants & Academy +25% HP", "Transports +30% speed", "Fire Galley +25% attack" },
	{ "Villagers 75f, +20% work", "Camel Riders +25% speed", "Free Tribute (0% tax)" },
	{ "Siege units -50% cost", "Non-Priest units +2 LOS", "4x conversion resistance" },
};

const char *civ_bonus_line(unsigned civ, unsigned line) {
	if (civ >= 16 || line >= 3)
		return "";
	return civ_bonus_lines[civ][line];
}

const char *civ_bonus_summary(unsigned civ) {
	static const char *const summaries[16] = {
		"Egyptian: Chariots +33% HP; Priests +3 range/LOS; Gold +20% gather",
		"Greek: Academy units & Warships +30% speed",
		"Babylonian: Walls & Towers 2x HP; Stone +20% gather; Priests faster recharge",
		"Assyrian: Villagers +30% speed; Archers fire +25% faster",
		"Minoan: Ships -30% cost; Composite Bowman +2 range/LOS; Farms +60 food",
		"Hittite: Catapults 2x HP; Archers +1 attack; Warships +4 range/LOS",
		"Phoenician: Elephants -25% cost; Woodcutters +30% gather",
		"Sumerian: Villagers +15 HP; Farms 2x food; Catapults fire +30% faster",
		"Persian: Elephants +50% speed; Hunters +30% gather; Farms -75 food",
		"Shang: Villagers 35 food (-30%); Walls 2x HP",
		"Yamato: Cavalry/Chariot/Horse Archer -25% cost; Ships +30% HP; Villagers +30% speed",
		"Choson: Long Sword/Legion +80 HP; Towers +2 range/LOS; Priests -30% cost",
		"Roman: Buildings -15% cost (not Wonder); Towers -50% cost; Swordsmen attack faster",
		"Carthaginian: Elephants & Academy +25% HP; Transports +30% speed; Fire Galley +25% atk",
		"Palmyran: Villagers 75f, +20% work, +1 armor; Camels +25% speed; Free Tribute",
		"Macedonian: Siege -50% cost; Non-Priests +2 LOS; 4x conversion resistance",
	};
	return civ < 16 ? summaries[civ] : "";
}

static Resources scale_res(Resources r, float mult) {
	r.wood = (unsigned)std::lround(r.wood * mult);
	r.food = (unsigned)std::lround(r.food * mult);
	r.gold = (unsigned)std::lround(r.gold * mult);
	r.stone = (unsigned)std::lround(r.stone * mult);
	return r;
}

static bool is_archer_unit(EntityType t) {
	return t >= EntityType::bowman && t <= EntityType::elephant_archer;
}

static bool is_warship_unit(EntityType t) {
	return t == EntityType::scout_ship || t == EntityType::war_galley
		|| t == EntityType::trireme || t == EntityType::fire_galley;
}

static bool is_catapult_unit(EntityType t) {
	return t == EntityType::stone_thrower || t == EntityType::catapult || t == EntityType::heavy_catapult;
}

static bool is_academy_unit(EntityType t) {
	return t == EntityType::hoplite || t == EntityType::phalanx || t == EntityType::centurion;
}

static bool is_elephant_unit(EntityType t) {
	return t == EntityType::war_elephant || t == EntityType::armored_elephant || t == EntityType::elephant_archer;
}

Resources civ_unit_cost(unsigned civ, EntityType unit) {
	Resources c = entity_info.at((unsigned)unit).cost;
	switch (civ) {
	case 4: // Minoan: ships -30%
		if (is_boat(unit)) return scale_res(c, 0.70f);
		break;
	case 6: // Phoenician: elephants -25%
		if (is_elephant_unit(unit)) return scale_res(c, 0.75f);
		break;
	case 9: // Shang: villagers 35 food
		if (unit == EntityType::villager) { c.food = 35; return c; }
		break;
	case 10: // Yamato: cavalry/scout/chariot/horse archer -25%
		if (unit == EntityType::scout || unit == EntityType::cavalry || unit == EntityType::heavy_cavalry
			|| unit == EntityType::cataphract || unit == EntityType::chariot || unit == EntityType::scythe_chariot
			|| unit == EntityType::horse_archer || unit == EntityType::heavy_horse_archer || unit == EntityType::camel_rider)
			return scale_res(c, 0.75f);
		break;
	case 11: // Choson: priests -30% (0.68x -> 85g)
		if (unit == EntityType::priest) return scale_res(c, 0.68f);
		break;
	case 14: // Palmyran: villagers 75 food (1.5x)
		if (unit == EntityType::villager) { c.food = 75; return c; }
		break;
	case 15: // Macedonian: siege workshop -50%
		if (is_catapult_unit(unit) || unit == EntityType::ballista || unit == EntityType::helepolis)
			return scale_res(c, 0.50f);
		break;
	default:
		break;
	}
	return c;
}

Resources civ_building_cost(unsigned civ, EntityType building) {
	Resources c = entity_info.at((unsigned)building).cost;
	if (civ == 12) { // Roman
		if (is_tower(building))
			return scale_res(c, 0.50f);
		if (building != EntityType::wonder && !is_wall(building))
			return scale_res(c, 0.85f);
	}
	return c;
}

unsigned civ_unit_maxhp(unsigned civ, EntityType type, unsigned base_hp) {
	switch (civ) {
	case 0: // Egyptian: chariots +33% HP
		if (type == EntityType::chariot || type == EntityType::scythe_chariot || type == EntityType::chariot_archer)
			return (unsigned)std::lround(base_hp * 1.33f);
		break;
	case 2: // Babylonian: walls & towers 2x HP
		if (is_wall(type) || is_tower(type))
			return base_hp * 2u;
		break;
	case 5: // Hittite: catapults 2x HP
		if (is_catapult_unit(type))
			return base_hp * 2u;
		break;
	case 7: // Sumerian: villagers +15 HP
		if (is_worker(type))
			return base_hp + 15u;
		break;
	case 9: // Shang: walls 2x HP
		if (is_wall(type))
			return base_hp * 2u;
		break;
	case 10: // Yamato: ships +30% HP
		if (is_boat(type))
			return (unsigned)std::lround(base_hp * 1.30f);
		break;
	case 11: // Choson: Long Swordsman & Legion +80 HP
		if (type == EntityType::long_swordsman || type == EntityType::legion)
			return base_hp + 80u;
		break;
	case 13: // Carthaginian: elephants & academy +25% HP
		if (is_elephant_unit(type) || is_academy_unit(type))
			return (unsigned)std::lround(base_hp * 1.25f);
		break;
	default:
		break;
	}
	return base_hp;
}

float civ_speed_mult(unsigned civ, EntityType type) {
	switch (civ) {
	case 1: // Greek: academy & warships +30%
		if (is_academy_unit(type) || is_warship_unit(type)) return 1.30f;
		break;
	case 3: // Assyrian: villagers +30%
	case 10: // Yamato: villagers +30%
		if (is_worker(type)) return 1.30f;
		break;
	case 8: // Persian: elephants +50%
		if (is_elephant_unit(type)) return 1.50f;
		break;
	case 13: // Carthaginian: transports +30%
		if (type == EntityType::transport_ship) return 1.30f;
		break;
	case 14: // Palmyran: camel riders +25%
		if (type == EntityType::camel_rider) return 1.25f;
		break;
	default:
		break;
	}
	return 1.0f;
}

float civ_gather_mult(unsigned civ, EntityType resource) {
	switch (civ) {
	case 0: // Egyptian: gold +20%
		if (resource == EntityType::gold) return 1.20f;
		break;
	case 2: // Babylonian: stone +20%
		if (resource == EntityType::stone) return 1.20f;
		break;
	case 6: // Phoenician: wood +30%
		if (is_tree(resource)) return 1.30f;
		break;
	case 8: // Persian: hunters +30%
		if (is_huntable(resource)) return 1.30f;
		break;
	case 14: // Palmyran: all villagers work +20% faster
		return 1.20f;
	default:
		break;
	}
	return 1.0f;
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

unsigned civ_farm_food(unsigned civ, const uint32_t *techs) {
	int total = (int)farm_max_food(techs);
	if (civ == 4) total += 60;       // Minoan
	else if (civ == 7) total += 250; // Sumerian
	else if (civ == 8) total -= 75;  // Persian
	return (unsigned)std::max(50, total);
}

unsigned civ_attack_bonus(unsigned civ, EntityType type) {
	if (civ == 5 && is_archer_unit(type)) // Hittite: +1 archer attack
		return 1u;
	if (civ == 13 && type == EntityType::fire_galley) // Carthaginian: +25% fire galley attack
		return 6u;
	return 0u;
}

float civ_reload_mult(unsigned civ, EntityType type) {
	if (civ == 3 && is_archer_unit(type)) // Assyrian: archers fire faster
		return 0.78f;
	if (civ == 7 && is_catapult_unit(type)) // Sumerian: catapults fire faster
		return 0.70f;
	if (civ == 12 && (type == EntityType::short_swordsman || type == EntityType::broad_swordsman
		|| type == EntityType::long_swordsman || type == EntityType::legion)) // Roman: swordsmen attack faster
		return 0.80f;
	return 1.0f;
}

float civ_range_bonus(unsigned civ, EntityType type) {
	if (civ == 0 && type == EntityType::priest) return 3.0f;
	if (civ == 4 && type == EntityType::composite_bowman) return 2.0f;
	if (civ == 5 && is_warship_unit(type)) return 4.0f;
	if (civ == 11 && is_tower(type)) return 2.0f;
	return 0.0f;
}

int civ_los_bonus(unsigned civ, EntityType type) {
	int bonus = 0;
	if (civ == 0 && type == EntityType::priest) bonus += 3;
	if (civ == 4 && type == EntityType::composite_bowman) bonus += 2;
	if (civ == 5 && is_warship_unit(type)) bonus += 4;
	if (civ == 11 && is_tower(type)) bonus += 2;
	if (civ == 15 && !is_building(type) && !is_resource(type) && type != EntityType::priest) bonus += 2;
	return bonus;
}

const std::vector<TechInfo> &all_techs() { return techs; }
const std::vector<TrainRule> &train_rules() { return trains; }

bool trains_units(EntityType building) noexcept {
	for (const TrainRule &rule : trains)
		if (rule.building == building)
			return true;
	return false;
}

const std::vector<BuildRule> &build_rules() { return builds; }

bool civ_allows(uint16_t mask, unsigned civ) {
	if (civ >= 16)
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
	return is_building(t) || is_resource(t) || t == EntityType::bird1 || is_fauna(t) ? 0u : 1u;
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
	if (is_superseded_building(building, techs))
		return false;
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
	if (is_superseded_unit(unit, techs))
		return false;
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
	if (is_superseded_unit(unit, techs))
		return "Replaced by upgrade";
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
	if (is_superseded_building(building, techs))
		return "Replaced by upgrade";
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
	case 125: return from == EntityType::war_elephant ? EntityType::armored_elephant : from;
	case 126: return from == EntityType::chariot ? EntityType::scythe_chariot : from;
	default: return from;
	}
}

EntityType upgrade_building(EntityType from, unsigned tech) {
	switch (tech) {
	case 12: return from == EntityType::watch_tower ? EntityType::sentry_tower : from;
	case 15: return from == EntityType::sentry_tower ? EntityType::guard_tower : from;
	case 2: return from == EntityType::guard_tower ? EntityType::ballista_tower : from;
	case 13: return from == EntityType::wall ? EntityType::stone_wall : from;
	case 14: return from == EntityType::stone_wall ? EntityType::fortified_wall : from;
	default: return from;
	}
}

bool is_superseded_unit(EntityType unit, const uint32_t *techs) {
	if (!techs)
		return false;
	for (const TechInfo &t : all_techs())
		if (tech_known(techs, t.id) && upgrade_unit(unit, t.id) != unit)
			return true;
	return false;
}

bool is_superseded_building(EntityType building, const uint32_t *techs) {
	if (!techs)
		return false;
	for (const TechInfo &t : all_techs())
		if (tech_known(techs, t.id) && upgrade_building(building, t.id) != building)
			return true;
	return false;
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
