#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "entity_info.hpp"

namespace aoe {

/** True if units can be trained in buildings of this type. */
bool trains_units(EntityType building) noexcept;

static constexpr unsigned tech_count = 128;
static constexpr uint16_t civ_all = 0xffff;

struct TechInfo final {
	unsigned id;
	const char *name;
	EntityType building;
	unsigned seconds;
	Resources cost;
	unsigned age;
	uint16_t civs;
	int prereq[4];
	unsigned req;
	bool researchable;
	unsigned icon;
};

struct TrainRule final {
	EntityType unit;
	EntityType building;
	int tech;
	unsigned age;
	uint16_t civs;
};

struct BuildRule final {
	EntityType building;
	int tech;
	unsigned age;
	uint16_t civs;
	EntityType requires_building;
};

const TechInfo *tech_info(unsigned id);
const char *tech_description(unsigned id);
unsigned farm_max_food(const uint32_t *techs);
const char *civ_bonus_summary(unsigned civ);
const char *civ_bonus_line(unsigned civ, unsigned line);
Resources civ_unit_cost(unsigned civ, EntityType unit);
Resources civ_building_cost(unsigned civ, EntityType building);
unsigned civ_unit_maxhp(unsigned civ, EntityType type, unsigned base_hp);
float civ_speed_mult(unsigned civ, EntityType type);
float civ_gather_mult(unsigned civ, EntityType resource);
unsigned civ_farm_food(unsigned civ, const uint32_t *techs);
unsigned civ_attack_bonus(unsigned civ, EntityType type);
float civ_reload_mult(unsigned civ, EntityType type);
float civ_range_bonus(unsigned civ, EntityType type);
int civ_los_bonus(unsigned civ, EntityType type);
const std::vector<TechInfo> &all_techs();
const std::vector<TrainRule> &train_rules();
const std::vector<BuildRule> &build_rules();

bool civ_allows(uint16_t mask, unsigned civ);
bool tech_known(const uint32_t *techs, unsigned id);
void tech_set(uint32_t *techs, unsigned id);
void tech_clear_all(uint32_t *techs);

unsigned housing_of(EntityType t);
unsigned pop_of(EntityType t);

bool can_build(unsigned civ, unsigned age, const uint32_t *techs, EntityType building, bool has_required);
bool can_train(unsigned civ, unsigned age, const uint32_t *techs, EntityType building, EntityType unit);
bool can_research(unsigned civ, unsigned age, const uint32_t *techs, EntityType building, unsigned tech);
const char *research_block(unsigned civ, unsigned age, const uint32_t *techs, EntityType building, unsigned tech);
const char *train_block(unsigned civ, unsigned age, const uint32_t *techs, EntityType building, EntityType unit, unsigned pop, unsigned pop_cap);
const char *build_block(unsigned civ, unsigned age, const uint32_t *techs, EntityType building, bool has_required);

EntityType upgrade_unit(EntityType from, unsigned tech);
EntityType upgrade_building(EntityType from, unsigned tech);
bool is_superseded_unit(EntityType unit, const uint32_t *techs);
bool is_superseded_building(EntityType building, const uint32_t *techs);
unsigned age_tech(unsigned age);
void start_techs(uint32_t *techs, unsigned age, bool all, unsigned civ);

}
