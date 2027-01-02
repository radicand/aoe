#pragma once

/*
 * Define network protocol application layer and low level server/client infrastructure.
 */

#include "../net/net.hpp"

#include <mutex>
#include <deque>
#include <vector>
#include <cstdint>
#include <thread>
#include <variant>
#include <optional>
#include <condition_variable>

#include "game.hpp"
#include "debug.hpp"

#include <idpool.hpp>

#if _WIN32
#include <wepoll.h>
#endif

#include "net/protocol.hpp"
#include "net/netpkg.hpp"
#include "net/transport.hpp"

#include "net/clientinfo.hpp"

#include "world/world.hpp"
#include "world/save.hpp"

#include "async.hpp"

#include <chrono>
#include <functional>
#include <future>
#include <memory>

namespace aoe {

typedef std::lock_guard<std::mutex> lock; // easier to read

static_assert(sizeof(int) >= sizeof(int32_t));
/*
 * Simple wrapper to make peers uniquely identifiable without leaking the ip
 * address and using a fixed width identifier to reduce network bandwidth.
 */
class SocketRef final {
public:
	IdPoolRef ref;
	SOCKET sock;

	SocketRef(IdPoolRef ref, SOCKET sock) : ref(ref), sock(sock) {}
};

class WorldEvent final {
public:
	IdPoolRef src; /** ref to peer that created this event. invalid_ref if from the server itself. */
	WorldEventType type;
	std::variant<std::nullopt_t, IdPoolRef, Entity, EventCameraMove, EntityTask, GroupOrder, NetGamespeedControl, EventChat, EventSandbox> data;

	template<class... Args> WorldEvent(IdPoolRef src, WorldEventType type, Args&&... data) : src(src), type(type), data(data...) {}
};

class World;

void apply_player_bonuses(Entity &e, const Player &p, bool preserve_hp_ratio) noexcept;
bool near_building_edge(const Entity &unit, const Entity &bld);

/* Used for entity to query world info. */
class WorldView final {
	World &w;
public:
	WorldView(World &w) : w(w) {}

