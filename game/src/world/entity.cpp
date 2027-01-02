#include "../game.hpp"

#include <algorithm>
#include <array>

#include <cmath>

#include "../debug.hpp"

#include "../server.hpp"
#include "entity_info.hpp"
#include "pathing.hpp"
#include "production.hpp"

namespace aoe {

static void combat_radius(const Entity &e, float &rx, float &ry) noexcept;
static float weapon_range(EntityType t) noexcept;
static float min_weapon_range(EntityType t) noexcept;

EntityView::EntityView() : ref(invalid_ref), type(EntityType::town_center), playerid(0), x(0), y(0), angle(0), subimage(0), state(EntityState::alive), xflip(false), stats(entity_info.at((unsigned)type)), train_left(0), train_count(0), train_type(EntityType::villager), research_left(0), research_id(0), food_left(0), built(true), target_ref(invalid_ref), attack_cd(0.0f), proj_tx(0.0f), proj_ty(0.0f) {}

EntityView::EntityView(const Entity &e) : ref(e.ref), type(e.type), playerid(e.playerid), x(e.x), y(e.y), angle(e.angle), subimage(e.subimage), state(e.state), xflip(e.xflip), stats(e.stats), train_left(e.train_left), train_count(e.type == EntityType::trade_ship ? (((unsigned)e.trade_phase << 8) | (unsigned)e.trade_res) : e.train_count), train_type(e.train_type), research_left(e.research_left), research_id(e.research_id), food_left(e.type == EntityType::trade_ship ? e.trade_gold : e.food_left), built(e.built), target_ref(e.target_ref), attack_cd(e.attack_cd), proj_tx(e.proj_tx), proj_ty(e.proj_ty), train_queue(e.train_queue), has_rally(e.has_rally), rally_x(e.rally_x), rally_y(e.rally_y)
	, flags((uint8_t)((e.seeking ? flag_seeking : 0) | (e.seek_failed ? flag_seek_failed : 0) | (e.shelter_target != invalid_ref ? flag_sheltering : 0) | (e.attack_move.active ? flag_attack_move : 0)))
	, garrison(is_tower(e.type) ? (uint8_t)e.cargo.size() : 0) {}

Entity::Entity(IdPoolRef ref) : ref(ref), type(EntityType::town_center), playerid(0), x(0), y(0), angle(0), target_ref(invalid_ref), target_x(0), target_y(0), subimage(0), state(EntityState::alive), xflip(false), autotask(false), stats(entity_info.at((unsigned)type)), build_progress(0), food_left(0) {}

Entity::Entity(IdPoolRef ref, EntityType type, unsigned playerid, float x, float y, float angle, EntityState state) : ref(ref), type(type), playerid(playerid), x(x), y(y), angle(angle), target_ref(invalid_ref), target_x(0), target_y(0), subimage(0), state(state), xflip(false), autotask(false), stats(entity_info.at((unsigned)type)), build_progress(0), food_left(type == EntityType::farm ? farm_base_food : is_fish(type) ? fish_base_food : type == EntityType::gazelle ? gazelle_base_food : type == EntityType::wild_elephant ? wild_elephant_base_food : 0) {}

Entity::Entity(IdPoolRef ref, EntityType type, float x, float y, unsigned subimage) : ref(ref), type(type), playerid(0), x(x), y(y), angle(0), target_ref(invalid_ref), target_x(0), target_y(0), subimage(subimage), state(EntityState::alive), xflip(false), autotask(false), stats(entity_info.at((unsigned)type)), build_progress(0), food_left(is_fish(type) ? fish_base_food : 0) {}

Entity::Entity(const EntityView &ev) : ref(ev.ref), type(ev.type), playerid(ev.playerid), x(ev.x), y(ev.y), angle(ev.angle), target_ref(ev.target_ref), target_x(0), target_y(0), subimage(ev.subimage), state(ev.state), xflip(ev.xflip), autotask(false), stats(ev.stats), build_progress(0), attack_cd(ev.attack_cd), proj_tx(ev.proj_tx), proj_ty(ev.proj_ty), train_left(ev.train_left), train_count(ev.train_count), train_type(ev.train_type), train_queue(ev.train_queue), has_rally(ev.has_rally), rally_x(ev.rally_x), rally_y(ev.rally_y), research_left(ev.research_left), research_id(ev.research_id), food_left(ev.food_left), built(ev.built), flags(ev.flags), garrison(ev.garrison) {}

unsigned Entity::queued_count(EntityType t) const noexcept {
	unsigned n = 0;
	if (is_building())
		for (unsigned i = 0; i < train_count && i < train_queue_max; ++i)
			n += queued_type(i) == t;
	return n;
}

void Entity::queue_push(EntityType t) noexcept {
	if (train_count >= train_queue_max)
		return;
	train_queue[train_count] = (uint8_t)t;
	if (!train_count)
		train_type = t;
	++train_count;
}

void Entity::queue_erase(unsigned slot) noexcept {
	if (slot >= train_count || train_count > train_queue_max)
		return;
	train_queue[0] = (uint8_t)train_type;
	for (unsigned i = slot; i + 1 < train_count; ++i)
		train_queue[i] = train_queue[i + 1];
	if (--train_count)
		train_type = (EntityType)train_queue[0];
}

bool Entity::die() noexcept {
	if (!is_alive())
		return false;

	stats.hp = 0;
	// prevent endless dying buildings
	set_state(is_building() ? EntityState::decaying : EntityState::dying);

	return true;
}

void Entity::decay() noexcept {
	set_state(EntityState::decaying);
}

void Entity::reset_anim() noexcept {
	subimage = 0;
	imgtick(0); // fix face depending on angle
}

bool Entity::set_state(EntityState s) noexcept {
	EntityState old = state;

	state = s;
	if (s == EntityState::decaying)
		build_progress = 0.0f;
	reset_anim();

	return old != s;
}

bool Entity::try_state(EntityState s) noexcept {
	if (state == s)
		return false;

	state = s;
	if (s == EntityState::decaying)
		build_progress = 0.0f;
	reset_anim();

	return true;
}

template<typename T> constexpr int signum(T v) {
	return v > 0 ? 1 : v < 0 ? -1 : 0;
}

float Entity::lookat(float x, float y) noexcept {
	float dx = x - this->x, dy = y - this->y;
	// compute angle and make sure it's always positive
	angle = fmodf(atan2(dy, dx) + 2 * M_PI, 2 * M_PI);
	return sqrt(dx * dx + dy * dy);
}

bool Entity::plan_path(WorldView &wv) noexcept {
	float gx = target_x, gy = target_y;
	// A reserved attack spot is already checked. Snapping would push tightly packed attackers off it.
	const bool reserved = stand_ref != invalid_ref && stand_ref == target_ref;
	if (!reserved && !snap_goal(wv, type, gx, gy, ref))
		return false;
	target_x = gx;
	target_y = gy;
	path_gx = gx;
	path_gy = gy;
	path_i = 0;
	if (!find_tile_path(wv, type, x, y, gx, gy, path, ref))
		return false;
	smooth_path(wv, type, x, y, gx, gy, path);
	return true;
}

static bool step_aside(Entity &e, WorldView &wv) noexcept {
	int x = (int)e.x, y = (int)e.y;
	static const int dirs[8][2] = {{1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1}};
	struct Cand { float dist; int x; int y; };
	Cand cands[8];
	int n = 0;
	for (auto &d : dirs) {
		int nx = x + d[0], ny = y + d[1];
		if (!tile_passable(wv, e.type, nx, ny) || wv.unit_on(nx, ny, e.ref))
			continue;
		if (d[0] && d[1] && (!tile_passable(wv, e.type, x + d[0], y) || !tile_passable(wv, e.type, x, y + d[1])))
			continue;
		float dx = (nx + 0.5f) - e.target_x, dy = (ny + 0.5f) - e.target_y;
		cands[n++] = {dx * dx + dy * dy, nx, ny};
	}
	for (int i = 0; i < n; ++i) {
		for (int j = i + 1; j < n; ++j) {
			if (cands[j].dist < cands[i].dist)
				std::swap(cands[i], cands[j]);
		}
	}
	float speed = wv.move_speed(e);
	for (int i = 0; i < n; ++i) {
		float dx = (cands[i].x + 0.5f) - e.x, dy = (cands[i].y + 0.5f) - e.y;
		float angle = std::fmod(std::atan2(dy, dx) + 2.f * (float)M_PI, 2.f * (float)M_PI);
		float nx = e.x + speed * std::cos(angle);
		float ny = e.y + speed * std::sin(angle);
		if (!tile_passable(wv, e.type, (int)nx, (int)ny) && ((int)nx != x || (int)ny != y))
			continue;
		if (((int)nx != x || (int)ny != y) && wv.unit_on((int)nx, (int)ny, e.ref))
			continue;
		e.angle = angle;
		e.x = nx;
		e.y = ny;
		e.path.clear();
		return true;
	}
	return false;
}

bool Entity::move(WorldView &wv) noexcept {
	if (path.empty() || path_i >= path.size() || path_gx != target_x || path_gy != target_y) {
		if (state == EntityState::build_follow && build_path_backoff > 0) {
			--build_path_backoff;
			return false;
		}
		if (!plan_path(wv)) {
			// Only use step_aside when physically trapped on an impassable tile.
			// find_tile_path ignores other units, so stepping between passable tiles
			// when no terrain path exists only causes units/animals to flip back and forth.
			bool trapped = !tile_passable(wv, type, (int)x, (int)y);
			if (trapped && step_aside(*this, wv)) {
				build_path_backoff = 0;
				build_path_fails = 0;
				return true;
			}
			if (state == EntityState::build_follow) {
				if (++build_path_fails >= 3) {
					IdPoolRef bad = target_ref;
					float sx = 0.f, sy = 0.f;
					if (Entity *next = wv.nearest_unfinished_building(playerid, x, y, 24.0f, type, ref, sx, sy, bad))
						return task_build(*next, sx, sy);
					target_ref = invalid_ref;
					build_path_backoff = 0;
					build_path_fails = 0;
					return set_state(EntityState::alive);
				}
				build_path_backoff = 30;
				return false;
			}
			path.clear();
			return set_state(EntityState::alive);
		}
		build_path_backoff = 0;
		build_path_fails = 0;
	}

	float speed = wv.move_speed(*this);
	float goal_x = target_x, goal_y = target_y;
	auto next_goal = [&]() {
		goal_x = target_x;
		goal_y = target_y;
		if (path_i >= path.size())
			return;
		const std::pair<int, int> &p = path[path_i];
		// Walk straight to the exact stand in the last tile. Going to its center first made units hop sideways on arrival.
		if (path_i + 1 == path.size() && (int)std::floor(target_x) == p.first && (int)std::floor(target_y) == p.second)
			return;
		goal_x = p.first + 0.5f;
		goal_y = p.second + 0.5f;
	};
	next_goal();

	float step = speed;
	float distance = lookat(goal_x, goal_y);
	if (distance < speed) {
		int nx = (int)goal_x, ny = (int)goal_y;
		if (!tile_passable(wv, type, nx, ny) && !(state == EntityState::build_follow))
			return plan_path(wv);
		x = goal_x;
		y = goal_y;
		if (path_i + 1 < path.size()) {
			path_i++;
			// Spend what is left of this tick on the next leg, otherwise units stutter at every turn.
			step -= distance;
			next_goal();
			if (step < 0.0001f || lookat(goal_x, goal_y) <= step)
				return true;
			goto walk;
		}
		float fx = target_x, fy = target_y;
		if (!wv.unit_space_free(fx, fy, type, ref, false)) {
			float nfx = fx, nfy = fy;
			if (wv.find_free_spot(fx, fy, type, ref, nfx, nfy)) {
				bool ok_spot = true;
				if (state == EntityState::build_follow) {
					if (Entity *site = wv.try_get(target_ref)) {
						int span = std::max(1, (int)entity_info.at((unsigned)site->type).size);
						float x0 = (float)((int)site->x - span / 2), y0 = (float)((int)site->y - span / 2);
						float cx = std::clamp(nfx, x0, x0 + span), cy = std::clamp(nfy, y0, y0 + span);
						float sdx = nfx - cx, sdy = nfy - cy;
						ok_spot = sdx * sdx + sdy * sdy <= 0.85f * 0.85f;
					}
				}
				if (ok_spot) {
					fx = nfx;
					fy = nfy;
				}
			} else {
				path.clear();
				return set_state(EntityState::alive);
			}
		}
		x = fx;
		y = fy;
		target_x = fx;
		target_y = fy;
		path.clear();
		if (state != EntityState::build_follow && target_ref != invalid_ref) {
			Entity *arrived = wv.try_get(target_ref);
			if (arrived && !in_range(*arrived)) {
				if (is_boat(type) && !is_boat(arrived->type)) {
					// Reached closest shoreline water tile but target is still out of range inland; drop unreachable target.
					target_ref = invalid_ref;
					return set_state(EntityState::alive);
				}
				// Target moved or find_free_spot pushed us out of gather range; reset target_x/y so attack() picks a fresh stand.
				target_x = arrived->x;
				target_y = arrived->y;
				return true;
			}
		}
		if (state == EntityState::build_follow) {
			Entity *site = wv.try_get(target_ref);
			if (!site)
				return set_state(EntityState::alive);
			int span = std::max(1, (int)entity_info.at((unsigned)site->type).size);
			float x0 = (float)((int)site->x - span / 2), y0 = (float)((int)site->y - span / 2);
			float cx = std::clamp(x, x0, x0 + span);
			float cy = std::clamp(y, y0, y0 + span);
			float dx = x - cx, dy = y - cy;
			if (dx * dx + dy * dy > 0.85f * 0.85f) {
				float sx = target_x, sy = target_y;
				path.clear();
				if (!reachable_stand(wv, type, x, y, (int)site->x, (int)site->y, span, sx, sy, ref)) {
					// Trying again every tick would slow down the whole game.
					target_ref = invalid_ref;
					return set_state(EntityState::alive);
				}
				target_x = sx;
				target_y = sy;
				return true;
			}
			lookat(site->x, site->y);
			return set_state(EntityState::build);
		}
		if (target_ref == invalid_ref && has_face) {
			angle = face_angle;
			has_face = false;
		}
		return set_state(target_ref != invalid_ref ? EntityState::attack : EntityState::alive);
	}

walk:
	float nx = x + step * cos(angle);
	float ny = y + step * sin(angle);
	// A unit left inside a footprint cannot step off if every short step stays blocked.
	bool escaping = !tile_passable(wv, type, (int)x, (int)y);
	if (!tile_passable(wv, type, (int)nx, (int)ny) && !escaping) {
		// If a diagonal step clips an impassable corner, recenter on the current
		// passable tile before replanning so we don't spin on the same blocked corner.
		float cx = (float)(int)x + 0.5f, cy = (float)(int)y + 0.5f;
		float cdx = cx - x, cdy = cy - y;
		if (cdx * cdx + cdy * cdy > 0.01f) {
			float cd = std::sqrt(cdx * cdx + cdy * cdy);
			if (cd <= speed) {
				x = cx;
				y = cy;
			} else {
				x += (cdx / cd) * speed;
				y += (cdy / cd) * speed;
			}
			// The straight legs were only checked from where we stood before, so plan again from here.
			path.clear();
			return true;
		}
		path.clear();
		return plan_path(wv);
	}
	// Moving units pass through each other in transit; radius spacing is enforced at final stands.
	x = nx;
	y = ny;
	return true;
}

// Melee units may stand in two rows around a building, so a big group can all join in.
static constexpr float siege_gap_max = 1.15f;

/** Distance between a point and the edge of a building's footprint. */
static float footprint_gap(const Entity &b, float x, float y) noexcept {
	int span = std::max(1, (int)entity_info.at((unsigned)b.type).size);
	float x0 = (float)((int)b.x - span / 2), y0 = (float)((int)b.y - span / 2);
	float dx = x - std::clamp(x, x0, x0 + span), dy = y - std::clamp(y, y0, y0 + span);
	return std::sqrt(dx * dx + dy * dy);
}

bool Entity::melee_siege(const Entity &b) const noexcept {
	return aoe::is_building(b.type) && b.playerid != playerid && !is_building() && !is_boat(type)
		&& type != EntityType::priest && weapon_range(type) == 0.0f && min_weapon_range(type) == 0.0f;
}

/**
 * Give every melee attacker its own spot around the building, instead of sending all to the nearest edge.
 * \a handled is false if there is no spot we can walk to.
 */
bool Entity::attack_building(WorldView &wv, Entity &b, bool &handled) noexcept {
	handled = true;
	if (state == EntityState::attack) {
		if (footprint_gap(b, x, y) <= siege_gap_max + 0.1f)
			return false;
		stand_ref = invalid_ref;
	}

	if (stand_ref != b.ref) {
		if (stand_wait > 0) {
			--stand_wait;
			handled = false;
			return false;
		}
		int span = std::max(1, (int)entity_info.at((unsigned)b.type).size);
		float sx = x, sy = y;
		if (!attack_stand(wv, type, x, y, (int)b.x, (int)b.y, span, siege_gap_max, sx, sy, ref)) {
			stand_wait = 20;
			handled = false;
			return false;
		}
		target_x = sx;
		target_y = sy;
		stand_ref = b.ref;
		path.clear();
	}

	bool d = try_state(EntityState::attack_follow);
	float dx = target_x - x, dy = target_y - y;
	float speed = wv.move_speed(*this);
	if (dx * dx + dy * dy > speed * speed)
		return d | move(wv);

	if (!wv.unit_space_free(target_x, target_y, type, ref, false, siege_spacing_tight - 0.02f)) {
		// Somebody else got here first, look for another spot.
		stand_ref = invalid_ref;
		return d;
	}
	x = target_x;
	y = target_y;
	path.clear();
	lookat(b.x, b.y);
	return d | try_state(EntityState::attack);
}

bool Entity::attack(WorldView &wv) noexcept {
	Entity *t = wv.try_get(target_ref);
	if (!t) {
		target_ref = invalid_ref;
		if (is_building() || (autotask && is_worker(type)))
			return set_state(EntityState::alive);
		return set_state(EntityState::moving);
	}

	// stop attacking if dead or allied (except working a completed friendly farm or priest healing allied unit)
	const bool farming_own = t->type == EntityType::farm && t->playerid == playerid && t->built && t->food_left > 0 && is_worker(type);
	const bool is_ally = t->playerid == playerid || (t->playerid != Player::gaia && !wv.is_enemy(playerid, t->playerid));
	const bool healing_own = type == EntityType::priest && is_ally && !aoe::is_building(t->type) && !is_resource(t->type) && t->stats.hp < t->stats.maxhp;
	const bool hunting_carcass = is_worker(type) && is_huntable(t->type) && t->state == EntityState::decaying && t->food_left > 0;
	if ((!t->is_alive() && !hunting_carcass) || (is_ally && !farming_own && !healing_own)) {
		target_ref = invalid_ref;
		return set_state(EntityState::alive);
	}

	// Stumps hold no wood. The original drops the tree and asks for another.
	if (is_worker(type) && is_stump(t->type)) {
		target_ref = invalid_ref;
		return set_state(EntityState::alive);
	}

	lookat(t->x, t->y);

	if (melee_siege(*t)) {
		bool handled = false;
		bool d = attack_building(wv, *t, handled);
		if (handled)
			return d;
	}

	// determine if we have to follow the target to stay in range of attack
	bool within = in_range(*t);
	if (within && state != EntityState::attack && (is_resource(t->type) || t->is_harvestable_carcass()) && !is_fish(t->type)) {
		// Don't stop early at the 1.55-tile outer ring while approaching a tree/resource;
		// walk all the way up to the chosen tight gather_stand (0.72 tiles) unless already very close or arrived at stand.
		float rdx = t->x - x, rdy = t->y - y;
		float sdx = target_x - x, sdy = target_y - y;
		float tdx = target_x - t->x, tdy = target_y - t->y;
		bool close_now = (rdx * rdx + rdy * rdy) <= 0.85f * 0.85f;
		bool stand_valid = (tdx * tdx + tdy * tdy) < 1.50f * 1.50f && (tdx * tdx + tdy * tdy) > 0.35f * 0.35f;
		bool at_stand = stand_valid && (sdx * sdx + sdy * sdy) <= 0.22f * 0.22f;
		if (!close_now && !at_stand)
			within = false;
	}
	if (!within && state == EntityState::attack && !is_building() && !is_resource(t->type) && weapon_range(type) == 0.0f) {
		// Allow a melee swing already in progress to finish if the fleeing target is still within follow-through reach.
		if (in_strike_range(*t))
			within = true;
	}
	if (within) {
		if (is_building()) {
			// Ensure tower target orientation stays synced while tracking moving enemies.
			return try_state(EntityState::attack) || true;
		}
		if (state != EntityState::attack && !wv.unit_space_free(x, y, type, ref, false)) {
			float fx = x, fy = y;
			bool got = (is_resource(t->type) || t->is_harvestable_carcass())
				? gather_stand(wv, type, x, y, t->x, t->y, fx, fy, ref)
				: wv.find_free_spot(x, y, type, ref, fx, fy);
			if (got) {
				target_x = fx;
				target_y = fy;
				path.clear();
				bool changed = try_state(EntityState::attack_follow);
				if (state == EntityState::attack_follow)
					return changed | move(wv);
				return changed;
			}
		}
		return try_state(EntityState::attack);
	}

	if (is_building()) {
		target_ref = invalid_ref;
		return set_state(EntityState::alive);
	}

	bool d = try_state(EntityState::attack_follow);
	// Siege units with a minimum range must back away if too close instead of walking into melee.
	const float mwr = min_weapon_range(type);
	if (mwr > 0.0f && !is_resource(t->type)) {
		float arx, ary, trx, tryy;
		combat_radius(*this, arx, ary);
		combat_radius(*t, trx, tryy);
		float rdx = std::max(0.0f, std::fabs(t->x - x) - arx - trx);
		float rdy = std::max(0.0f, std::fabs(t->y - y) - ary - tryy);
		float gap = std::sqrt(rdx * rdx + rdy * rdy);
		if (gap < mwr) {
			float away_x = x - t->x, away_y = y - t->y;
			float len = std::sqrt(away_x * away_x + away_y * away_y);
			if (len < 0.01f) { away_x = 1.0f; away_y = 0.0f; len = 1.0f; }
			float want = (mwr - gap) + 1.5f;
			float rx = std::clamp(x + (away_x / len) * want, 1.0f, (float)wv.map_w() - 2.0f);
			float ry = std::clamp(y + (away_y / len) * want, 1.0f, (float)wv.map_h() - 2.0f);
			float dtx = rx - target_x, dty = ry - target_y;
			if (path.empty() || dtx * dtx + dty * dty > 1.0f) {
				target_x = rx;
				target_y = ry;
				path.clear();
			}
			return d |= move(wv);
		}
	}
	if (!is_resource(t->type) && !(t->type == EntityType::farm && t->playerid == playerid && is_worker(type)) && !healing_own) {
		float dx = t->x - x, dy = t->y - y;
		if (dx * dx + dy * dy < 2.25f) {
			// Dat melee: villager radius 0.2, weapon range 0. Adjacent tile centers
			// leave an edge gap of 0.6, just past inAttackRange reach 0.583.
			lookat(t->x, t->y);
			float speed = wv.move_speed(*this);
			float nx = x + speed * std::cos(angle);
			float ny = y + speed * std::sin(angle);
			bool same = (int)nx == (int)x && (int)ny == (int)y;
			bool stepped = false;
			if ((tile_passable(wv, type, (int)nx, (int)ny) || same) && (!wv.unit_on((int)nx, (int)ny, ref) || same)) {
				x = nx;
				y = ny;
				stepped = true;
			} else {
				// Stay on this tile and close to the edge. Adjacent centers are
				// just outside melee reach, and the target tile is often blocked.
				int tx = (int)x, ty = (int)y;
				float cx = std::clamp(nx, (float)tx + 0.001f, (float)tx + 0.999f);
				float cy = std::clamp(ny, (float)ty + 0.001f, (float)ty + 0.999f);
				if (cx != x || cy != y) {
					x = cx;
					y = cy;
					stepped = true;
				}
			}
			if (in_range(*t))
				return d | try_state(EntityState::attack);
			if (stepped)
				return true;
		}
	}
	if (is_resource(t->type)) {
		// Keep the chosen stand. Re-picking the nearest free spot every tick
		// rebuilds the path and walks gatherers off the resource.
		float sdx = target_x - t->x, sdy = target_y - t->y;
		int sx_i = (int)std::floor(target_x), sy_i = (int)std::floor(target_y);
		bool stand_ok = tile_passable(wv, type, sx_i, sy_i)
			&& sdx * sdx + sdy * sdy < 1.55f * 1.55f
			&& wv.unit_space_free(target_x, target_y, type, ref, false);
		if (!stand_ok) {
			float sx = t->x, sy = t->y;
			if (gather_stand(wv, type, x, y, t->x, t->y, sx, sy, ref)) {
				target_x = sx;
				target_y = sy;
				path.clear();
			} else {
				// No free stand left around this resource; seek the next valid resource of the same type nearby
				// (explicitly ignoring self and excluding the blocked resource t->ref).
				float asx = 0.0f, asy = 0.0f;
				if (Entity *alt = wv.nearest_gather(x, y, t->type, type, 16.0f, ref, t->ref, &asx, &asy)) {
					bool ok = task_attack(*alt);
					if (ok) {
						target_x = asx;
						target_y = asy;
						path.clear();
					}
					return ok;
				}
				target_ref = invalid_ref;
				path.clear();
				return set_state(EntityState::alive);
			}
		}
	} else {
		// For buildings (except friendly farms, which farmers walk into), approach the nearest point on the footprint edge.
		float gx = t->x, gy = t->y;
		if (aoe::is_building(t->type) && !farming_own) {
			int span = std::max(1, (int)entity_info.at((unsigned)t->type).size);
			float x0 = (float)((int)t->x - span / 2), y0 = (float)((int)t->y - span / 2);
			gx = std::clamp(x, x0, x0 + span);
			gy = std::clamp(y, y0, y0 + span);
		}
		float dx = gx - target_x, dy = gy - target_y;
		float move_thresh = is_boat(type) ? 1.8f : 1.0f;
		bool target_moved = !aoe::is_building(t->type) && dx * dx + dy * dy > move_thresh * move_thresh;
		if (path.empty() || target_moved) {
			target_x = gx;
			target_y = gy;
			path.clear();
		}
	}
	return d |= move(wv);
}

bool Entity::tick(WorldView &wv) noexcept {
	// check we haven't become undead (exhausted tree stumps legitimately have 0 HP)
	if (!stats.hp && !is_stump(type))
		return die();

	switch (state) {
	case EntityState::moving: return move(wv);
	case EntityState::build_follow: {
		Entity *t = wv.try_get(target_ref);
		if (!t || !t->is_alive() || !t->is_building() || t->playerid != playerid || t->stats.hp >= t->stats.maxhp) {
			float sx = 0.f, sy = 0.f;
			if (Entity *next = wv.nearest_unfinished_building(playerid, x, y, 24.0f, type, ref, sx, sy))
				return task_build(*next, sx, sy);
			target_ref = invalid_ref;
			return set_state(EntityState::alive);
		}
		int span = std::max(1, (int)entity_info.at((unsigned)t->type).size);
		float x0 = (float)((int)t->x - span / 2), y0 = (float)((int)t->y - span / 2);
		float cx = std::clamp(x, x0, x0 + span);
		float cy = std::clamp(y, y0, y0 + span);
		float dx = x - cx, dy = y - cy;
		if (dx * dx + dy * dy <= 0.85f * 0.85f) {
			lookat(t->x, t->y);
			return set_state(EntityState::build);
		}
		return move(wv);
	}
	case EntityState::build: {
		Entity *t = wv.try_get(target_ref);
		if (!t || !t->is_alive() || !t->is_building() || t->playerid != playerid || t->stats.hp >= t->stats.maxhp) {
			float sx = 0.f, sy = 0.f;
			if (Entity *next = wv.nearest_unfinished_building(playerid, x, y, 24.0f, type, ref, sx, sy))
				return task_build(*next, sx, sy);
			target_ref = invalid_ref;
			return set_state(EntityState::alive);
		}
		int span = std::max(1, (int)entity_info.at((unsigned)t->type).size);
		float x0 = (float)((int)t->x - span / 2), y0 = (float)((int)t->y - span / 2);
		float cx = std::clamp(x, x0, x0 + span);
		float cy = std::clamp(y, y0, y0 + span);
		float dx = x - cx, dy = y - cy;
		if (dx * dx + dy * dy > 0.85f * 0.85f)
			return set_state(EntityState::build_follow);
		float prev_angle = angle;
		lookat(t->x, t->y);
		return std::fabs(angle - prev_angle) > 0.01f;
	}
	case EntityState::attack:
	case EntityState::attack_follow:
		return attack(wv);
	}

	return false;
}

void Entity::set_type(EntityType type, bool resethp) {
	if (this->type == type)
		return;

	unsigned hp = stats.hp;
	unsigned maxhp = stats.maxhp;
	const EntityInfo &old_info = entity_info.at((unsigned)this->type);
	const unsigned atk_bonus = stats.attack > old_info.atk ? (stats.attack - old_info.atk) : 0u;
	const unsigned atk_bld_bonus = stats.attack_bld > old_info.atk_bld ? (stats.attack_bld - old_info.atk_bld) : 0u;
	stats = entity_info.at((unsigned)type);

	if (!resethp) {
		if (is_worker(this->type) && is_worker(type)) {
			if (maxhp > stats.maxhp)
				stats.maxhp = maxhp;
			stats.attack += atk_bonus;
			stats.attack_bld += atk_bld_bonus;
		}
		stats.hp = std::clamp(hp, 0u, stats.maxhp);
	}

	this->type = type;
}

unsigned Entity::get_atk(const EntityStats &aggr) noexcept {
	return std::min(this->stats.hp, is_building() ? aggr.attack_bld : aggr.attack);
}

static bool is_pierce_attacker(EntityType t) noexcept {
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
	case EntityType::scout_ship:
	case EntityType::war_galley:
	case EntityType::trireme:
	case EntityType::watch_tower:
	case EntityType::sentry_tower:
	case EntityType::guard_tower:
	case EntityType::ballista_tower:
		return true;
	default:
		return false;
	}
}

