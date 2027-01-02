#include "../server.hpp"
#include "cheats.hpp"
#include "pathing.hpp"
#include "production.hpp"

#include "../legacy/legacy.hpp"

#include <array>
#include <chrono>
#include <cstdlib>
#include <random>
#include <algorithm>
#include <vector>

#include <tracy/Tracy.hpp>

namespace aoe {

static bool find_building_site(const Terrain &t, EntityType type, int cx, int cy, int &ox, int &oy) {
	int max_r = (int)std::max({24u, t.w / 3u, t.h / 3u});
	for (int r = 0; r < max_r; ++r) {
		for (int dy = -r; dy <= r; ++dy) {
			for (int dx = -r; dx <= r; ++dx) {
				if (std::max(std::abs(dx), std::abs(dy)) != r)
					continue;
				int x = cx + dx, y = cy + dy;
				if (x < 0 || y < 0 || (unsigned)x >= t.w || (unsigned)y >= t.h)
					continue;
				if (!t.can_place_building(type, x, y))
					continue;
				ox = x;
				oy = y;
				return true;
			}
		}
	}
	return false;
}

// RGE_RMM_Object_Generator only creates a resource where RGE_Master_Static_Object::check_placement finds nothing else
static bool can_place_resources(const Terrain &t, int x, int y, int w, int h) {
	for (int yy = y; yy < y + h; ++yy)
		for (int xx = x; xx < x + w; ++xx)
			if (!stand_tile(t, xx, yy))
				return false;
	return true;
}

static bool find_resource_site(const Terrain &t, std::mt19937 &re, int cx, int cy, int w, int h, double r_min, double r_max, int &ox, int &oy) {
	std::uniform_real_distribution<double> angle(0.0, 2.0 * M_PI), radius(r_min, std::max(r_min, r_max));

	for (unsigned tries = 0; tries < 250; ++tries) {
		double a = angle(re), r = radius(re);
		int x = (int)(cx + r * cos(a)), y = (int)(cy + r * sin(a));
		if (!can_place_resources(t, x, y, w, h))
			continue;
		ox = x;
		oy = y;
		return true;
	}
	return false;
}

static bool place_resource_group(Terrain &t, std::mt19937 &re, int cx, int cy, int count, std::vector<std::pair<int, int>> &out) {
	out.clear();
	if (!stand_tile(t, cx, cy))
		return false;
	std::vector<std::pair<int, int>> frontier{{cx, cy}};
	std::vector<std::pair<int, int>> picked;
	auto seen = [&](int x, int y) {
		for (auto &p : picked)
			if (p.first == x && p.second == y)
				return true;
		for (auto &p : frontier)
			if (p.first == x && p.second == y)
				return true;
		return false;
	};
	while ((int)picked.size() < count && !frontier.empty()) {
		size_t idx = (size_t)(re() % frontier.size());
		auto [x, y] = frontier[idx];
		frontier[idx] = frontier.back();
		frontier.pop_back();
		if (!stand_tile(t, x, y))
			continue;
		picked.emplace_back(x, y);
		static const int dirs[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
		for (auto &d : dirs) {
			int nx = x + d[0], ny = y + d[1];
			if (nx >= 0 && ny >= 0 && nx < (int)t.w && ny < (int)t.h && stand_tile(t, nx, ny) && !seen(nx, ny))
				frontier.emplace_back(nx, ny);
		}
	}
	if ((int)picked.size() < std::max(1, count - 1))
		return false;
	out = std::move(picked);
	return true;
}

bool near_building_edge(const Entity &vil, const Entity &bld) {
	int span = std::max(1, (int)entity_info.at((unsigned)bld.type).size);
	float x0 = (float)((int)bld.x - span / 2), y0 = (float)((int)bld.y - span / 2);
	float cx = std::clamp(vil.x, x0, x0 + span);
	float cy = std::clamp(vil.y, y0, y0 + span);
	float dx = vil.x - cx, dy = vil.y - cy;
	return dx * dx + dy * dy <= 1.35f * 1.35f;
}

void WorldView::order(const EntityTask &task) {
	w.add_event(invalid_ref, WorldEventType::entity_task, task);
}

unsigned WorldView::age_buildings(unsigned player, unsigned age) const {
	return w.age_building_count(player, age);
}

bool WorldView::owns_building(unsigned player, EntityType type) const {
	return w.has_building(player, type);
}

uint64_t WorldView::ticks() const {
	return w.ticks;
}

unsigned WorldView::pop_limit() const {
	return w.scn.popcap;
}

unsigned WorldView::difficulty() const {
	return w.scn.difficulty;
}

bool WorldView::is_enemy(unsigned pid, unsigned other_pid) const {
	if (other_pid == Player::gaia || other_pid == pid)
		return false;
	if (pid >= w.players.size() || other_pid >= w.players.size())
		return false;
	if (!w.players[other_pid].alive)
		return false;
	return w.players[pid].init.team != w.players[other_pid].init.team;
}

Entity *WorldView::enemy_wonder(unsigned pid) const {
	Entity *best = nullptr;
	for (auto &kv : w.entities) {
		Entity &e = kv.second;
		if (!e.is_alive() || e.type != EntityType::wonder || !is_enemy(pid, e.playerid))
			continue;
		if (!best || (e.built && !best->built) || (e.built == best->built && e.food_left < best->food_left))
			best = &e;
	}
	return best;
}

Entity *WorldView::nearest_unfinished_building(unsigned pid, float x, float y, float max_dist, EntityType mover, IdPoolRef ignore, float &out_sx, float &out_sy, IdPoolRef exclude) {
	struct Cand { float d2; Entity *e; };
	std::vector<Cand> cands;
	const float max_d2 = max_dist * max_dist;
	for (auto &kv : w.entities) {
		Entity &e = kv.second;
		if (!e.is_alive() || !is_building(e.type) || e.playerid != pid || e.ref == exclude)
			continue;
		if (e.built || e.stats.hp >= e.stats.maxhp)
			continue;
		float dx = e.x - x, dy = e.y - y;
		float d2 = dx * dx + dy * dy;
		if (d2 > max_d2)
			continue;
		cands.push_back({d2, &e});
	}
	std::sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) { return a.d2 < b.d2; });
	for (const Cand &c : cands) {
		int span = std::max(1, (int)entity_info.at((unsigned)c.e->type).size);
		float sx = c.e->x, sy = c.e->y;
		if (reachable_stand(*this, mover, x, y, (int)c.e->x, (int)c.e->y, span, sx, sy, ignore)) {
			out_sx = sx;
			out_sy = sy;
			return c.e;
		}
	}
	return nullptr;
}

static bool wv_is_military_unit(EntityType t) noexcept {
	return !is_building(t) && !is_resource(t) && !is_worker(t)
		&& t != EntityType::bird1 && t != EntityType::fishing_ship
		&& t != EntityType::trade_ship && t != EntityType::transport_ship;
}

Entity *WorldView::nearest_enemy(unsigned pid, float x, float y, float max_dist, bool units_only, bool buildings_only) const {
	const float max_d2 = max_dist * max_dist;
	float best_d2 = max_d2;
	Entity *best = nullptr;
	for (auto it = w.entities.begin(); it != w.entities.end(); ++it) {
		Entity &e = it->second;
		if (!e.is_alive() || is_resource(e.type) || !is_enemy(pid, e.playerid))
			continue;
		if (units_only && is_building(e.type))
			continue;
		if (buildings_only && !is_building(e.type))
			continue;
		float dx = e.x - x, dy = e.y - y;
		float d2 = dx * dx + dy * dy;
		if (d2 <= best_d2) {
			best_d2 = d2;
			best = &e;
		}
	}
	return best;
}

unsigned WorldView::count_enemies_near(unsigned pid, float x, float y, float radius, float &out_cx, float &out_cy, bool military_only) const {
	const float r2 = radius * radius;
	unsigned count = 0;
	float sx = 0.f, sy = 0.f;
	for (auto it = w.entities.begin(); it != w.entities.end(); ++it) {
		const Entity &e = it->second;
		if (!e.is_alive() || is_resource(e.type) || !is_enemy(pid, e.playerid))
			continue;
		if (military_only && !wv_is_military_unit(e.type))
			continue;
		float dx = e.x - x, dy = e.y - y;
		if (dx * dx + dy * dy <= r2) {
			sx += e.x;
			sy += e.y;
			++count;
		}
	}
	if (count) {
		out_cx = sx / (float)count;
		out_cy = sy / (float)count;
	} else {
		out_cx = x;
		out_cy = y;
	}
	return count;
}

Entity *WorldView::nearest_spotted_enemy(unsigned pid, const std::set<IdPoolRef> &own_entities, float los_radius, AiEnemyComp &out_comp) const {
	out_comp = AiEnemyComp{};
	const float r2 = los_radius * los_radius;
	Entity *best_bld = nullptr;
	Entity *best_tc = nullptr;
	Entity *best_any = nullptr;

	// Collect owned positions once to avoid repeated map lookups inside the entity scan.
	std::vector<std::pair<float, float>> eyes;
	eyes.reserve(own_entities.size());
	for (IdPoolRef ref : own_entities) {
		const Entity *o = w.entities.try_get(ref);
		if (o && o->is_alive())
			eyes.emplace_back(o->x, o->y);
	}
	if (eyes.empty())
		return nullptr;

	for (auto it = w.entities.begin(); it != w.entities.end(); ++it) {
		Entity &e = it->second;
		if (!e.is_alive() || is_resource(e.type) || !is_enemy(pid, e.playerid))
			continue;
		bool spotted = false;
		for (const auto &eye : eyes) {
			float dx = e.x - eye.first, dy = e.y - eye.second;
			if (dx * dx + dy * dy <= r2) {
				spotted = true;
				break;
			}
		}
		if (!spotted)
			continue;

		if (e.type == EntityType::town_center) {
			best_tc = &e;
		} else if (is_tower(e.type)) {
			++out_comp.towers;
			if (!best_bld) best_bld = &e;
		} else if (is_building(e.type)) {
			if (!best_bld) best_bld = &e;
		} else if (e.type == EntityType::priest) {
			++out_comp.priests;
		} else if (e.type == EntityType::war_elephant || e.type == EntityType::armored_elephant || e.type == EntityType::elephant_archer) {
			++out_comp.elephants;
		} else if (e.type == EntityType::stone_thrower || e.type == EntityType::catapult || e.type == EntityType::heavy_catapult
			|| e.type == EntityType::ballista || e.type == EntityType::helepolis) {
			++out_comp.siege;
		} else if (e.type == EntityType::bowman || e.type == EntityType::improved_bowman || e.type == EntityType::composite_bowman
			|| e.type == EntityType::slinger || e.type == EntityType::chariot_archer
			|| e.type == EntityType::horse_archer || e.type == EntityType::heavy_horse_archer) {
			++out_comp.archers;
		} else if (e.type == EntityType::scout || e.type == EntityType::chariot || e.type == EntityType::scythe_chariot
			|| e.type == EntityType::camel_rider || e.type == EntityType::cavalry
			|| e.type == EntityType::heavy_cavalry || e.type == EntityType::cataphract) {
			++out_comp.cavalry;
		} else if (e.type >= EntityType::melee1 && e.type <= EntityType::centurion) {
			++out_comp.infantry;
		}
		if (!best_any)
			best_any = &e;
	}
	return best_tc ? best_tc : (best_bld ? best_bld : best_any);
}

unsigned WorldView::count_resources_near(EntityType type, float x, float y, float radius) const {
	const float r2 = radius * radius;
	unsigned count = 0;
	for (auto it = w.entities.begin(); it != w.entities.end(); ++it) {
		const Entity &e = it->second;
		if (!e.is_alive() || e.type != type)
			continue;
		float dx = e.x - x, dy = e.y - y;
		if (dx * dx + dy * dy <= r2)
			++count;
	}
	return count;
}

bool WorldView::unit_on(int x, int y, IdPoolRef ignore) const {
	if (!w.alive_units.empty()) {
		for (IdPoolRef ref : w.alive_units) {
			if (ref == ignore)
				continue;
			const Entity *e = w.entities.try_get(ref);
			if (!e || !e->is_alive())
				continue;
			if ((int)e->x == x && (int)e->y == y)
				return true;
		}
		return false;
	}
	for (auto it = w.entities.begin(); it != w.entities.end(); ++it) {
		const Entity &e = it->second;
		if (!e.is_alive() || e.ref == ignore || is_building(e.type) || is_resource(e.type) || e.type == EntityType::bird1)
			continue;
		if ((int)e.x == x && (int)e.y == y)
			return true;
	}
	return false;
}

bool WorldView::unit_marked(int x, int y, IdPoolRef ignore) const {
	if (w.unit_tiles.size() != (size_t)w.t.w * w.t.h)
		return unit_on(x, y, ignore);
	if (x < 0 || y < 0 || (unsigned)x >= w.t.w || (unsigned)y >= w.t.h)
		return false;
	if (!w.unit_tiles[(size_t)y * w.t.w + (unsigned)x])
		return false;
	return unit_on(x, y, ignore);
}

bool WorldView::unit_claims(int x, int y, IdPoolRef ignore) const {
	if (unit_on(x, y, ignore))
		return true;
	auto check = [&](const Entity &e) {
		if (e.state == EntityState::moving || e.state == EntityState::attack_follow || e.state == EntityState::build_follow)
			return (int)e.target_x == x && (int)e.target_y == y;
		return false;
	};
	if (!w.alive_units.empty()) {
		for (IdPoolRef ref : w.alive_units) {
			if (ref == ignore)
				continue;
			const Entity *e = w.entities.try_get(ref);
			if (e && e->is_alive() && check(*e))
				return true;
		}
		return false;
	}
	for (auto it = w.entities.begin(); it != w.entities.end(); ++it) {
		const Entity &e = it->second;
		if (!e.is_alive() || e.ref == ignore || is_building(e.type) || is_resource(e.type) || e.type == EntityType::bird1)
			continue;
		if (check(e))
			return true;
	}
	return false;
}

bool WorldView::unit_space_free(float x, float y, EntityType mover, IdPoolRef ignore, bool include_targets, float spacing) const {
	float rm = unit_radius(mover);
	auto check = [&](const Entity &e) -> bool {
		float min_d = (rm + unit_radius(e.type)) * spacing;
		float dx = e.x - x, dy = e.y - y;
		if (dx * dx + dy * dy < min_d * min_d)
			return false;
		if (include_targets && (e.state == EntityState::moving || e.state == EntityState::attack_follow || e.state == EntityState::build_follow)) {
			float tx = e.target_x - x, ty = e.target_y - y;
			if (tx * tx + ty * ty < min_d * min_d)
				return false;
		}
		return true;
	};
	if (!w.alive_units.empty()) {
		for (IdPoolRef ref : w.alive_units) {
			if (ref == ignore)
				continue;
			const Entity *e = w.entities.try_get(ref);
			if (e && e->is_alive() && !check(*e))
				return false;
		}
		return true;
	}
	for (auto it = w.entities.begin(); it != w.entities.end(); ++it) {
		const Entity &e = it->second;
		if (!e.is_alive() || e.ref == ignore || is_building(e.type) || is_resource(e.type) || e.type == EntityType::bird1)
			continue;
		if (!check(e))
			return false;
	}
	return true;
}

bool WorldView::find_free_spot(float x, float y, EntityType mover, IdPoolRef ignore, float &ox, float &oy) const {
	Terrain &t = w.t;
	if (tile_passable(t, mover, (int)std::floor(x), (int)std::floor(y)) && unit_space_free(x, y, mover, ignore, false)) {
		ox = x;
		oy = y;
		return true;
	}
	static const float radii[4] = {0.42f, 0.78f, 1.15f, 1.55f};
	for (float r : radii) {
		const int steps = 16;
		for (int i = 0; i < steps; ++i) {
			float a = (2.0f * (float)M_PI * i) / steps;
			float cx = x + r * std::cos(a);
			float cy = y + r * std::sin(a);
			if (!tile_passable(t, mover, (int)std::floor(cx), (int)std::floor(cy)))
				continue;
			if (unit_space_free(cx, cy, mover, ignore, false)) {
				ox = cx;
				oy = cy;
				return true;
			}
		}
	}
	return false;
}

bool WorldView::placing_building(unsigned player, EntityType type) const {
	for (auto it = w.entities.begin(); it != w.entities.end(); ++it) {
		const Entity &e = it->second;
		if (e.is_alive() && e.playerid == player && e.type == type && !e.built)
			return true;
	}
	return false;
}

Entity &WorldView::at(IdPoolRef r) {
	return w.entities.at(r);
}

Entity *WorldView::try_get(IdPoolRef r) {
	return w.entities.try_get(r);
}

Entity *WorldView::try_get_alive(float x, float y, EntityType t) {
	Entity *closest = nullptr;
	double d = DBL_MAX;

	// special case for trees
	if (is_tree(t)) {
		for (auto it = w.entities.begin(); it != w.entities.end(); ++it) {
			Entity &e = it->second;
			if (e.is_alive() && is_tree(e.type)) {
				double dx = e.x - x, dy = e.y - y;
				double d2 = sqrt(dx * dx + dy * dy);

				if (d2 < d) {
					d = d2;
					closest = &e;
				}
			}
		}

		return closest;
	}

	// find exact match
	for (auto it = w.entities.begin(); it != w.entities.end(); ++it) {
		Entity &e = it->second;

		if (e.is_alive() && e.type == t) {
			double dx = e.x - x, dy = e.y - y;
			double d2 = sqrt(dx * dx + dy * dy);

			if (d2 < d) {
				d = d2;
				closest = &e;
			}
		}
	}

	return closest;
}

void WorldView::mark_dirty(IdPoolRef ref) {
	w.dirty_entities.emplace(ref);
}

Entity *WorldView::nearest_gather(float x, float y, EntityType t, EntityType mover, float max_dist, IdPoolRef ignore, IdPoolRef exclude_target, float *out_sx, float *out_sy) {
	struct Cand { double d; Entity *e; };
	std::vector<Cand> cands;
	double max_d2 = (double)max_dist * (double)max_dist;

	for (auto it = w.entities.begin(); it != w.entities.end(); ++it) {
		Entity &e = it->second;
		if (e.ref == exclude_target)
			continue;
		if (is_huntable(t)) {
			if (!is_huntable(e.type) || e.food_left == 0 || (!e.is_alive() && !e.is_harvestable_carcass()))
				continue;
		} else {
			if (!e.is_alive())
				continue;
			if (is_tree(t) ? (!is_tree(e.type) || is_stump(e.type))
				: (mover == EntityType::fishing_ship && is_fish(t)) ? !is_fish(e.type)
				: e.type != t)
				continue;
		}
		double dx = e.x - x, dy = e.y - y;
		double d2 = dx * dx + dy * dy;
		if (d2 > max_d2)
			continue;
		// Prefer already-dead carcasses over live fleeing prey when hunting
		double score = (is_huntable(t) && e.is_harvestable_carcass()) ? d2 * 0.25 : d2;
		cands.push_back({score, &e});
	}

	std::sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) { return a.d < b.d; });
	size_t limit = std::min<size_t>(cands.size(), 32);
	for (size_t i = 0; i < limit; ++i) {
		const Cand &c = cands[i];
		float sx = 0, sy = 0;
		if (gather_stand(*this, mover, x, y, c.e->x, c.e->y, sx, sy, ignore)) {
			if (out_sx) *out_sx = sx;
			if (out_sy) *out_sy = sy;
			return c.e;
		}
	}
	return nullptr;
}

Entity *WorldView::nearest_spotted_gather(float x, float y, EntityType t, EntityType mover, const std::set<IdPoolRef> &own_entities, float los_radius) {
	const double los2 = (double)los_radius * (double)los_radius;
	std::vector<std::pair<float, float>> eyes;
	eyes.reserve(own_entities.size());
	for (IdPoolRef ref : own_entities) {
		const Entity *o = w.entities.try_get(ref);
		if (o && o->is_alive())
			eyes.emplace_back(o->x, o->y);
	}
	if (eyes.empty())
		return nullptr;

	struct Cand { double d; Entity *e; };
	std::vector<Cand> cands;

	for (auto it = w.entities.begin(); it != w.entities.end(); ++it) {
		Entity &e = it->second;
		if (!e.is_alive())
			continue;
		if (is_tree(t) ? (!is_tree(e.type) || is_stump(e.type))
			: (mover == EntityType::fishing_ship && is_fish(t)) ? !is_fish(e.type)
			: e.type != t)
			continue;

		bool spotted = false;
		for (const auto &eye : eyes) {
			double ex = e.x - eye.first, ey = e.y - eye.second;
			if (ex * ex + ey * ey <= los2) {
				spotted = true;
				break;
			}
		}
		if (!spotted)
			continue;

		double dx = e.x - x, dy = e.y - y;
		cands.push_back({dx * dx + dy * dy, &e});
	}

	std::sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) { return a.d < b.d; });
	size_t limit = std::min<size_t>(cands.size(), 8);
	for (size_t i = 0; i < limit; ++i) {
		const Cand &c = cands[i];
		float sx = 0, sy = 0;
		if (gather_stand(*this, mover, x, y, c.e->x, c.e->y, sx, sy))
			return c.e;
	}
	return nullptr;
}

World::World()
	: m(), m_events(), t(), entities(), dirty_entities(), spawned_entities()
	, particles(), spawned_particles()
	, players(), player_achievements(), events_in(), events_out(), views()
	, resources_out(), s(nullptr), gameover(false), scn(), logic_gamespeed((unsigned)(1.0 / World::gamespeed_step)), running(false) {}

void World::load_sp_players() {
	this->scn.players.clear();
	this->scn.difficulty = std::min(sp_difficulty, 4u);

	for (unsigned i = 0; i < sp_player_count; ++i)
		scn.players.emplace_back(sp_players.at(i));
}

