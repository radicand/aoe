#include "../game.hpp"
#include "../server.hpp"
#include "game/game_settings.hpp"
#include "pathing.hpp"
#include "production.hpp"

#include <climits>
#include <minmax.hpp>

namespace aoe {

int64_t PlayerAchievements::recompute() noexcept {
	// https://ageofempires.fandom.com/wiki/Score
	score = 0;

	military_score = (uint32_t)(std::max<int64_t>(0, ((int64_t)kills - losses) / 2 + razings));

	// NOTE economy score might be negative when tribute is negative
	economy_score = gold / 100 + tribute / 60 + villager_count;

	religion_score = conversions * 2 + temples * 3 + ruins * 10 + artifacts * 10;

	technology_score = technologies * 2;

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
	, type(ps.type), ai_workers(), ai_tick_wait(ps.type == PlayerType::cpu ? (ps.color % 4u) * 30u : 0u)
{
	achievements.alive = alive;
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
			bool working = cur && cur->is_alive() && !is_stump(cur->type)
				&& (e->state == EntityState::attack || e->state == EntityState::attack_follow);
			if (working)
				continue;

			EntityType tt = EntityType::desert_tree1;
			float max_d = 14.f;
			if (e->type == EntityType::fishing_ship) {
				tt = EntityType::fish_shore;
				max_d = 24.f;
			} else {
				switch (e->type) {
				case EntityType::worker_gold: tt = EntityType::gold; max_d = 9.f; break;
				case EntityType::worker_stone: tt = EntityType::stone; max_d = 9.f; break;
				case EntityType::worker_berries: tt = EntityType::berries; max_d = 9.f; break;
				case EntityType::worker_fish: tt = EntityType::fish_shore; max_d = 9.f; break;
				}
			}

			// Villager LOS 4, and closestResourceObject accepts distance <= los + 5.
			Entity *next_target = wv.nearest_gather(e->x, e->y, tt, e->type, max_d);
			if (next_target)
				e->task_attack(*next_target);
			else if (e->state != EntityState::alive)
				e->task_cancel();
		}
	}
}

namespace {

struct AiProfile {
	unsigned tick_interval;  // world ticks between AI decision cycles (30 ticks/s)
	unsigned manage_every;   // decision cycles between ai_manage calls
	unsigned gather_budget;  // max idle workers tasked per decision cycle
	unsigned manage_budget;  // max build/train/research actions per ai_manage call
	unsigned villager_age1;  // Stone Age villager target
	unsigned villager_age2;  // Tool+ Age villager target
};

const AiProfile &ai_profile(unsigned difficulty) {
	static const AiProfile profiles[5] = {
		// 0: Easiest
		{450, 3, 1, 1,  6, 10},
		// 1: Easy (default) — new human player pacing
		{360, 2, 2, 1,  8, 12},
		// 2: Moderate
		{180, 2, 3, 2, 10, 14},
		// 3: Hard — previous AI slowed down
		{ 90, 3, UINT_MAX, UINT_MAX, 12, 16},
		// 4: Hardest
		{ 45, 3, UINT_MAX, UINT_MAX, 12, 16},
	};
	return profiles[difficulty < 5 ? difficulty : 1];
}

}

void Player::ai_gather(WorldView &wv, unsigned n, EntityType type, unsigned &budget) {
	for (IdPoolRef ref : ai_workers) {
		if (!n || !budget)
			return;

		Entity &e = wv.at(ref);
		if (e.state == EntityState::build || e.state == EntityState::build_follow)
			continue;
		if (e.is_attacking()) {
			Entity *target = wv.try_get(e.target_ref);
			if (target && *target == type)
				--n;

			continue;
		}

		Entity *target = wv.nearest_gather(e.x, e.y, type, e.type);
		if (target && e.task_attack(*target)) {
			--n;
			if (budget != UINT_MAX)
				--budget;
		}
	}
}

