#include "menu_theme.hpp"

#include <algorithm>

namespace aoe {
namespace ui {

ImVec4 mp_player_color(uint8_t player_idx) noexcept {
	static const ImVec4 cols[9] = {
		{ 0.96f, 0.84f, 0.48f, 1.0f }, // 0: system gold
		{ 0.36f, 0.62f, 1.00f, 1.0f }, // 1: Blue (readable on dark bg)
		{ 1.00f, 0.34f, 0.34f, 1.0f }, // 2: Red
		{ 0.98f, 0.92f, 0.28f, 1.0f }, // 3: Yellow
		{ 0.82f, 0.56f, 0.30f, 1.0f }, // 4: Brown
		{ 1.00f, 0.60f, 0.20f, 1.0f }, // 5: Orange
		{ 0.36f, 0.86f, 0.40f, 1.0f }, // 6: Green
		{ 0.92f, 0.92f, 0.94f, 1.0f }, // 7: White / Silver
		{ 0.30f, 0.88f, 0.78f, 1.0f }, // 8: Teal
	};
	return cols[player_idx % 9];
}

ImU32 mp_player_color_u32(uint8_t player_idx, uint8_t alpha) noexcept {
	ImVec4 c = mp_player_color(player_idx);
	return IM_COL32((int)(c.x * 255.0f), (int)(c.y * 255.0f), (int)(c.z * 255.0f), alpha);
}

static inline ImU32 sdl_to_u32(SDL_Color c, uint8_t a = 255) noexcept {
	return IM_COL32(c.r, c.g, c.b, a);
}

void draw_beveled_border(ImDrawList *dl, float x, float y, float w, float h, const BackgroundColors &col, bool sunken) {
	if (!dl || w < 6.0f || h < 6.0f)
		return;
	float x1 = x + w;
	float y1 = y + h;

	SDL_Color b[6];
	if (sunken) {
		b[0] = col.border[3]; b[1] = col.border[4]; b[2] = col.border[5];
		b[3] = col.border[0]; b[4] = col.border[1]; b[5] = col.border[2];
	} else {
		for (int i = 0; i < 6; ++i) b[i] = col.border[i];
	}

	// Top & right bevel
	dl->AddLine(ImVec2(x, y),         ImVec2(x1, y),         sdl_to_u32(b[0]), 1.0f);
	dl->AddLine(ImVec2(x1 - 1, y),    ImVec2(x1 - 1, y1 - 1), sdl_to_u32(b[0]), 1.0f);
	dl->AddLine(ImVec2(x + 1, y + 1), ImVec2(x1 - 1, y + 1), sdl_to_u32(b[1]), 1.0f);
	dl->AddLine(ImVec2(x1 - 2, y + 1),ImVec2(x1 - 2, y1 - 2), sdl_to_u32(b[1]), 1.0f);
	dl->AddLine(ImVec2(x + 2, y + 2), ImVec2(x1 - 2, y + 2), sdl_to_u32(b[2]), 1.0f);
	dl->AddLine(ImVec2(x1 - 3, y + 2),ImVec2(x1 - 3, y1 - 3), sdl_to_u32(b[2]), 1.0f);

	// Left & bottom bevel
	dl->AddLine(ImVec2(x, y),         ImVec2(x, y1),         sdl_to_u32(b[5]), 1.0f);
	dl->AddLine(ImVec2(x, y1 - 1),    ImVec2(x1, y1 - 1),    sdl_to_u32(b[5]), 1.0f);
	dl->AddLine(ImVec2(x + 1, y + 1), ImVec2(x + 1, y1 - 1), sdl_to_u32(b[4]), 1.0f);
	dl->AddLine(ImVec2(x + 1, y1 - 2),ImVec2(x1 - 1, y1 - 2),sdl_to_u32(b[4]), 1.0f);
	dl->AddLine(ImVec2(x + 2, y + 2), ImVec2(x + 2, y1 - 2), sdl_to_u32(b[3]), 1.0f);
	dl->AddLine(ImVec2(x + 2, y1 - 3),ImVec2(x1 - 2, y1 - 3),sdl_to_u32(b[3]), 1.0f);
}

void draw_beveled_panel(ImDrawList *dl, float x, float y, float w, float h, const BackgroundColors &col, uint8_t bg_alpha) {
	if (!dl)
		return;
	dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), IM_COL32(16, 13, 10, bg_alpha));
	draw_beveled_border(dl, x, y, w, h, col, false);
}

void draw_shadow_text(ImDrawList *dl, ImFont *font, float font_size, ImVec2 pos, const char *text, ImU32 fg, ImU32 shadow) {
	if (!dl || !text || !*text)
		return;
	dl->AddText(font, font_size, ImVec2(pos.x - 1.0f, pos.y + 1.0f), shadow, text);
	dl->AddText(font, font_size, ImVec2(pos.x + 1.0f, pos.y + 1.0f), shadow, text);
	dl->AddText(font, font_size, pos, fg, text);
}

