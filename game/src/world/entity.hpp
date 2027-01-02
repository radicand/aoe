#pragma once

#include <idpool.hpp>
#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "../engine/audio.hpp"

#include "entity_info.hpp"
#include "orders.hpp"

namespace aoe {

enum class EntityState {
	alive,
	dying,
	decaying,
	attack,
	attack_follow,
	moving,
	build_follow,
	build,
};

enum class EntityTaskType {
	move,
	infer, // use context to determine task
	attack,
	train_unit,
	place_building,
	research,
	cancel_train,
	set_rally, // info_value: 1 = set to x,y; 0 = clear
};

/** Max number of units one building can have waiting. Types may be mixed. */
static constexpr unsigned train_queue_max = 15;
/** One spare slot so the queue packs in four 32 bit words on the wire. Slot 0 is always train_type. */
typedef std::array<uint8_t, 16> TrainQueue;

/** What a unit is up to, for the player who owns it. */
enum EntityFlag : uint8_t {
	flag_seeking = 1 << 0,     // found new work by itself and is on the way
	flag_seek_failed = 1 << 1, // ran out of work
	flag_sheltering = 1 << 2,  // running to a tower
	flag_attack_move = 1 << 3,
};

/** Attack-move: where to go and the fight on the way there. */
struct AttackMove final {
	bool active = false;
	bool engaged = false;
	AttackPriority priority = AttackPriority::units_first;
	float x = 0.0f, y = 0.0f;
	float speed_cap = 0.0f, face_angle = 0.0f;
	float from_x = 0.0f, from_y = 0.0f; // where the current fight started
	IdPoolRef ignore = invalid_ref;     // got away or is unreachable
	unsigned ignore_ticks = 0, pause_ticks = 0;
};

class Entity;

class EntityView final {
public:
	IdPoolRef ref;
	EntityType type; // TODO remove this and use stats.type

	unsigned playerid;
	float x, y, angle;

	// TODO add ui info
	unsigned subimage;
	EntityState state;
	bool xflip;

	EntityStats stats;
	unsigned train_left = 0;
	unsigned train_count = 0;
	EntityType train_type = EntityType::villager;
	unsigned research_left = 0;
	unsigned research_id = 0;
	unsigned food_left = 0;
	bool built = true;
	IdPoolRef target_ref = invalid_ref;
	float attack_cd = 0.0f;
	float proj_tx = 0.0f, proj_ty = 0.0f;
	TrainQueue train_queue{};
	bool has_rally = false;
	uint16_t rally_x = 0, rally_y = 0;
	uint8_t flags = 0; // EntityFlag
	uint8_t garrison = 0; // number of villagers in this tower

	EntityView();
	EntityView(const Entity&);
};
class EntityTask final {
public:
	EntityTaskType type;
	IdPoolRef ref1, ref2;
	uint32_t x, y;
	unsigned info_type, info_value;

	// TODO use floating point number x,y
	// move to area
	EntityTask(IdPoolRef ref, uint32_t x, uint32_t y);
	EntityTask(EntityTaskType type, IdPoolRef ref1, IdPoolRef ref2);
	// train unit
	EntityTask(IdPoolRef ref, EntityType t);
	// place building with a villager
	EntityTask(IdPoolRef ref, EntityType building, uint32_t x, uint32_t y);
	static EntityTask research_task(IdPoolRef ref, unsigned tech);
	/** Remove one queued unit. Slots past the end mean the last one. */
	static EntityTask cancel_train_task(IdPoolRef ref, unsigned slot);
	static EntityTask rally_task(IdPoolRef ref, bool set, uint32_t x, uint32_t y);
};

class WorldView;

class Entity final {
public:
	IdPoolRef ref;
	EntityType type;

	unsigned playerid;
	float x, y, angle;

	IdPoolRef target_ref; // if == invalid_ref, use target_x,target_y
	float target_x, target_y;

	float subimage;
	EntityState state;
	bool xflip, autotask;

