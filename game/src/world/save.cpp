#include "save.hpp"

#include "../server.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace aoe {

// --- state of the match. keep these in step with the classes and change save_version

static void serialize(SaveIO &io, Resources &r) {
	io(r.wood, r.food, r.gold, r.stone);
}

static void serialize(SaveIO &io, PlayerSetting &p) {
	io(p.name, p.color, p.civ, p.team);
	serialize(io, p.res);
	io(p.active, p.type, p.slot_kind);
}

static void serialize(SaveIO &io, ScenarioSettings &s) {
	s.players.resize(io.count(s.players.size()));
	for (PlayerSetting &p : s.players)
		serialize(io, p);

	io(s.fixed_start, s.explored, s.all_technologies, s.cheating, s.square, s.wrap, s.restricted, s.reorder);
	io(s.width, s.height, s.popcap, s.age, s.seed, s.villagers, s.difficulty, s.type);
	serialize(io, s.res);
}

static void serialize(SaveIO &io, PlayerAchievements &a) {
	uint64_t military_size = a.military_size, villagers = a.villager_count, units = a.unit_count;
	uint64_t explored = a.explored_tiles, explored_max = a.explored_max;

	io(a.kills, a.losses, a.razings, military_size, a.military_score);
	io(a.food, a.wood, a.stone, a.gold, a.tribute, villagers, units, explored, explored_max, a.economy_score);
	io(a.conversions, a.converted, a.temples, a.ruins, a.artifacts, a.religion_score);
	io(a.technologies, a.most_technologies, a.bronze_first, a.iron_first, a.technology_score);
	io(a.wonders, a.age, a.alive, a.score);

	a.military_size = (size_t)military_size;
	a.villager_count = (size_t)villagers;
	a.unit_count = (size_t)units;
	a.explored_tiles = (size_t)explored;
	a.explored_max = (size_t)explored_max;
}

static void serialize(SaveIO &io, AiState &a) {
	AiEnemyComp &c = a.observed_enemy;

	io(a.phase, a.squad_state, a.tick_wait, a.macro_cycle, a.home_x, a.home_y, a.has_home);
	io(a.scout_ref, a.scout_wp_idx, a.gather_search_idx, a.has_known_enemy, a.has_enemy_wonder);
	io(a.enemy_x, a.enemy_y, a.enemy_pid, a.enemy_seen_tick);
	io(c.infantry, c.archers, c.cavalry, c.elephants, c.siege, c.priests, c.towers);
	io(a.threat_detected_tick, a.threat_x, a.threat_y, a.wave_launch_size, a.wave_launch_tick, a.last_wave_end_tick);
	io(a.workers, a.military, a.prod_buildings);
}

static void check_type(EntityType t) {
	SaveIO::check((unsigned)t < entity_info.size());
}

static void serialize(SaveIO &io, Entity &e, unsigned depth=0) {
	AttackMove &am = e.attack_move;
	uint64_t path_i = e.path_i;

	io(e.ref, e.type, e.playerid, e.x, e.y, e.angle, e.target_ref, e.target_x, e.target_y);
	io(e.subimage, e.state, e.xflip, e.autotask);
	io(e.stats.type, e.stats.hp, e.stats.maxhp, e.stats.attack, e.stats.attack_bld);
	io(e.build_progress, e.attack_cd, e.proj_tx, e.proj_ty, e.armor, e.pierce_armor, e.range_bonus, e.reload_mult, e.heal_rate);
	io(e.train_left, e.train_count, e.train_type, e.train_queue, e.has_rally, e.rally_x, e.rally_y);
	io(e.research_left, e.research_id, e.food_left, e.built);
	io(e.trade_dock, e.home_dock, e.trade_phase, e.trade_res, e.trade_gold);
	io(e.path, path_i, e.path_gx, e.path_gy);
	io(e.unload_pending, e.unload_x, e.unload_y, e.embark_target, e.build_path_backoff, e.build_path_fails, e.stand_ref, e.stand_wait);
	io(am.active, am.engaged, am.priority, am.x, am.y, am.speed_cap, am.face_angle, am.from_x, am.from_y, am.ignore, am.ignore_ticks, am.pause_ticks);
	io(e.speed_cap, e.has_face, e.face_angle);
	io(e.job_ref, e.job_type, e.seeking, e.seek_failed, e.shelter_target, e.shelter_grace);
	e.path_i = (size_t)path_i;

	// units on board or inside
	size_t cargo = io.count(e.cargo.size());
	if (io.loading()) {
		SaveIO::check(!cargo || depth < 4);
		e.cargo.assign(cargo, Entity(invalid_ref));
		check_type(e.type);
		check_type(e.stats.type);
		check_type(e.train_type);
		for (uint8_t t : e.train_queue)
			check_type((EntityType)t);
		SaveIO::check((unsigned)e.state <= (unsigned)EntityState::build && (!e.is_building() || e.train_count <= e.train_queue.size()));
	}
	for (Entity &c : e.cargo)
		serialize(io, c, depth + 1);
}

