#include "game.hpp"
#include "server.hpp"

#include "../engine.hpp"
#include "../net/protocol.hpp"

#include <tracy/Tracy.hpp>

namespace aoe {

namespace {

struct PendingSfx {
	std::optional<SfxId> sfx;
	float x = 0.0f;
	float y = 0.0f;
	unsigned playerid = 0;
	bool warn_convert = false;
};

thread_local std::vector<PendingSfx> *tl_sfx_sink = nullptr;

struct SfxSinkGuard {
	std::vector<PendingSfx> *prev;
	explicit SfxSinkGuard(std::vector<PendingSfx> &sink) : prev(tl_sfx_sink) {
		tl_sfx_sink = &sink;
	}
	~SfxSinkGuard() {
		tl_sfx_sink = prev;
	}
};

void play_pending_sfx(const std::vector<PendingSfx> &pending) {
	if (pending.empty())
		return;
	EngineView ev;
	for (const PendingSfx &p : pending) {
		if (p.sfx.has_value())
			ev.play_world_sfx(p.sfx.value(), p.x, p.y, p.playerid);
		if (p.warn_convert)
			ev.play_sfx(SfxId::conversion_warn);
	}
}

} // namespace

std::map<EntityType, SfxId> spawn_sfx{
	{EntityType::villager, SfxId::villager_spawn},
	{EntityType::melee1, SfxId::melee_spawn},
	{EntityType::axeman, SfxId::melee_spawn},
	{EntityType::short_swordsman, SfxId::melee_spawn},
	{EntityType::broad_swordsman, SfxId::melee_spawn},
	{EntityType::long_swordsman, SfxId::melee_spawn},
	{EntityType::legion, SfxId::melee_spawn},
	{EntityType::hoplite, SfxId::melee_spawn},
	{EntityType::phalanx, SfxId::melee_spawn},
	{EntityType::centurion, SfxId::melee_spawn},
	{EntityType::slinger, SfxId::archer_spawn},
	{EntityType::bowman, SfxId::archer_spawn},
	{EntityType::improved_bowman, SfxId::archer_spawn},
	{EntityType::composite_bowman, SfxId::archer_spawn},
	{EntityType::scout, SfxId::cavalry_spawn},
	{EntityType::cavalry, SfxId::cavalry_spawn},
	{EntityType::heavy_cavalry, SfxId::cavalry_spawn},
	{EntityType::cataphract, SfxId::cavalry_spawn},
	{EntityType::camel_rider, SfxId::cavalry_spawn},
	{EntityType::chariot, SfxId::cavalry_spawn},
	{EntityType::scythe_chariot, SfxId::cavalry_spawn},
	{EntityType::chariot_archer, SfxId::cavalry_spawn},
	{EntityType::horse_archer, SfxId::cavalry_spawn},
	{EntityType::heavy_horse_archer, SfxId::cavalry_spawn},
	{EntityType::war_elephant, SfxId::elephant_spawn},
	{EntityType::armored_elephant, SfxId::elephant_spawn},
	{EntityType::elephant_archer, SfxId::elephant_spawn},
	{EntityType::ballista, SfxId::siege_spawn},
	{EntityType::helepolis, SfxId::siege_spawn},
	{EntityType::stone_thrower, SfxId::siege_spawn},
	{EntityType::catapult, SfxId::siege_spawn},
	{EntityType::heavy_catapult, SfxId::siege_spawn},
	{EntityType::priest, SfxId::priest_spawn},
	{EntityType::fishing_ship, SfxId::ship_spawn},
	{EntityType::trade_ship, SfxId::ship_spawn},
	{EntityType::transport_ship, SfxId::ship_spawn},
	{EntityType::scout_ship, SfxId::ship_spawn},
	{EntityType::war_galley, SfxId::ship_spawn},
	{EntityType::trireme, SfxId::ship_spawn},
	{EntityType::fire_galley, SfxId::ship_spawn},
};

Game::Game()
	: m(), t(), players(), entities(), active_refs(), dirty_refs(), killed_refs()
	, entities_full_sync(true), entities_spawned(), entities_killed(), buildings_completed(), entities_converted()
	, particles(), particles_spawned()
	, modflags((unsigned)-1), ticks(0), team_won(0), local_player(0), running(false) {}

void Game::resize(const ScenarioSettings &scn) {
	std::lock_guard<std::mutex> lk(m);
	// nuke entities
	entities.clear();
	active_refs.clear();
	dirty_refs.clear();
	killed_refs.clear();
	entities_full_sync = true;
	entities_spawned.clear();
	entities_killed.clear();
	buildings_completed.clear();
	entities_converted.clear();

	particles.clear();
	particles_spawned.clear();

	timeline.clear();
	timeline_events.clear();
	last_timeline_tick = 0;
	last_timeline_age.clear();
	last_timeline_alive.clear();
	ticks = 0;
	team_won = 0;

	t.resize(scn.width, scn.height, scn.seed, scn.players.size(), scn.wrap, scn.type);
	modflags |= (unsigned)-1;
}

void Game::record_timeline_locked(bool force) {
	if (players.size() <= 1)
		return;
	if (!force && !timeline.empty() && ticks < last_timeline_tick + 100u)
		return;

	const size_t n = players.size();
	if (last_timeline_age.size() < n)
		last_timeline_age.resize(n, 1);
	if (last_timeline_alive.size() < n)
		last_timeline_alive.resize(n, true);

	TimelineSample sample;
	sample.tick = ticks;
	sample.players.resize(n);

	for (const Entity &e : entities) {
		if (!e.is_alive() || e.playerid == 0 || e.playerid >= n)
			continue;
		if (is_building(e.type) || is_resource(e.type) || e.type == EntityType::bird1 || is_fauna(e.type))
			continue;
		auto &pt = sample.players[e.playerid];
		++pt.pop;
		if (is_worker(e.type) || e.type == EntityType::fishing_ship || e.type == EntityType::trade_ship)
			++pt.workers;
		else
			++pt.military;
	}

	for (size_t i = 1; i < n; ++i) {
		const PlayerView &pv = players[i];
		auto &pt = sample.players[i];
		pt.score = (int32_t)std::clamp<int64_t>(pv.score, INT32_MIN, INT32_MAX);
		pt.age = (uint8_t)std::clamp(pv.age, 1u, 4u);
		pt.alive = pv.alive;

		if (pt.age > last_timeline_age[i]) {
			for (uint8_t a = (uint8_t)(last_timeline_age[i] + 1); a <= pt.age; ++a) {
				TimelineEventKind kind = a == 2 ? TimelineEventKind::age_tool
					: (a == 3 ? TimelineEventKind::age_bronze : TimelineEventKind::age_iron);
				timeline_events.push_back({ticks, (uint8_t)i, kind});
			}
			last_timeline_age[i] = pt.age;
		}
		if (last_timeline_alive[i] && !pv.alive) {
			timeline_events.push_back({ticks, (uint8_t)i, TimelineEventKind::defeated});
			last_timeline_alive[i] = false;
		}
	}

	// Avoid duplicate sample at identical tick on force-record
	if (!timeline.empty() && timeline.back().tick == sample.tick)
		timeline.back() = std::move(sample);
	else
		timeline.push_back(std::move(sample));
	// Cap timeline history to 600 samples (~50 minutes at 5s intervals; thin older pairs if exceeded)
	if (timeline.size() > 600) {
		std::vector<TimelineSample> thinned;
		thinned.reserve(301);
		for (size_t i = 0; i < timeline.size(); i += 2)
			thinned.push_back(std::move(timeline[i]));
		if (timeline.size() % 2 == 0)
			thinned.push_back(std::move(timeline.back()));
		timeline = std::move(thinned);
	}
	last_timeline_tick = ticks;
}

void Game::tick(unsigned n) {
	ZoneScoped;
	std::vector<PendingSfx> pending_sfx;
	{
		std::lock_guard<std::mutex> lk(m);
		SfxSinkGuard guard(pending_sfx);
		running = true;
		ticks += n;
		imgtick(n);
		record_timeline_locked(false);
	}
	play_pending_sfx(pending_sfx);
}

void Game::gameover(unsigned team) noexcept {
	ZoneScoped;
	std::lock_guard<std::mutex> lk(m);
	running = false;
	team_won = team;
	record_timeline_locked(true);
}

unsigned Game::winning_team() noexcept {
	ZoneScoped;
	std::lock_guard<std::mutex> lk(m);
	return team_won;
}

std::optional<PlayerView> Game::try_pv(unsigned idx) {
	ZoneScoped;
	std::lock_guard<std::mutex> lk(m);

	if (idx >= players.size())
		return std::nullopt;

	return players.at(idx);
}

PlayerView Game::pv(unsigned idx) {
	ZoneScoped;
	return try_pv(idx).value();
}

void Game::imgtick(unsigned n) {
	ZoneScoped;
	unsigned lp = local_player.load(std::memory_order_relaxed);
	for (auto it = active_refs.begin(); it != active_refs.end();) {
		auto eit = entities.find(*it);
		if (eit == entities.end()) {
			it = active_refs.erase(it);
			continue;
		}
		Entity &ent = const_cast<Entity&>(*eit);
		uint16_t old_sub = ent.subimage;
		bool old_flip = ent.xflip;
		float old_cd = ent.attack_cd;
		bool done = ent.imgtick(n);
		if (ent.subimage != old_sub || ent.xflip != old_flip || ent.attack_cd != old_cd) {
			dirty_refs.emplace(ent.ref);
			modflags |= (unsigned)GameMod::entities;
		}
		if (!done) {
			std::optional<SfxId> sfx(ent.sfxtick());
			bool warn_convert = false;
			if (ent.state == EntityState::attack && ent.target_ref != invalid_ref) {
				auto tit = entities.find(ent.target_ref);
				if (tit != entities.end()) {
					if (is_worker(ent.type)) {
						if (tit->type == EntityType::farm)
							sfx = SfxId::worker_farm;
						else if (is_huntable(tit->type) && tit->state == EntityState::decaying)
							sfx = SfxId::worker_berries_attack;
					} else if (ent.type == EntityType::priest && ent.playerid != lp && tit->playerid == lp) {
						warn_convert = true;
					}
				}
			}
			if ((sfx.has_value() || warn_convert) && tl_sfx_sink)
				tl_sfx_sink->push_back({sfx, ent.x, ent.y, ent.playerid, warn_convert});
		}
		++it;
	}

	bool changed = !particles.empty();

	for (auto it = particles.begin(); it != particles.end();) {
		Particle &part = const_cast<Particle&>(*it);

		if (!part.imgtick(n))
			it = particles.erase(it);
		else
			++it;
	}

	if (changed)
		modflags |= (unsigned)GameMod::particles;
}

void Game::terrain_create() {
	t.generate();
}

void Game::terrain_set(const std::vector<uint16_t> &tiles, const std::vector<uint8_t> &hmap, unsigned x, unsigned y, unsigned w, unsigned h) {
	std::lock_guard<std::mutex> lk(m);

	t.set(tiles, hmap, x, y, w, h);
	modflags |= (unsigned)GameMod::terrain;
}

void Game::entities_set(std::set<Entity> &&ent) {
	lock lk(m);
	entities = ent;
	active_refs.clear();
	for (const Entity &e : entities) {
		if (!is_resource(e.type))
			active_refs.emplace(e.ref);
	}
	dirty_refs.clear();
	killed_refs.clear();
	entities_full_sync = true;
	modflags |= (unsigned)GameMod::entities;
}

void Game::set_players(const std::vector<PlayerSetting> &lst) {
	std::lock_guard<std::mutex> lk(m);

	players.clear();

	for (unsigned i = 0; i < lst.size(); ++i) {
		PlayerView &p = players.emplace_back(lst[i]);
		p.index = i;
	}

	modflags |= (unsigned)GameMod::players;
}

void Game::set_player_score(unsigned idx, const NetPlayerScore &ps) {
	std::lock_guard<std::mutex> lk(m);

	if (idx < players.size()) {
		PlayerView &p = players[idx];

		p.score             = ps.score;
		p.military          = ps.military;
		p.economy           = ps.economy;
		p.religion          = ps.religion;
		p.technology        = ps.technology;
		p.kills             = ps.kills;
		p.losses            = ps.losses;
		p.razings           = ps.razings;
		p.food_total        = ps.food;
		p.wood_total        = ps.wood;
		p.stone_total       = ps.stone;
		p.gold_total        = ps.gold;
		p.military_size     = ps.military_size;
		p.villagers         = ps.villagers;
		p.units             = ps.units;
		p.conversions       = ps.conversions;
		p.temples           = ps.temples;
		p.wonders           = ps.wonders;
		p.technologies      = ps.technologies;
		p.most_technologies = ps.most_technologies;
		p.bronze_first      = ps.bronze_first;
		p.iron_first        = ps.iron_first;
		if (ps.age)
			p.age = ps.age;
		p.alive = ps.alive;
	}

	modflags |= (unsigned)GameMod::players;
}

void Game::set_player_resources(unsigned idx, const Resources &res) {
	std::lock_guard<std::mutex> lk(m);

	if (idx >= players.size())
		return;

	PlayerView &p = players[idx];
	p.res = res;

	modflags |= (unsigned)GameMod::players;
}

void Game::set_player_status(unsigned idx, const PlayerView &status) {
	std::lock_guard<std::mutex> lk(m);

	if (idx >= players.size())
		return;

	PlayerView &p = players[idx];
	p.res = status.res;
	p.age = status.age;
	p.pop = status.pop;
	p.pop_cap = status.pop_cap;
	for (unsigned i = 0; i < 4; ++i)
		p.techs[i] = status.techs[i];
	p.steroids = status.steroids;
	p.explored = status.explored;
	p.no_fog = status.no_fog;
	p.smart_seek = status.smart_seek;
	p.auto_shelter = status.auto_shelter;

	modflags |= (unsigned)GameMod::players;
}

void Game::player_died(unsigned pos) {
	std::lock_guard<std::mutex> lk(m);

	if (pos >= players.size())
		return;

	players[pos].alive = false;
	modflags |= (unsigned)GameMod::players;
}

void Game::entity_add(const EntityView &ev) {
	std::lock_guard<std::mutex> lk(m);

	if (auto it = entities.find(ev.ref); it != entities.end())
		entities.erase(it);
	entities.emplace(ev);
	if (!is_resource(ev.type))
		active_refs.emplace(ev.ref);
	killed_refs.erase(ev.ref);
	dirty_refs.emplace(ev.ref);
	modflags |= (unsigned)GameMod::entities;
}

void Game::entity_spawn(const EntityView &ev) {
	std::lock_guard<std::mutex> lk(m);

	if (auto it = entities.find(ev.ref); it != entities.end())
		entities.erase(it);
	entities.emplace(ev);
	if (!is_resource(ev.type))
		active_refs.emplace(ev.ref);
	killed_refs.erase(ev.ref);
	dirty_refs.emplace(ev.ref);
	entities_spawned.emplace(ev.ref);
	modflags |= (unsigned)GameMod::entities;
}

void Game::particle_spawn(const Particle &p) {
	std::lock_guard<std::mutex> lk(m);

	particles.emplace(p);
	particles_spawned.emplace(p.ref);
	modflags |= (unsigned)GameMod::particles;
}

void Game::entity_update_locked(const EntityView &ev) {
	EntityView v(ev);

	bool statechange = false;
	bool keep_anim = false;
	float prev_sub = 0.0f;
	float prev_cd = 0.0f;
	bool prev_flip = false;
	auto it = entities.find(v);
	if (it != entities.end()) {
		// Preserve client-side fractional animation progress when state has not changed;
		// EntityView::subimage is an integer, so round-tripping through v.subimage would
		// truncate fractional ticks (e.g. +0.5f/tick) back down every update and freeze walking.
		prev_cd = it->attack_cd;
		if (it->state == ev.state) {
			keep_anim = true;
			prev_sub = it->subimage;
			prev_flip = it->xflip;
		} else {
			statechange = true;
		}

		if (is_building(ev.type) && !it->built && ev.built && ev.state == EntityState::alive) {
			buildings_completed.emplace_back(v);
			if (ev.type == EntityType::wonder && ev.playerid > 0 && ev.playerid < players.size())
				timeline_events.push_back({ticks, (uint8_t)ev.playerid, TimelineEventKind::wonder_done});
		}

		if (!is_building(ev.type) && !is_resource(ev.type)
			&& it->is_alive() && ev.state != EntityState::dying && ev.state != EntityState::decaying
			&& it->playerid != ev.playerid && it->playerid != Player::gaia && ev.playerid != Player::gaia) {
			entities_converted.push_back({ev.x, ev.y, it->playerid, ev.playerid});
		}

		entities.erase(it);
	}

	switch (ev.state) {
	case EntityState::decaying:
		if (!is_building(ev.type))
			break;
		/* FALLTHROUGH */
	case EntityState::dying:
		if (statechange)
			entities_killed.emplace_back(v);
		break;
	}

	auto p = entities.emplace(v);
	Entity &ent = const_cast<Entity&>(*p.first);
	if (keep_anim) {
		ent.subimage = prev_sub;
		ent.xflip = prev_flip;
	} else {
		// if the entity's state changed, its subimage is zero, which is usually wrong. force recomputing fixes that
		ent.imgtick(0);
	}
	// Always sync authoritative server attack cooldown & projectile target so visual projectiles land on the exact damage tick.
	ent.attack_cd = v.attack_cd;
	ent.proj_tx = v.proj_tx;
	ent.proj_ty = v.proj_ty;
	// If the server just fired a combat strike while the client animation had not yet crossed the strike frame,
	// trigger the strike SFX here so server-client phase drift never swallows attack audio.
	if (keep_anim && ev.state == EntityState::attack && prev_cd <= 0.0f && v.attack_cd > 8.0f) {
		if (auto sfx = ent.sfxtick(); sfx.has_value() && tl_sfx_sink)
			tl_sfx_sink->push_back({sfx, ent.x, ent.y, ent.playerid, false});
	}

	if (!is_resource(v.type))
		active_refs.emplace(v.ref);
	else
		active_refs.erase(v.ref);
	killed_refs.erase(v.ref);
	dirty_refs.emplace(v.ref);
	modflags |= (unsigned)GameMod::entities;
}

void Game::entity_update(const EntityView &ev) {
	std::vector<PendingSfx> pending_sfx;
	{
		std::lock_guard<std::mutex> lk(m);
		SfxSinkGuard guard(pending_sfx);
		entity_update_locked(ev);
	}
	play_pending_sfx(pending_sfx);
}

void Game::entities_update_batch(const std::vector<EntityView> &evs) {
	if (evs.empty())
		return;
	std::vector<PendingSfx> pending_sfx;
	{
		std::lock_guard<std::mutex> lk(m);
		SfxSinkGuard guard(pending_sfx);
		for (const EntityView &ev : evs)
			entity_update_locked(ev);
	}
	play_pending_sfx(pending_sfx);
}

bool Game::entity_kill(IdPoolRef ref) {
	std::lock_guard<std::mutex> lk(m);

	auto it = entities.find(ref);
	if (it == entities.end())
		return false;

	//entities_killed.emplace_back(*it);
	entities.erase(it);
	active_refs.erase(ref);
	dirty_refs.erase(ref);
	killed_refs.emplace(ref);

	modflags |= (unsigned)GameMod::entities;

	return true;
}

GameView::GameView()
	: t(), entities(), entities_spawned(), entities_killed(), buildings_completed(), entities_converted()
	, particles(), particles_spawned()
	, players(), players_died(), ticks(0) {}

bool GameView::try_read(Game &g, bool reset) {
	ZoneScoped;
	std::unique_lock lk(g.m, std::defer_lock);

	if (!lk.try_lock())
		return false;

	if (g.modflags & (unsigned)GameMod::terrain)
		t = g.t;

	// TODO only copy what has changed
	players_died.clear();

	std::vector<bool> players_alive;
	size_t size = players.size();

	for (PlayerView &pv : players)
		players_alive.emplace_back(pv.alive);

	players = g.players;
	ticks = g.ticks;
	bool team_won_changed = (team_won != g.team_won);
	team_won = g.team_won;
	auto timeline_back_changed = [&]() -> bool {
		if (timeline.size() != g.timeline.size())
			return true;
		if (timeline.empty())
			return false;
		const auto &a = timeline.back();
		const auto &b = g.timeline.back();
		if (a.tick != b.tick || a.players.size() != b.players.size())
			return true;
		for (size_t i = 0; i < a.players.size(); ++i) {
			if (a.players[i].pop != b.players[i].pop
				|| a.players[i].military != b.players[i].military
				|| a.players[i].workers != b.players[i].workers
				|| a.players[i].score != b.players[i].score
				|| a.players[i].age != b.players[i].age
				|| a.players[i].alive != b.players[i].alive)
				return true;
		}
		return false;
	};
	if (team_won_changed || timeline_back_changed())
		timeline = g.timeline;
	if (timeline_events.size() != g.timeline_events.size())
		timeline_events = g.timeline_events;

	for (unsigned i = 0; i < std::min(size, g.players.size()); ++i) {
		if (players_alive[i] && !g.players[i].alive)
			players_died.emplace_back(i);
	}
	// end todo

	if (g.modflags & (unsigned)GameMod::entities) {
		if (g.entities_full_sync) {
			entities = g.entities;
			if (reset)
				g.entities_full_sync = false;
		} else {
			for (IdPoolRef ref : g.killed_refs)
				entities.erase(ref);
			for (IdPoolRef ref : g.dirty_refs) {
				auto src = g.entities.find(ref);
				auto dst = entities.find(ref);
				if (dst != entities.end())
					entities.erase(dst);
				if (src != g.entities.end())
					entities.emplace(*src);
			}
		}
		entities_spawned.insert(g.entities_spawned.begin(), g.entities_spawned.end());
		entities_killed.insert(entities_killed.end(), g.entities_killed.begin(), g.entities_killed.end());
		buildings_completed.insert(buildings_completed.end(), g.buildings_completed.begin(), g.buildings_completed.end());
		entities_converted.insert(entities_converted.end(), g.entities_converted.begin(), g.entities_converted.end());

		if (reset) {
			g.killed_refs.clear();
			g.dirty_refs.clear();
			g.entities_spawned.clear();
			g.entities_killed.clear();
			g.buildings_completed.clear();
			g.entities_converted.clear();
		}
	}

	if (g.modflags & (unsigned)GameMod::particles) {
		particles = g.particles;
		particles_spawned.insert(g.particles_spawned.begin(), g.particles_spawned.end());

		if (reset)
			g.particles_spawned.clear();
	}

	if (reset)
		g.modflags = 0;

	return true;
}

Entity *GameView::try_get(IdPoolRef ref) noexcept {
	auto it = entities.find(ref);
	return it == entities.end() ? nullptr : (Entity*)&*it;
}

Entity &GameView::get(IdPoolRef ref) {
	auto it = entities.find(ref);
	assert(it != entities.end());
	return (Entity&)*it;
}

}
