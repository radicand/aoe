#pragma once

#include "../ui.hpp"
#include "../engine/assets.hpp"
#include "../engine/audio.hpp"
#include "../engine/font.hpp"

#include <imgui.h>
#include <cstdint>

namespace aoe {
namespace ui {

/** Authentic 8-player color palette matching PLAYER_RAMPS (0 = gold/system). */
ImVec4 mp_player_color(uint8_t player_idx) noexcept;
ImU32 mp_player_color_u32(uint8_t player_idx, uint8_t alpha = 255) noexcept;

/** Draw a classic beveled stone/parchment panel using BackgroundColors. */
void draw_beveled_panel(ImDrawList *dl, float x, float y, float w, float h, const BackgroundColors &col, uint8_t bg_alpha = 188);

/** Draw a classic beveled border (raised or sunken) onto any ImDrawList. */
void draw_beveled_border(ImDrawList *dl, float x, float y, float w, float h, const BackgroundColors &col, bool sunken = false);

/** Draw crisp shadowed text on any ImDrawList. */
void draw_shadow_text(ImDrawList *dl, ImFont *font, float font_size, ImVec2 pos, const char *text, ImU32 fg, ImU32 shadow = IM_COL32(0, 0, 0, 235));

/**
 * Interactive classic beveled button styled identically to FullscreenMenu's MenuButton,
 * compatible with ImGui input/clipping. Returns true on click.
 */
bool classic_button(
	const char *id,
	const char *label,
	float x, float y, float w, float h,
	const BackgroundColors &col,
	Audio &sfx,
	bool selected = false,
	bool disabled = false,
	const char *tooltip = nullptr,
	bool copper_font = true);

/**
 * RAII guard that pushes Dawn of Antiquity's dark-bronze/parchment ImGui palette
 * for inputs, combos, scrollbars, and child frames inside multiplayer menus & chat.
 */
class ScopedMenuTheme final {
	int color_count = 0;
	int var_count = 0;
public:
	ScopedMenuTheme();
	~ScopedMenuTheme();

	ScopedMenuTheme(const ScopedMenuTheme&) = delete;
	ScopedMenuTheme &operator=(const ScopedMenuTheme&) = delete;
};

}
}