void Player::serialize(SaveIO &io) {
	aoe::serialize(io, init);
	aoe::serialize(io, res);
	aoe::serialize(io, achievements);
	io(entities, explored_max, alive, type, age, pop, pop_cap, techs);
	io(steroids, explored, no_fog, priest_speed, chariot_speed, smart_seek, auto_shelter);
	aoe::serialize(io, ai);
	io(autotask_wait);
}

void Terrain::serialize(SaveIO &io) {
	io(w, h, seed, players, wrap, type, tiles, hmap, obstructed, farms, resources);

	const size_t n = (size_t)w * h;
	SaveIO::check(w >= min_size && w <= max_size && h >= min_size && h <= max_size);
	SaveIO::check(tiles.size() == n && hmap.size() == n && obstructed.size() == n && farms.size() == n && resources.size() == n);
}

void World::serialize(SaveIO &io) {
	std::lock_guard<std::mutex> lk(m);

	// the lists of recent changes (dirty, spawned, ...) are left out, because everything is sent again after loading
	bool run = running;
	unsigned speed = logic_gamespeed;

	aoe::serialize(io, scn);
	t.serialize(io);
	io(ticks, speed, run);

	size_t n = io.count(players.size());
	if (io.loading()) {
		SaveIO::check(n > first_player_idx && n <= MAX_PLAYERS && n == scn.players.size());
		players.assign(n, Player(PlayerSetting(), 0));
	}
	for (Player &p : players)
		p.serialize(io);

	// always in the same order, so saving the same match twice gives the same file
	std::vector<IdPoolRef> refs;
	for (const auto &kv : entities)
		refs.emplace_back(kv.first);
	std::sort(refs.begin(), refs.end());

	n = io.count(refs.size());
	if (io.loading()) {
		entities.clear();
		for (size_t i = 0; i < n; ++i) {
			Entity e(invalid_ref);
			aoe::serialize(io, e);
			// birds may be just outside of the map
			SaveIO::check(e.playerid < players.size() && std::fabs(e.x) < 10000.0f && std::fabs(e.y) < 10000.0f);
			SaveIO::check(entities.restore(e.ref, e).second);
		}
	} else {
		for (const IdPoolRef &ref : refs)
			aoe::serialize(io, entities.at(ref));
	}

	auto ids = entities.id_state();
	io(ids);
	if (io.loading())
		entities.set_id_state(ids);

	pending_projectiles.resize(io.count(pending_projectiles.size()));
	for (PendingProjectile &p : pending_projectiles) {
		io(p.shooter_ref, p.shooter_type, p.shooter_pid, p.attack_unit, p.attack_bld, p.target_ref, p.tx, p.ty, p.ticks_left);
		check_type(p.shooter_type);
	}
	io(entering, converted_towers);

	if (!io.loading())
		return;

	set_gamespeed((int)speed);
	restored = true;
	running = run;
}