bool Entity::hit(WorldView &wv, Entity &aggressor) noexcept {
	ZoneScoped;
	unsigned atk = get_atk(aggressor.stats);

	switch (aggressor.type) {
	case EntityType::priest:
		if (playerid == aggressor.playerid || (playerid != Player::gaia && !wv.is_enemy(aggressor.playerid, playerid))) {
			if (!is_building() && !is_resource(type) && stats.hp < stats.maxhp) {
				stats.hp = std::min(stats.maxhp, stats.hp + (unsigned)std::max<uint8_t>(1u, aggressor.heal_rate));
				if (stats.hp >= stats.maxhp) {
					aggressor.target_ref = invalid_ref;
					aggressor.set_state(EntityState::alive);
				}
				return true;
			}
			aggressor.target_ref = invalid_ref;
			aggressor.set_state(EntityState::alive);
			return false;
		}
		if (wv.try_convert(*this, aggressor)) {
			aggressor.target_ref = invalid_ref;
			aggressor.set_state(EntityState::alive);
			return true;
		}
		return false;
	default:
		if (type == EntityType::farm && aggressor.playerid == playerid && is_worker(aggressor.type) && built) {
			unsigned got = std::min(std::max(1u, atk), food_left);
			wv.collect(aggressor.playerid, Resources(0, got, 0, 0));
			if (food_left <= got) {
				food_left = 0;
				return die();
			}
			food_left -= got;
			break;
		}
		if (is_fish(type)) {
			unsigned rate = aggressor.type == EntityType::fishing_ship ? 1u : std::max(1u, atk);
			unsigned got = std::min(rate, food_left);
			wv.collect(aggressor.playerid, Resources(0, got, 0, 0));
			if (food_left <= got) {
				food_left = 0;
				return die();
			}
			food_left -= got;
			break;
		}
		if (is_resource(type)) {
			switch (type) {
			case EntityType::berries:
				wv.collect(aggressor.playerid, Resources(0, atk, 0, 0));
				break;
			case EntityType::gold:
				wv.collect(aggressor.playerid, Resources(0, 0, atk, 0));
				break;
			case EntityType::stone:
				wv.collect(aggressor.playerid, Resources(0, 0, 0, atk));
				break;
			}
		}

		if (is_tree(type) && !is_stump(type)) {
			unsigned got = std::min(atk, stats.hp);
			wv.collect(aggressor.playerid, Resources(got, 0, 0, 0));
			if (stats.hp <= atk) {
				wv.terrain().remove_resource((unsigned)x, (unsigned)y);
				set_type(EntityType::dead_tree1, true);
				stats.hp = 0;
				return set_state(EntityState::alive);
			}
			stats.hp -= atk;
			break;
		}

		if (atk > 0u) {
			unsigned arm = is_pierce_attacker(aggressor.type) ? (unsigned)pierce_armor : (unsigned)armor;
			atk = atk > arm ? (atk - arm) : 1u;
		}

		if (stats.hp <= atk) {
			if (is_huntable(type)) {
				// Decomp t_c_obj.cpp:674: a predator kill leaves 0 food on the carcass.
				if (is_predator(aggressor.type))
					food_left = 0;
				stats.hp = 0;
				return set_state(EntityState::decaying);
			}
			return die();
		}

		stats.hp = std::max(stats.hp - atk, 0u);
		// Gazelles flee away from attackers; elephants & predators retaliate.
		if (type == EntityType::gazelle) {
			float fdx = x - aggressor.x, fdy = y - aggressor.y;
			float fl = std::sqrt(fdx * fdx + fdy * fdy);
			if (fl < 0.01f) { fdx = 1.0f; fdy = 0.0f; fl = 1.0f; }
			float fx = std::clamp(x + (fdx / fl) * 5.0f, 1.5f, (float)wv.terrain().w - 1.5f);
			float fy = std::clamp(y + (fdy / fl) * 5.0f, 1.5f, (float)wv.terrain().h - 1.5f);
			task_move(fx, fy);
			return true;
		}
		break;
	}

	// TODO do we need to recompute target_ref?

	// if we don't have a target ourselves, make this our target or if we are collecting resources and get attack by something else
	const bool hostile = wv.is_enemy(playerid, aggressor.playerid) || (aggressor.playerid == Player::gaia && is_predator(aggressor.type));
	if (hostile && is_worker(type) && wv.try_shelter(*this, aggressor))
		return true;
	if (hostile && this->stats.attack > 0 && (target_ref == invalid_ref
		|| (is_worker(type) && !is_resource(aggressor.type))
		|| (state == EntityState::attack_follow && (in_range(aggressor) || (is_boat(type) && is_boat(aggressor.type))))))
		task_attack(aggressor);

	return true;
}

