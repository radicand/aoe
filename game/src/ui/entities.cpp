#include "../ui.hpp"

#include "../engine.hpp"
#include "../legacy/limits.hpp"
#include "../world/production.hpp"
#include "building_gfx.hpp"
#include "../playtest.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <tuple>

#include <tracy/Tracy.hpp>

namespace aoe {

namespace ui {

// draw priority of building parts on the ground, these are always below any unit
static constexpr float z_ground = -1e6f;

ImVec2 UICache::building_pos(EntityType type, float x, float y) {
	int span = std::max(1, (int)entity_info.at((unsigned)type).size);
	int tx = (int)x, ty = (int)y;
	uint8_t h = e->gv.t.h_at((unsigned)std::max(tx, 0), (unsigned)std::max(ty, 0));

	return e->mappos(tx - span / 2 + span * 0.5f, ty - span / 2 + span * 0.5f, left, top, h);
}

double UICache::anim_seconds() const {
	return (double)e->gv.ticks / DEFAULT_TICKS_PER_SECOND;
}

/** Move \a pos to \a target like a critically damped spring. */
static void spring(float &pos, float &vel, float target, float dt) {
	static constexpr float omega = 2.0f / 0.085f;
	float x = omega * dt;
	float decay = 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);
	float diff = pos - target;
	float tmp = (vel + omega * diff) * dt;
	vel = (vel - omega * tmp) * decay;
	pos = target + (diff + tmp) * decay;
}

/**
 * The simulation moves units 30 times per second at irregular moments. Drawing these positions as is looks choppy.
 * Let the drawn position chase the real one instead. Jumps are not smoothed, e.g. leaving a transport ship.
 */
void UICache::update_smooth_units() {
	static const bool enabled = !playtest_enabled() || std::getenv("AOE_PLAYTEST_SMOOTH");
	const float dt = std::min(ImGui::GetIO().DeltaTime, 0.1f);
	++smooth_frame;

	for (const Entity &ent : e->gv.entities) {
		if (is_building(ent.type) || is_resource(ent.type))
			continue;
		float h = (float)e->gv.t.h_at((unsigned)std::max(0.0f, ent.x), (unsigned)std::max(0.0f, ent.y));
		auto it = smooth_units.find(ent.ref);
		if (it == smooth_units.end()) {
			smooth_units.emplace(ent.ref, SmoothPos{ ent.x, ent.y, h, 0, 0, 0, smooth_frame });
			continue;
		}
		SmoothPos &p = it->second;
		p.frame = smooth_frame;
		float dx = ent.x - p.x, dy = ent.y - p.y;
		if (!enabled || dx * dx + dy * dy > 1.5f * 1.5f) {
			p = SmoothPos{ ent.x, ent.y, h, 0, 0, 0, smooth_frame };
			continue;
		}
		spring(p.x, p.vx, ent.x, dt);
		spring(p.y, p.vy, ent.y, dt);
		spring(p.h, p.vh, h, dt);

	}

	for (auto it = smooth_units.begin(); it != smooth_units.end();) {
		if (it->second.frame != smooth_frame)
			it = smooth_units.erase(it);
		else
			++it;
	}
}

ImVec2 UICache::unit_pos(const Entity &ent) {
	auto it = smooth_units.find(ent.ref);
	if (it == smooth_units.end()) {
		uint8_t h = e->gv.t.h_at((unsigned)std::max(0.0f, ent.x), (unsigned)std::max(0.0f, ent.y));
		return e->mappos(ent.x, ent.y, left, top, h);
	}
	const SmoothPos &p = it->second;
	ImVec2 pos(e->mappos(p.x, p.y, left, top, 0));
	pos.y -= (e->th / 2) * p.h;
	return pos;
}

void UICache::load_entities() {
	ZoneScoped;
	update_smooth_units();
	
	ImGuiViewport *vp = ImGui::GetMainViewport();
	Assets &a = *e->assets.get();

	const double seconds = anim_seconds();

	// walls connect to walls of the same type and owner
	std::set<std::tuple<EntityType, unsigned, int, int>> walls;
	for (const Entity &ent : e->gv.entities)
		if (is_wall(ent.type) && ent.is_alive())
			walls.emplace(ent.type, ent.playerid, (int)ent.x, (int)ent.y);

	// add image at hotspot
	auto add = [&](const Entity &ent, IdPoolRef imgref, float x, float y, float z) {
		const gfx::ImageRef &img = a.at(imgref);
		entities.emplace_back(ent.ref, imgref, x - img.hotspot_x, y - img.hotspot_y, img.bnds.w, img.bnds.h, img.s0, img.t0, img.s1, img.t1, z, false);
	};

	// TODO collect dead entities first
	// TODO refactor this so we don't have to copy paste both for loops

	const unsigned me = e->cv.playerindex;
	for (const Entity &ent : e->gv.entities) {
		uint8_t f = tile_fog((int)ent.x, (int)ent.y);
		if (f == 0)
			continue;
		if (f == 1 && ent.playerid != me && ent.playerid != Player::gaia && !is_building(ent.type))
			continue;
		if (!ent.is_alive() && is_building(ent.type)) {
			ImVec2 tpos(building_pos(ent.type, ent.x, ent.y));
			float x0, y0;

			const gfx::ImageRef *debris = &a.at(io::DrsId::bld_debris);
			if (a.native_pack) {
				int span = std::max(1, (int)entity_info.at((unsigned)ent.type).size);
				if (span <= 1) {
					debris = &a.at(a.anim_at((io::DrsId)9155).try_at(0));
				} else if (span == 2) {
					debris = &a.at(a.anim_at((io::DrsId)9156).try_at(0));
				} else if (span >= 4) {
					debris = &a.at(a.anim_at((io::DrsId)9158).try_at(0));
				} else {
					const PlayerView *owner = ent.playerid < e->gv.players.size() ? &e->gv.players[ent.playerid] : nullptr;
					const unsigned age = owner ? owner->age : 1;
					bool monumental = ent.type == EntityType::temple || ent.type == EntityType::academy ||
						ent.type == EntityType::government_center ||
						(ent.type == EntityType::town_center && age >= 3);
					if (monumental)
						debris = &a.at(a.anim_at((io::DrsId)9157).try_at(0));
				}
			}
			const gfx::ImageRef &tcp = *debris;

			x0 = tpos.x - tcp.hotspot_x;
			y0 = tpos.y - tcp.hotspot_y;

			entities_deceased.emplace_back(ent.ref, tcp.ref, x0, y0, tcp.bnds.w, tcp.bnds.h, tcp.s0, tcp.t0, tcp.s1, tcp.t1, tpos.y + 0.1f, ent.xflip);
		} else if (ent.state != EntityState::decaying) {
			continue;
		} else if (is_boat(ent.type)) {
			continue;
		} else if (is_resource(ent.type)) {
			if (!ent.is_alive() && !is_stump(ent.type))
				continue;
			// resources cannot decay
			assert("decaying resource" == NULL);
		} else {
			// figure out orientation and animation
			ImVec2 tpos(unit_pos(ent));

			assert(ent.state == EntityState::decaying);

			const EntityImgInfo &info = ent.img_info();
			io::DrsId gif = info.slp_decay;
			if (a.native_pack) {
				switch (ent.type) {
				case EntityType::long_swordsman:     gif = (io::DrsId)9713; break;
				case EntityType::heavy_horse_archer: gif = (io::DrsId)9723; break;
				case EntityType::cataphract:         gif = (io::DrsId)9733; break;
				case EntityType::centurion:          gif = (io::DrsId)9743; break;
				case EntityType::helepolis:          gif = (io::DrsId)9753; break;
				case EntityType::heavy_catapult:     gif = (io::DrsId)9763; break;
				default: break;
				}
			}
			unsigned frame = (unsigned)ent.subimage;
			if (info.slp_decay == info.slp_die && info.dying > 0) {
				unsigned face = (unsigned)ent.subimage / std::max(1u, info.decaying);
				frame = face * info.dying + (info.dying - 1);
			}

			const ImageSet &s_tc = a.anim_at(gif);
			unsigned actual_total = s_tc.count();
			if (is_huntable(ent.type) && actual_total >= 2 && actual_total <= 3) {
				// Butchered carcass progression: 0=skinned meat, 1=picked-clean ribcage
				unsigned max_f = (ent.type == EntityType::wild_elephant) ? wild_elephant_base_food : gazelle_base_food;
				float ratio = max_f ? (float)ent.food_left / (float)max_f : 0.0f;
				frame = (ratio > 0.35f) ? 0u : std::min(actual_total - 1u, 1u);
			} else if (actual_total >= 5 && actual_total % 5 == 0) {
				unsigned sim_mult = std::max(1u, info.slp_decay == info.slp_die && info.dying > 0 ? info.dying : info.decaying);
				unsigned actual_mult = actual_total / 5;
				if (actual_mult != sim_mult) {
					unsigned face = std::min(4u, frame / sim_mult);
					float frac = (float)(frame % sim_mult) / (float)sim_mult;
					frame = face * actual_mult + std::min(actual_mult - 1, (unsigned)(frac * actual_mult));
				}
			}
			IdPoolRef imgref = s_tc.try_at(ent.playerid, frame);
			const gfx::ImageRef &tc = a.at(imgref);

			float x0 = tpos.x - tc.hotspot_x;
			float y0 = tpos.y - tc.hotspot_y;

			auto &dst_vec = (is_huntable(ent.type) && ent.food_left > 0) ? entities : entities_deceased;
			if (ent.xflip) {
				x0 = tpos.x - tc.bnds.w + tc.hotspot_x;
				dst_vec.emplace_back(ent.ref, tc.ref, x0, y0, tc.bnds.w, tc.bnds.h, tc.s1, tc.t0, tc.s0, tc.t1, tpos.y, ent.xflip);
			} else {
				dst_vec.emplace_back(ent.ref, tc.ref, x0, y0, tc.bnds.w, tc.bnds.h, tc.s0, tc.t0, tc.s1, tc.t1, tpos.y, ent.xflip);
			}
		}
	}

	for (const Entity &ent : e->gv.entities) {
		if (ent.state == EntityState::decaying)
			continue;
		uint8_t f = tile_fog((int)ent.x, (int)ent.y);
		if (f == 0)
			continue;
		if (f == 1 && ent.playerid != me && ent.playerid != Player::gaia && !is_building(ent.type))
			continue;

		if (is_building(ent.type)) {
			ImVec2 tpos(building_pos(ent.type, ent.x, ent.y));
			float x0, y0;

			// scenarios may have buildings without a matching player
			const PlayerView *owner = ent.playerid < e->gv.players.size() ? &e->gv.players[ent.playerid] : nullptr;
			const unsigned civ = owner ? owner->init.civ : 0, age = owner ? owner->age : 1;

			if (!ent.built) {
				const ImageSet &s_build = a.anim_at((io::DrsId)building_construction(ent.type, age));
				unsigned frames = s_build.count();
				unsigned frame = 0;
				if (frames > 1 && ent.stats.maxhp > 1)
					frame = std::min(frames - 1, (ent.stats.hp > 0 ? ent.stats.hp - 1 : 0u) * frames / ent.stats.maxhp);
				add(ent, s_build.try_at(ent.playerid, frame), tpos.x, tpos.y, z_ground + tpos.y);
				continue;
			}

			unsigned facet = 0;
			if (is_wall(ent.type)) {
				int x = (int)ent.x, y = (int)ent.y;
				auto wall = [&](int dx, int dy) { return walls.count({ent.type, ent.playerid, x + dx, y + dy}) != 0; };
				facet = wall_facet(wall(-1, 0), wall(1, 0), wall(0, -1), wall(0, 1));
			}

			float z = tpos.y;
			float zg = z_ground + tpos.y;
			for (const BldLayer &layer : building_layers(ent.type, civ, age, seconds, facet, a.native_pack)) {
				const ImageSet &set = a.anim_at((io::DrsId)layer.slp);
				unsigned frame = 0;
				if (set.count() > 0) {
					if (layer.animated)
						frame = (layer.frame + ent.ref.first * 3u) % set.count();
					else
						frame = std::min(layer.frame, set.count() - 1u);
				}
				add(ent, set.try_at(ent.playerid, frame), tpos.x + layer.dx, tpos.y + layer.dy, layer.ground ? zg : z);
				if (layer.ground)
					zg += 0.01f;
				else
					z += 0.01f;
			}

			// Draw the building's base EMPIRES.DAT damage sprites (damage >= 25/50/75%).
			// 3x3 buildings use sprites 131/132/133 (SLPs 4/3/2). 2x2 buildings (houses, towers, age-1 dock)
			// use composite sprites 805/806/807 whose child flame SLPs are 347/452/450. Walls use flag 2 sprite swaps.
			if (!is_wall(ent.type) && ent.stats.maxhp > 0) {
				float hper = (float)ent.stats.hp / ent.stats.maxhp;
				if (hper <= 0.75f) {
					bool small_fire = ent.type == EntityType::house || is_tower(ent.type) || (ent.type == EntityType::dock && age <= 1);
					io::DrsId fid;
					if (small_fire)
						fid = hper <= 0.25f ? (io::DrsId)450 : (hper <= 0.50f ? (io::DrsId)452 : (io::DrsId)347);
					else
						fid = hper <= 0.25f ? io::DrsId::gif_bld_fire1 : (hper <= 0.50f ? io::DrsId::gif_bld_fire2 : io::DrsId::gif_bld_fire3);

					const ImageSet &s_fire = a.anim_at(fid);
					unsigned frame = s_fire.count() ? (unsigned)(seconds * 12.0 + ent.ref.first) % s_fire.count() : 0;
					const gfx::ImageRef &fimg = a.at(s_fire.try_at(frame));

					// Flag 1 places the sprite at a fixed offset inside the footprint (no per-frame jitter).
					float r_px = std::max(1.0f, entity_info.at((unsigned)ent.type).size) * 8.0f;
					unsigned h = ent.ref.first * 2654435761u ^ ent.ref.second * 40503u;
					float fx = (((int)(h & 0xffu) - 128) / 128.0f) * r_px * 0.5f;
					float fy = (((int)((h >> 8) & 0xffu) - 128) / 128.0f) * r_px * 0.25f;

					x0 = tpos.x + fx - fimg.hotspot_x;
					y0 = tpos.y + fy - fimg.hotspot_y;

					entities.emplace_back(ent.ref, fimg.ref, x0, y0, fimg.bnds.w, fimg.bnds.h, fimg.s0, fimg.t0, fimg.s1, fimg.t1, z + 0.1f, false);
				}
			}
		} else if (is_resource(ent.type)) {
			if (!ent.is_alive() && !is_stump(ent.type))
				continue;
			float x = ent.x, y = ent.y;
			int ix = (int)x, iy = (int)y;
			uint8_t h = e->gv.t.h_at(ix, iy);
			ImVec2 tpos(e->mappos(x, y, left, top, h));

			io::DrsId img = io::DrsId::ent_desert_tree1;

			switch (ent.type) {
				case EntityType::berries: {
					if (!a.native_pack)
						add(ent, a.anim_at((io::DrsId)241).try_at(0), tpos.x, tpos.y, tpos.y - 0.01f); // shadow
					const ImageSet &s_berry = a.anim_at(io::DrsId::ent_berries);
					unsigned bframe = !s_berry.imgs.empty() ? (unsigned)(ent.ref.first % s_berry.imgs.size()) : 0;
					const gfx::ImageRef &tc = a.at(s_berry.try_at(bframe));
					float x0 = tpos.x - tc.hotspot_x;
					float y0 = tpos.y - tc.hotspot_y;
					entities.emplace_back(ent.ref, tc.ref, x0, y0, tc.bnds.w, tc.bnds.h, tc.s0, tc.t0, tc.s1, tc.t1, tpos.y, ent.xflip);
					continue;
				}
				case EntityType::desert_tree1:
					img = io::DrsId::ent_desert_tree1;
					break;
				case EntityType::desert_tree2:
					img = io::DrsId::ent_desert_tree2;
					break;
				case EntityType::desert_tree3:
					img = io::DrsId::ent_desert_tree3;
					break;
				case EntityType::desert_tree4:
					img = io::DrsId::ent_desert_tree4;
					break;
				case EntityType::grass_tree1:
					img = io::DrsId::ent_grass_tree1;
					break;
				case EntityType::grass_tree2:
					img = io::DrsId::ent_grass_tree2;
					break;
				case EntityType::grass_tree3:
					img = io::DrsId::ent_grass_tree3;
					break;
				case EntityType::grass_tree4:
					img = io::DrsId::ent_grass_tree4;
					break;
				case EntityType::dead_tree1:
					img = ent.state == EntityState::decaying ? io::DrsId::ent_decay_tree : io::DrsId::ent_dead_tree1;
					break;
				case EntityType::dead_tree2:
					img = ent.state == EntityState::decaying ? io::DrsId::ent_decay_tree : io::DrsId::ent_dead_tree2;
					break;
				case EntityType::gold:
				case EntityType::stone:
				case EntityType::fish_shore:
				case EntityType::fish_tuna:
				case EntityType::fish_salmon: {
					io::DrsId gif = io::DrsId::gif_stone;
					unsigned frame = ent.subimage;
					if (ent.type == EntityType::gold) {
						gif = io::DrsId::gif_gold;
					} else if (is_fish(ent.type)) {
						gif = ent.type == EntityType::fish_shore ? io::DrsId::gif_fish_shore : io::DrsId::gif_fish;
					}
					const ImageSet &s_tc = a.anim_at(gif);
					if (is_fish(ent.type) && !s_tc.imgs.empty()) {
						// Animate fish client-side (zero sim/snapshot cost).
						double phase = ImGui::GetTime() * (ent.type == EntityType::fish_shore ? 6.0 : 5.0) + (double)(ent.ref.first % 31);
						frame = (unsigned)phase % (unsigned)s_tc.imgs.size();
					}
					IdPoolRef imgref = s_tc.try_at(frame);
					const gfx::ImageRef &tc = a.at(imgref);

					float x0 = tpos.x - tc.hotspot_x;
					float y0 = tpos.y - tc.hotspot_y;

					if (ent.xflip) {
						x0 = tpos.x - tc.bnds.w + tc.hotspot_x;
						entities.emplace_back(ent.ref, tc.ref, x0, y0, tc.bnds.w, tc.bnds.h, tc.s1, tc.t0, tc.s0, tc.t1, tpos.y, ent.xflip);
					} else {
						entities.emplace_back(ent.ref, tc.ref, x0, y0, tc.bnds.w, tc.bnds.h, tc.s0, tc.t0, tc.s1, tc.t1, tpos.y, ent.xflip);
					}

					continue;
				}
			}

			const gfx::ImageRef &tc = a.at(img);

			float x0 = tpos.x - tc.hotspot_x;
			float y0 = tpos.y - tc.hotspot_y;

			const float rz = is_stump(ent.type) ? (z_ground + tpos.y - 1.0f) : tpos.y;
			entities.emplace_back(ent.ref, tc.ref, x0, y0, tc.bnds.w, tc.bnds.h, tc.s0, tc.t0, tc.s1, tc.t1, rz, ent.xflip);
		} else {
			// figure out orientation and animation
			ImVec2 tpos(unit_pos(ent));

			// Subtle fishing animation (bob + cast line + ripple) when actively fishing.
			if (ent.type == EntityType::fishing_ship && ent.state == EntityState::attack) {
				double phase = seconds * 3.5 + (double)(ent.ref.first % 17);
				tpos.y += (float)std::sin(phase) * 1.8f;
				if (bkg) {
					Entity *fish = e->gv.try_get(ent.target_ref);
					if (fish && fish->is_alive() && is_fish(fish->type)) {
						ImVec2 fpos(e->mappos(fish->x, fish->y, left, top, e->gv.t.h_at((int)fish->x, (int)fish->y)));
						float r = 6.0f + (float)std::fmod(seconds * 14.0 + (double)(ent.ref.first % 7), 12.0);
						int alpha = (int)(180.0f * (1.0f - (r - 6.0f) / 12.0f));
						bkg->AddLine(ImVec2(tpos.x, tpos.y - 6.0f), fpos, IM_COL32(235, 225, 195, 175), 1.0f);
						bkg->AddCircle(fpos, r, IM_COL32(215, 240, 255, std::max(0, alpha)), 16, 1.2f);
					}
				}
			}

			// layers are drawn on top of each other
			float z = tpos.y;
			auto add_flip = [&](IdPoolRef imgref) {
				const gfx::ImageRef &tc = a.at(imgref);
				float y0 = tpos.y - tc.hotspot_y;

				if (ent.xflip)
					entities.emplace_back(ent.ref, tc.ref, tpos.x - tc.bnds.w + tc.hotspot_x, y0, tc.bnds.w, tc.bnds.h, tc.s1, tc.t0, tc.s0, tc.t1, z, true);
				else
					entities.emplace_back(ent.ref, tc.ref, tpos.x - tc.hotspot_x, y0, tc.bnds.w, tc.bnds.h, tc.s0, tc.t0, tc.s1, tc.t1, z, false);
				z += 0.01f;
			};

			// these ships are a hull with a sail
			int sail = 0;
			double sail_duration = 0.3;
			switch (ent.type) {
			case EntityType::transport_ship: sail = 583; sail_duration = 0.465; break;
			case EntityType::scout_ship:
			case EntityType::war_galley:     sail = 583; break;
			case EntityType::trireme:        sail = 584; sail_duration = 0.15; break;
			default: break;
			}

			if (sail && !a.native_pack) {
				const ImageSet &s_hull = a.anim_at(ent.img_info().slp_alive), &s_sail = a.anim_at((io::DrsId)sail);
				const bool hull_9 = ent.type == EntityType::trireme && s_hull.count() >= 9;
				unsigned face = (unsigned)ent.subimage * (hull_9 ? 2 : 1);
				unsigned sail_faces = (ent.type == EntityType::trireme && s_sail.count() % 9 == 0 && s_sail.count() >= 9) ? 9u : 5u;
				unsigned sail_face = sail_faces == 9u ? (unsigned)ent.subimage * 2 : (unsigned)ent.subimage;
				unsigned sail_frames = std::max(1u, s_sail.count() / sail_faces);

				add_flip(s_hull.try_at(ent.playerid, face));
				if (ent.type == EntityType::trireme) {
					const ImageSet &s_trim = a.anim_at((io::DrsId)694);
					unsigned trim_face = s_trim.count() >= 9 ? (unsigned)ent.subimage * 2 : (unsigned)ent.subimage;
					add_flip(s_trim.try_at(ent.playerid, trim_face));
				}
				add_flip(s_sail.try_at(ent.playerid, sail_face * sail_frames + (unsigned)(seconds / sail_duration) % sail_frames));
				continue;
			}

			io::DrsId gif = io::DrsId::gif_bird1;
			const EntityImgInfo &info = ent.img_info();
			unsigned sim_mult = std::max(1u, info.alive);

			switch (ent.state) {
			case EntityState::dying:         gif = info.slp_die;           sim_mult = std::max(1u, info.dying);         break;
			case EntityState::decaying:      gif = info.slp_decay;         sim_mult = std::max(1u, info.decaying);      break;
			case EntityState::attack:
				gif = info.slp_attack;
				sim_mult = std::max(1u, info.attack);
				if (a.native_pack && is_worker(ent.type)) {
					if (Entity *tgt = e->gv.try_get(ent.target_ref)) {
						if (tgt->type == EntityType::farm && tgt->playerid == ent.playerid)
							gif = (io::DrsId)9632; // dedicated Farmer hoeing/tilling animation
						else if (tgt->is_harvestable_carcass() || (!tgt->is_alive() && is_huntable(tgt->type)))
							gif = io::DrsId::gif_worker_berries_attack; // crouching meat-harvesting instead of throwing spears at dead carcass
						else if (!is_resource(tgt->type) && !is_huntable(tgt->type))
							gif = io::DrsId::gif_villager_attack; // any worker in combat swings the rustic mattock/hand-plow
					}
				}
				break;
			case EntityState::attack_follow: gif = info.slp_attack_follow; sim_mult = std::max(1u, info.attack_follow); break;
			case EntityState::moving:        gif = info.slp_moving;        sim_mult = std::max(1u, info.moving);        break;
			case EntityState::build_follow:
				gif = is_worker(ent.type) ? io::DrsId::gif_villager_build_move : info.slp_moving;
				sim_mult = is_worker(ent.type) ? 15u : std::max(1u, info.moving);
				break;
			case EntityState::build:
				gif = is_worker(ent.type) ? io::DrsId::gif_villager_build : info.slp_alive;
				sim_mult = is_worker(ent.type) ? 16u : std::max(1u, info.alive);
				break;
			default:                         gif = info.slp_alive;         sim_mult = std::max(1u, info.alive);         break;
			}

			// Dedicated native sprites for elite upgraded unit tiers (distinct from predecessor tier in retail)
			if (a.native_pack) {
				int elite_base = 0;
				switch (ent.type) {
				case EntityType::long_swordsman:     elite_base = 9710; break;
				case EntityType::heavy_horse_archer: elite_base = 9720; break;
				case EntityType::cataphract:         elite_base = 9730; break;
				case EntityType::centurion:          elite_base = 9740; break;
				case EntityType::helepolis:          elite_base = 9750; break;
				case EntityType::heavy_catapult:     elite_base = 9760; break;
				default: break;
				}
				if (elite_base) {
					int off = 0;
					if (ent.state == EntityState::moving || ent.state == EntityState::attack_follow) off = 1;
					else if (ent.state == EntityState::attack) off = 2;
					else if (ent.state == EntityState::dying || ent.state == EntityState::decaying) off = 3;
					gif = (io::DrsId)(elite_base + off);
				}
			}

			// Live ship water-layer effects (drawn beneath the hull sprite): trailing V-wake, calm ripples, and far-side oars
			const bool ship_moving = is_boat(ent.type) && (ent.state == EntityState::moving || ent.state == EntityState::attack_follow);
			if (a.native_pack && is_boat(ent.type) && bkg) {
				// Exact tilepos() world-to-isometric projection: +x -> (+32,+16), +y -> (+32,-16)
				const float fx = std::cos(ent.angle), fy = std::sin(ent.angle);
				const float rx = -fy, ry = fx; // starboard unit vector in world space
				const float fdx = (fx + fy) * 32.0f, fdy = (fx - fy) * 16.0f;
				const float rdx = (rx + ry) * 32.0f, rdy = (rx - ry) * 16.0f;
				auto iso_pt = [&](float along_t, float side_t, float z_lift) -> ImVec2 {
					return ImVec2(tpos.x + fdx * along_t + rdx * side_t,
						tpos.y + 4.0f + fdy * along_t + rdy * side_t - z_lift);
				};

				const double row_phase = seconds * (ship_moving ? 5.2 : 1.5) + (double)(ent.ref.first % 19) * 0.65;
				const float half_len = (ent.type == EntityType::trireme) ? 0.72f
					: (ent.type == EntityType::war_galley || ent.type == EntityType::fire_galley ? 0.62f
					: (ent.type == EntityType::transport_ship || ent.type == EntityType::scout_ship ? 0.54f : 0.46f));
				const float half_beam = (ent.type == EntityType::transport_ship || ent.type == EntityType::trade_ship) ? 0.24f : 0.20f;

				if (ship_moving) {
					// 1. Trailing V-shaped foam wake chevrons behind the stern on the water plane
					for (int w = 0; w < 5; ++w) {
						float age = std::fmod((float)(seconds * 1.35 + w * 0.20 + (ent.ref.first % 7) * 0.13), 1.0f);
						float back = -(half_len * 0.72f + age * 1.15f);
						float spread = half_beam * 0.85f + age * 0.56f;
						int alpha = (int)std::clamp((1.0f - age) * 205.0f, 0.0f, 205.0f);
						ImVec2 apex = iso_pt(back + 0.18f, 0.0f, 0.0f);
						ImVec2 lpt  = iso_pt(back, -spread, 0.0f);
						ImVec2 rpt  = iso_pt(back,  spread, 0.0f);
						bkg->AddLine(apex, lpt, IM_COL32(230, 250, 255, alpha), 2.0f);
						bkg->AddLine(apex, rpt, IM_COL32(230, 250, 255, alpha), 2.0f);
					}
					// 2. Far-side sweeping oars (pointing away from camera: side*rdy < 0) drawn cleanly behind the hull
					int oars = (ent.type == EntityType::trireme) ? 6
						: (ent.type == EntityType::war_galley || ent.type == EntityType::fire_galley ? 5
						: (ent.type == EntityType::scout_ship ? 4
						: (ent.type == EntityType::transport_ship ? 3 : 2)));
					float sweep = (float)std::sin(row_phase);
					float dip = (float)std::cos(row_phase);
					float oar_reach = (ent.type == EntityType::trireme) ? 0.36f : 0.30f;
					for (int side : {-1, 1}) {
						if ((float)side * rdy >= 0.0f) continue; // near-side oars are drawn over the gunwale in show_projectiles
						for (int oi = 0; oi < oars; ++oi) {
							float frac = oars > 1 ? ((float)oi / (float)(oars - 1) - 0.5f) : 0.0f;
							float along = frac * half_len * 1.10f;
							ImVec2 pivot = iso_pt(along, (float)side * half_beam * 0.82f, 2.0f);
							ImVec2 tip   = iso_pt(along + sweep * 0.18f, (float)side * (half_beam + oar_reach), dip > 0.0f ? -1.5f : 2.5f * (-dip));
							bkg->AddLine(pivot, tip, IM_COL32(102, 68, 36, 240), 2.1f);
							if (dip > 0.05f) {
								int sa = (int)std::clamp(dip * 205.0f, 0.0f, 205.0f);
								float sr = 2.2f + dip * 3.0f;
								bkg->AddEllipse(tip, ImVec2(sr, sr * 0.5f), IM_COL32(235, 250, 255, sa), 0.0f, 10, 1.3f);
							}
						}
					}
				} else {
					// Calm isometric waterline ripple around parked hull
					float rp = 0.5f + 0.5f * (float)std::sin(row_phase);
					ImVec2 wc = iso_pt(0.0f, 0.0f, 0.0f);
					bkg->AddEllipse(wc, ImVec2(half_len * 36.0f + rp * 4.0f, half_len * 18.0f + rp * 2.0f),
						IM_COL32(215, 240, 252, (int)(85.0f * (1.0f - rp * 0.55f))), 0.0f, 18, 1.2f);
				}
			}

			const ImageSet &s_unit = a.anim_at(gif);
			unsigned draw_frame = (unsigned)ent.subimage;
			unsigned actual_total = s_unit.count();
			if (actual_total >= 5 && actual_total % 5 == 0) {
				unsigned actual_mult = actual_total / 5;
				if (is_boat(ent.type) && actual_mult > 1) {
					// Ships have sim_mult==1 (subimage stores facing 0..4); advance AnimKind::ship smoothly from seconds!
					unsigned face = std::min(4u, (unsigned)ent.subimage);
					double rate = ship_moving ? 6.0 : 2.0;
					unsigned k = (unsigned)(seconds * rate + (double)(ent.ref.first % 13)) % actual_mult;
					draw_frame = face * actual_mult + k;
				} else if (actual_mult != sim_mult) {
					unsigned face = std::min(4u, (unsigned)(ent.subimage / (float)sim_mult));
					float local_frac = std::fmod(ent.subimage, (float)sim_mult) / (float)sim_mult;
					draw_frame = face * actual_mult + std::min(actual_mult - 1, (unsigned)(local_frac * actual_mult));

					// Procedural secondary motion when a native unit uses a 1-frame-per-facing turnaround sheet.
					if (actual_mult == 1 && sim_mult > 1 && ent.type != EntityType::bird1 && !is_boat(ent.type)) {
						if (ent.state == EntityState::moving || ent.state == EntityState::attack_follow || ent.state == EntityState::build_follow) {
							tpos.y -= std::fabs(std::sin(local_frac * 3.14159265f * 2.0f)) * 2.5f;
						} else if (ent.state == EntityState::attack || ent.state == EntityState::build) {
							float lunge = std::sin(local_frac * 3.14159265f) * 3.5f;
							tpos.x += std::cos(ent.angle) * lunge;
							tpos.y += std::sin(ent.angle) * lunge * 0.5f;
						} else if (ent.state == EntityState::dying) {
							tpos.y += local_frac * 4.0f;
						}
					}
				}
			}

			add_flip(s_unit.try_at(ent.playerid, draw_frame));
		}
	}
}

void UICache::show_projectiles() {
	if (!bkg)
		return;
	if (e->gv.entities.empty())
		boulder_landed_refs.clear();
	const unsigned me = e->cv.playerindex;

	auto proj_kind = [](EntityType t) -> int {
		// 1 = arrow, 2 = bolt, 3 = stone/catapult boulder, 4 = Greek fire, 0 = none
		switch (t) {
		case EntityType::stone_thrower:
		case EntityType::catapult:
		case EntityType::heavy_catapult:
			return 3;
		case EntityType::ballista:
		case EntityType::helepolis:
		case EntityType::ballista_tower:
			return 2;
		case EntityType::fire_galley:
			return 4;
		case EntityType::slinger:
		case EntityType::bowman:
		case EntityType::improved_bowman:
		case EntityType::composite_bowman:
		case EntityType::chariot_archer:
		case EntityType::horse_archer:
		case EntityType::heavy_horse_archer:
		case EntityType::elephant_archer:
		case EntityType::scout_ship:
		case EntityType::war_galley:
		case EntityType::trireme:
		case EntityType::watch_tower:
		case EntityType::sentry_tower:
		case EntityType::guard_tower:
			return 1;
		default:
			return 0;
		}
	};

	auto proj_reload = [](EntityType t, int kind) -> float {
		if (kind == 3) return 100.0f;
		if (kind == 2 && !is_tower(t)) return 60.0f;
		if (kind == 4 || t == EntityType::slinger) return 24.0f;
		if (t >= EntityType::bowman && t <= EntityType::elephant_archer) return 28.0f;
		return 30.0f;
	};

	for (const Entity &ent : e->gv.entities) {
		if (!ent.is_alive())
			continue;
		if (ent.state != EntityState::attack && ent.attack_cd <= 0.0f)
			continue;
		if (is_building(ent.type) && !ent.built)
			continue;
		int kind = proj_kind(ent.type);
		if (!kind)
			continue;
		uint8_t fog_v = tile_fog((int)ent.x, (int)ent.y);
		if (fog_v == 0 || (fog_v == 1 && ent.playerid != me))
			continue;

		float reload = proj_reload(ent.type, kind);
		float flight = kind == 3 ? 24.0f : (kind == 2 ? 14.0f : (kind == 4 ? 10.0f : 12.0f));
		float impact_dur = kind == 3 ? 10.0f : 0.0f;
		float elapsed = ent.attack_cd > 0.0f ? (reload - ent.attack_cd) : -1.0f;

		uint8_t sh = e->gv.t.h_at((unsigned)std::clamp((int)ent.x, 0, (int)e->gv.t.w - 1), (unsigned)std::clamp((int)ent.y, 0, (int)e->gv.t.h - 1));
		ImVec2 spos = is_building(ent.type) ? building_pos(ent.type, ent.x, ent.y) : unit_pos(ent);
		float launch_h = is_tower(ent.type) ? 44.0f : (kind == 3 ? 22.0f : 16.0f);
		ImVec2 p0(spos.x, spos.y - launch_h);

		if (elapsed < 0.0f || elapsed >= flight + impact_dur) {
			if (kind == 3)
				boulder_landed_refs.erase(ent.ref);
			continue;
		}
		if (kind == 3 && elapsed < flight)
			boulder_landed_refs.erase(ent.ref);

		float dir_x = std::cos(ent.angle), dir_y = std::sin(ent.angle);
		float max_r = kind == 3 ? 10.5f : (kind == 2 ? 9.5f : (kind == 4 ? 3.5f : 7.5f));
		float tx = ent.x + dir_x * (max_r * 0.65f);
		float ty = ent.y + dir_y * (max_r * 0.65f);
		if (Entity *tgt = e->gv.try_get(ent.target_ref); tgt && tgt->is_alive() && (tgt->playerid == me || tile_fog((int)tgt->x, (int)tgt->y) >= 2)) {
			tx = tgt->x;
			ty = tgt->y;
		} else if (ent.proj_tx != 0.0f || ent.proj_ty != 0.0f) {
			tx = ent.proj_tx;
			ty = ent.proj_ty;
		} else {
			float best_score = 1e9f;
			for (const Entity &other : e->gv.entities) {
				if (!other.is_alive() || other.playerid == ent.playerid || (other.playerid == Player::gaia && !is_predator(other.type)) || is_resource(other.type))
					continue;
				if (other.playerid != me && tile_fog((int)other.x, (int)other.y) < 2)
					continue;
				float ox = other.x - ent.x, oy = other.y - ent.y;
				float dist = std::sqrt(ox * ox + oy * oy);
				if (dist < 0.2f || dist > max_r + 2.0f)
					continue;
				float dot = (ox * dir_x + oy * dir_y) / dist;
				if (dot < 0.80f)
					continue;
				float score = (1.0f - dot) * 20.0f + dist * 0.2f;
				if (score < best_score) {
					best_score = score;
					tx = other.x;
					ty = other.y;
				}
			}
		}

		uint8_t th = e->gv.t.h_at((unsigned)std::clamp((int)tx, 0, (int)e->gv.t.w - 1), (unsigned)std::clamp((int)ty, 0, (int)e->gv.t.h - 1));
		ImVec2 g1 = e->mappos(tx, ty, left, top, th);
		ImVec2 p1(g1.x, g1.y - (kind == 3 ? 4.0f : 10.0f));

		// Catapult impact burst right at the target once the boulder lands (flight <= elapsed < flight + impact_dur).
		if (kind == 3 && elapsed >= flight) {
			if (boulder_landed_refs.insert(ent.ref).second)
				play_world_sfx(SfxId::boulder_hit, tx, ty, ent.playerid);
			float imp = std::clamp((elapsed - flight) / impact_dur, 0.0f, 1.0f);
			const bool fiery = ent.type == EntityType::heavy_catapult;
			int alpha = (int)std::clamp((1.0f - imp) * 220.0f, 0.0f, 220.0f);
			float dust_r = 7.0f + imp * 18.0f;
			bkg->AddCircleFilled(p1, dust_r, fiery ? IM_COL32(255, 128, 32, alpha * 2 / 3) : IM_COL32(185, 170, 145, alpha / 2));
			bkg->AddCircle(p1, dust_r, fiery ? IM_COL32(255, 210, 90, alpha) : IM_COL32(220, 208, 185, alpha), 16, 1.8f);
			// Flying stone chips
			for (int k = 0; k < 5; ++k) {
				float a = (float)k * 1.2566f + 0.4f;
				float cx = p1.x + std::cos(a) * (4.0f + imp * 16.0f);
				float cy = p1.y + std::sin(a) * (2.5f + imp * 8.0f) - std::sin(imp * 3.14159f) * 10.0f;
				bkg->AddCircleFilled(ImVec2(cx, cy), 2.0f * (1.0f - imp * 0.5f), fiery ? IM_COL32(255, 180, 60, alpha) : IM_COL32(130, 124, 114, alpha));
			}
			continue;
		}

		float frac = std::clamp(elapsed / flight, 0.0f, 1.0f);
		float arc_h = kind == 3 ? 64.0f : (kind == 2 ? 10.0f : 22.0f);

		auto arc_pt = [&](float f) {
			float px = p0.x + (p1.x - p0.x) * f;
			float py = p0.y + (p1.y - p0.y) * f - arc_h * 4.0f * f * (1.0f - f);
			return ImVec2(px, py);
		};

		ImVec2 head = arc_pt(frac);
		if (kind == 3) {
			// Ground shadow moving linearly along the ground under the single lobbed boulder.
			ImVec2 sh_pt(spos.x + (g1.x - spos.x) * frac, spos.y + (g1.y - spos.y) * frac);
			bkg->AddEllipseFilled(sh_pt, ImVec2(6.5f, 3.2f), IM_COL32(0, 0, 0, 105));
			// Single crisp boulder (flaming for Heavy Catapult) + subtle faint streak line (no double boulder circles!)
			ImVec2 tail = arc_pt(std::max(0.0f, frac - 0.10f));
			const bool fiery = ent.type == EntityType::heavy_catapult;
			bkg->AddLine(tail, head, fiery ? IM_COL32(255, 150, 48, 140) : IM_COL32(210, 200, 185, 80), fiery ? 4.0f : 2.2f);
			float r = fiery ? 5.5f : 5.0f;
			if (fiery)
				bkg->AddCircleFilled(head, r + 2.5f, IM_COL32(255, 130, 32, 160));
			bkg->AddCircleFilled(head, r, fiery ? IM_COL32(255, 196, 84, 255) : IM_COL32(158, 152, 142, 255));
			bkg->AddCircleFilled(ImVec2(head.x - 1.3f, head.y - 1.3f), r * 0.45f, fiery ? IM_COL32(255, 240, 180, 220) : IM_COL32(198, 192, 182, 200));
			bkg->AddCircle(head, r, IM_COL32(42, 38, 34, 235), 12, 1.2f);
		} else if (kind == 4) {
			// Fire Galley Greek-fire flame stream
			ImVec2 tail = arc_pt(std::max(0.0f, frac - 0.35f));
			bkg->AddLine(tail, head, IM_COL32(255, 110, 20, 210), 4.5f);
			bkg->AddCircleFilled(head, 4.5f, IM_COL32(255, 160, 35, 220));
			bkg->AddCircleFilled(head, 2.5f, IM_COL32(255, 235, 120, 245));
		} else {
			ImVec2 tail = arc_pt(std::max(0.0f, frac - (kind == 2 ? 0.24f : 0.20f)));
			const bool heavy = kind == 2;
			bkg->AddLine(tail, head, heavy ? IM_COL32(255, 220, 120, 245) : IM_COL32(245, 235, 200, 235), heavy ? 2.6f : 1.7f);
			bkg->AddCircleFilled(head, heavy ? 2.8f : 1.8f, IM_COL32(255, 245, 210, 255));
		}
	}

	// Foreground ship rowing: near-side oars projecting over the gunwale + bow spray cutting the water (native pack only).
	if (e->assets && e->assets->native_pack) {
		const double seconds = anim_seconds();
		for (const Entity &ent : e->gv.entities) {
			if (!ent.is_alive() || !is_boat(ent.type))
				continue;
			if (ent.state != EntityState::moving && ent.state != EntityState::attack_follow)
				continue;
			uint8_t fog_v = tile_fog((int)ent.x, (int)ent.y);
			if (fog_v == 0 || (fog_v == 1 && ent.playerid != me))
				continue;

			uint8_t sh = e->gv.t.h_at((unsigned)std::clamp((int)ent.x, 0, (int)e->gv.t.w - 1), (unsigned)std::clamp((int)ent.y, 0, (int)e->gv.t.h - 1));
			ImVec2 tpos = unit_pos(ent);
			const float fx = std::cos(ent.angle), fy = std::sin(ent.angle);
			const float rx = -fy, ry = fx;
			const float fdx = (fx + fy) * 32.0f, fdy = (fx - fy) * 16.0f;
			const float rdx = (rx + ry) * 32.0f, rdy = (rx - ry) * 16.0f;
			auto iso_pt = [&](float along_t, float side_t, float z_lift) -> ImVec2 {
				return ImVec2(tpos.x + fdx * along_t + rdx * side_t,
					tpos.y + 4.0f + fdy * along_t + rdy * side_t - z_lift);
			};

			const double row_phase = seconds * 5.2 + (double)(ent.ref.first % 19) * 0.65;
			const float half_len = (ent.type == EntityType::trireme) ? 0.72f
				: (ent.type == EntityType::war_galley || ent.type == EntityType::fire_galley ? 0.62f
				: (ent.type == EntityType::transport_ship || ent.type == EntityType::scout_ship ? 0.54f : 0.46f));
			const float half_beam = (ent.type == EntityType::transport_ship || ent.type == EntityType::trade_ship) ? 0.24f : 0.20f;
			const float sweep = (float)std::sin(row_phase);
			const float dip = (float)std::cos(row_phase);
			const float oar_reach = (ent.type == EntityType::trireme) ? 0.36f : 0.30f;

			// Bow foam V-crest parting cleanly around the prow
			float bow_pulse = 0.70f + 0.30f * (float)std::sin(row_phase * 2.0);
			ImVec2 prow   = iso_pt(half_len * 0.96f, 0.0f, 0.0f);
			ImVec2 bow_l  = iso_pt(half_len * 0.62f, -half_beam * (1.15f + 0.30f * bow_pulse), 0.0f);
			ImVec2 bow_r  = iso_pt(half_len * 0.62f,  half_beam * (1.15f + 0.30f * bow_pulse), 0.0f);
			bkg->AddLine(prow, bow_l, IM_COL32(238, 252, 255, 195), 2.0f);
			bkg->AddLine(prow, bow_r, IM_COL32(238, 252, 255, 195), 2.0f);

			// Near-side sweeping wooden oars (side*rdy >= 0 -> facing camera over the near hull rail)
			int oars = (ent.type == EntityType::trireme) ? 6
				: (ent.type == EntityType::war_galley || ent.type == EntityType::fire_galley ? 5
				: (ent.type == EntityType::scout_ship ? 4
				: (ent.type == EntityType::transport_ship ? 3 : 2)));
			for (int side : {-1, 1}) {
				if ((float)side * rdy < 0.0f) continue;
				for (int oi = 0; oi < oars; ++oi) {
					float frac = oars > 1 ? ((float)oi / (float)(oars - 1) - 0.5f) : 0.0f;
					float along = frac * half_len * 1.10f;
					ImVec2 pivot = iso_pt(along, (float)side * half_beam * 0.80f, 2.5f);
					ImVec2 tip   = iso_pt(along + sweep * 0.18f, (float)side * (half_beam + oar_reach), dip > 0.0f ? -1.5f : 2.5f * (-dip));
					bkg->AddLine(pivot, tip, IM_COL32(118, 80, 42, 245), 2.2f);
					bkg->AddLine(ImVec2(pivot.x, pivot.y - 0.8f), ImVec2(tip.x, tip.y - 0.8f), IM_COL32(168, 124, 74, 180), 1.0f);
					if (dip > 0.05f) {
						int sa = (int)std::clamp(dip * 210.0f, 0.0f, 210.0f);
						float sr = 2.4f + dip * 3.2f;
						bkg->AddEllipse(tip, ImVec2(sr, sr * 0.5f), IM_COL32(238, 252, 255, sa), 0.0f, 10, 1.4f);
					}
				}
			}
		}
	}
}

void UICache::show_building_progress() {
	if (!bkg)
		return;
	const double seconds = anim_seconds();
	const float pulse = 0.6f + 0.4f * (float)std::sin(seconds * 6.0);
	ImVec2 disp = ImGui::GetIO().DisplaySize;

	for (const Entity &ent : e->gv.entities) {
		if (!ent.is_alive() || !is_building(ent.type) || !ent.built)
			continue;
		if (ent.playerid != e->cv.playerindex)
			continue;
		if (!ent.research_id && !ent.train_count)
			continue;

		float pct = 0.0f;
		ImU32 fill = IM_COL32(64, 195, 92, 255);
		ImU32 border = IM_COL32(220, 220, 220, 230);
		char lbl[64];

		if (ent.research_id) {
			const TechInfo *tech = tech_info(ent.research_id);
			unsigned total = (tech ? std::max(1u, tech->seconds) : 1u) * DEFAULT_TICKS_PER_SECOND;
			pct = std::clamp(1.0f - (float)ent.research_left / (float)total, 0.0f, 1.0f);
			bool is_age = age_tech(ent.research_id);
			fill = is_age ? IM_COL32(236, 174, 34, 255) : IM_COL32(60, 160, 235, 255);
			border = is_age
				? IM_COL32(255, (int)(180 + 65 * pulse), 48, 255)
				: IM_COL32(95, (int)(180 + 55 * pulse), 255, 255);
			snprintf(lbl, sizeof lbl, "%s %u%%", tech ? tech->name : "Research", (unsigned)(pct * 100.0f));
		} else {
			const EntityInfo &tr = entity_info.at((unsigned)ent.train_type);
			unsigned total = std::max(1u, tr.build_time) * DEFAULT_TICKS_PER_SECOND;
			pct = std::clamp(1.0f - (float)ent.train_left / (float)total, 0.0f, 1.0f);
			unsigned same = ent.queued_count(ent.train_type);
			if (same < ent.train_count)
				snprintf(lbl, sizeof lbl, "%s x%u +%u", tr.name.c_str(), same, ent.train_count - same);
			else if (ent.train_count > 1)
				snprintf(lbl, sizeof lbl, "%s x%u", tr.name.c_str(), ent.train_count);
			else
				snprintf(lbl, sizeof lbl, "%s %u%%", tr.name.c_str(), (unsigned)(pct * 100.0f));
		}

		ImVec2 pos = building_pos(ent.type, ent.x, ent.y);
		float span = std::max(1.0f, (float)entity_info.at((unsigned)ent.type).size);
		float bw = std::max(64.0f, span * 22.0f);
		float bh = 12.0f;
		float bx = pos.x - bw * 0.5f;
		float by = pos.y - (span * 14.0f + 46.0f);
		if (bx + bw < 0 || bx > disp.x || by + bh < 0 || by > disp.y)
			continue;

		bkg->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + bh), IM_COL32(12, 12, 12, 215));
		if (pct > 0.0f)
			bkg->AddRectFilled(ImVec2(bx + 1, by + 1), ImVec2(bx + 1 + (bw - 2) * pct, by + bh - 1), fill);
		bkg->AddRect(ImVec2(bx, by), ImVec2(bx + bw, by + bh), border, 0.0f, 0, ent.research_id && age_tech(ent.research_id) ? 2.0f : 1.0f);
		ImVec2 tsz = ImGui::CalcTextSize(lbl);
		float tx = pos.x - tsz.x * 0.5f;
		float ty = by - tsz.y - 1.0f;
		bkg->AddText(ImVec2(tx + 1, ty + 1), IM_COL32(0, 0, 0, 230), lbl);
		bkg->AddText(ImVec2(tx, ty), IM_COL32_WHITE, lbl);
	}
}

}

}
