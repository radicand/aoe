#include "../server.hpp"

#include <algorithm>
#include <cmath>
#include <set>

#include "orders.hpp"
#include "pathing.hpp"

/*
 * Orders that span more than one unit: moving in formation, attack-move and hiding villagers in towers.
 * Everything here runs on the server only. Clients send a GroupOrder and get to see the result.
 */

namespace aoe {

static constexpr unsigned grace_order = 5 * DEFAULT_TICKS_PER_SECOND; // the player is in charge, don't run off
static constexpr unsigned grace_eject = 10 * DEFAULT_TICKS_PER_SECOND;

const char *priority_name(AttackPriority p) noexcept {
	switch (p) {
	case AttackPriority::buildings_first: return "Buildings";
	case AttackPriority::any: return "Any";
	default: return "Units";
	}
}

bool is_combat_unit(EntityType t) noexcept {
	return !is_building(t) && !is_resource(t) && !is_worker(t) && !is_fauna(t)
		&& t != EntityType::bird1 && t != EntityType::priest
		&& t != EntityType::fishing_ship && t != EntityType::trade_ship
		&& t != EntityType::transport_ship;
}

float aggro_radius(EntityType t) noexcept {
	switch (t) {
	case EntityType::scout:
	case EntityType::composite_bowman:
	case EntityType::chariot_archer:
	case EntityType::horse_archer:
	case EntityType::heavy_horse_archer:
	case EntityType::elephant_archer:
	case EntityType::trireme:
	case EntityType::fire_galley:
		return 9.0f;
	case EntityType::stone_thrower:
	case EntityType::catapult:
	case EntityType::heavy_catapult:
	case EntityType::ballista:
	case EntityType::helepolis:
		return 12.0f;
	default:
		return is_tower(t) ? 10.0f : 7.0f;
	}
}

unsigned target_rank(AttackPriority p, EntityType target) noexcept {
	switch (p) {
	case AttackPriority::units_first:
		if (is_combat_unit(target) || is_tower(target))
			return 0;
		return is_building(target) ? 2 : 1;
	case AttackPriority::buildings_first:
		return is_building(target) ? 0 : 1;
	default:
		return 0;
	}
}

/** Archers and siege weapons stay behind the melee units in a line. */
static unsigned line_role(EntityType t) noexcept {
	if (is_worker(t) || t == EntityType::priest)
		return 2;
	switch (t) {
	case EntityType::slinger:
	case EntityType::bowman:
	case EntityType::improved_bowman:
	case EntityType::composite_bowman:
	case EntityType::chariot_archer:
	case EntityType::horse_archer:
	case EntityType::heavy_horse_archer:
	case EntityType::elephant_archer:
	case EntityType::ballista:
	case EntityType::helepolis:
	case EntityType::stone_thrower:
	case EntityType::catapult:
	case EntityType::heavy_catapult:
		return 1;
	default:
		return 0;
	}
}

void World::group_order(WorldEvent &ev) {
	ZoneScoped;
	std::lock_guard<std::mutex> lk(m);
	const GroupOrder &o = std::get<GroupOrder>(ev.data);

	if (o.player < first_player_idx || o.player >= players.size() || !controls_player(ev.src, o.player))
		return;
	Player &p = players[o.player];

	switch (o.type) {
	case GroupOrderType::move:
	case GroupOrderType::attack_move: {
		if (o.x >= t.w || o.y >= t.h)
			break;
		std::vector<Entity*> land, sea;
		for (IdPoolRef ref : std::set<IdPoolRef>(o.refs.begin(), o.refs.end())) {
			Entity *u = entities.try_get(ref);
			if (!u || u->playerid != o.player || !u->is_alive() || is_building(u->type) || is_resource(u->type) || u->type == EntityType::bird1)
				continue;
			if (u->type == EntityType::trade_ship || (u->type == EntityType::transport_ship && !u->cargo.empty())) {
				// these have to unload or stop trading first
				add_event(ev.src, WorldEventType::entity_task, EntityTask(ref, (uint32_t)o.x, (uint32_t)o.y));
				continue;
			}
			u->clear_orders();
			u->job_ref = invalid_ref;
			u->job_type = EntityType::max;
			u->shelter_grace = grace_order;
			(is_boat(u->type) ? sea : land).emplace_back(u);
		}
		move_formation(land, o);
		move_formation(sea, o);
		break;
	}
	case GroupOrderType::shelter: {
		std::set<IdPoolRef> refs(o.refs.begin(), o.refs.end());
		if (refs.empty())
			for (const auto &kv : entities)
				if (kv.second.playerid == o.player && kv.second.is_alive() && is_worker(kv.second.type))
					refs.emplace(kv.first);
		for (IdPoolRef ref : refs) {
			Entity *u = entities.try_get(ref);
			if (u && u->playerid == o.player && u->is_alive() && is_worker(u->type) && u->shelter_target == invalid_ref)
				send_to_shelter(*u, 1e6f);
		}
		break;
	}
	case GroupOrderType::ungarrison: {
		std::set<IdPoolRef> refs(o.refs.begin(), o.refs.end());
		const bool all = refs.empty();
		if (all)
			for (const auto &kv : entities)
				if (kv.second.playerid == o.player && kv.second.is_alive() && is_tower(kv.second.type))
					refs.emplace(kv.first);
		// call off those who are still on their way
		std::vector<IdPoolRef> walking;
		for (const auto &kv : entities)
			if (kv.second.playerid == o.player && kv.second.is_alive() && refs.count(kv.second.shelter_target))
				walking.emplace_back(kv.first);
		for (IdPoolRef ref : walking) {
			Entity &u = entities.at(ref);
			u.task_cancel();
			u.shelter_target = invalid_ref;
			u.shelter_grace = grace_eject;
			resume_work(u);
			dirty_entities.emplace(ref);
		}
		for (IdPoolRef ref : refs) {
			Entity *tower = entities.try_get(ref);
			if (tower && tower->playerid == o.player && tower->is_alive() && is_tower(tower->type))
				eject_garrison(*tower);
		}
		break;
	}
	case GroupOrderType::settings:
		p.smart_seek = o.flags & GroupOrder::seek_flag;
		p.auto_shelter = o.flags & GroupOrder::shelter_flag;
		resources_out.emplace(o.player);
		break;
	default:
		break;
	}
}

/** Give every unit its own place around the destination. All units must be able to walk on the same terrain. */
void World::move_formation(std::vector<Entity*> &units, const GroupOrder &o) {
	if (units.empty())
		return;

	const EntityType mover = units.front()->type;
	const unsigned n = (unsigned)units.size();
	float cx = 0.0f, cy = 0.0f, radius = 0.0f;
	for (const Entity *u : units) {
		cx += u->x;
		cy += u->y;
		radius = std::max(radius, unit_radius(u->type));
	}
	cx /= n;
	cy /= n;

	// the destination itself must be walkable
	int ax = -1, ay = -1, best = 1 << 30;
	for (int reach : { 12, (int)std::max(t.w, t.h) }) {
		for (int dy = -reach; dy <= reach; ++dy) {
			for (int dx = -reach; dx <= reach; ++dx) {
				int d = dx * dx + dy * dy;
				if (d < best && tile_passable(t, mover, (int)o.x + dx, (int)o.y + dy)) {
					best = d;
					ax = (int)o.x + dx;
					ay = (int)o.y + dy;
				}
			}
		}
		if (ax >= 0)
			break;
	}
	if (ax < 0)
		return;
	const float gx = ax + 0.5f, gy = ay + 0.5f;

	float fx = gx - cx, fy = gy - cy;
	const float flen = std::sqrt(fx * fx + fy * fy);
	if (flen < 0.5f) {
		fx = std::cos(units.front()->angle);
		fy = std::sin(units.front()->angle);
	} else {
		fx /= flen;
		fy /= flen;
	}
	const float rx = -fy, ry = fx;
	const float face = std::fmod(std::atan2(fy, fx) + 2.0f * (float)M_PI, 2.0f * (float)M_PI);

	const std::vector<FormationSlot> slots = formation_slots(o.formation, n, 2.0f * radius);

	// Tiles that are connected to the destination, so nobody ends up across a river or behind a forest.
	float extent = 0.0f;
	for (const FormationSlot &s : slots)
		extent = std::max(extent, std::max(std::fabs(s.side), std::fabs(s.back)));
	const int reach = (int)std::ceil(extent * 1.5f) + 6, side = 2 * reach + 1;
	std::vector<uint8_t> seen((size_t)side * side, 0);
	std::vector<std::pair<int, int>> open{ { ax, ay } };
	seen[(size_t)reach * side + reach] = 1;
	for (size_t i = 0; i < open.size(); ++i) {
		static constexpr int dirs[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
		const std::pair<int, int> at = open[i];
		for (const int *d : dirs) {
			int nx = at.first + d[0], ny = at.second + d[1];
			int lx = nx - ax + reach, ly = ny - ay + reach;
			if (lx < 0 || ly < 0 || lx >= side || ly >= side || seen[(size_t)ly * side + lx] || !tile_passable(t, mover, nx, ny))
				continue;
			seen[(size_t)ly * side + lx] = 1;
			open.emplace_back(nx, ny);
		}
	}

	struct Spot { float x, y; };
	std::vector<Spot> spots;
	spots.reserve(n);
	const float min_gap = 2.0f * radius * 0.95f;
	const float wide_gap = std::max(min_gap, 2.0f * radius * formation_spacing(o.formation) * 0.8f);
	auto is_free = [&](float x, float y, float gap) {
		for (const Spot &s : spots)
			if ((s.x - x) * (s.x - x) + (s.y - y) * (s.y - y) < gap * gap)
				return false;
		return true;
	};
	for (const FormationSlot &s : slots) {
		float x = gx + rx * s.side - fx * s.back, y = gy + ry * s.side - fy * s.back;
		int lx = (int)std::floor(x) - ax + reach, ly = (int)std::floor(y) - ay + reach;
		const bool ok = lx >= 0 && ly >= 0 && lx < side && ly < side && seen[(size_t)ly * side + lx] && is_free(x, y, min_gap);
		if (!ok) {
			// keep the distance to the others if possible, otherwise move closer together
			float best_d = 1e9f, bx = gx, by = gy;
			for (float gap : { wide_gap, min_gap }) {
				for (const std::pair<int, int> &tile : open) {
					float tx = tile.first + 0.5f, ty = tile.second + 0.5f;
					float d = (tx - x) * (tx - x) + (ty - y) * (ty - y);
					if (d < best_d && is_free(tx, ty, gap)) {
						best_d = d;
						bx = tx;
						by = ty;
					}
				}
				if (best_d < 1e9f)
					break;
			}
			x = bx;
			y = by;
		}
		spots.push_back({ x, y });
	}

	// Whoever is in front stays in front, and nobody crosses over inside a row.
	auto ahead = [&](const Entity *u) { return (u->x - cx) * fx + (u->y - cy) * fy; };
	auto aside = [&](const Entity *u) { return (u->x - cx) * rx + (u->y - cy) * ry; };
	std::sort(units.begin(), units.end(), [&](const Entity *a, const Entity *b) {
		if (o.formation == FormationMode::line && line_role(a->type) != line_role(b->type))
			return line_role(a->type) < line_role(b->type);
		float fa = ahead(a), fb = ahead(b);
		return fa != fb ? fa > fb : a->ref < b->ref;
	});
	for (unsigned i = 0; i < n;) {
		unsigned end = i;
		while (end < n && slots[end].row == slots[i].row)
			++end;
		std::sort(units.begin() + i, units.begin() + end, [&](const Entity *a, const Entity *b) {
			float sa = aside(a), sb = aside(b);
			return sa != sb ? sa < sb : a->ref < b->ref;
		});
		i = end;
	}

	WorldView wv(*this);
	const bool match = o.formation == FormationMode::line && (o.flags & GroupOrder::match_speed_flag) && n > 1;
	float slowest = 1e9f, farthest = 0.01f;
	auto travel = [&](unsigned i) {
		return std::sqrt((units[i]->x - spots[i].x) * (units[i]->x - spots[i].x) + (units[i]->y - spots[i].y) * (units[i]->y - spots[i].y));
	};
	for (unsigned i = 0; i < n; ++i) {
		units[i]->speed_cap = 0.0f;
		slowest = std::min(slowest, wv.move_speed(*units[i]));
		farthest = std::max(farthest, travel(i));
	}

	for (unsigned i = 0; i < n; ++i) {
		Entity &u = *units[i];
		const float dist = travel(i);
		if (!u.task_move(spots[i].x, spots[i].y))
			continue;
		// those with a shorter way go a bit slower, so that everybody arrives together
		u.speed_cap = match ? slowest * std::clamp(dist / farthest, 0.75f, 1.0f) : 0.0f;
		u.has_face = true;
		u.face_angle = face;
		if (o.type == GroupOrderType::attack_move && is_combat_unit(u.type)) {
			AttackMove &am = u.attack_move;
			am.active = true;
			am.priority = o.priority;
			am.x = spots[i].x;
			am.y = spots[i].y;
			am.speed_cap = u.speed_cap;
			am.face_angle = face;
		}
		dirty_entities.emplace(u.ref);
	}

	if (players[o.player].type == PlayerType::human)
		spawn_particle(ParticleType::moveto, gx, gy, o.player);
}

/** Ships can only go for targets on land if there is water within range of it. */
bool World::boat_can_reach(const Entity &boat, const Entity &target) {
	if (boat.in_range(target) || is_boat(target.type))
		return true;
	float wr = (boat.type == EntityType::fire_galley) ? 2.5f
		: (boat.type == EntityType::scout_ship ? 5.5f
		: (boat.type == EntityType::war_galley ? 6.5f : 7.5f));
	wr += std::max(0.0f, boat.range_bonus);
	int r = (int)std::ceil(wr);
	int tx = (int)std::floor(target.x), ty = (int)std::floor(target.y);
	for (int dy = -r; dy <= r; ++dy)
		for (int dx = -r; dx <= r; ++dx)
			if (dx * dx + dy * dy <= (int)(wr * wr) && tile_passable(t, boat.type, tx + dx, ty + dy))
				return true;
	return false;
}

Entity *World::find_enemy(const Entity &unit, float radius, AttackPriority priority, IdPoolRef ignore) {
	WorldView wv(*this);
	const bool lobs = unit.type == EntityType::stone_thrower || unit.type == EntityType::catapult || unit.type == EntityType::heavy_catapult;
	Entity *best = nullptr;
	unsigned best_rank = 0;
	float best_d2 = 0.0f;

	for (auto &kv : entities) {
		Entity &other = kv.second;
		if (!other.is_alive() || is_resource(other.type) || other.ref == ignore)
			continue;
		if (!wv.is_enemy(unit.playerid, other.playerid) && !(other.playerid == Player::gaia && is_predator(other.type)))
			continue;
		const float dx = other.x - unit.x, dy = other.y - unit.y, d2 = dx * dx + dy * dy;
		if (d2 > radius * radius)
			continue;
		const unsigned rank = target_rank(priority, other.type);
		if (best && (rank > best_rank || (rank == best_rank && (d2 > best_d2 || (d2 == best_d2 && best->ref < other.ref)))))
			continue;
		if (is_boat(unit.type) && !boat_can_reach(unit, other))
			continue;
		if (lobs && d2 < 4.0f && !unit.in_range(other))
			continue;
		best = &other;
		best_rank = rank;
		best_d2 = d2;
	}
	return best;
}

/** Fight everything on the way, then continue to the destination. */
void World::tick_attack_move(Entity &u, bool &dirty) {
	AttackMove &am = u.attack_move;
	if (!am.active)
		return;
	if (!u.is_alive()) {
		am.active = false;
		return;
	}

	const float sight = aggro_radius(u.type) + std::max(0.0f, u.range_bonus);
	auto resume = [&]() {
		const AttackMove keep = am;
		u.task_cancel();
		u.task_move(keep.x, keep.y);
		am = keep;
		am.engaged = false;
		u.speed_cap = keep.speed_cap;
		u.has_face = true;
		u.face_angle = keep.face_angle;
		dirty = true;
	};
	auto engage = [&](Entity &target) {
		if (!u.task_attack(target))
			return false;
		am.engaged = true;
		am.from_x = u.x;
		am.from_y = u.y;
		dirty = true;
		return true;
	};

	if (am.ignore_ticks && !--am.ignore_ticks)
		am.ignore = invalid_ref;
	if (am.pause_ticks)
		--am.pause_ticks;

	Entity *target = u.target_ref != invalid_ref ? entities.try_get(u.target_ref) : nullptr;
	if (target && !target->is_alive())
		target = nullptr;

	if (u.is_attacking() && target) {
		if (!am.engaged) {
			// somebody hit us and we already hit back
			am.engaged = true;
			am.from_x = u.x;
			am.from_y = u.y;
		}
		const float dx = u.x - am.from_x, dy = u.y - am.from_y, leash = sight + attack_move_leash;
		if (dx * dx + dy * dy > leash * leash && !u.in_range(*target)) {
			am.ignore = target->ref;
			am.ignore_ticks = 4 * DEFAULT_TICKS_PER_SECOND;
			resume();
			return;
		}
		if ((ticks + u.ref.first) % 10u == 0u) {
			Entity *better = find_enemy(u, sight, am.priority, am.ignore);
			if (better && target_rank(am.priority, better->type) < target_rank(am.priority, target->type))
				engage(*better);
		}
		return;
	}

	if (am.engaged) {
		if (target) {
			// alive, but there is no way to get there
			am.ignore = target->ref;
			am.ignore_ticks = 10 * DEFAULT_TICKS_PER_SECOND;
			am.pause_ticks = 2 * DEFAULT_TICKS_PER_SECOND;
			resume();
			return;
		}
		Entity *next = find_enemy(u, sight, am.priority, am.ignore);
		if (!next || !engage(*next))
			resume();
		return;
	}

	if (u.state == EntityState::alive) {
		am.active = false; // arrived
		dirty = true;
		return;
	}

	if (!am.pause_ticks && (ticks + u.ref.first) % 5u == 0u)
		if (Entity *next = find_enemy(u, sight, am.priority, am.ignore))
			engage(*next);
}

/** Tell everybody who is allowed to see it that an entity exists. Nobody hears a sound. */
void World::announce_entity(Entity &ent) {
	if (!s || !s->is_running())
		return;
	NetPkg pkg;
	if (!dynamic_cast<Server*>(s)) {
		pkg.set_entity_add(ent);
		s->broadcast(pkg);
		return;
	}
	for_each_mp_peer([&](Server &srv, IdPoolRef pref, const Peer &peer, unsigned peer_pid) {
		if (!can_peer_see_entity(peer_pid, ent))
			return;
		if (is_enemy_non_building(peer_pid, ent))
			peer_visible_enemies[pref].insert(ent.ref);
		pkg.set_entity_add(filter_entity_view(peer_pid, ent));
		srv.send(peer, pkg);
	});
}

bool World::has_threat(unsigned player, float x, float y, float radius) const {
	for (IdPoolRef ref : alive_units) {
		auto it = entities.find(ref);
		if (it == entities.end())
			continue;
		const Entity &other = it->second;
		if (!other.is_alive() || other.playerid == Player::gaia || !is_combat_unit(other.type) || is_ally(player, other.playerid))
			continue;
		const float dx = other.x - x, dy = other.y - y;
		if (dx * dx + dy * dy <= radius * radius)
			return true;
	}
	return false;
}

/** Let a villager run to the closest own tower that still has room, or to \a only if specified. */
bool World::send_to_shelter(Entity &v, float max_dist, IdPoolRef only) {
	if (!v.is_alive() || !is_worker(v.type))
		return false;

	struct Cand { float d2; Entity *tower; };
	std::vector<Cand> cands;
	for (auto &kv : entities) {
		Entity &tower = kv.second;
		if (!is_tower(tower.type) || tower.playerid != v.playerid || !tower.is_alive() || !tower.built)
			continue;
		if (only != invalid_ref && tower.ref != only)
			continue;
		const float dx = tower.x - v.x, dy = tower.y - v.y, d2 = dx * dx + dy * dy;
		if (d2 > max_dist * max_dist)
			continue;
		cands.push_back({ d2, &tower });
	}
	if (cands.empty())
		return false;
	std::sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) {
		return a.d2 != b.d2 ? a.d2 < b.d2 : a.tower->ref < b.tower->ref;
	});