void Entity::clear_orders() noexcept {
	attack_move = AttackMove();
	shelter_target = invalid_ref;
	seeking = seek_failed = false;
}

bool Entity::task_cancel(bool user) noexcept {
	if (!is_alive())
		return false;

	bool b = try_state(EntityState::alive);

	if (b)
		this->target_ref = invalid_ref;

	// disable autotask if user initiated
	if (user) {
		autotask = false;
		embark_target = invalid_ref;
		unload_pending = false;
	}
	build_path_backoff = 0;
	build_path_fails = 0;

	return b;
}

bool Entity::task_move(float x, float y) noexcept {
	if (!is_alive() || is_building() || is_resource(type))
		return false;

	// TODO start pathfinding stuff
	this->target_ref = invalid_ref;
	this->target_x = x;
	this->target_y = y;
	this->stand_ref = invalid_ref;
	this->path.clear();
	this->path_i = 0;
	this->state = EntityState::moving;
	autotask = false;
	embark_target = invalid_ref;
	shelter_target = invalid_ref;
	unload_pending = false;
	build_path_backoff = 0;
	build_path_fails = 0;
	speed_cap = 0.0f;
	has_face = false;

	return true;
}

bool Entity::task_attack(Entity &e) noexcept {
	// no we cannot attack ourself :p
	if (e.ref == ref)
		return false;

	const bool tower_atk = is_tower(type) && built && !is_resource(e.type) && e.playerid != playerid && (e.playerid != Player::gaia || is_predator(e.type)) && e.is_alive() && in_range(e);
	const bool priest_heal = type == EntityType::priest && playerid == e.playerid
		&& !aoe::is_building(e.type) && !is_resource(e.type) && e.stats.hp < e.stats.maxhp;
	const bool hunt_carcass = is_worker(type) && is_huntable(e.type) && e.state == EntityState::decaying && e.food_left > 0;
	if (!is_alive() || (is_building() && !tower_atk) || is_resource(type) || (!e.is_alive() && !hunt_carcass) || (playerid == e.playerid && !priest_heal))
		return false;
	if (tower_atk) {
		target_ref = e.ref;
		target_x = e.x;
		target_y = e.y;
		lookat(e.x, e.y);
		if (state != EntityState::attack) {
			subimage = 25;
			state = EntityState::attack;
		}
		return true;
	}
	if (is_stump(e.type))
		return false;
	if (type == EntityType::priest && !priest_heal) {
		if (e.type == EntityType::town_center || e.type == EntityType::wonder || e.type == EntityType::farm)
			return false;
		build_progress = 0.0f;
	}

	this->target_ref = e.ref;
	this->stand_ref = invalid_ref;
	this->stand_wait = 0;
	// also set target_x, target_y in case the entity cannot be found anymore
	this->target_x = e.x;
	this->target_y = e.y;
	this->path.clear();
	this->path_i = 0;
	embark_target = invalid_ref;
	shelter_target = invalid_ref;
	unload_pending = false;
	build_path_backoff = 0;
	build_path_fails = 0;
	has_face = false;

	lookat(e.x, e.y);

	// villagers will change type when interacting with (non-)resources
	if (is_worker(type)) {
		EntityType newtype = EntityType::villager;

		autotask = true;

		if (is_resource(e.type)) {
			if (is_fish(e.type) && e.type != EntityType::fish_shore)
				return false;
			switch (e.type) {
			case EntityType::gold:
				newtype = EntityType::worker_gold;
				break;
			case EntityType::stone:
				newtype = EntityType::worker_stone;
				break;
			case EntityType::berries:
				newtype = EntityType::worker_berries;
				break;
			case EntityType::fish_shore:
				newtype = EntityType::worker_fish;
				break;
			default:
				newtype = EntityType::worker_wood1;
				break;
			}
		} else if (is_fauna(e.type)) {
			newtype = EntityType::worker_hunt;
		}

		if (is_resource(e.type) || is_huntable(e.type)) {
			job_ref = e.ref;
			job_type = e.type;
			seek_failed = false;
		}

		set_type(newtype);
	} else if (type == EntityType::fishing_ship && is_fish(e.type)) {
		autotask = true;
	} else if (is_resource(e.type)) {
		// don't try to attack resources when we're not a villager or fishing ship
		return task_move(e.x, e.y);
	}

	set_state(in_range(e) && !melee_siege(e) ? EntityState::attack : EntityState::attack_follow);

	return true;
}