bool World::over() {
	std::lock_guard<std::mutex> lk(m);
	return gameover;
}

void Game::serialize_history(SaveIO &io) {
	std::lock_guard<std::mutex> lk(m);
	io(ticks);

	timeline.resize(io.count(timeline.size()));
	for (TimelineSample &s : timeline) {
		io(s.tick);
		s.players.resize(io.count(s.players.size()));
		for (TimelinePlayerPoint &p : s.players)
			io(p.pop, p.military, p.workers, p.score, p.age, p.alive);
	}

	timeline_events.resize(io.count(timeline_events.size()));
	for (TimelineEvent &ev : timeline_events)
		io(ev.tick, ev.playerid, ev.kind);

	io(last_timeline_tick, last_timeline_age, last_timeline_alive);
}

// --- files

static constexpr char save_magic[8] = { 'D', 'O', 'A', 'S', 'A', 'V', 'E', '\n' };
static constexpr const char *save_ext = ".doasave";

static uint64_t checksum(const uint8_t *data, size_t n) {
	uint64_t h = 1469598103934665603ULL;
	for (size_t i = 0; i < n; ++i) {
		h ^= data[i];
		h *= 1099511628211ULL;
	}
	return h;
}

/** Returns false for files that come from another version. */
static bool serialize_header(SaveIO &io, SaveInfo &info) {
	char magic[sizeof save_magic];
	std::memcpy(magic, save_magic, sizeof magic);
	io.raw(magic, sizeof magic);
	SaveIO::check(!std::memcmp(magic, save_magic, sizeof magic));

	uint32_t version = save_version, types = (uint32_t)entity_info.size();
	io(version, types);
	if (version != save_version || types != entity_info.size())
		return false;

	io(info.title, info.time, info.ticks, info.civ, info.age, info.players, info.map_size);
	return true;
}

std::string save_dir() {
	fs::path dir;

	// automated tests may not touch the games of the player
	if (const char *test = std::getenv("AOE_PLAYTEST_DIR"); test && test[0]) {
		dir = fs::u8path(test) / "saves";
	} else if (const char *games = SDL_GetUserFolder(SDL_FOLDER_SAVEDGAMES)) {
		dir = fs::u8path(games) / "Dawn of Antiquity";
	} else if (char *pref = SDL_GetPrefPath("", "Dawn of Antiquity")) {
		dir = fs::u8path(pref) / "saves";
		SDL_free(pref);
	} else {
		return "";
	}

	std::error_code ec;
	fs::create_directories(dir, ec);
	return fs::is_directory(dir, ec) ? dir.u8string() : "";
}

std::string save_path(uint64_t match) {
	std::string dir = save_dir();
	if (dir.empty())
		return "";

	char name[40];
	snprintf(name, sizeof name, "match %016llx", (unsigned long long)match);
	return (fs::u8path(dir) / (std::string(name) + save_ext)).u8string();
}

/** The map seed is random for every new match. It and the players stay the same until the end. */
static uint64_t read_match(SaveIO &io) {
	ScenarioSettings scn;
	serialize(io, scn);

	SaveIO id;
	id(scn.seed, scn.width, scn.height);
	for (PlayerSetting &p : scn.players)
		id(p.name, p.color, p.civ);
	return checksum(id.data().data(), id.data().size());
}

uint64_t save_match(const std::vector<uint8_t> &world) {
	SaveIO io(world);
	return read_match(io);
}

void save_keep_only(uint64_t match, const std::string &file) {
	for (const SaveInfo &s : save_list())
		if (s.usable && s.match == match && s.file != file)
			save_remove(s.file);
}