void World::load_scn(const ScenarioSettings &scn) {
	ZoneScoped;

	// filter bogus settings
	this->scn.width = std::clamp(scn.width, Terrain::min_size, Terrain::max_size);
	this->scn.height = std::clamp(scn.height, Terrain::min_size, Terrain::max_size);
	this->scn.popcap = std::clamp(scn.popcap, min_popcap, max_popcap);
	this->scn.age = scn.age;
	this->scn.seed = scn.seed;
	this->scn.villagers = scn.villagers;
	this->scn.difficulty = std::min(scn.difficulty, 4u);

	this->scn.res = scn.res;
	this->scn.res.clamp();

	this->scn.fixed_start = scn.fixed_start;
	this->scn.explored = scn.explored;
	this->scn.all_technologies = scn.all_technologies;
	this->scn.cheating = scn.cheating;
	this->scn.square = scn.square;
	this->scn.wrap = scn.wrap;
	this->scn.type = scn.type;
	pending_projectiles.clear();

	t.resize(this->scn.width, this->scn.height, this->scn.seed, this->scn.players.size(), this->scn.wrap, this->scn.type);
}

void World::create_terrain() {
	ZoneScoped;
	this->t.resize(scn.width, scn.height, scn.seed, scn.players.size(), scn.wrap, scn.type);
	this->t.generate();
}

NetTerrainMod World::fetch_terrain(int x, int y, unsigned &w, unsigned &h) {
	ZoneScoped;
	assert(x >= 0 && y >= 0);

	NetTerrainMod tm;
	t.fetch(tm.tiles, tm.hmap, x, y, w, h);

	tm.x = x; tm.y = y; tm.w = w; tm.h = h;

	return tm;
}

static bool is_melee_unit(EntityType t) noexcept {
	switch (t) {
	case EntityType::melee1:
	case EntityType::axeman:
	case EntityType::short_swordsman:
	case EntityType::broad_swordsman:
	case EntityType::long_swordsman:
	case EntityType::legion:
	case EntityType::scout:
	case EntityType::chariot:
	case EntityType::cavalry:
	case EntityType::heavy_cavalry:
	case EntityType::cataphract:
	case EntityType::war_elephant:
	case EntityType::camel_rider:
	case EntityType::scythe_chariot:
	case EntityType::armored_elephant:
	case EntityType::hoplite:
	case EntityType::phalanx:
	case EntityType::centurion:
		return true;
	default:
		return false;
	}
}

static bool is_alchemy_target(EntityType t) noexcept {
	switch (t) {
	case EntityType::slinger:
	case EntityType::bowman:
	case EntityType::improved_bowman:
	case EntityType::composite_bowman:
	case EntityType::chariot_archer:
	case EntityType::horse_archer:
	case EntityType::heavy_horse_archer:
	case EntityType::elephant_archer:
	case EntityType::stone_thrower:
	case EntityType::catapult:
	case EntityType::heavy_catapult:
	case EntityType::ballista:
	case EntityType::helepolis:
	case EntityType::scout_ship:
	case EntityType::war_galley:
	case EntityType::trireme:
	case EntityType::fire_galley:
	case EntityType::watch_tower:
	case EntityType::sentry_tower:
	case EntityType::guard_tower:
	case EntityType::ballista_tower:
		return true;
	default:
		return false;
	}
}

static bool is_nobility_unit(EntityType t) noexcept {
	switch (t) {
	case EntityType::scout:
	case EntityType::chariot:
	case EntityType::scythe_chariot:
	case EntityType::camel_rider:
	case EntityType::chariot_archer:
	case EntityType::cavalry:
	case EntityType::heavy_cavalry:
	case EntityType::cataphract:
	case EntityType::horse_archer:
	case EntityType::heavy_horse_archer:
		return true;
	default:
		return false;
	}
}

static EntityType required_building_for_tech(unsigned id) noexcept {
	switch (id) {
	case 0:  return EntityType::dock;
	case 10: return EntityType::granary;
	case 17: return EntityType::temple;
	case 26: return EntityType::market;
	case 33: return EntityType::government_center;
	case 39: return EntityType::storage_pit;
	case 53: return EntityType::siege_workshop;
	case 55: return EntityType::archery_range;
	case 62: return EntityType::barracks;
	case 67: return EntityType::stable;
	case 72: return EntityType::academy;
	default: return EntityType::max;
	}
}

static bool is_infantry_armor_unit(EntityType t) noexcept {
	switch (t) {
	case EntityType::melee1:
	case EntityType::axeman:
	case EntityType::short_swordsman:
	case EntityType::broad_swordsman:
	case EntityType::long_swordsman:
	case EntityType::legion:
	case EntityType::slinger:
	case EntityType::hoplite:
	case EntityType::phalanx:
	case EntityType::centurion:
		return true;
	default:
		return false;
	}
}

static bool is_archer_armor_unit(EntityType t) noexcept {
	switch (t) {
	case EntityType::bowman:
	case EntityType::improved_bowman:
	case EntityType::composite_bowman:
	case EntityType::chariot_archer:
	case EntityType::horse_archer:
	case EntityType::heavy_horse_archer:
	case EntityType::elephant_archer:
		return true;
	default:
		return false;
	}
}

static bool is_cavalry_armor_unit(EntityType t) noexcept {
	switch (t) {
	case EntityType::scout:
	case EntityType::cavalry:
	case EntityType::heavy_cavalry:
	case EntityType::cataphract:
	case EntityType::chariot:
	case EntityType::scythe_chariot:
	case EntityType::camel_rider:
	case EntityType::war_elephant:
	case EntityType::armored_elephant:
		return true;
	default:
		return false;
	}
}

static bool is_shield_unit(EntityType t) noexcept {
	return is_infantry_armor_unit(t) || is_cavalry_armor_unit(t);
}

static bool is_siege_unit(EntityType t) noexcept {
	switch (t) {
	case EntityType::stone_thrower:
	case EntityType::catapult:
	case EntityType::heavy_catapult:
	case EntityType::ballista:
	case EntityType::helepolis:
		return true;
	default:
		return false;
	}
}

static bool is_pierce_siege_projectile(EntityType t) noexcept {
	return t == EntityType::ballista || t == EntityType::helepolis || t == EntityType::ballista_tower;
}

static bool is_range_tech_archer_or_tower(EntityType t) noexcept {
	return is_archer_armor_unit(t) || is_tower(t);
}

static bool is_logistics_unit(EntityType t) noexcept;

/** Population of all units queued in a building, in halves. */
static unsigned queued_pop2(const Entity &e, bool logistics) noexcept {
	unsigned pop2 = 0;
	for (unsigned i = 0; i < e.train_count && i < train_queue_max; ++i)
		pop2 += (logistics && is_logistics_unit(e.queued_type(i))) ? 1u : 2u;
	return pop2;
}

static bool is_logistics_unit(EntityType t) noexcept {
	switch (t) {
	case EntityType::melee1:
	case EntityType::axeman:
	case EntityType::short_swordsman:
	case EntityType::broad_swordsman:
	case EntityType::long_swordsman:
	case EntityType::legion:
	case EntityType::slinger:
		return true;
	default:
		return false;
	}
}

void apply_player_bonuses(Entity &e, const Player &p, bool preserve_hp_ratio) noexcept {
	const unsigned civ = p.init.civ;
	const uint32_t *techs = p.techs;
	const EntityType t = e.type;
	const unsigned old_hp = e.stats.hp;
	const unsigned old_maxhp = e.stats.maxhp;

	const EntityInfo &base = entity_info.at((unsigned)t);
	unsigned maxhp = civ_unit_maxhp(civ, t, base.hp);
	unsigned atk = base.atk;
	unsigned atk_bld = base.atk_bld;
	unsigned armor = 0u;
	unsigned pierce_armor = 0u;
	float range_bonus = civ_range_bonus(civ, t);
	float reload_mult = civ_reload_mult(civ, t);
	uint8_t heal_rate = 4u;

	unsigned atk_b = civ_attack_bonus(civ, t);
	atk += atk_b;
	atk_bld += atk_b;

	if (is_melee_unit(t)) {
		if (tech_known(techs, 46)) { atk += 2u; atk_bld += 2u; }
		if (tech_known(techs, 51)) { atk += 2u; atk_bld += 2u; }
		if (tech_known(techs, 52)) { atk += 3u; atk_bld += 3u; }
	}
	if (tech_known(techs, 23) && is_worker(t)) { // Jihad: +2 villager attack
		atk += 2u;
		atk_bld += 2u;
	}
	if (tech_known(techs, 37) && is_alchemy_target(t)) { // Alchemy
		atk += 1u;
		atk_bld += 1u;
	}
	if (tech_known(techs, 111) && (is_siege_unit(t) || is_melee_unit(t))) { // Siegecraft: +2 vs buildings
		atk_bld += 2u;
	}

	// Melee armor techs (production.cpp IDs: Infantry 40/43/48, Archers 41/44/49, Cavalry 42/45/50)
	if (is_infantry_armor_unit(t)) {
		if (tech_known(techs, 40)) armor += 2u; // Leather Armor Infantry
		if (tech_known(techs, 43)) armor += 2u; // Scale Armor Infantry
		if (tech_known(techs, 48)) armor += 2u; // Chain Mail Infantry
	}
	if (is_archer_armor_unit(t)) {
		if (tech_known(techs, 41)) armor += 2u; // Leather Armor Archers
		if (tech_known(techs, 44)) armor += 2u; // Scale Armor Archers
		if (tech_known(techs, 49)) armor += 2u; // Chain Mail Archers
	}
	if (is_cavalry_armor_unit(t)) {
		if (tech_known(techs, 42)) armor += 2u; // Leather Armor Cavalry
		if (tech_known(techs, 45)) armor += 2u; // Scale Armor Cavalry
		if (tech_known(techs, 50)) armor += 2u; // Chain Mail Cavalry
	}
	// Pierce armor shield techs: Bronze Shield (47), Iron Shield (117), Tower Shield (122)
	if (is_shield_unit(t)) {
		if (tech_known(techs, 47)) pierce_armor += 1u;
		if (tech_known(techs, 117)) pierce_armor += 1u;
		if (tech_known(techs, 122)) pierce_armor += 1u;
	}
	// Palmyran (civ 14) bonus: villagers +1 armor (matches production.cpp civ_bonus_summary)
	if (civ == 14 && is_worker(t)) {
		armor += 1u;
	}

	// Tech range bonuses
	if (is_range_tech_archer_or_tower(t)) {
		if (tech_known(techs, 107)) range_bonus += 1.0f; // Woodworking
		if (tech_known(techs, 32))  range_bonus += 1.0f; // Artisanship
		if (tech_known(techs, 110)) range_bonus += 1.0f; // Craftsmanship
	}
	if (is_siege_unit(t) && tech_known(techs, 35)) { // Engineering
		range_bonus += 2.0f;
	}
	if (t == EntityType::priest) {
		if (tech_known(techs, 18)) range_bonus += 3.0f; // Afterlife
		if (tech_known(techs, 119)) heal_rate = 8u;     // Medicine (2x heal rate)
	}

	if (tech_known(techs, 112) && is_building(t)) {
		maxhp += std::max(1u, maxhp / 5u);
	}
	if (tech_known(techs, 34) && is_nobility_unit(t)) {
		maxhp += std::max(1u, maxhp * 15u / 100u);
	}
	if (tech_known(techs, 21) && t == EntityType::priest) {
		maxhp *= 2u;
	}

	e.stats.maxhp = maxhp;
	e.stats.attack = atk;
	e.stats.attack_bld = atk_bld;
	e.armor = (uint8_t)std::min(255u, armor);
	e.pierce_armor = (uint8_t)std::min(255u, pierce_armor);
	e.range_bonus = range_bonus;
	e.reload_mult = reload_mult;
	e.heal_rate = heal_rate;
	if (preserve_hp_ratio) {
		if (old_hp >= old_maxhp)
			e.stats.hp = maxhp;
		else
			e.stats.hp = std::min(old_hp, maxhp);
	} else {
		e.stats.hp = maxhp;
	}
}

bool WorldView::try_convert(Entity &e, Entity &aggressor) {
	if (e.type == EntityType::town_center || e.type == EntityType::wonder || e.type == EntityType::farm)
		return false;
	if (!is_enemy(aggressor.playerid, e.playerid))
		return false;
	const Player &ap = w.players.at(aggressor.playerid);
	const bool needs_monotheism = is_building(e.type) || e.type == EntityType::priest;
	if (needs_monotheism && !tech_known(ap.techs, 19))
		return false;

	// Gradual conversion (~4 cycles = ~2.2s for units, ~6 cycles for buildings) instead of instant 1-frame flip.
	float needed = is_building(e.type) ? 6.0f : 4.0f;
	if (tech_known(ap.techs, 22)) // Astrology: +30% conversion speed
		needed /= 1.3f;
	if (tech_known(ap.techs, 20)) // Fanaticism: +50% conversion speed
		needed /= 1.5f;
	if (ap.init.civ == 2) // Babylonian: faster priest conversion/recharge
		needed *= 0.75f;
	if (e.playerid < w.players.size() && w.players[e.playerid].init.civ == 15) // Macedonian 4x conversion resistance
		needed *= 4.0f;
	aggressor.build_progress += 1.0f;
	if (aggressor.build_progress < needed)
		return false;
	aggressor.build_progress = 0.0f;

	unsigned prev_owner = e.playerid;
	for (Player &p : w.players)
		p.lost_entity(e.ref, false);

	unsigned player = aggressor.playerid;

	e.playerid = player;
	e.task_cancel();
	e.clear_orders();
	e.job_ref = invalid_ref;
	e.job_type = EntityType::max;
	if (is_tower(e.type) && !e.cargo.empty())
		w.converted_towers.emplace_back(e.ref);
	if (is_building(e.type)) {
		e.train_count = 0;
		e.train_left = 0;
		e.has_rally = false;
		e.research_id = 0;
		e.research_left = 0;
	}
	w.players.at(player).new_entity(e);
	apply_player_bonuses(e, w.players.at(player), true);
	++w.players.at(player).achievements.conversions;
	if (prev_owner < w.players.size() && prev_owner != player)
		++w.players.at(prev_owner).achievements.converted;

	return true;
}

void WorldView::collect(unsigned player, const Resources &res) {
	Player &p = w.players.at(player);
	p.res += res;
	if (res.wood > 0) p.achievements.wood += (uint64_t)res.wood;
	if (res.food > 0) p.achievements.food += (uint64_t)res.food;
	if (res.gold > 0) p.achievements.gold += (uint64_t)res.gold;
	if (res.stone > 0) p.achievements.stone += (uint64_t)res.stone;
	w.resources_out.emplace(player);
}

unsigned WorldView::map_w() const { return w.t.w; }
unsigned WorldView::map_h() const { return w.t.h; }
Terrain &WorldView::terrain() { return w.t; }
uint16_t WorldView::tile_at(unsigned x, unsigned y) { return w.t.tile_at(x, y); }

bool WorldView::building_at(int x, int y) const {
	if (x < 0 || y < 0)
		return true;
	return w.t.occupied((unsigned)x, (unsigned)y);
}

bool WorldView::resource_at(int x, int y) const {
	if (x < 0 || y < 0)
		return true;
	return w.t.resource_at((unsigned)x, (unsigned)y);
}

static float base_unit_speed(EntityType t) noexcept {
	// AoE1 base movement speeds in tiles/sec converted to tiles/tick at DEFAULT_TICKS_PER_SECOND (30 Hz).
	float tiles_per_sec = 1.20f;
	switch (t) {
	case EntityType::villager:
	case EntityType::worker_wood1:
	case EntityType::worker_wood2:
	case EntityType::worker_gold:
	case EntityType::worker_stone:
	case EntityType::worker_berries:
	case EntityType::worker_fish:
	case EntityType::worker_hunt:        tiles_per_sec = 1.10f; break;
	case EntityType::hoplite:
	case EntityType::phalanx:
	case EntityType::centurion:          tiles_per_sec = 0.90f; break;
	case EntityType::priest:             tiles_per_sec = 0.85f; break;
	case EntityType::scout:              tiles_per_sec = 2.00f; break;
	case EntityType::chariot:
	case EntityType::scythe_chariot:
	case EntityType::chariot_archer:     tiles_per_sec = 1.80f; break;
	case EntityType::camel_rider:        tiles_per_sec = 1.95f; break;
	case EntityType::cavalry:
	case EntityType::heavy_cavalry:
	case EntityType::cataphract:
	case EntityType::horse_archer:
	case EntityType::heavy_horse_archer: tiles_per_sec = 1.90f; break;
	case EntityType::war_elephant:
	case EntityType::armored_elephant:
	case EntityType::elephant_archer:    tiles_per_sec = 0.95f; break;
	case EntityType::stone_thrower:
	case EntityType::catapult:
	case EntityType::heavy_catapult:     tiles_per_sec = 0.75f; break;
	case EntityType::ballista:
	case EntityType::helepolis:          tiles_per_sec = 0.80f; break;
	case EntityType::fishing_ship:
	case EntityType::trade_ship:         tiles_per_sec = 1.30f; break;
	case EntityType::transport_ship:     tiles_per_sec = 1.45f; break;
	case EntityType::scout_ship:         tiles_per_sec = 1.60f; break;
	case EntityType::war_galley:         tiles_per_sec = 1.70f; break;
	case EntityType::trireme:
	case EntityType::fire_galley:        tiles_per_sec = 1.75f; break;
	case EntityType::bird1:              tiles_per_sec = 1.50f; break;
	case EntityType::gazelle:            tiles_per_sec = 1.55f; break;
	case EntityType::wild_elephant:      tiles_per_sec = 1.05f; break;
	case EntityType::lion:               tiles_per_sec = 1.45f; break;
	case EntityType::alligator:          tiles_per_sec = 1.15f; break;
	default:                             tiles_per_sec = 1.20f; break;
	}
	return tiles_per_sec / (float)DEFAULT_TICKS_PER_SECOND;
}

float WorldView::move_speed(const Entity &e) const {
	float speed = base_unit_speed(e.type);
	if (e.playerid < w.players.size()) {
		const Player &p = w.players[e.playerid];
		speed *= civ_speed_mult(p.init.civ, e.type);
		if (p.priest_speed && e.type == EntityType::priest)
			speed *= 4.f;
		if (p.chariot_speed && e.type == EntityType::chariot_archer)
			speed *= 4.f;
		if (is_worker(e.type) && tech_known(p.techs, 28)) // Wheel
			speed *= 1.3f;
		if (is_worker(e.type) && tech_known(p.techs, 23)) // Jihad
			speed *= 1.25f;
		if (e.type == EntityType::priest && tech_known(p.techs, 24)) // Polytheism
			speed *= 1.4f;
		if ((e.type == EntityType::hoplite || e.type == EntityType::phalanx || e.type == EntityType::centurion)
			&& tech_known(p.techs, 113)) // Aristocracy
			speed *= 1.25f;
	}
	if (e.speed_cap > 0.0f && e.state == EntityState::moving)
		speed = std::min(speed, e.speed_cap);
	return speed;
}