	// those who are on their way have a place reserved
	std::map<IdPoolRef, unsigned> coming;
	for (const auto &kv : entities)
		if (kv.second.shelter_target != invalid_ref && kv.first != v.ref && kv.second.is_alive())
			++coming[kv.second.shelter_target];

	unsigned tries = 0;
	for (const Cand &c : cands) {
		const Entity &tower = *c.tower;
		if (tower.cargo.size() + coming[tower.ref] >= garrison_capacity)
			continue;
		if (++tries > 4)
			break;
		const int span = std::max(1, (int)entity_info.at((unsigned)tower.type).size);
		float sx = v.x, sy = v.y;
		if (!near_building_edge(v, tower) && !reachable_stand(t, v.type, v.x, v.y, (int)tower.x, (int)tower.y, span, sx, sy))
			continue;
		if (!v.task_move(sx, sy))
			return false;
		v.seeking = v.seek_failed = false;
		v.shelter_target = tower.ref;
		dirty_entities.emplace(v.ref);
		return true;
	}
	return false;
}

/** Called for every living villager. */
void World::tick_shelter(Entity &v, bool &dirty) {
	if (v.shelter_grace)
		--v.shelter_grace;

	if (v.shelter_target != invalid_ref) {
		Entity *tower = entities.try_get(v.shelter_target);
		if (tower && tower->is_alive() && tower->playerid == v.playerid && tower->cargo.size() < garrison_capacity) {
			if (near_building_edge(v, *tower)) {
				entering.emplace_back(v.ref, tower->ref);
				return;
			}
			if (v.state == EntityState::moving)
				return;
		}
		// the tower is gone, full or cannot be reached
		v.task_cancel();
		v.shelter_target = invalid_ref;
		if (!send_to_shelter(v, auto_shelter_range)) {
			v.shelter_grace = grace_order;
			resume_work(v);
		}
		dirty = true;
		return;
	}

	if (v.shelter_grace || v.state == EntityState::moving || v.playerid >= players.size() || !players[v.playerid].auto_shelter)
		return;
	if ((ticks + v.ref.first) % 15u != 0u || v.playerid >= has_tower.size() || !has_tower[v.playerid])
		return;
	if (v.is_attacking()) {
		const Entity *target = entities.try_get(v.target_ref);
		if (target && target->playerid != Player::gaia && target->playerid != v.playerid)
			return; // busy fighting
	}
	if (has_threat(v.playerid, v.x, v.y, threat_radius) && send_to_shelter(v, auto_shelter_range))
		dirty = true;
}

