#include "playtest.hpp"

#include "engine.hpp"
#include "ui.hpp"
#include "world/entity_info.hpp"
#include "world/pathing.hpp"
#include "world/production.hpp"
#include "world/terrain.hpp"
#include "world/game/game_settings.hpp"
#include "server.hpp"

#include <imgui.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <optional>
#include <vector>

namespace aoe {

struct PlaytestAccess {
	static MenuState menu(Engine &e) { return e.menu_state; }
	static bool assets_good(Engine &e) { return e.assets_good; }
	static GameView &gv(Engine &e) { return e.gv; }
	static ClientView &cv(Engine &e) { return e.cv; }
	static ui::UICache &ui(Engine &e) { return e.ui; }
	static IClient *client(Engine &e) { return e.client.get(); }
	static Audio &sfx(Engine &e) { return e.sfx; }
	static const std::deque<std::string> &chat(Engine &e) { return e.chat; }
	static const std::deque<ChatEntry> &chat_entries(Engine &e) { return e.chat_entries; }
	static bool is_hosting(Engine &e) { return e.is_hosting(); }
	static const std::string &room_code(Engine &e) { return e.active_room_code; }
	static void set_mp_tab(Engine &e, int tab) { e.mp_tab = tab; }
	static void set_upnp(Engine &e, bool on) { e.upnp_enabled = on; }
	static void set_username(Engine &e, const std::string &u) { e.username = u; }
	static void set_mp_ready(Engine &e, bool r) { e.multiplayer_ready = r; }
	static void mp_host(Engine &e, uint16_t port, bool online) { e.start_server(port, online); }
	static void mp_join(Engine &e, const std::string &host, uint16_t port) { e.start_client(host.c_str(), port); }
	static void mp_join_room(Engine &e, const std::string &code) { e.join_online_room(code); }
	static void quit(Engine &e) { e.quit_game(MenuState::start); }
	static void goto_mp_settings(Engine &e) { next_menu_state = MenuState::multiplayer_settings; }
};

namespace {

struct Playtest {
	std::string dir;
	bool mouse = false;
	float mx = 0, my = 0;
	bool down = false;
	int click_frames = 0;
	std::string pending;
	std::chrono::steady_clock::time_point wait_until{};
	bool waiting = false;
	bool wait_ready = false;
	bool wait_done = false;
	bool watching = false;
	std::string watch_err;
	bool shot = false;
	std::string shot_path;
	bool confirming = false;
	std::string confirm_kind;
	EntityType confirm_type = EntityType::town_center;
	unsigned confirm_tech = 0;
	unsigned confirm_before = 0;
	IdPoolRef attack_ref = invalid_ref;
	int place_tries = 0;
	std::vector<std::pair<int, int>> place_skip;
	std::string progress;
	std::chrono::steady_clock::time_point progress_at{};
	bool saw_move = false;
	std::chrono::steady_clock::time_point watch_started{};
	int hover_frames = 0;
};

Playtest g;

bool begin_place(Engine &e, EntityType type, bool retry);

std::string path_of(const char *name) {
	return g.dir + "/" + name;
}

void write_text(const std::string &path, const std::string &text) {
	std::string tmp = path + ".tmp";
	FILE *fp = std::fopen(tmp.c_str(), "w");
	if (!fp)
		return;
	std::fputs(text.c_str(), fp);
	std::fclose(fp);
	std::rename(tmp.c_str(), path.c_str());
}

std::string resolve_path(const std::string &path) {
	if (path.empty() || path[0] == '/')
		return path;
	return g.dir + "/" + path;
}

unsigned count_owned(Engine &e, EntityType type) {
	unsigned me = PlaytestAccess::cv(e).playerindex;
	unsigned n = 0;
	for (const Entity &ent : PlaytestAccess::gv(e).entities)
		if (ent.is_alive() && ent.playerid == me && ent.type == type)
			n++;
	return n;
}

bool research_started(Engine &e, unsigned tech) {
	unsigned me = PlaytestAccess::cv(e).playerindex;
	GameView &gv = PlaytestAccess::gv(e);
	if (me < gv.players.size() && tech_known(gv.players[me].techs, tech))
		return true;
	for (const Entity &ent : gv.entities)
		if (ent.is_alive() && ent.playerid == me && ent.research_id == tech)
			return true;
	return false;
}

bool train_started(Engine &e, EntityType type, unsigned before) {
	if (count_owned(e, type) > before)
		return true;
	unsigned me = PlaytestAccess::cv(e).playerindex;
	for (const Entity &ent : PlaytestAccess::gv(e).entities)
		if (ent.is_alive() && ent.playerid == me && ent.queued_count(type))
			return true;
	return false;
}

const char *state_name(EntityState state);

std::string busy_detail(Engine &e) {
	unsigned me = PlaytestAccess::cv(e).playerindex;
	std::ostringstream out;
	for (const Entity &ent : PlaytestAccess::gv(e).entities) {
		if (!ent.is_alive() || ent.playerid != me)
			continue;
		bool busy = (is_building(ent.type) && !ent.built) || ent.train_count || ent.research_id
			|| ent.state == EntityState::build || ent.state == EntityState::build_follow;
		if (!busy)
			continue;
		const EntityInfo &info = entity_info.at((unsigned)ent.type);
		out << info.name << " hp " << ent.stats.hp << "/" << ent.stats.maxhp
			<< " " << state_name(ent.state) << " xy " << ent.x << "," << ent.y << "; ";
	}
	return out.str();
}

bool read_cmd(std::string &line) {
	FILE *fp = std::fopen(path_of("cmd").c_str(), "r");
	if (!fp)
		return false;
	char buf[1024];
	bool ok = std::fgets(buf, sizeof buf, fp) != nullptr;
	std::fclose(fp);
	std::remove(path_of("cmd").c_str());
	if (!ok)
		return false;
	line = buf;
	while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
		line.pop_back();
	return !line.empty();
}

void ack(const std::string &text) {
	std::fprintf(stderr, "[playtest] ack: %s\n", text.c_str());
	write_text(path_of("ack"), text + "\n");
}

SDL_Keycode keycode_of(const std::string &name) {
	if (name == "space") return SDLK_SPACE;
	if (name == "down") return SDLK_DOWN;
	if (name == "up") return SDLK_UP;
	if (name == "return") return SDLK_RETURN;
	if (name == "f3") return SDLK_F3;
	if (name == "f5") return SDLK_F5;
	if (name == "delete") return SDLK_DELETE;
	if (name == "escape") return SDLK_ESCAPE;
	if (name == "period" || name == ".") return SDLK_PERIOD;
	if (name.size() == 1)
		return (SDL_Keycode)name[0];
	return SDLK_UNKNOWN;
}

void push_key(SDL_Keycode key, bool down, SDL_Keymod mod = SDL_KMOD_NONE) {
	SDL_Event ev{};
	ev.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
	ev.key.down = down;
	ev.key.key = key;
	ev.key.mod = mod;
	ev.key.scancode = SDL_GetScancodeFromKey(key, nullptr);
	SDL_PushEvent(&ev);
}

const char *state_name(EntityState state) {
	switch (state) {
	case EntityState::alive: return "alive";
	case EntityState::dying: return "dying";
	case EntityState::decaying: return "decaying";
	case EntityState::attack: return "attack";
	case EntityState::attack_follow: return "attack_follow";
	case EntityState::moving: return "moving";
	case EntityState::build_follow: return "build_follow";
	case EntityState::build: return "build";
	}
	return "unknown";
}

void dump_state(Engine &e, const std::string &path, bool full) {
	std::ostringstream out;
	out << "menu " << (unsigned)PlaytestAccess::menu(e) << "\n";
	out << "assets " << (PlaytestAccess::assets_good(e) ? 1 : 0) << "\n";
	out << "deathmatch " << (sp_death_match ? 1 : 0) << "\n";
	out << "setup";
	for (unsigned i = first_player_idx; i < sp_player_count; ++i) {
		const PlayerSetting &ps = sp_players[i];
		out << " |" << i << " " << ps.name << " civ " << ps.civ << " team " << ps.team
			<< " " << (ps.type == PlayerType::cpu ? "cpu" : "human");
	}
	out << "\n";
	GameView &gv = PlaytestAccess::gv(e);
	out << "map " << gv.t.w << " " << gv.t.h << "\n";
	unsigned me = PlaytestAccess::cv(e).playerindex;
	if (me < gv.players.size()) {
		const PlayerView &pv = gv.players[me];
		out << "player " << me << " civ " << pv.init.civ << "\n";
		const Resources &res = pv.res;
		out << "res wood " << res.wood << " food " << res.food
			<< " gold " << res.gold << " stone " << res.stone << "\n";
		out << "age " << pv.age << " pop " << pv.pop << " cap " << pv.pop_cap
			<< " steroids " << (pv.steroids ? 1 : 0)
			<< " explored " << (pv.explored ? 1 : 0)
			<< " nofog " << (pv.no_fog ? 1 : 0) << "\n";
		out << "tech";
		for (unsigned id = 0; id < tech_count; ++id)
			if (tech_known(pv.techs, id))
				out << " " << id;
		out << "\n";
	}

	std::optional<Entity> sel = PlaytestAccess::ui(e).first_selected_entity();
	if (sel.has_value()) {
		const EntityInfo &info = entity_info.at((unsigned)sel->type);
		out << "selected " << info.name
			<< " hp " << sel->stats.hp << "/" << sel->stats.maxhp
			<< " state " << state_name(sel->state)
			<< " xy " << sel->x << " " << sel->y
			<< " train " << sel->train_count << " left " << sel->train_left << "\n";
	} else {
		out << "selected none\n";
	}

	unsigned gaia = 0;
	for (const Entity &ent : gv.entities) {
		if (!ent.is_alive() && ent.state != EntityState::build && ent.state != EntityState::build_follow)
			continue;
		if (!full && (is_resource(ent.type) || ent.type == EntityType::bird1 || is_fauna(ent.type))) {
			if (is_resource(ent.type))
				gaia++;
			continue;
		}
		const EntityInfo &info = entity_info.at((unsigned)ent.type);
		out << "ent " << info.name
			<< " p" << ent.playerid
			<< " hp " << ent.stats.hp << "/" << ent.stats.maxhp
			<< " state " << state_name(ent.state)
			<< " xy " << ent.x << " " << ent.y
			<< " train " << ent.train_count << " left " << ent.train_left
			<< " research " << ent.research_id << " rleft " << ent.research_left
			<< " built " << (ent.built ? 1 : 0) << "\n";
	}
	if (!full)
		out << "gaia resources " << gaia << "\n";
	write_text(path, out.str());
}

bool save_ppm(const std::string &path) {
	GLint vp[4] = {};
	glGetIntegerv(GL_VIEWPORT, vp);
	int w = vp[2], h = vp[3];
	if (w <= 0 || h <= 0)
		return false;

	std::vector<unsigned char> px((size_t)w * (size_t)h * 4);
	glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());

