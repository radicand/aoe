#include "../engine.hpp"
#include "../net/webrtc_transport.hpp"
#include "../world/production.hpp"
#include "../world/game/game_settings.hpp"
#include "menu_theme.hpp"
#include "fullscreenmenu.hpp"
#include <string.hpp>

#include <imgui.h>
#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <vector>

namespace aoe {

using namespace ui;

namespace {

static const char *channel_label(ChatChannel ch) noexcept {
	switch (ch) {
	case ChatChannel::allies: return "Allies";
	case ChatChannel::coop:   return "Co-op";
	case ChatChannel::system: return "System";
	default:                  return "All";
	}
}

static ChatChannel next_chat_channel(ChatChannel ch) noexcept {
	switch (ch) {
	case ChatChannel::all:    return ChatChannel::allies;
	case ChatChannel::allies: return ChatChannel::coop;
	default:                  return ChatChannel::all;
	}
}

static const char *mp_map_size_label(unsigned w) noexcept {
	if (w <= 72)  return "Tiny";
	if (w <= 96)  return "Small";
	if (w <= 120) return "Medium";
	if (w <= 144) return "Large";
	if (w <= 200) return "Huge";
	return "Gigantic";
}

static const char *mp_age_label(int age) noexcept {
	switch (age) {
	case 2:  return "Tool Age";
	case 3:  return "Bronze Age";
	case 4:  return "Iron Age";
	default: return "Stone Age";
	}
}

static const char *mp_difficulty_label(unsigned d) noexcept {
	static const char *names[5] = { "Easiest", "Easy", "Moderate", "Hard", "Hardest" };
	return names[d < 5 ? d : 1];
}

static const char *mp_res_preset_label(const Resources &r) noexcept {
	if (r.food >= 10000) return "Death Match";
	if (r.food >= 1000)  return "High";
	if (r.food >= 500)   return "Medium";
	return "Default";
}

static std::string trim_copy(const std::string &s) {
	size_t a = 0, b = s.size();
	while (a < b && std::isspace((unsigned char)s[a])) ++a;
	while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
	return s.substr(a, b - a);
}

// Parse optional "host:port" (IPv4 or hostname; leaves IPv6 "[::1]:port" or plain "::1" intact)
static void parse_host_port(const char *raw, std::string &out_host, uint16_t &io_port) {
	std::string s = trim_copy(raw ? raw : "");
	if (s.empty()) {
		out_host = "127.0.0.1";
		return;
	}
	if (s.front() == '[') {
		size_t rb = s.find(']');
		if (rb != std::string::npos) {
			out_host = s.substr(1, rb - 1);
			if (rb + 1 < s.size() && s[rb + 1] == ':') {
				int p = std::atoi(s.substr(rb + 2).c_str());
				if (p >= 1 && p <= 65535)
					io_port = (uint16_t)p;
			}
			return;
		}
	}
	size_t first_colon = s.find(':');
	size_t last_colon = s.rfind(':');
	if (first_colon != std::string::npos && first_colon == last_colon) {
		int p = std::atoi(s.substr(last_colon + 1).c_str());
		if (p >= 1 && p <= 65535) {
			out_host = s.substr(0, last_colon);
			io_port = (uint16_t)p;
			return;
		}
	}
	out_host = s;
}

static void render_chat_entry_line(const ChatEntry &ce, bool wrapped = true) {
	ImVec4 col = mp_player_color(ce.player_color);
	if (ce.channel == ChatChannel::system) {
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.96f, 0.84f, 0.48f, 1.0f));
		if (wrapped)
			ImGui::TextWrapped("* %s", ce.text.c_str());
		else
			ImGui::Text("* %s", ce.text.c_str());
		ImGui::PopStyleColor();
		return;
	}

	std::string prefix;
	if (ce.channel == ChatChannel::allies)
		prefix = "[Allies] ";
	else if (ce.channel == ChatChannel::coop)
		prefix = "[Co-op] ";

	if (!prefix.empty()) {
		ImVec4 pcol = (ce.channel == ChatChannel::coop)
			? ImVec4(0.38f, 0.92f, 0.96f, 1.0f)
			: ImVec4(0.52f, 0.95f, 0.56f, 1.0f);
		ImGui::PushStyleColor(ImGuiCol_Text, pcol);
		ImGui::TextUnformatted(prefix.c_str());
		ImGui::PopStyleColor();
		ImGui::SameLine(0.0f, 0.0f);
	}

	if (!ce.sender.empty()) {
		ImGui::PushStyleColor(ImGuiCol_Text, col);
		ImGui::Text("%s: ", ce.sender.c_str());
		ImGui::PopStyleColor();
		ImGui::SameLine(0.0f, 0.0f);
	}

	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.96f, 0.94f, 0.88f, 1.0f));
	if (wrapped)
		ImGui::TextWrapped("%s", ce.text.c_str());
	else
		ImGui::TextUnformatted(ce.text.c_str());
	ImGui::PopStyleColor();
}

} // namespace

// ============================================================================
// Chat Submission, On-Screen Fading Overlay & In-Game Chat Dialogs
// ============================================================================

void Engine::submit_chat_line(bool close_after) {
	std::string trimmed = trim_copy(chat_line);
	chat_line.clear();

	if (trimmed.empty()) {
		if (close_after) {
			show_chat = false;
			suppress_enter_up = true;
		}
		return;
	}

	if (trimmed == "/clear" || trimmed == "/cls") {
		chat.clear();
		chat_entries.clear();
	} else {
		ChatChannel ch = chat_channel;
		std::string body = trimmed;
		auto strip_prefix = [&](const char *pfx, ChatChannel target) {
			size_t n = std::strlen(pfx);
			if (body.size() > n && strncasecmp(body.c_str(), pfx, n) == 0) {
				ch = target;
				body = trim_copy(body.substr(n));
				return true;
			}
			return false;
		};
		if (!strip_prefix("/all ", ChatChannel::all))
			if (!strip_prefix("/ally ", ChatChannel::allies))
				if (!strip_prefix("/team ", ChatChannel::allies))
					if (!strip_prefix("/a ", ChatChannel::allies))
						if (!strip_prefix("/coop ", ChatChannel::coop))
							strip_prefix("/c ", ChatChannel::coop);

		if (!body.empty() && client) {
			client->send_chat_text(body, ch);
			scroll_to_bottom = true;
		}
	}

	if (close_after) {
		show_chat = false;
		suppress_enter_up = true;
	}
}

void Engine::show_chat_line(ui::Frame &f) {
	ImGui::PushItemWidth(-1);
	if (f.text("##chat_input", chat_line, ImGuiInputTextFlags_EnterReturnsTrue)) {
		bool in_quick_bar = show_chat && (menu_state == MenuState::multiplayer_game || menu_state == MenuState::singleplayer_game);
		submit_chat_line(in_quick_bar);
		if (!in_quick_bar)
			ImGui::SetKeyboardFocusHere(-1);
	}
	ImGui::PopItemWidth();
}