bool WorldView::try_shelter(Entity &v, const Entity &aggressor) {
	if (v.shelter_target != invalid_ref)
		return true; // keep running
	if (v.shelter_grace || v.playerid >= w.players.size() || !w.players[v.playerid].auto_shelter)
		return false;
	if (v.playerid >= w.has_tower.size() || !w.has_tower[v.playerid])
		return false;
	// villagers who hunt, or who were sent to fight, know what they are doing
	if (v.is_attacking() && v.target_ref == aggressor.ref)
		return false;
	return w.send_to_shelter(v, auto_shelter_range);
}

/** Move the villagers that reached their tower inside. Must not be called while iterating entities. */
void World::garrison_arrivals() {
	for (const auto &pair : entering) {
		Entity *v = entities.try_get(pair.first), *tower = entities.try_get(pair.second);
		if (!v || !v->is_alive() || !tower || !tower->is_alive())
			continue;
		if (tower->playerid != v->playerid || tower->cargo.size() >= garrison_capacity)
			continue; // tick_shelter finds another one
		Entity copy = *v;
		copy.task_cancel();
		copy.clear_orders();
		copy.target_ref = invalid_ref;
		copy.path.clear();
		copy.path_i = 0;
		tower->cargo.push_back(std::move(copy));
		dirty_entities.emplace(tower->ref);
		dirty_entities.erase(pair.first);
		nuke_ref(pair.first);
	}
	entering.clear();

	for (IdPoolRef ref : converted_towers)
		if (Entity *tower = entities.try_get(ref))
			eject_garrison(*tower);
	converted_towers.clear();
}

