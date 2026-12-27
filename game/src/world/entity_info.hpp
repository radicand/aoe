#pragma once

#include <vector>
#include <string>

#include "../legacy/legacy.hpp"
#include "resources.hpp"

namespace aoe {

enum class EntityType {
	town_center,
	barracks,
	house,
	granary,
	storage_pit,
	dock,
	archery_range,
	stable,
	farm,
	market,
	academy,
	siege_workshop,
	temple,
	government_center,
	watch_tower,
	sentry_tower,
	guard_tower,
	ballista_tower,
	wall,
	stone_wall,
	fortified_wall,
	wonder,
	bird1,
	villager,
	worker_wood1,
	worker_wood2,
	worker_gold,
	worker_stone,
	worker_berries,
	worker_fish,
	worker_hunt,
	melee1,
	axeman,
	short_swordsman,
	broad_swordsman,
	long_swordsman,
	legion,
	slinger,
	bowman,
	improved_bowman,
	composite_bowman,
	chariot_archer,
	horse_archer,
	heavy_horse_archer,
	elephant_archer,
	scout,
	chariot,
	cavalry,
	heavy_cavalry,
	cataphract,
	war_elephant,
	camel_rider,
	scythe_chariot,
	armored_elephant,
	hoplite,
	phalanx,
	centurion,
	ballista,
	helepolis,
	stone_thrower,
	catapult,
	heavy_catapult,
	priest,
	fishing_ship,
	trade_ship,
	transport_ship,
	scout_ship,
	war_galley,
	trireme,
	fire_galley,
	gazelle,
	wild_elephant,
	lion,
	alligator,
	berries,
	gold,
	stone,
	desert_tree1,
	desert_tree2,
	desert_tree3,
	desert_tree4,
	grass_tree1,
	grass_tree2,
	grass_tree3,
	grass_tree4,
	dead_tree1,
	dead_tree2,
	fish_shore,
	fish_tuna,
	fish_salmon,
	max,
};

constexpr unsigned farm_base_food = 250;
constexpr unsigned fish_base_food = 250;
constexpr unsigned gazelle_base_food = 150;
constexpr unsigned wild_elephant_base_food = 300;

static inline EntityType desert_tree(unsigned pos) {
	return (EntityType)((unsigned)EntityType::desert_tree1 + pos % 4);
}

static inline EntityType grass_tree(unsigned pos) {
	return (EntityType)((unsigned)EntityType::grass_tree1 + pos % 4);
}

static bool constexpr is_building(EntityType t) {
	return t >= EntityType::town_center && t <= EntityType::wonder;
}

static bool constexpr is_placeable(EntityType t) {
	return t >= EntityType::town_center && t <= EntityType::wonder;
}

static bool constexpr is_fish(EntityType t) {
	return t >= EntityType::fish_shore && t <= EntityType::fish_salmon;
}

static bool constexpr is_resource(EntityType t) {
	return t >= EntityType::berries && t <= EntityType::fish_salmon;
}

static bool constexpr is_worker(EntityType t) {
	return t >= EntityType::villager && t <= EntityType::worker_hunt;
}

static bool constexpr is_fauna(EntityType t) {
	return t >= EntityType::gazelle && t <= EntityType::alligator;
}

static bool constexpr is_huntable(EntityType t) {
	return t == EntityType::gazelle || t == EntityType::wild_elephant;
}

static bool constexpr is_predator(EntityType t) {
	return t == EntityType::lion || t == EntityType::alligator;
}

static bool constexpr is_tree(EntityType t) {
	return t >= EntityType::desert_tree1 && t <= EntityType::dead_tree2;
}

static bool constexpr is_stump(EntityType t) {
	return t == EntityType::dead_tree1 || t == EntityType::dead_tree2;
}

static bool constexpr is_boat(EntityType t) {
	return t >= EntityType::fishing_ship && t <= EntityType::fire_galley;
}

static bool constexpr is_unit(EntityType t) {
	return t >= EntityType::bird1 && t <= EntityType::alligator;
}

static bool constexpr is_tower(EntityType t) {
	return t >= EntityType::watch_tower && t <= EntityType::ballista_tower;
}

static bool constexpr is_wall(EntityType t) {
	return t >= EntityType::wall && t <= EntityType::fortified_wall;
}

enum class EntityIconType {
	building,
	unit,
	resource,
};

struct EntityImgInfo final {
	EntityType type;
	unsigned alive, dying, ii_dying, decaying;
	unsigned attack, ii_attack, attack_follow, moving;
	io::DrsId slp_die, slp_decay, slp_attack, slp_attack_follow, slp_moving, slp_alive;
};

struct EntityInfo final {
	EntityType type;
	float size;
	unsigned hp;
	unsigned atk, atk_bld;
	unsigned icon;
	std::string name;
	Resources cost;
	unsigned build_time;
};

struct EntityStats final {
	EntityType type;
	unsigned hp, maxhp;
	unsigned attack, attack_bld;

	EntityStats(const EntityInfo &i) : type(i.type), hp(i.hp), maxhp(i.hp), attack(i.atk), attack_bld(i.atk_bld) {}
};

extern const std::vector<EntityInfo> entity_info;
extern const std::vector<EntityImgInfo> entity_img_info;

const EntityInfo &info_of(EntityType t);

}