void Engine::show_chat_overlay(float menubar_left, float menubar_bottom, float scale) {
	if (!ui::bkg || chat_entries.empty())
		return;

	double now = ImGui::GetTime();
	static constexpr double kShowSec = 12.0;
	static constexpr double kFadeSec = 2.0;
	static constexpr size_t kMaxLines = 8;

	std::vector<const ChatEntry*> visible;
	visible.reserve(kMaxLines);
	for (auto it = chat_entries.rbegin(); it != chat_entries.rend() && visible.size() < kMaxLines; ++it) {
		double age = now - it->received_at;
		if (age >= 0.0 && age < kShowSec)
			visible.push_back(&(*it));
	}
	if (visible.empty())
		return;
	std::reverse(visible.begin(), visible.end());

	FontGuard fg_ov(fnt.arial);
	ImFont *font = ImGui::GetFont();
	float fsize = ImGui::GetFontSize();
	float line_h = fsize + 4.0f * scale;
	float x = menubar_left + 12.0f * scale;
	float y = menubar_bottom + 8.0f * scale;

	for (const ChatEntry *ce : visible) {
		double age = now - ce->received_at;
		float alpha_f = (age > kShowSec - kFadeSec)
			? (float)std::clamp((kShowSec - age) / kFadeSec, 0.0, 1.0)
			: 1.0f;
		uint8_t a = (uint8_t)(alpha_f * 255.0f);
		uint8_t bg_a = (uint8_t)(alpha_f * 150.0f);

		std::string prefix;
		if (ce->channel == ChatChannel::system)
			prefix = "* ";
		else {
			if (ce->channel == ChatChannel::allies) prefix += "[Allies] ";
			else if (ce->channel == ChatChannel::coop) prefix += "[Co-op] ";
			if (!ce->sender.empty()) prefix += ce->sender + ": ";
		}
		std::string full = prefix + ce->text;
		ImVec2 full_sz = font ? font->CalcTextSizeA(fsize, FLT_MAX, 0.0f, full.c_str()) : ImGui::CalcTextSize(full.c_str());

		ui::bkg->AddRectFilled(
			ImVec2(x - 5.0f * scale, y - 1.5f * scale),
			ImVec2(x + full_sz.x + 6.0f * scale, y + fsize + 2.0f * scale),
			IM_COL32(10, 8, 6, bg_a), 2.0f);

		ImU32 shadow = IM_COL32(0, 0, 0, a);
		if (ce->channel == ChatChannel::system) {
			draw_shadow_text(ui::bkg, font, fsize, ImVec2(x, y), full.c_str(), IM_COL32(246, 214, 122, a), shadow);
		} else {
			ImU32 pcol = (ce->channel == ChatChannel::coop)
				? IM_COL32(96, 235, 245, a)
				: (ce->channel == ChatChannel::allies ? IM_COL32(132, 242, 144, a) : mp_player_color_u32(ce->player_color, a));
			ImVec2 pfx_sz = font ? font->CalcTextSizeA(fsize, FLT_MAX, 0.0f, prefix.c_str()) : ImGui::CalcTextSize(prefix.c_str());
			draw_shadow_text(ui::bkg, font, fsize, ImVec2(x, y), prefix.c_str(), pcol, shadow);
			draw_shadow_text(ui::bkg, font, fsize, ImVec2(x + pfx_sz.x, y), ce->text.c_str(), IM_COL32(250, 246, 236, a), shadow);
		}
		y += line_h;
	}
}

void Engine::show_ingame_chat_ui(float menubar_left, float menubar_bottom, float scale) {
	if (!show_chat && !show_chat_history)
		return;

	ScopedMenuTheme theme;
	Assets &a = *assets.get();
	const BackgroundColors &col = a.bkg_cols.at(io::DrsId::bkg_multiplayer);
	ImGuiViewport *vp = ImGui::GetMainViewport();

	// 1) Quick Enter chat input bar (slim bottom-left bar above HUD)
	if (show_chat && !show_chat_history) {
		float bar_w = std::min(560.0f * scale, vp->WorkSize.x - 24.0f * scale);
		float bar_h = 44.0f * scale;
		float bx = menubar_left + 12.0f * scale;
		float by = vp->WorkPos.y + vp->WorkSize.y - 178.0f * scale;

		ImGui::SetNextWindowPos(ImVec2(bx, by));
		ImGui::SetNextWindowSize(ImVec2(bar_w, bar_h));
		Frame f;
		if (f.begin("##QuickChatBar", show_chat, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar)) {
			ImDrawList *dl = ImGui::GetWindowDrawList();
			draw_beveled_border(dl, bx, by, bar_w, bar_h, col, false);

			std::string ch_btn = std::string("[") + channel_label(chat_channel) + "]##qch";
			if (ImGui::Button(ch_btn.c_str(), ImVec2(76.0f * scale, 0))) {
				sfx.play_sfx(SfxId::ui_click);
				chat_channel = next_chat_channel(chat_channel);
				chat_focus = true;
			}
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("Click to switch chat channel (All / Allies / Co-op)");

			ImGui::SameLine();
			if (chat_focus) {
				ImGui::SetKeyboardFocusHere();
				chat_focus = false;
			}
			ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x - 62.0f * scale);
			if (ImGui::InputText("##quick_chat_input", chat_line, ImGuiInputTextFlags_EnterReturnsTrue))
				submit_chat_line(true);
			ImGui::PopItemWidth();

			ImGui::SameLine();
			if (ImGui::Button("Send##qsend", ImVec2(-1, 0))) {
				sfx.play_sfx(SfxId::ui_click);
				submit_chat_line(true);
			}
		}
		return;
	}

	// 2) Full Chat History & Channel Dialog (opened via top-bar "Chat" button)
	if (show_chat_history) {
		float win_w = std::min(500.0f * scale, vp->WorkSize.x - 24.0f * scale);
		float win_h = std::min(320.0f * scale, vp->WorkSize.y * 0.45f);
		float wx = menubar_left + 12.0f * scale;
		float wy = menubar_bottom + 8.0f * scale;

		ImGui::SetNextWindowPos(ImVec2(wx, wy), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_FirstUseEver);

		Frame f;
		if (f.begin("Chat##HistoryDialog", show_chat_history, ImGuiWindowFlags_NoCollapse)) {
			ImVec2 wp = ImGui::GetWindowPos();
			ImVec2 ws = ImGui::GetWindowSize();
			draw_beveled_border(ImGui::GetWindowDrawList(), wp.x, wp.y, ws.x, ws.y, col, false);

			// Channel selector buttons
			ImGui::TextUnformatted("Send to:");
			ImGui::SameLine();
			auto chan_btn = [&](const char *lbl, ChatChannel ch) {
				bool active = (chat_channel == ch);
				if (active)
					ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.48f, 0.35f, 0.14f, 1.0f));
				if (ImGui::SmallButton(lbl)) {
					sfx.play_sfx(SfxId::ui_click);
					chat_channel = ch;
				}
				if (active)
					ImGui::PopStyleColor();
			};
			chan_btn("All", ChatChannel::all); ImGui::SameLine();
			chan_btn("Allies", ChatChannel::allies); ImGui::SameLine();
			chan_btn("Co-op", ChatChannel::coop);
			ImGui::SameLine();
			ImGui::TextDisabled("  (/all, /ally, /coop)");

			float history_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 36.0f);
			{
				Child ch;
				if (ch.begin("ChatHistoryScroll", ImVec2(-1, history_h), true)) {
					for (const ChatEntry &ce : chat_entries)
						render_chat_entry_line(ce, true);

					if (scroll_to_bottom || ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 8.0f) {
						scroll_to_bottom = false;
						ImGui::SetScrollHereY(1.0f);
					}
				}
			}

			if (chat_focus) {
				ImGui::SetKeyboardFocusHere();
				chat_focus = false;
			}
			ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x - 120.0f);
			if (ImGui::InputText("##hist_chat_input", chat_line, ImGuiInputTextFlags_EnterReturnsTrue)) {
				submit_chat_line(false);
				ImGui::SetKeyboardFocusHere(-1);
			}
			ImGui::PopItemWidth();
			ImGui::SameLine();
			if (ImGui::Button("Send##hsend", ImVec2(54.0f, 0))) {
				sfx.play_sfx(SfxId::ui_click);
				submit_chat_line(false);
			}
			ImGui::SameLine();
			if (ImGui::Button("Close##hclose", ImVec2(-1, 0))) {
				sfx.play_sfx(SfxId::ui_click);
				show_chat_history = false;
			}
		}
	}
}