	Entity &at(IdPoolRef);
	Entity *try_get(IdPoolRef);
	Entity *try_get_alive(float x, float y, EntityType);
	Entity *nearest_gather(float x, float y, EntityType, EntityType mover, float max_dist = 1.0e9f, IdPoolRef ignore = invalid_ref, IdPoolRef exclude_target = invalid_ref, float *out_sx = nullptr, float *out_sy = nullptr);
	Entity *nearest_spotted_gather(float x, float y, EntityType, EntityType mover, const std::set<IdPoolRef> &own_entities, float los_radius);
	/** Send a villager or fishing ship to a resource, where sx,sy is its place to stand. */
	bool assign_gatherer(Entity &gatherer, Entity &resource, float sx, float sy);
	/** Closest own farm with food where nobody is working. */
	Entity *nearest_farm(const Entity &worker, float max_dist);
	bool farm_taken(const Entity &farm, IdPoolRef ignore) const;
	/** Returns true if the villager runs to a tower instead of fighting back. */
	bool try_shelter(Entity &villager, const Entity &aggressor);
	void mark_dirty(IdPoolRef ref);
	bool try_convert(Entity&, Entity &aggressor);
	void collect(unsigned player, const Resources &res);
	unsigned map_w() const;
	unsigned map_h() const;
	Terrain &terrain();
	uint16_t tile_at(unsigned x, unsigned y);
	bool building_at(int x, int y) const;
	bool resource_at(int x, int y) const;
	float move_speed(const Entity&) const;
	void order(const EntityTask &task);
	unsigned age_buildings(unsigned player, unsigned age) const;
	bool owns_building(unsigned player, EntityType type) const;
	bool placing_building(unsigned player, EntityType type) const;
	bool unit_on(int x, int y, IdPoolRef ignore) const;
	bool unit_marked(int x, int y, IdPoolRef ignore) const;
	bool unit_claims(int x, int y, IdPoolRef ignore) const;
	bool unit_space_free(float x, float y, EntityType mover, IdPoolRef ignore, bool include_targets = false, float spacing = 0.9f) const;
	bool find_free_spot(float x, float y, EntityType mover, IdPoolRef ignore, float &ox, float &oy) const;
	uint64_t ticks() const;
	unsigned pop_limit() const;
	unsigned difficulty() const;
	bool is_enemy(unsigned pid, unsigned other_pid) const;
	Entity *enemy_wonder(unsigned pid) const;
	Entity *nearest_unfinished_building(unsigned pid, float x, float y, float max_dist, EntityType mover, IdPoolRef ignore, float &out_sx, float &out_sy, IdPoolRef exclude = invalid_ref);
	Entity *nearest_enemy(unsigned pid, float x, float y, float max_dist, bool units_only = false, bool buildings_only = false) const;
	unsigned count_enemies_near(unsigned pid, float x, float y, float radius, float &out_cx, float &out_cy, bool military_only = false) const;
	Entity *nearest_spotted_enemy(unsigned pid, const std::set<IdPoolRef> &own_entities, float los_radius, struct AiEnemyComp &out_comp) const;
	unsigned count_resources_near(EntityType type, float x, float y, float radius) const;
};

class IServer;
class Server;

struct PendingProjectile {
	IdPoolRef shooter_ref;
	EntityType shooter_type;
	unsigned shooter_pid;
	unsigned attack_unit;
	unsigned attack_bld;
	IdPoolRef target_ref;
	float tx, ty;
	unsigned ticks_left;
};

class World final {
	std::mutex m, m_events;
	Terrain t;
	IdPool<Entity> entities;
	std::vector<uint8_t> unit_tiles;
	std::vector<IdPoolRef> alive_units;
	std::set<IdPoolRef> dirty_entities, spawned_entities, died_entities, killed_entities;
	std::vector<PendingProjectile> pending_projectiles;
	std::vector<std::pair<IdPoolRef, IdPoolRef>> entering; // villagers that reached their tower
	std::vector<IdPoolRef> converted_towers;
	std::vector<uint8_t> has_tower; // for each player
	IdPool<Particle> particles;
	std::set<IdPoolRef> spawned_particles;
	std::vector<Player> players;
	std::vector<PlayerAchievements> player_achievements;
	std::deque<WorldEvent> events_in, events_out;
	std::map<IdPoolRef, NetCamSet> views; // display area for each peer
	std::set<unsigned> resources_out;
	std::vector<std::vector<uint8_t>> player_fog;
	bool fog_dirty = false;
	std::map<IdPoolRef, std::set<IdPoolRef>> peer_visible_enemies;
	std::map<IdPoolRef, unsigned> particle_owner;
	IServer *s;
	bool gameover;
	uint64_t ticks = 0;
	bool restored = false; // continue a saved game
	friend WorldView;
public:
	ScenarioSettings scn;
	std::atomic<unsigned> logic_gamespeed;
	std::atomic<bool> running;

	static constexpr double gamespeed_max = 2.0;
	static constexpr double gamespeed_min = 0.5;
	static constexpr double gamespeed_step = 0.25;

	World();

	void load_scn(const ScenarioSettings &scn);
	void load_sp_players();

	/** Load or save the whole match, see world/save.cpp. Load before calling eventloop. */
	void serialize(SaveIO &io);
	bool is_restored() const noexcept { return restored; }
	bool over();

	NetTerrainMod fetch_terrain(int x, int y, unsigned &w, unsigned &h);

	void eventloop(IServer &s, UI_TaskInfo *info);

	template<class... Args> void add_event(IdPoolRef src, WorldEventType type, Args&&... data) {
		std::lock_guard<std::mutex> lk(m_events);
		events_in.emplace_back(src, type, data...);
	}

	int non_gaia_players() const noexcept { return this->players.size() - first_player_idx; }

	unsigned player_count() const noexcept { return (unsigned)players.size(); }
	Player &player_at(unsigned i) { return players.at(i); }
	void mark_resources(unsigned player) { resources_out.emplace(player); }
	void cheat_win(unsigned player);
	void cheat_resign(unsigned player);
	void cheat_kill_enemies(unsigned player);
	bool has_building(unsigned player, EntityType type) const;
	unsigned age_building_count(unsigned player, unsigned age) const;
	bool can_train_unit(const Player &p, EntityType building, EntityType unit) const;
	std::optional<unsigned> ref2idx(IdPoolRef) const noexcept;

	void create_terrain();
	void create_players();
	void create_entities();
private:
	void startup(UI_TaskInfo *info);
	void send_initial_player_data(unsigned i, PlayerSetting &p);
	void sanitize_player_settings(Server&);

