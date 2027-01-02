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

enum class AiPhase : uint8_t { opening, feudal_expand, midgame_war, lategame_conquest };
enum class SquadState : uint8_t { staging, defending, attacking, retreating };

struct AiEnemyComp {
	unsigned infantry = 0, archers = 0, cavalry = 0, elephants = 0, siege = 0, priests = 0, towers = 0;
};

struct AiState {
	AiPhase phase = AiPhase::opening;
	SquadState squad_state = SquadState::staging;

	unsigned tick_wait = 0;
	unsigned macro_cycle = 0;

	float home_x = 0.f, home_y = 0.f;
	bool has_home = false;

	// Fog-fair scouting & spotted enemy intelligence
	IdPoolRef scout_ref = invalid_ref;
	unsigned scout_wp_idx = 0;
	unsigned gather_search_idx = 0;
	bool has_known_enemy = false;
	bool has_enemy_wonder = false;
	float enemy_x = 0.f, enemy_y = 0.f;
	unsigned enemy_pid = 0;
	uint64_t enemy_seen_tick = 0;
	AiEnemyComp observed_enemy;

	// Human-fair defense reaction delay & squad wave tracking
	uint64_t threat_detected_tick = 0;
	float threat_x = 0.f, threat_y = 0.f;
	unsigned wave_launch_size = 0;
	uint64_t wave_launch_tick = 0;
	uint64_t last_wave_end_tick = 0;

	// Per-cycle entity caches
	std::vector<IdPoolRef> workers;
	std::vector<IdPoolRef> military;
	std::vector<IdPoolRef> prod_buildings;
};

class Player final {
public:
	PlayerSetting init;
	Resources res;
	PlayerAchievements achievements;
private:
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
	// villagers, can be changed by the player
	bool smart_seek = true;
	bool auto_shelter = false;

	// TODO add std::optional<AI> ai;

	// ai stuff
	AiState ai;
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

	void tick(WorldView&, unsigned playerid);

	/** see world/save.cpp */
	void serialize(SaveIO &io);
private:
	void ai_perceive(WorldView &wv, unsigned pid);
	void ai_tactics(WorldView &wv, unsigned pid, unsigned &budget);
	void ai_scout(WorldView &wv, unsigned pid, unsigned &budget);
	void ai_economy(WorldView &wv, unsigned pid, unsigned &budget);
	void ai_macro(WorldView &wv, unsigned pid, unsigned &budget);
	void ai_train(WorldView &wv, unsigned pid, unsigned &budget);
	void ai_gather(WorldView &wv, unsigned n, EntityType type, unsigned &budget);
	void tick_autotask(WorldView&);
};

class PlayerView final {
public:
	PlayerSetting init;
	Resources res;
	uint32_t military = 0;
	int32_t economy = 0;
	uint32_t religion = 0;
	uint32_t technology = 0;
	int64_t score = 0;
	uint32_t kills = 0;
	uint32_t losses = 0;
	uint32_t razings = 0;
	uint32_t food_total = 0;
	uint32_t wood_total = 0;
	uint32_t stone_total = 0;
	uint32_t gold_total = 0;
	uint16_t military_size = 0;
	uint16_t villagers = 0;
	uint16_t units = 0;
	uint16_t conversions = 0;
	uint16_t temples = 0;
	uint16_t wonders = 0;
	uint16_t technologies = 0;
	unsigned index = 0;
	unsigned age = 1;
	unsigned pop = 0;
	unsigned pop_cap = 0;
	uint32_t techs[4] = {};
	bool steroids = false;
	bool explored = false;
	bool no_fog = false;
	bool alive = true;
	bool smart_seek = true;
	bool auto_shelter = true;
	bool resigned = false;
	bool most_technologies = false;
	bool bronze_first = false;
	bool iron_first = false;

	PlayerView(const PlayerSetting &ps) : init(ps), res(ps.res) {}
};

struct TimelinePlayerPoint {
	uint16_t pop = 0;
	uint16_t military = 0;
	uint16_t workers = 0;
	int32_t score = 0;
	uint8_t age = 1;
	bool alive = true;
};

struct TimelineSample {
	uint32_t tick = 0;
	std::vector<TimelinePlayerPoint> players; // indexed by playerid (0=gaia unused)
};

enum class TimelineEventKind : uint8_t {
	age_tool,
	age_bronze,
	age_iron,
	wonder_done,
	defeated,
};

struct TimelineEvent {
	uint32_t tick = 0;
	uint8_t playerid = 0;
	TimelineEventKind kind = TimelineEventKind::age_tool;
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
struct ConversionEvent {
	float x, y;
	unsigned old_pid, new_pid;
};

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
	std::vector<EntityView> buildings_completed;
	std::vector<ConversionEvent> entities_converted;
	// no IdPool as we have no control over IdPoolRefs: the server does
	std::set<Particle> particles;
	std::set<IdPoolRef> particles_spawned;
	unsigned modflags, ticks;
	unsigned team_won;
	std::atomic<unsigned> local_player;
	std::vector<TimelineSample> timeline;
	std::vector<TimelineEvent> timeline_events;
	uint32_t last_timeline_tick = 0;
	std::vector<uint8_t> last_timeline_age;
	std::vector<bool> last_timeline_alive;
	friend GameView;
	friend LocalClient;
public:
	std::atomic<bool> running;

	Game();

	void tick(unsigned n);
	void set_local_player(unsigned idx) noexcept { local_player.store(idx, std::memory_order_relaxed); }

	void resize(const ScenarioSettings &scn);
	/** Load or save the timeline, see world/save.cpp */
	void serialize_history(SaveIO &io);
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
	void record_timeline_locked(bool force);
	void imgtick(unsigned n);
};

class GameView final {
public:
	Terrain t;
	std::set<Entity> entities;
	std::set<IdPoolRef> entities_spawned;
	std::vector<EntityView> entities_killed;
	std::vector<EntityView> buildings_completed;
	std::vector<ConversionEvent> entities_converted;
	std::set<Particle> particles;
	std::set<IdPoolRef> particles_spawned;
	std::vector<PlayerView> players;
	std::vector<unsigned> players_died;
	std::vector<TimelineSample> timeline;
	std::vector<TimelineEvent> timeline_events;
	unsigned ticks; // animation clock
	unsigned team_won = 0;

	GameView();

	bool try_read(Game&, bool reset=true);

	Entity *try_get(IdPoolRef) noexcept;
	Entity &get(IdPoolRef);
};

}