// ============================================================================
// Screen 1: Multiplayer Connection Menu (MenuState::multiplayer_menu)
// ============================================================================

void Engine::show_multiplayer_menu() {
	ZoneScoped;
	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(vp->WorkPos);
	ImGui::SetNextWindowSize(vp->WorkSize);

	Frame f;
	if (!f.begin("multiplayer menu", ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBackground))
		return;

	ScopedMenuTheme theme;
	Assets &a = *assets.get();
	const BackgroundColors &col = a.bkg_cols.at(io::DrsId::bkg_multiplayer);
	ImDrawList *dl = ImGui::GetWindowDrawList();

	const float sx = vp->WorkSize.x / 1024.0f;
	const float sy = vp->WorkSize.y / 768.0f;
	auto X = [&](float rx) { return vp->WorkPos.x + rx * sx; };
	auto Y = [&](float ry) { return vp->WorkPos.y + ry * sy; };
	auto W = [&](float rw) { return rw * sx; };
	auto H = [&](float rh) { return rh * sy; };

	// Title
	{
		FontGuard fg(fnt.copper2);
		ImGui::SetCursorPosY(30.0f * sy);
		f.str2("Multiplayer", TextHalign::center);
	}

	// Player Name Bar
	draw_beveled_panel(dl, X(64), Y(96), W(896), H(66), col, 178);
	{
		FontGuard fg(fnt.copper);
		draw_shadow_text(dl, ImGui::GetFont(), ImGui::GetFontSize(),
			ImVec2(X(84), Y(116)), "Your Name:", IM_COL32(248, 240, 220, 255));
	}
	ImGui::SetCursorScreenPos(ImVec2(X(265), Y(113)));
	ImGui::PushItemWidth(W(360));
	ImGui::InputText("##mp_username", username);
	ImGui::PopItemWidth();
	if (username.size() > 36)
		username.resize(36);

	ImGui::SetCursorScreenPos(ImVec2(X(650), Y(118)));
	ImGui::TextColored(ImVec4(0.84f, 0.78f, 0.62f, 1.0f), "LAN IP: %s", local_ipv4_cached.empty() ? "127.0.0.1" : local_ipv4_cached.c_str());

	// Mode Selector Tabs
	if (classic_button("##tab_online", "Online (Room Code / P2P)", X(64), Y(178), W(438), H(44), col, sfx, mp_tab == 0, false,
		"Host or join over the internet behind home routers without manual port forwarding"))
		mp_tab = 0;

	if (classic_button("##tab_tcp", "Direct TCP/IP & LAN", X(522), Y(178), W(438), H(44), col, sfx, mp_tab == 1, false,
		"Host or join directly by IPv4/IPv6/hostname, automatic UPnP port forwarding, or local LAN browser"))
		mp_tab = 1;

	bool name_valid = !isspace(username);

	if (mp_tab == 0) {
		// Left Card: Host Online Game (WebRTC P2P + TCP/LAN simultaneously)
		draw_beveled_panel(dl, X(64), Y(238), W(438), H(426), col, 185);
		{
			FontGuard fg(fnt.copper);
			draw_shadow_text(dl, ImGui::GetFont(), ImGui::GetFontSize(),
				ImVec2(X(86), Y(256)), "Host Online Game", IM_COL32(255, 224, 118, 255));
		}
		ImGui::SetCursorScreenPos(ImVec2(X(86), Y(296)));
		ImGui::PushTextWrapPos(X(480));
		ImGui::TextUnformatted("Start a decentralized game behind your router. You receive a short Room Code (e.g. BRONZE-7429) to share with friends - no router configuration required.");
		ImGui::PopTextWrapPos();
		ImGui::SetCursorScreenPos(ImVec2(X(86), Y(372)));
		ImGui::PushTextWrapPos(X(480));
		ImGui::TextColored(ImVec4(0.68f, 0.92f, 0.72f, 1.0f), "Supports Co-op (multiple players sharing 1 civilization) and simultaneous LAN / TCP/IP joins!");
		ImGui::PopTextWrapPos();

		ImGui::SetCursorScreenPos(ImVec2(X(86), Y(448)));
		ImGui::Checkbox("Also auto-open TCP port via UPnP / NAT-PMP", &upnp_enabled);

		ImGui::SetCursorScreenPos(ImVec2(X(86), Y(484)));
		ImGui::TextUnformatted("Local TCP Port:");
		ImGui::SameLine();
		ImGui::PushItemWidth(W(120));
		ImGui::InputScalar("##online_port", ImGuiDataType_U16, &connection_port);
		ImGui::PopItemWidth();

		if (!webrtc_p2p_supported()) {
			ImGui::SetCursorScreenPos(ImVec2(X(86), Y(526)));
			ImGui::PushTextWrapPos(X(480));
			ImGui::TextColored(ImVec4(0.98f, 0.72f, 0.34f, 1.0f), "Note: WebRTC P2P library not enabled in this build. Hosting will use Direct TCP/IP + UPnP/NAT-PMP + LAN.");
			ImGui::PopTextWrapPos();
		}

		if (classic_button("##host_online_btn", "Host Online Room", X(112), Y(590), W(340), H(48), col, sfx, false, !name_valid,
			name_valid ? nullptr : "Enter your player name above first")) {
			cfg.username = username;
			cfg.upnp_enabled = upnp_enabled;
			start_server(connection_port, webrtc_p2p_supported());
		}

		// Right Card: Join by Room Code
		draw_beveled_panel(dl, X(522), Y(238), W(438), H(426), col, 185);
		{
			FontGuard fg(fnt.copper);
			draw_shadow_text(dl, ImGui::GetFont(), ImGui::GetFontSize(),
				ImVec2(X(544), Y(256)), "Join by Room Code", IM_COL32(255, 224, 118, 255));
		}
		ImGui::SetCursorScreenPos(ImVec2(X(544), Y(296)));
		ImGui::PushTextWrapPos(X(938));
		ImGui::TextUnformatted("Enter the Room Code shared by the host to establish a direct encrypted peer-to-peer connection through both routers.");
		ImGui::PopTextWrapPos();

		ImGui::SetCursorScreenPos(ImVec2(X(544), Y(384)));
		ImGui::TextUnformatted("Room Code:");
		ImGui::SetCursorScreenPos(ImVec2(X(544), Y(410)));
		ImGui::PushItemWidth(W(290));
		ImGui::InputTextWithHint("##room_code_in", "e.g. BRONZE-7429", room_code_input, sizeof(room_code_input), ImGuiInputTextFlags_CharsUppercase);
		ImGui::PopItemWidth();
		ImGui::SameLine();
		if (ImGui::Button("Paste##rc", ImVec2(W(88), 0))) {
			if (char *clip = SDL_GetClipboardText()) {
				std::string c = trim_copy(clip);
				std::transform(c.begin(), c.end(), c.begin(), [](unsigned char ch) { return (char)std::toupper(ch); });
				strncpy0(room_code_input, c.c_str(), sizeof(room_code_input));
				SDL_free(clip);
			}
		}

		ImGui::SetCursorScreenPos(ImVec2(X(544), Y(456)));
		ImGui::TextDisabled("Signaling: %s", cfg.signaling_broker.c_str());

		bool code_valid = name_valid && !trim_copy(room_code_input).empty();
		const char *join_tip = !name_valid ? "Enter your player name above first"
			: (trim_copy(room_code_input).empty() ? "Enter the host's Room Code" : nullptr);

		if (classic_button("##join_online_btn", "Join Online Room", X(570), Y(590), W(340), H(48), col, sfx, false, !code_valid, join_tip)) {
			cfg.username = username;
			join_online_room(trim_copy(room_code_input));
		}
	} else {
		// TAB 1: Direct TCP/IP & LAN
		// Left Panel: Host / Direct IP Join
		draw_beveled_panel(dl, X(64), Y(238), W(438), H(426), col, 185);
		{
			FontGuard fg(fnt.copper);
			draw_shadow_text(dl, ImGui::GetFont(), ImGui::GetFontSize(),
				ImVec2(X(86), Y(256)), "Host TCP/IP Server", IM_COL32(255, 224, 118, 255));
		}

		ImGui::SetCursorScreenPos(ImVec2(X(86), Y(294)));
		ImGui::TextUnformatted("Port:");
		ImGui::SameLine();
		ImGui::PushItemWidth(W(110));
		ImGui::InputScalar("##tcp_port", ImGuiDataType_U16, &connection_port);
		ImGui::PopItemWidth();

		ImGui::SetCursorScreenPos(ImVec2(X(86), Y(328)));
		ImGui::Checkbox("Auto-open router port (UPnP / NAT-PMP)", &upnp_enabled);

		if (classic_button("##host_tcp_btn", "Host TCP/IP Game", X(112), Y(366), W(340), H(44), col, sfx, false, !name_valid,
			name_valid ? nullptr : "Enter your player name above first")) {
			cfg.username = username;
			cfg.last_port = connection_port;
			cfg.upnp_enabled = upnp_enabled;
			start_server(connection_port, false);
		}

		// Divider
		dl->AddLine(ImVec2(X(86), Y(428)), ImVec2(X(480), Y(428)), IM_COL32(160, 128, 72, 160), 1.0f);

		{
			FontGuard fg(fnt.copper);
			draw_shadow_text(dl, ImGui::GetFont(), ImGui::GetFontSize(),
				ImVec2(X(86), Y(442)), "Join by IP / Hostname", IM_COL32(255, 224, 118, 255));
		}

		ImGui::SetCursorScreenPos(ImVec2(X(86), Y(482)));
		ImGui::TextUnformatted("Host (IPv4, IPv6, or DNS[:port]):");
		ImGui::SetCursorScreenPos(ImVec2(X(86), Y(508)));
		ImGui::PushItemWidth(W(275));
		ImGui::InputTextWithHint("##tcp_host", "127.0.0.1 or host.example.com", connection_host, sizeof(connection_host));
		ImGui::PopItemWidth();
		ImGui::SameLine();
		if (ImGui::Button("Local##lh", ImVec2(W(100), 0))) {
			sfx.play_sfx(SfxId::ui_click);
			multiplayer_set_localhost();
		}

		if (classic_button("##join_tcp_btn", "Join TCP/IP Game", X(112), Y(590), W(340), H(48), col, sfx, false, !name_valid,
			name_valid ? nullptr : "Enter your player name above first")) {
			std::string h;
			uint16_t p = connection_port;
			parse_host_port(connection_host, h, p);
			cfg.username = username;
			cfg.last_host = h;
			cfg.last_port = p;
			start_client(h.c_str(), p);
		}

		// Right Panel: LAN Games Browser
		draw_beveled_panel(dl, X(522), Y(238), W(438), H(426), col, 185);
		{
			FontGuard fg(fnt.copper);
			draw_shadow_text(dl, ImGui::GetFont(), ImGui::GetFontSize(),
				ImVec2(X(544), Y(256)), "Local Network (LAN) Games", IM_COL32(255, 224, 118, 255));
		}

		auto lan_games = lan_browser.snapshot();
		ImGui::SetCursorScreenPos(ImVec2(X(540), Y(294)));
		{
			Child lc;
			if (lc.begin("LanGamesList", ImVec2(W(402), H(350)), true)) {
				if (lan_games.empty()) {
					ImGui::TextDisabled("Listening for games on your local network (UDP %u)...", (unsigned)LAN_DISCOVERY_PORT);
					ImGui::Spacing();
					ImGui::TextWrapped("Start a game on another computer on the same Wi-Fi/LAN and it will appear here automatically.");
				} else if (ImGui::BeginTable("LanTable", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg)) {
					ImGui::TableSetupColumn("Host", ImGuiTableColumnFlags_WidthStretch);
					ImGui::TableSetupColumn("Players", ImGuiTableColumnFlags_WidthFixed, W(62));
					ImGui::TableSetupColumn("Map", ImGuiTableColumnFlags_WidthFixed, W(62));
					ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, W(64));
					ImGui::TableHeadersRow();

					for (size_t i = 0; i < lan_games.size(); ++i) {
						const LanGameInfo &lg = lan_games[i];
						ImGui::TableNextRow();
						ImGui::PushID((int)i);
						ImGui::TableSetColumnIndex(0);
						ImGui::Text("%s", lg.host_name.c_str());
						ImGui::TextDisabled("%s:%u", lg.ip.c_str(), (unsigned)lg.tcp_port);

						ImGui::TableSetColumnIndex(1);
						ImGui::Text("%u/%u", (unsigned)lg.human_count, (unsigned)lg.slot_count);

						ImGui::TableSetColumnIndex(2);
						ImGui::Text("%u", (unsigned)lg.map_size);

						ImGui::TableSetColumnIndex(3);
						ImGui::BeginDisabled(!name_valid);
						if (ImGui::Button("Join")) {
							sfx.play_sfx(SfxId::ui_click);
							cfg.username = username;
							start_client(lg.ip.c_str(), lg.tcp_port);
						}
						ImGui::EndDisabled();
						ImGui::PopID();
					}
					ImGui::EndTable();
				}
			}
		}
	}

	// Bottom Cancel button (aligned with Singleplayer menu)
	if (classic_button("##mp_cancel", "Cancel", X(322), Y(694), W(380), H(48), col, sfx))
		next_menu_state = MenuState::start;
}