	IdPoolRef add_building(EntityType t, unsigned player, int x, int y, bool constructing=false);
	void add_unit(EntityType t, unsigned player, float x, float y);
	void add_unit(EntityType t, unsigned player, float x, float y, float angle, EntityState state=EntityState::alive);
	void add_resource(EntityType t, float x, float y, unsigned subimage);
	void add_berries(float x, float y);
	void add_gold(float x, float y);
	void add_stone(float x, float y);

	IdPoolRef spawn_unit(EntityType t, unsigned player, float x, float y);
	IdPoolRef spawn_unit(EntityType t, unsigned player, float x, float y, float angle);
	void spawn_particle(ParticleType t, float x, float y, unsigned owner = Player::gaia);

	bool is_ally(unsigned pid, unsigned other_pid) const noexcept;
	void refresh_player_fog();
	uint8_t fog_at(unsigned pid, float x, float y) const noexcept;
	bool is_enemy_non_building(unsigned pid, const Entity &ent) const noexcept;
	bool can_peer_see_entity(unsigned pid, const Entity &ent) const noexcept;
	EntityView filter_entity_view(unsigned pid, const Entity &ent) const noexcept;
	void for_each_mp_peer(const std::function<void(Server&, IdPoolRef, const Peer&, unsigned)> &fn);
	void send_entity_updates_to_peer(Server &ss, const Peer &peer, const std::vector<EntityView> &evs);

	void tick();
	void tick_entities();
	void tick_particles();
	void tick_players();
	void pump_events();
	void push_events();

	void push_entities();
	void push_particles();
	void refresh_achievements();
	void push_scores();
	void push_resources();

	void cam_move(WorldEvent&);

	unsigned set_gamespeed(int v);
	void gamespeed_control(WorldEvent&);
	void push_gamespeed_control(WorldEvent&);

	void send_gameticks(unsigned);

	bool single_team() const noexcept;

	void stop(unsigned);

	void entity_kill(WorldEvent &ev);
	void entity_task(WorldEvent &ev);
	// see world/orders.cpp
	void group_order(WorldEvent &ev);
	void move_formation(std::vector<Entity*> &units, const GroupOrder &o);
	bool boat_can_reach(const Entity &boat, const Entity &target);
	Entity *find_enemy(const Entity &unit, float radius, AttackPriority priority, IdPoolRef ignore);
	void tick_attack_move(Entity &unit, bool &dirty);
	void announce_entity(Entity &ent);
	bool has_threat(unsigned player, float x, float y, float radius) const;
	bool send_to_shelter(Entity &villager, float max_dist, IdPoolRef only = invalid_ref);
	void tick_shelter(Entity &villager, bool &dirty);
	void garrison_arrivals();
	void eject_garrison(Entity &tower);
	void resume_work(Entity &villager);
	void chat_event(WorldEvent&);
	void sandbox_event(WorldEvent&);
	void refresh_player(unsigned player);
	void refresh_techs(unsigned player);
	IdPoolRef spawn_beside(EntityType t, unsigned player, float x, float y);
	void send_to_rally(IdPoolRef ref, unsigned x, unsigned y);

	void nuke_ref(IdPoolRef);

	bool controls_player(IdPoolRef src, unsigned pid);

	void save_scores();
	void send_scores();

	void send_resources();

	void send_player(IdPoolRef ref, NetPkg &pkg);
	void send_player(unsigned i, NetPkg &pkg);
};

class IServer {
private:
	std::condition_variable cv_active;
	std::mutex lk_active;
	bool m_active;
public:
	IServer();
	virtual ~IServer() = default;

	bool active() noexcept;
	void set_active(bool v);
	void wait_active(bool exp);

	virtual bool is_running() const noexcept =0;
	virtual void close() =0;

	virtual void broadcast(NetPkg &pkg, bool include_host=true) =0;
	virtual void broadcast_entity_updates(const std::vector<EntityView> &evs) {
		NetPkg pkg;
		for (const EntityView &ev : evs) {
			pkg.set_entity_update(ev);
			broadcast(pkg);
		}
	}
};

class Server final : public ServerSocketController, public IServer {
	ServerSocket s;
	std::atomic<bool> m_running;
	std::mutex m_peers;
	uint16_t port, protocol;
	std::map<Peer, ClientInfo> peers;
	IdPool<SocketRef> refs;
	// TODO move these into a world class or smth
	World w;
	std::map<std::string, std::vector<std::string>> civs;
	std::vector<std::string> civnames;
	std::thread world_thread;

