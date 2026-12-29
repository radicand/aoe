#include "../engine.hpp"

#include <cstdint>

#include <iostream>
#include <fstream>
#include <string>

#include "ini.hpp"

#include "../debug.hpp"
#include "../playtest.hpp"

#define DEFAULT_GAME_DIR "C:\\Program Files (x86)\\Microsoft Games\\Age of Empires"

namespace aoe {

Config::Config(Engine &e) : Config(e, "") {}

Config::Config(Engine &e, const std::string &s)
	: e(e), path(s),
#if _WIN32
	game_dir(DEFAULT_GAME_DIR),
#else
	game_dir(),
#endif
	username()
	, autostart(false), music_volume(0.3), sfx_volume(0.7)
{
}

Config::~Config() {
	if (!path.empty())
		save(path);
}

void Config::reset() {
	path.clear();
	game_dir.clear();
	autostart = false;
	music_volume = sfx_volume = 1.0;
}

ipStatus Config::load(const std::string &path) {
	ZoneScoped;
	IniParser ini(path.c_str());
	if (!ini.exists()) {
		perror(path.c_str());
		return ipStatus::not_found;
	}

	ini.try_get("legacy", "game_directory", game_dir);
#if _WIN32
	if (game_dir == "") {
		// try to autodetect
		game_dir = DEFAULT_GAME_DIR;
	}
#endif

	autostart = ini.get_or_default("", "autostart", false);
	ini.try_get("", "username", username);

	const char *mp_sec = "multiplayer";
	ini.try_get(mp_sec, "last_host", last_host);
	double lp = (double)last_port;
	if (ini.try_get(mp_sec, "last_port", lp) == ipStatus::ok && lp >= 1.0 && lp <= 65535.0)
		last_port = (uint16_t)lp;
	upnp_enabled = ini.get_or_default(mp_sec, "upnp_enabled", true);
	ini.try_get(mp_sec, "signaling_broker", signaling_broker);
	ini.try_get(mp_sec, "stun_server", stun_server);
	ini.try_get(mp_sec, "turn_server", turn_server);


	const char *section = "audio";
	Audio &sfx = e.sfx;

	ini.try_clamp(section, "music_volume", music_volume, 0.0, 1.0);
	ini.try_clamp(section, "sounds_volume", sfx_volume, 0.0, 1.0);
	sfx.play_taunts = ini.get_or_default(section, "play_taunts", sfx.play_taunts);

	auto load_jukebox = [&](const char *key, MusicId id) {
		std::string val;
		if (ini.try_get(section, key, val) == ipStatus::ok && !val.empty())
			sfx.jukebox[id] = val;
	};
	load_jukebox("music_main_menu", MusicId::menu);
	load_jukebox("music_victory", MusicId::success);
	load_jukebox("music_defeat", MusicId::fail);
	load_jukebox("music_gameplay", MusicId::game);

	sfx.load(ini);

	section = "font";

#define fnt_load(key, f) do {if (ini.try_clamp(section, key, v, pt_min, pt_max) == ipStatus::ok) fnt.f.pt = v; } while(0)

	double v;
	fnt_load("default_pt", arial);
	fnt_load("title_pt", copper2);
	fnt_load("heading_pt", copper);
	ini.try_get(section, "default_path", fnt.arial.path);
	ini.try_get(section, "title_path", fnt.copper2.path);
	ini.try_get(section, "heading_path", fnt.copper.path);
	e.font_scaling = ini.get_or_default(section, "font_scaling", e.font_scaling);

	return ipStatus::ok;
}

void Config::save(const std::string &path) {
	ZoneScoped;
	if (playtest_enabled())
		return;
	IniParser ini(NULL);

	ini.add_cache("legacy", "game_directory", game_dir);
	ini.add_cache("", "autostart", autostart);
	ini.add_cache("", "username", username);

	const char *mp_sec = "multiplayer";
	ini.add_cache(mp_sec, "last_host", last_host);
	ini.add_cache(mp_sec, "last_port", std::to_string((unsigned)last_port));
	ini.add_cache(mp_sec, "upnp_enabled", upnp_enabled);
	ini.add_cache(mp_sec, "signaling_broker", signaling_broker);
	ini.add_cache(mp_sec, "stun_server", stun_server);
	ini.add_cache(mp_sec, "turn_server", turn_server);

	const char *section = "audio";
	Audio &sfx = e.sfx;

	ini.add_cache(section, "music_enabled", sfx.is_enabled_music());
	ini.add_cache(section, "sounds_enabled", sfx.is_enabled_sound());
	ini.add_cache(section, "play_taunts", sfx.play_taunts);

	ini.add_cache(section, "music_volume", sfx.get_music_volume(), 2);
	ini.add_cache(section, "sounds_volume", sfx.get_sound_volume(), 2);

	auto save_jukebox = [&](const char *key, MusicId id) {
		auto it = sfx.jukebox.find(id);
		if (it != sfx.jukebox.end() && !it->second.empty())
			ini.add_cache(section, key, it->second);
	};
	save_jukebox("music_main_menu", MusicId::menu);
	save_jukebox("music_victory", MusicId::success);
	save_jukebox("music_defeat", MusicId::fail);
	save_jukebox("music_gameplay", MusicId::game);

	section = "font";

	ini.add_cache(section, "default_pt", fnt.arial.pt, 1);
	ini.add_cache(section, "default_path", fnt.arial.path);
	ini.add_cache(section, "title_pt", fnt.copper2.pt, 1);
	ini.add_cache(section, "title_path", fnt.copper2.path);
	ini.add_cache(section, "heading_pt", fnt.copper.pt, 1);
	ini.add_cache(section, "heading_path", fnt.copper.path);
	ini.add_cache(section, "font_scaling", e.font_scaling);

	ini.write_file(path.c_str());
}

}