// ============================================================================
// Screen 2: Multiplayer Lobby (MenuState::multiplayer_host)
// ============================================================================

void Engine::show_mph_chat(ui::Frame &f) {
	// Channel toggle + history + input inside Lobby Chat beveled panel
	ImGui::TextUnformatted("Chat:");
	ImGui::SameLine();
	auto chan_btn = [&](const char *lbl, ChatChannel ch) {
		bool active = (chat_channel == ch);
		if (active)
			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.48f, 0.35f, 0.14f, 1.0f));
		if (ImGui::SmallButton(lbl)) {
			sfx.play_sfx(SfxId::ui_click);
			chat_channel = ch;
		}
		if (active)
			ImGui::PopStyleColor();
	};
	chan_btn("All##lch", ChatChannel::all); ImGui::SameLine();
	chan_btn("Allies##lch", ChatChannel::allies); ImGui::SameLine();
	chan_btn("Co-op##lch", ChatChannel::coop);

	float hist_h = std::max(54.0f, ImGui::GetContentRegionAvail().y - 32.0f);
	{
		Child ch;
		if (ch.begin("LobbyChatHistory", ImVec2(-1, hist_h), true)) {
			for (const ChatEntry &ce : chat_entries)
				render_chat_entry_line(ce, true);

			if (scroll_to_bottom) {
				scroll_to_bottom = false;
				ImGui::SetScrollHereY(1.0f);
			}
		}
	}

	ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x - 66.0f);
	if (ImGui::InputText("##lobby_chat_input", chat_line, ImGuiInputTextFlags_EnterReturnsTrue)) {
		submit_chat_line(false);
		ImGui::SetKeyboardFocusHere(-1);
	}
	ImGui::PopItemWidth();
	ImGui::SameLine();
	if (ImGui::Button("Send##lsend", ImVec2(-1, 0))) {
		sfx.play_sfx(SfxId::ui_click);
		submit_chat_line(false);
	}
}

