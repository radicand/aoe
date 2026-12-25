#pragma once

#include <cstdint>

#include <atomic>
#include <string>
#include <vector>
#include <optional>
#include <map>

#include <mutex>
#include <set>

#include "world/terrain.hpp"

#include <idpool.hpp>

#include "world/entity_info.hpp"
#include "world/particle.hpp"
#include "world/resources.hpp"

#include "world/game/game_settings.hpp"
#include "world/entity.hpp"

#include "engine/audio.hpp"

namespace aoe {

extern std::map<EntityType, SfxId> spawn_sfx;

class PlayerAchievements final {
public:
	// too lazy to check if smaller types will fit, this should be fine.
	uint32_t kills, losses, razings;
	size_t military_size;
	uint32_t military_score;

	uint64_t food, wood, stone, gold;
	int64_t tribute;
	size_t villager_count, unit_count;
	size_t explored_tiles, explored_max;
	int32_t economy_score;

	uint32_t conversions, converted;
	uint32_t temples, ruins, artifacts;
	uint32_t religion_score;

	unsigned technologies;
	bool most_technologies;
	bool bronze_first, iron_first;
	uint32_t technology_score;

	unsigned wonders;
	unsigned char age;

	bool alive;
	int64_t score;

	int64_t recompute() noexcept;
};

class PlayerView;

class Player final {
public:
	PlayerSetting init;
	Resources res;
private:
	PlayerAchievements achievements;
	std::set<IdPoolRef> entities;
public:
	uint64_t explored_max;
	bool alive;
	PlayerType type;
	unsigned age = 1;
	unsigned pop = 0;
	unsigned pop_cap = 0;
	uint32_t techs[4] = {};
	bool steroids = false;
	bool explored = false;
	bool no_fog = false;
	bool priest_speed = false;
	bool chariot_speed = false;
	// TODO add std::optional<AI> ai;

	// ai stuff
	std::vector<IdPoolRef> ai_workers;
	unsigned ai_wait = 0;
	unsigned ai_tick_wait = 0;
	unsigned autotask_wait = 0;

	static constexpr unsigned gaia = 0;

	Player(const PlayerSetting&, size_t explored_max);

	PlayerView view() const noexcept;

	PlayerAchievements get_score() noexcept;

	bool has_entities() const noexcept {
		return !entities.empty();
	}

	void killed_unit();
	void killed_building();
	void lost_entity(IdPoolRef, bool update_score=true);
	void new_entity(Entity&);

	void tick(WorldView&);
private:
	void ai_gather(WorldView &wv, unsigned n, EntityType type, unsigned &budget);
	void ai_manage(WorldView &wv);
	void tick_autotask(WorldView&);
};

class PlayerView final {
public:
	PlayerSetting init;
	Resources res;
	uint32_t military;
	int64_t score;
	unsigned index = 0;
	unsigned age;
	unsigned pop = 0;
	unsigned pop_cap = 0;
	uint32_t techs[4] = {};
	bool steroids = false;
	bool explored = false;
	bool no_fog = false;
	bool alive;
	bool resigned;

	PlayerView(const PlayerSetting &ps) : init(ps), res(ps.res), military(0), score(0), age(1), alive(true), resigned(false) {}
};

class GameView;
struct NetPlayerScore;
class LocalClient;

enum class GameMod {
	terrain = 1 << 0,
	entities = 1 << 1,
	players = 1 << 2,
	particles = 1 << 3,
};

/**
 * Client side game state. Some vars are duplicated from World,
 * but may be slightly altered as the client has little control over their internal state.
 */
class Game final {
	std::mutex m;
	Terrain t;
	std::vector<PlayerView> players;
	// no IdPool as we have no control over IdPoolRefs: the server does
	std::set<Entity> entities;
	std::set<IdPoolRef> active_refs;
	std::set<IdPoolRef> dirty_refs;
	std::set<IdPoolRef> killed_refs;
	bool entities_full_sync;
	std::set<IdPoolRef> entities_spawned;
	std::vector<EntityView> entities_killed;
	// no IdPool as we have no control over IdPoolRefs: the server does
	std::set<Particle> particles;
	std::set<IdPoolRef> particles_spawned;
	unsigned modflags, ticks;
	unsigned team_won;
	std::atomic<unsigned> local_player;
	friend GameView;
	friend LocalClient;
public:
	std::atomic<bool> running;

	Game();

	void tick(unsigned n);
	void set_local_player(unsigned idx) noexcept { local_player.store(idx, std::memory_order_relaxed); }

	void resize(const ScenarioSettings &scn);
	void terrain_create();
	void terrain_set(const std::vector<uint16_t> &tiles, const std::vector<uint8_t> &hmap, unsigned x, unsigned y, unsigned w, unsigned h);

	void set_players(const std::vector<PlayerSetting>&);
	void set_player_score(unsigned idx, const NetPlayerScore&);
	void set_player_resources(unsigned idx, const Resources &res);
	void set_player_status(unsigned idx, const PlayerView &status);

	void player_died(unsigned);

	void entity_add(const EntityView &ev);
	void entity_spawn(const EntityView &ev);
	bool entity_kill(IdPoolRef);
	void entity_update(const EntityView &ev);
	void entities_update_batch(const std::vector<EntityView> &evs);

	void entities_set(std::set<Entity> &&ent);

	void particle_spawn(const Particle &p);

	void gameover(unsigned team) noexcept;
	unsigned winning_team() noexcept;

	std::optional<PlayerView> try_pv(unsigned);
	PlayerView pv(unsigned);
private:
	void entity_update_locked(const EntityView &ev);
	void imgtick(unsigned n);
};

class GameView final {
public:
	Terrain t;
	std::set<Entity> entities;
	std::set<IdPoolRef> entities_spawned;
	std::vector<EntityView> entities_killed;
	std::set<Particle> particles;
	std::set<IdPoolRef> particles_spawned;
	std::vector<PlayerView> players;
	std::vector<unsigned> players_died;
	unsigned ticks; // animation clock

	GameView();

	bool try_read(Game&, bool reset=true);

	Entity *try_get(IdPoolRef) noexcept;
	Entity &get(IdPoolRef);
};

}
