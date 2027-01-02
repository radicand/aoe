#pragma once

#include <idpool.hpp>
#include <cstdint>
#include <vector>

#include "entity_info.hpp"
#include "formation.hpp"

namespace aoe {

/** What units on attack-move go for first. */
enum class AttackPriority : uint8_t {
	units_first,
	buildings_first,
	any,
	max,
};

enum class GroupOrderType : uint8_t {
	move,
	attack_move,
	shelter,    // refs: villagers, empty = all of them
	ungarrison, // refs: towers, empty = all of them
	settings,   // flags: seek_flag | shelter_flag
	max,
};

/** One order for many units at once. */
struct GroupOrder final {
	static constexpr uint8_t match_speed_flag = 1; // move in a line at the speed of the slowest unit
	static constexpr uint8_t seek_flag = 1, shelter_flag = 2;
	static constexpr unsigned max_refs = 2000;

	GroupOrderType type = GroupOrderType::move;
	unsigned player = 0;
	FormationMode formation = FormationMode::line;
	AttackPriority priority = AttackPriority::units_first;
	uint8_t flags = 0;
	unsigned x = 0, y = 0;
	std::vector<IdPoolRef> refs;
};

static constexpr unsigned garrison_capacity = 10;
/** Distance in tiles at which enemy soldiers scare villagers into a tower. */
static constexpr float threat_radius = 6.0f;
/** Villagers only flee to towers that are at most this far away. */
static constexpr float auto_shelter_range = 20.0f;
/** Distance in tiles to look for more of the same resource. */
static constexpr float smart_seek_radius = 16.0f;
static constexpr float attack_move_leash = 4.0f; // on top of the distance at which targets are noticed

const char *priority_name(AttackPriority p) noexcept;
bool is_combat_unit(EntityType t) noexcept;
/** Distance at which an idle or attack-moving unit notices enemies, without bonuses. */
float aggro_radius(EntityType t) noexcept;
/** Lower is better. */
unsigned target_rank(AttackPriority p, EntityType target) noexcept;

}