void Engine::show_mph_cfg(ui::Frame &f) {
	ScenarioSettings &scn = cv.scn;
	ImGui::TextColored(ImVec4(0.96f, 0.84f, 0.48f, 1.0f), "Map & Rules");
	ImGui::Separator();
	ImGui::Text("Map Size: %s", mp_map_size_label(scn.width));
	ImGui::Text("Map Type: %s", scn.type == TerrainType::flat ? "Flat" : "Normal");
	ImGui::Text("Starting Age: %s", mp_age_label(scn.age));
	ImGui::Text("Resources: %s", mp_res_preset_label(scn.res));
	ImGui::Text("Population Limit: %u", scn.popcap);
	ImGui::Text("Starting Villagers: %u", scn.villagers);
	ImGui::Text("AI Difficulty: %s", mp_difficulty_label(scn.difficulty));
	ImGui::Text("Reveal Map: %s", scn.explored ? "Yes" : "No");
	ImGui::Text("Full Tech Tree: %s", scn.all_technologies ? "Yes" : "No");
	ImGui::Text("Cheats: %s", scn.cheating ? "Enabled" : "Off");

	// Show your claimed slot's civilization bonus (matching Singleplayer Host!)
	unsigned my_slot = 0;
	auto mit = scn.owners.find(cv.me);
	if (mit != scn.owners.end())
		my_slot = mit->second;
	if (my_slot >= first_player_idx && my_slot < scn.players.size()) {
		int my_civ = scn.players[my_slot].civ;
		ImGui::Spacing();
		ImGui::Separator();
		ImGui::TextColored(ImVec4(0.96f, 0.84f, 0.48f, 1.0f), "%s Bonus:", sp_civ_name(my_civ));
		for (unsigned l = 0; l < 3; ++l) {
			const char *line = civ_bonus_line((unsigned)std::max(0, my_civ), l);
			if (line && *line)
				ImGui::TextWrapped("%s", line);
		}
	}
}