void World::tick_entities() {
	ZoneScoped;

	WorldView wv(*this);
	died_entities.clear();
	killed_entities.clear();
	std::vector<std::pair<IdPoolRef, IdPoolRef>> embark_pairs;
	std::vector<IdPoolRef> unload_ships;

	unit_tiles.assign((size_t)t.w * t.h, 0);
	alive_units.clear();
	has_tower.assign(players.size(), 0);
	for (auto &kv : entities) {
		const Entity &u = kv.second;
		if (is_tower(u.type) && u.built && u.is_alive() && u.playerid < has_tower.size())
			has_tower[u.playerid] = 1;
		if (!u.is_alive() || is_building(u.type) || is_resource(u.type) || u.type == EntityType::bird1)
			continue;
		alive_units.push_back(u.ref);
		int ux = (int)u.x, uy = (int)u.y;
		if (ux >= 0 && uy >= 0 && (unsigned)ux < t.w && (unsigned)uy < t.h)
			unit_tiles[(size_t)uy * t.w + (unsigned)ux] = 1;
	}


	auto siege_flight_ticks = [](EntityType t) -> unsigned {
		switch (t) {
		case EntityType::stone_thrower:
		case EntityType::catapult:
		case EntityType::heavy_catapult:
			return 24u;
		case EntityType::ballista:
		case EntityType::helepolis:
		case EntityType::ballista_tower:
			return 14u;
		default:
			return 0u;
		}
	};
	auto try_auto_aggro = [&](Entity &unit) -> bool {
		if (unit.attack_move.active)
			return false; // tick_attack_move picks the targets
		const bool tower = is_tower(unit.type) && unit.built;
		const bool offensive = is_combat_unit(unit.type);
		if (unit.type == EntityType::priest) {
			float pr = 7.0f + std::max(0.0f, unit.range_bonus);
			float best_d2 = pr * pr;
			Entity *best = nullptr;
			for (auto &okv : entities) {
				Entity &other = okv.second;
				if (!other.is_alive() || other.playerid == Player::gaia || wv.is_enemy(unit.playerid, other.playerid) || other.ref == unit.ref)
					continue;
				if (is_building(other.type) || is_resource(other.type) || other.stats.hp >= other.stats.maxhp)
					continue;
				float dx = other.x - unit.x, dy = other.y - unit.y;
				float d2 = dx * dx + dy * dy;
				if (d2 < best_d2) {
					best_d2 = d2;
					best = &other;
				}
			}
			return best && unit.task_attack(*best);
		}
		if (!tower && !offensive)
			return false;
		const float search_r = aggro_radius(unit.type) + std::max(0.0f, unit.range_bonus);
		float best_d2 = search_r * search_r;
		Entity *best = nullptr;
		bool best_is_unit = false;
		for (auto &okv : entities) {
			Entity &other = okv.second;
			if (!other.is_alive() || is_resource(other.type) || (!wv.is_enemy(unit.playerid, other.playerid) && !(other.playerid == Player::gaia && is_predator(other.type))))
				continue;
			if (tower && !unit.in_range(other))
				continue;
			if (is_boat(unit.type) && !boat_can_reach(unit, other))
				continue;
			if ((unit.type == EntityType::stone_thrower || unit.type == EntityType::catapult || unit.type == EntityType::heavy_catapult)
				&& !unit.in_range(other) && ((other.x - unit.x) * (other.x - unit.x) + (other.y - unit.y) * (other.y - unit.y) < 4.0f))
				continue;
			float dx = other.x - unit.x, dy = other.y - unit.y;
			float d2 = dx * dx + dy * dy;
			if (d2 > best_d2)
				continue;
			bool other_is_unit = !is_building(other.type) || is_tower(other.type);
			if (!best || (other_is_unit && !best_is_unit) || (other_is_unit == best_is_unit && d2 < best_d2)) {
				best_d2 = d2;
				best = &other;
				best_is_unit = other_is_unit;
			}
		}
		if (!best)
			return false;
		if (tower) {
			unit.target_ref = best->ref;
			unit.angle = std::atan2(best->y - unit.y, best->x - unit.x);
			unit.subimage = 25;
			unit.state = EntityState::attack;
			return true;
		}
		return unit.task_attack(*best);
	};

	for (auto &kv : entities) {
		Entity &ent = kv.second;

		if (is_resource(ent.type) && ent.is_alive())
			continue;

		if (is_building(ent.type)) {
			if (!ent.is_alive()) {
				if (!ent.imgtick(1))
					killed_entities.emplace(ent.ref);
				continue;
			}

			if (ent.stats.hp < ent.stats.maxhp) {
				unsigned builders = 0;

				for (IdPoolRef uref : alive_units) {
					Entity *vilp = entities.try_get(uref);
					if (!vilp)
						continue;
					Entity &vil = *vilp;
					if (!vil.is_alive() || !is_worker(vil.type) || vil.playerid != ent.playerid)
						continue;
					if (vil.state != EntityState::build || vil.target_ref != ent.ref)
						continue;
					if (near_building_edge(vil, ent))
						builders++;
				}

				if (builders) {
					const bool was_built = ent.built;
					if (was_built && ent.type == EntityType::wonder) {
						// Repairing an already-completed Wonder must never touch ent.build_progress
						// (its fractional year countdown) or reset ent.food_left!
						if (players.at(ent.playerid).steroids) {
							ent.stats.hp = ent.stats.maxhp;
						} else if (ticks % 4u == 0u) {
							ent.stats.hp = std::min(ent.stats.maxhp, ent.stats.hp + builders);
						}
						if (ent.stats.hp >= ent.stats.maxhp || (ticks % 4u == 0u))
							dirty_entities.emplace(ent.ref);
					} else {
						const EntityInfo &info = entity_info.at((unsigned)ent.type);
						unsigned seconds = std::max(1u, info.build_time);
						if (players.at(ent.playerid).steroids) {
							ent.stats.hp = ent.stats.maxhp;
						} else {
							float build_mult = (ent.playerid < players.size() && tech_known(players[ent.playerid].techs, 112)) ? 1.33f : 1.0f;
							ent.build_progress += builders * build_mult * (float)ent.stats.maxhp / (seconds * DEFAULT_TICKS_PER_SECOND);
						}
						while (ent.build_progress >= 1.f && ent.stats.hp < ent.stats.maxhp) {
							ent.stats.hp++;
							ent.build_progress -= 1.f;
						}
						if (ent.stats.hp >= ent.stats.maxhp) {
							ent.build_progress = 0;
							ent.built = true;
							if (ent.type == EntityType::farm && ent.food_left > 0) {
								bool already_farmed = false;
								for (auto &wkv : entities) {
									const Entity &other = wkv.second;
									if (!other.is_alive() || !is_worker(other.type) || other.playerid != ent.playerid)
										continue;
									if (other.target_ref == ent.ref && (other.state == EntityState::attack || other.state == EntityState::attack_follow)) {
										already_farmed = true;
										break;
									}
								}
								if (!already_farmed) {
									for (auto &wkv : entities) {
										Entity &vil = wkv.second;
										if (vil.playerid != ent.playerid || !vil.is_alive() || !is_worker(vil.type))
											continue;
										if (vil.state == EntityState::build && vil.target_ref == ent.ref) {
											if (vil.task_farm(ent))
												dirty_entities.emplace(vil.ref);
											break;
										}
									}
								}
							} else if (!was_built && ent.type == EntityType::wonder) {
								// AoE1 tact_wnd.cpp: initial Wonder completion starts the 2000-year victory countdown.
								ent.food_left = 2000;
								ent.build_progress = 0.0f;
							}
							refresh_techs(ent.playerid);
							dirty_entities.emplace(ent.ref);
						} else if (((unsigned)ent.stats.hp & 1u) == 0u || ent.build_progress == 0.f) {
							dirty_entities.emplace(ent.ref);
						}
					}
				}
			}
			if (ent.built && ent.research_id) {
				if (!ent.research_left) {
					const TechInfo *tech = tech_info(ent.research_id);
					unsigned seconds = tech ? std::max(1u, tech->seconds) : 1u;
					ent.research_left = players.at(ent.playerid).steroids ? 1 : seconds * DEFAULT_TICKS_PER_SECOND;
				}
				if (ent.research_left)
					ent.research_left--;
				if (!ent.research_left) {
					unsigned tech = ent.research_id;
					ent.research_id = 0;
					Player &p = players.at(ent.playerid);
					tech_set(p.techs, tech);
					resources_out.emplace(ent.playerid);
					if (tech == 101) p.age = 2;
					if (tech == 102) p.age = 3;
					if (tech == 103) p.age = 4;
					if (tech == 81 || tech == 31 || tech == 80) {
						unsigned bonus = (tech == 80) ? 125u : 75u;
						for (auto &fkv : entities) {
							Entity &fe = fkv.second;
							if (fe.is_alive() && fe.type == EntityType::farm && fe.playerid == ent.playerid && fe.food_left > 0) {
								fe.food_left += bonus;
								dirty_entities.emplace(fe.ref);
							}
						}
					}
					for (auto &kv : entities) {
						Entity &other = kv.second;
						if (other.playerid != ent.playerid || !other.is_alive())
							continue;
						const bool upgraded = (is_building(other.type) ? upgrade_building(other.type, tech) : upgrade_unit(other.type, tech)) != other.type;
						if (upgraded) {
							EntityType next = is_building(other.type) ? upgrade_building(other.type, tech) : upgrade_unit(other.type, tech);
							unsigned prev_hp = other.stats.hp;
							unsigned prev_maxhp = other.stats.maxhp;
							if (is_building(other.type)) {
								t.remove_building(other.type, (unsigned)other.x, (unsigned)other.y);
								other.upgrade_to(next);
								t.add_building(other.type, (unsigned)other.x, (unsigned)other.y);
							} else {
								other.upgrade_to(next);
							}
							other.stats.hp = prev_hp;
							other.stats.maxhp = prev_maxhp;
						}
						const unsigned old_hp = other.stats.hp;
						const unsigned old_maxhp = other.stats.maxhp;
						const unsigned old_atk = other.stats.attack;
						const unsigned old_atk_bld = other.stats.attack_bld;
						const uint8_t old_armor = other.armor;
						const uint8_t old_parmor = other.pierce_armor;
						const float old_range = other.range_bonus;
						const float old_reload = other.reload_mult;
						const uint8_t old_heal = other.heal_rate;
						apply_player_bonuses(other, p, true);
						if ((tech == 21 || tech == 34 || tech == 112)
							&& other.stats.maxhp > old_maxhp
							&& (!is_building(other.type) || other.built)) {
							other.stats.hp = std::min(other.stats.maxhp, old_hp + (other.stats.maxhp - old_maxhp));
						}
						if (upgraded || other.stats.hp != old_hp || other.stats.maxhp != old_maxhp
							|| other.stats.attack != old_atk || other.stats.attack_bld != old_atk_bld
							|| other.armor != old_armor || other.pierce_armor != old_parmor
							|| other.range_bonus != old_range || other.reload_mult != old_reload
							|| other.heal_rate != old_heal) {
							dirty_entities.emplace(other.ref);
						}
					}
					refresh_techs(ent.playerid);
					dirty_entities.emplace(ent.ref);
				} else if (ent.research_left % 3u == 0u || ent.research_left <= 1u) {
					dirty_entities.emplace(ent.ref);
				}
			} else if (ent.built && ent.train_count) {
				if (!ent.train_left) {
					unsigned seconds = std::max(1u, entity_info.at((unsigned)ent.train_type).build_time);
					ent.train_left = players.at(ent.playerid).steroids ? 1 : seconds * DEFAULT_TICKS_PER_SECOND;
				}

				if (ent.train_left)
					ent.train_left--;

				if (!ent.train_left) {
					int span = std::max(1, (int)entity_info.at((unsigned)ent.type).size);
					IdPoolRef spawned = spawn_beside(ent.train_type, ent.playerid, ent.x + span / 2.f + 0.6f, ent.y + 0.5f);
					if (spawned == invalid_ref) {
						ent.train_left = 1;
					} else {
						if (ent.has_rally)
							send_to_rally(spawned, ent.rally_x, ent.rally_y);
						ent.queue_erase(0);
						if (ent.train_count) {
							unsigned seconds = std::max(1u, entity_info.at((unsigned)ent.train_type).build_time);
							ent.train_left = players.at(ent.playerid).steroids ? 1 : seconds * DEFAULT_TICKS_PER_SECOND;
						}
					}
					dirty_entities.emplace(ent.ref);
				} else if (ent.train_left % 3u == 0u || ent.train_left <= 1u) {
					dirty_entities.emplace(ent.ref);
				}
			}
			if (ent.built && ent.type == EntityType::wonder && ent.food_left > 0 && !gameover) {
				// AoE1 tact_wnd.cpp: countdown advances 2 game-years per game-second (1000s total).
				const bool fast = ent.playerid < players.size() && players[ent.playerid].steroids;
				ent.build_progress += fast ? 10.0f : (2.0f / (float)DEFAULT_TICKS_PER_SECOND);
				if (ent.build_progress >= 1.0f) {
					unsigned dec = (unsigned)ent.build_progress;
					ent.build_progress -= (float)dec;
					ent.food_left = ent.food_left > dec ? (ent.food_left - dec) : 0u;
					dirty_entities.emplace(ent.ref);
					if (ent.food_left == 0 && ent.playerid < players.size()) {
						stop(players[ent.playerid].init.team);
						return;
					}
				}
			}
			if (!is_tower(ent.type) || !ent.built)
				continue;
		}

		bool alive = ent.is_alive();
		bool dirty = ent.tick(wv), tdirty = false;
		bool more = ent.imgtick(1);

		// Transport ship embark check for approaching land units.
		if (alive && ent.embark_target != invalid_ref && !is_building(ent.type) && !is_boat(ent.type) && !is_resource(ent.type)) {
			Entity *ship = entities.try_get(ent.embark_target);
			const unsigned cap = (ship && ship->is_alive() && ship->type == EntityType::transport_ship
				&& ship->playerid < players.size() && is_ally(ent.playerid, ship->playerid))
				? ship->transport_capacity(tech_known(players[ship->playerid].techs, 8))
				: 0u;
			if (!ship || !cap || ship->cargo.size() >= cap) {
				ent.embark_target = invalid_ref;
				dirty = true;
			} else {
				float dx = ent.x - ship->x, dy = ent.y - ship->y;
				float d2 = dx * dx + dy * dy;
				if (d2 <= 2.5f * 2.5f || (ent.state == EntityState::alive && d2 <= 3.5f * 3.5f)) {
					embark_pairs.emplace_back(ent.ref, ship->ref);
				} else if (ent.state == EntityState::alive) {
					ent.embark_target = invalid_ref;
					dirty = true;
				}
			}
		}

		// Transport ship disembark check when reaching coastal water tile.
		if (alive && ent.type == EntityType::transport_ship && ent.unload_pending && !ent.cargo.empty()) {
			float dx = ent.x - ent.unload_x, dy = ent.y - ent.unload_y;
			float d2 = dx * dx + dy * dy;
			if (d2 <= 2.5f * 2.5f || (ent.state == EntityState::alive && d2 <= 3.5f * 3.5f)) {
				unload_ships.push_back(ent.ref);
			} else if (ent.state == EntityState::alive) {
				ent.unload_pending = false;
				dirty = true;
			}
		}

		// Merchant Ship (Trade Ship) dock-to-dock trading loop (AoE1 tact_trd.cpp).
		if (alive && ent.type == EntityType::trade_ship && ent.trade_phase != 0 && ent.playerid < players.size()) {
			auto near_dock = [](const Entity &ship, const Entity &dock) -> bool {
				int span = std::max(1, (int)entity_info.at((unsigned)dock.type).size);
				float x0 = (float)((int)dock.x - span / 2), y0 = (float)((int)dock.y - span / 2);
				float cx = std::clamp(ship.x, x0, x0 + span);
				float cy = std::clamp(ship.y, y0, y0 + span);
				float dx = ship.x - cx, dy = ship.y - cy;
				return dx * dx + dy * dy <= 2.35f * 2.35f;
			};
			auto find_home_dock = [&](unsigned pid, float sx, float sy) -> Entity * {
				Entity *best = nullptr;
				float best_d2 = 1e9f;
				for (auto &dkv : entities) {
					Entity &d = dkv.second;
					if (!d.is_alive() || !d.built || d.type != EntityType::dock || d.playerid != pid)
						continue;
					float dx = d.x - sx, dy = d.y - sy;
					float d2 = dx * dx + dy * dy;
					if (d2 < best_d2) {
						best_d2 = d2;
						best = &d;
					}
				}
				return best;
			};
			auto sail_to_dock = [&](Entity &ship, const Entity &dock) -> bool {
				float gx = dock.x, gy = dock.y;
				if (!snap_goal(wv, ship.type, gx, gy, ship.ref))
					return false;
				return ship.task_move(gx, gy);
			};

			if (ent.trade_phase == 1) {
				Entity *foreign = entities.try_get(ent.trade_dock);
				if (!foreign || !foreign->is_alive() || !foreign->built || foreign->type != EntityType::dock || foreign->playerid == ent.playerid) {
					ent.trade_phase = 0;
					ent.trade_dock = invalid_ref;
					dirty = true;
				} else if (near_dock(ent, *foreign)) {
					Entity *home = entities.try_get(ent.home_dock);
					if (!home || !home->is_alive() || !home->built || home->type != EntityType::dock || home->playerid != ent.playerid) {
						home = find_home_dock(ent.playerid, ent.x, ent.y);
						ent.home_dock = home ? home->ref : invalid_ref;
					}
					if (!home) {
						ent.trade_phase = 0;
						dirty = true;
					} else {
						Player &p = players[ent.playerid];
						int *stock = ent.trade_res == 1 ? &p.res.food : (ent.trade_res == 2 ? &p.res.stone : &p.res.wood);
						unsigned give = (unsigned)std::min(20, std::max(0, *stock));
						if (give > 0) {
							*stock -= (int)give;
							resources_out.emplace(ent.playerid);
							float dx = foreign->x - home->x, dy = foreign->y - home->y;
							float mod = (dx * dx + dy * dy) * 0.00025125628f * 0.7f;
							if (p.init.civ == 14) // Palmyran 2x trade bonus
								mod *= 2.0f;
							if (mod < 0.35f)
								mod = 0.35f;
							unsigned gold = (unsigned)std::min(75.0f, std::max(1.0f, std::round((float)give * mod)));
							ent.trade_gold = (uint16_t)gold;
							ent.food_left = gold;
							ent.trade_phase = 2;
							sail_to_dock(ent, *home);
							dirty = true;
						}
					}
				} else if (ent.state == EntityState::alive && ((ticks + ent.ref.first) % 15u == 0u)) {
					if (sail_to_dock(ent, *foreign))
						dirty = true;
				}
			} else if (ent.trade_phase == 2) {
				Entity *home = entities.try_get(ent.home_dock);
				if (!home || !home->is_alive() || !home->built || home->type != EntityType::dock || home->playerid != ent.playerid) {
					home = find_home_dock(ent.playerid, ent.x, ent.y);
					ent.home_dock = home ? home->ref : invalid_ref;
				}
				if (!home) {
					ent.trade_phase = 0;
					dirty = true;
				} else if (near_dock(ent, *home)) {
					if (ent.trade_gold > 0)
						wv.collect(ent.playerid, Resources(0, 0, ent.trade_gold, 0));
					ent.trade_gold = 0;
					ent.food_left = 0;
					Entity *foreign = entities.try_get(ent.trade_dock);
					if (foreign && foreign->is_alive() && foreign->built && foreign->type == EntityType::dock && foreign->playerid != ent.playerid) {
						ent.trade_phase = 1;
						sail_to_dock(ent, *foreign);
					} else {
						ent.trade_phase = 0;
						ent.trade_dock = invalid_ref;
					}
					dirty = true;
				} else if (ent.state == EntityState::alive && ((ticks + ent.ref.first) % 15u == 0u)) {
					if (sail_to_dock(ent, *home))
						dirty = true;
				}
			}
		}

		if (ent.attack_move.active)
			tick_attack_move(ent, dirty);
		if (alive && ent.is_alive() && is_worker(ent.type))
			tick_shelter(ent, dirty);

		// Idle auto-aggro for offensive units and built defensive towers using monotonic world ticks
		// (avoids static counter modulo resonance that previously skipped entity IDs permanently).
		if (alive && ent.state == EntityState::alive && ent.playerid != Player::gaia
			&& ((ticks + ent.ref.first) % 10u == 0u)) {
			if (try_auto_aggro(ent))
				dirty = true;
		}

		// Gaia fauna AI: predators aggro nearby land units; idle fauna gently wander.
		if (alive && ent.playerid == Player::gaia && is_fauna(ent.type)) {
			if (ent.state == EntityState::alive && is_predator(ent.type) && ((ticks + ent.ref.first) % 15u == 0u)) {
				float aggro_r = (ent.type == EntityType::lion) ? 5.0f : 4.2f;
				float best_d2 = aggro_r * aggro_r;
				Entity *prey = nullptr;
				for (auto &pkv : entities) {
					Entity &cand = pkv.second;
					if (!cand.is_alive() || cand.playerid == Player::gaia || is_building(cand.type) || is_resource(cand.type) || is_boat(cand.type) || cand.type == EntityType::bird1)
						continue;
					float dx = cand.x - ent.x, dy = cand.y - ent.y;
					float d2 = dx * dx + dy * dy;
					if (d2 < best_d2) {
						best_d2 = d2;
						prey = &cand;
					}
				}
				if (prey && ent.task_attack(*prey))
					dirty = true;
			} else if (ent.state == EntityState::alive && ((ticks + ent.ref.first * 17u) % 140u == 0u)) {
				// Gentle idle graze/wander (2-4 tiles on passable land)
				uint32_t h = (uint32_t)(ticks * 2654435761u ^ ent.ref.first * 2246822519u);
				float ang = (float)(h & 0xFFu) * (6.2831853f / 256.0f);
				float dist = 1.5f + (float)((h >> 8) & 0xFFu) * (2.5f / 256.0f);
				float wx = std::clamp(ent.x + std::cos(ang) * dist, 1.5f, (float)t.w - 1.5f);
				float wy = std::clamp(ent.y + std::sin(ang) * dist, 1.5f, (float)t.h - 1.5f);
				if (tile_passable(wv, ent.type, (int)wx, (int)wy)) {
					std::vector<std::pair<int, int>> wp;
					if (find_tile_path(wv, ent.type, ent.x, ent.y, wx, wy, wp, ent.ref)) {
						ent.task_move(wx, wy);
						dirty = true;
					}
				}
			}
		}

		if (alive && !ent.is_alive())
			died_entities.emplace(ent.ref);

		switch (ent.state) {
			case EntityState::dying:
				if (!more) {
					if (is_boat(ent.type)) {
						spawn_particle(ParticleType::explode1, ent.x, ent.y);
						killed_entities.emplace(ent.ref);
					} else {
						ent.decay();
						dirty = true;
					}
				}
				break;
			case EntityState::decaying:
				if (!more && !ent.is_harvestable_carcass())
					killed_entities.emplace(ent.ref);
				break;
			case EntityState::attack: {
				Entity *t = entities.try_get(ent.target_ref);
				const bool hunt_carcass = t && is_worker(ent.type) && is_huntable(t->type) && t->state == EntityState::decaying && t->food_left > 0;

				if (!t || (!t->is_alive() && !hunt_carcass) || (is_worker(ent.type) && is_stump(t->type))) {
					ent.task_cancel();
					dirty = true;
					break;
				}

				if (ent.state == EntityState::attack) {
					Entity *gt = entities.try_get(ent.target_ref);
					const bool farm_work = gt && gt->is_alive() && gt->type == EntityType::farm && gt->playerid == ent.playerid && gt->built && is_worker(ent.type);
					const bool carcass_work = gt && is_worker(ent.type) && is_huntable(gt->type) && gt->state == EntityState::decaying && gt->food_left > 0;
					const bool res_work = gt && gt->is_alive() && (is_resource(gt->type) || is_fish(gt->type) || (is_tree(gt->type) && !is_stump(gt->type)))
						&& (is_worker(ent.type) || (ent.type == EntityType::fishing_ship && is_fish(gt->type)));
					if ((farm_work || res_work || carcass_work) && ent.in_range(*gt)) {
						// Decomp continuous gather: work_rate * dt (act_gath.cpp:350), decoupled from animation frames.
						float rate = 0.45f;
						if (farm_work)
							rate = 0.36f;
						else if (carcass_work)
							rate = 0.55f;
						else if (is_tree(gt->type))
							rate = 0.55f;
						else if (gt->type == EntityType::gold || gt->type == EntityType::stone)
							rate = 0.50f;
						else if (gt->type == EntityType::berries)
							rate = 0.40f;
						else if (is_fish(gt->type))
							rate = ent.type == EntityType::fishing_ship ? 0.60f : 0.50f;
						if (ent.playerid < players.size()) {
							const Player &gp = players[ent.playerid];
							rate *= civ_gather_mult(gp.init.civ, gt->type);
							if (is_tree(gt->type)) {
								float wmult = 1.0f;
								if (tech_known(gp.techs, 107)) wmult += 0.15f; // Woodworking
								if (tech_known(gp.techs, 32))  wmult += 0.15f; // Artisanship
								if (tech_known(gp.techs, 110)) wmult += 0.15f; // Craftsmanship
								rate *= wmult;
							} else if (gt->type == EntityType::gold) {
								float gmult = 1.0f;
								if (tech_known(gp.techs, 108)) gmult += 0.30f; // Gold Mining
								if (tech_known(gp.techs, 30))  gmult += 0.25f; // Coinage
								rate *= gmult;
							} else if (gt->type == EntityType::stone) {
								float smult = 1.0f;
								if (tech_known(gp.techs, 109)) smult += 0.30f; // Stone Mining
								if (tech_known(gp.techs, 111)) smult += 0.30f; // Siegecraft
								rate *= smult;
							}
						}
						ent.build_progress += rate / (float)DEFAULT_TICKS_PER_SECOND;
						if (ent.build_progress >= 1.0f) {
							unsigned take = (unsigned)ent.build_progress;
							ent.build_progress -= (float)take;
							if (farm_work) {
								unsigned got = std::min(take, gt->food_left);
								wv.collect(ent.playerid, Resources(0, got, 0, 0));
								if (gt->food_left <= got) {
									gt->food_left = 0;
									if (gt->die())
										died_entities.emplace(gt->ref);
									ent.task_cancel();
									dirty = true;
								} else {
									gt->food_left -= got;
								}
								dirty_entities.emplace(gt->ref);
							} else if (carcass_work) {
								unsigned got = std::min(take, gt->food_left);
								wv.collect(ent.playerid, Resources(0, got, 0, 0));
								if (gt->food_left <= got) {
									gt->food_left = 0;
									killed_entities.emplace(gt->ref);
									ent.task_cancel();
									dirty = true;
								} else {
									gt->food_left -= got;
								}
								dirty_entities.emplace(gt->ref);
							} else if (is_fish(gt->type)) {
								unsigned got = std::min(take, gt->food_left);
								wv.collect(ent.playerid, Resources(0, got, 0, 0));
								if (gt->food_left <= got) {
									gt->food_left = 0;
									this->t.remove_resource((unsigned)gt->x, (unsigned)gt->y);
									if (gt->die())
										died_entities.emplace(gt->ref);
									killed_entities.emplace(gt->ref);
									ent.task_cancel();
									dirty = true;
								} else {
									gt->food_left -= got;
								}
								dirty_entities.emplace(gt->ref);
							} else if (is_tree(gt->type)) {
								unsigned got = std::min(take, gt->stats.hp);
								wv.collect(ent.playerid, Resources(got, 0, 0, 0));
								if (gt->stats.hp <= got) {
									this->t.remove_resource((unsigned)gt->x, (unsigned)gt->y);
									gt->type = EntityType::dead_tree1;
									gt->stats.type = EntityType::dead_tree1;
									gt->stats.hp = 0;
									gt->state = EntityState::alive;
									ent.task_cancel();
									dirty = true;
								} else {
									gt->stats.hp -= got;
								}
								dirty_entities.emplace(gt->ref);
							} else if (gt->type == EntityType::berries || gt->type == EntityType::gold || gt->type == EntityType::stone) {
								unsigned got = std::min(take, gt->stats.hp);
								if (gt->type == EntityType::berries)
									wv.collect(ent.playerid, Resources(0, got, 0, 0));
								else if (gt->type == EntityType::gold)
									wv.collect(ent.playerid, Resources(0, 0, got, 0));
								else
									wv.collect(ent.playerid, Resources(0, 0, 0, got));
								if (gt->stats.hp <= got) {
									gt->stats.hp = 0;
									this->t.remove_resource((unsigned)gt->x, (unsigned)gt->y);
									if (gt->die())
										died_entities.emplace(gt->ref);
									killed_entities.emplace(gt->ref);
									ent.task_cancel();
									dirty = true;
								} else {
									gt->stats.hp -= got;
								}
								dirty_entities.emplace(gt->ref);
							}
						}
					}
				}
				if (!more && ent.in_strike_range(*t)) {
					// Gatherers are handled continuously above; skip strike-frame deposit to avoid double-collecting.
					const bool cont_gather = (is_worker(ent.type) || (ent.type == EntityType::fishing_ship && is_fish(t->type)))
						&& (is_resource(t->type) || is_fish(t->type) || (is_tree(t->type) && !is_stump(t->type))
							|| (t->type == EntityType::farm && t->playerid == ent.playerid && t->built)
							|| (is_huntable(t->type) && t->state == EntityState::decaying && t->food_left > 0));
					if (cont_gather)
						break;
					ent.proj_tx = t->x;
					ent.proj_ty = t->y;
					dirty = true;

					// Delay siege projectile damage until the exact tick the projectile lands so visuals and death stay in sync.
					if (unsigned flight = siege_flight_ticks(ent.type); flight > 0 && t->is_alive()) {
						pending_projectiles.push_back(PendingProjectile{
							ent.ref, ent.type, ent.playerid,
							ent.stats.attack, ent.stats.attack_bld,
							t->ref, t->x, t->y, flight
						});
						break;
					}

					// prevent killing the entity twice. yes i've debug tested this can happen
					bool was_alive = t->is_alive();
					//printf("TODO attack (%u,%u) to (%u,%u)\n", ent.ref.first, ent.ref.second, ent.target_ref.first, ent.target_ref.second);
					if (was_alive) {
						dirty |= t->hit(wv, ent);
						if (is_tower(ent.type))
							dirty = true;
						dirty_entities.emplace(t->ref);
					}

					auto it = died_entities.find(t->ref);
					// if t died just now
					if (!t->is_alive()) {
						if (is_building(t->type))
							spawn_particle(ParticleType::explode2, t->x, t->y);

						died_entities.emplace(t->ref);
						// Hunter stays locked on a freshly killed huntable carcass with meat so it walks up and gathers!
						if (!(is_worker(ent.type) && is_huntable(t->type) && t->state == EntityState::decaying && t->food_left > 0)) {
							ent.task_cancel();
							// Immediately chain to next nearby enemy so Hoplites, Stone Throwers, and towers keep attacking.
							try_auto_aggro(ent);
						} else {
							ent.task_attack(*t);
						}
						dirty = true;
					}

					// if t died just now, remove from player
					if (!t->is_alive() && was_alive) {
						if (is_resource(t->type)) {
							killed_entities.emplace(t->ref);
							ent.task_cancel();
							dirty = true;
						} else if (t->type == EntityType::farm && t->playerid == ent.playerid) {
							ent.task_cancel();
							dirty = true;
						} else if (t->playerid != Player::gaia) { // update score but ensure entity isn't owned by gaia
							if (is_building(t->type))
								players[ent.playerid].killed_building();
							else
								players[ent.playerid].killed_unit();
						}
					}

					// TODO conversion is not detected!
				}
				break;
			}
		}

		if (dirty)
			dirty_entities.emplace(ent.ref);
	}

	// Resolve in-flight siege projectiles on the exact tick they land.
	for (auto pit = pending_projectiles.begin(); pit != pending_projectiles.end();) {
		PendingProjectile &p = *pit;
		Entity *tgt = entities.try_get(p.target_ref);
		if (tgt && tgt->is_alive()) {
			p.tx = tgt->x;
			p.ty = tgt->y;
		}
		if (p.ticks_left > 1) {
			--p.ticks_left;
			++pit;
			continue;
		}

		Entity *sh = entities.try_get(p.shooter_ref);
		if (tgt && tgt->is_alive()) {
			bool was_alive = true;
			if (sh) {
				tgt->hit(wv, *sh);
			} else {
				unsigned dmg = tgt->is_building() ? p.attack_bld : p.attack_unit;
				if (dmg > 0u) {
					unsigned arm = is_pierce_siege_projectile(p.shooter_type) ? (unsigned)tgt->pierce_armor : (unsigned)tgt->armor;
					dmg = dmg > arm ? (dmg - arm) : 1u;
				}
				if (tgt->stats.hp <= dmg)
					tgt->die();
				else
					tgt->stats.hp -= dmg;
			}
			dirty_entities.emplace(tgt->ref);
			if (!tgt->is_alive() && was_alive) {
				if (is_building(tgt->type))
					spawn_particle(ParticleType::explode2, tgt->x, tgt->y);
				died_entities.emplace(tgt->ref);
				if (tgt->playerid != Player::gaia && p.shooter_pid < players.size()) {
					if (is_building(tgt->type))
						players[p.shooter_pid].killed_building();
					else
						players[p.shooter_pid].killed_unit();
				}
				if (sh && sh->is_alive() && sh->target_ref == tgt->ref) {
					sh->proj_tx = p.tx;
					sh->proj_ty = p.ty;
					sh->task_cancel();
					try_auto_aggro(*sh);
					dirty_entities.emplace(sh->ref);
				}
			}
		}

		// Catapult line: area splash damage at impact point on the exact landing tick.
		if (p.shooter_type == EntityType::stone_thrower || p.shooter_type == EntityType::catapult || p.shooter_type == EntityType::heavy_catapult) {
			float splash_r = p.shooter_type == EntityType::heavy_catapult ? 1.6f : 1.25f;
			float sr2 = splash_r * splash_r;
			for (auto &skv : entities) {
				Entity &sp = skv.second;
				if (!sp.is_alive() || sp.ref == p.target_ref || !wv.is_enemy(p.shooter_pid, sp.playerid) || is_resource(sp.type))
					continue;
				float sdx = sp.x - p.tx, sdy = sp.y - p.ty;
				if (sdx * sdx + sdy * sdy <= sr2) {
					unsigned sdmg = std::max(1u, p.attack_unit / 2u);
					sdmg = sdmg > (unsigned)sp.armor ? (sdmg - (unsigned)sp.armor) : 1u;
					if (sp.stats.hp <= sdmg) {
						if (sp.die()) {
							if (is_building(sp.type))
								spawn_particle(ParticleType::explode2, sp.x, sp.y);
							died_entities.emplace(sp.ref);
							if (p.shooter_pid < players.size()) {
								if (is_building(sp.type))
									players[p.shooter_pid].killed_building();
								else
									players[p.shooter_pid].killed_unit();
							}
						}
					} else {
						sp.stats.hp -= sdmg;
					}
					dirty_entities.emplace(sp.ref);
				}
			}
		}

		pit = pending_projectiles.erase(pit);
	}

	// Complete queued transport ship embarkations (safe outside entities iteration).
	for (const auto &ep : embark_pairs) {
		Entity *u = entities.try_get(ep.first);
		Entity *ship = entities.try_get(ep.second);
		if (!u || !u->is_alive() || !ship || !ship->is_alive() || ship->type != EntityType::transport_ship)
			continue;
		if (ship->playerid >= players.size() || !is_ally(u->playerid, ship->playerid))
			continue;
		const unsigned cap = ship->transport_capacity(tech_known(players[ship->playerid].techs, 8));
		if (ship->cargo.size() >= cap) {
			u->embark_target = invalid_ref;
			dirty_entities.emplace(u->ref);
			continue;
		}
		Entity copy = *u;
		copy.embark_target = invalid_ref;
		copy.target_ref = invalid_ref;
		copy.unload_pending = false;
		copy.state = EntityState::alive;
		copy.path.clear();
		copy.path_i = 0;
		copy.autotask = false;
		ship->cargo.push_back(std::move(copy));
		ship->train_count = (unsigned)ship->cargo.size();
		dirty_entities.emplace(ship->ref);
		dirty_entities.erase(ep.first);
		nuke_ref(ep.first);
	}

	// Complete queued transport ship disembarkations (safe outside entities iteration).
	for (IdPoolRef sref : unload_ships) {
		Entity *ship = entities.try_get(sref);
		if (!ship || !ship->is_alive() || ship->type != EntityType::transport_ship || ship->cargo.empty())
			continue;
		int cx = (int)std::floor(ship->unload_x), cy = (int)std::floor(ship->unload_y);
		std::vector<Entity> remaining;
		for (Entity &passenger : ship->cargo) {
			float px = 0.0f, py = 0.0f;
			bool found = false;
			for (int pass = 0; pass < 2 && !found; ++pass) {
				const bool need_free = (pass == 0);
				for (int r = 0; r <= 5 && !found; ++r) {
					for (int dy = -r; dy <= r && !found; ++dy) {
						for (int dx = -r; dx <= r && !found; ++dx) {
							if (std::max(std::abs(dx), std::abs(dy)) != r)
								continue;
							int nx = cx + dx, ny = cy + dy;
							if (nx < 0 || ny < 0 || (unsigned)nx >= t.w || (unsigned)ny >= t.h)
								continue;
							TileType tt = Terrain::tile_type(t.tile_at((unsigned)nx, (unsigned)ny));
							if (is_water(tt) || tt == TileType::water_desert)
								continue;
							if (!tile_passable(wv, passenger.type, nx, ny))
								continue;
							float cand_x = nx + 0.5f, cand_y = ny + 0.5f;
							if (need_free && !wv.unit_space_free(cand_x, cand_y, passenger.type, invalid_ref, false))
								continue;
							px = cand_x;
							py = cand_y;
							found = true;
						}
					}
				}
			}
			if (!found) {
				remaining.push_back(std::move(passenger));
				continue;
			}
			auto ins = entities.emplace(passenger.type, passenger.playerid, px, py, passenger.angle, EntityState::alive);
			if (!ins.second) {
				remaining.push_back(std::move(passenger));
				continue;
			}
			IdPoolRef new_ref = ins.first->first;
			Entity &placed = ins.first->second;
			placed = passenger;
			placed.ref = new_ref;
			placed.x = px;
			placed.y = py;
			placed.state = EntityState::alive;
			placed.target_ref = invalid_ref;
			placed.embark_target = invalid_ref;
			placed.unload_pending = false;
			placed.autotask = false;
			placed.path.clear();
			placed.path_i = 0;
			if (placed.playerid < players.size())
				players[placed.playerid].new_entity(placed);
			announce_entity(placed);
			alive_units.push_back(new_ref);
		}
		ship->cargo = std::move(remaining);
		ship->train_count = (unsigned)ship->cargo.size();
		ship->unload_pending = false;
		dirty_entities.emplace(ship->ref);
	}

	garrison_arrivals();

	// now iterate all died entities
	for (IdPoolRef ref : died_entities) {
		Entity &ent = entities.at(ref);
		if (ent.type == EntityType::transport_ship && !ent.cargo.empty()) {
			ent.cargo.clear();
			ent.train_count = 0;
			dirty_entities.emplace(ref);
		}
		if (is_building(ent.type))
			this->t.remove_building(ent.type, (unsigned)ent.x, (unsigned)ent.y);
		eject_garrison(ent); // they survive when their tower is destroyed
		players[ent.playerid].lost_entity(ref);
	}

	// now iterate all killed entities
	for (IdPoolRef ref : killed_entities)
		nuke_ref(ref);
}