	// Optional external transport hooks (e.g. WebRTC P2P DataChannel peers)
	std::mutex m_ext;
	std::set<SOCKET> ext_socks;
	std::function<void(SOCKET, const uint8_t*, size_t)> ext_send;
	std::function<void(SOCKET)> ext_drop;

	friend Debug;
	friend World;
public:
	static constexpr unsigned max_peers = 255; // could be more. it's just to prevent DoS
	Server();
	~Server() override;

	void stop();
	void started() override;
	void close() override; // this will block till everything is stopped

	int mainloop(uint16_t port, uint16_t protocol = PROTOCOL_VERSION, bool testing = false);

	void set_external_transport(
		std::function<void(SOCKET, const uint8_t*, size_t)> send_fn,
		std::function<void(SOCKET)> drop_fn);
	bool external_incoming(SOCKET synth_sock, const std::string &label);
	bool external_recv(SOCKET synth_sock, const uint8_t *data, size_t len);
	void external_dropped(SOCKET synth_sock);

	bool process(const Peer &p, NetPkg &pkg, std::deque<uint8_t> &out);

	bool incoming(ServerSocket &s, const Peer &p) override;
	void dropped(ServerSocket &s, const Peer &p) override;

	void stopped() override;

	int proper_packet(ServerSocket &s, const std::deque<uint8_t> &q) override;
	bool process_packet(ServerSocket &s, const Peer &p, std::deque<uint8_t> &in, std::deque<uint8_t> &out, int processed) override;

	bool is_running() const noexcept override { return m_running.load(); }
	void broadcast_entity_updates(const std::vector<EntityView> &evs) override;
private:
	void init_default_lobby();
	bool accept_peer(const Peer &p);
	void drop_peer_internal(const Peer &p);
	void unready_all_locked();
	void kick_peer(const Peer &requester, IdPoolRef target_ref);

	bool chk_protocol(const Peer &p, std::deque<uint8_t> &out, NetPkg &pkg);
	bool chk_username(const Peer &p, std::deque<uint8_t> &out, const std::string &name);

	void change_username(const Peer &p, std::deque<uint8_t> &out, const std::string &name);
	bool set_scn_vars(const Peer &p, ScenarioSettings &scn);

	bool process_clientinfo(const Peer &p, NetPkg &pkg);
	bool process_playermod(const Peer &p, NetPlayerControl &ctl, std::deque<uint8_t> &out);
	bool process_entity_mod(const Peer &p, NetEntityMod &em, std::deque<uint8_t> &out);

	bool cam_set(const Peer &p, NetCamSet &cam);

	void gamespeed_control(const Peer &p, const NetGamespeedControl &control);

	void start_game(const Peer &p);

	std::optional<Peer> try_peer_copy(IdPoolRef);
	const Peer *try_peer(IdPoolRef);
	ClientInfo &get_ci(IdPoolRef);

	void broadcast(NetPkg &pkg, bool include_host=true) override;
	void broadcast(NetPkg &pkg, const Peer &exclude);
	void send(const Peer &p, NetPkg &pkg);

	IdPoolRef peer2ref(const Peer&);
};

class ClientView;

enum class ClientModFlags {
	scn = 1 << 0,
	ref = 1 << 1,
	terrain = 1 << 2,
};

class IClient {
protected:
	std::mutex m;

	IdPoolRef me;
	ScenarioSettings scn;
	unsigned modflags;

	unsigned playerindex, team_me;
	bool victory;
	std::atomic<bool> gameover;
	std::atomic<bool> m_connected;

	friend ClientView;
public:
	Game g;

	IClient();
	virtual ~IClient() = default;

	virtual bool is_running() const noexcept =0;
	bool connected() const noexcept { return m_connected; }

	virtual void stop() =0;

	virtual void claim_player(unsigned) =0;
	virtual void cam_move(float x, float y, float w, float h) =0;
	virtual void send_gamespeed_control(NetGamespeedType type) =0;
	/** Current speed in steps of World::gamespeed_step, 0 if paused. */
	virtual unsigned gamespeed_steps() const noexcept =0;

	virtual void send_chat_text(const std::string&, ChatChannel ch = ChatChannel::all) =0;
	virtual void send_start_game() =0;
	virtual void send_ready(bool) =0;
	virtual void send_players_resize(unsigned n) =0;