void Engine::show_multiplayer_host() {
	ZoneScoped;
	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(vp->WorkPos);
	ImGui::SetNextWindowSize(vp->WorkSize);

	Frame f;
	if (!f.begin("multiplayer host", ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBackground))
		return;

	ScopedMenuTheme theme;
	Assets &a = *assets.get();
	const BackgroundColors &col = a.bkg_cols.at(io::DrsId::bkg_multiplayer);
	ImDrawList *dl = ImGui::GetWindowDrawList();

	const float sx = vp->WorkSize.x / 1024.0f;
	const float sy = vp->WorkSize.y / 768.0f;
	auto X = [&](float rx) { return vp->WorkPos.x + rx * sx; };
	auto Y = [&](float ry) { return vp->WorkPos.y + ry * sy; };
	auto W = [&](float rw) { return rw * sx; };
	auto H = [&](float rh) { return rh * sy; };

	ScenarioSettings &scn = cv.scn;
	const bool hosting = is_hosting();

	// Keep LAN beacon updated with live lobby counts
	if (hosting) {
		uint8_t n_humans = (uint8_t)std::clamp<size_t>(cv.peers.size(), 1, 255);
		uint8_t n_slots = (uint8_t)std::clamp<size_t>(scn.players.size() > 1 ? scn.players.size() - 1 : 1, 1, 8);
		lan_beacon.update(username, n_humans, n_slots, (uint16_t)scn.width);
	}

	// Title
	{
		FontGuard fg(fnt.copper2);
		ImGui::SetCursorPosY(18.0f * sy);
		f.str2("Multiplayer Game", TextHalign::center);
	}

	// ---- Left-Top Panel: Player & Co-op Slots ----
	draw_beveled_panel(dl, X(32), Y(76), W(642), H(374), col, 185);

	// Slot count bar (Host controls 2..8 slots)
	unsigned slot_count = scn.players.size() > first_player_idx ? (unsigned)(scn.players.size() - first_player_idx) : 0u;
	ImGui::SetCursorScreenPos(ImVec2(X(46), Y(86)));
	ImGui::TextColored(ImVec4(0.96f, 0.84f, 0.48f, 1.0f), "Civilization Slots (%u)", slot_count);
	ImGui::SameLine();
	ImGui::TextDisabled("  (Multiple players can share 1 slot for Co-op!)");

	if (hosting && !multiplayer_ready) {
		ImGui::SetCursorScreenPos(ImVec2(X(560), Y(84)));
		if (ImGui::SmallButton("-##dec_slots") && slot_count > 1) {
			sfx.play_sfx(SfxId::ui_click);
			client->send_players_resize(scn.players.size() - 1);
		}
		ImGui::SameLine();
		ImGui::Text("%u", slot_count);
		ImGui::SameLine();
		if (ImGui::SmallButton("+##inc_slots") && slot_count < max_legacy_players - first_player_idx) {
			sfx.play_sfx(SfxId::ui_click);
			client->send_players_resize(scn.players.size() + 1);
		}
	}

	// Player / Co-op Table
	ImGui::SetCursorScreenPos(ImVec2(X(42), Y(114)));
	{
		Child pf;
		if (pf.begin("PlayerSlotsFrame", ImVec2(W(622), H(326)), false)) {
			unsigned my_slot = 0;
			auto mit = scn.owners.find(cv.me);
			if (mit != scn.owners.end())
				my_slot = mit->second;

			if (ImGui::BeginTable("MpPlayerTable", 5, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg)) {
				ImGui::TableSetupColumn("#",            ImGuiTableColumnFlags_WidthFixed, W(30));
				ImGui::TableSetupColumn("Player / Co-op", ImGuiTableColumnFlags_WidthStretch);
				ImGui::TableSetupColumn("Civilization", ImGuiTableColumnFlags_WidthFixed, W(138));
				ImGui::TableSetupColumn("Team",         ImGuiTableColumnFlags_WidthFixed, W(52));
				ImGui::TableSetupColumn("Status",       ImGuiTableColumnFlags_WidthFixed, W(68));
				ImGui::TableHeadersRow();

				for (unsigned i = first_player_idx; i < scn.players.size(); ++i) {
					PlayerSetting &p = scn.players[i];
					ImGui::TableNextRow();
					ImGui::PushID((int)i);

					// Collect all human peers currently occupying this slot (supports 1 or N co-op partners!)
					std::vector<const ClientInfo*> occupants;
					bool i_am_here = (my_slot == i);
					for (const auto &okv : scn.owners) {
						if (okv.second != i)
							continue;
						auto pit = cv.peers.find(okv.first);
						if (pit != cv.peers.end())
							occupants.push_back(&pit->second);
					}
					bool is_coop = occupants.size() >= 2;
					bool can_edit = !multiplayer_ready && (hosting || i_am_here);

					// Col 0: Color swatch + player number
					ImGui::TableSetColumnIndex(0);
					ImVec4 pcol = mp_player_color((uint8_t)i);
					ImGui::ColorButton("##pcol", pcol, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker, ImVec2(18, 18));

					// Col 1: Occupants & Claim / +Co-op / Open-CPU-Closed controls
					ImGui::TableSetColumnIndex(1);
					if (p.slot_kind == SlotKind::closed) {
						if (hosting && !multiplayer_ready) {
							if (ImGui::SmallButton("Closed##sk")) {
								sfx.play_sfx(SfxId::ui_click);
								client->send_set_player_slot_kind(i, SlotKind::open);
							}
							if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click to switch: Closed -> Open -> Computer");
						} else {
							ImGui::TextDisabled("Closed");
						}
					} else if (p.slot_kind == SlotKind::cpu) {
						if (hosting && !multiplayer_ready) {
							if (ImGui::SmallButton("Computer##sk")) {
								sfx.play_sfx(SfxId::ui_click);
								client->send_set_player_slot_kind(i, SlotKind::closed);
							}
							if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click to switch: Computer -> Closed -> Open");
						} else {
							ImGui::TextColored(ImVec4(0.75f, 0.78f, 0.84f, 1.0f), "Computer (AI)");
						}
					} else {
						// Open / Human slot (1 or N co-op players!)
						if (occupants.empty()) {
							if (!multiplayer_ready) {
								if (ImGui::SmallButton("Claim##cl")) {
									sfx.play_sfx(SfxId::ui_click);
									client->claim_player(i);
								}
								ImGui::SameLine();
							}
							if (hosting && !multiplayer_ready) {
								if (ImGui::SmallButton("Open##sk")) {
									sfx.play_sfx(SfxId::ui_click);
									client->send_set_player_slot_kind(i, SlotKind::cpu);
								}
								if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click to switch to Computer (AI)");
							} else {
								ImGui::TextDisabled("Open");
							}
						} else {
							// Show Join Co-op or Leave action button
							if (!multiplayer_ready) {
								if (i_am_here) {
									if (ImGui::SmallButton("Leave##lv")) {
										sfx.play_sfx(SfxId::ui_click);
										client->claim_player(0);
									}
									if (ImGui::IsItemHovered()) ImGui::SetTooltip("Release this slot");
								} else {
									if (ImGui::SmallButton("+ Co-op##cp")) {
										sfx.play_sfx(SfxId::ui_click);
										client->claim_player(i);
									}
									if (ImGui::IsItemHovered()) ImGui::SetTooltip("Join this civilization in Co-op mode (share units, resources & control)");
								}
								ImGui::SameLine();
							}

							std::string names;
							for (size_t k = 0; k < occupants.size(); ++k) {
								if (k > 0) names += " + ";
								names += occupants[k]->username;
							}
							ImGui::TextColored(pcol, "%s", names.c_str());
							if (is_coop) {
								ImGui::SameLine();
								ImGui::TextColored(ImVec4(0.38f, 0.94f, 0.96f, 1.0f), "[CO-OP %zu]", occupants.size());
							}
						}
					}

					// Col 2: Civilization selector
					ImGui::TableSetColumnIndex(2);
					if (p.slot_kind == SlotKind::closed) {
						ImGui::TextDisabled("-");
					} else if (can_edit && !old_lang.civ_names.empty()) {
						ImGui::PushItemWidth(-1);
						int c = std::clamp(p.civ, 0, (int)old_lang.civ_names.size() - 1);
						if (f.combo("##civ", c, old_lang.civ_names)) {
							p.civ = c;
							client->send_set_player_civ(i, (unsigned)c);
						}
						if (ImGui::IsItemHovered())
							ImGui::SetTooltip("%s", civ_bonus_summary((unsigned)c));
						ImGui::PopItemWidth();
					} else {
						ImGui::TextUnformatted(sp_civ_name(p.civ));
						if (ImGui::IsItemHovered())
							ImGui::SetTooltip("%s", civ_bonus_summary((unsigned)std::max(0, p.civ)));
					}

					// Col 3: Team (- / 1..4)
					ImGui::TableSetColumnIndex(3);
					if (p.slot_kind == SlotKind::closed) {
						ImGui::TextDisabled("-");
					} else {
						std::string tlbl = p.team ? std::to_string(p.team) : "-";
						if (can_edit) {
							if (ImGui::Button((tlbl + "##tm").c_str(), ImVec2(-1, 0))) {
								sfx.play_sfx(SfxId::ui_click);
								unsigned next_t = p.team >= 4 ? 0 : p.team + 1;
								p.team = next_t;
								client->send_set_player_team(i, next_t);
							}
						} else {
							ImGui::TextUnformatted(tlbl.c_str());
						}
					}

					// Col 4: Ready / AI Status
					ImGui::TableSetColumnIndex(4);
					if (p.slot_kind == SlotKind::closed) {
						ImGui::TextDisabled("-");
					} else if (p.slot_kind == SlotKind::cpu) {
						ImGui::TextColored(ImVec4(0.70f, 0.78f, 0.88f, 1.0f), "AI");
					} else if (occupants.empty()) {
						ImGui::TextDisabled("Open");
					} else {
						unsigned rdy = 0;
						for (const ClientInfo *ci : occupants)
							if (ci->is_ready()) ++rdy;
						if (rdy == occupants.size())
							ImGui::TextColored(ImVec4(0.42f, 0.94f, 0.46f, 1.0f), is_coop ? "All Ready" : "Ready");
						else
							ImGui::TextColored(ImVec4(0.96f, 0.78f, 0.34f, 1.0f), is_coop ? "%u/%zu" : "Wait", rdy, occupants.size());
					}

					ImGui::PopID();
				}
				ImGui::EndTable();
			}
		}
	}

	// ---- Left-Bottom Panel: Lobby Chat ----
	draw_beveled_panel(dl, X(32), Y(464), W(642), H(216), col, 185);
	ImGui::SetCursorScreenPos(ImVec2(X(44), Y(474)));
	{
		Child cf;
		if (cf.begin("LobbyChatFrame", ImVec2(W(618), H(196)), false))
			show_mph_chat(f);
	}

	// ---- Right Panel: Connection / NAT / Peers + Settings Summary ----
	draw_beveled_panel(dl, X(690), Y(76), W(302), H(604), col, 185);

	// Host Settings button (matches Singleplayer layout!)
	float right_content_y = Y(92);
	if (hosting) {
		if (classic_button("##mp_settings_btn", "Game Settings", X(704), Y(90), W(274), H(42), col, sfx, false, multiplayer_ready,
			multiplayer_ready ? "Uncheck Ready to edit game settings" : "Configure map, age, resources, pop limit, and AI difficulty")) {
			next_menu_state = MenuState::multiplayer_settings;
		}
		right_content_y = Y(142);
	}

	ImGui::SetCursorScreenPos(ImVec2(X(704), right_content_y));
	{
		Child rc;
		if (rc.begin("LobbyRightPanel", ImVec2(W(274), Y(668) - right_content_y), false)) {
			// Connection & NAT status box
			ImGui::TextColored(ImVec4(0.96f, 0.84f, 0.48f, 1.0f), "Connection (%s)", cv.transport_label.c_str());
			ImGui::Separator();

			if (!active_room_code.empty()) {
				ImGui::Text("Room Code:");
				ImGui::SameLine();
				ImGui::TextColored(ImVec4(0.42f, 0.96f, 0.96f, 1.0f), "%s", active_room_code.c_str());
				ImGui::SameLine();
				if (ImGui::SmallButton("Copy##rcopy")) {
					sfx.play_sfx(SfxId::ui_click);
					SDL_SetClipboardText(active_room_code.c_str());
				}
				if (webrtc_host) {
					WebRtcStatus ws = webrtc_host->status();
					ImGui::TextDisabled("%s", ws.detail.c_str());
				}
			}

			if (hosting) {
				std::string lan_addr = (local_ipv4_cached.empty() ? "127.0.0.1" : local_ipv4_cached) + ":" + std::to_string(connection_port);
				ImGui::Text("LAN: %s", lan_addr.c_str());
				ImGui::SameLine();
				if (ImGui::SmallButton("Copy##lcopy")) {
					sfx.play_sfx(SfxId::ui_click);
					SDL_SetClipboardText(lan_addr.c_str());
				}

				NatInfo ni = nat_mapper.snapshot();
				if (ni.status == NatStatus::mapped_upnp || ni.status == NatStatus::mapped_natpmp) {
					ImGui::TextColored(ImVec4(0.42f, 0.94f, 0.46f, 1.0f), "%s", ni.detail.c_str());
					if (!ni.external_ip.empty()) {
						std::string pub = ni.external_ip + ":" + std::to_string(ni.external_port);
						if (ImGui::SmallButton("Copy Public IP##pcopy")) {
							sfx.play_sfx(SfxId::ui_click);
							SDL_SetClipboardText(pub.c_str());
						}
					}
				} else if (ni.status == NatStatus::probing) {
					ImGui::TextColored(ImVec4(0.96f, 0.82f, 0.36f, 1.0f), "Probing router UPnP...");
				} else if (ni.status == NatStatus::failed) {
					ImGui::TextDisabled("UPnP unavailable");
				}
			} else {
				ImGui::Text("Ping: %u ms", (unsigned)cv.my_ping_ms);
			}

			// Connected Peers & RTT list (with Host Kick button)
			ImGui::Spacing();
			ImGui::TextColored(ImVec4(0.96f, 0.84f, 0.48f, 1.0f), "Connected Players (%zu)", cv.peers.size());
			ImGui::Separator();
			for (const auto &pkv : cv.peers) {
				const ClientInfo &ci = pkv.second;
				bool is_me = (ci.ref == cv.me);
				ImGui::Text("%s %s", ci.is_ready() ? "[R]" : "[ ]", ci.username.c_str());
				ImGui::SameLine();
				ImGui::TextDisabled("%ums", (unsigned)ci.ping_ms);
				if (hosting && !is_me) {
					ImGui::SameLine();
					std::string kid = "Kick##k" + std::to_string(ci.ref.first);
					if (ImGui::SmallButton(kid.c_str())) {
						sfx.play_sfx(SfxId::ui_click);
						client->send_kick_peer(ci.ref);
					}
				}
			}

			ImGui::Spacing();
			show_mph_cfg(f);
		}
	}

	// ---- Bottom Action Bar (Ready / Start Game / Cancel) ----
	bool all_ready = !cv.peers.empty();
	bool all_claimed = !cv.peers.empty();
	for (const auto &pkv : cv.peers) {
		if (!pkv.second.is_ready())
			all_ready = false;
		auto oit = scn.owners.find(pkv.first);
		if (oit == scn.owners.end() || oit->second < first_player_idx || oit->second >= scn.players.size())
			all_claimed = false;
	}

	if (classic_button("##mp_ready", multiplayer_ready ? "Ready! (Click to Unready)" : "I'm Ready!", X(32), Y(696), W(300), H(48), col, sfx, multiplayer_ready)) {
		multiplayer_ready = !multiplayer_ready;
		client->send_ready(multiplayer_ready);
	}

	if (hosting) {
		bool can_start = multiplayer_ready && all_ready && all_claimed && slot_count >= 1;
		const char *tip = nullptr;
		if (!all_claimed)
			tip = "Every connected player must claim or co-op a slot first";
		else if (!multiplayer_ready)
			tip = "Click \"I'm Ready!\" before starting";
		else if (!all_ready)
			tip = "Waiting for all players to click \"I'm Ready!\"";

		if (classic_button("##mp_start", "Start Game", X(348), Y(696), W(326), H(48), col, sfx, false, !can_start, tip))
			client->send_start_game();
	}

	if (classic_button("##mp_leave", hosting ? "Disband Lobby" : "Leave Lobby", X(690), Y(696), W(302), H(48), col, sfx))
		quit_game(MenuState::start);
}

