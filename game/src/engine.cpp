// NOTE this header must be included before any OpenGL headers
#include "engine/gfx.hpp"
#include "engine.hpp"
#include "playtest.hpp"

// TODO reorder includes
#include "../legacy/legacy.hpp"
#include "engine/audio.hpp"
#include "engine/native_assets.hpp"
#include "engine/sdl.hpp"
#include "net/webrtc_transport.hpp"
#include "string.hpp"

#include "ui/fullscreenmenu.hpp"

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_opengl3.h>

#if defined(IMGUI_IMPL_OPENGL_ES2)
#include <SDL3/SDL_opengles2.h>
#else
#include <SDL3/SDL_opengl.h>
#endif

#include "ui/imgui_user.hpp"

#include <cstdio>
#include <cstddef>
#include <cstdint>

#include <mutex>
#include <memory>

#include <fstream>
#include <stdexcept>
#include <string>
#include <chrono>
#include <future>
#include <thread>

#include "debug.hpp"

#pragma clang diagnostic ignored "-Wswitch"

namespace aoe {

Engine *eng;
std::mutex m_eng;

unsigned sp_player_count = 5, sp_player_ui_count = sp_player_count - 1;
std::array<PlayerSetting, max_legacy_players> sp_players;
ScenarioSettings sp_scn;

MenuState next_menu_state = MenuState::init;

Engine::Engine()
	: net(), show_demo(false), show_debug(false), font_scaling(true)
	, connection_mode(0), connection_port(32768), connection_host("")
	, menu_state(MenuState::init)
	, multiplayer_ready(false), m_show_menubar(false)
	, chat_line(), chat(), server()
	, tp(2), ui_tasks(), ui_mod_id(), popups(), popups_async()
	, tsk_start_server{ invalid_ref }, chat_async(), async_tasks(0)
	, running(false), scroll_to_bottom(false), username(), fd(ImGuiFileBrowserFlags_CloseOnEsc), fd2(ImGuiFileBrowserFlags_CloseOnEsc | ImGuiFileBrowserFlags_SelectDirectory)
	, sfx(), music_id(0), music_on(true), music_volume(100.0f), sfx_on(true), sfx_volume(100.0f), game_dir()
	, debug()
	, cfg(*this, "config.ini"), sdl(nullptr), is_fullscreen(false)
#if _WIN32
	, is_clipped(false)
#endif
	, m_gl(nullptr), assets(), assets_good(false)
	, show_chat(false), m_show_achievements(false), show_timeline(false), show_diplomacy(false)
	, vbo(0), vsync_mode(0), vsync_idx(0)
	, cam_x(0), cam_y(0), gv(), tw(0), th(0), cv()
	, player_tbl_y(0), ui()
	, texture1(0), tex1(0)
{
	ZoneScoped;
	std::lock_guard<std::mutex> lk(m_eng);
	if (eng)
		throw std::runtime_error("there can be only one");

	eng = this;
	sfx.open(4096);
	if (playtest_enabled()) {
		sfx.set_enable_music(false);
		sfx.set_enable_sound(false);
		music_on = false;
		sfx_on = false;
	}
}

void Engine::track_bg_thread(std::thread &&t) {
	std::lock_guard<std::mutex> lk(m_bg_threads);
	bg_threads.push_back(std::move(t));
}

void Engine::join_bg_threads() {
	std::vector<std::thread> threads;
	for (;;) {
		{
			std::lock_guard<std::mutex> lk(m_bg_threads);
			if (bg_threads.empty())
				break;
			threads.swap(bg_threads);
		}
		for (std::thread &t : threads) {
			if (t.joinable()) {
				if (t.get_id() == std::this_thread::get_id())
					t.detach();
				else
					t.join();
			}
		}
		threads.clear();
	}
}

Engine::~Engine() {
	ZoneScoped;
	{
		std::lock_guard<std::mutex> lk(m_eng);
		assert(eng);
		eng = nullptr;
	}

	shutting_down.store(true, std::memory_order_release);
	running = false;
	lan_browser.stop();
	lan_beacon.stop();
	nat_mapper.stop_and_unmap();
	std::unique_ptr<WebRtcHost> old_webrtc;
	{
		std::lock_guard<std::mutex> lk(m);
		old_webrtc = std::move(webrtc_host);
		if (client)
			client->stop();
		if (server)
			server->close();
	}
	if (old_webrtc)
		old_webrtc->stop();
	join_bg_threads();
	stop_server_now();
	{
		std::lock_guard<std::mutex> lk(m);
		client.reset();
	}
	{
		std::lock_guard<std::mutex> lk(m_async);
		assets_async.reset();
	}
	assets.reset();
	sfx.shutdown();

	// update config
	cfg.username = username;
	cfg.last_host = connection_host;
	cfg.last_port = connection_port;
	cfg.upnp_enabled = upnp_enabled;
}

gfx::GL &Engine::gl() {
	assert(m_gl.get());
	return *m_gl.get();
}

using namespace aoe::ui;

static const std::vector<std::string> vsync_modes{ "Disabled", "Enabled", "Adaptive" };

void Engine::show_general_settings() {
	ZoneScoped;
	int vsync_mode_old = sdl->gl_context.get_vsync();

	switch (vsync_mode_old) {
	case -1: vsync_idx = 2; break;
	case 1: vsync_idx = 1; break;
	default: vsync_idx = 0; break; // 0 and everything else
	}

	combo("VSync", vsync_idx, vsync_modes);

	switch (vsync_idx) {
	case 0: vsync_mode = 0; break;
	case 2: vsync_mode = -1; break;
	default: vsync_mode = 1; break;
	}

	if (vsync_mode != vsync_mode_old)
		sdl->gl_context.set_vsync(vsync_mode);

	music_on = sfx.is_enabled_music();
	if (chkbox("Music enabled", music_on))
		sfx.set_enable_music(music_on);

	const float scale = 100.0;

	music_volume = sfx.get_music_volume() * scale;
	if (ImGui::SliderFloat("Music volume", &music_volume, 0, scale))
		sfx.set_music_volume(music_volume / scale);

	sfx_on = sfx.is_enabled_sound();
	if (chkbox("Sound effects enabled", sfx_on))
		sfx.set_enable_sound(sfx_on);

	sfx_volume = sfx.get_sound_volume() * scale;
	if (ImGui::SliderFloat("Sfx volume", &sfx_volume, 0, scale))
		sfx.set_sound_volume(sfx_volume / scale);

	chkbox("Play chat taunts", sfx.play_taunts);
	chkbox("Autostart", cfg.autostart);
	chkbox("UI scaling", font_scaling);
}

void Engine::show_menubar() {
	ZoneScoped;
	if (!m_show_menubar)
		return;

	MenuBar m;

	if (!m)
		return;

	{
		Menu mf;
		if (mf.begin("File")) {
			{
				Menu ms;

				if (ms.begin("Settings"))
					show_general_settings();
			}

			if (mf.item("Quit"))
				throw 0;
		}
	}

	{
		Menu mv;
		if (mv.begin("View")) {
			mv.chkbox("Demo window", show_demo);
			mv.chkbox("Debug stuff", show_debug);

			bool v = is_fullscreen = sdl->window.is_fullscreen();

			mv.chkbox("Fullscreen", is_fullscreen);

			if (v != is_fullscreen)
				sdl->window.set_fullscreen(is_fullscreen);

#if _WIN32
			v = is_clipped = sdl->window.is_clipped;
			mv.chkbox("Grap mouse", is_clipped);

			if (v != is_clipped)
				sdl->window.set_clipping(is_clipped);
#endif
		}
	}
}

/** Load and validate game assets. */
void Engine::verify_game_data(const std::string &path) {
	if (path.empty())
		return;

	assets_good = false;

	if (!fnt.loaded()) {
		font_scaling = false;
		return;
	}

	if (shutting_down.load(std::memory_order_acquire))
		return;

	std::thread t([this](const char *func, std::string path) {
		ZoneScoped;
		using namespace io;

		try {
			auto loaded = std::make_unique<Assets>(*this, path);
			if (shutting_down.load(std::memory_order_acquire))
				return;
			{
				std::lock_guard<std::mutex> lock(m_async);
				assets_async = std::move(loaded);
				async_tasks |= (unsigned)EngineAsyncTask::new_game_data;
			}
		} catch (std::ios_base::failure &e) {
			const char *what = "missing or invalid data";
			if (!path.empty() && path[0] == '/') {
#if _WIN32
				what = "missing data. Game directory looks like a Unix path. Make sure to specify a proper Windows path";
#else
				what = "missing data. Make sure the mount volume is mounted properly";
#endif
			}

			push_error(func, std::string("Game data verification failed: ") + what);
		} catch (std::exception &e) {
			push_error(func, std::string("Game data verification failed: ") + e.what());
		}
	}, __func__, path);

	track_bg_thread(std::move(t));
}

void Engine::start_singleplayer_game() {
	run_singleplayer_game("");
}

void Engine::load_game(const std::string &file) {
	run_singleplayer_game(file);
}

/** Start a new game, or continue the saved game in \a file. */
void Engine::run_singleplayer_game(const std::string &file) {
	if (shutting_down.load(std::memory_order_acquire))
		return;

	std::thread t([this, file](const char *func) {
		ZoneScoped;
		using namespace io;

		try {
			ZoneScopedN("starting single player game");
			UI_TaskInfo info(ui_async(file.empty() ? "Starting single player game" : "Loading saved game", "Initializing player settings", file.empty() ? 5 : 2));

			std::unique_ptr<LocalClient> lc_guard = std::make_unique<LocalClient>();
			LocalClient *lc = lc_guard.get();
			SaveData data;
			if (file.empty()) {
				sp_prepare_start();
			} else {
				data = save_read(file);
				lc->load(data);
			}
			{
				lock lk(m_async);
				view_async = std::move(data.view);
				title_async = chosen_title(data.info);
			}
			{
				lock lk(m);
				if (shutting_down.load(std::memory_order_acquire))
					return;
				assert(!client || !client->connected());
				client.reset(lc_guard.release());
			}

			if (shutting_down.load(std::memory_order_acquire))
				return;
			lc->event_loop(sp_scn, info);
		} catch (std::exception &e) {
			if (file.empty())
				push_error(func, std::string("Failed to start game: ") + e.what());
			else
				push_error(std::string("This game can't be loaded: ") + e.what());
		}
	}, __func__);

	track_bg_thread(std::move(t));
}

using namespace gfx;

void Engine::display(gfx::GLprogram &prog, GLuint vao) {
	ZoneScoped;

	GLCHK;
	GL::clearColor(0, 0, 0, 1);

	if (menu_state != MenuState::multiplayer_game && menu_state != MenuState::singleplayer_game) {
		// bind textures on corresponding texture units
		GL::bind2d(0, texture1);

		prog.use();
		prog.setUniform("texture1", 0);

		glBindVertexArray(vao);
		glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
		GLCHK;
	}

	GLCHK;
	ImGuiIO &io = ImGui::GetIO();
	io.FontGlobalScale = 1.0f / SDL::fnt_scale;
	if (font_scaling)
		io.FontGlobalScale = std::max(io.FontGlobalScale, io.DisplaySize.y / SDL::max_h);

	ui.idle(*this);
	show_menubar();

	const MenuInfo *mi = HasMenuInfo(menu_state);

	if (mi && mi->menu && assets) {
		FullscreenMenu &mm = *mi->menu;
		if (mm.menuState == menu_state)
			DrawFullscreenMenu(mm, sfx, *assets.get());
	}

	switch (menu_state) {
	case MenuState::multiplayer_host:
		show_multiplayer_host();
		break;
	case MenuState::multiplayer_settings:
		show_multiplayer_settings();
		break;
	case MenuState::multiplayer_game:
	case MenuState::singleplayer_game:
		ui.show_world();
		ui.show_multiplayer_game();
		break;
	case MenuState::multiplayer_menu:
		show_multiplayer_menu();
		break;
	case MenuState::saved_games:
		show_saved_games();
		break;
	case MenuState::singleplayer_menu:
	case MenuState::singleplayer_host: // show_singleplayer_host();
	case MenuState::singleplayer_settings:
	case MenuState::start:
	case MenuState::editor_menu:
		break;
	case MenuState::defeat:
	case MenuState::victory:
		show_gameover();
		break;
	case MenuState::editor_scenario:
		ui.show_world();
		ui.show_editor_scenario();
		break;
	case MenuState::init:
		show_init();
		break;
	default:
		throw "invalid menu state";
	}

	if (mi && mi->draw_border)
		draw_background_border();

	if (show_demo)
		ImGui::ShowDemoWindow(&show_demo);

	if (show_debug)
		debug.show(show_debug);

	display_ui_tasks();

	if (!popups.empty()) {
		ui::Popup &p = popups.front();
		if (!p.show()) {
			ImGui::CloseCurrentPopup();
			popups.pop();
		}
	}

	//io.FontGlobalScale = 1.0f;
	GLCHK;
}

void Engine::display_ui_tasks() {
	ZoneScoped;

	// XXX this is racey but okay ish?
	if (!ui_tasks.size())
		return;

	std::lock_guard<std::mutex> lock(m_ui);
	const char *title = "Loading... please wait";

	ImGui::OpenPopup(title);
	ImGui::SetNextWindowSize(ImVec2(400, 0));

	if (ImGui::BeginPopupModal(title, NULL, ImGuiWindowFlags_AlwaysAutoResize)) {
		int i = 0;
		unsigned cancellable = 0;
		char label[32];

		for (auto it = eng->ui_tasks.begin(); it != eng->ui_tasks.end(); ++i) {
			UI_Task &tsk = it->second;

			float f = (float)tsk.steps / tsk.total;
			DrawTextWrapped(tsk.title);
			ImGui::ProgressBar(f, ImVec2(-1, 0));
			DrawTextWrapped(tsk.desc);

			snprintf(label, sizeof label, "Cancel##%d", i);
			if (tsk.is_cancellable())
				++cancellable;

			if (tsk.is_cancellable() && ImGui::Button(label))
				it = eng->ui_tasks.erase(it);
			else
				++it;
		}

		// only show when more than one can be cancelled
		if (cancellable > 1 && ImGui::Button("Cancel all tasks")) {
			for (auto it = eng->ui_tasks.begin(); it != eng->ui_tasks.end();) {
				UI_Task &tsk = it->second;
				if (tsk.is_cancellable())
					it = eng->ui_tasks.erase(it);
				else
					++it;
			}
		}

		ImGui::EndPopup();
	}
}

void Engine::push_error(const char *func, const std::string &msg) {
	fprintf(stderr, "%s: %s\n", func, msg.c_str());
	push_error(msg);
}

void Engine::push_error(const std::string &msg) {
	std::lock_guard<std::mutex> lock(m_async);
	popups_async.emplace(msg, ui::PopupType::error);
}

void Engine::push_error(const char *func, SocketError &err) {
	fprintf(stderr, "%s: %s\n", func, err.what());
	push_error(err.user);
}

void Engine::start_client_now(const char *host, uint16_t port, UI_TaskInfo &info) {
	ZoneScoped;

	std::unique_ptr<Client> c_guard = std::make_unique<Client>(username);
	Client *c = c_guard.get();
	{
		lock lk(m);
		if (shutting_down.load(std::memory_order_acquire))
			return;
		client.reset(c_guard.release());
	}

	puts("Connecting to host");
	info.next("Connecting to host");
	c->start(host, port);
}

void Engine::start_client(const char *host, uint16_t port) {
	ZoneScoped;
	if (shutting_down.load(std::memory_order_acquire))
		return;
	std::string host_copy(host ? host : "127.0.0.1");

	std::thread t([this](const char *func, std::string host_str, uint16_t port) {
		ZoneScoped;

		try {
			UI_TaskInfo info(ui_async("Joining Multiplayer Game", "Resolving host " + host_str, 2));

			start_client_now(host_str.c_str(), port, info);
			if (!shutting_down.load(std::memory_order_acquire))
				trigger_client_connected();
		} catch (SocketError &e) {
			push_error(func, e);
		} catch (std::exception &e) {
			push_error(func, std::string("Cannot connect to server: ") + e.what());
		}
	}, __func__, host_copy, port);
	track_bg_thread(std::move(t));
}

void Engine::join_online_room(const std::string &room_code) {
	ZoneScoped;
	if (shutting_down.load(std::memory_order_acquire))
		return;
	std::string code = room_code;
	WebRtcConfig wcfg{ cfg.signaling_broker, cfg.stun_server, cfg.turn_server };

	std::thread t([this, code, wcfg](const char *func) {
		ZoneScoped;
		try {
			UI_TaskInfo info(ui_async("Joining Online Room " + code, "Connecting to signaling network...", 3));
			std::string err;
			auto ch = webrtc_dial_room(code, wcfg, [&](const std::string &step) {
				ui_async_set_desc(info, step);
			}, err);
			if (shutting_down.load(std::memory_order_acquire))
				return;
			if (!ch) {
				push_error(func, err.empty() ? "Could not join room " + code : err);
				return;
			}
			info.next("Establishing game session...");
			std::unique_ptr<Client> c_guard = std::make_unique<Client>(username);
			Client *c = c_guard.get();
			{
				lock lk(m);
				if (shutting_down.load(std::memory_order_acquire))
					return;
				client.reset(c_guard.release());
			}
			c->start_channel(ch, true);
			if (shutting_down.load(std::memory_order_acquire))
				return;
			active_room_code = code;
			trigger_client_connected();
		} catch (std::exception &e) {
			push_error(func, std::string("Online join failed: ") + e.what());
		}
	}, __func__);
	track_bg_thread(std::move(t));
}

void Engine::stop_server_now(IdPoolRef ref) {
	ZoneScoped;

	lan_beacon.stop();
	nat_mapper.stop_and_unmap();
	std::unique_ptr<WebRtcHost> old_webrtc;
	{
		std::lock_guard<std::mutex> lk(m);
		old_webrtc = std::move(webrtc_host);
		active_room_code.clear();
		if (server) {
			server->close();
			tsk_start_server = ref;
		}
	}
	if (old_webrtc)
		old_webrtc->stop();
	if (server_thread.joinable() && server_thread.get_id() != std::this_thread::get_id())
		server_thread.join();
	{
		std::lock_guard<std::mutex> lk(m);
		server.reset();
	}
}

void Engine::stop_server() {
	ZoneScoped;
	if (shutting_down.load(std::memory_order_acquire))
		return;

	std::thread t([this]() {
		std::lock_guard<std::mutex> lk(m_eng);
		if (eng)
			stop_server_now();
	});
	track_bg_thread(std::move(t));
}

void Engine::start_server(uint16_t port, bool enable_online_p2p) {
	ZoneScoped;
	if (shutting_down.load(std::memory_order_acquire))
		return;
	connection_port = port;

	WebRtcConfig wcfg{ cfg.signaling_broker, cfg.stun_server, cfg.turn_server };
	bool want_upnp = upnp_enabled;
	std::string host_uname = username;

	std::thread t1([this, wcfg, want_upnp, host_uname, enable_online_p2p](const char *func, uint16_t port) {
		ZoneScoped;

		try {
			UI_TaskInfo info(ui_async("Hosting Multiplayer Game", "Starting local server...", enable_online_p2p ? 3 : 2));

			class TskGuard final {
			public:
				bool good;

				TskGuard(UI_TaskInfo &info) : good(false) {
					lock lk(m_eng);
					if (eng)
						eng->stop_server_now(info.get_ref());
				}

				~TskGuard() {
					lock lk(m_eng);
					if (!eng)
						return;

					eng->tsk_start_server = invalid_ref;

					if (!good)
						eng->stop_server();
					else
						eng->trigger_server_started();
				}
			} guard(info);

			if (shutting_down.load(std::memory_order_acquire))
				return;

			std::unique_ptr<Server> srv_guard = std::make_unique<Server>();
			Server *srv_raw = srv_guard.get();
			{
				lock lk(m);
				if (shutting_down.load(std::memory_order_acquire))
					return;
				assert(!server || !server->active());
				server.reset(srv_guard.release());
			}

			auto bind_promise = std::make_shared<std::promise<std::string>>();
			std::future<std::string> bind_future = bind_promise->get_future();

			if (server_thread.joinable())
				server_thread.join();

			server_thread = std::thread([srv_raw, port, bind_promise]() {
				try {
					srv_raw->mainloop(port, PROTOCOL_VERSION);
				} catch (const std::exception &e) {
					try { bind_promise->set_value(e.what()); } catch (...) {}
				}
			});

			// Wait until server becomes active OR mainloop throws a bind error
			while (!srv_raw->active()) {
				if (shutting_down.load(std::memory_order_acquire))
					return;
				if (bind_future.wait_for(std::chrono::milliseconds(20)) == std::future_status::ready) {
					std::string err = bind_future.get();
					throw std::runtime_error(err.empty() ? "Server failed to start" : err);
				}
			}

			if (shutting_down.load(std::memory_order_acquire))
				return;

			start_client_now("127.0.0.1", port, info);

			if (shutting_down.load(std::memory_order_acquire))
				return;

			local_ipv4_cached = get_local_ipv4();
			lan_beacon.start(host_uname, port, 1, 4, 120);

			if (want_upnp)
				nat_mapper.start_map_tcp(port, "Dawn of Antiquity");

			if (enable_online_p2p) {
				info.next("Publishing online room code...");
				std::string code = generate_room_code();
				auto wh = std::make_unique<WebRtcHost>();
				std::string werr;
				if (wh->start(*srv_raw, code, wcfg, werr)) {
					std::lock_guard<std::mutex> lk(m);
					if (shutting_down.load(std::memory_order_acquire)) {
						wh->stop();
						return;
					}
					active_room_code = code;
					webrtc_host = std::move(wh);
				} else {
					active_room_code.clear();
					push_error(func, "Online room unavailable (Direct TCP/IP & LAN still active): " + werr);
				}
			}

			guard.good = true;
		} catch (std::exception &e) {
			fprintf(stderr, "%s: cannot start server: %s\n", func, e.what());
			push_error(func, std::string("Cannot host game on port ") + std::to_string(port) + ": " + e.what());
		}
	}, __func__, port);
	track_bg_thread(std::move(t1));
}

void Engine::trigger_async_flags(unsigned f) {
	std::lock_guard<std::mutex> lock(m_async);
	async_tasks |= (unsigned)f;
}

void Engine::trigger_server_started() {
	trigger_async_flags(EngineAsyncTask::server_started);
}

void Engine::trigger_client_connected() {
	trigger_async_flags(EngineAsyncTask::client_connected);
}

void Engine::trigger_multiplayer_stop() {
	trigger_async_flags(EngineAsyncTask::game_stopped);
}

void Engine::trigger_username(const std::string &s) {
	std::lock_guard<std::mutex> lock(m_async);
	username_async = s;
	async_tasks |= (unsigned)EngineAsyncTask::set_username;
}

void Engine::trigger_playermod(const NetPlayerControl &ctl) {
	std::lock_guard<std::mutex> lock(m_async);
	// TODO put in queue
	playermod_async = ctl;
	async_tasks |= (unsigned)EngineAsyncTask::player_mod;
}

bool Engine::is_hosting() {
	std::lock_guard<std::mutex> lk(m);
	return server.get() != nullptr;
}

void Engine::set_background(io::DrsId id) {
	if (id == (io::DrsId)0)
		return;

	assert(assets.get());
	Assets &a = *assets.get();

	const gfx::ImageRef &r = a.at(id);
	SetBackground(r, vbo);
}

ImVec2 Engine::tilepos(float x, float y, float left, float top, int h) {
	float x0 = left + tw / 2 * y + tw / 2 * x;
	float y0 = top  - th / 2 * y + th / 2 * x - th / 2 * h;

	return ImVec2(x0, y0);
}

ImVec2 Engine::mappos(float x, float y, float left, float top, int h) {
	return tilepos(x + 0.5f, y - 0.5f, left, top, h);
}

void Engine::set_game_data() {
	ZoneScoped;

	assert(assets.get());
	Assets &a = *assets.get();
	game_dir = a.path;

	a.ts_ui.write(this->texture1);

	GLCHK;
	set_background(io::DrsId::bkg_main_menu);

	assets_good = true;

	{
		ZoneScopedN("setup cursors");

		if (sdl->cursors.size() > 1)
			sdl->cursors.erase(sdl->cursors.begin() + 1, sdl->cursors.end());

		for (unsigned i = 0, n = a.gif_cursors.all_count; i < n; ++i) {
			sdl->cursors.emplace_back(SDL_CreateColorCursor(a.gif_cursors.images[i].surface.get(), a.gif_cursors.images[i].hotspot_x, a.gif_cursors.images[i].hotspot_y), SDL_DestroyCursor);
		}
	}

	// set tw and th
	const ImageSet &s_desert = a.anim_at(io::DrsId::trn_desert);
	const gfx::ImageRef &t0 = a.at(s_desert.imgs[0]);
	tw = t0.bnds.w; th = t0.bnds.h;

	ui.load();
}

void Engine::cam_reset() {
	cam_x = cam_y = 0.0f;
}

void Engine::goto_menu(MenuState state) {
	menu_state = state;
	ui.clear_groups(); // units of another game

	const MenuInfo &mi = GetMenuInfo(state);
	keyctl.clear(mi.keyboard_mode);
	set_background(mi.border_col);

	// just in case
	if (mi.menu)
		mi.menu->tabulate(0);

	if (state == MenuState::singleplayer_host) {
		if (!sp_setup_ready)
			sp_setup_singleplayer(true);
		sp_host_sync();
	}
	if (state == MenuState::singleplayer_settings)
		sp_settings_sync();
	if (state == MenuState::saved_games) {
		save_prune();
		saves = save_list();
		save_deleting.clear();
	}
	if (state == MenuState::singleplayer_game) {
		gv = GameView(); // may still show the previous game
		autosave_timer = 0.0f;
		ui.show_notice("");
		lock lk(m_async);
		view_pending = std::move(view_async);
		view_async.clear();
		save_title = title_async;
	}

	if (state == MenuState::multiplayer_menu) {
		local_ipv4_cached = get_local_ipv4();
		lan_browser.start();
	} else {
		lan_browser.stop();
	}

	sdl->window.set_clipping(false);

	switch (menu_state) {
	case MenuState::start:
		sfx.play_music(MusicId::menu);
		// pray this never becomes racey
		{
			lock lk(m);
			if (server && !server->active())
				server.reset();
			if (client && !client->connected())
				client.reset();
		}
		break;
	case MenuState::singleplayer_game:
	case MenuState::multiplayer_game:
		lan_beacon.stop();
		sdl->window.set_clipping(true);

		sfx.play_music(MusicId::game, -1);
		break;
	case MenuState::editor_scenario:
		sfx.stop_music();
		break;
	case MenuState::defeat:
		show_timeline = false;
		sfx.play_music(MusicId::fail);
		break;
	case MenuState::victory:
		show_timeline = false;
		sfx.play_music(MusicId::success);
		break;
	}
}

void Engine::idle() {
	ZoneScoped;
	idle_async();

	sfx.tick_music();

	if (menu_state != next_menu_state)
		goto_menu(next_menu_state);

	IClient *c = client.get();

	if (c)
		cv.try_read(*c);

	if (capture_keys())
		idle_game();
}

bool Engine::capture_keys() const noexcept {
	return menu_state == MenuState::singleplayer_game
		|| menu_state == MenuState::multiplayer_game
		|| menu_state == MenuState::editor_scenario;
}

void Engine::idle_game() {
	ZoneScoped;

	ImGuiIO &io = ImGui::GetIO();

	float dt = std::min(io.DeltaTime, 0.1f);
	int dx = 0, dy = 0;

	if (keyctl.is_down(GameKey::key_left ) && !ui.attack_key_pending()) --dx;
	if (keyctl.is_down(GameKey::key_right)) ++dx;
	if (keyctl.is_down(GameKey::key_up   )) --dy;
	if (keyctl.is_down(GameKey::key_down )) ++dy;

	bool cam_move = dx || dy;

	if (dx) cam_x += dx * cam_speed * dt;
	if (dy) cam_y += dy * cam_speed * dt;

	// clamp cam pos to map bounds
	if (gv.t.w > 0 && gv.t.h > 0 && tw > 0 && th > 0) {
		float max_x = (tw * 0.5f) * (float)(gv.t.w + gv.t.h);
		float min_y = -(th * 0.5f) * (float)(gv.t.h + 8);
		float max_y = (th * 0.5f) * (float)gv.t.w;
		cam_x = std::clamp(cam_x, 0.0f, max_x);
		cam_y = std::clamp(cam_y, min_y, max_y);
	} else {
		cam_x = std::max(0.0f, cam_x);
	}

	if (menu_state != MenuState::editor_scenario) {
		std::lock_guard<std::mutex> lk(m);
		if (client) {
			IClient *ic = client.get();

			if (cam_move)
				ic->cam_move(cam_x - io.DisplaySize.x / 2, cam_y - io.DisplaySize.y / 2, io.DisplaySize.x, io.DisplaySize.y);

			gv.try_read(ic->g);
		}
		if (!view_pending.empty() && !gv.entities.empty()) {
			try {
				SaveIO io(std::move(view_pending));
				ui.serialize_view(io);
			} catch (const std::exception &e) {
				fprintf(stderr, "%s: cannot restore view: %s\n", __func__, e.what());
			}
			view_pending.clear();
			ui.show_notice(client && !client->gamespeed_steps() ? "Game loaded. It is paused, press F3 to continue." : "Game loaded");
		}
	} else {
		std::lock_guard<std::mutex> lk(m);
		ui.idle_editor(*this);
	}
	if (can_save() && client->gamespeed_steps() && !playtest_enabled() && (autosave_timer += dt) >= autosave_seconds)
		save_game("", true);
	ui.idle_game();
}

void Engine::idle_async() {
	ZoneScoped;

	bool should_quit_game = false;
	bool has_new_game_data = false;
	std::unique_ptr<Assets> pending_assets;
	{
		std::lock_guard<std::mutex> lock(m_async);

		// copy popups
		for (; !popups_async.empty(); popups_async.pop())
			popups.emplace(popups_async.front());

		if (async_tasks) {
			if (async_tasks & (unsigned)EngineAsyncTask::server_started)
				goto_multiplayer_menu();

			if (async_tasks & (unsigned)EngineAsyncTask::client_connected)
				goto_multiplayer_menu();

			if (async_tasks & (unsigned)EngineAsyncTask::game_stopped) {
				if (menu_state != MenuState::victory && menu_state != MenuState::defeat)
					should_quit_game = true;
			}

			if (async_tasks & (unsigned)EngineAsyncTask::multiplayer_started)
				start_multiplayer_game();

			if (async_tasks & (unsigned)EngineAsyncTask::set_username)
				username = username_async;

			if (async_tasks & (unsigned)EngineAsyncTask::player_mod) {
				auto it = cv.peers.find(cv.me);
				if (it != cv.peers.end())
					multiplayer_ready = it->second.is_ready();
				else
					multiplayer_ready = false;
			}

			if (async_tasks & (unsigned)EngineAsyncTask::new_game_data) {
				pending_assets = std::move(assets_async);
				has_new_game_data = true;
			}
		}

		async_tasks = 0;

		bool got_chat = false;
		for (; !chat_async.empty(); chat_async.pop()) {
			chat.emplace_back(chat_async.front());
			while (chat.size() > 200)
				chat.pop_front();
			got_chat = true;
		}
		double now = ImGui::GetTime();
		for (; !chat_entries_async.empty(); chat_entries_async.pop()) {
			ChatEntry ce = std::move(chat_entries_async.front());
			ce.received_at = now;
			chat_entries.emplace_back(std::move(ce));
			while (chat_entries.size() > 200)
				chat_entries.pop_front();
			got_chat = true;
		}
		if (got_chat)
			scroll_to_bottom = true;
	}

	if (has_new_game_data && pending_assets) {
		assets = std::move(pending_assets);
		set_game_data();
		if (cfg.autostart)
			next_menu_state = MenuState::start;
	}

	if (should_quit_game)
		quit_game(MenuState::start);
}

void Engine::goto_multiplayer_menu() {
	multiplayer_ready = false;
	next_menu_state = MenuState::multiplayer_host;
	player_tbl_y = 0;
}

void Engine::start_multiplayer_game() {
	ZoneScoped;

	next_menu_state = MenuState::multiplayer_game;
	show_chat = false;
	show_chat_history = false;
	suppress_enter_up = false;
	m_show_achievements = false;
	show_timeline = false;
	show_diplomacy = false;
	multiplayer_ready = false;
	keyctl.clear(KeyboardMode::gameplay);

	cam_reset();
}

void Engine::add_chat_text(const std::string &s) {
	add_chat_entry("", s, ChatChannel::system, 0);
}

void Engine::add_chat_entry(const std::string &sender, const std::string &text, ChatChannel ch, uint8_t player_color) {
	std::string formatted;
	if (ch == ChatChannel::allies)
		formatted += "[Allies] ";
	else if (ch == ChatChannel::coop)
		formatted += "[Co-op] ";
	if (!sender.empty())
		formatted += sender + ": ";
	formatted += text;

	ChatEntry entry;
	entry.sender = sender;
	entry.text = text;
	entry.channel = ch;
	entry.player_color = player_color;

	std::lock_guard<std::mutex> lk(m_async);
	chat_async.emplace(std::move(formatted));
	chat_entries_async.emplace(std::move(entry));
}

void Engine::quit_game(MenuState next) {
	try {
		bool had_any = false;
		bool had_server = false;

		{
			std::lock_guard<std::mutex> lk(m);
			if (server) {
				had_any = true;
				had_server = true;
			}

			if (client) {
				had_any = true;
				if (client->connected())
					client->stop();
			}
		}

		if (had_server)
			stop_server();

		if (!had_any)
			return;

		chat.clear();
		chat_entries.clear();
		chat_line.clear();
		chat_focus = false;
		suppress_enter_up = false;
		show_chat = false;
		show_chat_history = false;
		show_timeline = false;
		show_diplomacy = false;
		m_show_achievements = false;
		multiplayer_ready = false;
		if (menu_state == next_menu_state)
			next_menu_state = next;
	} catch (std::exception &e) {
		fprintf(stderr, "%s: cannot stop multiplayer: %s\n", __func__, e.what());
		push_error(std::string("cannot stop multiplayer: ") + e.what());
	}
}

UI_TaskInfo Engine::ui_async(const std::string &title, const std::string &desc, unsigned steps, TaskFlags flags) {
	ZoneScoped;
	std::lock_guard<std::mutex> lock(m_ui);
	auto ref = ui_tasks.emplace(flags, title, desc, 0, steps);
	return UI_TaskInfo(ref.first->first, (TaskFlags)flags);
}

bool Engine::ui_async_stop(IdPoolRef ref) {
	ZoneScoped;
	std::lock_guard<std::mutex> lock(m_ui);
	return ui_tasks.try_invalidate(ref);
}

/* Throw if task is interruptable. */
static void tsk_check_throw(const UI_TaskInfo &info) {
	if ((unsigned)info.get_flags() & (unsigned)TaskFlags::cancellable)
		throw UI_TaskError("interrupted");
}

void Engine::ui_async_set_desc(UI_TaskInfo &info, const std::string &s) {
	ZoneScoped;
	std::lock_guard<std::mutex> lock(m_ui);
	UI_Task *tsk = ui_tasks.try_get(info.get_ref());
	if (tsk)
		tsk->desc = s;
	else
		tsk_check_throw(info);
}

void Engine::ui_async_set_total(UI_TaskInfo &info, unsigned total) {
	ZoneScoped;
	std::lock_guard<std::mutex> lock(m_ui);
	UI_Task *tsk = ui_tasks.try_get(info.get_ref());
	if (tsk)
		tsk->total = total;
	else
		tsk_check_throw(info);
}

void Engine::ui_async_next(UI_TaskInfo &info) {
	ZoneScoped;
	std::lock_guard<std::mutex> lock(m_ui);
	UI_Task *tsk = ui_tasks.try_get(info.get_ref());
	if (tsk) {
		if (tsk->steps >= tsk->total)
			fprintf(stderr, "ui_taskinfo: too many steps: total=%u\n", tsk->total);
		tsk->steps = std::min(tsk->steps + 1u, tsk->total);
	} else {
		tsk_check_throw(info);
	}
}

void Engine::ui_async_next(UI_TaskInfo &info, const std::string &s) {
	ZoneScoped;
	std::lock_guard<std::mutex> lock(m_ui);
	UI_Task *tsk = ui_tasks.try_get(info.get_ref());
	if (tsk) {
		if (tsk->steps >= tsk->total)
			fprintf(stderr, "ui_taskinfo: too many steps: total=%u\n", tsk->total);
		tsk->steps = std::min(tsk->steps + 1u, tsk->total);
		tsk->desc = s;
	} else {
		tsk_check_throw(info);
	}
}

void Engine::reserve_threads(int n) {
	if (tp.n_idle() >= n)
		return;

	printf("%s: grow %d\n", __func__, n);
	tp.resize(tp.size() + n);
}

void Engine::guess_font_paths() {
	fnt.try_load();
}

static ImGuiIO &imgui_init(SDL &sdl) {
	// Setup Dear ImGui context
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();

	ImGuiIO &io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;     // Enable Keyboard Controls
	//io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;      // Enable Gamepad Controls

	// Setup Dear ImGui style
	//ImGui::StyleColorsDark();
	ImGui::StyleColorsClassic();
	//ImGui::StyleColorsLight();

	// Setup Platform/Renderer backends
	ImGui_ImplSDL3_InitForOpenGL(sdl.window, sdl.gl_context);
	ImGui_ImplOpenGL3_Init(sdl.guard.glsl_version);

	return io;
}

void Engine::cfg_init() {
	ipStatus ret = cfg.load(cfg.path);

	switch (ret) {
	case ipStatus::not_found:
		fprintf(stderr, "%s: no config found\n", __func__);
		return;
	default:
		fprintf(stderr, "%s: i/o error while loading config\n", __func__);
		return;
	case ipStatus::ok:
		break;
	}

	music_volume = (float)cfg.music_volume * 100.0f;
	sfx_volume = (float)cfg.sfx_volume * 100.0f;

	if (!cfg.username.empty())
		username = cfg.username;
	if (!cfg.last_host.empty())
		strncpy0(connection_host, cfg.last_host.c_str(), sizeof(connection_host));
	if (cfg.last_port >= 1)
		connection_port = cfg.last_port;
	upnp_enabled = cfg.upnp_enabled;
}

static bool shaders_init(GLuint &vs, GLuint &fs) {

	// https://learnopengl.com/Getting-started/Shaders
	vs = GL::createVertexShader();

	const GLchar *src;

	src =
#include "shaders/shader.vs"
		;

	if (GL::compileShader(vs, src) != GL_TRUE) {
		std::string buf(GL::getShaderInfoLog(vs));
		fprintf(stderr, "%s: vertex shader compile error: %s\n", __func__, buf.c_str());
		return false;
	}

	fs = GL::createFragmentShader();

	src =
#include "shaders/shader.fs"
		;

	if (GL::compileShader(fs, src) != GL_TRUE) {
		std::string buf(GL::getShaderInfoLog(fs));
		fprintf(stderr, "%s: fragment shader compile error: %s\n", __func__, buf.c_str());
		return false;
	}

	return true;
}

int Engine::mainloop() {
	ZoneScoped;

	running = true;

	SDL sdl;
	this->sdl = &sdl;

	// Ensure SDL3 audio is closed and this->sdl is cleared before `sdl` runs SDL_Quit(),
	// including when eventloop() exits via exception (e.g. `throw 0;` from Quit UI).
	struct SdlCleanupGuard {
		Engine &eng;
		~SdlCleanupGuard() {
			eng.sfx.shutdown();
			eng.sdl = nullptr;
		}
	} sdl_cleanup{ *this };

	vsync_mode = sdl.gl_context.get_vsync();

	ImGuiIO &io = imgui_init(sdl);
	struct ImGuiCleanupGuard {
		~ImGuiCleanupGuard() {
			ImGui_ImplOpenGL3_Shutdown();
			ImGui_ImplSDL3_Shutdown();
			ImGui::DestroyContext();
		}
	} imgui_cleanup;

	cfg_init();
	if (playtest_enabled()) {
		sfx.set_enable_music(false);
		sfx.set_enable_sound(false);
		music_on = false;
		sfx_on = false;
	}
	guess_font_paths();

	m_gl.reset(new GL());

	printf("max texture size: %dx%d\n", m_gl->max_texture_size, m_gl->max_texture_size);

	GLCHK;
	GLuint vs, fs;

	if (!shaders_init(vs, fs))
		return -1;

	GLprogram prog;
	prog.link(vs, fs);

	GLuint vao, ebo;
	{
		GLvertexArray vao;
		GLbuffer vbo, ebo;
		this->vbo = vbo;

		vao.bind();

		vbo.setData(GL_ARRAY_BUFFER, sizeof(bkg_vertices), bkg_vertices, GL_STATIC_DRAW);
		ebo.setData(GL_ELEMENT_ARRAY_BUFFER, sizeof(bkg_indices), bkg_indices, GL_STATIC_DRAW);

		prog.setVertexArray("aPos"     , 3, GL_FLOAT, sizeof(BkgVertex), offsetof(BkgVertex, x));
		prog.setVertexArray("aColor"   , 3, GL_FLOAT, sizeof(BkgVertex), offsetof(BkgVertex, r));
		prog.setVertexArray("aTexCoord", 2, GL_FLOAT, sizeof(BkgVertex), offsetof(BkgVertex, s));

		glGenTextures(1, &texture1);
		tex1 = (ImTextureID)texture1;
		GL::bind2d(texture1, GL_REPEAT, GL_REPEAT, GL_LINEAR, GL_LINEAR);
		// Seed a 1x1 black pixel so texture1 is GL-complete before async atlas upload finishes.
		const uint32_t blank_px = 0xFF000000u;
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &blank_px);

		GLCHK;

		// autoload game data if available (supports AOE_GAME_DIR override and bundled assets/ fallback)
		std::string boot_dir = cfg.game_dir;
		if (const char *env_dir = std::getenv("AOE_GAME_DIR"); env_dir && env_dir[0]) {
			boot_dir = env_dir;
		} else if (boot_dir.empty()) {
			if (NativeAssetAdapter::has_native_pack("assets"))
				boot_dir = "assets";
			else if (NativeAssetAdapter::has_native_pack("../assets"))
				boot_dir = "../assets";
		} else if (!NativeAssetAdapter::has_native_pack(boot_dir)) {
			// installed copy: use the assets next to the executable, also if it is started from another directory
			const char *base = SDL_GetBasePath();
			std::string bundled = std::string(base ? base : "") + "assets";
			if (NativeAssetAdapter::has_native_pack(bundled))
				boot_dir = bundled;
		}
		verify_game_data(boot_dir);

		// Set native window / dock icon from bundled app_icon.png when present
		for (const std::string &icon_path : {
			boot_dir.empty() ? std::string() : (boot_dir + "/ui/app_icon.png"),
			std::string("assets/ui/app_icon.png"),
			std::string("../assets/ui/app_icon.png")
		}) {
			if (icon_path.empty()) continue;
			if (gfx::Surface icon = NativeAssetAdapter::load_png_file(icon_path)) {
				SDL_SetWindowIcon(sdl.window, icon.get());
				break;
			}
		}

		eventloop(sdl, prog, vao);
	}

