#include "../../engine.hpp"
#include "../../ui.hpp"

namespace aoe {

using namespace ui;

static void achievement_label(ImDrawList *lst, ImVec2 pos, const char *text) {
	if (!text || !text[0])
		return;
	ImVec2 sz = ImGui::CalcTextSize(text);
	lst->AddRectFilled(ImVec2(pos.x - 3, pos.y - 1), ImVec2(pos.x + sz.x + 3, pos.y + sz.y + 1), IM_COL32(0, 0, 0, 190));
	ImU32 outline = IM_COL32(0, 0, 0, 255);
	lst->AddText(ImVec2(pos.x - 1, pos.y - 1), outline, text);
	lst->AddText(ImVec2(pos.x - 1, pos.y + 1), outline, text);
	lst->AddText(ImVec2(pos.x + 1, pos.y - 1), outline, text);
	lst->AddText(ImVec2(pos.x + 1, pos.y + 1), outline, text);
	lst->AddText(pos, IM_COL32_WHITE, text);
}

bool Engine::show_achievements(Frame &f, bool bkg) {
	ZoneScoped;
	ImGuiIO &io = ImGui::GetIO();

	Assets &a = *assets.get();
	const gfx::ImageRef &ref = a.at(io::DrsId::bkg_achievements);

	ImDrawList *lst = ImGui::GetWindowDrawList();
	ImVec2 pos(ImGui::GetWindowPos());
	ImVec2 tl(ImGui::GetWindowContentRegionMin()), br(ImGui::GetWindowContentRegionMax());
	tl.x += pos.x; tl.y += pos.y; br.x += pos.x; br.y += pos.y;

	float w = 1, sx = 1, sy = 1;

	if (bkg) {
		lst->AddImage(tex1, tl, br, ImVec2(ref.s0, ref.t0), ImVec2(ref.s1, ref.t1));
		w = br.x - tl.x;
	} else {
		//w = ImGui::GetMainViewport()->Size.x;
		w = io.DisplaySize.x;
		if (w < 1) {
			int iw, dummy;
			sdl->window.size(iw, dummy);
			w = iw;
		}

		tl.x = 0;
	}

	sx = w / ref.bnds.w;
	sy = (br.y - tl.y) / ref.bnds.h;

	if (show_timeline) {
		achievement_label(lst, ImVec2(tl.x + 8, tl.y + 4), "World Population");
		achievement_label(lst, ImVec2(tl.x + 8, tl.y + 22), "Work in progress...");
		achievement_label(lst, ImVec2(tl.x + 8, tl.y + 40), "Time");
		ImGui::Dummy(ImVec2(1, 56));

		if (f.btn("Back")) {
			sfx.play_sfx(SfxId::ui_click);
			show_timeline = false;
		}
	} else {
		// TODO populate table

		achievement_label(lst, ImVec2(tl.x + 8, tl.y + 4), "Work in progress...");
		{
			// military at 160, 244
			// economy at 250, 212
			// religion at 346, 180
			// technology at 578, 148 (center)
			// survival at 810, 180
			// wonder at 910, 212
			// total score at 996, 244
			achievement_label(lst, ImVec2(tl.x + 160 * sx, tl.y + 244 * sy), "Military");
			achievement_label(lst, ImVec2(tl.x + 250 * sx, tl.y + 212 * sy), "Economy");
			achievement_label(lst, ImVec2(tl.x + 346 * sx, tl.y + 180 * sy), "Religion");

			ImVec2 sz;

			sz = ImGui::CalcTextSize("Technology");
			achievement_label(lst, ImVec2(tl.x + 578 * sx - sz.x / 2, tl.y + 148 * sy), "Technology");

			sz = ImGui::CalcTextSize("Survival");
			achievement_label(lst, ImVec2(tl.x + 810 * sx - sz.x, tl.y + 180 * sy), "Survival");

			sz = ImGui::CalcTextSize("Wonder");
			achievement_label(lst, ImVec2(tl.x + 908 * sx - sz.x, tl.y + 212 * sy), "Wonder");

			sz = ImGui::CalcTextSize("Total Score");
			achievement_label(lst, ImVec2(tl.x + 996 * sx - sz.x, tl.y + 244 * sy), "Total Score");

			// 40, 290
			// 40, 338
			// 40, 386

			for (unsigned i = 1; i < gv.players.size(); ++i) {
				PlayerView &v = gv.players[i];

				float rowy = tl.y + 300 * sy + (348 - 300) * (i - 1) * sy;

				std::string txt;

				txt = v.init.name;

				achievement_label(lst, ImVec2(tl.x + 40 * sx, rowy - sz.y), txt.c_str());

				txt = v.alive ? "Yes" : "No";

				sz = ImGui::CalcTextSize(txt.c_str());
				achievement_label(lst, ImVec2(tl.x + 662 * sx - sz.x / 2, rowy - sz.y), txt.c_str());

				txt = std::to_string(v.military);

				sz = ImGui::CalcTextSize(txt.c_str());
				achievement_label(lst, ImVec2(tl.x + 324 * sx - sz.x / 2, rowy - sz.y), txt.c_str());

				txt = std::to_string(v.score);

				sz = ImGui::CalcTextSize(txt.c_str());
				achievement_label(lst, ImVec2(tl.x + 830 * sx - sz.x / 2, rowy - sz.y), txt.c_str());
			}
		}

		if (f.btn("Timeline")) {
			sfx.play_sfx(SfxId::ui_click);
			show_timeline = true;
		}

		f.sl();

		if (f.btn("Close")) {
			sfx.play_sfx(SfxId::ui_click);
			return false;
		}
	}

	return true;
}

void Engine::show_multiplayer_achievements() {
	ImGuiIO &io = ImGui::GetIO();

	float scale = io.DisplaySize.y / WINDOW_HEIGHT_MIN;

	ImVec2 max(std::min(io.DisplaySize.x, WINDOW_WIDTH_MAX + 8.0f), std::min(io.DisplaySize.y, WINDOW_HEIGHT_MAX + 8.0f));

	ImGui::SetNextWindowSizeConstraints(ImVec2(std::min(max.x, 450 * scale), std::min(max.y, 420 * scale)), max);
	Frame f;

	if (!f.begin("Achievements", m_show_achievements))
		return;

	if (!show_achievements(f, true))
		m_show_achievements = false;
}

}