	virtual void send_set_player_name(unsigned idx, const std::string&) =0;
	virtual void send_set_player_civ(unsigned idx, unsigned civ) =0;
	virtual void send_set_player_team(unsigned idx, unsigned team) =0;
	virtual void send_set_player_slot_kind(unsigned idx, SlotKind kind) =0;
	virtual void send_kick_peer(IdPoolRef ref) =0;

	virtual void send_scn_vars(const ScenarioSettings &scn) =0;
	virtual void send_username(const std::string&) =0;

	virtual void entity_move(IdPoolRef, float x, float y) =0;
	virtual void entity_infer(IdPoolRef, IdPoolRef) =0;
	virtual void send_group_order(const GroupOrder&) =0;
	virtual void entity_train(IdPoolRef, EntityType) =0;
	virtual void entity_cancel_train(IdPoolRef, unsigned slot=UINT16_MAX) =0;
	virtual void entity_rally(IdPoolRef, bool set, unsigned x, unsigned y) =0;
	virtual 	void entity_place(IdPoolRef, EntityType, unsigned x, unsigned y) =0;
	virtual void entity_research(IdPoolRef, unsigned tech) =0;
	virtual void sandbox_seed(unsigned player, const Resources &res) =0;
	virtual void sandbox_cheats(bool on) =0;
	virtual void sandbox_hurt(unsigned player) =0;
	virtual void sandbox(const EventSandbox &box) =0;
	virtual void entity_kill(IdPoolRef) =0;
};

class LocalClient final : public IClient, IServer {
public:
	World w;
	unsigned shown_speed = (unsigned)(1.0 / World::gamespeed_step);

	LocalClient();
	~LocalClient() override;

	/** Returns false if the match is over. */
	bool save(SaveData &data);
	/** Prepare to continue a saved game. Call this before event_loop. */
	void load(const SaveData &data);

	// IServer
	void close() override;
	void broadcast(NetPkg &pkg, bool include_host=true) override;
	void broadcast_entity_updates(const std::vector<EntityView> &evs) override;

	// IClient

	bool is_running() const noexcept override { return m_connected; }
	void stop() override;

	void event_loop(const ScenarioSettings &scn, UI_TaskInfo &info);

	void send_chat_text(const std::string&, ChatChannel ch = ChatChannel::all) override;
	void send_start_game() override;
	void send_ready(bool) override;
	void send_players_resize(unsigned n) override;
	void send_set_player_name(unsigned idx, const std::string&) override;
	void send_set_player_civ(unsigned idx, unsigned civ) override;
	void send_set_player_team(unsigned idx, unsigned team) override;
	void send_set_player_slot_kind(unsigned idx, SlotKind kind) override;
	void send_kick_peer(IdPoolRef ref) override;

	void send_scn_vars(const ScenarioSettings &scn) override;
	void send_username(const std::string&) override;

	void claim_player(unsigned) override;
	void cam_move(float x, float y, float w, float h) override;
	void send_gamespeed_control(NetGamespeedType type) override;
	unsigned gamespeed_steps() const noexcept override;

	void entity_move(IdPoolRef, float x, float y) override;
	void entity_infer(IdPoolRef, IdPoolRef) override;
	void send_group_order(const GroupOrder&) override;
	void entity_train(IdPoolRef, EntityType) override;
	void entity_cancel_train(IdPoolRef, unsigned slot=UINT16_MAX) override;
	void entity_rally(IdPoolRef, bool set, unsigned x, unsigned y) override;
	void entity_place(IdPoolRef, EntityType, unsigned x, unsigned y) override;
	void entity_research(IdPoolRef, unsigned tech) override;
	void sandbox_seed(unsigned player, const Resources &res) override;
	void sandbox_cheats(bool on) override;
	void sandbox_hurt(unsigned player) override;
	void sandbox(const EventSandbox &box) override;

	/** Try to destroy entity. */
	void entity_kill(IdPoolRef) override;
private:
	std::vector<uint8_t> history; // of the saved game that is being loaded
	std::shared_future<void> loop_done;

	void set_scn_vars(const ScenarioSettings &scn);
};

class Client final : public IClient {
	TcpSocket s;
	std::shared_ptr<IClientChannel> channel;
	std::string host;
	uint16_t port;
	std::atomic<bool> starting;
	std::thread recv_thread;
	std::thread ping_thread;