	EntityStats stats;
	float build_progress;
	float attack_cd = 0.0f;
	float proj_tx = 0.0f, proj_ty = 0.0f;
	uint8_t armor = 0;
	uint8_t pierce_armor = 0;
	float range_bonus = 0.0f;
	float reload_mult = 1.0f;
	uint8_t heal_rate = 4;
	unsigned train_left = 0;
	unsigned train_count = 0;
	EntityType train_type = EntityType::villager;
	TrainQueue train_queue{};
	bool has_rally = false;
	uint16_t rally_x = 0, rally_y = 0;
	unsigned research_left = 0;
	unsigned research_id = 0;
	unsigned food_left = 0;
	bool built = true;
	IdPoolRef trade_dock = invalid_ref;
	IdPoolRef home_dock = invalid_ref;
	uint8_t trade_phase = 0; // 0=idle, 1=to foreign dock, 2=returning home with gold
	uint8_t trade_res = 0;   // 0=wood, 1=food, 2=stone
	uint16_t trade_gold = 0;
	std::vector<std::pair<int, int>> path;
	size_t path_i = 0;
	float path_gx = 0, path_gy = 0;
	std::vector<Entity> cargo;
	bool unload_pending = false;
	float unload_x = 0.0f, unload_y = 0.0f;
	IdPoolRef embark_target = invalid_ref;
	uint8_t build_path_backoff = 0;
	uint8_t build_path_fails = 0;
	IdPoolRef stand_ref = invalid_ref; // building for which target_x,target_y is a reserved spot to attack from
	uint8_t stand_wait = 0;
	// group orders
	AttackMove attack_move;
	float speed_cap = 0.0f; // only while moving, 0 = no limit
	bool has_face = false; // turn to face_angle on arrival
	float face_angle = 0.0f;
	// villagers
	IdPoolRef job_ref = invalid_ref; // last resource, farm or building they worked on
	EntityType job_type = EntityType::max;
	bool seeking = false, seek_failed = false;
	IdPoolRef shelter_target = invalid_ref;
	unsigned shelter_grace = 0; // ticks during which they don't flee by themselves
	// only used by clients, see EntityView
	uint8_t flags = 0, garrison = 0;

	Entity(IdPoolRef ref);
	Entity(IdPoolRef ref, EntityType type, unsigned playerid, float x, float y, float angle=0.0f, EntityState state=EntityState::alive);
	// resource only
	Entity(IdPoolRef ref, EntityType type, float x, float y, unsigned subimage);

	Entity(const EntityView &ev);

	friend bool operator<(const Entity &lhs, const Entity &rhs) noexcept {
		return lhs.ref < rhs.ref;
	}

	friend bool operator==(const Entity &lhs, const EntityType type) noexcept {
		return lhs.is_type(type);
	}

	friend bool operator==(const Entity &lhs, unsigned playerid) noexcept {
		return lhs.playerid == playerid;
	}

	constexpr bool is_type(EntityType type) const noexcept {
		if (this->type == type)
			return true;

		if (is_resource(type)) {
			if (is_tree(type) && is_tree(this->type))
				return true;
		}

		return false;
	}

	bool is_building() const {
		return aoe::is_building(type);
	}

	unsigned transport_capacity(bool heavy_transport = false) const noexcept {
		if (type != EntityType::transport_ship)
			return 0u;
		return heavy_transport ? 10u : 5u;
	}

	bool die() noexcept;
	void decay() noexcept;

	bool tick(WorldView&) noexcept;
	bool hit(WorldView&, Entity &aggressor) noexcept;

	unsigned get_atk(const EntityStats &stats) noexcept;

	constexpr bool is_attacking() const noexcept {
		return state == EntityState::attack || state == EntityState::attack_follow;
	}

	constexpr bool is_alive() const noexcept {
		return state != EntityState::dying && state != EntityState::decaying;
	}

	constexpr bool is_harvestable_carcass() const noexcept {
		return is_huntable(type) && state == EntityState::decaying && food_left > 0;
	}

	/** Type of a queued unit, only valid for buildings and slot < train_count. */
	EntityType queued_type(unsigned slot) const noexcept {
		return slot ? (EntityType)train_queue[slot] : train_type;
	}
	/** Number of queued units of type \a t. */
	unsigned queued_count(EntityType t) const noexcept;
	void queue_push(EntityType t) noexcept;
	void queue_erase(unsigned slot) noexcept;

	bool task_cancel(bool user=false) noexcept;
	/** Forget attack-move and shelter, for when the player has other plans. */
	void clear_orders() noexcept;

	bool task_move(float x, float y) noexcept;
	bool task_attack(Entity&) noexcept;
	bool task_farm(Entity &farm) noexcept;
	bool task_build(Entity &building, float x, float y) noexcept;
	/** ensure specified type can be trained at this entity. */
	bool task_train_unit(EntityType) noexcept;
	void upgrade_to(EntityType type);

	std::optional<SfxId> sfxtick() noexcept;
	const EntityImgInfo &img_info() const;

	bool imgtick(unsigned n) noexcept;
	bool in_range(const Entity&) const noexcept;
	bool in_strike_range(const Entity&) const noexcept;
private:
	void reset_anim() noexcept;
	bool set_state(EntityState) noexcept;
	bool try_state(EntityState) noexcept;
	bool move(WorldView&) noexcept;
	bool attack(WorldView&) noexcept;
	bool melee_siege(const Entity &building) const noexcept;
	bool attack_building(WorldView&, Entity &building, bool &handled) noexcept;
	bool plan_path(WorldView&) noexcept;

	/* Compute facing angle and return euclidean distance. */
	float lookat(float x, float y) noexcept;

	void set_type(EntityType type, bool resethp=false);
};


}