/** Iterate all particles and remove those whose animation has ended. */
void World::tick_particles() {
	ZoneScoped;

	for (auto it = particles.begin(); it != particles.end();) {
		Particle &p = it->second;
		if (!p.imgtick(1)) {
			particle_owner.erase(it->first);
			// no need to tell clients as they should already be able to detect this
			it = particles.erase(it);
		} else {
			++it;
		}
	}
}

bool World::has_building(unsigned player, EntityType type) const {
	for (auto it = entities.begin(); it != entities.end(); ++it) {
		const Entity &e = it->second;
		if (e.playerid == player && e.is_alive() && e.type == type && e.built)
			return true;
	}
	return false;
}

unsigned World::age_building_count(unsigned player, unsigned age) const {
	unsigned n = 0;
	auto count = [&](EntityType t) { if (has_building(player, t)) n++; };
	if (age <= 1) {
		count(EntityType::dock);
		count(EntityType::granary);
		count(EntityType::storage_pit);
		count(EntityType::barracks);
	} else if (age == 2) {
		count(EntityType::market);
		count(EntityType::archery_range);
		count(EntityType::stable);
	} else {
		count(EntityType::temple);
		count(EntityType::government_center);
		count(EntityType::siege_workshop);
		count(EntityType::academy);
	}
	return n;
}

bool World::can_train_unit(const Player &p, EntityType building, EntityType unit) const {
	return can_train(p.init.civ, p.age, p.techs, building, unit);
}

void World::refresh_techs(unsigned player) {
	if (player >= players.size())
		return;
	Player &p = players[player];
	bool changed = true;
	bool granted = false;
	while (changed) {
		changed = false;
		for (const TechInfo &tech : all_techs()) {
			if (tech.researchable || tech_known(p.techs, tech.id))
				continue;
			if (!civ_allows(tech.civs, p.init.civ) || p.age < tech.age)
				continue;
			unsigned have = 0, listed = 0;
			for (int pre : tech.prereq) {
				if (pre < 0)
					continue;
				listed++;
				if (tech_known(p.techs, (unsigned)pre))
					have++;
			}
			unsigned need = tech.req ? tech.req : listed;
			if (have < need)
				continue;
			if (tech.id == 74 && age_building_count(player, 1) < 2)
				continue;
			if (tech.id == 75 && age_building_count(player, 2) < 2)
				continue;
			if (tech.id == 76 && age_building_count(player, 3) < 2)
				continue;
			EntityType req_bld = required_building_for_tech(tech.id);
			if (req_bld != EntityType::max && !has_building(player, req_bld))
				continue;
			tech_set(p.techs, tech.id);
			changed = true;
			granted = true;
		}
	}
	if (granted)
		resources_out.emplace(player);
}

void World::refresh_player(unsigned player) {
	if (player >= players.size())
		return;
	Player &p = players[player];
	const bool logistics = tech_known(p.techs, 121);
	unsigned old_pop = p.pop, old_cap = p.pop_cap;
	unsigned pop2 = 0, housing = 0;
	for (auto it = entities.begin(); it != entities.end(); ++it) {
		const Entity &e = it->second;
		if (!e.is_alive())
			continue;
		for (const Entity &pass : e.cargo) {
			if (pass.playerid != player)
				continue;
			unsigned pu = pop_of(pass.type);
			pop2 += (logistics && is_logistics_unit(pass.type)) ? pu : (pu * 2u);
		}
		if (e.playerid != player)
			continue;
		unsigned u = pop_of(e.type);
		pop2 += (logistics && is_logistics_unit(e.type)) ? u : (u * 2u);
		if (e.built)
			housing += housing_of(e.type);
		if (is_building(e.type) && e.train_count)
			pop2 += queued_pop2(e, logistics);
	}
	p.pop = (pop2 + 1u) / 2u;
	p.pop_cap = std::min(scn.popcap, housing ? housing : 0u);
	if (p.pop != old_pop || p.pop_cap != old_cap)
		resources_out.emplace(player);
	refresh_techs(player);
}

/** Send a new unit to the rally point of its building. Workers and fishing ships start gathering if there is a resource. */
void World::send_to_rally(IdPoolRef ref, unsigned x, unsigned y) {
	Entity *unit = entities.try_get(ref);
	if (!unit)
		return;
	if (is_worker(unit->type) || unit->type == EntityType::fishing_ship) {
		for (auto &kv : entities) {
			Entity &res = kv.second;
			if (!is_resource(res.type) || is_stump(res.type) || !res.is_alive() || (unsigned)res.x != x || (unsigned)res.y != y)
				continue;
			if (is_fish(res.type) ? (unit->type == EntityType::fishing_ship || res.type == EntityType::fish_shore) : is_worker(unit->type)) {
				if (unit->task_attack(res))
					return;
			}
		}
	}
	unit->task_move(x + 0.5f, y + 0.5f);
}

IdPoolRef World::spawn_beside(EntityType type, unsigned player, float x, float y) {
	WorldView wv(*this);
	int gx = (int)x, gy = (int)y;
	bool have_tiles = unit_tiles.size() == (size_t)t.w * t.h;

	auto taken = [&](int tx, int ty) {
		if (tx < 0 || ty < 0 || (unsigned)tx >= t.w || (unsigned)ty >= t.h)
			return true;
		if (have_tiles)
			return unit_tiles[(size_t)ty * t.w + (unsigned)tx] != 0;
		for (IdPoolRef ref : alive_units) {
			const Entity *other = entities.try_get(ref);
			if (other && other->is_alive() && (int)other->x == tx && (int)other->y == ty)
				return true;
		}
		return false;
	};

	// Find nearest passable anchor tile within radius 6 to ensure spawned unit is on the same connected landmass/water body.
	int anchor_x = -1, anchor_y = -1;
	for (int r = 0; r <= 6 && anchor_x < 0; ++r) {
		for (int dy = -r; dy <= r && anchor_x < 0; ++dy) {
			for (int dx = -r; dx <= r && anchor_x < 0; ++dx) {
				if (std::max(std::abs(dx), std::abs(dy)) != r)
					continue;
				int nx = gx + dx, ny = gy + dy;
				if (tile_passable(wv, type, nx, ny)) {
					anchor_x = nx;
					anchor_y = ny;
				}
			}
		}
	}
	if (anchor_x < 0)
		return invalid_ref;

	std::vector<std::pair<int, int>> path;
	for (int r = 0; r <= 6; ++r) {
		for (int dy = -r; dy <= r; ++dy) {
			for (int dx = -r; dx <= r; ++dx) {
				if (std::max(std::abs(dx), std::abs(dy)) != r)
					continue;
				int nx = gx + dx, ny = gy + dy;
				if (!tile_passable(wv, type, nx, ny) || taken(nx, ny))
					continue;
				if ((nx != anchor_x || ny != anchor_y)
					&& (!find_tile_path(t, type, anchor_x + 0.5f, anchor_y + 0.5f, nx + 0.5f, ny + 0.5f, path) || path.size() > 14))
					continue;
				IdPoolRef spawned = spawn_unit(type, player, nx + 0.5f, ny + 0.5f);
				if (have_tiles && nx >= 0 && ny >= 0 && (unsigned)nx < t.w && (unsigned)ny < t.h)
					unit_tiles[(size_t)ny * t.w + (unsigned)nx] = 1;
				return spawned;
			}
		}
	}
	return invalid_ref;
}

void World::cheat_win(unsigned player) {
	if (player < players.size())
		stop(players[player].init.team);
}