// ============================================================================
// Screen 3: Multiplayer Game Settings (MenuState::multiplayer_settings)
// ============================================================================

void Engine::show_multiplayer_settings() {
	ZoneScoped;
	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(vp->WorkPos);
	ImGui::SetNextWindowSize(vp->WorkSize);

	Frame f;
	if (!f.begin("multiplayer settings", ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBackground))
		return;

	ScopedMenuTheme theme;
	Assets &a = *assets.get();
	const BackgroundColors &col = a.bkg_cols.at(io::DrsId::bkg_multiplayer);
	ImDrawList *dl = ImGui::GetWindowDrawList();

	const float sx = vp->WorkSize.x / 1024.0f;
	const float sy = vp->WorkSize.y / 768.0f;
	auto X = [&](float rx) { return vp->WorkPos.x + rx * sx; };
	auto Y = [&](float ry) { return vp->WorkPos.y + ry * sy; };
	auto W = [&](float rw) { return rw * sx; };
	auto H = [&](float rh) { return rh * sy; };

	{
		FontGuard fg(fnt.copper2);
		ImGui::SetCursorPosY(30.0f * sy);
		f.str2("Multiplayer Game Settings", TextHalign::center);
	}

	draw_beveled_panel(dl, X(100), Y(100), W(824), H(560), col, 188);

	ScenarioSettings &scn = cv.scn;
	bool changed = false;

	// Column 1: Classic cycling beveled buttons (mirrors singleplayerSettingsMenu)
	static const unsigned kSizes[] = { 72, 96, 120, 144, 200, 250 };
	std::string sz_lbl = std::string("Map Size: ") + mp_map_size_label(scn.width);
	if (classic_button("##ms_size", sz_lbl.c_str(), X(132), Y(130), W(366), H(46), col, sfx)) {
		unsigned next = kSizes[0];
		for (unsigned i = 0; i < 6; ++i) {
			if (kSizes[i] == scn.width) { next = kSizes[(i + 1) % 6]; break; }
			if (kSizes[i] > scn.width) { next = kSizes[i]; break; }
		}
		scn.width = scn.height = next;
		scn.square = true;
		changed = true;
	}

	std::string mt_lbl = std::string("Map Type: ") + (scn.type == TerrainType::flat ? "Flat" : "Normal");
	if (classic_button("##ms_type", mt_lbl.c_str(), X(132), Y(190), W(366), H(46), col, sfx)) {
		scn.type = (scn.type == TerrainType::flat) ? TerrainType::normal : TerrainType::flat;
		changed = true;
	}

	std::string age_lbl = std::string("Starting Age: ") + mp_age_label(scn.age);
	if (classic_button("##ms_age", age_lbl.c_str(), X(132), Y(250), W(366), H(46), col, sfx)) {
		scn.age = (scn.age >= 4 || scn.age < 1) ? 1 : scn.age + 1;
		changed = true;
	}

	std::string res_lbl = std::string("Resources: ") + mp_res_preset_label(scn.res);
	if (classic_button("##ms_res", res_lbl.c_str(), X(132), Y(310), W(366), H(46), col, sfx)) {
		if (scn.res.food < 500)        scn.res = Resources(500, 500, 0, 250);
		else if (scn.res.food < 1000)  scn.res = Resources(1000, 1000, 0, 750);
		else if (scn.res.food < 10000) scn.res = Resources(20000, 20000, 10000, 5000);
		else                           scn.res = Resources(200, 200, 0, 150);
		changed = true;
	}

	static const unsigned kPops[] = { 50, 75, 100, 150, 200, 300, 500 };
	std::string pop_lbl = "Population Limit: " + std::to_string(scn.popcap);
	if (classic_button("##ms_pop", pop_lbl.c_str(), X(132), Y(370), W(366), H(46), col, sfx)) {
		unsigned next = kPops[0];
		for (unsigned i = 0; i < 7; ++i) {
			if (kPops[i] == scn.popcap) { next = kPops[(i + 1) % 7]; break; }
			if (kPops[i] > scn.popcap) { next = kPops[i]; break; }
		}
		scn.popcap = next;
		changed = true;
	}

	std::string diff_lbl = std::string("AI Difficulty: ") + mp_difficulty_label(scn.difficulty);
	if (classic_button("##ms_diff", diff_lbl.c_str(), X(132), Y(430), W(366), H(46), col, sfx)) {
		scn.difficulty = (scn.difficulty + 1) % 5;
		changed = true;
	}

	// Column 2: Toggles & fine controls
	std::string rev_lbl = std::string("Reveal Map: ") + (scn.explored ? "On" : "Off");
	if (classic_button("##ms_rev", rev_lbl.c_str(), X(526), Y(130), W(366), H(46), col, sfx, scn.explored)) {
		scn.explored = !scn.explored;
		changed = true;
	}

	std::string tech_lbl = std::string("Full Tech Tree: ") + (scn.all_technologies ? "On" : "Off");
	if (classic_button("##ms_tech", tech_lbl.c_str(), X(526), Y(190), W(366), H(46), col, sfx, scn.all_technologies)) {
		scn.all_technologies = !scn.all_technologies;
		changed = true;
	}

	std::string fix_lbl = std::string("Fixed Positions: ") + (scn.fixed_start ? "On" : "Off");
	if (classic_button("##ms_fix", fix_lbl.c_str(), X(526), Y(250), W(366), H(46), col, sfx, scn.fixed_start)) {
		scn.fixed_start = !scn.fixed_start;
		changed = true;
	}

	std::string cht_lbl = std::string("Allow Cheats: ") + (scn.cheating ? "On" : "Off");
	if (classic_button("##ms_cht", cht_lbl.c_str(), X(526), Y(310), W(366), H(46), col, sfx, scn.cheating)) {
		scn.cheating = !scn.cheating;
		changed = true;
	}

	ImGui::SetCursorScreenPos(ImVec2(X(526), Y(378)));
	ImGui::PushItemWidth(W(200));
	if (f.scalar("Villagers", scn.villagers, 1, ScenarioSettings::min_villagers, ScenarioSettings::max_villagers))
		changed = true;
	ImGui::SetCursorScreenPos(ImVec2(X(526), Y(420)));
	if (f.scalar("Map Seed", scn.seed, 1))
		changed = true;
	ImGui::PopItemWidth();

	ImGui::SetCursorScreenPos(ImVec2(X(132), Y(508)));
	ImGui::TextColored(ImVec4(0.84f, 0.78f, 0.62f, 1.0f), "Tip: Changing settings automatically broadcasts to all players in the lobby.");

	if (changed && client && is_hosting())
		client->send_scn_vars(scn);

	if (classic_button("##ms_ok", "OK", X(132), Y(690), W(366), H(48), col, sfx))
		next_menu_state = MenuState::multiplayer_host;

	if (classic_button("##ms_back", "Back to Lobby", X(526), Y(690), W(366), H(48), col, sfx))
		next_menu_state = MenuState::multiplayer_host;
}