void save_prune() {
	std::set<uint64_t> kept;

	// the last one comes first. only remove older ones if it can be loaded
	for (const SaveInfo &s : save_list()) {
		if (!s.usable)
			continue;
		if (kept.count(s.match)) {
			save_remove(s.file);
			continue;
		}
		try {
			save_read(s.file);
			kept.emplace(s.match);
		} catch (const std::exception &e) {
			fprintf(stderr, "%s: %s: %s\n", __func__, s.file.c_str(), e.what());
		}
	}
}

static std::vector<uint8_t> read_file(const fs::path &path, size_t max) {
	std::ifstream in(path, std::ios::binary);
	if (!in)
		throw std::runtime_error("the file can't be opened");

	in.seekg(0, std::ios::end);
	const std::streamoff end = in.tellg();
	SaveIO::check(end >= 0);
	std::vector<uint8_t> data(std::min((size_t)end, max));
	in.seekg(0);
	in.read((char*)data.data(), (std::streamsize)data.size());
	if ((size_t)in.gcount() != data.size())
		throw std::runtime_error("the file can't be read");
	return data;
}

std::vector<SaveInfo> save_list() {
	std::vector<SaveInfo> list;
	const std::string dir = save_dir();
	if (dir.empty())
		return list;

	std::error_code ec;
	for (fs::directory_iterator it(fs::u8path(dir), ec), end; !ec && it != end; it.increment(ec)) {
		if (it->path().extension() != save_ext)
			continue;
		try {
			SaveIO io(read_file(it->path(), 16384));
			SaveInfo info;
			info.usable = serialize_header(io, info);
			if (info.usable) {
				uint32_t size = 0;
				io(size);
				info.match = read_match(io);
			} else {
				const std::string name(it->path().stem().u8string());
				info.title = name.rfind("game ", 0) == 0 ? name.substr(5) : "Saved game";
			}
			info.file = it->path().u8string();
			list.emplace_back(std::move(info));
		} catch (const std::exception &e) {
			fprintf(stderr, "%s: skip %s: %s\n", __func__, it->path().u8string().c_str(), e.what());
		}
	}

	std::sort(list.begin(), list.end(), [](const SaveInfo &a, const SaveInfo &b) {
		return a.time != b.time ? a.time > b.time : a.ticks != b.ticks ? a.ticks > b.ticks : a.file < b.file;
	});
	return list;
}

void save_write(const std::string &file, SaveData &data) {
	if (file.empty())
		throw std::runtime_error("there is no folder for saved games");

	SaveIO io;
	serialize_header(io, data.info);
	io(data.world, data.history, data.view);
	uint64_t sum = checksum(io.data().data(), io.data().size());
	io(sum);

	const fs::path path(fs::u8path(file)), tmp(fs::u8path(file + ".tmp"));
	std::error_code ec;
	{
		std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
		out.write((const char*)io.data().data(), (std::streamsize)io.data().size());
		out.close();
		if (!out) {
			fs::remove(tmp, ec);
			throw std::runtime_error("the file can't be written. Is the disk full?");
		}
	}

	fs::rename(tmp, path, ec);
	if (ec) {
		std::error_code ec2;
		fs::remove(tmp, ec2);
		throw std::runtime_error("the older save can't be replaced: " + ec.message());
	}
}

SaveData save_read(const std::string &file) {
	std::vector<uint8_t> bytes(read_file(fs::u8path(file), SIZE_MAX));
	uint64_t sum = 0;

	SaveIO::check(bytes.size() > sizeof save_magic + sizeof sum);
	const size_t n = bytes.size() - sizeof sum;
	std::memcpy(&sum, bytes.data() + n, sizeof sum);
	const bool good = sum == checksum(bytes.data(), n);
	bytes.resize(n);

	SaveIO io(std::move(bytes));
	SaveData data;
	if (!serialize_header(io, data.info))
		throw std::runtime_error("it was made with another version of the game");
	SaveIO::check(good);
	io(data.world, data.history, data.view);
	data.info.file = file;
	return data;
}

bool save_remove(const std::string &file) {
	std::error_code ec;
	return fs::remove(fs::u8path(file), ec);
}

}