	return 0;
}

void Engine::kbp_game(GameKey k) {
	ImGuiIO &io = ImGui::GetIO();

	switch (k) {
	case GameKey::toggle_chat:
		show_chat = true;
		chat_focus = true;
		break;
	case GameKey::toggle_pause:
		if (client)
			client->send_gamespeed_control(NetGamespeedType::toggle_pause);
		return;
	case GameKey::quick_save:
		save_game();
		return;
	case GameKey::gamespeed_increase:
		if (client)
			client->send_gamespeed_control(NetGamespeedType::increase);
		return;
	case GameKey::gamespeed_decrease:
		if (client)
			client->send_gamespeed_control(NetGamespeedType::decrease);
		return;
	}

	// focus hotkeys take priority over remaining HUD hotkeys
	switch (k) {
	case GameKey::kill_entity:
		if (!io.WantCaptureMouse)
			ui.try_kill_first_entity();
		return;
	case GameKey::focus_entity:
		if (auto ent = ui.first_selected_entity(); ent.has_value())
			ui.focus_camera(*ent);
		return;
	case GameKey::focus_towncenter:
		// TODO focus towncenter if we have any
		if (ui.try_select(EntityType::town_center, cv.playerindex))
			sfx.play_sfx(SfxId::towncenter);
		else
			sfx.play_sfx(SfxId::invalid_select);
		return;
	case GameKey::focus_idle_villager:
		// TODO focus villagers if we have any
		if (ui.find_idle_villager(cv.playerindex))
			sfx.play_sfx(SfxId::villager_random);
		else
			sfx.play_sfx(SfxId::invalid_select);
		return;
	case GameKey::open_buildmenu:
		ui.try_open_build_menu();
		return;
	}
}

