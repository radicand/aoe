#pragma once

#include "ui/imgui_user.hpp"

#include <idpool.hpp>

#include "legacy/strings.hpp"
#include "legacy/scenario.hpp"
#include "engine/assets.hpp"

#include "external/imfilebrowser.h"
#include "external/imgui_memory_editor.h"

#include "game.hpp"
#include "ui/fullscreenmenu.hpp"
#include "ui/align.hpp"

#include <SDL3/SDL_rect.h>

#include <array>
#include <cstdint>

#include <initializer_list>
#include <map>
#include <mutex>
#include <vector>

/**
 * Wrappers to make ImGui:: calls less tedious
 */

namespace aoe {

class Assets;
class Engine;
class SaveIO;

// routines for blitting graphics directly to background drawlist
void FillRect(float x0, float y0, float x1, float y1, SDL_Color col);
void DrawLine(float x0, float y0, float x1, float y1, SDL_Color col);
void DrawBorderInv(float x0, float y0, float x1, float y1, const BackgroundColors &bkgcol);
void DrawBorder(float x0, float y0, float x1, float y1, const BackgroundColors &bkgcol);

void DrawTextWrapped(const std::string&);

void DrawFullscreenMenu(ui::FullscreenMenu &mm, Audio &sfx, Assets &ass);
//void DrawFullscreenMenu(ui::FullscreenCustomMenu &mm, Audio &sfx, Assets &ass);

namespace ui {

bool chkbox(const char *s, bool &b);
bool combo(const char *label, int &idx, const std::vector<std::string> &lst, int popup_max_height_in_items=-1);

// undef from Win32 GDI
#undef DrawText
void DrawText(const SDL_Rect &bnds, const char *str, ImU32 col, TextHalign halign, bool vmiddle);
void DrawTextShadow(const SDL_Rect &bnds, const char *str, ImU32 col, TextHalign halign, bool vmiddle, int margin=2, ImU32 bgcol=IM_COL32_BLACK);

void str(const char*, TextHalign ha, bool wrap);

class Frame final {
	bool open, active;
public:
	Frame();
	~Frame();

	bool begin(const char *name, ImGuiWindowFlags flags=0);
	bool begin(const char *name, bool &p_open, ImGuiWindowFlags flags=0);
	void close();

	/** Like str but with a background color. */
	void str2(const std::string&, TextHalign ha=TextHalign::left, const ImVec4 &bg=ImVec4(0, 0, 0, 1), bool wrap=true);
	void str2(const char*, TextHalign ha=TextHalign::left, const ImVec4 &bg=ImVec4(0, 0, 0, 1), bool wrap=true);
	void txt2(StrId, TextHalign ha=TextHalign::left, const ImVec4 &bg=ImVec4(0, 0, 0, 1));

	void str(const std::string&);
	void str(const char*);
	void str(StrId);
	void fmt(const char*, ...);

	bool chkbox(const char*, bool&);
	bool btn(const char*, TextHalign ha=TextHalign::left, const ImVec2 &sz=ImVec2(0, 0));
	bool xbtn(const char*, TextHalign ha=TextHalign::left, const ImVec2 &sz=ImVec2(0, 0)); // like btn, but disabled
	bool xbtn(const char*, const char *tooltip, TextHalign ha=TextHalign::left, const ImVec2 &sz=ImVec2(0, 0)); // like btn, but disabled
	bool combo(const char *label, int &idx, const std::vector<std::string> &lst, int popup_max_height_in_items=-1);

	// typed input fields
	bool scalar(const char *label, int32_t &v, int32_t step=0);
	bool scalar(const char *label, uint32_t &v, uint32_t step=0);
	// like scalar but clamps the passed v
	bool scalar(const char *label, int32_t &v, int32_t step, int32_t min, int32_t max);
	bool scalar(const char *label, uint32_t &v, uint32_t step, uint32_t min, uint32_t max);
	bool text(const char *label, std::string &buf, ImGuiInputTextFlags flags=0);

	void sl(); // SameLine

	constexpr operator bool() const noexcept { return open; }
};

class Child final {
	bool open, active;
public:
	Child();
	~Child();

	bool begin(const char *str_id, const ImVec2 &size, bool border=false, ImGuiWindowFlags extra_flags=0);
	void close();

