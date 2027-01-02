#include "../engine.hpp"

#include "menu_theme.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>

namespace aoe {

using namespace ui;

static const char *age_name(unsigned age) {
	static const char *names[] = { "Stone Age", "Tool Age", "Bronze Age", "Iron Age" };
	return names[std::clamp(age, 1u, 4u) - 1];
}

static std::string date_text(int64_t when) {
	std::time_t t = (std::time_t)when;
	char buf[64] = "";
	if (const std::tm *tm = std::localtime(&t))
		std::strftime(buf, sizeof buf, "%b %d, %Y  %I:%M %p", tm);
	return buf;
}

static std::string duration_text(uint64_t ticks) {
	const unsigned s = (unsigned)(ticks / DEFAULT_TICKS_PER_SECOND);
	char buf[32];
	snprintf(buf, sizeof buf, "%u:%02u:%02u", s / 3600, s / 60 % 60, s % 60);
	return buf;
}

void UICache::serialize_view(SaveIO &io) {
	std::array<std::vector<IdPoolRef>, group_count> g(groups);
	std::vector<uint8_t> f(fog);
	unsigned w = fog_w, h = fog_h, player = fog_player;
	float cx = e->cam_x, cy = e->cam_y, z = zoom_target;

	io(cx, cy, z, g, w, h, player, f);
	if (!io.loading())
		return;

	const Terrain &t = e->gv.t;
	SaveIO::check(w == t.w && h == t.h && f.size() == (size_t)w * h);

	selected.clear();
	groups = g;
	e->cam_x = cx;
	e->cam_y = cy;
	cam_started = true;
	zoom = zoom_target = std::clamp(z, zoom_min, zoom_max);

	fog = f;
	fog_w = w;
	fog_h = h;
	fog_seed = t.seed;
	fog_player = player;
	fog_hash = minimap_fog_hash = 0;
}

bool Engine::can_save() const noexcept {
	return menu_state == MenuState::singleplayer_game && client && client->connected() && !cv.gameover && view_pending.empty() && !gv.entities.empty();
}

SaveInfo Engine::describe_game() {
	SaveInfo info;
	info.time = (int64_t)std::time(nullptr);
	info.ticks = gv.ticks;
	info.players = gv.players.empty() ? 0 : (unsigned)gv.players.size() - first_player_idx;
	info.map_size = gv.t.w;
	if (cv.playerindex < gv.players.size()) {
		const PlayerView &pv = gv.players[cv.playerindex];
		info.age = pv.age;
		if (pv.init.civ >= 0 && (size_t)pv.init.civ < old_lang.civ_names.size())
			info.civ = old_lang.civ_names[(size_t)pv.init.civ];
	}
	return info;
}

bool Engine::save_game(const std::string &file, const std::string &title, bool automatic) {
	ZoneScoped;
	LocalClient *lc = can_save() ? dynamic_cast<LocalClient*>(client.get()) : nullptr;
	if (!lc)
		return false;

	try {
		SaveData data;
		data.info = describe_game();
		data.info.title = title;
		if (!lc->save(data))
			return false;

		SaveIO view;
		ui.serialize_view(view);
		data.view = view.data();
		save_write(file, data);
	} catch (const std::exception &e) {
		fprintf(stderr, "%s: %s\n", __func__, e.what());
		ui.show_notice(std::string(automatic ? "Automatic save failed: " : "The game was not saved: ") + e.what());
		return false;
	}
	ui.show_notice(automatic ? "Game saved automatically" : "Game saved as \"" + title + "\"");
	return true;
}

void Engine::quick_save() {
	save_game(save_path("Quick save"), "Quick save");
}

void Engine::autosave() {
	autosave_timer = 0.0f;

	// replace the oldest one
	const std::vector<SaveInfo> list(save_list());
	std::string file, title;
	int64_t oldest = 0;
	for (unsigned i = 1; i <= autosave_count; ++i) {
		const std::string name("Automatic save " + std::to_string(i)), path(save_path(name));
		auto it = std::find_if(list.begin(), list.end(), [&](const SaveInfo &s) { return s.file == path; });
		const int64_t time = it == list.end() ? -1 : it->time;
		if (file.empty() || time < oldest) {
			file = path;
			title = name;
			oldest = time;
		}
	}
	save_game(file, title, true);
}

void Engine::show_save_dialog(bool open) {
	const char *id = "Save Game";
	if (open) {
		SaveInfo info(describe_game());
		save_name = (info.civ.empty() ? std::string() : info.civ + " - ") + age_name(info.age);
		save_error.clear();
		ImGui::OpenPopup(id);
	}

	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (!ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove))
		return;