bool Entity::task_farm(Entity &farm) noexcept {
	if (!is_alive() || !is_worker(type) || farm.type != EntityType::farm || !farm.is_alive() || !farm.built || farm.playerid != playerid || !farm.food_left)
		return false;

	target_ref = farm.ref;
	target_x = farm.x;
	target_y = farm.y;
	path.clear();
	path_i = 0;
	embark_target = invalid_ref;
	shelter_target = invalid_ref;
	unload_pending = false;
	build_path_backoff = 0;
	build_path_fails = 0;
	job_ref = farm.ref;
	job_type = farm.type;
	seek_failed = false;
	lookat(farm.x, farm.y);
	set_type(EntityType::worker_berries);
	autotask = true;
	set_state(in_range(farm) ? EntityState::attack : EntityState::attack_follow);
	return true;
}

bool Entity::task_build(Entity &building, float x, float y) noexcept {
	if (!is_alive() || !is_worker(type) || !building.is_building() || building.playerid != playerid)
		return false;
	if (building.stats.hp >= building.stats.maxhp)
		return false;

	target_ref = building.ref;
	target_x = x;
	target_y = y;
	path.clear();
	path_i = 0;
	embark_target = invalid_ref;
	shelter_target = invalid_ref;
	unload_pending = false;
	build_path_backoff = 0;
	build_path_fails = 0;
	job_ref = building.ref;
	job_type = building.type;
	seeking = seek_failed = false;
	state = EntityState::build_follow;
	autotask = false;
	return true;
}