	constexpr operator bool() const noexcept { return open; }
};

class MenuBar final {
	bool open;
public:
	MenuBar();
	~MenuBar();

	void close();

	constexpr operator bool() const noexcept { return open; }
};

class Menu final {
	bool open;
public:
	Menu();
	~Menu();

	Menu(const Menu&) = delete;
	Menu(Menu&&) noexcept;

	bool begin(const char *str_id);
	void close();

	bool item(const char*);
	bool chkbox(const char*, bool&);
	bool btn(const char*, const ImVec2 &sz=ImVec2(0, 0));

	constexpr operator bool() const noexcept { return open; }
};

class Table final {
	bool open;
public:
	Table();
	~Table();

	bool begin(const char *str_id, int columns, ImGuiTableFlags flags=0);
	void close();

	void row(int id, std::initializer_list<const char*>);

	constexpr operator bool() const noexcept { return open; }
};

class Row final {
	int pos;
public:
	const int size, id;

	Row(int size, int id);
	~Row();

	void next();

	// similar to Frame's functions but these all automagically call next upon return
	void str(const std::string&);
	void str(const char*);
	void strs(std::initializer_list<const char*>);

	void fmt(const char*, ...);

	bool chkbox(const char*, bool&);

	// typed input fields
	bool scalar(const char *label, int32_t &v, int32_t step=0);
	bool scalar(const char *label, uint32_t &v, uint32_t step=0);
	bool text(const char *label, std::string &buf, ImGuiInputTextFlags flags=0);
};

class HSVcol {
	int i;
public:
	HSVcol(int i);
	~HSVcol();
};

enum class PopupType {
	error,
	warning,
	info,
};

class Popup final {
	bool active;
public:
	std::string title;
	std::string description;
	PopupType type;

	Popup(const std::string &description, PopupType type);

	bool show();
};

struct VisualEntity final {
	IdPoolRef ref, imgref;
	float x, y;
	int w, h;
	float s0, t0, s1, t1;
	float z; // used for drawing priority
	bool xflip;

	VisualEntity(IdPoolRef ref, IdPoolRef imgref, float x, float y, int w, int h, float s0, float t0, float s1, float t1, float z, bool xflip) : ref(ref), imgref(imgref), x(x), y(y), w(w), h(h), s0(s0), t0(t0), s1(s1), t1(t1), z(z), xflip(xflip) {}
};

#undef small

struct VisualTile final {
	int tx, ty;
	SDL_Rect bnds;

	VisualTile(int tx, int ty, const SDL_Rect &bnds) : tx(tx), ty(ty), bnds(bnds) {}
};

void show_player_game_table(ui::Frame &f);
void show_scenario_settings(ui::Frame &f, ScenarioSettings &scn);

enum class HudState {
	start,
	worker,
	buildmenu,
	trainmenu,
};

extern ImDrawList *bkg;
extern ImGuiIO *gui;
extern ImGuiViewport *vp;

// TODO refactor
class UICache final {
	std::vector<std::string> civs;
	Engine *e;
	std::vector<VisualEntity> entities, entities_deceased;
	std::vector<VisualEntity> particles; // recycle for 'visual particle'
	std::vector<IdPoolRef> selected;
	static constexpr unsigned group_count = 9;
	std::array<std::vector<IdPoolRef>, group_count> groups; // selections saved with ctrl + 1..9
	unsigned last_group = group_count;
	double last_group_time = -10.0;
	std::vector<IdPoolRef> drag_preview;
	IdPoolRef hovered = invalid_ref;
	std::vector<VisualTile> display_area;
	float left, top, scale;
	float zoom = 1.0f, zoom_target = 1.0f;
	float world_scale = 1.0f; // only differs from 1 while drawing the zoomed world
	struct SmoothPos {
		float x, y, h;
		float vx, vy, vh;
		unsigned frame;
	};
	std::map<IdPoolRef, SmoothPos> smooth_units;
	unsigned smooth_frame = 0;
	std::string btnsel;