	ImGui::TextUnformatted("Name of this save:");
	if (ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();
	ImGui::PushItemWidth(360);
	bool enter = ImGui::InputText("##save_name", save_name, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
	ImGui::PopItemWidth();
	if (save_name.size() > 50)
		save_name.resize(50);

	const bool named = save_name.find_first_not_of(' ') != std::string::npos;
	const std::string file(named ? save_path(save_name) : "");
	const bool replace = save_exists(file);
	ImGui::TextUnformatted(!save_error.empty() ? save_error.c_str() : replace ? "This replaces the save with the same name." : " ");

	ImGui::BeginDisabled(!named);
	if (ImGui::Button(replace ? "Replace" : "Save", ImVec2(110, 0)) || (enter && named)) {
		sfx.play_sfx(SfxId::ui_click);
		suppress_enter_up = enter; // would open the chat
		if (save_game(file, save_name))
			ImGui::CloseCurrentPopup();
		else
			save_error = can_save() ? ui.notice() : "The match is over.";
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button("Cancel", ImVec2(110, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
		sfx.play_sfx(SfxId::ui_click);
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

void Engine::show_saved_games() {
	ZoneScoped;
	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(vp->WorkPos);
	ImGui::SetNextWindowSize(vp->WorkSize);

	Frame f;
	if (!f.begin("saved games", ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBackground))
		return;

	ScopedMenuTheme theme;
	const BackgroundColors &col = assets->bkg_cols.at(io::DrsId::bkg_singleplayer);
	ImDrawList *dl = ImGui::GetWindowDrawList();

	const float sx = vp->WorkSize.x / 1024.0f, sy = vp->WorkSize.y / 768.0f;
	auto X = [&](float rx) { return vp->WorkPos.x + rx * sx; };
	auto Y = [&](float ry) { return vp->WorkPos.y + ry * sy; };

	{
		FontGuard fg(fnt.copper2);
		ImGui::SetCursorPosY(30.0f * sy);
		f.str2("Saved Games", TextHalign::center);
	}

	draw_beveled_panel(dl, X(64), Y(96), 896 * sx, 568 * sy, col, 185);
	ImGui::SetCursorScreenPos(ImVec2(X(80), Y(112)));

	std::string load, remove;
	if (saves.empty()) {
		ImGui::TextUnformatted("There are no saved games yet. Choose Menu and then Save Game while you play.");
	} else if (ImGui::BeginTable("##saves", 6, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH, ImVec2(864 * sx, 536 * sy))) {
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 2.6f);
		ImGui::TableSetupColumn("Saved on", ImGuiTableColumnFlags_WidthStretch, 2.3f);
		ImGui::TableSetupColumn("You", ImGuiTableColumnFlags_WidthStretch, 2.2f);
		ImGui::TableSetupColumn("Played", ImGuiTableColumnFlags_WidthStretch, 0.9f);
		ImGui::TableSetupColumn("##load", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("##delete", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableHeadersRow();

		for (const SaveInfo &s : saves) {
			ImGui::PushID(s.file.c_str());
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(s.title.c_str());
			ImGui::TableNextColumn();
			if (s.usable) {
				ImGui::TextUnformatted(date_text(s.time).c_str());
				ImGui::TableNextColumn();
				ImGui::Text("%s, %s", s.civ.c_str(), age_name(s.age));
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(duration_text(s.ticks).c_str());
			} else {
				ImGui::TextUnformatted("From another game version");
				ImGui::TableNextColumn();
				ImGui::TableNextColumn();
			}
			ImGui::TableNextColumn();
			ImGui::BeginDisabled(!s.usable);
			if (ImGui::Button("Load"))
				load = s.file;
			ImGui::EndDisabled();
			ImGui::TableNextColumn();
			if (save_deleting == s.file) {
				if (ImGui::Button("Really delete?"))
					remove = s.file;
			} else if (ImGui::Button("Delete")) {
				sfx.play_sfx(SfxId::ui_click);
				save_deleting = s.file;
			}
			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	if (!load.empty()) {
		sfx.play_sfx(SfxId::ui_click);
		load_game(load);
	}
	if (!remove.empty()) {
		sfx.play_sfx(SfxId::ui_click);
		save_remove(remove);
		saves = save_list();
		save_deleting.clear();
	}

	if (classic_button("##saves_cancel", "Cancel", X(322), Y(694), 380 * sx, 48 * sy, col, sfx))
		next_menu_state = MenuState::singleplayer_menu;
}

}
