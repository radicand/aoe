#include "game.hpp"
#include "server.hpp"

#include "../engine.hpp"
#include "../net/protocol.hpp"

#include <tracy/Tracy.hpp>

namespace aoe {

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

	t.resize(scn.width, scn.height, scn.seed, scn.players.size(), scn.wrap, scn.type);
	modflags |= (unsigned)-1;
}

void Game::tick(unsigned n) {
	ZoneScoped;
	std::lock_guard<std::mutex> lk(m);
	running = true;
	ticks += n;
	imgtick(n);
}

void Game::gameover(unsigned team) noexcept {
	ZoneScoped;
	std::lock_guard<std::mutex> lk(m);
	running = false;
	team_won = team;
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
			if (sfx.has_value() || warn_convert) {
				EngineView ev;
				if (sfx.has_value())
					ev.play_world_sfx(sfx.value(), ent.x, ent.y, ent.playerid);
				if (warn_convert)
					ev.play_sfx(SfxId::conversion_warn);
			}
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

	for (const PlayerSetting &ps : lst)
		players.emplace_back(ps);

	modflags |= (unsigned)GameMod::players;
}

void Game::set_player_score(unsigned idx, const NetPlayerScore &ps) {
	std::lock_guard<std::mutex> lk(m);

	if (idx < players.size()) {
		PlayerView &p = players[idx];

		p.score = ps.score;
		p.military = ps.military;
		if (ps.age)
			p.age = ps.age;
		p.alive = ps.alive;
	}

	modflags |= (unsigned)GameMod::players;
}

void Game::set_player_resources(unsigned idx, const Resources &res) {
	std::lock_guard<std::mutex> lk(m);

	PlayerView &p = players.at(idx);
	p.res = res;

	modflags |= (unsigned)GameMod::players;
}

void Game::set_player_status(unsigned idx, const PlayerView &status) {
	std::lock_guard<std::mutex> lk(m);

	PlayerView &p = players.at(idx);
	p.res = status.res;
	p.age = status.age;
	p.pop = status.pop;
	p.pop_cap = status.pop_cap;
	for (unsigned i = 0; i < 4; ++i)
		p.techs[i] = status.techs[i];
	p.steroids = status.steroids;
	p.explored = status.explored;
	p.no_fog = status.no_fog;

	modflags |= (unsigned)GameMod::players;
}

void Game::player_died(unsigned pos) {
	std::lock_guard<std::mutex> lk(m);

	players.at(pos).alive = false;
	modflags |= (unsigned)GameMod::players;
}

void Game::entity_add(const EntityView &ev) {
	std::lock_guard<std::mutex> lk(m);

	entities.emplace(ev);
	if (!is_resource(ev.type))
		active_refs.emplace(ev.ref);
	killed_refs.erase(ev.ref);
	dirty_refs.emplace(ev.ref);
	modflags |= (unsigned)GameMod::entities;
}

void Game::entity_spawn(const EntityView &ev) {
	std::lock_guard<std::mutex> lk(m);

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

		if (is_building(ev.type) && !it->built && ev.built && ev.state == EntityState::alive)
			buildings_completed.emplace_back(v);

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

	if (!is_resource(v.type))
		active_refs.emplace(v.ref);
	else
		active_refs.erase(v.ref);
	killed_refs.erase(v.ref);
	dirty_refs.emplace(v.ref);
	modflags |= (unsigned)GameMod::entities;
}

void Game::entity_update(const EntityView &ev) {
	std::lock_guard<std::mutex> lk(m);
	entity_update_locked(ev);
}

void Game::entities_update_batch(const std::vector<EntityView> &evs) {
	if (evs.empty())
		return;
	std::lock_guard<std::mutex> lk(m);
	for (const EntityView &ev : evs)
		entity_update_locked(ev);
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

	for (unsigned i = 0; i < std::min(size, g.players.size()); ++i) {
		if (players_alive[i] && !g.players[i].alive)
			players_died.emplace_back(i);

		players[i].alive = g.players[i].alive;
		players[i].military = g.players[i].military;
		players[i].score = g.players[i].score;
		players[i].res = g.players[i].res;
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
		entities_spawned = g.entities_spawned;
		entities_killed = g.entities_killed;
		buildings_completed = g.buildings_completed;
		entities_converted = g.entities_converted;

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
		particles_spawned = g.particles_spawned;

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