bool Entity::task_train_unit(EntityType type) noexcept {
	if (!is_alive() || !is_building() || is_resource(type) || !built)
		return false;
	if (research_id)
		return false;
	for (const TrainRule &rule : train_rules())
		if (rule.unit == type && rule.building == this->type)
			return true;
	return false;
}

void Entity::upgrade_to(EntityType next) {
	if (next == type)
		return;
	unsigned hp = stats.hp;
	unsigned maxhp = stats.maxhp;
	set_type(next, true);
	stats.hp = hp >= maxhp ? stats.maxhp : std::min(hp, stats.maxhp);
}

const EntityImgInfo &Entity::img_info() const {
	return entity_img_info.at((unsigned)type - (unsigned)entity_img_info[0].type);
}

std::optional<SfxId> Entity::sfxtick() noexcept {
	if (state == EntityState::build)
		return SfxId::worker_build;
	if (state != EntityState::attack)
		return std::nullopt;
	switch (type) {
	case EntityType::villager:
	case EntityType::melee1:
		return SfxId::villager_attack_random;
	case EntityType::worker_wood1:
	case EntityType::worker_wood2:
		return SfxId::worker_wood_attack;
	case EntityType::worker_gold:
	case EntityType::worker_stone:
		return SfxId::worker_miner_attack;
	case EntityType::worker_berries:
		return SfxId::worker_berries_attack;
	case EntityType::worker_fish:
	case EntityType::fishing_ship:
		return SfxId::worker_fish;
	case EntityType::worker_hunt:
		return SfxId::worker_hunt;
	case EntityType::axeman:
	case EntityType::short_swordsman:
	case EntityType::broad_swordsman:
	case EntityType::long_swordsman:
	case EntityType::legion:
	case EntityType::hoplite:
	case EntityType::phalanx:
	case EntityType::centurion:
		return SfxId::melee_attack_random;
	case EntityType::slinger:
	case EntityType::bowman:
	case EntityType::improved_bowman:
	case EntityType::composite_bowman:
	case EntityType::chariot_archer:
	case EntityType::horse_archer:
	case EntityType::heavy_horse_archer:
	case EntityType::elephant_archer:
		return SfxId::archer_attack_random;
	case EntityType::scout:
	case EntityType::chariot:
	case EntityType::scythe_chariot:
	case EntityType::camel_rider:
	case EntityType::cavalry:
	case EntityType::heavy_cavalry:
	case EntityType::cataphract:
		return SfxId::cavalry_attack_random;
	case EntityType::war_elephant:
	case EntityType::armored_elephant:
	case EntityType::wild_elephant:
		return SfxId::elephant_attack;
	case EntityType::ballista:
	case EntityType::helepolis:
	case EntityType::ballista_tower:
		return SfxId::ballista_attack;
	case EntityType::stone_thrower:
	case EntityType::catapult:
	case EntityType::heavy_catapult:
		return SfxId::catapult_attack;
	case EntityType::scout_ship:
	case EntityType::war_galley:
	case EntityType::trireme:
	case EntityType::fire_galley:
		return SfxId::ship_attack;
	case EntityType::watch_tower:
	case EntityType::sentry_tower:
	case EntityType::guard_tower:
		return SfxId::archer_attack_random;
	case EntityType::priest:
		return SfxId::priest_attack_random;
	case EntityType::lion:
		return SfxId::lion_attack;
	case EntityType::alligator:
		return SfxId::gator_attack;
	default:
		return std::nullopt;
	}
}

