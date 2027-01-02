#include "../game.hpp"
#include "../server.hpp"
#include "game/game_settings.hpp"
#include "pathing.hpp"
#include "production.hpp"

#include <algorithm>
#include <cmath>
#include <vector>
#include <minmax.hpp>

namespace aoe {

int64_t PlayerAchievements::recompute() noexcept {
	// https://ageofempires.fandom.com/wiki/Score
	score = 0;

	military_score = (uint32_t)(std::max<int64_t>(0, ((int64_t)kills * 2 - (int64_t)losses) / 2 + (int64_t)razings * 2 + (int64_t)military_size));

	// NOTE economy score might be negative when tribute is negative
	economy_score = (int32_t)((gold / 100) + ((food + wood + stone) / 200) + (tribute / 60) + (int64_t)villager_count * 2);

	religion_score = conversions * 5 + temples * 3 + ruins * 10 + artifacts * 10;

	technology_score = technologies * 3
		+ (age > 1 ? (uint32_t)(age - 1) * 15u : 0u)
		+ (bronze_first ? 25u : 0u)
		+ (iron_first ? 50u : 0u)
		+ (most_technologies ? 25u : 0u);

	// summarize each category
	score += military_score;
	score += economy_score;
	score += religion_score;
	score += technology_score;
	score += 100 * wonders;

	if (alive)
		score += 100;

	return score;
}

Player::Player(const PlayerSetting &ps, size_t explored_max)
	: init(ps), res(ps.res), achievements(), entities(), explored_max(explored_max), alive(true)
	, type(ps.type), ai()
{
	ai.tick_wait = ps.type == PlayerType::cpu ? (ps.color % 4u) * 30u : 0u;
	achievements.alive = alive;
	auto_shelter = ps.type == PlayerType::human; // computer players don't know how to get them out again
}

PlayerView Player::view() const noexcept {
	PlayerView v(init);

	v.res = res;
	v.score = achievements.score;
	v.age = age;
	v.pop = pop;
	v.pop_cap = pop_cap;
	for (unsigned i = 0; i < 4; ++i)
		v.techs[i] = techs[i];
	v.steroids = steroids;
	v.explored = explored;
	v.no_fog = no_fog;
	v.smart_seek = smart_seek;
	v.auto_shelter = auto_shelter;

	return v;
}

PlayerAchievements Player::get_score() noexcept {
	achievements.alive = alive;
	achievements.age = (unsigned char)age;
	achievements.recompute();
	return achievements;
}

void Player::new_entity(Entity &e) {
	entities.emplace(e.ref);
}

void Player::lost_entity(IdPoolRef ref, bool cnt) {
	if (!entities.erase(ref))
		return;

	if (cnt)
		++achievements.losses;
}

void Player::killed_unit() {
	++achievements.kills;
}

void Player::killed_building() {
	++achievements.razings;
}

void Player::tick_autotask(WorldView &wv) {
	for (IdPoolRef ref : entities) {
		Entity *e = wv.try_get(ref);

		if (!e || !e->autotask)
			continue;

		if ((is_worker(e->type) && e->type != EntityType::villager) || e->type == EntityType::fishing_ship) {
			if (e->state == EntityState::build || e->state == EntityState::build_follow)
				continue;
			Entity *cur = e->target_ref == invalid_ref ? nullptr : wv.try_get(e->target_ref);
			bool working = cur && (cur->is_alive() || cur->is_harvestable_carcass()) && !is_stump(cur->type)
				&& (e->state == EntityState::attack || e->state == EntityState::attack_follow);
			if (working) {
				if (e->seeking && e->state == EntityState::attack) {
					e->seeking = false; // arrived
					wv.mark_dirty(e->ref);
				}
				continue;
			}
			if (!smart_seek)
				continue;

			const bool farmer = is_worker(e->type) && e->job_type == EntityType::farm;
			if (farmer && type != PlayerType::human)
				continue; // ai_gather takes care of these
			if (farmer) {
				if (Entity *farm = wv.nearest_farm(*e, smart_seek_radius); farm && e->task_farm(*farm)) {
					e->seeking = true;
					wv.mark_dirty(e->ref);
				} else if (!e->seek_failed) {
					e->task_cancel();
					e->seeking = false;
					e->seek_failed = true;
					wv.mark_dirty(e->ref);
				}
				continue;
			}

			EntityType tt = EntityType::desert_tree1;
			float max_d = smart_seek_radius;
			if (e->type == EntityType::fishing_ship) {
				tt = EntityType::fish_shore;
				max_d = 28.f;
			} else {
				switch (e->type) {
				case EntityType::worker_gold: tt = EntityType::gold; break;
				case EntityType::worker_stone: tt = EntityType::stone; break;
				case EntityType::worker_berries: tt = EntityType::berries; break;
				case EntityType::worker_fish: tt = EntityType::fish_shore; break;
				case EntityType::worker_hunt: tt = EntityType::gazelle; break;
				default: break;
				}
			}

			// Pass e->ref so the gatherer never collides with its own body, and immediately reserve
			// the chosen stand (sx, sy) so sibling gatherers retargeting on the same tick spread cleanly.
			float sx = 0.0f, sy = 0.0f;
			Entity *next_target = wv.nearest_gather(e->x, e->y, tt, e->type, max_d, e->ref, invalid_ref, &sx, &sy);
			if (next_target) {
				if (wv.assign_gatherer(*e, *next_target, sx, sy)) {
					e->seeking = true;
					e->seek_failed = false;
				}
			} else if (e->state != EntityState::alive || !e->seek_failed) {
				// keep looking, something may become available, but tell the player about it once
				e->task_cancel();
				e->seeking = false;
				e->seek_failed = true;
				wv.mark_dirty(e->ref);
			}
		}
	}
}

namespace {

// Human-fair AI profiles for all 5 difficulties.
// Even on Hardest, command budgets are strictly bounded and squad orders count as
// a single group command (like a human control group + right-click).
struct AiProfile {
	unsigned tick_interval;    // world ticks between AI cycles (30 ticks/s)
	unsigned cmd_budget;       // max commands per AI cycle (strictly bounded)
	unsigned gather_cap;       // max idle workers tasked per cycle
	unsigned reaction_ticks;   // delay before reacting to a base raid
	unsigned max_age;          // highest age AI advances to (1..4)
	unsigned vil_age1;         // Stone Age villager target
	unsigned vil_age2;         // Tool Age villager target
	unsigned vil_age3;         // Bronze/Iron Age villager target
	unsigned max_farms;        // max farms maintained
	unsigned max_towers;       // max defensive towers
	unsigned wave_min;         // minimum military units to launch attack wave
	unsigned wave_max;         // army cap before forcing attack wave
	unsigned max_prod_blds;    // max duplicates of primary military building
	float    counter_weight;   // 0.0..1.0 weight on counter-unit scoring
	bool     use_upgrades;     // research eco/military/unit upgrades
	bool     use_retreat;      // retreat losing engagements
	bool     use_siege;        // train siege for towers/buildings
};

static const AiProfile kAiProfiles[5] = {
	//             tick cmd gath react age v1  v2  v3 farms twr wMin wMax prod ctr   upg    retr   siege
	/* 0 Easiest */ {420,  2,  1,  180,  2,  6,  9, 10,  2,   0,   5,   8,  1,  0.00f, false, false, false},
	/* 1 Easy    */ {270,  3,  2,  120,  3,  8, 12, 16,  4,   1,   6,  12,  1,  0.25f, true,  false, false},
	/* 2 Moderate*/ {150,  5,  3,   75,  4, 10, 16, 22,  6,   3,   8,  18,  1,  0.55f, true,  true,  true },
	/* 3 Hard    */ { 90,  7,  4,   45,  4, 12, 20, 28,  9,   5,  10,  24,  2,  0.80f, true,  true,  true },
	/* 4 Hardest */ { 60,  9,  5,   30,  4, 12, 24, 34, 12,   7,  12,  32,  2,  1.00f, true,  true,  true },
};

const AiProfile &ai_profile(unsigned difficulty) {
	return kAiProfiles[difficulty < 5 ? difficulty : 1];
}

bool is_ai_military(EntityType t) noexcept {
	return !is_building(t) && !is_resource(t) && !is_worker(t)
		&& t != EntityType::bird1 && t != EntityType::fishing_ship
		&& t != EntityType::trade_ship && t != EntityType::transport_ship
		&& !is_boat(t);
}

bool is_ai_prod_building(EntityType t) noexcept {
	return t == EntityType::barracks || t == EntityType::archery_range
		|| t == EntityType::stable || t == EntityType::academy
		|| t == EntityType::siege_workshop || t == EntityType::temple
		|| t == EntityType::dock;
}

float unit_tier_power(EntityType u) noexcept {
	switch (u) {
	case EntityType::melee1: return 10.f;
	case EntityType::axeman: return 16.f;
	case EntityType::slinger: return 18.f;
	case EntityType::short_swordsman: return 24.f;
	case EntityType::broad_swordsman: return 32.f;
	case EntityType::long_swordsman: return 40.f;
	case EntityType::legion: return 55.f;
	case EntityType::bowman: return 15.f;
	case EntityType::improved_bowman: return 24.f;
	case EntityType::composite_bowman: return 34.f;
	case EntityType::chariot_archer: return 32.f;
	case EntityType::horse_archer: return 42.f;
	case EntityType::heavy_horse_archer: return 52.f;
	case EntityType::elephant_archer: return 48.f;
	case EntityType::scout: return 14.f;
	case EntityType::chariot: return 28.f;
	case EntityType::scythe_chariot: return 46.f;
	case EntityType::camel_rider: return 34.f;
	case EntityType::cavalry: return 34.f;
	case EntityType::heavy_cavalry: return 44.f;
	case EntityType::cataphract: return 56.f;
	case EntityType::war_elephant: return 50.f;
	case EntityType::armored_elephant: return 62.f;
	case EntityType::hoplite: return 34.f;
	case EntityType::phalanx: return 44.f;
	case EntityType::centurion: return 58.f;
	case EntityType::stone_thrower: return 28.f;
	case EntityType::catapult: return 40.f;
	case EntityType::heavy_catapult: return 56.f;
	case EntityType::ballista: return 38.f;
	case EntityType::helepolis: return 52.f;
	case EntityType::priest: return 22.f;
	case EntityType::scout_ship: return 20.f;
	case EntityType::war_galley: return 32.f;
	case EntityType::trireme: return 46.f;
	default: return 10.f;
	}
}

float civ_affinity_score(unsigned civ, EntityType u) noexcept {
	switch (civ) {
	case 0: // Egyptian
		if (u == EntityType::chariot || u == EntityType::chariot_archer || u == EntityType::scythe_chariot) return 35.f;
		if (u == EntityType::priest) return 28.f;
		break;
	case 1: // Greek
		if (u == EntityType::hoplite || u == EntityType::phalanx || u == EntityType::centurion) return 38.f;
		break;
	case 2: // Babylonian
		if (u == EntityType::chariot_archer || u == EntityType::priest) return 30.f;
		if (u == EntityType::short_swordsman || u == EntityType::broad_swordsman || u == EntityType::long_swordsman) return 22.f;
		break;
	case 3: // Assyrian
		if (u == EntityType::bowman || u == EntityType::improved_bowman || u == EntityType::composite_bowman) return 34.f;
		if (u == EntityType::chariot_archer || u == EntityType::horse_archer || u == EntityType::heavy_horse_archer) return 36.f;
		break;
	case 4: // Minoan
		if (u == EntityType::composite_bowman || u == EntityType::improved_bowman) return 38.f;
		if (u == EntityType::phalanx || u == EntityType::centurion) return 28.f;
		break;
	case 5: // Hittite
		if (u == EntityType::stone_thrower || u == EntityType::catapult || u == EntityType::heavy_catapult) return 36.f;
		if (u == EntityType::bowman || u == EntityType::improved_bowman || u == EntityType::horse_archer || u == EntityType::heavy_horse_archer) return 30.f;
		break;
	case 6: // Phoenician
		if (u == EntityType::war_elephant || u == EntityType::armored_elephant || u == EntityType::elephant_archer) return 38.f;
		break;
	case 7: // Sumerian
		if (u == EntityType::stone_thrower || u == EntityType::catapult || u == EntityType::heavy_catapult) return 36.f;
		if (u == EntityType::chariot || u == EntityType::scythe_chariot) return 28.f;
		break;
	case 8: // Persian
		if (u == EntityType::war_elephant || u == EntityType::armored_elephant) return 38.f;
		if (u == EntityType::cavalry || u == EntityType::heavy_cavalry || u == EntityType::cataphract || u == EntityType::horse_archer) return 28.f;
		break;
	case 9: // Shang
		if (u == EntityType::cavalry || u == EntityType::heavy_cavalry || u == EntityType::cataphract || u == EntityType::chariot) return 30.f;
		break;
	case 10: // Yamato
		if (u == EntityType::scout || u == EntityType::cavalry || u == EntityType::heavy_cavalry || u == EntityType::cataphract || u == EntityType::horse_archer || u == EntityType::heavy_horse_archer) return 38.f;
		break;
	case 11: // Choson
		if (u == EntityType::long_swordsman || u == EntityType::legion || u == EntityType::broad_swordsman) return 38.f;
		if (u == EntityType::priest) return 30.f;
		break;
	case 12: // Roman
		if (u == EntityType::short_swordsman || u == EntityType::broad_swordsman || u == EntityType::long_swordsman || u == EntityType::legion) return 36.f;
		if (u == EntityType::centurion || u == EntityType::ballista || u == EntityType::helepolis) return 26.f;
		break;
	case 13: // Carthaginian
		if (u == EntityType::war_elephant || u == EntityType::armored_elephant || u == EntityType::hoplite || u == EntityType::phalanx || u == EntityType::centurion) return 36.f;
		break;
	case 14: // Palmyran
		if (u == EntityType::camel_rider || u == EntityType::chariot_archer || u == EntityType::horse_archer || u == EntityType::heavy_horse_archer) return 36.f;
		break;
	case 15: // Macedonian
		if (u == EntityType::hoplite || u == EntityType::phalanx || u == EntityType::centurion) return 34.f;
		if (u == EntityType::stone_thrower || u == EntityType::catapult || u == EntityType::ballista || u == EntityType::helepolis) return 34.f;
		break;
	default:
		break;
	}
	return 0.f;
}

float counter_unit_score(EntityType u, const AiEnemyComp &e) noexcept {
	float s = 0.f;
	if (e.archers > 0) {
		if (u == EntityType::slinger || u == EntityType::chariot || u == EntityType::scythe_chariot
			|| u == EntityType::cavalry || u == EntityType::heavy_cavalry || u == EntityType::cataphract
			|| u == EntityType::stone_thrower || u == EntityType::catapult || u == EntityType::heavy_catapult)
			s += 28.f;
	}
	if (e.cavalry > 0) {
		if (u == EntityType::camel_rider || u == EntityType::hoplite || u == EntityType::phalanx
			|| u == EntityType::centurion || u == EntityType::priest)
			s += 30.f;
	}
	if (e.elephants > 0) {
		if (u == EntityType::priest || u == EntityType::ballista || u == EntityType::helepolis
			|| u == EntityType::centurion || u == EntityType::heavy_horse_archer)
			s += 34.f;
	}
	if (e.infantry > 0) {
		if (u == EntityType::bowman || u == EntityType::improved_bowman || u == EntityType::composite_bowman
			|| u == EntityType::chariot_archer || u == EntityType::horse_archer || u == EntityType::heavy_horse_archer
			|| u == EntityType::stone_thrower || u == EntityType::catapult || u == EntityType::ballista)
			s += 24.f;
	}
	return s;
}

unsigned tech_priority(unsigned id) noexcept {
	// Unit line upgrades first
	switch (id) {
	case 63: case 64: case 65: case 66: case 77:
	case 56: case 57: case 38:
	case 71: case 78: case 73: case 79:
	case 54: case 36: case 27: case 125: case 126:
		return 100;
	// Core economy
	case 28: case 107: case 32: case 110: case 81: case 31: case 80: case 108: case 109:
		return 80;
	// Combat & defense upgrades
	case 46: case 51: case 52: case 37: case 34: case 35: case 112: case 113: case 121:
	case 40: case 41: case 42: case 43: case 44: case 45: case 47: case 48: case 49: case 50: case 117: case 122:
		return 60;
	case 16: case 12: case 15: case 2:
		return 50;
	default:
		return 20;
	}
}

EntityType civ_primary_mil_building(unsigned civ) noexcept {
	switch (civ) {
	case 1: case 13: case 15: return EntityType::academy;
	case 5: case 7:           return EntityType::siege_workshop;
	case 3: case 4:           return EntityType::archery_range;
	case 6: case 8: case 9: case 10: case 14: return EntityType::stable;
	default:                  return EntityType::barracks;
	}
}

} // namespace

void Player::ai_gather(WorldView &wv, unsigned n, EntityType type, unsigned &budget) {
	for (IdPoolRef ref : ai.workers) {
		if (!n || !budget)
			return;

		Entity *ep = wv.try_get(ref);
		if (!ep || !ep->is_alive())
			continue;
		Entity &e = *ep;
		if (e.state == EntityState::build || e.state == EntityState::build_follow)
			continue;
		if (e.is_attacking()) {
			Entity *target = wv.try_get(e.target_ref);
			if (target && (*target == type || (type == EntityType::berries && target->type == EntityType::farm)))
				--n;
			continue;
		}

		// Food gatherers prefer unoccupied friendly farms before berries.
		if (type == EntityType::berries && ai.has_home) {
			Entity *best_farm = nullptr;
			float best_d2 = 18.f * 18.f;
			for (IdPoolRef fref : entities) {
				Entity *fe = wv.try_get(fref);
				if (!fe || !fe->is_alive() || fe->type != EntityType::farm || !fe->built || !fe->food_left)
					continue;
				bool busy = false;
				for (IdPoolRef wr : ai.workers) {
					Entity *w = wv.try_get(wr);
					if (w && w->ref != e.ref && w->target_ref == fe->ref && (w->state == EntityState::attack || w->state == EntityState::attack_follow)) {
						busy = true;
						break;
					}
				}
				if (busy) continue;
				float dx = fe->x - e.x, dy = fe->y - e.y;
				float d2 = dx * dx + dy * dy;
				if (d2 < best_d2) { best_d2 = d2; best_farm = fe; }
			}
			if (best_farm && e.task_farm(*best_farm)) {
				--n;
				--budget;
				continue;
			}
		}

		if (e.state == EntityState::moving)
			continue;

		// Fog-fair gathering: only target resources visible to the AI's own units/buildings.
		static constexpr float kAiSightRadius = 12.f;
		Entity *target = wv.nearest_spotted_gather(e.x, e.y, type, e.type, entities, kAiSightRadius);
		if (target && e.task_attack(*target)) {
			--n;
			--budget;
			continue;
		}

		// No matching resource in sight: guess a direction and walk out to search for it.
		static constexpr float kSearchDirs[8][2] = {
			{ 1.f,  0.f}, { 0.707f,  0.707f}, { 0.f,  1.f}, {-0.707f,  0.707f},
			{-1.f,  0.f}, {-0.707f, -0.707f}, { 0.f, -1.f}, { 0.707f, -0.707f},
		};
		const int mw = (int)wv.map_w(), mh = (int)wv.map_h();
		const float dist = 10.f + 6.f * (float)((ai.gather_search_idx / 8u) % 4u);
		const float ox = ai.has_home ? ai.home_x : e.x;
		const float oy = ai.has_home ? ai.home_y : e.y;
		for (unsigned attempt = 0; attempt < 8; ++attempt) {
			unsigned idx = (ai.gather_search_idx + attempt) & 7u;
			int tx = std::clamp((int)(ox + kSearchDirs[idx][0] * dist), 2, std::max(2, mw - 3));
			int ty = std::clamp((int)(oy + kSearchDirs[idx][1] * dist), 2, std::max(2, mh - 3));
			TileType tt = Terrain::tile_type(wv.tile_at((unsigned)tx, (unsigned)ty));
			if (is_water(tt) || tt == TileType::water_desert)
				continue;
			wv.order(EntityTask(e.ref, (uint32_t)tx, (uint32_t)ty));
			ai.gather_search_idx = (ai.gather_search_idx + attempt + 1u) % 32u;
			--n;
			--budget;
			break;
		}
	}
}

void Player::ai_perceive(WorldView &wv, unsigned pid) {
	ai.workers.clear();
	ai.military.clear();
	ai.prod_buildings.clear();

	for (IdPoolRef ref : entities) {
		Entity *e = wv.try_get(ref);
		if (!e || !e->is_alive())
			continue;
		if (e->type == EntityType::town_center && e->built) {
			ai.home_x = e->x;
			ai.home_y = e->y;
			ai.has_home = true;
		} else if (is_worker(e->type)) {
			ai.workers.emplace_back(ref);
		} else if (is_ai_military(e->type)) {
			ai.military.emplace_back(ref);
		} else if (is_ai_prod_building(e->type) && e->built) {
			ai.prod_buildings.emplace_back(ref);
		}
	}
	if (!ai.has_home && !entities.empty()) {
		if (Entity *any = wv.try_get(*entities.begin())) {
			ai.home_x = any->x;
			ai.home_y = any->y;
			ai.has_home = true;
		}
	}

	// Wonders are globally revealed to all players once started (AoE1 tact_wnd.cpp):
	// immediately treat any enemy Wonder as the top strategic target!
	Entity *ew = wv.enemy_wonder(pid);
	ai.has_enemy_wonder = (ew != nullptr);
	if (ew) {
		ai.has_known_enemy = true;
		ai.enemy_x = ew->x;
		ai.enemy_y = ew->y;
		ai.enemy_pid = ew->playerid;
		ai.enemy_seen_tick = wv.ticks();
	}

	// Fog-fair enemy discovery: only update intel from enemies within friendly LOS (~12 tiles).
	if (Entity *spotted = wv.nearest_spotted_enemy(pid, entities, 12.f, ai.observed_enemy)) {
		if (!ew && (is_building(spotted->type) || !ai.has_known_enemy)) {
			ai.has_known_enemy = true;
			ai.enemy_x = spotted->x;
			ai.enemy_y = spotted->y;
			ai.enemy_pid = spotted->playerid;
			ai.enemy_seen_tick = wv.ticks();
		}
	}

	if (age <= 1)      ai.phase = AiPhase::opening;
	else if (age == 2) ai.phase = AiPhase::feudal_expand;
	else if (age == 3) ai.phase = AiPhase::midgame_war;
	else               ai.phase = AiPhase::lategame_conquest;
}

void Player::ai_tactics(WorldView &wv, unsigned pid, unsigned &budget) {
	if (!budget || !ai.has_home)
		return;
	const AiProfile &cfg = ai_profile(wv.difficulty());
	const uint64_t now = wv.ticks();
	Entity *enemy_wonder = wv.enemy_wonder(pid);

	// Compute staging rally point ~7 tiles from home toward known enemy (or map center).
	float aim_x = ai.has_known_enemy ? ai.enemy_x : (wv.map_w() * 0.5f);
	float aim_y = ai.has_known_enemy ? ai.enemy_y : (wv.map_h() * 0.5f);
	float rdx = aim_x - ai.home_x, rdy = aim_y - ai.home_y;
	float rlen = std::sqrt(rdx * rdx + rdy * rdy);
	if (rlen < 0.1f) { rdx = 1.f; rdy = 0.f; rlen = 1.f; }
	float rally_x = std::clamp(ai.home_x + (rdx / rlen) * 7.f, 2.f, (float)wv.map_w() - 3.f);
	float rally_y = std::clamp(ai.home_y + (rdy / rlen) * 7.f, 2.f, (float)wv.map_h() - 3.f);

	// Base threat detection with human-fair reaction delay.
	float tx = ai.home_x, ty = ai.home_y;
	unsigned threats = wv.count_enemies_near(pid, ai.home_x, ai.home_y, 16.f, tx, ty, false);
	if (threats > 0) {
		ai.threat_x = tx;
		ai.threat_y = ty;
		if (!ai.threat_detected_tick)
			ai.threat_detected_tick = now;
		if (now - ai.threat_detected_tick >= cfg.reaction_ticks)
			ai.squad_state = SquadState::defending;
	} else {
		ai.threat_detected_tick = 0;
		if (ai.squad_state == SquadState::defending)
			ai.squad_state = SquadState::staging;
	}

	auto squad_centroid = [&](float &cx, float &cy) -> unsigned {
		float sx = 0.f, sy = 0.f;
		unsigned n = 0;
		for (IdPoolRef ref : ai.military) {
			if (Entity *u = wv.try_get(ref)) {
				sx += u->x;
				sy += u->y;
				++n;
			}
		}
		if (n) { cx = sx / (float)n; cy = sy / (float)n; }
		else   { cx = ai.home_x; cy = ai.home_y; }
		return n;
	};

	if (ai.squad_state == SquadState::defending) {
		Entity *target = wv.nearest_enemy(pid, ai.threat_x, ai.threat_y, 16.f, true, false);
		if (!target)
			target = wv.nearest_enemy(pid, ai.threat_x, ai.threat_y, 16.f, false, false);
		if (!target) {
			ai.squad_state = SquadState::staging;
			return;
		}
		const bool has_monotheism = tech_known(techs, 19);
		// One group command dispatches defending military (or up to 3 nearby workers if military empty).
		bool issued = false;
		if (!ai.military.empty()) {
			for (IdPoolRef ref : ai.military) {
				if (Entity *u = wv.try_get(ref)) {
					if (u->state == EntityState::alive || u->state == EntityState::moving) {
						Entity *ut = target;
						if (u->type == EntityType::priest && is_building(target->type)
							&& (!has_monotheism || target->type == EntityType::town_center || target->type == EntityType::wonder)) {
							ut = wv.nearest_enemy(pid, u->x, u->y, 12.f, true, false);
							if (!ut)
								continue;
						}
						wv.order(EntityTask(EntityTaskType::infer, u->ref, ut->ref));
						issued = true;
					}
				}
			}
		} else {
			unsigned sent = 0;
			for (IdPoolRef wr : ai.workers) {
				if (sent >= 3) break;
				if (Entity *w = wv.try_get(wr)) {
					float dx = w->x - ai.home_x, dy = w->y - ai.home_y;
					if (dx * dx + dy * dy <= 10.f * 10.f) {
						wv.order(EntityTask(EntityTaskType::infer, w->ref, target->ref));
						issued = true;
						++sent;
					}
				}
			}
		}
		if (issued)
			--budget;
		return;
	}

	if (ai.squad_state == SquadState::retreating) {
		float cx = ai.home_x, cy = ai.home_y;
		squad_centroid(cx, cy);
		float d2 = (cx - rally_x) * (cx - rally_x) + (cy - rally_y) * (cy - rally_y);
		if (d2 <= 10.f * 10.f || now - ai.last_wave_end_tick >= 450) {
			ai.squad_state = SquadState::staging;
		}
		return;
	}

	if (ai.squad_state == SquadState::staging) {
		// Launch attack wave when we have spotted an enemy (or an enemy Wonder!) and built enough army.
		const unsigned min_wave = enemy_wonder ? std::max(3u, cfg.wave_min / 2u) : cfg.wave_min;
		const uint64_t wave_cd  = enemy_wonder ? 240u : 900u;
		if ((enemy_wonder || ai.phase != AiPhase::opening) && ai.has_known_enemy
			&& ai.military.size() >= min_wave
			&& (ai.military.size() >= cfg.wave_max || now - ai.last_wave_end_tick >= wave_cd)) {
			ai.squad_state = SquadState::attacking;
			ai.wave_launch_size = (unsigned)ai.military.size();
			ai.wave_launch_tick = now;
		} else if (!ai.military.empty()) {
			// Single group move to pull newly spawned idle units to the rally point.
			bool issued = false;
			for (IdPoolRef ref : ai.military) {
				if (Entity *u = wv.try_get(ref)) {
					if (u->state != EntityState::alive)
						continue;
					float dx = u->x - rally_x, dy = u->y - rally_y;
					if (dx * dx + dy * dy > 5.f * 5.f) {
						wv.order(EntityTask(u->ref, (uint32_t)rally_x, (uint32_t)rally_y));
						issued = true;
					}
				}
			}
			if (issued)
				--budget;
			return;
		}
	}

	if (ai.squad_state == SquadState::attacking) {
		float cx = ai.home_x, cy = ai.home_y;
		unsigned alive_mil = squad_centroid(cx, cy);
		if (!alive_mil) {
			ai.squad_state = SquadState::staging;
			ai.last_wave_end_tick = now;
			return;
		}

		// Check retreat if losing badly (Moderate+).
		if (cfg.use_retreat && alive_mil < std::max(2u, ai.wave_launch_size * 40u / 100u)) {
			float ecx = cx, ecy = cy;
			unsigned local_enemies = wv.count_enemies_near(pid, cx, cy, 12.f, ecx, ecy, true);
			if (local_enemies > alive_mil * 2u) {
				for (IdPoolRef ref : ai.military) {
					if (Entity *u = wv.try_get(ref))
						wv.order(EntityTask(u->ref, (uint32_t)rally_x, (uint32_t)rally_y));
				}
				ai.squad_state = SquadState::retreating;
				ai.last_wave_end_tick = now;
				--budget;
				return;
			}
		}

		// Target selection: if an enemy Wonder exists, fight off immediate blockers (<= 8 tiles) else charge the Wonder!
		Entity *target = nullptr;
		if (enemy_wonder) {
			target = wv.nearest_enemy(pid, cx, cy, 8.f, true, false);
			if (!target)
				target = enemy_wonder;
		} else {
			target = wv.nearest_enemy(pid, cx, cy, 11.f, true, false);
			if (!target)
				target = wv.nearest_enemy(pid, cx, cy, 15.f, false, true);
			if (!target && ai.has_known_enemy)
				target = wv.nearest_enemy(pid, ai.enemy_x, ai.enemy_y, 18.f, false, false);
		}

		if (!target) {
			// Known enemy pocket cleared; resume scouting for remaining enemies.
			ai.has_known_enemy = false;
			ai.squad_state = SquadState::staging;
			ai.last_wave_end_tick = now;
			return;
		}

		const bool has_monotheism = tech_known(techs, 19);
		bool issued = false;
		for (IdPoolRef ref : ai.military) {
			if (Entity *u = wv.try_get(ref)) {
				if (u->state == EntityState::alive || u->state == EntityState::moving) {
					if (u->type == EntityType::priest && is_building(target->type)
						&& (!has_monotheism || target->type == EntityType::town_center || target->type == EntityType::wonder)) {
						Entity *ut = wv.nearest_enemy(pid, u->x, u->y, 12.f, true, false);
						if (ut) {
							wv.order(EntityTask(EntityTaskType::infer, u->ref, ut->ref));
							issued = true;
						} else {
							float pdx = u->x - cx, pdy = u->y - cy;
							if (pdx * pdx + pdy * pdy > 4.f * 4.f) {
								wv.order(EntityTask(u->ref, (uint32_t)cx, (uint32_t)cy));
								issued = true;
							}
						}
						continue;
					}
					wv.order(EntityTask(EntityTaskType::infer, u->ref, target->ref));
					issued = true;
				}
			}
		}
		if (issued)
			--budget;
	}
}

void Player::ai_scout(WorldView &wv, unsigned /*pid*/, unsigned &budget) {
	if (ai.has_known_enemy) {
		if (ai.scout_ref != invalid_ref)
			ai.scout_ref = invalid_ref;
		return;
	}
	if (!budget || ai.phase == AiPhase::opening)
		return;

	Entity *scout = ai.scout_ref != invalid_ref ? wv.try_get(ai.scout_ref) : nullptr;
	if (!scout || !scout->is_alive()) {
		ai.scout_ref = invalid_ref;
		// Prefer a dedicated Scout unit, else any cavalry, else a spare idle villager (Tool+ only).
		for (IdPoolRef ref : ai.military) {
			Entity *u = wv.try_get(ref);
			if (u && u->is_alive() && u->type == EntityType::scout) { scout = u; break; }
		}
		if (!scout) {
			for (IdPoolRef ref : ai.military) {
				Entity *u = wv.try_get(ref);
				if (u && u->is_alive() && (u->type == EntityType::cavalry || u->type == EntityType::chariot)) { scout = u; break; }
			}
		}
		if (!scout && ai.workers.size() >= 6) {
			for (IdPoolRef ref : ai.workers) {
				Entity *w = wv.try_get(ref);
				if (w && w->is_alive() && w->state == EntityState::alive) { scout = w; break; }
			}
		}
		if (!scout)
			return;
		ai.scout_ref = scout->ref;
	}

	// Ellipsoid waypoints matching World::create_entities() TC placement ring + map center.
	const float mw = (float)wv.map_w(), mh = (float)wv.map_h();
	const float cx = mw * 0.5f, cy = mh * 0.5f;
	const float rx = mw * 0.35f, ry = mh * 0.35f;
	const unsigned idx = ai.scout_wp_idx % 9u;
	float wx = cx, wy = cy;
	if (idx < 8u) {
		float ang = (float)idx * (2.f * (float)M_PI / 8.f);
		wx = std::clamp(cx + rx * std::cos(ang), 4.f, mw - 5.f);
		wy = std::clamp(cy + ry * std::sin(ang), 4.f, mh - 5.f);
	}

	float dx = scout->x - wx, dy = scout->y - wy;
	if (scout->state == EntityState::alive || dx * dx + dy * dy <= 5.f * 5.f) {
		ai.scout_wp_idx = (ai.scout_wp_idx + 1u) % 9u;
		unsigned next = ai.scout_wp_idx;
		if (next < 8u) {
			float ang = (float)next * (2.f * (float)M_PI / 8.f);
			wx = std::clamp(cx + rx * std::cos(ang), 4.f, mw - 5.f);
			wy = std::clamp(cy + ry * std::sin(ang), 4.f, mh - 5.f);
		} else {
			wx = cx;
			wy = cy;
		}
		wv.order(EntityTask(scout->ref, (uint32_t)wx, (uint32_t)wy));
		--budget;
	}
}

void Player::ai_economy(WorldView &wv, unsigned pid, unsigned &budget) {
	if (!budget || ai.workers.empty())
		return;
	const AiProfile &cfg = ai_profile(wv.difficulty());

	// 1. Finish any unattended building foundation first.
	Entity *free_w = nullptr;
	for (IdPoolRef wr : ai.workers) {
		Entity *w = wv.try_get(wr);
		if (w && w->is_alive() && w->ref != ai.scout_ref && w->state == EntityState::alive) {
			free_w = w;
			break;
		}
	}
	if (!free_w) {
		for (IdPoolRef wr : ai.workers) {
			Entity *w = wv.try_get(wr);
			if (w && w->is_alive() && w->ref != ai.scout_ref && w->state != EntityState::build && w->state != EntityState::build_follow && w->state != EntityState::moving) {
				free_w = w;
				break;
			}
		}
	}
	if (free_w) {
		for (IdPoolRef ref : entities) {
			Entity *site = wv.try_get(ref);
			if (!site || !site->is_alive() || !site->is_building() || site->built)
				continue;
			bool attended = false;
			for (IdPoolRef wr : ai.workers) {
				Entity *w = wv.try_get(wr);
				if (w && (w->state == EntityState::build || w->state == EntityState::build_follow) && w->target_ref == site->ref)
					attended = true;
			}
			if (attended)
				continue;
			float sx = site->x, sy = site->y;
			int span = std::max(1, (int)entity_info.at((unsigned)site->type).size);
			if (reachable_stand(wv, free_w->type, free_w->x, free_w->y, (int)site->x, (int)site->y, span, sx, sy, free_w->ref)
				&& free_w->task_build(*site, sx, sy)) {
				--budget;
				if (!budget)
					return;
				break;
			}
		}
	}

	// 2. Phase- & civ-aware gather split.
	unsigned idle = 0;
	for (IdPoolRef ref : ai.workers) {
		Entity *e = wv.try_get(ref);
		if (e && e->ref != ai.scout_ref && !e->is_attacking() && e->state == EntityState::alive)
			++idle;
	}
	if (!idle)
		return;

	float p_food = 0.65f, p_wood = 0.35f, p_gold = 0.0f, p_stone = 0.0f;
	switch (ai.phase) {
	case AiPhase::opening:           p_food = 0.65f; p_wood = 0.35f; p_gold = 0.00f; p_stone = 0.00f; break;
	case AiPhase::feudal_expand:     p_food = 0.50f; p_wood = 0.35f; p_gold = 0.10f; p_stone = 0.05f; break;
	case AiPhase::midgame_war:       p_food = 0.40f; p_wood = 0.25f; p_gold = 0.25f; p_stone = 0.10f; break;
	case AiPhase::lategame_conquest: p_food = 0.35f; p_wood = 0.25f; p_gold = 0.30f; p_stone = 0.10f; break;
	}
	if (age >= 2) {
		if (init.civ == 0 || init.civ == 3 || init.civ == 4 || init.civ == 5 || init.civ == 7) {
			p_wood += 0.08f; p_food = std::max(0.25f, p_food - 0.08f);
		} else if (init.civ == 1 || init.civ == 10 || init.civ == 11 || init.civ == 13) {
			p_gold += 0.08f; p_food = std::max(0.25f, p_food - 0.08f);
		}
		if (init.civ == 2) p_stone += 0.05f;
	}

	unsigned gbudget = std::min(budget, cfg.gather_cap);
	unsigned before = gbudget;
	const float total_w = (float)ai.workers.size();
	ai_gather(wv, (unsigned)std::ceil(total_w * p_food), EntityType::berries, gbudget);
	ai_gather(wv, (unsigned)std::ceil(total_w * p_wood), EntityType::desert_tree1, gbudget);
	if (age >= 2 && gbudget) {
		unsigned need_g = std::max(1u, (unsigned)std::ceil(total_w * p_gold));
		unsigned need_s = std::max(1u, (unsigned)std::ceil(total_w * p_stone));
		ai_gather(wv, need_g, EntityType::gold, gbudget);
		ai_gather(wv, need_s, EntityType::stone, gbudget);
	}
	budget -= (before - gbudget);
	(void)pid;
}

void Player::ai_macro(WorldView &wv, unsigned pid, unsigned &budget) {
	if (!budget)
		return;
	const AiProfile &cfg = ai_profile(wv.difficulty());

	Entity *tc = nullptr;
	unsigned farm_count = 0, tower_count = 0, primary_count = 0;
	const EntityType prim_bld = civ_primary_mil_building(init.civ);

	for (IdPoolRef ref : entities) {
		Entity *e = wv.try_get(ref);
		if (!e || !e->is_alive())
			continue;
		if (e->type == EntityType::town_center && e->built)
			tc = e;
		if (e->type == EntityType::farm)
			++farm_count;
		if (is_tower(e->type))
			++tower_count;
		if (e->type == prim_bld)
			++primary_count;
	}

	Resources avail = res;
	auto spend = [&](const Resources &c) {
		avail.wood = std::max(0, avail.wood - c.wood);
		avail.food = std::max(0, avail.food - c.food);
		avail.gold = std::max(0, avail.gold - c.gold);
		avail.stone = std::max(0, avail.stone - c.stone);
	};

	struct PlannedSite { int x0, y0, x1, y1; };
	std::vector<PlannedSite> planned_sites;
	std::vector<IdPoolRef> used_builders;
	auto builder_used = [&](IdPoolRef r) {
		return std::find(used_builders.begin(), used_builders.end(), r) != used_builders.end();
	};
	auto pick_builder = [&]() -> Entity * {
		for (IdPoolRef wr : ai.workers) {
			Entity *w = wv.try_get(wr);
			if (w && w->is_alive() && w->ref != ai.scout_ref && !builder_used(w->ref) && w->state == EntityState::alive)
				return w;
		}
		for (IdPoolRef wr : ai.workers) {
			Entity *w = wv.try_get(wr);
			if (w && w->is_alive() && w->ref != ai.scout_ref && !builder_used(w->ref)
				&& w->state != EntityState::build && w->state != EntityState::build_follow && w->state != EntityState::moving)
				return w;
		}
		return nullptr;
	};

	const int tcx = tc ? (int)tc->x : (int)ai.home_x;
	const int tcy = tc ? (int)tc->y : (int)ai.home_y;

	auto find_site = [&](EntityType type, int ax, int ay, int min_r, int max_r, int &ox, int &oy) {
		int span = std::max(1, (int)entity_info.at((unsigned)type).size);
		for (int r = min_r; r <= max_r; ++r) {
			for (int dy = -r; dy <= r; ++dy) {
				for (int dx = -r; dx <= r; ++dx) {
					if (std::max(std::abs(dx), std::abs(dy)) != r)
						continue;
					int nx = ax + dx, ny = ay + dy;
					if (nx < 1 || ny < 1 || nx + span >= (int)wv.map_w() || ny + span >= (int)wv.map_h())
						continue;
					int x0 = nx - span / 2, y0 = ny - span / 2;
					int x1 = x0 + span, y1 = y0 + span;
					bool overlaps = false;
					for (const PlannedSite &ps : planned_sites) {
						if (x0 < ps.x1 && x1 > ps.x0 && y0 < ps.y1 && y1 > ps.y0) {
							overlaps = true;
							break;
						}
					}
					if (overlaps)
						continue;
					if (wv.terrain().can_place_building(type, nx, ny)) {
						ox = nx;
						oy = ny;
						return true;
					}
				}
			}
		}
		return false;
	};

	auto place = [&](EntityType type, bool many, int ax, int ay, int min_r = 3, int max_r = 14) -> bool {
		if (!budget || wv.placing_building(pid, type))
			return false;
		Entity *builder = pick_builder();
		if (!builder)
			return false;
		if (!many && wv.owns_building(pid, type))
			return false;
		bool has_req = true;
		for (const BuildRule &r : build_rules())
			if (r.building == type && r.requires_building != EntityType::max)
				has_req = wv.owns_building(pid, r.requires_building);
		if (!can_build(init.civ, age, techs, type, has_req))
			return false;
		Resources cost = civ_building_cost(init.civ, type);
		if (!avail.can_afford(cost))
			return false;
		int x = 0, y = 0;
		if (!find_site(type, ax, ay, min_r, max_r, x, y) && !find_site(type, ax, ay, max_r + 1, max_r + 10, x, y))
			return false;
		wv.order(EntityTask(builder->ref, type, (uint32_t)x, (uint32_t)y));
		spend(cost);
		int span = std::max(1, (int)entity_info.at((unsigned)type).size);
		int x0 = x - span / 2, y0 = y - span / 2;
		planned_sites.push_back({x0, y0, x0 + span, y0 + span});
		used_builders.push_back(builder->ref);
		--budget;
		return true;
	};

	// 1. Rebuild Town Center if lost (don't stall remaining macro if rebuild isn't yet possible).
	if (!tc) {
		if (avail.wood >= 200 && place(EntityType::town_center, false, tcx, tcy))
			return;
	}

	// 2. Housing when near cap (stop once scenario pop limit is reached).
	if (pop + 1 >= pop_cap && pop_cap < wv.pop_limit() && avail.wood >= 30) {
		if (place(EntityType::house, true, tcx, tcy) && !budget)
			return;
	}

	// 3. Age advancement (up to cfg.max_age).
	unsigned next = age == 1 ? 101 : age == 2 ? 102 : age == 3 ? 103 : 0;
	const TechInfo *age_t = (next && age < cfg.max_age) ? tech_info(next) : nullptr;
	unsigned age_blds = wv.age_buildings(pid, age);
	bool age_ready = tc && age_t && tc->train_count == 0 && !tc->research_id
		&& age_blds >= 2 && avail.can_afford(age_t->cost);
	if (age_ready && budget) {
		wv.order(EntityTask::research_task(tc->ref, next));
		spend(age_t->cost);
		--budget;
		if (!budget)
			return;
	}

	// 4. Villager production (pause to save food when 2 age buildings are done).
	const unsigned villagers = (unsigned)ai.workers.size();
	unsigned vil_target = age <= 1 ? cfg.vil_age1 : age == 2 ? cfg.vil_age2 : cfg.vil_age3;
	bool saving_for_age = age_t && villagers >= 8 && age_blds >= 2 && avail.food < (unsigned)age_t->cost.food;
	Resources vcost = civ_unit_cost(init.civ, EntityType::villager);
	if (tc && budget && !age_ready && !saving_for_age && tc->train_count == 0 && !tc->research_id
		&& villagers < vil_target && pop < pop_cap && avail.can_afford(vcost)) {
		wv.order(EntityTask(tc->ref, EntityType::villager));
		spend(vcost);
		--budget;
		if (!budget)
			return;
	}

	// 5. Prerequisite-complete age & military progression buildings.
	// Never gate Stone/Tool prerequisite buildings behind age<=1 or age==2: in Death Match (high resources)
	// or late-age starts, the AI advances past Stone Age before Barracks is built, which would otherwise
	// deadlock Archery Range, Stable, Academy, and Siege Workshop permanently.
	const bool death_match_rich = (avail.food >= 2000 && avail.wood >= 2000);
	if ((villagers >= 4 || age >= 2 || death_match_rich) && budget) {
		if (!wv.owns_building(pid, EntityType::granary))     place(EntityType::granary, false, tcx, tcy);
		if (!wv.owns_building(pid, EntityType::storage_pit)) place(EntityType::storage_pit, false, tcx, tcy);
		if (!wv.owns_building(pid, EntityType::barracks))    place(EntityType::barracks, false, tcx, tcy);
	}
	if (budget && !wv.owns_building(pid, EntityType::dock) && avail.wood >= 100
		&& (age >= 2 || (wv.owns_building(pid, EntityType::granary) && wv.owns_building(pid, EntityType::storage_pit) && wv.owns_building(pid, EntityType::barracks)))) {
		place(EntityType::dock, false, tcx, tcy, 2, 28);
	}
	if (age >= 2 && budget) {
		if (!wv.owns_building(pid, EntityType::market))         place(EntityType::market, false, tcx, tcy);
		if (!wv.owns_building(pid, EntityType::archery_range))  place(EntityType::archery_range, false, tcx, tcy);
		if (!wv.owns_building(pid, EntityType::stable))         place(EntityType::stable, false, tcx, tcy);
	}
	if (age >= 3 && budget) {
		if (!wv.owns_building(pid, EntityType::government_center)) place(EntityType::government_center, false, tcx, tcy);
		if (prim_bld != EntityType::barracks && !wv.owns_building(pid, prim_bld))
			place(prim_bld, false, tcx, tcy);
		if (civ_allows(0xfeff, init.civ) && !wv.owns_building(pid, EntityType::academy))
			place(EntityType::academy, false, tcx, tcy);
		if (!wv.owns_building(pid, EntityType::siege_workshop))
			place(EntityType::siege_workshop, false, tcx, tcy);
		if (civ_allows(0x7fff, init.civ) && !wv.owns_building(pid, EntityType::temple))
			place(EntityType::temple, false, tcx, tcy);
		if (primary_count < cfg.max_prod_blds && avail.wood >= 300)
			place(prim_bld, true, tcx, tcy);
	}

	// 6. Farms when berries near home run low.
	if (budget && age >= 2 && wv.owns_building(pid, EntityType::market) && farm_count < cfg.max_farms && avail.wood >= 75) {
		if (wv.count_resources_near(EntityType::berries, ai.home_x, ai.home_y, 12.f) < 3u)
			place(EntityType::farm, true, tcx, tcy, 3, 10);
	}

	// 7. Defensive towers toward enemy / map center.
	if (budget && age >= 2 && tower_count < cfg.max_towers && avail.stone >= 150) {
		EntityType twr = EntityType::watch_tower;
		for (EntityType cand : {EntityType::ballista_tower, EntityType::guard_tower, EntityType::sentry_tower, EntityType::watch_tower}) {
			if (can_build(init.civ, age, techs, cand, wv.owns_building(pid, EntityType::granary))) {
				twr = cand;
				break;
			}
		}
		float aim_x = ai.has_known_enemy ? ai.enemy_x : (wv.map_w() * 0.5f);
		float aim_y = ai.has_known_enemy ? ai.enemy_y : (wv.map_h() * 0.5f);
		float dx = aim_x - ai.home_x, dy = aim_y - ai.home_y;
		float len = std::max(1.f, std::sqrt(dx * dx + dy * dy));
		int tx = std::clamp((int)(ai.home_x + (dx / len) * 6.5f), 4, (int)wv.map_w() - 5);
		int ty = std::clamp((int)(ai.home_y + (dy / len) * 6.5f), 4, (int)wv.map_h() - 5);
		place(twr, true, tx, ty, 1, 6);
	}

	// 8. Prioritized technology research on idle buildings.
	if (budget && cfg.use_upgrades && !saving_for_age) {
		for (IdPoolRef ref : entities) {
			if (!budget)
				break;
			Entity *bld = wv.try_get(ref);
			if (!bld || !bld->is_alive() || !bld->built || !is_building(bld->type)
				|| bld->type == EntityType::town_center || bld->train_count || bld->research_id)
				continue;
			unsigned best_id = 0, best_prio = 0;
			Resources best_cost;
			for (const TechInfo &t : all_techs()) {
				if (!t.researchable || t.building != bld->type)
					continue;
				if (!can_research(init.civ, age, techs, bld->type, t.id))
					continue;
				if (!avail.can_afford(t.cost))
					continue;
				unsigned prio = tech_priority(t.id);
				if (prio > best_prio) { best_prio = prio; best_id = t.id; best_cost = t.cost; }
			}
			if (best_id) {
				wv.order(EntityTask::research_task(bld->ref, best_id));
				spend(best_cost);
				--budget;
			}
		}
	}
}

void Player::ai_train(WorldView &wv, unsigned pid, unsigned &budget) {
	if (!budget)
		return;
	const AiProfile &cfg = ai_profile(wv.difficulty());

	// Do not stall Stone Age age-up by training Clubmen unless actively defending a raid or rushing an enemy Wonder.
	if (ai.phase == AiPhase::opening && ai.squad_state != SquadState::defending && !ai.has_enemy_wonder)
		return;
	if (ai.military.size() >= cfg.wave_max || pop >= pop_cap)
		return;

	unsigned next = age == 1 ? 101 : age == 2 ? 102 : age == 3 ? 103 : 0;
	const TechInfo *age_t = (next && age < cfg.max_age) ? tech_info(next) : nullptr;
	bool saving_for_age = ai.squad_state != SquadState::defending && age_t && ai.workers.size() >= 8
		&& wv.age_buildings(pid, age) >= 2 && res.food < (unsigned)age_t->cost.food;
	if (saving_for_age)
		return;

	// Track our current composition so we keep a balanced combined-arms force.
	unsigned our_count[(size_t)EntityType::max] = {};
	for (IdPoolRef ref : ai.military) {
		if (Entity *u = wv.try_get(ref))
			++our_count[(size_t)u->type];
	}
	unsigned fishing_ships = 0, warships = 0;
	for (IdPoolRef ref : entities) {
		Entity *e = wv.try_get(ref);
		if (!e || !e->is_alive())
			continue;
		if (e->type == EntityType::fishing_ship)
			++fishing_ships;
		else if (e->type == EntityType::scout_ship || e->type == EntityType::war_galley || e->type == EntityType::trireme)
			++warships;
	}

	for (IdPoolRef bref : ai.prod_buildings) {
		if (!budget || pop >= pop_cap || ai.military.size() >= cfg.wave_max)
			break;
		Entity *bld = wv.try_get(bref);
		if (!bld || !bld->is_alive() || !bld->built || bld->train_count || bld->research_id)
			continue;

		if (bld->type == EntityType::dock) {
			EntityType ship = EntityType::max;
			if (fishing_ships < 3 && can_train(init.civ, age, techs, EntityType::dock, EntityType::fishing_ship)
				&& res.can_afford(civ_unit_cost(init.civ, EntityType::fishing_ship))) {
				ship = EntityType::fishing_ship;
			} else if (warships < std::max(2u, cfg.wave_max / 2u)) {
				for (EntityType cand : {EntityType::trireme, EntityType::war_galley, EntityType::scout_ship}) {
					if (can_train(init.civ, age, techs, EntityType::dock, cand)
						&& res.can_afford(civ_unit_cost(init.civ, cand))) {
						ship = cand;
						break;
					}
				}
			}
			if (ship != EntityType::max) {
				wv.order(EntityTask(bld->ref, ship));
				if (ship == EntityType::fishing_ship) ++fishing_ships;
				else ++warships;
				--budget;
			}
			continue;
		}

		EntityType best_unit = EntityType::max;
		float best_score = -1e9f;
		for (const TrainRule &r : train_rules()) {
			if (r.building != bld->type)
				continue;
			if (!can_train(init.civ, age, techs, bld->type, r.unit))
				continue;
			if (!cfg.use_siege && (r.unit == EntityType::stone_thrower || r.unit == EntityType::catapult
				|| r.unit == EntityType::heavy_catapult || r.unit == EntityType::ballista || r.unit == EntityType::helepolis))
				continue;
			Resources cost = civ_unit_cost(init.civ, r.unit);
			if (!res.can_afford(cost))
				continue;

			float score = unit_tier_power(r.unit)
				+ civ_affinity_score(init.civ, r.unit)
				+ cfg.counter_weight * counter_unit_score(r.unit, ai.observed_enemy)
				- 3.5f * (float)our_count[(size_t)r.unit];
			if (cfg.use_siege && (ai.has_enemy_wonder || (ai.military.size() >= 5 && ai.observed_enemy.towers > 0))
				&& (r.unit == EntityType::stone_thrower || r.unit == EntityType::catapult || r.unit == EntityType::heavy_catapult
					|| r.unit == EntityType::ballista || r.unit == EntityType::helepolis))
				score += ai.has_enemy_wonder ? 55.f : 35.f;
			if (score > best_score) {
				best_score = score;
				best_unit = r.unit;
			}
		}

		if (best_unit != EntityType::max) {
			wv.order(EntityTask(bld->ref, best_unit));
			++our_count[(size_t)best_unit];
			--budget;
		}
	}
}

void Player::tick(WorldView &wv, unsigned playerid) {
	if (++autotask_wait >= 6) {
		autotask_wait = 0;
		tick_autotask(wv);
	}

	if (type == PlayerType::human)
		return;

	const AiProfile &cfg = ai_profile(wv.difficulty());

	if (ai.tick_wait) {
		--ai.tick_wait;
		return;
	}
	ai.tick_wait = cfg.tick_interval;
	++ai.macro_cycle;

	unsigned budget = cfg.cmd_budget;

	ai_perceive(wv, playerid);
	ai_tactics(wv, playerid, budget);
	ai_scout(wv, playerid, budget);
	ai_economy(wv, playerid, budget);
	ai_macro(wv, playerid, budget);
	ai_train(wv, playerid, budget);
}

}