	std::vector<ImageSet> t_imgs;
	ImGui::FileBrowser fd; // for scn or cpx
	ImGui::FileBrowser fd2; // for saving scn or cpx
	io::Scenario scn;
	ScenarioEditor scn_edit;
	Game scn_game;
	MemoryEditor mem;
	SDL_Rect gmb_top, gmb_bottom; // game menu bars
	std::vector<SDL_Rect> hud_overlay_rects; // floating HUD badges/banners
	SDL_Rect minimap_rect{};
	bool minimap_dragging = false;
	unsigned minimap_tex = 0;
	unsigned minimap_w = 0, minimap_h = 0, minimap_seed = 0;
	uint64_t minimap_fog_hash = 0;
	double minimap_fog_next = 0.0;
	mutable std::mutex m_fog;
	std::vector<uint8_t> fog;
	std::vector<uint8_t> fog_snapshot;
	unsigned fog_w = 0, fog_h = 0, fog_seed = 0, fog_player = 0;
	unsigned fog_snap_w = 0, fog_snap_h = 0;
	uint64_t fog_hash = 0;
	IdPoolRef last_idle_ref = invalid_ref;
	double last_idle_time = -10.0;
	bool last_idle_focused = false;
	unsigned idle_cycle_idx = 0;
	bool select_started, multi_select, btn_left;
	int build_menu;
	int placing;
	// orders for groups, see ui/commands.cpp
	std::map<IdPoolRef, FormationMode> unit_formation;
	std::map<IdPoolRef, AttackPriority> unit_priority;
	bool match_speed = true;
	bool attack_arming = false; // the next left click is the destination of an attack-move
	double attack_key_time = -1;
	std::set<IdPoolRef> seek_failed_seen;
	bool sheltering_seen = false;
	double sheltering_time = -10.0;
	unsigned last_age = 0;
	uint32_t last_techs[4] = {};
	std::vector<IdPoolRef> pending_builders;
	EntityType pending_place_type = EntityType::max;
	int pending_place_tx = 0, pending_place_ty = 0;
	bool cam_started;
	bool gameover_dismissed = false;
	float start_x, start_y;
	std::string help_line;
	mutable std::string notice_line;
	mutable double notice_until = 0;
public:
	struct HudButton {
		std::string name;
		float x, y, w, h;
		bool visible;
		bool disabled;
	};
	struct TargetFlash {
		IdPoolRef ref;
		float x, y;
		double started;
		double duration;
		bool attack;
	};
private:
	std::vector<HudButton> hud_buttons;
	std::vector<TargetFlash> target_flashes;
	std::set<IdPoolRef> boulder_landed_refs;
	double next_ambience_time = 0.0;
public:
	HudState state;
	const std::string &help() const { return help_line; }
	const std::string &notice() const;
	const std::vector<HudButton> &buttons() const { return hud_buttons; }
	const std::vector<uint8_t> &fog_grid() const { return fog; }
	void show_notice(const std::string &text);
	void expire_notice() const;

	UICache();

	/** Screen position of the center of a building's footprint. */
	ImVec2 building_pos(EntityType type, float x, float y);
	double anim_seconds() const;

	static constexpr float zoom_min = 0.7f, zoom_max = 2.0f;
	void zoom_step(int dir) noexcept;
	float zoom_level() const noexcept { return zoom_target; }
	/** Returns false if nothing was selected. */
	bool clear_selection();

	/** Save the selected own units and buildings as group \a idx, which starts at zero. */
	void save_group(unsigned idx);
	/** Select group \a idx. Doing this twice quickly also moves the camera to the group. */
	void select_group(unsigned idx);
	void clear_groups();
	/** Load or save the camera, groups and explored part of the map, see ui/saves.cpp */
	void serialize_view(SaveIO &io);
	size_t selection_count(EntityType type);
	bool select_all(EntityType type);

	std::optional<Entity> first_selected_entity();
	std::optional<Entity> first_selected_building();
	std::optional<Entity> first_selected_worker();

	bool try_select(EntityType type, unsigned playerid);
	bool find_idle_villager(unsigned playerid, bool focus_immediately = false);
	void focus_camera(const Entity &ent);

	void load();

	void idle(Engine &e);
	void idle_game();
	void idle_editor(Engine &e);
	void show_multiplayer_game();

	void try_kill_first_entity();

	void show_world();
	void update_fog();
	uint8_t tile_fog(int x, int y) const noexcept;
	uint8_t tile_fog_threadsafe(int x, int y) const noexcept;