static void combat_radius(const Entity &e, float &rx, float &ry) noexcept {
	if (e.is_building()) {
		float r = entity_info.at((unsigned)e.type).size * 0.5f;
		rx = ry = r;
	} else {
		rx = ry = 0.2f;
	}
}

static float weapon_range(EntityType t) noexcept {
	switch (t) {
	case EntityType::slinger: return 4.0f;
	case EntityType::worker_hunt: return 3.0f;
	case EntityType::bowman: return 5.0f;
	case EntityType::improved_bowman: return 6.0f;
	case EntityType::composite_bowman: return 7.0f;
	case EntityType::chariot_archer: return 7.0f;
	case EntityType::horse_archer: return 7.0f;
	case EntityType::heavy_horse_archer: return 7.0f;
	case EntityType::elephant_archer: return 7.0f;
	case EntityType::ballista:
	case EntityType::helepolis: return 9.0f;
	case EntityType::stone_thrower:
	case EntityType::catapult:
	case EntityType::heavy_catapult: return 10.0f;
	case EntityType::priest: return 10.0f;
	case EntityType::scout_ship: return 5.0f;
	case EntityType::war_galley: return 6.0f;
	case EntityType::trireme: return 7.0f;
	case EntityType::fire_galley: return 2.0f;
	case EntityType::watch_tower:
	case EntityType::sentry_tower: return 6.0f;
	case EntityType::guard_tower:
	case EntityType::ballista_tower: return 7.0f;
	default: return 0.0f;
	}
}