	FILE *fp = std::fopen(path.c_str(), "wb");
	if (!fp)
		return false;
	std::fprintf(fp, "P6\n%d %d\n255\n", w, h);
	for (int y = h - 1; y >= 0; --y) {
		for (int x = 0; x < w; ++x) {
			const unsigned char *p = &px[((size_t)y * (size_t)w + (size_t)x) * 4];
			std::fwrite(p, 1, 3, fp);
		}
	}
	std::fclose(fp);
	return true;
}

bool game_ready(Engine &e) {
	return PlaytestAccess::menu(e) == MenuState::singleplayer_game && !PlaytestAccess::gv(e).entities.empty();
}

void finish_wait(Engine &e) {
	if (!g.waiting)
		return;
	auto now = std::chrono::steady_clock::now();
	if (g.wait_ready) {
		if (game_ready(e)) {
			g.waiting = false;
			g.wait_ready = false;
			ack("ok ready");
		} else if (now >= g.wait_until) {
			g.waiting = false;
			g.wait_ready = false;
			ack("error timeout");
		}
		return;
	}
	if (g.confirming) {
		bool seen = false;
		if (g.confirm_kind == "place")
			seen = count_owned(e, g.confirm_type) > g.confirm_before;
		else if (g.confirm_kind == "train")
			seen = train_started(e, g.confirm_type, g.confirm_before);
		else if (g.confirm_kind == "research")
			seen = research_started(e, g.confirm_tech);
		else if (g.confirm_kind == "seed") {
			unsigned me = PlaytestAccess::cv(e).playerindex;
			GameView &gv = PlaytestAccess::gv(e);
			if (me < gv.players.size()) {
				const Resources &res = gv.players[me].res;
				seen = res.wood == (int)g.confirm_tech && res.food == (int)g.confirm_tech
					&& res.gold == (int)g.confirm_tech && res.stone == (int)g.confirm_tech;
			}
		} else if (g.confirm_kind == "attack") {
			Entity *t = PlaytestAccess::gv(e).try_get(g.attack_ref);
			seen = !t || !t->is_alive() || t->stats.hp < g.confirm_tech;
		} else if (g.confirm_kind == "convert") {
			Entity *t = PlaytestAccess::gv(e).try_get(g.attack_ref);
			seen = !t || t->playerid == PlaytestAccess::cv(e).playerindex;
		} else if (g.confirm_kind == "heal") {
			Entity *t = PlaytestAccess::gv(e).try_get(g.attack_ref);
			seen = !t || t->stats.hp > g.confirm_tech;
		} else if (g.confirm_kind == "cheats" || g.confirm_kind == "chat") {
			if (now >= g.wait_until) {
				g.waiting = false;
				g.confirming = false;
				ack("ok " + g.confirm_kind);
			}
			return;
		}
		if (seen) {
			g.waiting = false;
			g.confirming = false;
			ack("ok " + g.confirm_kind);
			return;
		}
		if (now >= g.wait_until) {
			g.waiting = false;
			g.confirming = false;
			if (g.confirm_kind == "place" && g.place_tries < 8 && begin_place(e, g.confirm_type, true))
				return;
			ack("error " + g.confirm_kind + " rejected");
		}
		return;
	}
	if (g.watching) {
		GameView &gv = PlaytestAccess::gv(e);
		unsigned me = PlaytestAccess::cv(e).playerindex;
		bool moving = false;
		for (const Entity &u : gv.entities) {
			if (!u.is_alive() || u.playerid != me || is_building(u.type) || is_resource(u.type) || u.type == EntityType::bird1 || is_fauna(u.type))
				continue;
			if (u.state == EntityState::moving || u.state == EntityState::build_follow || u.state == EntityState::attack_follow)
				moving = true;
			int x = (int)u.x, y = (int)u.y;
			if (x < 0 || y < 0 || (unsigned)x >= gv.t.w || (unsigned)y >= gv.t.h) {
				g.watch_err = "offmap unit xy " + std::to_string(u.x) + "," + std::to_string(u.y);
				break;
			}
			TileType tile = Terrain::tile_type(gv.t.tile_at((unsigned)x, (unsigned)y));
			bool water = is_water(tile) || tile == TileType::water_desert;
			if (is_boat(u.type) ? !water : water)
				g.watch_err = "badterrain xy " + std::to_string(x) + "," + std::to_string(y);
			if (!is_boat(u.type)) {
				for (const Entity &b : gv.entities) {
					if (!b.is_alive() || !is_building(b.type))
						continue;
					int span = std::max(1, (int)entity_info.at((unsigned)b.type).size);
					int x0 = (int)b.x - span / 2, y0 = (int)b.y - span / 2;
					if (x >= x0 && y >= y0 && x < x0 + span && y < y0 + span)
						g.watch_err = "inside xy " + std::to_string(x) + "," + std::to_string(y);
				}
			}
			if (!g.watch_err.empty()) {
				g.waiting = false;
				g.watching = false;
				std::string err = g.watch_err;
				g.watch_err.clear();
				ack("error " + err);
				return;
			}
		}
		if (moving)
			g.saw_move = true;
		else if (g.saw_move) {
			g.waiting = false;
			g.watching = false;
			ack("ok waited");
			return;
		}
	}
	if (g.wait_done) {
		std::string detail = busy_detail(e);
		if (detail.empty()) {
			g.waiting = false;
			g.wait_done = false;
			ack("ok done");
			return;
		}
		if (detail != g.progress) {
			g.progress = detail;
			g.progress_at = now;
		} else if (now - g.progress_at >= std::chrono::seconds(4)) {
			g.waiting = false;
			g.wait_done = false;
			ack("error stalled " + detail);
			return;
		}
	}
	if (now >= g.wait_until) {
		g.waiting = false;
		bool timed = g.wait_done;
		bool watched = g.watching;
		bool saw = g.saw_move;
		std::string watch_err = g.watch_err;
		std::string detail = timed ? busy_detail(e) : "";
		g.wait_done = false;
		g.watching = false;
		g.watch_err.clear();
		g.saw_move = false;
		if (watched && !watch_err.empty())
			ack("error " + watch_err);
		else if (watched && !saw)
			ack("error stuck");
		else if (watched)
			ack("error timeout move");
		else if (timed)
			ack("error timeout " + detail);
		else
			ack("ok waited");
	}
}

std::string folded(std::string s) {
	for (char &c : s) {
		if (c == ' ')
			c = '_';
		else if (c >= 'A' && c <= 'Z')
			c = (char)(c - 'A' + 'a');
	}
	return s;
}

Terrain stamped_map(GameView &gv) {
	Terrain t = gv.t;
	for (const Entity &ent : gv.entities) {
		if (!ent.is_alive())
			continue;
		if (is_building(ent.type) && ent.x >= 0 && ent.y >= 0)
			t.add_building(ent.type, (unsigned)ent.x, (unsigned)ent.y);
		else if (is_resource(ent.type) && ent.x >= 0 && ent.y >= 0)
			t.add_resource((unsigned)ent.x, (unsigned)ent.y);
	}
	return t;
}

bool site_reachable(GameView &gv, Terrain &t, unsigned player, EntityType type, int x, int y) {
	t.add_building(type, (unsigned)x, (unsigned)y);
	int span = std::max(1, (int)entity_info.at((unsigned)type).size);
	float sx = 0, sy = 0;
	bool ok = false;
	for (const Entity &vil : gv.entities) {
		if (!vil.is_alive() || !is_worker(vil.type) || vil.playerid != player)
			continue;
		if (vil.state != EntityState::alive)
			continue;
		if (reachable_stand(t, vil.type, vil.x, vil.y, x, y, span, sx, sy)) {
			ok = true;
			break;
		}
	}
	t.remove_building(type, (unsigned)x, (unsigned)y);
	return ok;
}

std::optional<EntityType> type_named(const std::string &name) {
	std::string want = folded(name);
	for (unsigned i = 0; i < (unsigned)EntityType::max; ++i) {
		if (i >= entity_info.size())
			break;
		const EntityInfo &info = entity_info.at(i);
		if (folded(info.name) == want)
			return info.type;
	}
	if (want == "wall")
		return EntityType::wall;
	if (want == "stone_wall")
		return EntityType::stone_wall;
	return std::nullopt;
}

const PlayerView *local_player(Engine &e) {
	GameView &gv = PlaytestAccess::gv(e);
	unsigned me = PlaytestAccess::cv(e).playerindex;
	if (me >= gv.players.size())
		return nullptr;
	return &gv.players[me];
}

bool civ_has_tech(const PlayerView &pv, unsigned tech) {
	const TechInfo *info = tech_info(tech);
	return info && pv.init.civ >= 0 && civ_allows(info->civs, (unsigned)pv.init.civ);
}

bool civ_can_take_tech(const PlayerView &pv, unsigned tech, unsigned depth = 0) {
	if (!civ_has_tech(pv, tech) || depth > 8)
		return false;
	const TechInfo *info = tech_info(tech);
	for (int req : info->prereq) {
		if (req < 0)
			continue;
		const TechInfo *pre = tech_info((unsigned)req);
		if (pre && pre->researchable && !civ_can_take_tech(pv, (unsigned)req, depth + 1))
			return false;
	}
	return true;
}

bool civ_has_build(const PlayerView &pv, EntityType type) {
	if (pv.init.civ < 0)
		return false;
	for (const BuildRule &rule : build_rules())
		if (rule.building == type)
			return civ_allows(rule.civs, (unsigned)pv.init.civ);
	return false;
}

bool civ_has_unit(const PlayerView &pv, EntityType unit) {
	if (pv.init.civ < 0)
		return false;
	for (const TrainRule &rule : train_rules())
		if (rule.unit == unit) {
			if (!civ_allows(rule.civs, (unsigned)pv.init.civ))
				return false;
			return rule.tech < 0 || civ_can_take_tech(pv, (unsigned)rule.tech);
		}
	return false;
}

bool begin_place(Engine &e, EntityType type, bool retry) {
	unsigned player = PlaytestAccess::cv(e).playerindex;
	ui::UICache &ui = PlaytestAccess::ui(e);
	if (!ui.find_idle_villager(player))
		return false;
	GameView &gv = PlaytestAccess::gv(e);
	int cx = (int)gv.t.w / 2, cy = (int)gv.t.h / 2;
	for (const Entity &ent : gv.entities) {
		if (ent.playerid == player && ent.type == EntityType::town_center && ent.is_alive()) {
			cx = (int)ent.x;
			cy = (int)ent.y;
			break;
		}
	}
	int best = 1 << 30, x = -1, y = -1;
	Terrain occ = stamped_map(gv);
	int span = std::max(1, (int)entity_info.at((unsigned)type).size);
	auto has_walkway = [&](int tx, int ty) {
		int x0 = tx - span / 2 - 1, y0 = ty - span / 2 - 1;
		int x1 = x0 + span + 2, y1 = y0 + span + 2;
		for (int yy = y0; yy < y1; ++yy) {
			for (int xx = x0; xx < x1; ++xx) {
				if (xx < 0 || yy < 0 || (unsigned)xx >= occ.w || (unsigned)yy >= occ.h)
					continue;
				if (occ.occupied((unsigned)xx, (unsigned)yy))
					return false;
			}
		}
		return true;
	};
	for (int pass = 0; pass < 2 && x < 0; ++pass) {
		best = 1 << 30;
		for (unsigned ty = 2; ty + 2 < gv.t.h; ++ty) {
			for (unsigned tx = 2; tx + 2 < gv.t.w; ++tx) {
				int dx = (int)tx - cx, dy = (int)ty - cy;
				int d = dx * dx + dy * dy;
				if (d >= best)
					continue;
				bool skipped = false;
				for (auto &site : g.place_skip)
					if (site.first == (int)tx && site.second == (int)ty)
						skipped = true;
				if (skipped || !ui.placement_valid(type, (int)tx, (int)ty))
					continue;
				if (!occ.can_place_building(type, (int)tx, (int)ty))
					continue;
				if (pass == 0 && !has_walkway((int)tx, (int)ty))
					continue;
				if (!site_reachable(gv, occ, player, type, (int)tx, (int)ty))
					continue;
				best = d;
				x = (int)tx;
				y = (int)ty;
			}
		}
	}
	auto worker = ui.first_selected_worker();
	if (x < 0 || !worker || !PlaytestAccess::client(e))
		return false;
	g.place_skip.push_back({x, y});
	g.place_tries++;
	g.confirm_before = count_owned(e, type);
	PlaytestAccess::client(e)->entity_place(worker->ref, type, (unsigned)x, (unsigned)y);
	g.confirming = true;
	g.confirm_kind = "place";
	g.confirm_type = type;
	g.waiting = true;
	g.wait_ready = false;
	g.wait_done = false;
	g.watching = false;
	g.wait_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(2500);
	(void)retry;
	return true;
}

void run_cmd(Engine &e, const std::string &line) {
	std::istringstream in(line);
	std::string cmd;
	in >> cmd;

	if (cmd == "ping") {
		ack("ok pong");
		return;
	}
	if (cmd == "civ") {
		int civ = -1;
		in >> civ;
		if (civ < 0 || civ > 11) {
			ack("error civ");
			return;
		}
		sp_players[first_player_idx].civ = civ;
		ack("ok civ");
		return;
	}
	if (cmd == "killplayer") {
		unsigned pid = 0;
		std::string mode;
		in >> pid >> mode;
		if (!PlaytestAccess::client(e)) {
			ack("error killplayer");
			return;
		}
		auto is_prod = [](EntityType t) {
			return t == EntityType::town_center || t == EntityType::barracks || t == EntityType::dock
				|| t == EntityType::archery_range || t == EntityType::stable || t == EntityType::academy
				|| t == EntityType::siege_workshop || t == EntityType::temple;
		};
		std::vector<IdPoolRef> refs;
		for (const Entity &ent : PlaytestAccess::gv(e).entities) {
			if (ent.playerid != pid || !ent.is_alive())
				continue;
			if (mode == "units" && is_unit(ent.type) && ent.type != EntityType::bird1)
				refs.push_back(ent.ref);
			else if (mode == "prod" && is_prod(ent.type))
				refs.push_back(ent.ref);
			else if (mode == "all")
				refs.push_back(ent.ref);
		}
		for (IdPoolRef ref : refs)
			PlaytestAccess::client(e)->entity_kill(ref);
		ack("ok killplayer " + std::to_string(refs.size()));
		return;
	}
	if (cmd == "mapseed") {
		unsigned s = 0;
		in >> s;
		sp_pin_seed = true;
		sp_scn.seed = s ? s : 1;
		ack("ok mapseed");
		return;
	}
	if (cmd == "start") {
		if (!PlaytestAccess::assets_good(e)) {
			g.pending = line;
			g.waiting = true;
			g.wait_ready = false;
			g.wait_until = std::chrono::steady_clock::now() + std::chrono::seconds(20);
			return;
		}
		if (!sp_pin_seed) {
			sp_pin_seed = true;
			sp_scn.seed = 1;
		}
		e.start_singleplayer_game();
		g.waiting = true;
		g.wait_ready = true;
		g.wait_until = std::chrono::steady_clock::now() + std::chrono::seconds(20);
		return;
	}
	if (cmd == "save" || cmd == "load") {
		// save NAME, load NAME: by title, in the saves folder of this test
		std::string name;
		std::getline(in, name);
		name = name.empty() ? "test" : name.substr(1);
		if (cmd == "save") {
			ack(e.save_game(name) ? "ok save" : "error save");
			return;
		}
		if (!PlaytestAccess::assets_good(e)) {
			ack("error assets");
			return;
		}
		std::string file;
		for (const SaveInfo &s : save_list())
			if (s.title == name && file.empty())
				file = s.file;
		if (file.empty()) {
			ack("error no such save");
			return;
		}
		e.load_game(file);
		g.waiting = true;
		g.wait_ready = true;
		g.wait_until = std::chrono::steady_clock::now() + std::chrono::seconds(20);
		return;
	}
	if (cmd == "autosave") {
		e.save_game("", true);
		ack("ok autosave");
		return;
	}
	if (cmd == "leave") {
		PlaytestAccess::quit(e);
		ack("ok leave");
		return;
	}
	if (cmd == "saves") {
		// saves N: the number of saved games is N
		unsigned want = 0;
		in >> want;
		size_t have = save_list().size();
		ack((have == want ? "ok saves " : "error saves ") + std::to_string(have));
		return;
	}
	if (cmd == "remember" || cmd == "same" || cmd == "differs") {
		// remember: keep all of the match. same, differs: compare it with the match now. Pause the game first
		static SaveData kept;
		SaveData now;
		LocalClient *c = dynamic_cast<LocalClient*>(PlaytestAccess::client(e));
		if (!c || !c->save(now)) {
			ack("error no match");
			return;
		}
		SaveIO view;
		PlaytestAccess::ui(e).serialize_view(view);
		now.view = view.data();

		// it has to survive a round trip as well
		LocalClient copy;
		SaveData again;
		copy.load(now);
		copy.save(again);

		const char *diff = again.world != now.world ? "round trip" : cmd == "remember" ? nullptr
			: now.world != kept.world ? "world" : now.history != kept.history ? "history" : now.view != kept.view ? "view" : nullptr;
		if (cmd == "remember")
			kept = now;
		ack((!diff == (cmd != "differs") ? "ok " : "error ") + cmd + " " + (diff ? diff : "") + " " + std::to_string(now.world.size()));
		return;
	}
	if (cmd == "wait" || cmd == "watch") {
		int ms = 0;
		in >> ms;
		g.waiting = true;
		g.wait_ready = false;
		g.watching = cmd == "watch";
		g.watch_err.clear();
		g.saw_move = false;
		g.watch_started = std::chrono::steady_clock::now();
		g.wait_until = g.watch_started + std::chrono::milliseconds(std::max(ms, 0));
		return;
	}
	if (cmd == "assert") {
		std::string what;
		in >> what;
		GameView &gv = PlaytestAccess::gv(e);
		if (what == "menu") {
			unsigned want = 0;
			in >> want;
			unsigned got = (unsigned)PlaytestAccess::menu(e);
			ack(got == want ? "ok assert" : "error menu want " + std::to_string(want) + " got " + std::to_string(got));
			return;
		}
		if (what == "setup") {
			std::string want;
			std::getline(in, want);
			if (!want.empty() && want[0] == ' ')
				want.erase(want.begin());
			std::ostringstream got;
			for (unsigned i = first_player_idx; i < sp_player_count; ++i)
				got << sp_players[i].name << " ";
			ack(got.str().find(want) != std::string::npos ? "ok assert" : "error setup got " + got.str());
			return;
		}
		unsigned me = PlaytestAccess::cv(e).playerindex;
		if (me >= gv.players.size()) {
			ack("error assert");
			return;
		}
		const PlayerView &pv = gv.players[me];
		if (what == "mapsize") {
			unsigned want = 0;
			in >> want;
			ack(gv.t.w == want && gv.t.h == want ? "ok assert" : "error mapsize got " + std::to_string(gv.t.w) + "x" + std::to_string(gv.t.h));
			return;
		}
		if (what == "alive" || what == "defeated") {
			unsigned pid = 0;
			in >> pid;
			if (pid >= gv.players.size()) {
				ack("error pid");
				return;
			}
			bool ok = what == "alive" ? gv.players[pid].alive : !gv.players[pid].alive;
			ack(ok ? "ok assert" : "error " + what + " " + std::to_string(pid));
			return;
		}
		if (what == "fog_revealed") {
			const auto &fg = PlaytestAccess::ui(e).fog_grid();
			if (fg.empty()) {
				ack("error fog_revealed empty");
				return;
			}
			size_t hidden = 0;
			for (uint8_t v : fg)
				if (v != 2)
					++hidden;
			ack(hidden == 0 ? "ok assert" : "error fog_revealed hidden=" + std::to_string(hidden));
			return;
		}
		if (what == "gameover") {
			int want = 1;
			in >> want;
			int got = PlaytestAccess::cv(e).gameover ? 1 : 0;
			ack(got == want ? "ok assert" : "error gameover want=" + std::to_string(want) + " got=" + std::to_string(got));
			return;
		}
		if (what == "chat") {
			std::string want;
			std::getline(in, want);
			if (!want.empty() && want[0] == ' ')
				want.erase(want.begin());
			bool found = false;
			for (const std::string &line : PlaytestAccess::chat(e))
				if (line.find(want) != std::string::npos)
					found = true;
			ack(found ? "ok assert" : "error chat missing " + want);
			return;
		}
		if (what == "rescount") {
			std::string kind;
			unsigned want = 0;
			in >> kind >> want;
			unsigned n = 0;
			for (const Entity &ent : gv.entities) {
				if (kind == "tree" && is_tree(ent.type) && !is_stump(ent.type)) n++;
				else if (kind == "gold" && ent.type == EntityType::gold) n++;
				else if (kind == "stone" && ent.type == EntityType::stone) n++;
				else if (kind == "berries" && ent.type == EntityType::berries) n++;
			}
			ack(n >= want ? "ok assert" : "error rescount " + kind + " want >= " + std::to_string(want) + " got " + std::to_string(n));
			return;
		}
		if (what == "age") {
			unsigned age = 0;
			in >> age;
			ack(pv.age == age ? "ok assert" : "error age want " + std::to_string(age) + " got " + std::to_string(pv.age));
			return;
		}
		if (what == "tech") {
			unsigned tech = 0;
			in >> tech;
			bool ok = tech_known(pv.techs, tech) || !civ_can_take_tech(pv, tech);
			ack(ok ? "ok assert" : "error tech " + std::to_string(tech) + " missing");
			return;
		}
		if (what == "notech") {
			unsigned tech = 0;
			in >> tech;
			ack(!tech_known(pv.techs, tech) ? "ok assert" : "error tech " + std::to_string(tech) + " present");
			return;
		}
		if (what == "pop") {
			ack(pv.pop <= pv.pop_cap ? "ok assert" : "error pop " + std::to_string(pv.pop) + "/" + std::to_string(pv.pop_cap));
			return;
		}
		if (what == "resgt") {
			std::string kind;
			int want = 0;
			in >> kind >> want;
			if (kind != "wood" && kind != "food" && kind != "gold" && kind != "stone") {
				ack("error bad_res_kind " + kind);
				return;
			}
			int got = kind == "wood" ? pv.res.wood : kind == "food" ? pv.res.food : kind == "gold" ? pv.res.gold : pv.res.stone;
			ack(got > want ? "ok assert" : "error res " + kind + " want > " + std::to_string(want) + " got " + std::to_string(got));
			return;
		}
		if (what == "foe") {
			std::string name;
			in >> name;
			auto type = type_named(name);
			bool found = false;
			if (type) {
				for (const Entity &ent : gv.entities)
					if (ent.playerid != me && ent.playerid != 0 && ent.type == *type && ent.is_alive())
						found = true;
			}
			ack(found ? "ok assert" : "error foe " + name);
			return;
		}
		if (what == "foeage") {
			unsigned want = 0;
			in >> want;
			unsigned got = 0;
			for (unsigned i = 0; i < gv.players.size(); ++i) {
				if (i == me || i == 0)
					continue;
				got = std::max(got, gv.players[i].age);
			}
			ack(got >= want ? "ok assert" : "error foeage want " + std::to_string(want) + " got " + std::to_string(got));
			return;
		}
		if (what == "foeworkers") {
			unsigned want = 0;
			in >> want;
			unsigned got = 0;
			for (const Entity &ent : gv.entities)
				if (ent.playerid != me && ent.playerid != 0 && ent.is_alive() && is_worker(ent.type))
					got++;
			ack(got >= want ? "ok assert" : "error foeworkers want " + std::to_string(want) + " got " + std::to_string(got));
			return;
		}
		if (what == "res") {
			std::string kind;
			int want = 0;
			in >> kind >> want;
			if (kind != "wood" && kind != "food" && kind != "gold" && kind != "stone") {
				ack("error bad_res_kind " + kind);
				return;
			}
			int got = kind == "wood" ? pv.res.wood : kind == "food" ? pv.res.food : kind == "gold" ? pv.res.gold : pv.res.stone;
			ack(got == want ? "ok assert" : "error res " + kind + " want " + std::to_string(want) + " got " + std::to_string(got));
			return;
		}
		if (what == "unit") {
			std::string name;
			in >> name;
			auto type = type_named(name);
			bool found = false;
			if (type) {
				for (const Entity &ent : gv.entities)
					if (ent.playerid == me && ent.type == *type && ent.is_alive())
						found = true;
			}
			if (!found && type && !civ_has_unit(pv, *type))
				found = true;
			ack(found ? "ok assert" : "error unit " + name);
			return;
		}
		if (what == "help" || what == "notice") {
			std::string want;
			std::getline(in, want);
			if (!want.empty() && want[0] == ' ')
				want.erase(want.begin());
			const std::string &got = what == "help" ? PlaytestAccess::ui(e).help() : PlaytestAccess::ui(e).notice();
			ack(got.find(want) != std::string::npos ? "ok assert" : "error " + what + " got " + got);
			return;
		}
		if (what == "hud" || what == "nohud") {
			std::string name;
			std::getline(in, name);
			if (!name.empty() && name[0] == ' ')
				name.erase(name.begin());
			std::string want = folded(name);
			bool found = false;
			for (const auto &btn : PlaytestAccess::ui(e).buttons())
				if (folded(btn.name) == want)
					found = true;
			bool ok = what == "hud" ? found : !found;
			ack(ok ? "ok assert" : "error " + what + " " + name);
			return;
		}
		if (what == "music") {
			unsigned want = 0;
			in >> want;
			unsigned got = PlaytestAccess::sfx(e).music_track();
			ack(got == want ? "ok assert" : "error music want " + std::to_string(want) + " got " + std::to_string(got));
			return;
		}
		if (what == "building") {
			std::string name;
			in >> name;
			auto type = type_named(name);
			bool found = false;
			if (type) {
				for (const Entity &ent : gv.entities)
					if (ent.playerid == me && ent.type == *type && ent.is_alive() && ent.built)
						found = true;
			}
			if (!found && type && !civ_has_build(pv, *type))
				found = true;
			ack(found ? "ok assert" : "error building " + name);
			return;
		}
		ack("error assert");
		return;
	}
	if (cmd == "queue") {
		// queue: list the queue of the selected building. queue NAME NAME...: must match exactly
		auto bld = PlaytestAccess::ui(e).first_selected_building();
		if (!bld) {
			ack("error queue");
			return;
		}
		std::string have, want, name;
		for (unsigned i = 0; i < bld->train_count; ++i)
			have += (i ? " " : "") + folded(entity_info.at((unsigned)bld->queued_type(i)).name);
		while (in >> name)
			want += (want.empty() ? "" : " ") + folded(name);
		ack((want.empty() || want == have ? "ok queue " : "error queue ") + have);
		return;
	}
	if (cmd == "queueadd" || cmd == "queuecancel") {
		auto bld = PlaytestAccess::ui(e).first_selected_building();
		IClient *c = PlaytestAccess::client(e);
		std::string arg;
		in >> arg;
		auto type = type_named(arg);
		if (!bld || !c || (cmd == "queueadd" && !type)) {
			ack("error " + cmd);
			return;
		}
		if (cmd == "queueadd")
			c->entity_train(bld->ref, *type);
		else
			c->entity_cancel_train(bld->ref, (unsigned)std::atoi(arg.c_str()));
		ack("ok " + cmd);
		return;
	}
	if (cmd == "rally") {
		// rally DX DY: relative to the selected building. rally off: remove
		auto bld = PlaytestAccess::ui(e).first_selected_building();
		IClient *c = PlaytestAccess::client(e);
		int dx = 0, dy = 0;
		bool set = (bool)(in >> dx >> dy);
		if (!bld || !c) {
			ack("error rally");
			return;
		}
		c->entity_rally(bld->ref, set, set ? (unsigned)((int)bld->x + dx) : 0, set ? (unsigned)((int)bld->y + dy) : 0);
		ack("ok rally");
		return;
	}
	if (cmd == "spawn" || cmd == "drain") {
		// spawn TYPE PLAYER DX DY [N]: units or a finished building, relative to the own town center
		// drain: resources that are being gathered are almost empty. drain TYPE: all of them
		std::string name;
		unsigned me = PlaytestAccess::cv(e).playerindex, owner = me, count = 1;
		float dx = 0, dy = 0;
		in >> name;
		if (cmd == "spawn")
			in >> owner >> dx >> dy >> count;
		auto type = type_named(name);
		IClient *c = PlaytestAccess::client(e);
		const Entity *tc = nullptr;
		for (const Entity &ent : PlaytestAccess::gv(e).entities)
			if (ent.is_alive() && ent.playerid == me && ent.type == EntityType::town_center)
				tc = &ent;
		if (!c || (cmd == "spawn" && (!type || !tc)) || (!name.empty() && !type)) {
			ack("error " + cmd + " " + name);
			return;
		}
		EventSandbox box(cmd == "spawn" ? SandboxKind::spawn : SandboxKind::drain, owner, Resources(), (bool)type);
		if (type)
			box.type = *type;
		if (tc) {
			box.x = tc->x + dx;
			box.y = tc->y + dy;
		}
		box.count = count ? count : 1;
		c->sandbox(box);
		ack("ok " + cmd);
		return;
	}
	if (cmd == "gmove" || cmd == "amove") {
		// gmove DX DY: move the selection, relative to the own town center. amove: attack-move
		float dx = 0, dy = 0;
		in >> dx >> dy;
		unsigned me = PlaytestAccess::cv(e).playerindex;
		bool ok = false;
		for (const Entity &ent : PlaytestAccess::gv(e).entities)
			if (ent.is_alive() && ent.playerid == me && ent.type == EntityType::town_center) {
				ok = PlaytestAccess::ui(e).order_move((unsigned)(ent.x + dx), (unsigned)(ent.y + dy), cmd == "amove");
				break;
			}
		ack((ok ? "ok " : "error ") + cmd);
		return;
	}
	if (cmd == "formcheck") {
		// formcheck UNIT ROWS SPACING: own units of this type have stopped, face the same way, stand in ROWS rows (0 = any)
		// and nobody is closer to another one than SPACING
		std::string name;
		unsigned want = 0;
		float spacing = 0;
		in >> name >> want >> spacing;
		auto type = type_named(name);
		std::vector<const Entity*> units;
		for (const Entity &ent : PlaytestAccess::gv(e).entities)
			if (type && ent.is_alive() && ent.type == *type && ent.playerid == PlaytestAccess::cv(e).playerindex)
				units.push_back(&ent);
		std::string err = units.empty() ? "none " : "";
		float closest = 1e9f, turn = 0.0f;
		std::vector<float> depth;
		for (const Entity *a : units) {
			if (a->state != EntityState::alive)
				err = "busy ";
			turn = std::max(turn, std::fabs(std::remainder(a->angle - units[0]->angle, 2.0f * (float)M_PI)));
			depth.push_back(a->x * std::cos(units[0]->angle) + a->y * std::sin(units[0]->angle));
			for (const Entity *b : units)
				if (a != b)
					closest = std::min(closest, std::hypot(a->x - b->x, a->y - b->y));
		}
		std::sort(depth.begin(), depth.end());
		unsigned rows = depth.empty() ? 0 : 1;
		for (size_t i = 1; i < depth.size(); ++i)
			rows += depth[i] - depth[i - 1] > 0.3f;
		if (turn > 0.1f)
			err += "facing ";
		if (want && rows != want)
			err += "rows ";
		if (closest < spacing)
			err += "spacing ";
		ack((err.empty() ? "ok formcheck " : "error formcheck " + err) + std::to_string(units.size()) + " rows " + std::to_string(rows)
			+ " closest " + std::to_string(closest) + " turn " + std::to_string(turn));
		return;
	}
	if (cmd == "flagcheck" || cmd == "count" || cmd == "inside" || cmd == "fighting") {
		// flagcheck seeking|failed|shelter|amove N: number of own units that are up to something
		// count TYPE PLAYER N [max]: at least (at most) N of these are alive
		// inside N: villagers in own towers
		// fighting unit|building|worker|TYPE N: own units attack at least N targets of this kind
		std::string what, op;
		unsigned me = PlaytestAccess::cv(e).playerindex, want = 0, owner = me, have = 0;
		if (cmd != "inside")
			in >> what;
		if (cmd == "count")
			in >> owner;
		in >> want >> op;
		GameView &gv = PlaytestAccess::gv(e);
		const uint8_t flag = what == "seeking" ? flag_seeking : what == "failed" ? flag_seek_failed : what == "shelter" ? flag_sheltering : flag_attack_move;
		auto type = type_named(what);
		for (const Entity &ent : gv.entities) {
			if (!ent.is_alive() || ent.playerid != owner)
				continue;
			if (cmd == "inside")
				have += ent.garrison;
			else if (cmd == "count")
				have += type && (ent.type == *type || (*type == EntityType::villager && is_worker(ent.type)));
			else if (cmd == "flagcheck")
				have += (ent.flags & flag) != 0;
			else if (ent.is_attacking())
				if (const Entity *t = gv.try_get(ent.target_ref); t && t->playerid && t->playerid != me)
					have += type ? t->type == *type : what == "building" ? is_building(t->type) : what == "worker" ? is_worker(t->type) : is_combat_unit(t->type);
		}
		const bool ok = op == "max" ? have <= want : cmd == "inside" || cmd == "flagcheck" ? have == want || (op == "min" && have >= want) : have >= want;
		ack((ok ? "ok " : "error ") + cmd + " " + what + " " + std::to_string(have));
		return;
	}
	if (cmd == "rallycheck") {
		// rallycheck N: at least N own units stand near the flag of the selected building
		auto bld = PlaytestAccess::ui(e).first_selected_building();
		unsigned want = 0, near_flag = 0;
		in >> want;
		if (bld && bld->has_rally)
			for (const Entity &ent : PlaytestAccess::gv(e).entities)
				if (ent.is_alive() && ent.playerid == bld->playerid && is_unit(ent.type)
					&& std::fabs(ent.x - bld->rally_x - 0.5f) < 2.5f && std::fabs(ent.y - bld->rally_y - 0.5f) < 2.5f)
					near_flag++;
		ack((bld && bld->has_rally && near_flag >= want ? "ok rallycheck " : "error rallycheck ") + std::to_string(near_flag));
		return;
	}
	if (cmd == "selectall" || cmd == "selcheck") {
		// selectall UNIT: all own units of a type. selcheck UNIT N: exactly N of this type are selected
		std::string name;
		unsigned want = 0;
		in >> name >> want;
		auto type = type_named(name);
		ui::UICache &ui = PlaytestAccess::ui(e);
		size_t n = 0;
		bool ok = false;
		if (type) {
			if (cmd == "selectall")
				ok = ui.select_all(*type);
			n = ui.selection_count(*type);
			if (cmd == "selcheck")
				ok = n == want;
		}
		ack((ok ? "ok " : "error ") + cmd + " " + std::to_string(n));
		return;
	}
	if (cmd == "speed") {
		// speed up|down|pause, or speed STEPS to check
		std::string op;
		in >> op;
		IClient *c = PlaytestAccess::client(e);
		if (!c) {
			ack("error speed");
			return;
		}
		if (op == "up" || op == "down" || op == "pause") {
			c->send_gamespeed_control(op == "up" ? NetGamespeedType::increase : op == "down" ? NetGamespeedType::decrease : NetGamespeedType::toggle_pause);
			ack("ok speed");
			return;
		}
		unsigned have = c->gamespeed_steps();
		ack((have == (unsigned)std::atoi(op.c_str()) ? "ok speed " : "error speed ") + std::to_string(have));
		return;
	}
	if (cmd == "zoom") {
		std::string op;
		in >> op;
		PlaytestAccess::ui(e).zoom_step(op == "out" ? -1 : 1);
		ack("ok zoom " + std::to_string(PlaytestAccess::ui(e).zoom_level()));
		return;
	}
	if (cmd == "siege") {
		// siege UNIT BUILDING [MAX]: send own units of a type to the nearest enemy building of a type
		std::string a, b;
		unsigned limit = 1000;
		in >> a >> b >> limit;
		auto ut = type_named(a), bt = type_named(b);
		unsigned me = PlaytestAccess::cv(e).playerindex, n = 0;
		GameView &gv = PlaytestAccess::gv(e);
		IClient *c = PlaytestAccess::client(e);
		const Entity *first = nullptr, *best = nullptr;
		float best_d = 1e9f;
		for (const Entity &ent : gv.entities)
			if (!first && ut && ent.is_alive() && ent.playerid == me && ent.type == *ut)
				first = &ent;
		for (const Entity &ent : gv.entities) {
			if (!first || !bt || !ent.is_alive() || ent.playerid == me || ent.playerid == 0 || ent.type != *bt)
				continue;
			float d = (ent.x - first->x) * (ent.x - first->x) + (ent.y - first->y) * (ent.y - first->y);
			if (d < best_d) {
				best_d = d;
				best = &ent;
			}
		}
		if (!best || !c) {
			ack("error siege");
			return;
		}
		g.attack_ref = best->ref;
		for (const Entity &ent : gv.entities)
			if (n < limit && ent.is_alive() && ent.playerid == me && ent.type == *ut) {
				c->entity_infer(ent.ref, best->ref);
				++n;
			}
		PlaytestAccess::ui(e).focus_camera(*best);
		ack("ok siege " + std::to_string(n));
		return;
	}
	if (cmd == "siegecheck") {
		// siegecheck PERCENT: that many of the units sent by siege must be hitting the building right now
		unsigned pct = 0, total = 0, busy = 0, sides[4] = {};
		in >> pct;
		GameView &gv = PlaytestAccess::gv(e);
		const Entity *t = gv.try_get(g.attack_ref);
		float closest = 1e9f, travel = 1e9f;
		int last_state = -1;
		unsigned last_hp = 0;
		std::vector<std::pair<float, float>> pos;
		for (const Entity &ent : gv.entities) {
			if (!t || !ent.is_alive() || ent.target_ref != t->ref)
				continue;
			++total;
			last_state = (int)ent.state;
			last_hp = ent.stats.hp;
			travel = std::min(travel, std::hypot(ent.x - t->x, ent.y - t->y));
			if (ent.state != EntityState::attack)
				continue;
			++busy;
			float cx = (int)t->x + ((int)entity_info.at((unsigned)t->type).size % 2) * 0.5f, cy = (int)t->y + ((int)entity_info.at((unsigned)t->type).size % 2) * 0.5f;
			float dx = ent.x - cx, dy = ent.y - cy;
			sides[std::fabs(dx) > std::fabs(dy) ? (dx > 0) : 2 + (dy > 0)]++;
			for (auto &p : pos)
				closest = std::min(closest, std::hypot(p.first - ent.x, p.second - ent.y));
			pos.emplace_back(ent.x, ent.y);
		}
		std::ostringstream out;
		out << (total && busy * 100 >= total * pct ? "ok" : "error") << " siegecheck " << busy << "/" << total << " sides "
			<< sides[0] << "," << sides[1] << "," << sides[2] << "," << sides[3] << " closest " << closest
			<< " hp " << (t ? t->stats.hp : 0) << " nearest " << travel << " state " << last_state << " unit hp " << last_hp;
		ack(out.str());
		return;
	}
	if (cmd == "overlap") {
		std::string name;
		in >> name;
		auto type = type_named(name);
		unsigned player = PlaytestAccess::cv(e).playerindex;
		GameView &gv = PlaytestAccess::gv(e);
		int x = -1, y = -1;
		for (const Entity &ent : gv.entities) {
			if (ent.playerid == player && ent.type == EntityType::town_center && ent.is_alive()) {
				x = (int)ent.x;
				y = (int)ent.y;
			}
		}
		bool rejected = type && x >= 0 && !PlaytestAccess::ui(e).placement_valid(*type, x, y);
		ack(rejected ? "ok overlap" : "error overlap");
		return;
	}
	if (cmd == "movewater" || cmd == "movetc") {
		unsigned player = PlaytestAccess::cv(e).playerindex;
		GameView &gv = PlaytestAccess::gv(e);
		float x = 0, y = 0;
		bool goal = false;
		if (cmd == "movetc") {
			for (const Entity &ent : gv.entities) {
				if (ent.playerid == player && ent.type == EntityType::town_center) {
					x = ent.x;
					y = ent.y;
					goal = true;
				}
			}
		} else {
			bool picked = PlaytestAccess::ui(e).find_idle_villager(player);
			auto vil = PlaytestAccess::ui(e).first_selected_entity();
			int best = 1 << 30;
			if (picked && vil) {
				for (unsigned ty = 0; ty < gv.t.h; ++ty) {
					for (unsigned tx = 0; tx < gv.t.w; ++tx) {
						TileType tile = Terrain::tile_type(gv.t.tile_at(tx, ty));
						if (!(is_water(tile) || tile == TileType::water_desert))
							continue;
						int dx = (int)tx - (int)vil->x, dy = (int)ty - (int)vil->y;
						int d = dx * dx + dy * dy;
						if (d < best) {
							best = d;
							x = (float)tx;
							y = (float)ty;
							goal = true;
						}
					}
				}
			}
		}
		bool ok = goal && PlaytestAccess::ui(e).find_idle_villager(player);
		auto ent = PlaytestAccess::ui(e).first_selected_entity();
		if (ok && ent && PlaytestAccess::client(e))
			PlaytestAccess::client(e)->entity_move(ent->ref, x, y);
		else
			ok = false;
		ack(ok ? "ok move " + std::to_string((int)x) + " " + std::to_string((int)y) : "error move");
		return;
	}
	if (cmd == "waterplace") {
		std::string name;
		in >> name;
		auto type = type_named(name);
		GameView &gv = PlaytestAccess::gv(e);
		bool rejected = false;
		if (type) {
			for (unsigned y = 0; y < gv.t.h && !rejected; ++y) {
				for (unsigned x = 0; x < gv.t.w && !rejected; ++x) {
					TileType tile = Terrain::tile_type(gv.t.tile_at(x, y));
					if (!(is_water(tile) || tile == TileType::water_desert))
						continue;
					if (!PlaytestAccess::ui(e).placement_valid(*type, (int)x, (int)y))
						rejected = true;
				}
			}
		}
		ack(rejected ? "ok waterplace" : "error waterplace");
		return;
	}
	if (cmd == "findwater") {
		GameView &gv = PlaytestAccess::gv(e);
		for (unsigned y = 0; y < gv.t.h; ++y) {
			for (unsigned x = 0; x < gv.t.w; ++x) {
				TileType tile = Terrain::tile_type(gv.t.tile_at(x, y));
				if (is_water(tile) || tile == TileType::water_desert) {
					ack("ok water " + std::to_string(x) + " " + std::to_string(y));
					return;
				}
			}
		}
		ack("error nowater");
		return;
	}
	if (cmd == "key") {
		std::string name;
		in >> name;
		SDL_Keymod mod = SDL_KMOD_NONE;
		if (name.rfind("ctrl+", 0) == 0) {
			mod = SDL_KMOD_LCTRL;
			name.erase(0, 5);
		}
		SDL_Keycode key = keycode_of(name);
		if (key == SDLK_UNKNOWN) {
			ack("error bad key");
			return;
		}
		push_key(key, true, mod);
		push_key(key, false, mod);
		ack("ok key");
		return;
	}
	if (cmd == "click") {
		in >> g.mx >> g.my;
		g.mouse = true;
		g.down = true;
		g.click_frames = 3;
		const MenuInfo *mi = HasMenuInfo(PlaytestAccess::menu(e));
		if (mi && mi->menu)
			mi->menu->mouse_down((int)g.mx, (int)g.my, PlaytestAccess::sfx(e));
		return;
	}
	if (cmd == "menu") {
		std::string name;
		std::getline(in, name);
		if (!name.empty() && name[0] == ' ')
			name.erase(name.begin());
		const MenuInfo *mi = HasMenuInfo(PlaytestAccess::menu(e));
		if (!mi || !mi->menu) {
			ack("error menu");
			return;
		}
		std::string want = folded(name);
		for (unsigned j = 0; j < mi->menu->ogCount; ++j) {
			ui::OrthogonalGroup &og = mi->menu->orthogonal[j];
			for (unsigned i = 0; i < og.buttonCount; ++i) {
				ui::MenuButton &btn = og.buttons[i];
				if (btn.is_hidden())
					continue;
				if (folded(btn.name) == want || folded(btn.name).find(want) == 0) {
					og.fnActivate(i);
					ack("ok menu");
					return;
				}
			}
		}
		ack("error menu " + name);
		return;
	}
	if (cmd == "mp") {
		std::string sub;
		in >> sub;
		if (sub == "tab") {
			int tab = 0;
			in >> tab;
			PlaytestAccess::set_mp_tab(e, tab);
			ack("ok mp tab");
			return;
		}
		if (sub == "upnp") {
			int on = 0;
			in >> on;
			PlaytestAccess::set_upnp(e, on != 0);
			ack("ok mp upnp");
			return;
		}
		if (sub == "name") {
			std::string u;
			in >> u;
			if (!u.empty()) {
				PlaytestAccess::set_username(e, u);
				if (IClient *c = PlaytestAccess::client(e); c && c->connected())
					c->send_username(u);
			}
			ack("ok mp name");
			return;
		}
		if (sub == "host") {
			uint16_t port = 34570;
			std::string mode;
			in >> port >> mode;
			if (PlaytestAccess::cv(e).me == invalid_ref && !PlaytestAccess::is_hosting(e)) {
				// Keep custom name if already set via `mp name`, otherwise default
				PlaytestAccess::mp_host(e, port, mode == "online");
			}
			ack("ok mp host");
			return;
		}
		if (sub == "join") {
			std::string host;
			uint16_t port = 34570;
			in >> host >> port;
			if (host.empty())
				host = "127.0.0.1";
			PlaytestAccess::mp_join(e, host, port);
			ack("ok mp join");
			return;
		}
		if (sub == "joinroom") {
			std::string code;
			in >> code;
			if (code.empty()) {
				ack("error mp joinroom empty");
				return;
			}
			PlaytestAccess::mp_join_room(e, code);
			ack("ok mp joinroom");
			return;
		}
		if (sub == "claim") {
			unsigned slot = 0;
			in >> slot;
			if (IClient *c = PlaytestAccess::client(e); c && c->connected()) {
				c->claim_player(slot);
				ack("ok mp claim");
			} else {
				ack("error mp not connected");
			}
			return;
		}
		if (sub == "slots") {
			unsigned count = 4;
			in >> count;
			if (IClient *c = PlaytestAccess::client(e); c && c->connected()) {
				c->send_players_resize(count + first_player_idx);
				ack("ok mp slots");
			} else {
				ack("error mp not connected");
			}
			return;
		}
		if (sub == "slot") {
			unsigned idx = 1;
			std::string kind_s;
			in >> idx >> kind_s;
			SlotKind k = SlotKind::open;
			if (kind_s == "cpu") k = SlotKind::cpu;
			else if (kind_s == "closed") k = SlotKind::closed;
			if (IClient *c = PlaytestAccess::client(e); c && c->connected()) {
				c->send_set_player_slot_kind(idx, k);
				ack("ok mp slot");
			} else {
				ack("error mp not connected");
			}
			return;
		}
		if (sub == "civ") {
			unsigned idx = 1, civ = 0;
			in >> idx >> civ;
			if (IClient *c = PlaytestAccess::client(e); c && c->connected()) {
				c->send_set_player_civ(idx, civ);
				ack("ok mp civ");
			} else {
				ack("error mp not connected");
			}
			return;
		}
		if (sub == "team") {
			unsigned idx = 1, team = 0;
			in >> idx >> team;
			if (IClient *c = PlaytestAccess::client(e); c && c->connected()) {
				c->send_set_player_team(idx, team);
				ack("ok mp team");
			} else {
				ack("error mp not connected");
			}
			return;
		}
		if (sub == "size" || sub == "age" || sub == "cheats" || sub == "seed") {
			unsigned val = 0;
			in >> val;
			if (IClient *c = PlaytestAccess::client(e); c && c->connected()) {
				ScenarioSettings scn = PlaytestAccess::cv(e).scn;
				if (sub == "size") { scn.width = scn.height = val; scn.square = true; }
				else if (sub == "age") { scn.age = (int)val; }
				else if (sub == "cheats") { scn.cheating = (val != 0); }
				else if (sub == "seed") { scn.seed = val; }
				c->send_scn_vars(scn);
				ack("ok mp " + sub);
			} else {
				ack("error mp not connected");
			}
			return;
		}
		if (sub == "ready") {
			int r = 1;
			in >> r;
			if (IClient *c = PlaytestAccess::client(e); c && c->connected()) {
				PlaytestAccess::set_mp_ready(e, r != 0);
				c->send_ready(r != 0);
				ack("ok mp ready");
			} else {
				ack("error mp not connected");
			}
			return;
		}
		if (sub == "start") {
			if (IClient *c = PlaytestAccess::client(e); c && c->connected()) {
				c->send_start_game();
				ack("ok mp start");
			} else {
				ack("error mp not connected");
			}
			return;
		}
		if (sub == "chat") {
			std::string ch_s;
			in >> ch_s;
			std::string text;
			std::getline(in, text);
			if (!text.empty() && text[0] == ' ')
				text.erase(text.begin());
			ChatChannel ch = ChatChannel::all;
			if (ch_s == "allies" || ch_s == "ally") ch = ChatChannel::allies;
			else if (ch_s == "coop") ch = ChatChannel::coop;
			if (IClient *c = PlaytestAccess::client(e); c && c->connected()) {
				c->send_chat_text(text, ch);
				ack("ok mp chat");
			} else {
				ack("error mp not connected");
			}
			return;
		}
		if (sub == "move") {
			float dx = 3.0f, dy = 0.0f;
			in >> dx >> dy;
			IClient *c = PlaytestAccess::client(e);
			unsigned me = PlaytestAccess::cv(e).playerindex;
			GameView &gv = PlaytestAccess::gv(e);
			if (!c || !c->connected() || me < first_player_idx) {
				ack("error mp move not playing");
				return;
			}
			const Entity *vil = nullptr;
			for (const Entity &ent : gv.entities) {
				if (ent.playerid == me && ent.is_alive() && is_worker(ent.type)) {
					vil = &ent;
					break;
				}
			}
			if (!vil) {
				ack("error mp move no villager");
				return;
			}
			float tx = std::clamp(vil->x + dx, 2.0f, std::max(2.0f, (float)gv.t.w - 3.0f));
			float ty = std::clamp(vil->y + dy, 2.0f, std::max(2.0f, (float)gv.t.h - 3.0f));
			c->entity_move(vil->ref, tx, ty);
			std::ostringstream oss;
			oss << "ok mp move ref=" << vil->ref.first << ":" << vil->ref.second
				<< " from=" << vil->x << "," << vil->y << " to=" << tx << "," << ty;
			ack(oss.str());
			return;
		}
		if (sub == "train") {
			IClient *c = PlaytestAccess::client(e);
			unsigned me = PlaytestAccess::cv(e).playerindex;
			GameView &gv = PlaytestAccess::gv(e);
			if (!c || !c->connected() || me < first_player_idx) {
				ack("error mp train not playing");
				return;
			}
			for (const Entity &ent : gv.entities) {
				if (ent.playerid == me && ent.is_alive() && ent.type == EntityType::town_center) {
					c->entity_train(ent.ref, EntityType::villager);
					ack("ok mp train");
					return;
				}
			}
			ack("error mp train no tc");
			return;
		}
		if (sub == "canceltrain") {
			IClient *c = PlaytestAccess::client(e);
			unsigned me = PlaytestAccess::cv(e).playerindex;
			GameView &gv = PlaytestAccess::gv(e);
			if (!c || !c->connected() || me < first_player_idx) {
				ack("error mp canceltrain not playing");
				return;
			}
			for (const Entity &ent : gv.entities) {
				if (ent.playerid == me && ent.is_alive() && ent.type == EntityType::town_center) {
					c->entity_cancel_train(ent.ref);
					ack("ok mp canceltrain");
					return;
				}
			}
			ack("error mp canceltrain no tc");
			return;
		}
		if (sub == "selfdestruct") {
			IClient *c = PlaytestAccess::client(e);
			unsigned me = PlaytestAccess::cv(e).playerindex;
			GameView &gv = PlaytestAccess::gv(e);
			if (!c || !c->connected() || me < first_player_idx) {
				ack("error mp selfdestruct not playing");
				return;
			}
			unsigned killed = 0;
			for (const Entity &ent : gv.entities) {
				if (ent.playerid == me && ent.is_alive()) {
					c->entity_kill(ent.ref);
					++killed;
				}
			}
			ack("ok mp selfdestruct " + std::to_string(killed));
			return;
		}
		if (sub == "info") {
			IClient *c = PlaytestAccess::client(e);
			const ClientView &cv = PlaytestAccess::cv(e);
			const GameView &gv = PlaytestAccess::gv(e);
			unsigned ready_cnt = 0;
			for (const auto &kv : cv.peers)
				if (kv.second.is_ready()) ++ready_cnt;
			unsigned slot1_owners = 0;
			for (const auto &kv : cv.scn.owners)
				if (kv.second == 1) ++slot1_owners;

			int food = 0, wood = 0, gold = 0, stone = 0;
			unsigned pop = 0, popcap = 0, age = (unsigned)cv.scn.age;
			int ptype = -1;
			if (cv.playerindex < gv.players.size()) {
				const PlayerView &pv = gv.players[cv.playerindex];
				food = pv.res.food; wood = pv.res.wood; gold = pv.res.gold; stone = pv.res.stone;
				pop = pv.pop; popcap = pv.pop_cap; age = pv.age;
				ptype = (int)pv.init.type;
			}
			unsigned tc_train = 0;
			unsigned my_alive = 0;
			for (const Entity &ent : gv.entities) {
				if (ent.playerid == cv.playerindex && ent.is_alive()) {
					++my_alive;
					if (ent.type == EntityType::town_center)
						tc_train = ent.train_count;
				}
			}
			std::string alive_mask;
			for (unsigned i = first_player_idx; i < gv.players.size(); ++i)
				alive_mask.push_back(gv.players[i].alive ? '1' : '0');

			std::string tr = cv.transport_label;
			for (char &ch : tr) if (ch == ' ') ch = '_';

			std::ostringstream oss;
			oss << "ok mpinfo"
				<< " menu=" << (unsigned)PlaytestAccess::menu(e)
				<< " assets=" << (PlaytestAccess::assets_good(e) ? 1 : 0)
				<< " connected=" << (c && c->connected() ? 1 : 0)
				<< " hosting=" << (PlaytestAccess::is_hosting(e) ? 1 : 0)
				<< " slot=" << cv.playerindex
				<< " peers=" << cv.peers.size()
				<< " ready=" << ready_cnt
				<< " slot1_owners=" << slot1_owners
				<< " slots=" << (cv.scn.players.size() > 1 ? cv.scn.players.size() - 1 : 0)
				<< " width=" << cv.scn.width
				<< " age=" << age
				<< " ptype=" << ptype
				<< " food=" << food << " wood=" << wood << " gold=" << gold << " stone=" << stone
				<< " pop=" << pop << " popcap=" << popcap
				<< " tc_train=" << tc_train
				<< " my_alive=" << my_alive
				<< " entities=" << gv.entities.size()
				<< " alive_mask=" << (alive_mask.empty() ? "-" : alive_mask)
				<< " gameover=" << (cv.gameover ? 1 : 0)
				<< " victory=" << (cv.victory ? 1 : 0)
				<< " room=" << (PlaytestAccess::room_code(e).empty() ? "-" : PlaytestAccess::room_code(e))
				<< " transport=" << (tr.empty() ? "-" : tr)
				<< " chats=" << PlaytestAccess::chat_entries(e).size();
			ack(oss.str());
			return;
		}
		if (sub == "chatlog") {
			std::string path;
			in >> path;
			path = path.empty() ? path_of("chatlog.txt") : resolve_path(path);
			std::ostringstream oss;
			for (const ChatEntry &ce : PlaytestAccess::chat_entries(e)) {
				oss << (unsigned)ce.channel << "|" << (unsigned)ce.player_color << "|" << ce.sender << "|" << ce.text << "\n";
			}
			write_text(path, oss.str());
			ack("ok mp chatlog " + path);
			return;
		}
		if (sub == "units") {
			std::string path;
			in >> path;
			path = path.empty() ? path_of("units.txt") : resolve_path(path);
			std::ostringstream oss;
			for (const Entity &ent : PlaytestAccess::gv(e).entities) {
				if (ent.playerid == Player::gaia)
					continue;
				oss << ent.ref.first << ":" << ent.ref.second
					<< " p=" << ent.playerid
					<< " t=" << (unsigned)ent.type
					<< " alive=" << (ent.is_alive() ? 1 : 0)
					<< " state=" << (unsigned)ent.state
					<< " x=" << ent.x << " y=" << ent.y
					<< " train=" << ent.train_count
					<< " hp=" << ent.stats.hp << "\n";
			}
			write_text(path, oss.str());
			ack("ok mp units " + path);
			return;
		}
		if (sub == "settings") {
			PlaytestAccess::goto_mp_settings(e);
			ack("ok mp settings");
			return;
		}
		ack("error mp " + sub);
		return;
	}
	if (cmd == "select") {
		std::string what;
		in >> what;
		bool ok = false;
		ui::UICache &ui = PlaytestAccess::ui(e);
		unsigned player = PlaytestAccess::cv(e).playerindex;
		if (what == "idle")
			ok = ui.find_idle_villager(player);
		else if (what == "tc")
			ok = ui.try_select(EntityType::town_center, player);
		else if (what == "barracks")
			ok = ui.try_select(EntityType::barracks, player);
		else if (auto type = type_named(what))
			ok = ui.try_select(*type, player);
		ack(ok ? "ok select" : "error select");
		return;
	}
	if (cmd == "build") {
		PlaytestAccess::ui(e).try_open_build_menu();
		ack("ok build");
		return;
	}
	if (cmd == "state") {
		std::string path;
		in >> path;
		bool full = path == "full";
		if (path.empty() || full)
			path = path_of("state.txt");
		else
			path = resolve_path(path);
		dump_state(e, path, full);
		ack("ok state");
		return;
	}
	if (cmd == "shot") {
		in >> g.shot_path;
		if (g.shot_path.empty())
			g.shot_path = path_of("frame.ppm");
		else
			g.shot_path = resolve_path(g.shot_path);
		g.shot = true;
		return;
	}
	if (cmd == "seed") {
		int n = 100000;
		in >> n;
		if (PlaytestAccess::client(e))
			PlaytestAccess::client(e)->sandbox_seed(PlaytestAccess::cv(e).playerindex, Resources(n, n, n, n));
		g.confirming = true;
		g.confirm_kind = "seed";
		g.confirm_tech = (unsigned)n;
		g.waiting = true;
		g.wait_ready = false;
		g.wait_done = false;
		g.watching = false;
		g.wait_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(2500);
		return;
	}
	if (cmd == "hurt") {
		unsigned player = PlaytestAccess::cv(e).playerindex;
		if (PlaytestAccess::client(e))
			PlaytestAccess::client(e)->sandbox_hurt(player);
		g.waiting = true;
		g.wait_ready = false;
		g.wait_done = false;
		g.watching = false;
		g.wait_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
		return;
	}
	if (cmd == "cheats") {
		std::string on;
		in >> on;
		if (PlaytestAccess::client(e))
			PlaytestAccess::client(e)->sandbox_cheats(on != "off");
		g.confirming = true;
		g.confirm_kind = "cheats";
		g.waiting = true;
		g.wait_ready = false;
		g.wait_done = false;
		g.watching = false;
		g.wait_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
		return;
	}
	if (cmd == "chat") {
		std::string text;
		std::getline(in, text);
		if (!text.empty() && text[0] == ' ')
			text.erase(text.begin());
		if (PlaytestAccess::client(e))
			PlaytestAccess::client(e)->send_chat_text(text);
		g.confirming = true;
		g.confirm_kind = "chat";
		g.waiting = true;
		g.wait_ready = false;
		g.wait_done = false;
		g.watching = false;
		g.wait_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
		return;
	}
	if (cmd == "place") {
		std::string name;
		in >> name;
		auto type = type_named(name);
		g.place_tries = 0;
		g.place_skip.clear();
		const PlayerView *pv = local_player(e);
		if (type && pv && !civ_has_build(*pv, *type)) {
			ack("ok place");
			return;
		}
		if (!type || !begin_place(e, *type, false))
			ack("error place");
		return;
	}
	if (cmd == "train") {
		std::string name;
		in >> name;
		auto type = type_named(name);
		unsigned player = PlaytestAccess::cv(e).playerindex;
		const PlayerView *pv = local_player(e);
		if (type && pv && !civ_has_unit(*pv, *type)) {
			ack("ok train");
			return;
		}
		bool ok = false;
		if (type) {
			for (const TrainRule &rule : train_rules()) {
				if (rule.unit != *type)
					continue;
				ok = PlaytestAccess::ui(e).try_select(rule.building, player);
				if (ok && PlaytestAccess::client(e)) {
					auto bld = PlaytestAccess::ui(e).first_selected_building();
					if (bld) {
						g.confirm_before = count_owned(e, *type);
						PlaytestAccess::client(e)->entity_train(bld->ref, *type);
						g.confirming = true;
						g.confirm_kind = "train";
						g.confirm_type = *type;
						g.waiting = true;
						g.wait_ready = false;
						g.wait_done = false;
						g.watching = false;
						g.wait_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(5000);
						return;
					}
				}
				if (ok)
					break;
			}
		}
		ack("error train");
		return;
	}
	if (cmd == "research") {
		unsigned tech = 0;
		in >> tech;
		const TechInfo *info = tech_info(tech);
		unsigned player = PlaytestAccess::cv(e).playerindex;
		const PlayerView *pv = local_player(e);
		if (info && pv && !civ_can_take_tech(*pv, tech)) {
			ack("ok research");
			return;
		}
		bool ok = info && PlaytestAccess::ui(e).try_select(info->building, player);
		if (ok && PlaytestAccess::client(e)) {
			auto bld = PlaytestAccess::ui(e).first_selected_building();
			if (bld) {
				PlaytestAccess::client(e)->entity_research(bld->ref, tech);
				g.confirming = true;
				g.confirm_kind = "research";
				g.confirm_tech = tech;
				g.waiting = true;
				g.wait_ready = false;
				g.wait_done = false;
				g.watching = false;
				g.wait_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(5000);
				return;
			}
			ok = false;
		}
		ack("error research");
		return;
	}
	if (cmd == "movesel") {
		float dx = 0, dy = 0;
		in >> dx >> dy;
		auto ent = PlaytestAccess::ui(e).first_selected_entity();
		if (ent && PlaytestAccess::client(e)) {
			float tx = ent->x + dx, ty = ent->y + dy;
			if (dx == 0 && dy == 0 && is_boat(ent->type)) {
				GameView &gv = PlaytestAccess::gv(e);
				float best_d = -1.0f;
				for (int oy = -10; oy <= 10; ++oy) {
					for (int ox = -10; ox <= 10; ++ox) {
						int nx = (int)ent->x + ox, ny = (int)ent->y + oy;
						if (nx < 1 || ny < 1 || (unsigned)nx >= gv.t.w - 1 || (unsigned)ny >= gv.t.h - 1)
							continue;
						TileType tt = Terrain::tile_type(gv.t.tile_at((unsigned)nx, (unsigned)ny));
						if (!is_water(tt))
							continue;
						float d = (float)(ox * ox + oy * oy);
						if (d > best_d && d <= 81.0f) { best_d = d; tx = nx + 0.5f; ty = ny + 0.5f; }
					}
				}
			}
			PlaytestAccess::client(e)->entity_move(ent->ref, tx, ty);
			ack("ok movesel");
		} else {
			ack("error movesel");
		}
		return;
	}
	if (cmd == "move") {
		float x = 0, y = 0;
		in >> x >> y;
		unsigned player = PlaytestAccess::cv(e).playerindex;
		bool ok = PlaytestAccess::ui(e).find_idle_villager(player);
		auto ent = PlaytestAccess::ui(e).first_selected_entity();
		if (ok && ent && PlaytestAccess::client(e))
			PlaytestAccess::client(e)->entity_move(ent->ref, x, y);
		else
			ok = false;
		ack(ok ? "ok move" : "error move");
		return;
	}
	if (cmd == "waitdone") {
		int ms = 120000;
		in >> ms;
		g.waiting = true;
		g.wait_ready = false;
		g.wait_done = true;
		g.progress.clear();
		g.progress_at = std::chrono::steady_clock::now();
		g.wait_until = g.progress_at + std::chrono::milliseconds(std::max(ms, 0));
		return;
	}
	if (cmd == "check") {
		GameView &gv = PlaytestAccess::gv(e);
		std::string err;
		for (const Entity &a : gv.entities) {
			if (!a.is_alive() || !is_building(a.type))
				continue;
			int span = std::max(1, (int)entity_info.at((unsigned)a.type).size);
			int ax0 = (int)a.x - span / 2, ay0 = (int)a.y - span / 2;
			for (const Entity &b : gv.entities) {
				if (!b.is_alive() || !is_building(b.type) || !(a.ref < b.ref))
					continue;
				int bspan = std::max(1, (int)entity_info.at((unsigned)b.type).size);
				int bx0 = (int)b.x - bspan / 2, by0 = (int)b.y - bspan / 2;
				if (ax0 < bx0 + bspan && ax0 + span > bx0 && ay0 < by0 + bspan && ay0 + span > by0)
					err = "overlap";
			}
			for (const Entity &r : gv.entities) {
				int x = (int)r.x, y = (int)r.y;
				if (r.is_alive() && is_resource(r.type) && x >= ax0 && y >= ay0 && x < ax0 + span && y < ay0 + span)
					err = "resource under building xy " + std::to_string(x) + "," + std::to_string(y);
			}
		}
		for (const Entity &u : gv.entities) {
			if (!u.is_alive() || is_building(u.type) || is_resource(u.type) || u.type == EntityType::bird1 || is_fauna(u.type))
				continue;
			int x = (int)u.x, y = (int)u.y;
			if (x < 0 || y < 0 || (unsigned)x >= gv.t.w || (unsigned)y >= gv.t.h) {
				err = "offmap";
				continue;
			}
			TileType tile = Terrain::tile_type(gv.t.tile_at((unsigned)x, (unsigned)y));
			bool water = is_water(tile) || tile == TileType::water_desert;
			if (is_boat(u.type) ? !water : water)
				err = "badterrain";
			for (const Entity &b : gv.entities) {
				if (!b.is_alive() || !is_building(b.type) || b.type == EntityType::farm)
					continue;
				int span = std::max(1, (int)entity_info.at((unsigned)b.type).size);
				int x0 = (int)b.x - span / 2, y0 = (int)b.y - span / 2;
				if (x >= x0 && y >= y0 && x < x0 + span && y < y0 + span)
					err = "inside";
			}
		}
		auto in_transit = [](EntityState st) {
			return st == EntityState::moving || st == EntityState::attack_follow || st == EntityState::build_follow;
		};
		for (const Entity &a : gv.entities) {
			if (!a.is_alive() || !is_unit(a.type) || a.type == EntityType::bird1 || is_fauna(a.type))
				continue;
			for (const Entity &b : gv.entities) {
				if (!b.is_alive() || !is_unit(b.type) || b.type == EntityType::bird1 || is_fauna(b.type) || !(a.ref < b.ref))
					continue;
				float dx = b.x - a.x, dy = b.y - a.y;
				// Moving units may pass through each other; require radius separation on stands and never allow exact stacking.
				float min_d = (in_transit(a.state) || in_transit(b.state)) ? 0.02f : 0.15f;
				if (dx * dx + dy * dy < min_d * min_d)
					err = "unit overlap xy " + std::to_string((int)a.x) + "," + std::to_string((int)a.y);
			}
		}
		ack(err.empty() ? "ok check" : "error " + err);
		return;
	}
	if (cmd == "players") {
		unsigned n = 0;
		in >> n;
		if (n < 1 || n > 8) {
			ack("error players");
			return;
		}
		sp_player_count = n + 1;
		sp_player_ui_count = n;
		ack("ok players");
		return;
	}
	if (cmd == "difficulty") {
		std::string arg;
		in >> arg;
		if (arg == "easiest" || arg == "0") sp_difficulty = 0;
		else if (arg == "easy" || arg == "1") sp_difficulty = 1;
		else if (arg == "moderate" || arg == "2") sp_difficulty = 2;
		else if (arg == "hard" || arg == "3") sp_difficulty = 3;
		else if (arg == "hardest" || arg == "4") sp_difficulty = 4;
		else {
			ack("error difficulty");
			return;
		}
		sp_scn.difficulty = sp_difficulty;
		sp_host_sync();
		ack("ok difficulty");
		return;
	}
	if (cmd == "hud") {
		std::string path = path_of("hud.txt");
		std::ostringstream out;
		ui::UICache &ui = PlaytestAccess::ui(e);
		out << "help " << ui.help() << "\n";
		out << "notice " << ui.notice() << "\n";
		for (const auto &btn : ui.buttons())
			out << "btn " << btn.name << " " << btn.x << " " << btn.y << " " << (btn.disabled ? 1 : 0) << "\n";
		write_text(path, out.str());
		ack("ok hud");
		return;
	}
	if (cmd == "hover" || cmd == "clickbtn") {
		std::string name;
		std::getline(in, name);
		if (!name.empty() && name[0] == ' ')
			name.erase(name.begin());
		std::string want = folded(name);
		const ui::UICache::HudButton *hit = nullptr;
		for (const auto &btn : PlaytestAccess::ui(e).buttons())
			if (folded(btn.name) == want)
				hit = &btn;
		if (!hit) {
			ack("error hud button " + name);
			return;
		}
		g.mx = hit->x + hit->w * 0.5f;
		g.my = hit->y + hit->h * 0.5f;
		g.mouse = true;
		if (cmd == "clickbtn") {
			g.down = true;
			g.click_frames = 3;
		} else {
			g.down = false;
			g.hover_frames = 3;
		}
		return;
	}
	if (cmd == "attack") {
		std::string kind = "unit";
		in >> kind;
		unsigned player = PlaytestAccess::cv(e).playerindex;
		ui::UICache &ui = PlaytestAccess::ui(e);
		GameView &gv = PlaytestAccess::gv(e);
		const Entity *vil = nullptr;
		for (const Entity &ent : gv.entities) {
			if (!ent.is_alive() || ent.playerid != player || !is_worker(ent.type) || ent.state != EntityState::alive)
				continue;
			if (!vil || ent.stats.hp > vil->stats.hp)
				vil = &ent;
		}
		if (!vil || !PlaytestAccess::client(e)) {
			ack("error attack");
			return;
		}
		const Entity *best = nullptr;
		float best_d = 1e9f;
		for (const Entity &ent : gv.entities) {
			if (!ent.is_alive() || ent.playerid == player || ent.playerid == 0)
				continue;
			if (kind == "building" ? !is_building(ent.type) : !is_unit(ent.type))
				continue;
			float dx = ent.x - vil->x, dy = ent.y - vil->y;
			float d = dx * dx + dy * dy;
			if (d < best_d) {
				best_d = d;
				best = &ent;
			}
		}
		if (!best) {
			ack("error attack missing");
			return;
		}
		g.confirm_tech = best->stats.hp;
		g.confirm_kind = "attack";
		g.confirming = true;
		g.attack_ref = best->ref;
		PlaytestAccess::client(e)->entity_infer(vil->ref, best->ref);
		g.waiting = true;
		g.wait_ready = false;
		g.wait_done = false;
		g.watching = false;
		g.wait_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(60000);
		return;
	}
	if (cmd == "side" || cmd == "gather") {
		std::string kind, side;
		in >> kind >> side;
		EntityType want = EntityType::berries;
		if (kind == "gold")
			want = EntityType::gold;
		else if (kind == "stone")
			want = EntityType::stone;
		else if (kind == "tree" || kind == "wood")
			want = EntityType::desert_tree1;
		else if (kind == "fish" || kind == "fish_shore")
			want = EntityType::fish_shore;
		else if (kind == "fish_tuna")
			want = EntityType::fish_tuna;
		else if (kind == "fish_salmon")
			want = EntityType::fish_salmon;
		else if (kind == "gazelle" || kind == "hunt")
			want = EntityType::gazelle;
		else if (kind != "berries" && kind != "berry") {
			ack("error gather kind");
			return;
		}
		unsigned player = PlaytestAccess::cv(e).playerindex;
		ui::UICache &ui = PlaytestAccess::ui(e);
		bool ok = ui.find_idle_villager(player);
		auto vil = ui.first_selected_worker();
		if (!ok || !vil || !PlaytestAccess::client(e)) {
			ack("error gather");
			return;
		}
		GameView &gv = PlaytestAccess::gv(e);
		const Entity *best = nullptr;
		float best_d = 1e9f;
		for (const Entity &ent : gv.entities) {
			if (!ent.is_alive())
				continue;
			if (is_tree(want) ? (!is_tree(ent.type) || is_stump(ent.type)) : ent.type != want)
				continue;
			float dx = ent.x - vil->x, dy = ent.y - vil->y;
			float d = dx * dx + dy * dy;
			if (d < best_d) {
				best_d = d;
				best = &ent;
			}
		}
		if (!best) {
			ack("error gather missing");
			return;
		}
		if (cmd == "side") {
			float sx = best->x, sy = best->y;
			if (side == "west")
				sx -= 1.f;
			else if (side == "east")
				sx += 1.f;
			else if (side == "north")
				sy -= 1.f;
			else if (side == "south")
				sy += 1.f;
			else {
				ack("error side");
				return;
			}
			PlaytestAccess::client(e)->entity_move(vil->ref, sx, sy);
			ack("ok side");
			return;
		}
		PlaytestAccess::client(e)->entity_infer(vil->ref, best->ref);
		ack("ok gather");
		return;
	}
	if (cmd == "fishcheck") {
		GameView &gv = PlaytestAccess::gv(e);
		unsigned shore = 0, tuna = 0, salmon = 0;
		for (const Entity &ent : gv.entities) {
			if (!ent.is_alive())
				continue;
			if (ent.type == EntityType::fish_shore) shore++;
			else if (ent.type == EntityType::fish_tuna) tuna++;
			else if (ent.type == EntityType::fish_salmon) salmon++;
		}
		if (!shore || (!tuna && !salmon))
			ack("error fishcheck shore=" + std::to_string(shore) + " tuna=" + std::to_string(tuna) + " salmon=" + std::to_string(salmon));
		else
			ack("ok fishcheck shore=" + std::to_string(shore) + " tuna=" + std::to_string(tuna) + " salmon=" + std::to_string(salmon));
		return;
	}
	if (cmd == "focus") {
		std::string kind;
		in >> kind;
		GameView &gv = PlaytestAccess::gv(e);
		ui::UICache &ui = PlaytestAccess::ui(e);
		unsigned me = PlaytestAccess::cv(e).playerindex;
		const Entity *found = nullptr;
		for (const Entity &ent : gv.entities) {
			if (!ent.is_alive() && !ent.is_harvestable_carcass())
				continue;
			if (kind == "fish_shore" && ent.type == EntityType::fish_shore) { found = &ent; break; }
			if (kind == "fish_deep" && (ent.type == EntityType::fish_tuna || ent.type == EntityType::fish_salmon)) { found = &ent; break; }
			if (kind == "farm" && ent.type == EntityType::farm && ent.playerid == me) { found = &ent; break; }
			if (kind == "gazelle" && ent.type == EntityType::gazelle) { found = &ent; break; }
			if (kind == "carcass" && ent.is_harvestable_carcass()) { found = &ent; break; }
			if (kind == "attacking" && ent.playerid == me && ent.state == EntityState::attack) { found = &ent; break; }
			if (auto t = type_named(kind); t && ent.type == *t && ent.playerid == me) { found = &ent; break; }
		}
		if (!found) {
			ack("error focus " + kind);
			return;
		}
		ui.focus_camera(*found);
		if (kind != "attacking")
			ui.try_select(found->type, found->playerid);
		ack("ok focus " + kind + " food=" + std::to_string(found->food_left));
		return;
	}
	if (cmd == "joinbuild") {
		GameView &gv = PlaytestAccess::gv(e);
		unsigned me = PlaytestAccess::cv(e).playerindex;
		const Entity *site = nullptr;
		for (const Entity &ent : gv.entities) {
			if (ent.is_alive() && ent.playerid == me && is_building(ent.type) && (!ent.built || ent.stats.hp < ent.stats.maxhp)) {
				site = &ent;
				break;
			}
		}
		if (!site || !PlaytestAccess::client(e)) {
			ack("error joinbuild no_site");
			return;
		}
		unsigned sent = 0;
		for (const Entity &ent : gv.entities) {
			if (ent.is_alive() && ent.playerid == me && is_worker(ent.type)) {
				PlaytestAccess::client(e)->entity_infer(ent.ref, site->ref);
				sent++;
			}
		}
		ack("ok joinbuild sent=" + std::to_string(sent));
		return;
	}
	if (cmd == "farmcheck") {
		GameView &gv = PlaytestAccess::gv(e);
		unsigned me = PlaytestAccess::cv(e).playerindex;
		const Entity *farm = nullptr;
		for (const Entity &ent : gv.entities) {
			if (ent.is_alive() && ent.playerid == me && ent.type == EntityType::farm) {
				farm = &ent;
				break;
			}
		}
		if (!farm) {
			ack("error farmcheck missing");
			return;
		}
		unsigned farmers = 0;
		for (const Entity &ent : gv.entities) {
			if (ent.is_alive() && ent.playerid == me && ent.type == EntityType::worker_berries
				&& (ent.state == EntityState::attack || ent.state == EntityState::attack_follow))
				farmers++;
		}
		ack("ok farmcheck built=" + std::to_string(farm->built ? 1 : 0) + " food=" + std::to_string(farm->food_left) + " farmers=" + std::to_string(farmers));
		return;
	}
	if (cmd == "farmassignall") {
		GameView &gv = PlaytestAccess::gv(e);
		unsigned me = PlaytestAccess::cv(e).playerindex;
		const Entity *farm = nullptr;
		for (const Entity &ent : gv.entities) {
			if (ent.is_alive() && ent.playerid == me && ent.type == EntityType::farm && ent.built) {
				farm = &ent;
				break;
			}
		}
		if (!farm || !PlaytestAccess::client(e)) {
			ack("error farmassignall");
			return;
		}
		for (const Entity &ent : gv.entities) {
			if (ent.is_alive() && ent.playerid == me && is_worker(ent.type))
				PlaytestAccess::client(e)->entity_infer(ent.ref, farm->ref);
		}
		ack("ok farmassignall");
		return;
	}
	if (cmd == "multibuildcheck") {
		GameView &gv = PlaytestAccess::gv(e);
		unsigned me = PlaytestAccess::cv(e).playerindex;
		const Entity *site = nullptr;
		for (const Entity &ent : gv.entities) {
			if (ent.is_alive() && ent.playerid == me && is_building(ent.type) && !ent.built) {
				site = &ent;
				break;
			}
		}
		if (!site) {
			ack("error multibuildcheck no_site");
			return;
		}
		unsigned builders = 0;
		for (const Entity &ent : gv.entities) {
			if (ent.is_alive() && ent.playerid == me && is_worker(ent.type)
				&& (ent.state == EntityState::build || ent.state == EntityState::build_follow))
				builders++;
		}
		ack(builders >= 2 ? "ok multibuildcheck builders=" + std::to_string(builders)
			: "error multibuildcheck builders=" + std::to_string(builders));
		return;
	}
	if (cmd == "attack_as") {
		std::string unit_name, kind = "unit";
		in >> unit_name >> kind;
		auto ut = type_named(unit_name);
		if (!ut) {
			ack("error attack_as unit " + unit_name);
			return;
		}
		unsigned player = PlaytestAccess::cv(e).playerindex;
		GameView &gv = PlaytestAccess::gv(e);
		const Entity *actor = nullptr;
		for (const Entity &ent : gv.entities) {
			if (ent.is_alive() && ent.playerid == player && ent.type == *ut) {
				actor = &ent;
				break;
			}
		}
		if (!actor || !PlaytestAccess::client(e)) {
			ack("error attack_as missing " + unit_name);
			return;
		}
		const Entity *best = nullptr;
		float best_d = 1e9f;
		for (const Entity &ent : gv.entities) {
			if (!ent.is_alive() || ent.ref == actor->ref)
				continue;
			if (kind == "heal") {
				if (ent.playerid != player || is_building(ent.type) || is_resource(ent.type) || ent.stats.hp >= ent.stats.maxhp)
					continue;
			} else {
				if (ent.playerid == player || ent.playerid == 0)
					continue;
				if (kind == "building" ? !is_building(ent.type) : !is_unit(ent.type))
					continue;
			}
			float dx = ent.x - actor->x, dy = ent.y - actor->y;
			float d = dx * dx + dy * dy;
			if (d < best_d) {
				best_d = d;
				best = &ent;
			}
		}
		if (!best) {
			ack("error attack_as target");
			return;
		}
		g.confirm_tech = best->stats.hp;
		g.confirm_kind = (kind == "convert" || kind == "heal") ? kind : "attack";
		g.confirming = true;
		g.attack_ref = best->ref;
		PlaytestAccess::client(e)->entity_infer(actor->ref, best->ref);
		g.waiting = true;
		g.wait_ready = false;
		g.wait_done = false;
		g.watching = false;
		g.wait_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(60000);
		return;
	}
	if (cmd == "fogcheck") {
		std::string mode;
		unsigned want = 0;
		in >> mode >> want;
		const auto &fg = PlaytestAccess::ui(e).fog_grid();
		unsigned unexp = 0, fog = 0, vis = 0;
		for (uint8_t v : fg) {
			if (v == 0) ++unexp;
			else if (v == 1) ++fog;
			else ++vis;
		}
		bool ok = !fg.empty();
		if (mode == "unexp_gt") ok = ok && unexp > want;
		else if (mode == "unexp_eq") ok = ok && unexp == want;
		else if (mode == "vis_gt") ok = ok && vis > want;
		else if (mode == "all_vis") ok = ok && unexp == 0 && fog == 0 && vis == fg.size();
		std::string msg = "fogcheck unexp=" + std::to_string(unexp) + " fog=" + std::to_string(fog) + " vis=" + std::to_string(vis);
		ack((ok ? "ok " : "error ") + msg);
		return;
	}
	if (cmd == "rescheck") {
		std::string kind, mode;
		unsigned want = 0;
		in >> kind >> mode >> want;
		GameView &gv = PlaytestAccess::gv(e);
		unsigned count = 0, min_val = 999999u, max_val = 0;
		for (const Entity &ent : gv.entities) {
			if (!ent.is_alive())
				continue;
			bool match = false;
			unsigned val = ent.stats.hp;
			if (kind == "berries") match = ent.type == EntityType::berries;
			else if (kind == "gold") match = ent.type == EntityType::gold;
			else if (kind == "stone") match = ent.type == EntityType::stone;
			else if (kind == "fish") { match = is_fish(ent.type); val = ent.food_left; }
			if (!match)
				continue;
			++count;
			min_val = std::min(min_val, val);
			max_val = std::max(max_val, val);
		}
		if (!count) min_val = 0;
		bool ok = true;
		if (mode == "min_lt") ok = count > 0 && min_val < want;
		else if (mode == "count_lt") ok = count < want;
		std::string msg = "rescheck " + kind + " count=" + std::to_string(count) + " min=" + std::to_string(min_val) + " max=" + std::to_string(max_val);
		ack((ok ? "ok " : "error ") + msg);
		return;
	}
	if (cmd == "music") {
		std::string op;
		in >> op;
		if (op == "next")
			PlaytestAccess::sfx(e).next_music_track();
		ack("ok music " + std::to_string(PlaytestAccess::sfx(e).music_track()) + " " + std::to_string(PlaytestAccess::sfx(e).music_track_count()));
		return;
	}
	if (cmd == "quit") {
		SDL_Event ev{};
		ev.type = SDL_EVENT_QUIT;
		SDL_PushEvent(&ev);
		ack("ok quit");
		return;
	}
	ack("error unknown");
}

} // namespace

