#pragma once

#include "net/net.hpp"
#include "net/nat.hpp"
#include "net/lan_discovery.hpp"

#include "async.hpp"
#include "engine/audio.hpp"
#include "engine/sdl.hpp"
#include "game.hpp"
#include "server.hpp"
#include "ui.hpp"
#include "engine/keyctl.hpp"

#include "ctpl_stl.hpp"

#include "debug.hpp"
#include "engine/assets.hpp"
#include "engine/font.hpp"
#include "engine/ini.hpp"
#include "engine/menu.hpp"

#include <atomic>
#include <queue>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <condition_variable>

namespace aoe {

class Engine;
class WebRtcHost;

struct ChatEntry final {
	std::string sender;
	std::string text;
	ChatChannel channel = ChatChannel::all;
	uint8_t player_color = 0; // 0 = system/gold, 1..8 = player color index
	double received_at = 0.0;
};

class Config final {
	Engine &e;
public:
	std::string path, game_dir, username;
	std::string last_host;
	uint16_t last_port = 32768;
	std::string signaling_broker = "wss://broker.emqx.io:8084/mqtt";
	std::string stun_server = "stun:stun.l.google.com:19302";
	std::string turn_server;
	bool upnp_enabled = true;
	bool autostart;
	double music_volume, sfx_volume;

	static constexpr uint32_t magic = 0x06ce09f6;

	Config(Engine&);
	Config(Engine&, const std::string&);
	~Config();

	void reset();

	ipStatus load(const std::string&);
	void save(const std::string&);
};

enum class EngineAsyncTask {
	server_started = 1 << 0,
	client_connected = 1 << 1,
	game_stopped = 1 << 2,
	multiplayer_started = 1 << 3,
	set_username = 1 << 5,
	player_mod = 1 << 6,
	new_game_data = 1 << 7,
};

class EngineView;

extern MenuState next_menu_state;

// TODO make engine view that wraps eng and m_eng magic
// TODO split async?
// TODO split ui
class Engine final {
	Net net;

	bool show_demo, show_debug, font_scaling;
	int connection_mode;
	unsigned short connection_port;
	char connection_host[256]; // 253 according to https://web.archive.org/web/20190518124533/https://devblogs.microsoft.com/oldnewthing/?p=7873
	MenuState menu_state;

	// multiplayer_host
	bool multiplayer_ready;
	bool m_show_menubar;

	// multiplayer connection & NAT traversal state
	int mp_tab = 0; // 0 = Online (Room Code / P2P), 1 = Direct TCP/IP & LAN
	bool upnp_enabled = true;
	char room_code_input[64] = "";
	std::string active_room_code;
	std::string local_ipv4_cached;
	NatMapper nat_mapper;
	LanBeacon lan_beacon;
	LanBrowser lan_browser;
	std::unique_ptr<WebRtcHost> webrtc_host;
	std::thread server_thread;

	std::string chat_line;
	std::deque<std::string> chat;
	std::deque<ChatEntry> chat_entries;
	ChatChannel chat_channel = ChatChannel::all;
	std::mutex m, m_async, m_ui, m_bg_threads;
	std::vector<std::thread> bg_threads;
	std::atomic<bool> shutting_down{ false };
	std::unique_ptr<IServer> server;
	std::unique_ptr<IClient> client;
	std::condition_variable cv_server_start;
	ctpl::thread_pool tp;

	IdPool<UI_Task> ui_tasks;
	int ui_mod_id;
	std::queue<ui::Popup> popups, popups_async;
	IdPoolRef tsk_start_server;
	std::queue<std::string> chat_async;
	std::queue<ChatEntry> chat_entries_async;

	unsigned async_tasks;
	std::atomic<bool> running;

	bool scroll_to_bottom;

	std::string username;
	std::string username_async;

	NetPlayerControl playermod_async;

	ImGui::FileBrowser fd, fd2;
public:
	Audio sfx;
private:
	int music_id;
	bool music_on;
	float music_volume;
	bool sfx_on;
	float sfx_volume;

	std::string game_dir;

	Debug debug;
	Config cfg;

	SDL *sdl;
	bool is_fullscreen;
#if _WIN32
	bool is_clipped;
#endif
	std::unique_ptr<gfx::GL> m_gl;

	std::unique_ptr<Assets> assets;
	std::unique_ptr<Assets> assets_async;
	bool assets_good;
	// TODO move this to a game class or smth
	bool show_chat;
	bool show_chat_history = false;
	bool chat_focus = false;
	bool suppress_enter_up = false;
	bool m_show_achievements;
	bool show_timeline;
	bool show_diplomacy;

	GLuint vbo;
	int vsync_mode, vsync_idx;

	float cam_x, cam_y;
	static constexpr float cam_speed = 400.0f;

	static constexpr float autosave_seconds = 5 * 60.0f;
	float autosave_timer = 0.0f;
	std::vector<uint8_t> view_async, view_pending; // camera and such of the game that is being loaded
	std::vector<SaveInfo> saves;
	std::string save_name, save_error;
	std::string save_title, title_async; // chosen by the player for this match, empty if there is none
	std::string save_deleting; // file that the player has to confirm