	std::map<IdPoolRef, ClientInfo> peers;
	std::vector<uint8_t> sendbuf;
	std::string initial_username;
	uint8_t gamespeed;
	std::atomic<uint32_t> ping_seq{0};
	std::atomic<uint16_t> my_ping_ms{0};
	std::mutex m_ping;
	std::chrono::steady_clock::time_point last_ping_sent{};
	uint32_t last_ping_seq = 0;
	std::string transport_lbl = "TCP/IP";
	friend Debug;
	friend ClientView;
public:
	Client(const std::string &username);
	~Client() override {
		stop();
	}

	bool is_running() const noexcept override { return g.running; }

	void start(const char *host, uint16_t port, bool run=true);
	void start_channel(std::shared_ptr<IClientChannel> ch, bool run=true);
	void stop() override;
private:
	void mainloop();
	void pingloop();

	void add_chat_message(const NetChatMessage &msg);
	void start_game();
	void set_scn_vars(const ScenarioSettings &scn);
	void set_username(const std::string &s);
	void playermod(const NetPlayerControl&);
	void peermod(const NetPeerControl&);
	void terrainmod(const NetTerrainMod&);
	void entitymod(const NetEntityMod&);
	void particlemod(NetPkg&);
	void resource_ctl(NetPkg&);
	void gameticks(unsigned n);
	void gamespeed_control(const NetGamespeedControl&);
	void handle_ping(const NetPing&);

	void set_me(IdPoolRef);
public:
	template<typename T> void send(T *ptr, int len=1) {
		s.send_fully(ptr, len);
	}

	template<typename T> void recv(T *ptr, int len=1) {
		s.recv_fully(ptr, len);
	}

	void send(NetPkg&);
	NetPkg recv();

	// protocol api functions

	void send_protocol(uint16_t version);
	uint16_t recv_protocol();

	void send_chat_text(const std::string&, ChatChannel ch = ChatChannel::all) override;
	void send_start_game() override;
	void send_ready(bool) override;
	void send_players_resize(unsigned n) override;
	void send_set_player_name(unsigned idx, const std::string&) override;
	void send_set_player_civ(unsigned idx, unsigned civ) override;
	void send_set_player_team(unsigned idx, unsigned team) override;
	void send_set_player_slot_kind(unsigned idx, SlotKind kind) override;
	void send_kick_peer(IdPoolRef ref) override;

	void send_scn_vars(const ScenarioSettings &scn) override;
	void send_username(const std::string&) override;

	void claim_player(unsigned) override;
	void cam_move(float x, float y, float w, float h) override;
	void send_gamespeed_control(NetGamespeedType type) override;
	unsigned gamespeed_steps() const noexcept override;

	void entity_move(IdPoolRef, float x, float y) override;
	void entity_infer(IdPoolRef, IdPoolRef) override;
	void send_group_order(const GroupOrder&) override;
	void entity_train(IdPoolRef, EntityType) override;
	void entity_cancel_train(IdPoolRef, unsigned slot=UINT16_MAX) override;
	void entity_rally(IdPoolRef, bool set, unsigned x, unsigned y) override;
	void entity_place(IdPoolRef, EntityType, unsigned x, unsigned y) override;
	void entity_research(IdPoolRef, unsigned tech) override;
	void sandbox_seed(unsigned player, const Resources &res) override;
	void sandbox_cheats(bool on) override;
	void sandbox_hurt(unsigned player) override;
	void sandbox(const EventSandbox &box) override;

	/** Try to destroy entity. */
	void entity_kill(IdPoolRef) override;
};

class ClientView final {
public:
	IdPoolRef me;
	ScenarioSettings scn;
	std::map<IdPoolRef, ClientInfo> peers;
	bool gameover, victory;
	unsigned playerindex;
	uint16_t my_ping_ms;
	std::string transport_label;

	ClientView();

	bool try_read(IClient&);
};

/*
 * since i've made the mistake multiple times to forget to call set_hdr, we can use this wrapper to take care of that.
 */
class PkgWriter final {
public:
	NetPkg &pkg;
	const NetPkgType type;

	PkgWriter(NetPkg &pkg, NetPkgType t, size_t n=0) : pkg(pkg), type(t) {
		if (n)
			pkg.data.resize(n);
	}

	~PkgWriter() {
		pkg.set_hdr(type);
	}
};

}