void World::cheat_resign(unsigned player) {
	if (player == 0 || player >= players.size())
		return;
	std::vector<IdPoolRef> refs;
	for (auto it = entities.begin(); it != entities.end(); ++it)
		if (it->second.playerid == player)
			refs.push_back(it->second.ref);
	for (IdPoolRef ref : refs)
		nuke_ref(ref);
	players[player].alive = false;
	NetPkg pkg;
	pkg.set_player_died(player);
	s->broadcast(pkg);
	send_scores();
}

void World::cheat_kill_enemies(unsigned player) {
	WorldView wv(*this);
	std::vector<IdPoolRef> refs;
	for (auto it = entities.begin(); it != entities.end(); ++it) {
		const Entity &e = it->second;
		if (wv.is_enemy(player, e.playerid) && !is_resource(e.type))
			refs.push_back(e.ref);
	}
	for (IdPoolRef ref : refs)
		nuke_ref(ref);
}

void World::chat_event(WorldEvent &ev) {
	std::lock_guard<std::mutex> lk(m);
	EventChat chat = std::get<EventChat>(ev.data);
	unsigned player = chat.player;
	if (auto idx = ref2idx(ev.src))
		player = idx.value();
	apply_cheat(*this, player, chat.text);
}

void World::sandbox_event(WorldEvent &ev) {
	std::lock_guard<std::mutex> lk(m);
	EventSandbox box = std::get<EventSandbox>(ev.data);
	if (box.kind == SandboxKind::cheats) {
		scn.cheating = box.flag;
		return;
	}
	if (box.kind == SandboxKind::hurt) {
		for (auto &kv : entities) {
			Entity &ent = kv.second;
			if (!ent.is_alive() || !ent.built || !is_building(ent.type) || ent.playerid != box.player)
				continue;
			ent.stats.hp = std::max(1u, ent.stats.maxhp / 2);
			dirty_entities.emplace(ent.ref);
		}
		return;
	}
	if (box.player >= players.size())
		return;
	if (box.kind == SandboxKind::spawn) {
		const bool bld = is_building(box.type);
		const int span = bld ? std::max(1, (int)entity_info.at((unsigned)box.type).size) : 1;
		for (unsigned n = 0; n < box.count; ++n) {
			int bx = -1, by = -1, best = 1 << 30;
			for (int dy = -12; dy <= 12; ++dy) {
				for (int dx = -12; dx <= 12; ++dx) {
					const int x = (int)box.x + dx, y = (int)box.y + dy, d = dx * dx + dy * dy;
					if (d >= best)
						continue;
					bool ok = true;
					for (int yy = y - span / 2; ok && yy < y - span / 2 + span; ++yy)
						for (int xx = x - span / 2; ok && xx < x - span / 2 + span; ++xx) {
							ok = tile_passable(t, bld ? EntityType::villager : box.type, xx, yy);
							for (const auto &kv : entities)
								if (ok && kv.second.is_alive() && (int)kv.second.x == xx && (int)kv.second.y == yy)
									ok = false;
						}
					if (ok) {
						best = d;
						bx = x;
						by = y;
					}
				}
			}
			if (bx < 0)
				return;
			if (bld)
				spawned_entities.emplace(add_building(box.type, box.player, bx, by));
			else
				spawn_unit(box.type, box.player, bx + 0.5f, by + 0.5f);
		}
		return;
	}
	if (box.kind == SandboxKind::drain) {
		for (const auto &kv : entities) {
			if (kv.second.playerid != box.player || !kv.second.is_alive() || !is_worker(kv.second.type))
				continue;
			for (auto &rv : entities) {
				Entity &res = rv.second;
				if (!(box.flag ? res.type == box.type : rv.first == kv.second.target_ref) || !res.is_alive())
					continue;
				if (res.type == EntityType::farm || is_fish(res.type))
					res.food_left = 1;
				else if (is_resource(res.type))
					res.stats.hp = 1;
			}
		}
		return;
	}
	Player &p = players[box.player];
	p.res = box.res;
	p.res.clamp();
	resources_out.emplace(box.player);
}

static bool is_production_building(EntityType t) noexcept {
	switch (t) {
	case EntityType::town_center:
	case EntityType::barracks:
	case EntityType::dock:
	case EntityType::archery_range:
	case EntityType::stable:
	case EntityType::academy:
	case EntityType::siege_workshop:
	case EntityType::temple:
		return true;
	default:
		return false;
	}
}

void World::tick_players() {
	ZoneScoped;
	const size_t nplayers = players.size();
	std::vector<unsigned> pop2(nplayers, 0), housing(nplayers, 0);
	std::vector<uint8_t> can_survive(nplayers, 0);

	// Single pass over entities for pop, housing, and defeat checks instead of O(players * entities) + tech scans per tick.
	for (auto it = entities.begin(); it != entities.end(); ++it) {
		const Entity &e = it->second;
		if (!e.is_alive() || is_resource(e.type))
			continue;
		for (const Entity &pass : e.cargo) {
			if (pass.playerid < first_player_idx || pass.playerid >= nplayers)
				continue;
			const bool plog = tech_known(players[pass.playerid].techs, 121);
			unsigned pu = pop_of(pass.type);
			pop2[pass.playerid] += (plog && is_logistics_unit(pass.type)) ? pu : (pu * 2u);
			can_survive[pass.playerid] = 1;
		}
		if (e.playerid < first_player_idx || e.playerid >= nplayers)
			continue;
		const bool logistics = tech_known(players[e.playerid].techs, 121);
		unsigned u = pop_of(e.type);
		pop2[e.playerid] += (logistics && is_logistics_unit(e.type)) ? u : (u * 2u);
		if (e.built)
			housing[e.playerid] += housing_of(e.type);
		if (is_building(e.type) && e.train_count)
			pop2[e.playerid] += queued_pop2(e, logistics);
		if ((is_unit(e.type) && e.type != EntityType::bird1) || (e.built && is_production_building(e.type)))
			can_survive[e.playerid] = 1;
	}

	for (unsigned i = first_player_idx; i < nplayers; ++i) {
		Player &p = players[i];
		unsigned new_pop = (pop2[i] + 1u) / 2u;
		unsigned new_cap = std::min(scn.popcap, housing[i]);
		if (p.pop != new_pop || p.pop_cap != new_cap) {
			p.pop = new_pop;
			p.pop_cap = new_cap;
			resources_out.emplace(i);
		}
		if (!p.alive || can_survive[i])
			continue;

		p.alive = false;
		NetPkg pkg;
		pkg.set_player_died(i);
		s->broadcast(pkg);
		send_scores();
	}

	std::set<unsigned> alive_teams;
	WorldView wv(*this);

	// Retarget workers even when only one non-Gaia player is present.
	unsigned active_total = 0;
	for (unsigned i = first_player_idx; i < players.size(); ++i) {
		Player &p = players[i];
		if (p.init.active)
			++active_total;
		if (p.alive) {
			alive_teams.emplace(p.init.team);
			p.tick(wv, i);
		}
	}

	if (active_total <= 1u || (single_team() && !alive_teams.empty()))
		return; // no game over condition (solo or all-same-team co-op sandbox)

	if (alive_teams.size() <= 1) {
		// game has ended. if no teams remain, gaia 'wins'. otherwise: remaining team
		stop(alive_teams.empty() ? 0 : *alive_teams.begin());
		return;
	}
}

void World::stop(unsigned team) {
	ZoneScoped;
	gameover = true;
	fog_dirty = true;

	if (team)
		printf("gameover. winner: team %u\n", team);
	else
		puts("gameover. no winner");

	NetPkg pkg;
	pkg.set_gameover(team);
	s->broadcast(pkg);

	send_scores();
}

void World::tick() {
	ZoneScoped;
	std::lock_guard<std::mutex> lk(m);
	++ticks;
	tick_entities();
	tick_particles();
	tick_players();
	if (ticks % 10u == 0u || player_fog.size() != players.size())
		refresh_player_fog();
}

void World::save_scores() {
	ZoneScoped;
	player_achievements.clear();

	for (Player &p : players)
		player_achievements.emplace_back(p.get_score());
}

/** Process all events sent from peers to us. */
void World::pump_events() {
	ZoneScoped;
	std::deque<WorldEvent> local_events;
	{
		std::lock_guard<std::mutex> lk(m_events);
		local_events.swap(events_in);
	}

	for (WorldEvent &ev : local_events) {
		try {
			switch (ev.type) {
			case WorldEventType::entity_kill:
				if (running)
					entity_kill(ev);
				break;
			case WorldEventType::peer_cam_move:
				cam_move(ev);
				break;
			case WorldEventType::entity_task:
				if (running)
					entity_task(ev);
				break;
			case WorldEventType::group_order:
				if (running)
					group_order(ev);
				break;
			case WorldEventType::gamespeed_control:
				gamespeed_control(ev);
				break;
			case WorldEventType::chat:
				chat_event(ev);
				break;
			case WorldEventType::sandbox:
				sandbox_event(ev);
				break;
			default:
				LOGF("%s: todo: process event: %u\n", __func__, (unsigned)ev.type);
				break;
			}
		} catch (const std::exception &e) {
			fprintf(stderr, "%s: bad event: %u (%s)\n", __func__, (unsigned)ev.type, e.what());
		}
	}
}

/** Send any new changes back to the peers. */
void World::push_events() {
	ZoneScoped;
	std::lock_guard<std::mutex> lk(m);

	NetPkg pkg;

	push_entities();
	push_particles();

	for (WorldEvent &ev : events_out) {
		switch (ev.type) {
		case WorldEventType::gamespeed_control:
			push_gamespeed_control(ev);
			break;
		}
	}

	events_out.clear();

	push_scores();
	push_resources();
}

static int world_entity_los(EntityType t) noexcept {
	switch (t) {
	case EntityType::villager:
	case EntityType::worker_wood1:
	case EntityType::worker_wood2:
	case EntityType::worker_gold:
	case EntityType::worker_stone:
	case EntityType::worker_berries:
	case EntityType::worker_fish:
	case EntityType::worker_hunt:
		return 5;
	case EntityType::scout:
	case EntityType::scout_ship:
	case EntityType::war_galley:
	case EntityType::trireme:
	case EntityType::fishing_ship:
	case EntityType::trade_ship:
	case EntityType::transport_ship:
		return 8;
	case EntityType::watch_tower:
	case EntityType::sentry_tower:
		return 8;
	case EntityType::guard_tower:
	case EntityType::ballista_tower:
		return 9;
	case EntityType::stone_thrower:
	case EntityType::catapult:
	case EntityType::heavy_catapult:
	case EntityType::ballista:
	case EntityType::helepolis:
	case EntityType::priest:
		return 10;
	case EntityType::town_center:
		return 8;
	case EntityType::wall:
	case EntityType::stone_wall:
	case EntityType::fortified_wall:
	case EntityType::farm:
		return 3;
	default:
		return 6;
	}
}

bool World::is_ally(unsigned pid, unsigned other_pid) const noexcept {
	if (pid == other_pid)
		return true;
	if (pid < first_player_idx || other_pid < first_player_idx)
		return false;
	if (pid >= players.size() || other_pid >= players.size())
		return false;
	return players[pid].init.team != 0 && players[pid].init.team == players[other_pid].init.team;
}

void World::refresh_player_fog() {
	if (!dynamic_cast<Server*>(this->s) || !t.w || !t.h)
		return;
	const size_t n = (size_t)t.w * (size_t)t.h;
	const size_t np = players.size();
	if (player_fog.size() != np)
		player_fog.assign(np, std::vector<uint8_t>(n, 0));
	for (size_t pid = first_player_idx; pid < np; ++pid) {
		std::vector<uint8_t> &grid = player_fog[pid];
		if (grid.size() != n)
			grid.assign(n, 0);
		if (gameover || players[pid].no_fog || !players[pid].alive) {
			std::fill(grid.begin(), grid.end(), (uint8_t)2);
			continue;
		}
		const uint8_t floor_v = players[pid].explored ? 1 : 0;
		for (uint8_t &v : grid) {
			if (v == 2)
				v = 1;
			else if (v < floor_v)
				v = floor_v;
		}
	}

	const int w = (int)t.w, h = (int)t.h;
	for (const auto &kv : entities) {
		const Entity &ent = kv.second;
		if (!ent.is_alive() || ent.playerid < first_player_idx || ent.playerid >= np)
			continue;
		int r = (is_building(ent.type) && !ent.built)
			? 1
			: (world_entity_los(ent.type) + civ_los_bonus(players[ent.playerid].init.civ, ent.type));
		int cx = (int)ent.x, cy = (int)ent.y;
		int x0 = std::max(0, cx - r), x1 = std::min(w - 1, cx + r);
		int y0 = std::max(0, cy - r), y1 = std::min(h - 1, cy + r);
		int r2 = r * r;
		for (size_t pid = first_player_idx; pid < np; ++pid) {
			if (gameover || players[pid].no_fog || !players[pid].alive)
				continue;
			if (!is_ally((unsigned)pid, ent.playerid))
				continue;
			std::vector<uint8_t> &grid = player_fog[pid];
			for (int y = y0; y <= y1; ++y) {
				int dy = y - cy;
				int dy2 = dy * dy;
				uint8_t *row = &grid[(size_t)y * (size_t)w];
				for (int x = x0; x <= x1; ++x) {
					int dx = x - cx;
					if (dx * dx + dy2 <= r2)
						row[x] = 2;
				}
			}
		}
	}
	fog_dirty = true;
}

uint8_t World::fog_at(unsigned pid, float x, float y) const noexcept {
	if (gameover || pid < first_player_idx || pid >= players.size() || players[pid].no_fog || !players[pid].alive)
		return 2;
	if (pid >= player_fog.size() || player_fog[pid].size() != (size_t)t.w * (size_t)t.h || !t.w || !t.h)
		return 2;
	int cx = std::clamp((int)x, 0, (int)t.w - 1);
	int cy = std::clamp((int)y, 0, (int)t.h - 1);
	return player_fog[pid][(size_t)cy * (size_t)t.w + (unsigned)cx];
}

bool World::is_enemy_non_building(unsigned pid, const Entity &ent) const noexcept {
	return ent.playerid != Player::gaia && !is_ally(pid, ent.playerid) && !is_building(ent.type);
}

bool World::can_peer_see_entity(unsigned pid, const Entity &ent) const noexcept {
	if (gameover || pid < first_player_idx || pid >= players.size() || players[pid].no_fog || !players[pid].alive)
		return true;
	if (ent.playerid == Player::gaia || is_ally(pid, ent.playerid) || is_building(ent.type))
		return true;
	return fog_at(pid, ent.x, ent.y) == 2;
}

EntityView World::filter_entity_view(unsigned pid, const Entity &ent) const noexcept {
	EntityView ev(ent);
	if (!gameover && pid >= first_player_idx && pid < players.size() && !players[pid].no_fog && players[pid].alive
		&& is_building(ent.type) && ent.playerid != Player::gaia && !is_ally(pid, ent.playerid)) {
		ev.train_count = 0;
		ev.train_left = 0;
		ev.train_queue.fill(0);
		ev.has_rally = false;
		ev.rally_x = ev.rally_y = 0;
		ev.research_id = 0;
		ev.research_left = 0;
		ev.garrison = 0;
	}
	if (!gameover && pid != ent.playerid && !is_ally(pid, ent.playerid))
		ev.flags = 0;
	return ev;
}

void World::for_each_mp_peer(const std::function<void(Server&, IdPoolRef, const Peer&, unsigned)> &fn) {
	Server *ss = dynamic_cast<Server*>(this->s);
	if (!ss)
		return;
	struct PeerEntry { IdPoolRef ref; Peer peer; unsigned pid; };
	std::vector<PeerEntry> snap;
	{
		std::lock_guard<std::mutex> lk(ss->m_peers);
		snap.reserve(ss->peers.size());
		for (const auto &kv : ss->peers) {
			IdPoolRef pref = kv.second.ref;
			unsigned pid = ref2idx(pref).value_or(0u);
			snap.push_back(PeerEntry{pref, kv.first, pid});
		}
	}
	for (const PeerEntry &pe : snap)
		fn(*ss, pe.ref, pe.peer, pe.pid);
}

void World::send_entity_updates_to_peer(Server &ss, const Peer &peer, const std::vector<EntityView> &evs) {
	static constexpr size_t kBatchMax = 48;
	NetPkg pkg;
	for (size_t off = 0; off < evs.size(); off += kBatchMax) {
		size_t cnt = std::min(kBatchMax, evs.size() - off);
		pkg.set_entity_update_batch(evs, off, cnt);
		ss.send(peer, pkg);
	}
}

void World::push_entities() {
	ZoneScoped;
	NetPkg pkg;
	Server *ss = dynamic_cast<Server*>(this->s);

	if (!ss) {
		if (!dirty_entities.empty()) {
			std::vector<EntityView> batch;
			batch.reserve(dirty_entities.size());
			for (IdPoolRef ref : dirty_entities) {
				Entity *ent = entities.try_get(ref);
				if (!ent)
					continue;
				batch.emplace_back(*ent);
			}
			if (!batch.empty() && s && s->is_running())
				s->broadcast_entity_updates(batch);
			dirty_entities.clear();
		}

		for (IdPoolRef ref : spawned_entities) {
			Entity *ent = entities.try_get(ref);
			if (!ent)
				continue;

			pkg.set_entity_spawn(*ent);
			s->broadcast(pkg);
		}

		spawned_entities.clear();
		fog_dirty = false;
		return;
	}

	if (!ss->is_running()) {
		dirty_entities.clear();
		spawned_entities.clear();
		fog_dirty = false;
		return;
	}

	// Snapshot active multiplayer peers once and prune stale visibility tracking entries.
	struct PeerSnap { IdPoolRef pref; Peer peer; unsigned pid; };
	std::vector<PeerSnap> peers_snap;
	std::set<IdPoolRef> active_prefs;
	{
		std::lock_guard<std::mutex> lk(ss->m_peers);
		peers_snap.reserve(ss->peers.size());
		for (const auto &kv : ss->peers) {
			IdPoolRef pref = kv.second.ref;
			unsigned pid = ref2idx(pref).value_or(0u);
			peers_snap.push_back(PeerSnap{pref, kv.first, pid});
			active_prefs.insert(pref);
		}
	}
	for (auto it = peer_visible_enemies.begin(); it != peer_visible_enemies.end();) {
		if (!active_prefs.count(it->first))
			it = peer_visible_enemies.erase(it);
		else
			++it;
	}

	// 1. Spawned entities (filtered per peer).
	for (const PeerSnap &ps : peers_snap) {
		std::set<IdPoolRef> &vis_set = peer_visible_enemies[ps.pref];
		for (IdPoolRef ref : spawned_entities) {
			Entity *ent = entities.try_get(ref);
			if (!ent || !can_peer_see_entity(ps.pid, *ent))
				continue;
			if (is_enemy_non_building(ps.pid, *ent))
				vis_set.insert(ref);
			pkg.set_entity_spawn(filter_entity_view(ps.pid, *ent));
			ss->send(ps.peer, pkg);
		}
	}
	spawned_entities.clear();

	// 2. Visibility delta sync when fog grid refreshed (or gameover/no_fog changed).
	if (fog_dirty) {
		for (const PeerSnap &ps : peers_snap) {
			std::set<IdPoolRef> &vis_set = peer_visible_enemies[ps.pref];
			for (auto it = vis_set.begin(); it != vis_set.end();) {
				Entity *ent = entities.try_get(*it);
				if (!ent) {
					it = vis_set.erase(it);
					continue;
				}
				if (!is_enemy_non_building(ps.pid, *ent)) {
					it = vis_set.erase(it);
					continue;
				}
				if (!can_peer_see_entity(ps.pid, *ent)) {
					pkg.set_entity_kill(*it);
					ss->send(ps.peer, pkg);
					it = vis_set.erase(it);
					continue;
				}
				++it;
			}
			for (const auto &kv : entities) {
				const Entity &ent = kv.second;
				if (!is_enemy_non_building(ps.pid, ent))
					continue;
				if (!can_peer_see_entity(ps.pid, ent))
					continue;
				if (vis_set.insert(ent.ref).second) {
					pkg.set_entity_add(filter_entity_view(ps.pid, ent));
					ss->send(ps.peer, pkg);
				}
			}
		}
		fog_dirty = false;
	}

	// 3. Dirty entity updates (filtered per peer; handles enemy units entering/leaving vision).
	if (!dirty_entities.empty()) {
		for (const PeerSnap &ps : peers_snap) {
			std::set<IdPoolRef> &vis_set = peer_visible_enemies[ps.pref];
			std::vector<EntityView> peer_batch;
			peer_batch.reserve(dirty_entities.size());
			for (IdPoolRef ref : dirty_entities) {
				Entity *ent = entities.try_get(ref);
				if (!ent)
					continue;
				if (is_enemy_non_building(ps.pid, *ent)) {
					if (can_peer_see_entity(ps.pid, *ent)) {
						if (vis_set.insert(ref).second) {
							pkg.set_entity_add(filter_entity_view(ps.pid, *ent));
							ss->send(ps.peer, pkg);
						} else {
							peer_batch.emplace_back(filter_entity_view(ps.pid, *ent));
						}
					} else if (vis_set.erase(ref) > 0) {
						pkg.set_entity_kill(ref);
						ss->send(ps.peer, pkg);
					}
				} else {
					vis_set.erase(ref);
					peer_batch.emplace_back(filter_entity_view(ps.pid, *ent));
				}
			}
			if (!peer_batch.empty())
				send_entity_updates_to_peer(*ss, ps.peer, peer_batch);
		}
		dirty_entities.clear();
	}
}