void Player::tick(WorldView &wv) {
	if (++autotask_wait >= 11) {
		autotask_wait = 0;
		tick_autotask(wv);
	}

	if (type == PlayerType::human)
		return;

	const AiProfile &cfg = ai_profile(sp_difficulty);

	if (ai_tick_wait) {
		--ai_tick_wait;
		return;
	}
	ai_tick_wait = cfg.tick_interval;

	// TODO auto collect workers for any player, regardless if AI (e.g. for idle workers)
	ai_workers.clear();

	for (IdPoolRef ref : entities) {
		Entity *e = wv.try_get(ref);

		if (!e || !e->is_alive())
			continue;

		if (is_worker(e->type))
			ai_workers.emplace_back(ref);
	}

	// count worker tasks
	unsigned idle = 0, food = 0, wood = 0;

	for (IdPoolRef ref : ai_workers) {
		Entity &e = wv.at(ref);
		if (e.is_attacking()) {
			switch (e.type) {
			case EntityType::worker_berries:
			case EntityType::worker_fish:
				++food;
				break;
			case EntityType::worker_wood1:
			case EntityType::worker_wood2:
				++wood;
				break;
			}
		} else {
			++idle;
		}
	}

	// TODO assign 2/3 to food (round up), 1/3 to wood (round down)

	const float p_food = 2.0 / 3, p_wood = 1.0 - p_food;

	double need_food = ai_workers.size() * p_food;
	double need_wood = ai_workers.size() * p_wood;

	unsigned gather_budget = cfg.gather_budget;

	// Keep assigning while anyone is free. Food stays ahead of wood so ages can be paid.
	if (idle && gather_budget) {
		ai_gather(wv, (unsigned)ceil(need_food), EntityType::berries, gather_budget);
		ai_gather(wv, (unsigned)ceil(need_wood), EntityType::desert_tree1, gather_budget);
	}

	if (gather_budget) {
		unsigned gold_need = age >= 3 ? 3u : 1u;
		ai_gather(wv, gold_need, EntityType::gold, gather_budget);
		ai_gather(wv, 1, EntityType::stone, gather_budget);
	}

	ai_manage(wv);
}

