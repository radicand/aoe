#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "entity_info.hpp"

namespace aoe {

static constexpr unsigned tech_count = 118;
static constexpr uint16_t civ_all = 0x0fff;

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
unsigned age_tech(unsigned age);
void start_techs(uint32_t *techs, unsigned age, bool all, unsigned civ);

}