/** Put everybody who hides in this tower back on the map. They keep their ref, so they are still in the player's groups. */
void World::eject_garrison(Entity &tower) {
	if (tower.cargo.empty() || !is_tower(tower.type))
		return;

	WorldView wv(*this);
	const int span = std::max(1, (int)entity_info.at((unsigned)tower.type).size);
	const int x0 = (int)tower.x - span / 2, y0 = (int)tower.y - span / 2;
	std::vector<Entity> remaining;
	std::vector<IdPoolRef> out;
	std::vector<std::pair<int, int>> path;

	for (Entity &v : tower.cargo) {
		// closest to where the villager went in, because we know it can walk there
		struct Cand { float d2; int x, y; };
		std::vector<Cand> cands;
		const int reach = tower.is_alive() ? 3 : 6;
		for (int y = y0 - reach; y < y0 + span + reach; ++y)
			for (int x = x0 - reach; x < x0 + span + reach; ++x)
				if (tile_passable(t, v.type, x, y))
					cands.push_back({ (x + 0.5f - v.x) * (x + 0.5f - v.x) + (y + 0.5f - v.y) * (y + 0.5f - v.y), x, y });
		std::stable_sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) { return a.d2 < b.d2; });

		const bool known = tile_passable(t, v.type, (int)v.x, (int)v.y);
		const Cand *spot = nullptr;
		for (const Cand &c : cands) {
			if (!wv.unit_space_free(c.x + 0.5f, c.y + 0.5f, v.type, invalid_ref, false))
				continue;
			if (known && (c.x != (int)v.x || c.y != (int)v.y)
				&& !find_tile_path(t, v.type, v.x, v.y, c.x + 0.5f, c.y + 0.5f, path))
				continue;
			spot = &c;
			break;
		}
		if (!spot && !tower.is_alive() && !cands.empty())
			spot = &cands.front(); // better crowded than dead
		if (!spot) {
			remaining.push_back(std::move(v));
			continue;
		}

		const IdPoolRef ref = v.ref;
		const float px = spot->x + 0.5f, py = spot->y + 0.5f;
		auto ins = entities.restore(ref, v);
		if (!ins.second)
			continue;
		Entity &placed = ins.first->second;
		placed.x = px;
		placed.y = py;
		placed.state = EntityState::alive;
		placed.shelter_target = invalid_ref;
		placed.shelter_grace = grace_eject;
		if (placed.playerid < players.size()) {
			players[placed.playerid].new_entity(placed);
			apply_player_bonuses(placed, players[placed.playerid], true);
		}
		alive_units.push_back(ref);
		out.emplace_back(ref);
	}
	tower.cargo = std::move(remaining);
	dirty_entities.emplace(tower.ref);

	for (IdPoolRef ref : out) {
		Entity &v = entities.at(ref);
		resume_work(v);
		announce_entity(v);
		dirty_entities.emplace(ref);
	}
}