void Player::ai_manage(WorldView &wv) {
	const AiProfile &cfg = ai_profile(sp_difficulty);

	if (ai_wait) {
		--ai_wait;
		return;
	}
	ai_wait = cfg.manage_every > 0 ? cfg.manage_every - 1 : 0;

	Entity *tc = nullptr;
	Entity *worker = nullptr;
	unsigned villagers = 0;
	int tcx = 0, tcy = 0;

	for (IdPoolRef ref : entities) {
		Entity *e = wv.try_get(ref);
		if (!e || !e->is_alive())
			continue;
		if (e->type == EntityType::town_center && e->built)
			tc = e;
		if (is_worker(e->type)) {
			++villagers;
			if (!worker && e->state == EntityState::alive)
				worker = e;
		}
	}
	if (!worker) {
		for (IdPoolRef ref : entities) {
			Entity *e = wv.try_get(ref);
			if (e && e->is_alive() && is_worker(e->type) && e->state != EntityState::build && e->state != EntityState::build_follow && e->state != EntityState::moving) {
				worker = e;
				break;
			}
		}
	}
	if (!tc)
		return;
	tcx = (int)tc->x;
	tcy = (int)tc->y;

	auto site = [&](EntityType type, int &x, int &y) {
		int span = std::max(1, (int)entity_info.at((unsigned)type).size);
		for (int r = 3; r < 14; ++r) {
			for (int dy = -r; dy <= r; ++dy) {
				for (int dx = -r; dx <= r; ++dx) {
					if (std::max(std::abs(dx), std::abs(dy)) != r)
						continue;
					int nx = tcx + dx, ny = tcy + dy;
					if (nx < 1 || ny < 1 || nx + span >= (int)wv.map_w() || ny + span >= (int)wv.map_h())
						continue;
					if (wv.terrain().can_place_building(type, nx, ny)) {
						x = nx;
						y = ny;
						return true;
					}
				}
			}
		}
		return false;
	};

	auto place = [&](EntityType type, bool many) {
		if (!worker || wv.placing_building(tc->playerid, type))
			return false;
		if (!many && wv.owns_building(tc->playerid, type))
			return false;
		const Resources &cost = entity_info.at((unsigned)type).cost;
		if (!res.can_afford(cost))
			return false;
		int x = 0, y = 0;
		if (!site(type, x, y))
			return false;
		wv.order(EntityTask(worker->ref, type, (uint32_t)x, (uint32_t)y));
		return true;
	};

	// Original auto-building inserts another house whenever housing is full.
	if (worker) {
		for (IdPoolRef ref : entities) {
			Entity *site = wv.try_get(ref);
			if (!site || !site->is_alive() || !site->is_building() || site->built)
				continue;
			bool attended = false;
			for (IdPoolRef wr : ai_workers) {
				Entity &w = wv.at(wr);
				if ((w.state == EntityState::build || w.state == EntityState::build_follow) && w.target_ref == site->ref)
					attended = true;
			}
			if (attended)
				continue;
			float sx = site->x, sy = site->y;
			int span = std::max(1, (int)entity_info.at((unsigned)site->type).size);
			if (reachable_stand(wv.terrain(), worker->type, worker->x, worker->y, (int)site->x, (int)site->y, span, sx, sy)
				&& worker->task_build(*site, sx, sy))
				return;
		}
	}

	unsigned budget = cfg.manage_budget;
	auto spend = [&]() {
		if (budget != UINT_MAX && budget)
			--budget;
		return budget == 0;
	};

	if (pop + 1 >= pop_cap && res.wood >= 30) {
		if (place(EntityType::house, true) && spend())
			return;
	}

	unsigned next = age == 1 ? 101 : age == 2 ? 102 : age == 3 ? 103 : 0;
	const TechInfo *age_tech = next ? tech_info(next) : nullptr;
	bool age_ready = age_tech && tc->train_count == 0 && !tc->research_id
		&& wv.age_buildings(tc->playerid, age) >= 2 && res.can_afford(age_tech->cost);

	if (age_ready) {
		wv.order(EntityTask::research_task(tc->ref, next));
		if (spend())
			return;
	}

	unsigned villager_target = age <= 1 ? cfg.villager_age1 : cfg.villager_age2;
	bool saving_for_age = age_tech && villagers >= 8 && wv.age_buildings(tc->playerid, age) >= 2
		&& res.food < (unsigned)age_tech->cost.food;
	if (!age_ready && !saving_for_age && tc->train_count == 0 && !tc->research_id && villagers < villager_target && pop < pop_cap && res.food >= 50) {
		wv.order(EntityTask(tc->ref, EntityType::villager));
		if (spend())
			return;
	}

	if (age <= 1 && villagers >= 4) {
		bool placed = false;
		if (!wv.owns_building(tc->playerid, EntityType::granary))
			placed = place(EntityType::granary, false);
		else if (!wv.owns_building(tc->playerid, EntityType::storage_pit))
			placed = place(EntityType::storage_pit, false);
		else if (!wv.owns_building(tc->playerid, EntityType::barracks))
			placed = place(EntityType::barracks, false);
		if (placed && spend())
			return;
	} else if (age == 2) {
		bool placed = false;
		if (!wv.owns_building(tc->playerid, EntityType::market))
			placed = place(EntityType::market, false);
		else if (!wv.owns_building(tc->playerid, EntityType::archery_range))
			placed = place(EntityType::archery_range, false);
		else if (!wv.owns_building(tc->playerid, EntityType::stable))
			placed = place(EntityType::stable, false);
		if (placed && spend())
			return;
	} else if (age >= 3) {
		bool placed = false;
		if (!wv.owns_building(tc->playerid, EntityType::government_center))
			placed = place(EntityType::government_center, false);
		else if (!wv.owns_building(tc->playerid, EntityType::temple))
			placed = place(EntityType::temple, false);
		else if (!wv.owns_building(tc->playerid, EntityType::siege_workshop))
			placed = place(EntityType::siege_workshop, false);
		if (placed && spend())
			return;
	}
}

}