void World::push_particles() {
	ZoneScoped;
	NetPkg pkg;
	Server *ss = dynamic_cast<Server*>(this->s);

	if (!ss) {
		for (IdPoolRef ref : spawned_particles) {
			Particle *p = particles.try_get(ref);
			if (!p)
				continue;
			if (p->type == ParticleType::moveto) {
				auto oit = particle_owner.find(ref);
				unsigned owner = oit != particle_owner.end() ? oit->second : Player::gaia;
				if (owner < first_player_idx || owner >= players.size() || players[owner].type != PlayerType::human)
					continue;
			}

			pkg.particle_spawn(*p);
			s->broadcast(pkg);
		}

		spawned_particles.clear();
		return;
	}

	if (!spawned_particles.empty()) {
		for_each_mp_peer([&](Server &srv, IdPoolRef, const Peer &peer, unsigned peer_pid) {
			for (IdPoolRef ref : spawned_particles) {
				Particle *p = particles.try_get(ref);
				if (!p)
					continue;
				if (p->type == ParticleType::moveto) {
					auto oit = particle_owner.find(ref);
					unsigned owner = oit != particle_owner.end() ? oit->second : Player::gaia;
					if (owner != peer_pid || owner >= players.size() || players[owner].type != PlayerType::human)
						continue;
				} else if (fog_at(peer_pid, p->x, p->y) != 2) {
					continue;
				}
				pkg.particle_spawn(*p);
				srv.send(peer, pkg);
			}
		});
		spawned_particles.clear();
	}
}

void World::refresh_achievements() {
	ZoneScoped;
	bool any_bronze = false, any_iron = false;
	for (unsigned i = first_player_idx; i < players.size(); ++i) {
		if (players[i].achievements.bronze_first) any_bronze = true;
		if (players[i].achievements.iron_first) any_iron = true;
		players[i].achievements.military_size = 0;
		players[i].achievements.villager_count = 0;
		players[i].achievements.unit_count = 0;
		players[i].achievements.temples = 0;
		players[i].achievements.wonders = 0;
		players[i].achievements.most_technologies = false;
	}

	for (const auto &kv : entities) {
		const Entity &e = kv.second;
		if (!e.is_alive() || e.playerid < first_player_idx || e.playerid >= players.size())
			continue;
		PlayerAchievements &pa = players[e.playerid].achievements;
		if (is_tower(e.type)) {
			pa.unit_count += (unsigned)e.cargo.size();
			pa.villager_count += (unsigned)e.cargo.size();
		}
		if (is_building(e.type)) {
			if (e.built) {
				if (e.type == EntityType::temple) ++pa.temples;
				else if (e.type == EntityType::wonder) ++pa.wonders;
			}
		} else if (!is_resource(e.type) && e.type != EntityType::bird1 && !is_fauna(e.type)) {
			++pa.unit_count;
			if (is_worker(e.type) || e.type == EntityType::fishing_ship || e.type == EntityType::trade_ship)
				++pa.villager_count;
			else
				++pa.military_size;
		}
	}

	unsigned max_techs = 0;
	for (unsigned i = first_player_idx; i < players.size(); ++i) {
		Player &p = players[i];
		unsigned tc = 0;
		for (int w = 0; w < 4; ++w) {
			uint32_t bits = p.techs[w];
			if (w == 3)
				bits &= ~((1u << (101 - 96)) | (1u << (102 - 96)) | (1u << (103 - 96)));
			while (bits) {
				bits &= bits - 1;
				++tc;
			}
		}
		p.achievements.technologies = tc;
		if (tc > max_techs)
			max_techs = tc;
		if (!any_bronze && p.age >= 3) {
			p.achievements.bronze_first = true;
			any_bronze = true;
		}
		if (!any_iron && p.age >= 4) {
			p.achievements.iron_first = true;
			any_iron = true;
		}
	}
	if (max_techs > 0) {
		for (unsigned i = first_player_idx; i < players.size(); ++i) {
			if (players[i].achievements.technologies == max_techs)
				players[i].achievements.most_technologies = true;
		}
	}
}

void World::push_scores() {
	ZoneScoped;
	refresh_achievements();
	NetPkg pkg;

	// check player achievements score
	if (player_achievements.size() < players.size())
		player_achievements.resize(players.size());

	// skip gaia
	for (unsigned i = first_player_idx; i < players.size(); ++i) {
		PlayerAchievements pa(players[i].get_score());
		const PlayerAchievements &prev = player_achievements[i];

		// clients need the age of every player to draw their buildings, plus updated score breakdowns
		if (prev.score != pa.score || prev.age != pa.age || prev.alive != pa.alive
			|| prev.kills != pa.kills || prev.losses != pa.losses || prev.razings != pa.razings
			|| prev.technologies != pa.technologies || prev.wonders != pa.wonders) {
			player_achievements[i] = pa;

			pkg.set_player_score(i, pa);
			s->broadcast(pkg);
		}
	}
}

void World::push_resources() {
	ZoneScoped;
	NetPkg pkg;
	Server *ss = dynamic_cast<Server*>(this->s);

	if (!ss) {
		for (unsigned idx : resources_out) {
			Player &p = players.at(idx);
			PlayerView status = p.view();
			status.index = idx;
			pkg.set_player_status(status);
			send_player(idx, pkg);
		}
		resources_out.clear();
		return;
	}

	for (unsigned idx : resources_out) {
		Player &p = players.at(idx);
		PlayerView status = p.view();
		status.index = idx;
		PlayerView masked = status;
		masked.res = Resources();
		masked.pop = 0;
		masked.pop_cap = 0;
		for (unsigned i = 0; i < 4; ++i)
			masked.techs[i] = 0;
		for_each_mp_peer([&](Server &srv, IdPoolRef, const Peer &peer, unsigned peer_pid) {
			if (gameover || peer_pid < first_player_idx || is_ally(peer_pid, idx)) {
				pkg.set_player_status(status);
			} else {
				pkg.set_player_status(masked);
			}
			srv.send(peer, pkg);
		});
	}

	resources_out.clear();
}

void World::send_scores() {
	refresh_achievements();
	NetPkg pkg;

	for (unsigned i = first_player_idx; i < players.size(); ++i) {
		pkg.set_player_score(i, players[i].get_score());
		s->broadcast(pkg);
	}
}

void World::send_resources() {
	NetPkg pkg;
	Server *ss = dynamic_cast<Server*>(this->s);

	for (unsigned i = first_player_idx; i < players.size(); ++i) {
		Player &p = players[i];

		refresh_player(i);
		PlayerView status = p.view();
		status.index = i;
		if (!ss) {
			pkg.set_player_status(status);
			send_player(i, pkg);
			continue;
		}
		PlayerView masked = status;
		masked.res = Resources();
		masked.pop = 0;
		masked.pop_cap = 0;
		for (unsigned k = 0; k < 4; ++k)
			masked.techs[k] = 0;
		for_each_mp_peer([&](Server &srv, IdPoolRef, const Peer &peer, unsigned peer_pid) {
			if (gameover || peer_pid < first_player_idx || is_ally(peer_pid, i)) {
				pkg.set_player_status(status);
			} else {
				pkg.set_player_status(masked);
			}
			srv.send(peer, pkg);
		});
	}
}

void World::push_gamespeed_control(WorldEvent &ev) {
	NetGamespeedControl ctl = std::get<NetGamespeedControl>(ev.data);
	uint8_t netspeed = (uint8_t)this->logic_gamespeed.load();
	NetPkg pkg;

	if (ctl.type == NetGamespeedType::toggle_pause && !running)
		pkg.set_gamespeed(NetGamespeedType::pause, 0);
	else
		pkg.set_gamespeed(ctl.type, netspeed);

	s->broadcast(pkg);
}

void World::cam_move(WorldEvent &ev) {
	ZoneScoped;
	std::lock_guard<std::mutex> lk(m);
	EventCameraMove move(std::get<EventCameraMove>(ev.data));
	views[move.ref] = move.cam;
}

unsigned World::set_gamespeed(int v) {
	int min = (int)std::floor(World::gamespeed_min / World::gamespeed_step);
	int max = (int)std::ceil(World::gamespeed_max / World::gamespeed_step);
	return this->logic_gamespeed = (unsigned)std::clamp(v, min, max);
}

void World::gamespeed_control(WorldEvent &ev) {
	ZoneScoped;
	std::lock_guard<std::mutex> lk(m);
	NetGamespeedControl ctl(std::get<NetGamespeedControl>(ev.data));

	switch (ctl.type) {
	case NetGamespeedType::toggle_pause: {
		this->running = !this->running;
		uint8_t net_speed = (uint8_t)this->logic_gamespeed.load();
		ev.data.emplace<NetGamespeedControl>(ctl.type, net_speed);
		events_out.emplace_back(ev);
		break;
	}
	case NetGamespeedType::increase:
		// disallow changing gamespeed while paused
		if (this->running) {
			// only change gamespeed if player will raise its last known value
			unsigned old_speed = this->logic_gamespeed.load(), new_speed = ctl.speed;
			if (new_speed > old_speed) {
				uint8_t net_speed = set_gamespeed(new_speed);
				ev.data.emplace<NetGamespeedControl>(ctl.type, net_speed);
				events_out.emplace_back(ev);
			} else {
				NetPkg pkg;
				pkg.set_gamespeed(NetGamespeedType::increase, this->logic_gamespeed);
				send_player(ev.src, pkg);
			}
		}
		break;
	case NetGamespeedType::decrease:
		// disallow changing gamespeed while paused
		if (this->running) {
			// only change gamespeed if player will lower its last known value
			double old_speed = this->logic_gamespeed, new_speed = ctl.speed;
			if (new_speed < old_speed) {
				uint8_t net_speed = set_gamespeed(new_speed);
				ev.data.emplace<NetGamespeedControl>(ctl.type, net_speed);
				events_out.emplace_back(ev);
			} else {
				NetPkg pkg;
				pkg.set_gamespeed(NetGamespeedType::decrease, this->logic_gamespeed);
				send_player(ev.src, pkg);
			}
		}
		break;
	}
}

void World::entity_kill(WorldEvent &ev) {
	ZoneScoped;
	std::lock_guard<std::mutex> lk(m);
	IdPoolRef ref = std::get<IdPoolRef>(ev.data);

	// TODO move this to an entity_die function
	// entity_die is like it does its proper dying animation (opt. with particles)
	// entity_kill is like when it has to be removed completely (e.g. decaying ended, resource depleted)
	Entity *ent = entities.try_get(ref);
	// verify entity and check permissions
	if (!ent || !controls_player(ev.src, ent->playerid))
		return;

	if (is_resource(ent->type)) {
		nuke_ref(ref);
	} else if (ent->die()) {
		if (ent->type == EntityType::transport_ship && !ent->cargo.empty()) {
			ent->cargo.clear();
			ent->train_count = 0;
		}
		if (is_building(ent->type)) {
			t.remove_building(ent->type, (unsigned)ent->x, (unsigned)ent->y);
			spawn_particle(ParticleType::explode2, ent->x, ent->y);
			eject_garrison(*ent);
		}

		players[ent->playerid].lost_entity(ref);
		dirty_entities.emplace(ent->ref);
	}
}

/** Completely remove entity with no death animation, no particles or anything. Resources are always nuked. */
void World::nuke_ref(IdPoolRef ref) {
	ZoneScoped;
	Entity *gone = entities.try_get(ref);
	bool was_enemy_nb_check = gone != nullptr;
	unsigned gone_pid = gone ? gone->playerid : Player::gaia;
	bool gone_is_building = gone ? is_building(gone->type) : false;
	if (gone && is_resource(gone->type) && gone->x >= 0 && gone->y >= 0)
		t.remove_resource((unsigned)gone->x, (unsigned)gone->y);
	if (gone && is_building(gone->type) && gone->is_alive() && gone->x >= 0 && gone->y >= 0)
		t.remove_building(gone->type, (unsigned)gone->x, (unsigned)gone->y);
	if (!entities.try_invalidate(ref))
		return;

	for (Player &p : players)
		p.lost_entity(ref, false);

	// TODO add client info that sent kill command?
	NetPkg pkg;
	pkg.set_entity_kill(ref);
	if (dynamic_cast<Server*>(this->s)) {
		for_each_mp_peer([&](Server &srv, IdPoolRef pref, const Peer &peer, unsigned peer_pid) {
			bool enemy_nb = was_enemy_nb_check && gone_pid != Player::gaia && !is_ally(peer_pid, gone_pid) && !gone_is_building;
			auto it = peer_visible_enemies.find(pref);
			if (enemy_nb) {
				if (it != peer_visible_enemies.end() && it->second.erase(ref) > 0)
					srv.send(peer, pkg);
			} else {
				if (it != peer_visible_enemies.end())
					it->second.erase(ref);
				srv.send(peer, pkg);
			}
		});
	} else {
		s->broadcast(pkg);
	}
}

bool World::controls_player(IdPoolRef src, unsigned pid) {
	ZoneScoped;
	// check if the event has been created by a peer. if true, check permissions
	auto idx = ref2idx(src);
	if (idx.has_value()) {
		// check permissions
		unsigned playerid = idx.value();

		if (pid != playerid)
			return false; // permission denied
	} else if (src != invalid_ref) {
		// peer is not the host, permission denied
		return false;
	}

	return true;
}

void World::entity_task(WorldEvent &ev) {
	ZoneScoped;
	std::lock_guard<std::mutex> lk(m);
	EntityTask task = std::get<EntityTask>(ev.data);

	Entity *ent = entities.try_get(task.ref1);
	// verify entity and check permissions
	if (!ent || !controls_player(ev.src, ent->playerid))
		return;

	auto try_task_unload = [&](Entity &ship, float tx, float ty) -> bool {
		if (ship.type != EntityType::transport_ship || ship.cargo.empty())
			return false;
		int itx = (int)std::floor(tx), ity = (int)std::floor(ty);
		if (itx < 0 || ity < 0 || (unsigned)itx >= t.w || (unsigned)ity >= t.h)
			return false;
		TileType tt = Terrain::tile_type(t.tile_at((unsigned)itx, (unsigned)ity));
		if (is_water(tt) || tt == TileType::water_desert)
			return false;
		WorldView wv(*this);
		int best_d2 = 1 << 30;
		float wx = 0.0f, wy = 0.0f;
		for (int r = 1; r <= 4 && best_d2 == (1 << 30); ++r) {
			for (int dy = -r; dy <= r; ++dy) {
				for (int dx = -r; dx <= r; ++dx) {
					if (std::max(std::abs(dx), std::abs(dy)) != r)
						continue;
					int nx = itx + dx, ny = ity + dy;
					if (!tile_passable(wv, ship.type, nx, ny))
						continue;
					int d2 = dx * dx + dy * dy;
					if (d2 < best_d2) {
						best_d2 = d2;
						wx = nx + 0.5f;
						wy = ny + 0.5f;
					}
				}
			}
		}
		if (best_d2 != (1 << 30) && ship.task_move(wx, wy)) {
			ship.unload_pending = true;
			ship.unload_x = itx + 0.5f;
			ship.unload_y = ity + 0.5f;
			dirty_entities.emplace(ship.ref);
			if (ship.playerid < players.size() && players[ship.playerid].type == PlayerType::human)
				spawn_particle(ParticleType::moveto, ship.unload_x, ship.unload_y, ship.playerid);
			return true;
		}
		return false;
	};

	if (task.type == EntityTaskType::move || task.type == EntityTaskType::infer || task.type == EntityTaskType::place_building) {
		ent->clear_orders();
		ent->shelter_grace = 5 * DEFAULT_TICKS_PER_SECOND;
		if (task.type == EntityTaskType::move) {
			ent->job_ref = invalid_ref;
			ent->job_type = EntityType::max;
		}
		dirty_entities.emplace(ent->ref);
	}

	switch (task.type) {
		case EntityTaskType::move: {
			float gx = (float)task.x, gy = (float)task.y;
			if (try_task_unload(*ent, gx, gy))
				break;
			WorldView wv(*this);
			if (!snap_goal(wv, ent->type, gx, gy, ent->ref))
				break;
			if (ent->type == EntityType::trade_ship) {
				ent->trade_phase = 0;
				ent->trade_dock = invalid_ref;
			}
			if (ent->task_move(gx, gy)) {
				dirty_entities.emplace(ent->ref);
				if (ent->playerid < players.size() && players[ent->playerid].type == PlayerType::human)
					spawn_particle(ParticleType::moveto, gx, gy, ent->playerid);
			}
			break;
		}
		case EntityTaskType::infer: {
			Entity *target = entities.try_get(task.ref2);
			if (!target)
				break;

			// Land unit right-clicking a friendly transport ship embarks into cargo.
			const bool is_land_unit = !is_building(ent->type) && !is_boat(ent->type) && !is_resource(ent->type) && ent->type != EntityType::bird1;
			if (is_land_unit && target->type == EntityType::transport_ship && target->is_alive()
				&& target->playerid < players.size() && is_ally(ent->playerid, target->playerid)) {
				const unsigned cap = target->transport_capacity(tech_known(players[target->playerid].techs, 8));
				if (target->cargo.size() < cap) {
					WorldView wv(*this);
					int cx = (int)std::floor(target->x), cy = (int)std::floor(target->y);
					int best_d2 = 1 << 30;
					float sx = ent->x, sy = ent->y;
					for (int r = 0; r <= 5 && best_d2 == (1 << 30); ++r) {
						for (int dy = -r; dy <= r; ++dy) {
							for (int dx = -r; dx <= r; ++dx) {
								if (std::max(std::abs(dx), std::abs(dy)) != r)
									continue;
								int nx = cx + dx, ny = cy + dy;
								if (!tile_passable(wv, ent->type, nx, ny))
									continue;
								int d2 = dx * dx + dy * dy;
								if (d2 < best_d2) {
									best_d2 = d2;
									sx = nx + 0.5f;
									sy = ny + 0.5f;
								}
							}
						}
					}
					if (best_d2 != (1 << 30) && ent->task_move(sx, sy)) {
						ent->embark_target = target->ref;
						dirty_entities.emplace(ent->ref);
						if (ent->playerid < players.size() && players[ent->playerid].type == PlayerType::human)
							spawn_particle(ParticleType::moveto, sx, sy, ent->playerid);
					}
				}
				break;
			}

			// Loaded transport ship right-clicking something on land disembarks there.
			if (try_task_unload(*ent, target->x, target->y))
				break;

			if (ent->type == EntityType::trade_ship && target->type == EntityType::dock && target->built && target->is_alive()) {
				WorldView wv(*this);
				float gx = target->x, gy = target->y;
				if (!snap_goal(wv, ent->type, gx, gy, ent->ref))
					break;
				if (target->playerid != ent->playerid) {
					Entity *home = nullptr;
					float best_d2 = 1e9f;
					for (auto &dkv : entities) {
						Entity &d = dkv.second;
						if (!d.is_alive() || !d.built || d.type != EntityType::dock || d.playerid != ent->playerid)
							continue;
						float dx = d.x - ent->x, dy = d.y - ent->y;
						float d2 = dx * dx + dy * dy;
						if (d2 < best_d2) {
							best_d2 = d2;
							home = &d;
						}
					}
					ent->trade_dock = target->ref;
					ent->home_dock = home ? home->ref : invalid_ref;
					ent->trade_phase = 1;
					ent->task_move(gx, gy);
					dirty_entities.emplace(ent->ref);
					break;
				} else if (ent->trade_gold > 0) {
					ent->home_dock = target->ref;
					ent->trade_phase = 2;
					ent->task_move(gx, gy);
					dirty_entities.emplace(ent->ref);
					break;
				}
			}

			// Villagers hide in towers. One that is damaged gets repaired instead, unless there are enemies around.
			if (is_worker(ent->type) && is_tower(target->type) && target->playerid == ent->playerid && target->is_alive() && target->built
				&& (target->stats.hp >= target->stats.maxhp || has_threat(ent->playerid, target->x, target->y, 2.0f * threat_radius))) {
				send_to_shelter(*ent, 1e6f, target->ref);
				break;
			}

			if (is_worker(ent->type) && is_building(target->type) && target->playerid == ent->playerid && target->is_alive()) {
				if (!target->built || target->stats.hp < target->stats.maxhp) {
					int span = std::max(1, (int)entity_info.at((unsigned)target->type).size);
					float sx = target->x, sy = target->y;
					WorldView wv(*this);
					if (reachable_stand(wv, ent->type, ent->x, ent->y, (int)target->x, (int)target->y, span, sx, sy, ent->ref)
						&& ent->task_build(*target, sx, sy))
						dirty_entities.emplace(ent->ref);
					break;
				}
				if (target->type == EntityType::farm && target->built && target->food_left > 0) {
					bool occupied = false;
					for (auto &kv : entities) {
						const Entity &other = kv.second;
						if (other.ref == ent->ref || !other.is_alive() || !is_worker(other.type))
							continue;
						if (other.target_ref == target->ref && (other.state == EntityState::attack || other.state == EntityState::attack_follow)) {
							occupied = true;
							break;
						}
					}
					if (!occupied && ent->task_farm(*target))
						dirty_entities.emplace(ent->ref);
					break;
				}
			}

			float stand_x = 0.0f, stand_y = 0.0f;
			bool has_stand = false;
			if (is_worker(ent->type) && is_resource(target->type) && !is_stump(target->type)) {
				WorldView wv(*this);
				if (gather_stand(wv, ent->type, ent->x, ent->y, target->x, target->y, stand_x, stand_y, ent->ref)) {
					has_stand = true;
				} else if (Entity *alt = wv.nearest_gather(ent->x, ent->y, target->type, ent->type, 16.0f, ent->ref, target->ref, &stand_x, &stand_y)) {
					target = alt;
					has_stand = true;
				}
			}

			WorldView wv(*this);
			const bool is_ally = target->playerid == ent->playerid || (target->playerid != Player::gaia && !wv.is_enemy(ent->playerid, target->playerid));
			const bool priest_heal_ally = ent->type == EntityType::priest && is_ally && !is_building(target->type) && !is_resource(target->type) && target->stats.hp < target->stats.maxhp;
			if (is_ally && !priest_heal_ally) {
				if (!is_building(target->type) && !is_resource(target->type)) {
					// Clicking on a friendly/allied unit moves to that spot.
					float gx = target->x, gy = target->y;
					snap_goal(wv, ent->type, gx, gy, ent->ref);
					if (ent->task_move(gx, gy)) {
						dirty_entities.emplace(ent->ref);
						if (ent->playerid < players.size() && players[ent->playerid].type == PlayerType::human)
							spawn_particle(ParticleType::moveto, gx, gy, ent->playerid);
					}
				}
				break;
			}
			if (ent->task_attack(*target)) {
				if (has_stand) {
					ent->target_x = stand_x;
					ent->target_y = stand_y;
					float rdx = ent->x - target->x, rdy = ent->y - target->y;
					float sdx = ent->x - stand_x, sdy = ent->y - stand_y;
					if (!is_fish(target->type) && rdx * rdx + rdy * rdy > 0.85f * 0.85f && sdx * sdx + sdy * sdy > 0.22f * 0.22f)
						ent->state = EntityState::attack_follow;
				}
				dirty_entities.emplace(ent->ref);
			}
			break;
		}
		case EntityTaskType::place_building: {
			EntityType building = (EntityType)task.info_value;
			if (!is_worker(ent->type) || !is_placeable(building))
				break;
			Player &owner = players.at(ent->playerid);
			bool required = true;
			for (const BuildRule &rule : build_rules())
				if (rule.building == building && rule.requires_building != EntityType::max)
					required = has_building(ent->playerid, rule.requires_building);
			if (!can_build(owner.init.civ, owner.age, owner.techs, building, required))
				break;
			if (!t.can_place_building(building, (int)task.x, (int)task.y))
				break;

			int span = std::max(1, (int)entity_info.at((unsigned)building).size);
			int x0 = (int)task.x - span / 2, y0 = (int)task.y - span / 2;
			bool blocked = false;

			for (auto &kv : entities) {
				const Entity &other = kv.second;
				if (!other.is_alive() || other.ref == ent->ref || is_stump(other.type) || other.type == EntityType::bird1)
					continue;
				int ox = (int)other.x, oy = (int)other.y;
				if (ox >= x0 && oy >= y0 && ox < x0 + span && oy < y0 + span) {
					blocked = true;
					break;
				}
				if (is_building(other.type)) {
					int ospan = std::max(1, (int)entity_info.at((unsigned)other.type).size);
					int ox0 = (int)other.x - ospan / 2, oy0 = (int)other.y - ospan / 2;
					if (x0 < ox0 + ospan && x0 + span > ox0 && y0 < oy0 + ospan && y0 + span > oy0) {
						blocked = true;
						break;
					}
				}
			}

			if (blocked)
				break;

			Player &p = players.at(ent->playerid);
			const Resources cost = civ_building_cost(p.init.civ, building);
			if (!p.res.can_afford(cost))
				break;

			unsigned builder_pid = ent->playerid;
			t.add_building(building, (unsigned)task.x, (unsigned)task.y);
			float sx = (float)task.x, sy = (float)task.y;
			Entity *builder = nullptr;
			if (reachable_stand(t, ent->type, ent->x, ent->y, (int)task.x, (int)task.y, span, sx, sy))
				builder = ent;
			else {
				for (auto &kv : entities) {
					Entity &other = kv.second;
					if (!other.is_alive() || !is_worker(other.type) || other.playerid != builder_pid)
						continue;
					if (other.state != EntityState::alive)
						continue;
					if (!reachable_stand(t, other.type, other.x, other.y, (int)task.x, (int)task.y, span, sx, sy))
						continue;
					builder = &other;
					break;
				}
			}
			t.remove_building(building, (unsigned)task.x, (unsigned)task.y);
			if (!builder)
				break;

			// Clear any depleted tree stumps under the new building footprint permanently (after all checks pass).
			std::vector<IdPoolRef> stumps;
			for (auto &kv : entities) {
				Entity &other = kv.second;
				if (!is_stump(other.type))
					continue;
				int ox = (int)other.x, oy = (int)other.y;
				if (ox >= x0 && oy >= y0 && ox < x0 + span && oy < y0 + span)
					stumps.push_back(other.ref);
			}
			for (IdPoolRef sref : stumps)
				nuke_ref(sref);

			p.res -= cost;
			resources_out.emplace(ent->playerid);

			IdPoolRef builder_ref = builder->ref;
			IdPoolRef bref = add_building(building, builder_pid, (int)task.x, (int)task.y, true);
			Entity *site = entities.try_get(bref);
			builder = entities.try_get(builder_ref);
			WorldView wv(*this);
			if (site && builder && reachable_stand(wv, builder->type, builder->x, builder->y, (int)task.x, (int)task.y, span, sx, sy, builder->ref)
				&& builder->task_build(*site, sx, sy)) {
				int bx0 = (int)task.x - span / 2, by0 = (int)task.y - span / 2;
				if ((int)builder->x >= bx0 && (int)builder->x < bx0 + span && (int)builder->y >= by0 && (int)builder->y < by0 + span) {
					builder->x = sx;
					builder->y = sy;
				}
				dirty_entities.emplace(builder->ref);
			}
			break;
		}
		case EntityTaskType::train_unit: {
			if (task.info_type != (unsigned)EntityIconType::unit || task.info_value >= (unsigned)EntityType::max)
				break;
			EntityType train = (EntityType)task.info_value;

			Player &p = players.at(ent->playerid);
			Resources cost = civ_unit_cost(p.init.civ, train);
			refresh_player(ent->playerid);
			bool can_train = p.res.can_afford(cost) && ent->task_train_unit(train)
				&& can_train_unit(p, ent->type, train);
			if (ent->train_count >= train_queue_max)
				can_train = false;
			if (p.pop >= p.pop_cap)
				can_train = false;
			if (can_train) {
				resources_out.emplace(ent->playerid);
				p.res -= cost;
			}

			if (can_train) {
				if (!ent->train_count) {
					unsigned seconds = std::max(1u, entity_info.at((unsigned)train).build_time);
					ent->train_left = p.steroids ? 1 : seconds * DEFAULT_TICKS_PER_SECOND;
				}
				ent->queue_push(train);
				refresh_player(ent->playerid);
				dirty_entities.emplace(ent->ref);
			}
			break;
		}
		case EntityTaskType::cancel_train: {
			if (is_building(ent->type) && ent->train_count > 0) {
				Player &p = players.at(ent->playerid);
				unsigned slot = std::min(task.info_value, ent->train_count - 1);
				EntityType cancelled = ent->queued_type(slot);
				Resources refund = civ_unit_cost(p.init.civ, cancelled);
				p.res += refund;
				resources_out.emplace(ent->playerid);
				ent->queue_erase(slot);
				if (ent->train_count == 0) {
					ent->train_left = 0;
				} else if (slot == 0 && ent->train_type != cancelled) {
					// a different unit is next, so it has to start from scratch
					unsigned seconds = std::max(1u, entity_info.at((unsigned)ent->train_type).build_time);
					ent->train_left = p.steroids ? 1 : seconds * DEFAULT_TICKS_PER_SECOND;
				}
				refresh_player(ent->playerid);
				dirty_entities.emplace(ent->ref);
			}
			break;
		}
		case EntityTaskType::set_rally: {
			if (!ent->is_alive() || !trains_units(ent->type))
				break;
			ent->has_rally = task.info_value != 0 && task.x < t.w && task.y < t.h;
			ent->rally_x = ent->has_rally ? (uint16_t)task.x : 0;
			ent->rally_y = ent->has_rally ? (uint16_t)task.y : 0;
			dirty_entities.emplace(ent->ref);
			break;
		}
		case EntityTaskType::research: {
			unsigned tech = task.info_value;
			if (ent->type == EntityType::trade_ship && tech <= 2u) {
				ent->trade_res = (uint8_t)tech;
				dirty_entities.emplace(ent->ref);
				break;
			}
			Player &p = players.at(ent->playerid);
			const TechInfo *info = tech_info(tech);
			bool required_ok = can_research(p.init.civ, p.age, p.techs, ent->type, tech);
			if (tech == 101 || tech == 102 || tech == 103) {
				unsigned need_age = tech == 101 ? 1 : tech == 102 ? 2 : 3;
				if (age_building_count(ent->playerid, need_age) < 2)
					required_ok = false;
			}
			if (!info || !required_ok || !ent->built || ent->train_count || ent->research_id)
				break;
			bool already_researching = false;
			for (const auto &kv : entities) {
				const Entity &other = kv.second;
				if (other.is_alive() && is_building(other.type) && other.playerid == ent->playerid && other.research_id == tech) {
					already_researching = true;
					break;
				}
			}
			if (already_researching)
				break;
			if (!p.res.can_afford(info->cost))
				break;
			p.res -= info->cost;
			resources_out.emplace(ent->playerid);
			ent->research_id = tech;
			ent->research_left = p.steroids ? 1 : std::max(1u, info->seconds) * DEFAULT_TICKS_PER_SECOND;
			dirty_entities.emplace(ent->ref);
			break;
		}
		default:
			fprintf(stderr, "%s: unknown entity task type %u\n", __func__, (unsigned)task.type);
			break;
	}
}