void Engine::key_tapped(SDL &sdl, GameKey k) {
	ZoneScoped;

	if (k == GameKey::max)
		return;

	// any menu keys
	switch (k) {
	case GameKey::toggle_debug_window:
		m_show_menubar = !m_show_menubar;
		break;
	case GameKey::open_help:
		open_help();
		break;
	case GameKey::toggle_fullscreen:
		sdl.window.set_fullscreen(!sdl.window.is_fullscreen());
		break;
	}

	// menu specific
	const MenuInfo &mi = GetMenuInfo(menu_state);

	switch (menu_state) {
	case MenuState::singleplayer_game:
	case MenuState::multiplayer_game:
		kbp_game(k);
		break;
	default:
		if (mi.menu && mi.keyboard_mode == KeyboardMode::fullscreen_menu)
			mi.menu->key_tapped(k);
		break;
	}

	// reset key to prevent 'saving up' key presses
	keyctl.is_tapped(k);
}

void Engine::kbp_down(GameKey k) {
	if (k >= GameKey::max)
		return;

	const MenuInfo &mi = GetMenuInfo(menu_state);

	assert(mi.menu);
	if (mi.keyboard_mode == KeyboardMode::fullscreen_menu)
		mi.menu->key_down(k, sfx);
}

void Engine::eventloop(SDL &sdl, gfx::GLprogram &prog, GLuint vao) {
	ImageCapture videoRecorder(WINDOW_WIDTH_MIN, WINDOW_HEIGHT_MIN);
	ImGuiIO &io = ImGui::GetIO();

	// Main loop
	bool done = false;
	bool in_background = false;
	auto bg_watch = [](void *userdata, SDL_Event *ev) -> bool {
		auto *bg = static_cast<bool*>(userdata);
		if (ev->type == SDL_EVENT_WILL_ENTER_BACKGROUND)
			*bg = true;
		else if (ev->type == SDL_EVENT_DID_ENTER_FOREGROUND)
			*bg = false;
		return true;
	};
	struct EventWatchGuard {
		SDL_EventFilter filter;
		void *userdata;
		EventWatchGuard(SDL_EventFilter f, void *u) : filter(f), userdata(u) {
			SDL_AddEventWatch(filter, userdata);
		}
		~EventWatchGuard() {
			SDL_RemoveEventWatch(filter, userdata);
		}
	} bg_watch_guard(bg_watch, &in_background);
	bool audio_paused = false;

	while (!done) {
		// Poll and handle events (inputs, window resize, etc.)
		// You can read the io.WantCaptureMouse, io.WantCaptureKeyboard flags to tell if dear imgui wants to use your inputs.
		// - When io.WantCaptureMouse is true, do not dispatch mouse input data to your main application, or clear/overwrite your copy of the mouse data.
		// - When io.WantCaptureKeyboard is true, do not dispatch keyboard input data to your main application, or clear/overwrite your copy of the keyboard data.
		// Generally you may always pass all inputs to dear imgui, and hide them from your application based on those two flags.
		SDL_Event event;
		const MenuInfo *mi = HasMenuInfo(menu_state);

		while (SDL_PollEvent(&event)) {
			switch (event.type) {
			case SDL_EVENT_QUIT:
				done = true;
				break;
			case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
				sdl.window.reclip();
				ImGui_ImplSDL3_ProcessEvent(&event);
				if (event.window.windowID == SDL_GetWindowID(sdl.window))
					done = true;
				break;
			case SDL_EVENT_WINDOW_MOVED:
			case SDL_EVENT_WINDOW_RESIZED:
			case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
				sdl.window.reclip();
				ImGui_ImplSDL3_ProcessEvent(&event);
				break;
			case SDL_EVENT_WINDOW_EXPOSED:
			case SDL_EVENT_WINDOW_RESTORED:
			case SDL_EVENT_WINDOW_FOCUS_GAINED:
			case SDL_EVENT_DID_ENTER_FOREGROUND:
				in_background = false;
				sdl.window.reclip();
				if (SDL_GL_GetCurrentContext() != sdl.gl_context)
					sdl.gl_context.enable(sdl.window);
				ImGui_ImplSDL3_ProcessEvent(&event);
				break;
			case SDL_EVENT_WINDOW_FOCUS_LOST:
				if (capture_keys())
					keyctl.clear(KeyboardMode::gameplay);
				ImGui_ImplSDL3_ProcessEvent(&event);
				break;
			case SDL_EVENT_WILL_ENTER_BACKGROUND:
				in_background = true;
				break;
			case SDL_EVENT_KEY_UP:
				ImGui_ImplSDL3_ProcessEvent(&event);
				if (suppress_enter_up && (event.key.key == SDLK_RETURN || event.key.key == SDLK_RETURN2 || event.key.key == SDLK_KP_ENTER)) {
					suppress_enter_up = false;
					keyctl.up(event.key);
					break;
				}
				if (capture_keys() && (show_chat || show_chat_history || io.WantCaptureKeyboard)) {
					keyctl.up(event.key);
					break;
				}
				if (capture_keys() && event.key.key == SDLK_A)
					ui.unit_hotkey_up('a');
				key_tapped(sdl, keyctl.up(event.key));
				break;
			case SDL_EVENT_KEY_DOWN:
				if ((show_chat || show_chat_history) && event.key.key == SDLK_ESCAPE) {
					show_chat = false;
					show_chat_history = false;
					chat_line.clear();
					break;
				}
				if (capture_keys() && event.key.key == SDLK_ESCAPE) {
					if (show_diplomacy) {
						show_diplomacy = false;
						break;
					}
					if (m_show_achievements) {
						m_show_achievements = false;
						break;
					}
					if (ui.is_placing()) {
						ui.cancel_placement();
						break;
					}
					if (ui.cancel_attack_move())
						break;
					if (!ui.build_menu_open() && ui.clear_selection())
						break;
				}
				if (menu_state == MenuState::multiplayer_menu && !io.WantCaptureKeyboard && event.key.key == SDLK_ESCAPE) {
					next_menu_state = MenuState::start;
					break;
				}
				if (menu_state == MenuState::saved_games && event.key.key == SDLK_ESCAPE) {
					next_menu_state = MenuState::singleplayer_menu;
					break;
				}
				if (menu_state == MenuState::multiplayer_settings && !io.WantCaptureKeyboard && event.key.key == SDLK_ESCAPE) {
					next_menu_state = MenuState::multiplayer_host;
					break;
				}
				if ((menu_state == MenuState::defeat || menu_state == MenuState::victory) && !io.WantCaptureKeyboard && event.key.key == SDLK_ESCAPE) {
					if (show_timeline)
						show_timeline = false;
					else
						next_menu_state = MenuState::start;
					break;
				}
				ImGui_ImplSDL3_ProcessEvent(&event);

				// unit groups. use the position of the key, because digits need shift on some keyboards
				if (capture_keys() && menu_state != MenuState::editor_scenario && !io.WantCaptureKeyboard && !show_chat && !show_chat_history
					&& event.key.scancode >= SDL_SCANCODE_1 && event.key.scancode <= SDL_SCANCODE_9)
				{
					unsigned idx = (unsigned)(event.key.scancode - SDL_SCANCODE_1);
					if (event.key.repeat)
						break;
					if (event.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI))
						ui.save_group(idx);
					else
						ui.select_group(idx);
					break;
				}

				if (capture_keys() && !io.WantCaptureKeyboard) {
					if (ui.build_menu_open()) {
						if (event.key.key == SDLK_ESCAPE) {
							ui.close_build_menu();
							break;
						}
						if (event.key.key >= SDLK_A && event.key.key <= SDLK_Z) {
							char ch = (char)('a' + (event.key.key - SDLK_A));
							if (ui.try_build_hotkey(ch))
								break;
						}
					} else if (event.key.key >= SDLK_A && event.key.key <= SDLK_Z) {
						char ch = (char)('a' + (event.key.key - SDLK_A));
						if (ui.try_train_hotkey(ch))
							break;
						if (menu_state != MenuState::editor_scenario && !(event.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI | SDL_KMOD_ALT))
							&& ui.try_unit_hotkey(ch, event.key.repeat))
							break;
					}
				}

				if ((mi && mi->menu) || (capture_keys() && !io.WantCaptureKeyboard)) {
					GameKey k = keyctl.down(event.key);
					// check again since mi and mi->menu may be NULL
					if (mi && mi->menu)
						kbp_down(k);
				} else {
					keyctl.down_hp(event.key);
				}
				break;
			case SDL_EVENT_MOUSE_BUTTON_DOWN:
			case SDL_EVENT_MOUSE_BUTTON_UP: {
				bool munched = ImGui_ImplSDL3_ProcessEvent(&event);

				if (show_debug && munched)
					break;

				if (mi && mi->menu && event.button.button == SDL_BUTTON_LEFT) {
					if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN)
						mi->menu->mouse_down((int)event.button.x, (int)event.button.y, sfx);
					else
						mi->menu->mouse_up((int)event.button.x, (int)event.button.y);
				}
				break;
			}
			default:
				ImGui_ImplSDL3_ProcessEvent(&event);
				break;
			}
		}

		// Start the Dear ImGui frame
		playtest_before_frame(*this);

		SDL_WindowFlags wflags = SDL_GetWindowFlags(sdl.window);
		bool minimized = (wflags & SDL_WINDOW_MINIMIZED) != 0;
		bool occluded = (wflags & SDL_WINDOW_OCCLUDED) != 0;
		bool suspended = !playtest_enabled() && (in_background || minimized || occluded);
		if (in_background && !audio_paused) {
			sfx.pause();
			audio_paused = true;
		} else if (!in_background && audio_paused) {
			sfx.resume();
			audio_paused = false;
		}
		if (suspended) {
			idle_async();
			if (!in_background)
				sfx.tick_music();
			SDL_Delay(50);
			continue;
		}

		ImGui_ImplOpenGL3_NewFrame();
		ImGui_ImplSDL3_NewFrame();
		playtest_apply_mouse();
		ImGui::NewFrame();

		idle();
		display(prog, vao);

		// Rendering
		ImGui::Render();
		int w = std::max(1, (int)(io.DisplaySize.x * io.DisplayFramebufferScale.x));
		int h = std::max(1, (int)(io.DisplaySize.y * io.DisplayFramebufferScale.y));

		GL::viewport(0, 0, w, h);
		ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

		videoRecorder.step(0, 0, w, h);
		playtest_after_frame(*this);
		SDL_GL_SwapWindow(sdl.window);
		FrameMark;
	}
}

}