// ============================================================================
// Cleaned-up In-Game Diplomacy Dialog (real players, civs, teams & status)
// ============================================================================

void Engine::show_multiplayer_diplomacy() {
	Frame f;

	ImGuiIO &io = ImGui::GetIO();
	ImGui::SetNextWindowSizeConstraints(ImVec2(540, 340), ImVec2(io.DisplaySize.x, io.DisplaySize.y));

	if (!f.begin("Diplomacy", show_diplomacy))
		return;

	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.10f, 0.06f, 0.02f, 1.0f));
	ImGui::PushStyleColor(ImGuiCol_TextDisabled, ImVec4(0.28f, 0.20f, 0.12f, 1.0f));

	Assets &a = *assets.get();
	ImDrawList *lst = ImGui::GetWindowDrawList();

	const gfx::ImageRef &rbkg = a.at(io::DrsId::img_dialog0);
	ImVec2 pos(ImGui::GetWindowPos());
	ImVec2 tl(ImGui::GetWindowContentRegionMin()), br(ImGui::GetWindowContentRegionMax());
	tl.x += pos.x; tl.y += pos.y; br.x += pos.x; br.y += pos.y;

	for (float y = tl.y; y < br.y; y += rbkg.bnds.h) {
		float h = std::min<float>(rbkg.bnds.h, br.y - y);
		float t1 = rbkg.t0 + (rbkg.t1 - rbkg.t0) * h / rbkg.bnds.h;
		for (float x = tl.x; x < br.x; x += rbkg.bnds.w) {
			float w = std::min<float>(rbkg.bnds.w, br.x - x);
			float s1 = rbkg.s0 + (rbkg.s1 - rbkg.s0) * w / rbkg.bnds.w;
			lst->AddImage(tex1, ImVec2(x, y), ImVec2(x + w, y + h), ImVec2(rbkg.s0, rbkg.t0), ImVec2(s1, t1));
		}
	}

	unsigned my_idx = cv.playerindex;
	unsigned my_team = (my_idx < gv.players.size()) ? gv.players[my_idx].init.team : 0;

	{
		Table t;
		if (t.begin("DiplomacyTable", 5, ImGuiTableFlags_BordersInnerH)) {
			t.row(-1, { "Player", "Civilization", "Team", "Stance", "Status" });

			for (unsigned i = first_player_idx; i < gv.players.size(); ++i) {
				const PlayerView &pv = gv.players[i];
				if (!pv.init.active)
					continue;
				Row r(5, (int)i);

				ImGui::TextWrapped("%s", pv.init.name.c_str());
				r.next();
				r.str(sp_civ_name(pv.init.civ));
				std::string team_str = "-";
				if (pv.init.team >= 1 && pv.init.team < 10)
					team_str = std::to_string(pv.init.team);
				else if (pv.init.team >= 10)
					team_str = "FFA";
				r.str(team_str);

				if (i == my_idx)
					r.str("You / Co-op");
				else if (my_team && my_team < 10 && pv.init.team == my_team)
					r.str("Ally");
				else
					r.str("Enemy");

				r.str(pv.alive ? "Active" : "Defeated");
			}
		}
	}

	ImGui::Spacing();
	if (f.btn("Close")) {
		sfx.play_sfx(SfxId::ui_click);
		show_diplomacy = false;
	}

	ImGui::PopStyleColor(2);
}

}