bool classic_button(
	const char *id,
	const char *label,
	float x, float y, float w, float h,
	const BackgroundColors &col,
	Audio &sfx,
	bool selected,
	bool disabled,
	const char *tooltip,
	bool copper_font)
{
	ImGui::SetCursorScreenPos(ImVec2(x, y));
	ImGui::BeginDisabled(disabled);
	bool clicked = ImGui::InvisibleButton(id, ImVec2(std::max(1.0f, w), std::max(1.0f, h)));
	bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
	bool held = !disabled && ImGui::IsItemActive();
	ImGui::EndDisabled();

	ImDrawList *dl = ImGui::GetWindowDrawList();
	uint8_t bg_alpha = disabled ? 90 : (held ? 185 : (hovered ? 165 : (selected ? 160 : 132)));
	ImU32 fill = selected
		? IM_COL32(54, 38, 16, bg_alpha)
		: (hovered && !disabled ? IM_COL32(42, 32, 18, bg_alpha) : IM_COL32(12, 10, 8, bg_alpha));
	dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), fill);
	draw_beveled_border(dl, x, y, w, h, col, held);

	FontGuard fg_btn(copper_font ? fnt.copper : fnt.arial);
	ImFont *font = ImGui::GetFont();
	float fsize = ImGui::GetFontSize();
	ImVec2 tsz = font ? font->CalcTextSizeA(fsize, FLT_MAX, 0.0f, label) : ImGui::CalcTextSize(label);
	float max_text_w = std::max(10.0f, w - 18.0f);
	if (tsz.x > max_text_w && tsz.x > 0.0f) {
		fsize *= (max_text_w / tsz.x);
		tsz = font ? font->CalcTextSizeA(fsize, FLT_MAX, 0.0f, label) : ImVec2(max_text_w, fsize);
	}
	float tx = x + (w - tsz.x) * 0.5f + (held ? 1.0f : 0.0f);
	float ty = y + (h - tsz.y) * 0.5f + (held ? 1.0f : 0.0f);

	ImU32 fg = disabled
		? IM_COL32(115, 110, 102, 255)
		: (selected || hovered ? IM_COL32(255, 224, 110, 255) : IM_COL32(248, 244, 232, 255));
	draw_shadow_text(dl, font, fsize, ImVec2(tx, ty), label, fg);

	if (tooltip && *tooltip && hovered) {
		FontGuard fg2(fnt.arial);
		ImGui::SetTooltip("%s", tooltip);
	}

	if (clicked && !disabled) {
		sfx.play_sfx(SfxId::ui_click);
		return true;
	}
	return false;
}

ScopedMenuTheme::ScopedMenuTheme() {
	ImGui::PushStyleColor(ImGuiCol_WindowBg,        ImVec4(0.08f, 0.06f, 0.04f, 0.88f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_ChildBg,         ImVec4(0.06f, 0.05f, 0.03f, 0.72f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_PopupBg,         ImVec4(0.11f, 0.08f, 0.05f, 0.96f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_Border,          ImVec4(0.62f, 0.48f, 0.26f, 0.75f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_FrameBg,         ImVec4(0.14f, 0.11f, 0.07f, 0.90f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_FrameBgHovered,  ImVec4(0.22f, 0.17f, 0.10f, 0.95f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_FrameBgActive,   ImVec4(0.28f, 0.21f, 0.12f, 1.00f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_Button,          ImVec4(0.24f, 0.18f, 0.10f, 0.92f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered,   ImVec4(0.36f, 0.27f, 0.14f, 0.96f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_ButtonActive,    ImVec4(0.45f, 0.33f, 0.16f, 1.00f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_Header,          ImVec4(0.32f, 0.23f, 0.12f, 0.88f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_HeaderHovered,   ImVec4(0.42f, 0.31f, 0.16f, 0.94f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_HeaderActive,    ImVec4(0.50f, 0.37f, 0.18f, 1.00f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_CheckMark,       ImVec4(0.96f, 0.80f, 0.32f, 1.00f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_Text,            ImVec4(0.96f, 0.93f, 0.86f, 1.00f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_TextDisabled,    ImVec4(0.55f, 0.50f, 0.44f, 1.00f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_ScrollbarBg,     ImVec4(0.08f, 0.06f, 0.04f, 0.70f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab,   ImVec4(0.42f, 0.32f, 0.18f, 0.88f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ImVec4(0.55f, 0.42f, 0.22f, 0.95f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive,  ImVec4(0.66f, 0.50f, 0.26f, 1.00f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_TableHeaderBg,   ImVec4(0.20f, 0.15f, 0.09f, 0.92f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_TableBorderLight,ImVec4(0.45f, 0.35f, 0.20f, 0.45f)); ++color_count;
	ImGui::PushStyleColor(ImGuiCol_TableBorderStrong, ImVec4(0.62f, 0.48f, 0.26f, 0.65f)); ++color_count;

	ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 2.0f); ++var_count;
	ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f); ++var_count;
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f); ++var_count;
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 6.0f)); ++var_count;
}

ScopedMenuTheme::~ScopedMenuTheme() {
	if (var_count)
		ImGui::PopStyleVar(var_count);
	if (color_count)
		ImGui::PopStyleColor(color_count);
}

}
}