bool playtest_enabled() {
	const char *dir = std::getenv("AOE_PLAYTEST_DIR");
	return dir && dir[0];
}

void playtest_before_frame(Engine &e) {
	if (!playtest_enabled())
		return;
	if (g.dir.empty()) {
		g.dir = std::getenv("AOE_PLAYTEST_DIR");
		std::setvbuf(stdout, nullptr, _IONBF, 0);
		std::setvbuf(stderr, nullptr, _IONBF, 0);
		write_text(path_of("ready"), "1\n");
	}

	if (g.click_frames > 0) {
		g.click_frames--;
		if (g.click_frames == 1)
			g.down = false;
		if (g.click_frames == 0) {
			const MenuInfo *mi = HasMenuInfo(PlaytestAccess::menu(e));
			if (mi && mi->menu)
				mi->menu->mouse_up((int)g.mx, (int)g.my);
			ack("ok click");
		}
	}
	if (g.hover_frames > 0) {
		g.hover_frames--;
		if (g.hover_frames == 0)
			ack("ok hover " + PlaytestAccess::ui(e).help());
	}

	if (!g.pending.empty() && PlaytestAccess::assets_good(e)) {
		std::string line = g.pending;
		g.pending.clear();
		g.waiting = false;
		run_cmd(e, line);
		return;
	}
	if (!g.pending.empty() && std::chrono::steady_clock::now() >= g.wait_until) {
		g.pending.clear();
		g.waiting = false;
		ack("error assets");
		return;
	}

	finish_wait(e);
	if (g.waiting || g.click_frames > 0 || g.shot)
		return;

	std::string line;
	if (read_cmd(line)) {
		std::fprintf(stderr, "[playtest] cmd: %s\n", line.c_str());
		run_cmd(e, line);
	}
}

void playtest_apply_mouse() {
	if (!playtest_enabled() || !g.mouse)
		return;
	ImGuiIO &io = ImGui::GetIO();
	io.AddMousePosEvent(g.mx, g.my);
	io.AddMouseButtonEvent(0, g.down);
}

void playtest_after_frame(Engine &e) {
	(void)e;
	if (!playtest_enabled() || !g.shot)
		return;
	bool ok = save_ppm(g.shot_path);
	g.shot = false;
	ack(ok ? "ok shot" : "error shot");
}

}