/** Continue with what this villager did before it had to hide. */
void World::resume_work(Entity &v) {
	if (v.job_type == EntityType::max)
		return;

	WorldView wv(*this);
	Entity *job = entities.try_get(v.job_ref);

	if (is_building(v.job_type)) {
		if (job && job->is_alive() && job->playerid == v.playerid) {
			if (job->stats.hp < job->stats.maxhp) {
				const int span = std::max(1, (int)entity_info.at((unsigned)job->type).size);
				float sx = job->x, sy = job->y;
				if (reachable_stand(wv, v.type, v.x, v.y, (int)job->x, (int)job->y, span, sx, sy, v.ref) && v.task_build(*job, sx, sy))
					return;
			}
			if (job->type == EntityType::farm && !wv.farm_taken(*job, v.ref) && v.task_farm(*job))
				return;
		}
		if (v.job_type == EntityType::farm && v.playerid < players.size() && players[v.playerid].smart_seek)
			if (Entity *farm = wv.nearest_farm(v, smart_seek_radius); farm && v.task_farm(*farm))
				v.seeking = true;
		return;
	}

	float sx = 0.0f, sy = 0.0f;
	bool moved_on = false;
	const bool usable = job && (job->is_alive() || job->is_harvestable_carcass()) && !is_stump(job->type);
	if (!usable || !gather_stand(wv, v.type, v.x, v.y, job->x, job->y, sx, sy, v.ref)) {
		if (v.playerid >= players.size() || !players[v.playerid].smart_seek)
			return;
		job = wv.nearest_gather(v.x, v.y, v.job_type, v.type, smart_seek_radius, v.ref, invalid_ref, &sx, &sy);
		moved_on = true;
	}
	if (job && wv.assign_gatherer(v, *job, sx, sy))
		v.seeking = moved_on;
}