	GameView gv;
	int tw, th;
	ClientView cv;

	float player_tbl_y;
	ui::UICache ui;

	friend Debug;
	friend Config;
	friend EngineView;
	friend ui::UICache;
	friend struct PlaytestAccess;
public:
	GLuint texture1;
	ImTextureID tex1;

	Engine();
	~Engine();

	int mainloop();

	gfx::GL &gl();
	Assets &gamedata() { return *assets.get(); }
	void start_singleplayer_game();
	/**
	 * Save the running single player game. There is only one save of each match, so this replaces the last one.
	 * An empty title keeps the one that the player has chosen. Tells the player how it went and returns whether it worked.
	 */
	bool save_game(const std::string &title="", bool automatic=false);
	void load_game(const std::string &file);
	bool can_save() const noexcept;
private:
	void run_singleplayer_game(const std::string &file);
	SaveInfo describe_game();
	void show_save_dialog(bool open);
	void show_saved_games();

	static constexpr float frame_height = 0.9f, player_height = 0.55f, frame_margin = 0.075f;

	void cfg_init();

	void key_tapped(SDL &sdl, GameKey k);
	void eventloop(SDL&, gfx::GLprogram&, GLuint);

	void kbp_game(GameKey k);
	void kbp_down(GameKey k);

	void idle();
	void idle_async();
	void idle_game();

	void goto_menu(MenuState);

	void cam_reset();

	void verify_game_data(const std::string &path);
	void set_game_data();

	void display(gfx::GLprogram &prog, GLuint vao);
	void display_ui_tasks();
	void show_init();
	void show_gameover();

	void show_singleplayer_host();

	void multiplayer_set_localhost();
	void show_multiplayer_menu();
	// TODO extract as HUD
	void show_multiplayer_host();
	void show_multiplayer_settings();
	void show_mph_cfg(ui::Frame&);
	void show_mph_chat(ui::Frame&);
	void show_chat_line(ui::Frame&);
	void submit_chat_line(bool close_after);
	void show_chat_overlay(float menubar_left, float menubar_bottom, float scale);
	void show_ingame_chat_ui(float menubar_left, float menubar_bottom, float scale);

	void quit_game(MenuState next);

	void show_multiplayer_achievements();
	void show_multiplayer_diplomacy();
	bool show_achievements(ui::Frame&, bool bkg=false);

	void show_general_settings();
	void show_menubar();

	void start_server(uint16_t port, bool enable_online_p2p = false);
	void stop_server();
	void stop_server_now(IdPoolRef ref=invalid_ref);

	void start_client(const char *host, uint16_t port);
	void start_client_now(const char *host, uint16_t port, UI_TaskInfo &info);
	void join_online_room(const std::string &room_code);

	void reserve_threads(int n);
	void track_bg_thread(std::thread &&t);
	void join_bg_threads();

public:
	void trigger_async_flags(unsigned f);
	void trigger_async_flags(EngineAsyncTask t) { trigger_async_flags((unsigned)t); }

	void open_help();
private:
	void goto_multiplayer_menu();
	void start_multiplayer_game();

	void set_background(io::DrsId);

	void draw_background_border();
	void guess_font_paths();

	bool locked_settings() const noexcept;
	bool capture_keys() const noexcept;

	ImVec2 tilepos(float x, float y, float left=0, float top=0, int h=0);
	/** Screen position of a point on the map, where tile x,y covers [x,x+1) by [y,y+1). */
	ImVec2 mappos(float x, float y, float left=0, float top=0, int h=0);
public:
	void push_error(const char *func, const std::string &msg);
	void push_error(const std::string &msg);
	void push_error(const char *func, SocketError &err);

	// API for asynchronous tasks
	UI_TaskInfo ui_async(const std::string &title, const std::string &desc, unsigned steps, TaskFlags flags=TaskFlags::all);
	bool ui_async_stop(IdPoolRef);
	bool ui_async_stop(UI_TaskInfo &tsk) { return ui_async_stop(tsk.get_ref()); }

	void ui_async_set_desc(UI_TaskInfo &info, const std::string &s);
	void ui_async_set_total(UI_TaskInfo &info, unsigned total);
	void ui_async_next(UI_TaskInfo &info);
	void ui_async_next(UI_TaskInfo &info, const std::string &s);

	void trigger_server_started();
	void trigger_client_connected();
	void trigger_multiplayer_stop();
	void trigger_username(const std::string&);
	void trigger_playermod(const NetPlayerControl&);

	bool is_hosting();

	void add_chat_text(const std::string &s);
	void add_chat_entry(const std::string &sender, const std::string &text, ChatChannel ch, uint8_t player_color);

	std::string txt(StrId id);
};

extern Engine *eng;
extern std::mutex m_eng;

class EngineView final {
	std::unique_lock<std::mutex> lk;
public:
	EngineView();

	void trigger_async_flags(EngineAsyncTask t);
	void goto_menu(MenuState ms);
	void play_sfx(SfxId id, int loops=0);
	void play_world_sfx(SfxId id, float wx, float wy, unsigned owner_pid);
};

}