static float min_weapon_range(EntityType t) noexcept {
	switch (t) {
	case EntityType::ballista:
	case EntityType::helepolis: return 1.0f;
	case EntityType::stone_thrower:
	case EntityType::catapult:
	case EntityType::heavy_catapult: return 2.0f;
	default: return 0.0f;
	}
}

bool Entity::in_range(const Entity &e) const noexcept {
	if (is_resource(e.type) || (is_worker(type) && is_huntable(e.type) && e.state == EntityState::decaying)) {
		float dx = e.x - x, dy = e.y - y;
		return dx * dx + dy * dy < 1.55f * 1.55f;
	}
	if (e.type == EntityType::farm && e.playerid == playerid && is_worker(type)) {
		float dx = e.x - x, dy = e.y - y;
		return dx * dx + dy * dy <= 0.75f * 0.75f;
	}

	// RGE_Combat_Object::inAttackRange: edge gap <= weapon range + attacker radius + 0.3.
	float arx, ary, trx, tryy;
	combat_radius(*this, arx, ary);
	combat_radius(e, trx, tryy);
	float dx = std::fabs(e.x - x) - arx - trx;
	float dy = std::fabs(e.y - y) - ary - tryy;
	if (dx < 0.f)
		dx = 0.f;
	if (dy < 0.f)
		dy = 0.f;
	float gap = std::sqrt(dx * dx + dy * dy);
	float wr = weapon_range(type);
	if (wr > 0.0f && range_bonus != 0.0f)
		wr = std::max(0.0f, wr + range_bonus);
	float mwr = min_weapon_range(type);
	float reach = std::sqrt(arx * arx + ary * ary) + wr + 0.3f;
	return gap <= reach && (mwr <= 0.0f || gap >= mwr);
}

bool Entity::in_strike_range(const Entity &e) const noexcept {
	if (is_resource(e.type) || (is_worker(type) && is_huntable(e.type) && e.state == EntityState::decaying))
		return in_range(e);
	if (e.type == EntityType::farm && e.playerid == playerid && is_worker(type))
		return in_range(e);

	// The second row of attackers around a building has to be able to hit it too.
	if (melee_siege(e))
		return footprint_gap(e, x, y) <= siege_gap_max + 0.25f;

	// Allow an attack already in progress to land if a moving target stepped just past
	// normal acquisition reach during the swing/windup animation.
	float arx, ary, trx, tryy;
	combat_radius(*this, arx, ary);
	combat_radius(e, trx, tryy);
	float dx = std::max(0.0f, std::fabs(e.x - x) - arx - trx);
	float dy = std::max(0.0f, std::fabs(e.y - y) - ary - tryy);
	float gap = std::sqrt(dx * dx + dy * dy);
	float wr = weapon_range(type);
	if (wr > 0.0f && range_bonus != 0.0f)
		wr = std::max(0.0f, wr + range_bonus);
	float bonus = (wr == 0.0f && !is_building()) ? 0.95f : 0.65f;
	float reach = std::sqrt(arx * arx + ary * ary) + wr + bonus;
	return gap <= reach;
}