	void show_mph_tbl(Frame&);
	void show_editor_scenario();

	void show_hud_selection(float left, float top, float menubar_h);
	void show_minimap(float left, float top, float menubar_w, float menubar_h);
	bool minimap_left_input();
	bool minimap_right_input();
	void show_status_line(float left, float top);
	void show_idle_villager_badge();

	void str2(const ImVec2 &pos, const char *text, bool invert=false);
	void strnum(const ImVec2 &pos, int v);

	void str_scream(const char *txt);

	const gfx::ImageRef &imgtile(uint16_t v);

	void set_scn(io::Scenario&);

	/** Own units in the selection, if \a filter accepts them. */
	std::vector<IdPoolRef> selected_units(bool (*filter)(EntityType) = nullptr);
	FormationMode formation();
	AttackPriority priority();
	void set_formation(FormationMode mode);
	void set_priority(AttackPriority p);
	/** Send the selection somewhere, in formation if there is more than one. */
	bool order_move(unsigned tx, unsigned ty, bool attack);
	void order_shelter(bool everybody);
	void order_ungarrison(bool everybody);
	bool try_unit_hotkey(char key, bool repeat);
	void unit_hotkey_up(char key);
	/** True while it is not clear yet whether A is tapped or held. */
	bool attack_key_pending() const;
	/** Returns false if there was nothing to cancel. */
	bool cancel_attack_move();
	void clear_commands();

	void try_open_build_menu();
	bool try_build_hotkey(char key);
	bool try_train_hotkey(char key);
	bool build_menu_open() const noexcept { return build_menu >= 0; }
	void close_build_menu() noexcept { build_menu = -1; }
	bool is_placing() const noexcept { return placing >= 0; }
	void cancel_placement() noexcept { placing = -1; }
	bool placement_valid(EntityType type, int tx, int ty);

	void show_debug(bool &open);
private:
	void play_sfx(SfxId id, int loops=0);
	void play_select_sfx(const Entity &sel);
	void play_world_sfx(SfxId id, float wx, float wy, unsigned owner_pid);
	void draw_tile(uint16_t id, uint8_t h, int x, int y, const ImVec2 &size, ImU32 col);
	void show_terrain();
	/** Show user selected entities. */
	void show_selections();
	void show_target_flashes();
	void show_entities();
	void show_projectiles();
	void show_building_progress();
	void show_particles();
	void show_placement();
	void tick_ambience();
	bool pick_tile(float mx, float my, int &tx, int &ty);
	void play_move_sfx(EntityType type);
	void arm_attack_move();
	void attack_move_click();
	void send_settings(bool smart_seek, bool auto_shelter);
	bool command_button(const char *name, const char *label, float x, float y, float w, float h, bool active, const char *help);
	void show_unit_commands(float x0, float y0);
	void show_tower_commands(const Entity &tower, float x0, float y0);
	float show_town_bell(float y);
	void show_unit_signs();

	void load_entities();

	void update_origin();
	void update_zoom();
	void update_smooth_units();
	/** Screen position of a unit, filtered such that it glides between simulation steps. */
	ImVec2 unit_pos(const Entity &ent);
	/** Mouse position in window coordinates, also while drawing the zoomed world. */
	ImVec2 screen_mouse() const;
	void show_rally();
	bool try_rally(bool clear);
	void show_resource_strip(float menubar_left, float y);

	bool point_in_hud(float x, float y) const;
	void game_mouse_process();
	void mouse_left_process();
	void mouse_right_process();
	void update_hover_and_preview();
	void filter_area_selection(std::vector<IdPoolRef> &refs) const;

	bool menu_btn(ImTextureID tex, const Assets &a, const char *lbl, float x, float scale, bool small);
	bool frame_btn(const BackgroundColors &col, const char *lbl, float x, float y, float w, float h, float scale, bool invert=false);

	void collect(std::vector<IdPoolRef> &refs, const SDL_Rect &area, bool filter=true);
	void collect(std::vector<IdPoolRef> &refs, float mx, float my, bool filter=true);

	void image(const gfx::ImageRef &ref, float x, float y, float scale);

	unsigned player_index() const;
};

}

}