/** Send a villager or fishing ship to a resource where it has a place to stand. */
bool WorldView::assign_gatherer(Entity &v, Entity &res, float sx, float sy) {
	if (!v.task_attack(res))
		return false;
	v.target_x = sx;
	v.target_y = sy;
	const float rdx = v.x - res.x, rdy = v.y - res.y;
	const float sdx = v.x - sx, sdy = v.y - sy;
	if (!is_fish(res.type) && rdx * rdx + rdy * rdy > 0.85f * 0.85f && sdx * sdx + sdy * sdy > 0.22f * 0.22f)
		v.state = EntityState::attack_follow;
	w.dirty_entities.emplace(v.ref);
	return true;
}

bool WorldView::farm_taken(const Entity &farm, IdPoolRef ignore) const {
	for (const auto &kv : w.entities) {
		const Entity &other = kv.second;
		if (kv.first != ignore && other.target_ref == farm.ref && other.is_attacking() && is_worker(other.type))
			return true;
	}
	return false;
}

Entity *WorldView::nearest_farm(const Entity &v, float max_dist) {
	Entity *best = nullptr;
	float best_d2 = max_dist * max_dist;
	std::vector<std::pair<int, int>> path;
	for (auto &kv : w.entities) {
		Entity &farm = kv.second;
		if (farm.type != EntityType::farm || farm.playerid != v.playerid || !farm.is_alive() || !farm.built || !farm.food_left)
			continue;
		const float dx = farm.x - v.x, dy = farm.y - v.y, d2 = dx * dx + dy * dy;
		if (d2 > best_d2 || (best && d2 == best_d2 && best->ref < farm.ref) || farm_taken(farm, v.ref))
			continue;
		if (!find_tile_path(*this, v.type, v.x, v.y, farm.x, farm.y, path, v.ref))
			continue;
		best = &farm;
		best_d2 = d2;
	}
	return best;
}

}