bool World::single_team() const noexcept {
	// Skip Gaia and inactive/closed slots
	bool found = false;
	unsigned team = 0;

	for (unsigned i = first_player_idx; i < scn.players.size(); ++i) {
		if (!scn.players[i].active)
			continue;
		if (!found) {
			team = scn.players[i].team;
			found = true;
		} else if (scn.players[i].team != team) {
			return false;
		}
	}

	return found;
}

void World::send_player(IdPoolRef ref, NetPkg &pkg) {
	ZoneScoped;
	Server *ss = dynamic_cast<Server*>(this->s);
	if (!ss) {
		this->s->broadcast(pkg);
		return;
	}

	const Peer *p = ss->try_peer(ref);
	if (p)
		ss->send(*p, pkg);
}

void World::send_player(unsigned i, NetPkg &pkg) {
	ZoneScoped;

	Server *ss = dynamic_cast<Server*>(this->s);
	if (!ss) {
		this->s->broadcast(pkg);
		return;
	}

	for (auto kv : scn.owners) {
		if (kv.second != i)
			continue;

		const Peer *p = ss->try_peer(kv.first);
		if (p)
			ss->send(*p, pkg);
	}
}

void World::send_initial_player_data(unsigned i, PlayerSetting &p) {
	NetPkg pkg;

	// TODO combine messages?
	pkg.set_player_name(i, p.name);
	s->broadcast(pkg);
	pkg.set_player_civ(i, p.civ);
	s->broadcast(pkg);
	pkg.set_player_team(i, p.team);
	s->broadcast(pkg);
}

void World::sanitize_player_settings(Server &ss) {
	ZoneScoped;

	std::unique_lock<std::mutex> lk{ ss.m_peers };

	// Pass 1: Determine active status, human vs CPU type, and co-op display names.
	// CRITICAL CO-OP INVARIANT: Any slot claimed by >= 1 human peers is ALWAYS PlayerType::human!
	for (unsigned i = first_player_idx; i < scn.players.size(); ++i) {
		PlayerSetting &p = scn.players[i];
		p.res = scn.res;

		std::vector<std::string> occupant_names;
		for (const auto &kv : scn.owners) {
			if (kv.second == i) {
				occupant_names.push_back(ss.get_ci(kv.first).username);
			}
		}

		if (!occupant_names.empty()) {
			p.active = true;
			p.type = PlayerType::human;
			if (p.name.empty() || p.name == "Computer" || p.name == "Open") {
				std::string joined;
				for (size_t k = 0; k < occupant_names.size(); ++k) {
					if (k > 0)
						joined += " & ";
					joined += occupant_names[k];
				}
				p.name = joined.substr(0, 40);
			}
		} else if (p.slot_kind == SlotKind::cpu) {
			p.active = true;
			p.type = PlayerType::cpu;
			if (p.name.empty() || p.name == "Computer") {
				p.name = "Computer";
				if (p.civ >= 0 && (size_t)p.civ < ss.civnames.size()) {
					auto it = ss.civs.find(ss.civnames[(size_t)p.civ]);
					if (it != ss.civs.end() && !it->second.empty())
						p.name = it->second[rand() % it->second.size()];
				}
			}
		} else {
			// Unclaimed Open or Closed slot: mark inactive so it does not spawn ghost units
			p.active = false;
			p.type = PlayerType::cpu;
		}
	}

	lk.unlock();

	// Pass 2: Normalize teams.
	// Team 0 ("-") means FFA (unique team per player). If everyone picked the same team > 0, keep it unless all are 0.
	for (unsigned i = first_player_idx; i < scn.players.size(); ++i) {
		PlayerSetting &p = scn.players[i];
		if (!p.active)
			continue;
		if (p.team == 0)
			p.team = 10u + i;
	}

	for (unsigned i = 0; i < scn.players.size(); ++i)
		send_initial_player_data(i, scn.players[i]);
}

void World::create_players() {
	ZoneScoped;

	// force Gaia as special player
	PlayerSetting &gaia = scn.players.at(0);
	gaia.type = PlayerType::cpu;
	gaia.team = 0;
	gaia.active = true;

	Server *ss = dynamic_cast<Server*>(this->s);
	if (ss) {
		sanitize_player_settings(*ss);
	} else {
		NetPkg pkg;
		bool one_team = single_team();

		for (unsigned i = 0; i < scn.players.size(); ++i) {
			PlayerSetting &p = scn.players[i];

			if (i >= first_player_idx && (one_team || p.team == 0))
				p.team = 10u + i;

			p.res = scn.res;
			p.active = true;

			send_initial_player_data(i, p);
		}
	}

	size_t size = (size_t)scn.width * scn.height;
	players.clear();
	for (const PlayerSetting &ps : scn.players) {
		players.emplace_back(ps, size);
		Player &p = players.back();
		p.alive = ps.active;
		p.age = std::clamp((unsigned)std::max(scn.age, 0), 1u, 4u);
		p.explored = scn.explored;
		start_techs(p.techs, p.age, scn.all_technologies, ps.civ);
	}

	if (ss) {
		std::lock_guard<std::mutex> lk(ss->m_peers);
		// create player views
		for (const auto &kv : ss->peers)
			views[kv.second.ref] = NetCamSet();
	}
}

IdPoolRef World::add_building(EntityType t, unsigned player, int x, int y, bool constructing) {
	ZoneScoped;
	assert(is_building(t) && player < MAX_PLAYERS);

	this->t.add_building(t, x, y);

	auto p = entities.emplace(t, player, x, y);
	assert(p.second);

	if (player < players.size()) {
		apply_player_bonuses(p.first->second, players[player], false);
		if (constructing)
			p.first->second.stats.hp = 1u;
	}
	p.first->second.built = !constructing;
	if (t == EntityType::farm) {
		const unsigned civ = player < players.size() ? players[player].init.civ : 0u;
		const uint32_t *pt = player < players.size() ? players[player].techs : nullptr;
		p.first->second.food_left = civ_farm_food(civ, pt);
	} else if (t == EntityType::wonder && !constructing) {
		p.first->second.food_left = 2000;
	}

	players.at(player).new_entity(p.first->second);

	if (constructing)
		spawned_entities.emplace(p.first->first);

	return p.first->first;
}

void World::add_unit(EntityType t, unsigned player, float x, float y) {
	add_unit(t, player, x, y, fmodf(rand(), 360));
}

void World::add_unit(EntityType t, unsigned player, float x, float y, float angle, EntityState state) {
	ZoneScoped;
	assert(!is_building(t) && !is_resource(t) && player < MAX_PLAYERS);

	auto p = entities.emplace(t, player, x, y, angle, state);
	assert(p.second);

	if (player < players.size())
		apply_player_bonuses(p.first->second, players[player], false);

	players.at(player).new_entity(p.first->second);
}

void World::add_resource(EntityType t, float x, float y, unsigned subimage) {
	ZoneScoped;
	assert(is_resource(t));
	// TODO add resource values
	float cx = x + 0.5f, cy = y + 0.5f;
	entities.emplace(t, cx, cy, subimage);
	if (x >= 0 && y >= 0)
		this->t.add_resource((unsigned)x, (unsigned)y);
}

void World::add_berries(float x, float y) {
	add_resource(EntityType::berries, x, y, 0);
}

void World::add_gold(float x, float y) {
	add_resource(EntityType::gold, x, y, rand() % 7);
}

void World::add_stone(float x, float y) {
	add_resource(EntityType::stone, x, y, rand() % 7);
}

IdPoolRef World::spawn_unit(EntityType t, unsigned player, float x, float y) {
	return spawn_unit(t, player, x, y, fmodf(rand(), 360));
}

IdPoolRef World::spawn_unit(EntityType t, unsigned player, float x, float y, float angle) {
	ZoneScoped;
	assert(!is_building(t) && !is_resource(t) && player < MAX_PLAYERS);

	auto p = entities.emplace(t, player, x, y, angle, EntityState::alive);
	assert(p.second);

	auto &ref = p.first;
	if (player < players.size())
		apply_player_bonuses(ref->second, players[player], false);
	players.at(player).new_entity(ref->second);
	spawned_entities.emplace(ref->first);
	return ref->first;
}

void World::spawn_particle(ParticleType t, float x, float y, unsigned owner)
{
	ZoneScoped;

	auto p = particles.emplace(t, x, y, 0);
	assert(p.second);

	IdPoolRef ref = p.first->first;
	if (owner != Player::gaia)
		particle_owner[ref] = owner;
	spawned_particles.emplace(ref);
}