static float attack_reload_ticks(EntityType t) noexcept {
	switch (t) {
	case EntityType::stone_thrower:
	case EntityType::catapult:
	case EntityType::heavy_catapult: return 100.0f; // 5.0s at 20 TPS (EMPIRES.DAT)
	case EntityType::ballista:
	case EntityType::helepolis:      return 60.0f;  // 3.0s at 20 TPS
	case EntityType::slinger:        return 30.0f;  // 1.5s at 20 TPS
	case EntityType::bowman:
	case EntityType::improved_bowman:
	case EntityType::composite_bowman:
	case EntityType::chariot_archer:
	case EntityType::horse_archer:
	case EntityType::heavy_horse_archer:
	case EntityType::elephant_archer: return 28.0f; // 1.4s at 20 TPS
	case EntityType::scout_ship:
	case EntityType::war_galley:
	case EntityType::trireme:
	case EntityType::watch_tower:
	case EntityType::sentry_tower:
	case EntityType::guard_tower:
	case EntityType::ballista_tower: return 30.0f;  // 1.5s at 20 TPS
	case EntityType::fire_galley:    return 24.0f;  // 1.2s at 20 TPS
	case EntityType::priest:         return 30.0f;
	case EntityType::worker_wood1:
	case EntityType::worker_wood2:
	case EntityType::worker_gold:
	case EntityType::worker_stone:   return 15.0f;  // matches 11-frame gather swing (~17 ticks)
	default:                         return 24.0f;  // 1.2s melee swing
	}
}

bool Entity::imgtick(unsigned n) noexcept {
	bool more = true;
	unsigned mult;

	if (attack_cd > 0.0f && n > 0)
		attack_cd = std::max(0.0f, attack_cd - (float)n);

	const std::array<unsigned, 8> faces{ 1, 2, 3, 4, 3, 2, 1, 0 };

	// note that we have 8 faces, so (2pi)/8 = pi/4. then we need (2pi)/(2*8) to correct for [-a,+a) range.
	float normface = fmodf(angle + M_PI / 8, 2 * M_PI) / (M_PI / 4);
	unsigned uface = (unsigned)normface % 8u;

	unsigned face = faces[uface];
	xflip = uface < 3;

	if (type >= entity_img_info[0].type && type <= entity_img_info.back().type) {
		const EntityImgInfo &img = img_info();

		switch (state) {
		case EntityState::alive:
			mult = img.alive;
			subimage = fmodf(subimage + n * 0.1, mult) + face * mult;
			break;
		case EntityState::dying:
			mult = img.dying;
			more = (unsigned)fmodf(subimage, mult) != img.ii_dying;
			subimage = std::min<float>(fmodf(subimage, mult) + n, mult - 1) + face * mult;
			break;
		case EntityState::decaying:
			mult = img.decaying;
			if (mult <= 1) {
				build_progress += n * 0.002f;
				more = build_progress < 1.0f;
				subimage = (float)(face * mult);
			} else {
				float cur = fmodf(subimage, (float)mult);
				more = cur < (float)mult - 0.5f;
				subimage = std::min<float>(cur + n * 0.002f, (float)(mult - 1)) + face * mult;
			}
			break;
		case EntityState::attack: {
			mult = img.attack ? img.attack : 1;
			const float reload = std::max(1.0f, attack_reload_ticks(type) * (reload_mult > 0.0f ? reload_mult : 1.0f));
			if (mult == 1) {
				if (n > 0 && attack_cd <= 0.0f) {
					attack_cd = reload;
					more = false;
				}
				subimage = (float)face;
				break;
			}
			// For slow-reloading ranged/siege units, hold resting frame 0 while cooling down
			// after the firing animation completes, then play one full windup/fire animation.
			const bool ranged = weapon_range(type) > 0.0f;
			float local = fmodf(subimage, (float)mult);
			unsigned strike_frame = ranged ? std::max(1u, mult / 2u) : std::max(1u, mult / 2u);
			if (ranged && attack_cd > 0.0f && local < 0.01f) {
				subimage = (float)(face * mult);
				break;
			}
			unsigned prev = (unsigned)local;
			float step = n * (ranged && (type == EntityType::stone_thrower || type == EntityType::catapult || type == EntityType::heavy_catapult) ? 0.35f : 0.65f);
			float next = local + step;
			bool wrapped = next >= (float)mult;
			if (wrapped)
				next = ranged && attack_cd > 0.0f ? 0.0f : fmodf(next, (float)mult);
			unsigned cur = (unsigned)next;
			bool hit_now = n > 0 && attack_cd <= 0.0f
				&& ((prev < strike_frame && (cur >= strike_frame || wrapped)) || step >= (float)mult);
			if (hit_now) {
				attack_cd = reload;
				more = false;
			}
			subimage = next + face * mult;
			break;
		}
		case EntityState::attack_follow:
			mult = img.attack_follow;
			subimage = fmodf(subimage + n * 0.5f, mult) + face * mult;
			break;
		case EntityState::moving:
			mult = img.moving;
			subimage = fmodf(subimage + n * 0.5f, mult) + face * mult;
			break;
		case EntityState::build_follow:
			mult = 15;
			subimage = fmodf(subimage + n * 0.5f, mult) + face * mult;
			break;
		case EntityState::build: {
			mult = 16;
			float prev = fmodf(subimage, (float)mult);
			float next = prev + n * 0.5f;
			if (n > 0 && ((prev < 8.0f && next >= 8.0f) || next >= (float)mult + 8.0f))
				more = false;
			subimage = fmodf(next, (float)mult) + face * mult;
			break;
		}
		}
	} else if (is_building()) {
		if (!is_alive()) {
			if (state == EntityState::decaying) {
				build_progress += n * 0.01f;
				more = build_progress < 1.0f;
			} else {
				more = false;
			}
		} else if (is_tower(type) && state == EntityState::attack) {
			// Fire once per 30 ticks (~1.5s at 20 TPS), scaled by reload_mult.
			const float reload = std::max(1.0f, 30.0f * (reload_mult > 0.0f ? reload_mult : 1.0f));
			float next = fmodf(subimage, reload) + (float)n;
			bool fired = n > 0 && next >= reload;
			subimage = fired ? fmodf(next, reload) : next;
			if (fired)
				attack_cd = reload;
			more = !fired;
		} else {
			mult = 20;
			more = true;
			float hper = (float)stats.hp / stats.maxhp;
			if (hper <= 0.75f)
				subimage = fmodf(subimage + n, mult);
		}
	}

#if 0
	switch (type) {
	case EntityType::bird1: {
		// TODO birds have more angles
		// TODO still buggy
		const std::array<unsigned, 16> faces{ 1, 2, 3, 4, 5, 6, 5, 4, 3, 2, 1, 0 };
		const std::array<bool, 16> xflips{ true, true, true, true, true, true, true, false, false, false, false, false, false, false, false, false };

		// note that we have 16 faces, so (2pi)/16 = pi/8. then we need (2pi)/(2*16) to correct for [-a,+a) range.
		float normface = fmodf(angle + M_PI / 16, 2 * M_PI) / (M_PI / 8);
		unsigned uface = (unsigned)normface % 16u;

		unsigned face = faces[uface];
		xflip = xflips[uface];

		mult = 12;
		subimage = (subimage + n) % mult + face * mult;
		break;
	}
	}
#endif

	return more;
}

}