void World::create_entities() {
	ZoneScoped;
	entities.clear();

	/*
	strategy:
	  place ellipsoid on map in centre that is enclosed completely by the map's dimensions, then scale to make it smaller
	  then place town centers along perimeter s.t. they are not too close to each other with random offset to make it look more organic
	*/

	double scale = 0.7;
	double eps_x = t.w * 0.5, eps_y = t.h * 0.5;
	long eps_hw = (long)(scale * t.w / 2), eps_hh = (long)(scale * t.h / 2);

	std::uniform_real_distribution<double> unif(0.0, 2.0 * M_PI);
	std::mt19937 re(scn.seed ? scn.seed : 1u);

	unsigned active_non_gaia = 0;
	for (unsigned pid = first_player_idx; pid < this->players.size(); ++pid)
		if (this->players[pid].alive)
			++active_non_gaia;

	scale = 0.1;
	double angle_step = 2 * M_PI / std::max(1u, active_non_gaia);
	double angle_jitter = angle_step * scale;
	double angle_offset = unif(re);

	scale = 0.1; // NOTE: this + ellipsoid position scale must be less than 1
	double x_jitter = scale * t.w, y_jitter = scale * t.h;

	std::uniform_real_distribution<double> unif_ang(-angle_jitter * 0.5, angle_jitter * 0.5);
	std::uniform_real_distribution<double> unif_jx(-x_jitter * 0.5, x_jitter * 0.5);
	std::uniform_real_distribution<double> unif_jy(-y_jitter * 0.5, y_jitter * 0.5);

	const double villager_radius = 4.0;
	std::vector<std::pair<int, int>> tc_positions;
	std::vector<std::pair<int, int>> group;

	auto add_tree_at = [&](int x, int y) {
		TileType tile = Terrain::tile_type(t.tile_at((unsigned)x, (unsigned)y));
		bool grass = tile == TileType::grass || tile == TileType::grass_desert;
		add_resource(grass ? grass_tree(re()) : desert_tree(re()), (float)x, (float)y, 0);
	};

	// create player stuff (skipping inactive/closed slots while keeping authentic player color indices)
	unsigned active_idx = 0;
	for (unsigned pid = first_player_idx; pid < this->players.size(); ++pid) {
		if (!this->players[pid].alive)
			continue;
		double angle = angle_offset + (active_idx++) * angle_step + unif_ang(re);

		int t_x = std::clamp((int)(eps_x + eps_hw * cos(angle) + unif_jx(re)), 0, (int)t.w - 1);
		int t_y = std::clamp((int)(eps_y + eps_hh * sin(angle) + unif_jy(re)), 0, (int)t.h - 1);
		if (!find_building_site(t, EntityType::town_center, t_x, t_y, t_x, t_y)) {
			// Broad fallback scan across the entire map, preferring spacing from existing TCs.
			bool found_tc = false;
			auto tc_far = [&](int x, int y, int min_dist) {
				int d2 = min_dist * min_dist;
				for (const auto &tc : tc_positions) {
					int dx = x - tc.first, dy = y - tc.second;
					if (dx * dx + dy * dy < d2)
						return false;
				}
				return true;
			};
			for (int pass = 0; pass < 2 && !found_tc; ++pass) {
				const int min_d = pass == 0 ? 12 : 0;
				for (int y = 0; y < (int)t.h && !found_tc; ++y) {
					for (int x = 0; x < (int)t.w && !found_tc; ++x) {
						if (min_d > 0 && !tc_far(x, y, min_d))
							continue;
						if (t.can_place_building(EntityType::town_center, x, y)) {
							t_x = x;
							t_y = y;
							found_tc = true;
						}
					}
				}
			}
			if (!found_tc)
				continue;
		}

		add_building(EntityType::town_center, pid, t_x, t_y);
		tc_positions.emplace_back(t_x, t_y);

		unsigned villagers = this->scn.villagers;
		double r = villager_radius;
		WorldView wv(*this);

		// place villagers around town center facing random directions on valid land only
		for (unsigned j = 0; j < villagers; ++j) {
			angle = unif(re);
			float vx = t_x + 0.5f + (float)(r * cos(angle));
			float vy = t_y + 0.5f + (float)(r * sin(angle));
			int gx = std::clamp((int)std::floor(vx), 0, (int)t.w - 1);
			int gy = std::clamp((int)std::floor(vy), 0, (int)t.h - 1);
			bool placed = false;

			auto is_tile_taken = [&](int nx, int ny) {
				for (auto it = entities.begin(); it != entities.end(); ++it) {
					const Entity &other = it->second;
					if (other.is_alive() && is_unit(other.type) && other.type != EntityType::bird1
						&& (int)std::floor(other.x) == nx && (int)std::floor(other.y) == ny)
						return true;
				}
				return false;
			};

			// Pass 1: untaken valid land tile near the desired ring position.
			for (int rad = 0; rad <= 8 && !placed; ++rad) {
				for (int dy = -rad; dy <= rad && !placed; ++dy) {
					for (int dx = -rad; dx <= rad && !placed; ++dx) {
						if (std::max(std::abs(dx), std::abs(dy)) != rad)
							continue;
						int nx = gx + dx, ny = gy + dy;
						if (nx < 0 || ny < 0 || nx >= (int)t.w || ny >= (int)t.h)
							continue;
						if (!tile_passable(wv, EntityType::villager, nx, ny) || is_tile_taken(nx, ny))
							continue;
						vx = nx + 0.5f;
						vy = ny + 0.5f;
						placed = true;
					}
				}
			}

			// Pass 2: broader spiral around the TC for an untaken valid land tile.
			for (int rad = 1; rad <= 24 && !placed; ++rad) {
				for (int dy = -rad; dy <= rad && !placed; ++dy) {
					for (int dx = -rad; dx <= rad && !placed; ++dx) {
						if (std::max(std::abs(dx), std::abs(dy)) != rad)
							continue;
						int nx = t_x + dx, ny = t_y + dy;
						if (nx < 0 || ny < 0 || nx >= (int)t.w || ny >= (int)t.h)
							continue;
						if (!tile_passable(wv, EntityType::villager, nx, ny) || is_tile_taken(nx, ny))
							continue;
						vx = nx + 0.5f;
						vy = ny + 0.5f;
						placed = true;
					}
				}
			}

			// Pass 3: any valid, in-bounds, non-water, non-obstructed tile near TC (allowing overlap as last resort).
			int max_sr = (int)std::max(t.w, t.h);
			for (int rad = 1; rad < max_sr && !placed; ++rad) {
				for (int dy = -rad; dy <= rad && !placed; ++dy) {
					for (int dx = -rad; dx <= rad && !placed; ++dx) {
						if (std::max(std::abs(dx), std::abs(dy)) != rad)
							continue;
						int nx = t_x + dx, ny = t_y + dy;
						if (nx < 0 || ny < 0 || nx >= (int)t.w || ny >= (int)t.h)
							continue;
						if (!tile_passable(wv, EntityType::villager, nx, ny))
							continue;
						vx = nx + 0.5f;
						vy = ny + 0.5f;
						placed = true;
					}
				}
			}

			if (placed)
				add_unit(EntityType::villager, pid, vx, vy, (float)unif(re));
		}

		// Base EMPIRES.DAT MAP[2] WaterAndLand per-player objects:
		// Berries (59): 1 group of 7 at r=7..16
		// Stone (102): 2 groups of 7 at r=10..35
		// Gold (66): 2 groups of 8 at r=14..min(45, 0.4*min(w,h))
		// Start trees (365/366/367/56/195): 10 scattered at r=8..22
		int r_x = 0, r_y = 0;
		const double gold_max = std::max(20.0, std::min<double>(t.w, t.h) * 0.4);
		const double stone_max = std::max(18.0, std::min<double>(35.0, std::min<double>(t.w, t.h) * 0.35));

		for (int g = 0; g < 2; ++g) {
			if (find_resource_site(t, re, t_x, t_y, 2, 2, 7.0, 16.0, r_x, r_y) &&
				place_resource_group(t, re, r_x, r_y, 7, group)) {
				for (auto &p : group)
					add_berries((float)p.first, (float)p.second);
			}
		}

		for (int g = 0; g < 2; ++g) {
			if (find_resource_site(t, re, t_x, t_y, 2, 2, 10.0, stone_max, r_x, r_y) &&
				place_resource_group(t, re, r_x, r_y, 7, group)) {
				for (auto &p : group)
					add_resource(EntityType::stone, (float)p.first, (float)p.second, re() % 7);
			}
		}

		for (int g = 0; g < 2; ++g) {
			if (find_resource_site(t, re, t_x, t_y, 2, 2, 14.0, gold_max, r_x, r_y) &&
				place_resource_group(t, re, r_x, r_y, 8, group)) {
				for (auto &p : group)
					add_resource(EntityType::gold, (float)p.first, (float)p.second, re() % 7);
			}
		}

		std::uniform_real_distribution<double> tree_r(8.0, 22.0);
		for (int i = 0; i < 10; ++i) {
			for (unsigned tries = 0; tries < 40; ++tries) {
				double a = unif(re), dist = tree_r(re);
				int x = (int)(t_x + dist * cos(a)), y = (int)(t_y + dist * sin(a));
				if (x >= 0 && y >= 0 && x < (int)t.w && y < (int)t.h && stand_tile(t, x, y) && !t.resource_at((unsigned)x, (unsigned)y)) {
					add_tree_at(x, y);
					break;
				}
			}
		}
	}

	auto far_from_tcs = [&](int x, int y, int min_dist) {
		int d2 = min_dist * min_dist;
		for (auto &tc : tc_positions) {
			int dx = x - tc.first, dy = y - tc.second;
			if (dx * dx + dy * dy < d2)
				return false;
		}
		return true;
	};

	const unsigned area_scale = std::max(1u, (t.w * t.h) / 0x5100u);

	// Scaled extra forage groups (2x berries: 6 * scale groups of 6, >= 16 tiles from starts).
	const unsigned extra_berries = 6u * area_scale;
	for (unsigned g = 0; g < extra_berries; ++g) {
		for (unsigned tries = 0; tries < 200; ++tries) {
			int x = (int)(re() % t.w), y = (int)(re() % t.h);
			if (!stand_tile(t, x, y) || !far_from_tcs(x, y, 16))
				continue;
			if (place_resource_group(t, re, x, y, 6, group)) {
				for (auto &p : group)
					add_berries((float)p.first, (float)p.second);
				break;
			}
		}
	}

	// Extra map-wide gold/stone deposits for larger maps so late game never runs dry.
	const unsigned extra_minerals = 2u * area_scale;
	for (unsigned g = 0; g < extra_minerals; ++g) {
		for (unsigned tries = 0; tries < 200; ++tries) {
			int x = (int)(re() % t.w), y = (int)(re() % t.h);
			if (!stand_tile(t, x, y) || !far_from_tcs(x, y, 18))
				continue;
			if (place_resource_group(t, re, x, y, g % 2 == 0 ? 8 : 7, group)) {
				EntityType kind = (g % 2 == 0) ? EntityType::gold : EntityType::stone;
				for (auto &p : group)
					add_resource(kind, (float)p.first, (float)p.second, re() % 7);
				break;
			}
		}
	}

	// Organic forest clumps covering ~16% of land tiles (MAP[2]: 8 clumps at 20%, clear of TCs).
	size_t land_tiles = 0;
	for (unsigned y = 0; y < t.h; ++y)
		for (unsigned x = 0; x < t.w; ++x)
			if (!is_water(Terrain::tile_type(t.tile_at(x, y))))
				land_tiles++;

	const size_t forest_target = std::min<size_t>(1100u, land_tiles * 16u / 100u);
	const unsigned clumps = 8u * area_scale;
	const int per_clump = std::max(12, (int)(forest_target / std::max(1u, clumps)));
	size_t forest_placed = 0;
	for (unsigned c = 0; c < clumps && forest_placed < forest_target; ++c) {
		int sx = -1, sy = -1;
		for (unsigned tries = 0; tries < 200; ++tries) {
			int x = (int)(re() % t.w), y = (int)(re() % t.h);
			if (stand_tile(t, x, y) && !t.resource_at((unsigned)x, (unsigned)y) && far_from_tcs(x, y, 8)) {
				sx = x;
				sy = y;
				break;
			}
		}
		if (sx < 0)
			continue;
		std::vector<std::pair<int, int>> frontier{{sx, sy}};
		std::vector<uint8_t> visited((size_t)t.w * t.h, 0);
		visited[(size_t)sy * t.w + (size_t)sx] = 1;
		int placed = 0;
		while (placed < per_clump && forest_placed < forest_target && !frontier.empty()) {
			size_t idx = (size_t)(re() % frontier.size());
			auto [x, y] = frontier[idx];
			frontier[idx] = frontier.back();
			frontier.pop_back();
			if (!stand_tile(t, x, y) || t.resource_at((unsigned)x, (unsigned)y) || !far_from_tcs(x, y, 7))
				continue;
			add_tree_at(x, y);
			placed++;
			forest_placed++;
			static const int dirs[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
			for (auto &d : dirs) {
				int nx = x + d[0], ny = y + d[1];
				if (nx >= 0 && ny >= 0 && nx < (int)t.w && ny < (int)t.h) {
					size_t ni = (size_t)ny * t.w + (size_t)nx;
					if (!visited[ni]) {
						visited[ni] = 1;
						frontier.emplace_back(nx, ny);
					}
				}
			}
		}
	}

	// Spawn exhaustible shore fish (adjacent to land) and deep fish (open water).
	std::vector<std::pair<int, int>> shore_cands, deep_cands;
	static const int adj8[8][2] = {{1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1}};
	for (int y = 1; y < (int)t.h - 1; ++y) {
		for (int x = 1; x < (int)t.w - 1; ++x) {
			if (t.resource_at((unsigned)x, (unsigned)y))
				continue;
			TileType tt = Terrain::tile_type(t.tile_at((unsigned)x, (unsigned)y));
			bool water = is_water(tt) || tt == TileType::water_desert;
			if (!water)
				continue;
			bool touches_land = false;
			bool all_water_ring = is_water(tt);
			for (auto &d : adj8) {
				int nx = x + d[0], ny = y + d[1];
				TileType nt = Terrain::tile_type(t.tile_at((unsigned)nx, (unsigned)ny));
				if (stand_tile(t, nx, ny))
					touches_land = true;
				if (!is_water(nt))
					all_water_ring = false;
			}
			if (touches_land)
				shore_cands.emplace_back(x, y);
			else if (all_water_ring)
				deep_cands.emplace_back(x, y);
		}
	}

	auto far_from_list = [](const std::vector<std::pair<int, int>> &pts, int x, int y, int min_d) {
		int d2 = min_d * min_d;
		for (auto &p : pts) {
			int dx = x - p.first, dy = y - p.second;
			if (dx * dx + dy * dy < d2)
				return false;
		}
		return true;
	};

	std::vector<std::pair<int, int>> placed_fish;
	// First, place coastal shore fish nearest to each player TC so villagers/docks can reach them.
	for (auto &tc : tc_positions) {
		int best_i = -1;
		int best_d2 = 1 << 30;
		for (size_t i = 0; i < shore_cands.size(); ++i) {
			int fx = shore_cands[i].first, fy = shore_cands[i].second;
			if (!far_from_list(placed_fish, fx, fy, 4))
				continue;
			int dx = fx - tc.first, dy = fy - tc.second;
			int d2 = dx * dx + dy * dy;
			if (d2 < best_d2) {
				best_d2 = d2;
				best_i = (int)i;
			}
		}
		if (best_i >= 0) {
			auto [fx, fy] = shore_cands[(size_t)best_i];
			add_resource(EntityType::fish_shore, (float)fx, (float)fy, 0);
			placed_fish.emplace_back(fx, fy);
		}
	}

	// Additional shore fish scattered along coastlines in organic clusters (~10x density).
	const unsigned shore_clusters = 14u * area_scale;
	std::shuffle(shore_cands.begin(), shore_cands.end(), re);
	unsigned shore_placed = 0;
	for (auto [fx, fy] : shore_cands) {
		if (shore_placed >= shore_clusters * 3u)
			break;
		if (!far_from_list(placed_fish, fx, fy, 3))
			continue;
		add_resource(EntityType::fish_shore, (float)fx, (float)fy, 0);
		placed_fish.emplace_back(fx, fy);
		shore_placed++;
		// Place 1-2 nearby companion shore fish to form a cluster.
		for (auto [cx, cy] : shore_cands) {
			if (shore_placed >= shore_clusters * 3u)
				break;
			int dx = cx - fx, dy = cy - fy;
			int d2 = dx * dx + dy * dy;
			if (d2 >= 1 && d2 <= 4 && far_from_list(placed_fish, cx, cy, 1)) {
				add_resource(EntityType::fish_shore, (float)cx, (float)cy, 0);
				placed_fish.emplace_back(cx, cy);
				shore_placed++;
				if (shore_placed % 3u == 0)
					break;
			}
		}
	}

	// Deep fish (tuna & salmon) in open water clusters (~10x density), Fishing Ship only.
	const unsigned deep_clusters = 20u * area_scale;
	std::shuffle(deep_cands.begin(), deep_cands.end(), re);
	unsigned deep_placed = 0;
	for (auto [fx, fy] : deep_cands) {
		if (deep_placed >= deep_clusters * 4u)
			break;
		if (!far_from_list(placed_fish, fx, fy, 4))
			continue;
		EntityType kind = ((deep_placed / 4u) & 1u) ? EntityType::fish_salmon : EntityType::fish_tuna;
		add_resource(kind, (float)fx, (float)fy, 0);
		placed_fish.emplace_back(fx, fy);
		deep_placed++;
		static const int cluster_offsets[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
		for (auto &off : cluster_offsets) {
			if (deep_placed >= deep_clusters * 4u)
				break;
			int cx = fx + off[0], cy = fy + off[1];
			if (cx <= 1 || cy <= 1 || (unsigned)cx + 1 >= t.w || (unsigned)cy + 1 >= t.h)
				continue;
			if (!is_water(Terrain::tile_type(t.tile_at((unsigned)cx, (unsigned)cy))) || !far_from_list(placed_fish, cx, cy, 1))
				continue;
			add_resource(kind, (float)cx, (float)cy, 0);
			placed_fish.emplace_back(cx, cy);
			deep_placed++;
		}
	}

	// Spawn Gaia fauna (ref AoE1 EMPIRES.DAT MAP[2]):
	// - Near each TC (r=10..22): 1 herd of 4 Gazelles
	// - Wilderness: 3*scale herds of 4 Gazelles, 2*scale pairs of Wild Elephants,
	//   2*scale Lions (far from TCs), and 2*scale Alligators near coastlines.
	auto spawn_herd = [&](EntityType kind, int cx, int cy, int count) {
		int spawned = 0;
		for (int attempt = 0; attempt < count * 12 && spawned < count; ++attempt) {
			int ox = cx + (int)(re() % 5) - 2;
			int oy = cy + (int)(re() % 5) - 2;
			if (ox <= 1 || oy <= 1 || ox >= (int)t.w - 2 || oy >= (int)t.h - 2)
				continue;
			if (!stand_tile(t, ox, oy) || t.resource_at((unsigned)ox, (unsigned)oy))
				continue;
			add_unit(kind, Player::gaia, ox + 0.5f, oy + 0.5f, (float)unif(re));
			spawned++;
		}
	};

	for (auto &tc : tc_positions) {
		int gx = 0, gy = 0;
		if (find_resource_site(t, re, tc.first, tc.second, 2, 2, 10.0, 22.0, gx, gy))
			spawn_herd(EntityType::gazelle, gx, gy, 4);
	}

	for (unsigned g = 0; g < 3u * area_scale; ++g) {
		for (unsigned tries = 0; tries < 100; ++tries) {
			int x = (int)(re() % t.w), y = (int)(re() % t.h);
			if (stand_tile(t, x, y) && !t.resource_at((unsigned)x, (unsigned)y) && far_from_tcs(x, y, 16)) {
				spawn_herd(EntityType::gazelle, x, y, 4);
				break;
			}
		}
	}
	for (unsigned g = 0; g < 2u * area_scale; ++g) {
		for (unsigned tries = 0; tries < 100; ++tries) {
			int x = (int)(re() % t.w), y = (int)(re() % t.h);
			if (stand_tile(t, x, y) && !t.resource_at((unsigned)x, (unsigned)y) && far_from_tcs(x, y, 18)) {
				spawn_herd(EntityType::wild_elephant, x, y, 2);
				break;
			}
		}
	}
	for (unsigned g = 0; g < 2u * area_scale; ++g) {
		for (unsigned tries = 0; tries < 100; ++tries) {
			int x = (int)(re() % t.w), y = (int)(re() % t.h);
			if (stand_tile(t, x, y) && !t.resource_at((unsigned)x, (unsigned)y) && far_from_tcs(x, y, 22)) {
				spawn_herd(EntityType::lion, x, y, 1 + (int)(re() % 2));
				break;
			}
		}
	}
	if (!shore_cands.empty()) {
		unsigned gators = 0;
		for (auto [fx, fy] : shore_cands) {
			if (gators >= 2u * area_scale)
				break;
			if (!far_from_tcs(fx, fy, 18))
				continue;
			for (auto &d : adj8) {
				int lx = fx + d[0], ly = fy + d[1];
				if (lx > 1 && ly > 1 && lx < (int)t.w - 2 && ly < (int)t.h - 2
					&& stand_tile(t, lx, ly) && !t.resource_at((unsigned)lx, (unsigned)ly)) {
					add_unit(EntityType::alligator, Player::gaia, lx + 0.5f, ly + 0.5f, (float)unif(re));
					gators++;
					break;
				}
			}
		}
	}

	WorldView wv(*this);
	for (auto &kv : entities) {
		Entity &ent = kv.second;
		if (!is_worker(ent.type))
			continue;
		float vx = ent.x, vy = ent.y;
		if (snap_goal(wv, ent.type, vx, vy, ent.ref)) {
			ent.x = vx;
			ent.y = vy;
		}
	}
}

void World::startup(UI_TaskInfo *info) {
	ZoneScoped;
	NetPkg pkg;

	// announce server is starting
	pkg.set_start_game(NetStartGameType::announce);
	s->broadcast(pkg);

	pkg.set_scn_vars(scn);
	s->broadcast(pkg);

	if (restored) {
		// everything is there already
		for (unsigned i = 0; i < scn.players.size(); ++i)
			send_initial_player_data(i, scn.players[i]);
	} else {
		if (info) info->next("Creating terrain data");
		create_terrain();
		if (info) info->next("Creating players");
		create_players();
		if (info) info->next("Creating entities");
		create_entities();
	}
	refresh_player_fog();

	// now send all entities to each client
	if (dynamic_cast<Server*>(this->s)) {
		peer_visible_enemies.clear();
		for_each_mp_peer([&](Server &srv, IdPoolRef pref, const Peer &peer, unsigned peer_pid) {
			std::set<IdPoolRef> &vis_set = peer_visible_enemies[pref];
			for (auto &kv : entities) {
				if (!can_peer_see_entity(peer_pid, kv.second))
					continue;
				if (is_enemy_non_building(peer_pid, kv.second))
					vis_set.insert(kv.second.ref);
				pkg.set_entity_add(filter_entity_view(peer_pid, kv.second));
				srv.send(peer, pkg);
			}
		});
		fog_dirty = false;
	} else {
		for (auto &kv : entities) {
			pkg.set_entity_add(kv.second);
			s->broadcast(pkg);
		}
	}

	// send full map in chunks
	for (unsigned y = 0; y < t.h; y += Terrain::chunk_size) {
		for (unsigned x = 0; x < t.w; x += Terrain::chunk_size) {
			unsigned w = std::min(Terrain::chunk_size, t.w - x);
			unsigned h = std::min(Terrain::chunk_size, t.h - y);
			NetTerrainMod tm(fetch_terrain(x, y, w, h));

			pkg.set_terrain_mod(tm);
			s->broadcast(pkg);
		}
	}

	pkg.set_gamespeed(NetGamespeedType::increase, this->logic_gamespeed);
	s->broadcast(pkg);

	if (!restored)
		this->running = true;
	if (!running) {
		pkg.set_gamespeed(NetGamespeedType::pause, 0);
		s->broadcast(pkg);
	}

	// start!
	if (info) info->next("Starting up");
	pkg.set_start_game(NetStartGameType::now);
	s->broadcast(pkg);

	send_resources();
	send_scores();

	if (info) info->dispose();
}

void World::send_gameticks(unsigned n) {
	ZoneScoped;
	if (!n)
		return;

	while (n) {
		unsigned chunk = std::min(n, (unsigned)UINT16_MAX);
		NetPkg pkg;
		pkg.set_gameticks(chunk);
		s->broadcast(pkg);
		n -= chunk;
	}
}

std::optional<unsigned> World::ref2idx(IdPoolRef ref) const noexcept {
	for (auto kv : scn.owners)
		if (kv.first == ref)
			return kv.second;

	return std::nullopt;
}

void World::eventloop(IServer &s, UI_TaskInfo *info) {
	ZoneScoped;

	this->s = &s;
	startup(info);

	auto last = std::chrono::steady_clock::now();
	double dt = 0;

	while (s.is_running() && !gameover) {
		// recompute as logic_gamespeed may change
		bool is_playtest = false;
		double interval_inv = logic_gamespeed * World::gamespeed_step * DEFAULT_TICKS_PER_SECOND;
		if (const char *playtest = std::getenv("AOE_PLAYTEST_DIR"); playtest && playtest[0]) {
			interval_inv *= 40.0;
			is_playtest = true;
		}
		double interval = 1 / std::max(0.01, interval_inv);

		auto now = std::chrono::steady_clock::now();
		std::chrono::duration<double> elapsed = now - last;
		dt += elapsed.count();

		size_t steps = (size_t)(dt * interval_inv);
		// A slow batch must not be counted again as new debt. Cap the work
		// and drop time the sim cannot pay back, then accept orders between chunks.
		const size_t step_budget = is_playtest ? 400 : 8;
		if (steps > step_budget) {
			steps = step_budget;
			dt = 0;
		} else {
			dt -= (double)steps * interval;
		}
		if (dt < 0)
			dt = 0;
		if (dt > interval * (double)step_budget)
			dt = interval * (double)step_budget;

		pump_events();

		if (running) {
			const size_t max_chunk = is_playtest ? 8 : 4;
			while (steps && !gameover) {
				size_t chunk = std::min(steps, max_chunk);
				send_gameticks(chunk);
				for (size_t i = 0; i < chunk; ++i)
					tick();
				steps -= chunk;
				pump_events();
				if (steps)
					push_events();
			}
		}

		push_events();

		last = std::chrono::steady_clock::now();
		unsigned us = dt < interval ? (unsigned)((interval - dt) * 1000 * 1000) : 0;

		if (us > 500)
			std::this_thread::sleep_for(std::chrono::microseconds(us));
	}
}

}
