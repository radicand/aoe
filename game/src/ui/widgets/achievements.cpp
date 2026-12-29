#include "../../engine.hpp"
#include "../../ui.hpp"
#include "../menu_theme.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace aoe {

using namespace ui;

namespace {

enum class AchTab { summary = 0, military, economy, religion, technology, timeline };
enum class TimelineMode { pop_share = 0, total_units, military, score };

const char *age_name(unsigned age) noexcept {
	switch (age) {
	case 1: return "Stone Age";
	case 2: return "Tool Age";
	case 3: return "Bronze Age";
	case 4: return "Iron Age";
	default: return "Stone Age";
	}
}

std::string format_time_hms(unsigned ticks) {
	unsigned secs = ticks / DEFAULT_TICKS_PER_SECOND;
	unsigned hrs = secs / 3600u;
	unsigned mins = (secs % 3600u) / 60u;
	unsigned rem = secs % 60u;
	char buf[32];
	if (hrs > 0)
		std::snprintf(buf, sizeof buf, "%u:%02u:%02u", hrs, mins, rem);
	else
		std::snprintf(buf, sizeof buf, "%02u:%02u", mins, rem);
	return buf;
}

std::string civ_label(uint8_t civ_idx) {
	if (civ_idx < old_lang.civ_names.size())
		return old_lang.civ_names[civ_idx];
	return "Civilization";
}

std::string fmt_num(int64_t v) {
	char buf[32];
	std::snprintf(buf, sizeof buf, "%lld", (long long)v);
	return buf;
}

void draw_cell_text(
	ImDrawList *dl, ImFont *font, float fsz,
	float x, float y, float w, float h,
	const char *text, ImU32 color, bool right_align = false, bool center_align = false)
{
	if (!text || !text[0])
		return;
	ImVec2 sz = font ? font->CalcTextSizeA(fsz, FLT_MAX, 0.0f, text) : ImGui::CalcTextSize(text);
	float tx = x;
	if (right_align)
		tx = x + w - sz.x;
	else if (center_align)
		tx = x + (w - sz.x) * 0.5f;
	float ty = y + (h - sz.y) * 0.5f;
	if (w > 0.0f && h > 0.0f)
		dl->PushClipRect(ImVec2(x, y), ImVec2(x + w, y + h), true);
	draw_shadow_text(dl, font, fsz, ImVec2(tx, ty), text, color, IM_COL32(0, 0, 0, 210));
	if (w > 0.0f && h > 0.0f)
		dl->PopClipRect();
}

struct ColSpec {
	const char *title;
	float weight;
	bool right_align;
	bool center_align;
};

void draw_score_table(
	ImDrawList *dl,
	float x, float y, float w, float h,
	const BackgroundColors &bcol,
	const Assets &a,
	const GameView &gv,
	unsigned local_pid,
	AchTab tab,
	ImFont *body_font,
	float fsz)
{
	// Sunken dark parchment frame
	dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), IM_COL32(24, 19, 14, 218), 2.0f);
	draw_beveled_border(dl, x, y, w, h, bcol, true);

	std::vector<ColSpec> cols;
	switch (tab) {
	case AchTab::summary:
		cols = {
			{"Player & Civilization", 2.35f, false, false},
			{"Military",              0.92f, true,  false},
			{"Economy",               0.92f, true,  false},
			{"Religion",              0.92f, true,  false},
			{"Tech",                  0.82f, true,  false},
			{"Wonder",                0.86f, true,  false},
			{"Survival",              0.92f, false, true},
			{"Total",                 0.96f, true,  false},
		};
		break;
	case AchTab::military:
		cols = {
			{"Player & Civilization", 2.40f, false, false},
			{"Killed",                0.85f, true,  false},
			{"Lost",                  0.80f, true,  false},
			{"K/D",                   0.80f, true,  false},
			{"Razings",               0.90f, true,  false},
			{"Army",                  0.80f, true,  false},
			{"Mil. Score",            1.10f, true,  false},
		};
		break;
	case AchTab::economy:
		cols = {
			{"Player & Civilization", 2.40f, false, false},
			{"Food",                  0.85f, true,  false},
			{"Wood",                  0.85f, true,  false},
			{"Gold",                  0.85f, true,  false},
			{"Stone",                 0.85f, true,  false},
			{"Villagers",             0.95f, true,  false},
			{"Eco. Score",            1.10f, true,  false},
		};
		break;
	case AchTab::religion:
		cols = {
			{"Player & Civilization", 2.70f, false, false},
			{"Conversions",           1.15f, true,  false},
			{"Temples",               0.95f, true,  false},
			{"Wonders",               0.95f, true,  false},
			{"Rel. Score",            1.15f, true,  false},
		};
		break;
	case AchTab::technology:
		cols = {
			{"Player & Civilization", 2.30f, false, false},
			{"Age",                   1.05f, false, true},
			{"Techs",                 0.75f, true,  false},
			{"1st Bronze",            1.00f, false, true},
			{"1st Iron",              0.92f, false, true},
			{"Most Techs",            1.05f, false, true},
			{"Tech Score",            1.08f, true,  false},
		};
		break;
	default:
		return;
	}

	float total_w = 0.0f;
	for (const auto &c : cols) total_w += c.weight;

	const float pad_x = 12.0f;
	const float inner_w = std::max(10.0f, w - pad_x * 2.0f);
	const float hdr_h = 30.0f;

	// Column pixel bounds
	std::vector<float> cx(cols.size()), cw(cols.size());
	float cur_x = x + pad_x;
	for (size_t i = 0; i < cols.size(); ++i) {
		cx[i] = cur_x;
		cw[i] = inner_w * (cols[i].weight / total_w);
		cur_x += cw[i];
	}

	// Header strip
	dl->AddRectFilled(ImVec2(x + 2, y + 2), ImVec2(x + w - 2, y + hdr_h), IM_COL32(62, 46, 28, 235));
	dl->AddLine(ImVec2(x + 2, y + hdr_h), ImVec2(x + w - 2, y + hdr_h), IM_COL32(190, 152, 86, 220), 1.5f);

	const ImU32 col_hdr = IM_COL32(246, 220, 156, 255);
	const ImU32 col_text = IM_COL32(236, 226, 204, 255);
	const ImU32 col_dim = IM_COL32(158, 146, 128, 220);
	const ImU32 col_gold = IM_COL32(255, 222, 98, 255);
	const ImU32 col_green = IM_COL32(142, 224, 132, 255);
	const ImU32 col_red = IM_COL32(230, 118, 102, 255);

	for (size_t i = 0; i < cols.size(); ++i) {
		draw_cell_text(dl, body_font, fsz * 0.92f, cx[i] + 4.0f, y + 2.0f, cw[i] - 8.0f, hdr_h - 2.0f,
			cols[i].title, col_hdr, cols[i].right_align, cols[i].center_align);
	}

	// Collect non-gaia players sorted by score descending (tie-break by player index)
	std::vector<unsigned> order;
	for (unsigned i = 1; i < gv.players.size(); ++i)
		order.push_back(i);
	std::stable_sort(order.begin(), order.end(), [&](unsigned a_idx, unsigned b_idx) {
		const PlayerView &pa = gv.players[a_idx];
		const PlayerView &pb = gv.players[b_idx];
		bool aw = gv.team_won && pa.init.team == gv.team_won;
		bool bw = gv.team_won && pb.init.team == gv.team_won;
		if (aw != bw) return aw > bw;
		if (pa.score != pb.score) return pa.score > pb.score;
		return a_idx < b_idx;
	});

	if (order.empty()) {
		draw_cell_text(dl, body_font, fsz, x, y + hdr_h + 12.0f, w, 30.0f,
			"No player statistics recorded yet.", col_dim, false, true);
		return;
	}

	// Precompute per-column maxima so top value in each numeric category glows gold
	auto max_of = [&](auto fn) -> int64_t {
		int64_t best = 0;
		for (unsigned idx : order)
			best = std::max<int64_t>(best, (int64_t)fn(gv.players[idx]));
		return best;
	};
	int64_t max_mil  = max_of([](const PlayerView &p) { return p.military; });
	int64_t max_eco  = max_of([](const PlayerView &p) { return p.economy; });
	int64_t max_rel  = max_of([](const PlayerView &p) { return p.religion; });
	int64_t max_tech = max_of([](const PlayerView &p) { return p.technology; });
	int64_t max_won  = max_of([](const PlayerView &p) { return (int64_t)p.wonders * 100; });
	int64_t max_tot  = max_of([](const PlayerView &p) { return p.score; });
	int64_t max_kill = max_of([](const PlayerView &p) { return p.kills; });
	int64_t max_raz  = max_of([](const PlayerView &p) { return p.razings; });
	int64_t max_arm  = max_of([](const PlayerView &p) { return p.military_size; });
	int64_t max_food = max_of([](const PlayerView &p) { return p.food_total; });
	int64_t max_wood = max_of([](const PlayerView &p) { return p.wood_total; });
	int64_t max_gold = max_of([](const PlayerView &p) { return p.gold_total; });
	int64_t max_stn  = max_of([](const PlayerView &p) { return p.stone_total; });
	int64_t max_vil  = max_of([](const PlayerView &p) { return p.villagers; });
	int64_t max_conv = max_of([](const PlayerView &p) { return p.conversions; });
	int64_t max_tmpl = max_of([](const PlayerView &p) { return p.temples; });
	int64_t max_tcnt = max_of([](const PlayerView &p) { return p.technologies; });

	const float avail_h = std::max(32.0f, h - hdr_h - 6.0f);
	const float row_h = std::clamp(avail_h / (float)std::max<size_t>(1, order.size()), 26.0f, 40.0f);
	const bool needs_scroll = (float)order.size() * row_h > avail_h + 1.0f;

	ImDrawList *row_dl = dl;
	float row_base_y = y + hdr_h + 2.0f;
	if (needs_scroll) {
		ImGui::SetCursorScreenPos(ImVec2(x + 2.0f, y + hdr_h + 1.0f));
		ImGui::BeginChild("##ach_score_rows", ImVec2(w - 4.0f, avail_h), false, ImGuiWindowFlags_AlwaysVerticalScrollbar);
		ImGui::Dummy(ImVec2(1.0f, (float)order.size() * row_h + 2.0f));
		row_dl = ImGui::GetWindowDrawList();
		row_base_y = ImGui::GetWindowPos().y - ImGui::GetScrollY();
	}

	for (size_t ri = 0; ri < order.size(); ++ri) {
		unsigned pid = order[ri];
		const PlayerView &v = gv.players[pid];
		float ry = row_base_y + (float)ri * row_h;

		bool is_me = (pid == local_pid);
		bool is_winner = gv.team_won != 0 && v.init.team == gv.team_won;

		ImU32 row_bg = is_me
			? IM_COL32(84, 64, 34, 155)
			: (ri % 2 == 0 ? IM_COL32(36, 28, 21, 125) : IM_COL32(28, 22, 16, 125));
		row_dl->AddRectFilled(ImVec2(x + 3, ry), ImVec2(x + w - 3, ry + row_h - 1.0f), row_bg);
		if (is_me)
			row_dl->AddRectFilled(ImVec2(x + 3, ry), ImVec2(x + 7, ry + row_h - 1.0f), IM_COL32(246, 206, 98, 240));
		row_dl->AddLine(ImVec2(x + 4, ry + row_h - 1.0f), ImVec2(x + w - 4, ry + row_h - 1.0f), IM_COL32(95, 76, 48, 80));

		// Column 0: color swatch + player name + civ + winner/defeated tag
		ImU32 pcol = mp_player_color_u32((uint8_t)pid, v.alive ? 255 : 150);
		float sw_sz = 12.0f;
		float sw_x = cx[0] + 4.0f;
		float sw_y = ry + (row_h - sw_sz) * 0.5f;
		row_dl->AddRectFilled(ImVec2(sw_x, sw_y), ImVec2(sw_x + sw_sz, sw_y + sw_sz), pcol, 2.0f);
		row_dl->AddRect(ImVec2(sw_x, sw_y), ImVec2(sw_x + sw_sz, sw_y + sw_sz), IM_COL32(20, 14, 10, 220), 2.0f);

		std::string name_line = v.init.name;
		if (is_winner)
			name_line = "* " + name_line;
		std::string civ_str = civ_label((uint8_t)v.init.civ);
		std::string full_label = name_line + "  (" + civ_str + ")";
		if (!v.alive)
			full_label += v.resigned ? " [Resigned]" : " [Defeated]";

		ImU32 name_col = is_winner ? col_gold : (v.alive ? col_text : col_dim);
		draw_cell_text(row_dl, body_font, fsz, sw_x + sw_sz + 8.0f, ry, cw[0] - (sw_sz + 14.0f), row_h,
			full_label.c_str(), name_col, false, false);

		auto cell_num = [&](size_t ci, int64_t val, int64_t maxv, bool bold_gold = false) {
			ImU32 c = (val > 0 && val == maxv) ? col_gold : (bold_gold ? IM_COL32(250, 232, 180, 255) : (v.alive ? col_text : col_dim));
			std::string s = fmt_num(val);
			draw_cell_text(row_dl, body_font, fsz, cx[ci] + 4.0f, ry, cw[ci] - 8.0f, row_h,
				s.c_str(), c, cols[ci].right_align, cols[ci].center_align);
		};

		switch (tab) {
		case AchTab::summary: {
			cell_num(1, v.military, max_mil);
			cell_num(2, v.economy, max_eco);
			cell_num(3, v.religion, max_rel);
			cell_num(4, v.technology, max_tech);
			cell_num(5, (int64_t)v.wonders * 100, max_won);
			draw_cell_text(row_dl, body_font, fsz, cx[6] + 4.0f, ry, cw[6] - 8.0f, row_h,
				v.alive ? "100" : "0", v.alive ? col_green : col_red, false, true);
			cell_num(7, v.score, max_tot, true);
			break;
		}
		case AchTab::military: {
			cell_num(1, v.kills, max_kill);
			cell_num(2, v.losses, -1);
			char kdbuf[24];
			if (v.losses == 0)
				std::snprintf(kdbuf, sizeof kdbuf, v.kills > 0 ? "%.1f" : "0.0", (float)v.kills);
			else
				std::snprintf(kdbuf, sizeof kdbuf, "%.2f", (float)v.kills / (float)v.losses);
			draw_cell_text(row_dl, body_font, fsz, cx[3] + 4.0f, ry, cw[3] - 8.0f, row_h,
				kdbuf, v.alive ? col_text : col_dim, true, false);
			cell_num(4, v.razings, max_raz);
			cell_num(5, v.military_size, max_arm);
			cell_num(6, v.military, max_mil, true);
			break;
		}
		case AchTab::economy: {
			cell_num(1, v.food_total, max_food);
			cell_num(2, v.wood_total, max_wood);
			cell_num(3, v.gold_total, max_gold);
			cell_num(4, v.stone_total, max_stn);
			cell_num(5, v.villagers, max_vil);
			cell_num(6, v.economy, max_eco, true);
			break;
		}
		case AchTab::religion: {
			cell_num(1, v.conversions, max_conv);
			cell_num(2, v.temples, max_tmpl);
			cell_num(3, v.wonders, max_won / 100);
			cell_num(4, v.religion, max_rel, true);
			break;
		}
		case AchTab::technology: {
			draw_cell_text(row_dl, body_font, fsz, cx[1] + 4.0f, ry, cw[1] - 8.0f, row_h,
				age_name(v.age), v.age >= 4 ? col_gold : (v.alive ? col_text : col_dim), false, true);
			cell_num(2, v.technologies, max_tcnt);
			draw_cell_text(row_dl, body_font, fsz, cx[3] + 4.0f, ry, cw[3] - 8.0f, row_h,
				v.bronze_first ? "Yes (+25)" : "-", v.bronze_first ? col_gold : col_dim, false, true);
			draw_cell_text(row_dl, body_font, fsz, cx[4] + 4.0f, ry, cw[4] - 8.0f, row_h,
				v.iron_first ? "Yes (+50)" : "-", v.iron_first ? col_gold : col_dim, false, true);
			draw_cell_text(row_dl, body_font, fsz, cx[5] + 4.0f, ry, cw[5] - 8.0f, row_h,
				v.most_technologies ? "Yes (+25)" : "-", v.most_technologies ? col_gold : col_dim, false, true);
			cell_num(6, v.technology, max_tech, true);
			break;
		}
		default:
			break;
		}
	}

	if (needs_scroll)
		ImGui::EndChild();
}

void draw_awards_strip(
	ImDrawList *dl,
	float x, float y, float w, float h,
	const BackgroundColors &bcol,
	const Assets &a,
	const GameView &gv,
	ImFont *body_font,
	float fsz)
{
	if (gv.players.size() <= 1 || h < 42.0f)
		return;

	struct Award {
		const char *title;
		unsigned pid;
		std::string value;
	};

	auto pick_best = [&](auto metric) -> unsigned {
		unsigned best_p = 1;
		int64_t best_v = metric(gv.players[1]);
		for (unsigned i = 2; i < gv.players.size(); ++i) {
			int64_t val = metric(gv.players[i]);
			if (val > best_v) {
				best_v = val;
				best_p = i;
			}
		}
		return best_p;
	};

	unsigned p_score = pick_best([](const PlayerView &p) { return p.score; });
	unsigned p_kills = pick_best([](const PlayerView &p) { return (int64_t)p.kills * 10 + p.razings; });
	unsigned p_econ  = pick_best([](const PlayerView &p) { return (int64_t)p.economy; });
	unsigned p_tech  = pick_best([](const PlayerView &p) { return (int64_t)p.technology * 10 + p.age; });

	Award awards[4] = {
		{"Supreme Ruler",  p_score, fmt_num(gv.players[p_score].score) + " pts"},
		{"Warlord",        p_kills, fmt_num(gv.players[p_kills].kills) + " kills, " + fmt_num(gv.players[p_kills].razings) + " razed"},
		{"Grand Tycoon",   p_econ,  fmt_num(gv.players[p_econ].economy) + " eco"},
		{"Great Scholar",  p_tech,  std::string(age_name(gv.players[p_tech].age)) + " (" + fmt_num(gv.players[p_tech].technologies) + " techs)"},
	};

	const float gap = 10.0f;
	const float cw = (w - gap * 3.0f) * 0.25f;
	for (int i = 0; i < 4; ++i) {
		float cx = x + (cw + gap) * i;
		dl->AddRectFilled(ImVec2(cx, y), ImVec2(cx + cw, y + h), IM_COL32(30, 23, 17, 215), 2.0f);
		draw_beveled_border(dl, cx, y, cw, h, bcol, true);

		const PlayerView &pv = gv.players[awards[i].pid];
		ImU32 pcol = mp_player_color_u32((uint8_t)awards[i].pid);
		dl->AddRectFilled(ImVec2(cx + 2, y + 2), ImVec2(cx + 6, y + h - 2), pcol);

		draw_shadow_text(dl, body_font, fsz * 0.90f, ImVec2(cx + 12, y + 5),
			awards[i].title, IM_COL32(232, 198, 120, 255));
		std::string who = pv.init.name + " (" + civ_label((uint8_t)pv.init.civ) + ")";
		draw_shadow_text(dl, body_font, fsz * 0.95f, ImVec2(cx + 12, y + 21),
			who.c_str(), IM_COL32(246, 240, 224, 255));
		if (h >= 54.0f) {
			draw_shadow_text(dl, body_font, fsz * 0.86f, ImVec2(cx + 12, y + 37),
				awards[i].value.c_str(), IM_COL32(198, 186, 158, 255));
		}
	}
}

void draw_timeline_view(
	ImDrawList *dl,
	float x, float y, float w, float h,
	const BackgroundColors &bcol,
	const Assets &a,
	const GameView &gv,
	unsigned local_pid,
	Audio &sfx,
	TimelineMode &mode,
	ImFont *body_font,
	float fsz)
{
	// Mode switcher bar
	const float bar_h = 30.0f;
	const char *mode_labels[4] = {"World Population %", "Total Units", "Military", "Total Score"};
	float bx = x;
	for (int m = 0; m < 4; ++m) {
		float bw = std::min(156.0f, (w - 30.0f) * 0.25f);
		char idbuf[32];
		std::snprintf(idbuf, sizeof idbuf, "##tl_mode_%d", m);
		if (classic_button(idbuf, mode_labels[m], bx, y, bw, bar_h, bcol, sfx, (int)mode == m, false, nullptr, false))
			mode = (TimelineMode)m;
		bx += bw + 8.0f;
	}

	const float legend_h = 36.0f;
	const float panel_y = y + bar_h + 8.0f;
	const float panel_h = std::max(120.0f, h - bar_h - legend_h - 14.0f);

	// Sunken chart background
	dl->AddRectFilled(ImVec2(x, panel_y), ImVec2(x + w, panel_y + panel_h), IM_COL32(20, 16, 12, 228), 2.0f);
	draw_beveled_border(dl, x, panel_y, w, panel_h, bcol, true);

	// Build samples (if game was super brief, synthesize a clean 2-point snapshot from current players)
	std::vector<TimelineSample> fallback_samples;
	const std::vector<TimelineSample> *samples_ptr = &gv.timeline;
	if (gv.timeline.size() < 2 && gv.players.size() > 1) {
		TimelineSample s0;
		s0.tick = 0;
		s0.players.resize(gv.players.size());
		for (size_t i = 1; i < gv.players.size(); ++i) {
			s0.players[i].pop = std::max<uint16_t>(1, gv.players[i].units);
			s0.players[i].military = gv.players[i].military_size;
			s0.players[i].workers = gv.players[i].villagers;
			s0.players[i].score = (int32_t)gv.players[i].score;
			s0.players[i].age = (uint8_t)gv.players[i].age;
			s0.players[i].alive = gv.players[i].alive;
		}
		TimelineSample s1 = s0;
		s1.tick = std::max(20u, gv.ticks);
		fallback_samples.push_back(s0);
		fallback_samples.push_back(s1);
		samples_ptr = &fallback_samples;
	}
	const auto &samples = *samples_ptr;
	const size_t n_players = gv.players.size();

	// Plot area margins inside sunken panel
	const float plot_l = x + 58.0f;
	const float plot_r = x + w - 20.0f;
	const float plot_t = panel_y + 28.0f; // headroom for milestone badges
	const float plot_b = panel_y + panel_h - 28.0f;
	const float plot_w = std::max(40.0f, plot_r - plot_l);
	const float plot_h = std::max(40.0f, plot_b - plot_t);

	// Inner chart backdrop
	dl->AddRectFilled(ImVec2(plot_l, plot_t), ImVec2(plot_r, plot_b), IM_COL32(14, 11, 9, 210));
	dl->AddRect(ImVec2(plot_l, plot_t), ImVec2(plot_r, plot_b), IM_COL32(130, 106, 68, 175));

	if (samples.size() < 2 || n_players <= 1) {
		draw_cell_text(dl, body_font, fsz, plot_l, plot_t, plot_w, plot_h,
			"Timeline data will appear as the match progresses.", IM_COL32(190, 176, 148, 220), false, true);
		return;
	}

	const uint32_t t_min = samples.front().tick;
	const uint32_t t_max = std::max(t_min + 20u, samples.back().tick);
	auto tick_to_x = [&](uint32_t tk) -> float {
		float u = (float)(tk - t_min) / (float)(t_max - t_min);
		return plot_l + std::clamp(u, 0.0f, 1.0f) * plot_w;
	};

	auto sample_val = [&](const TimelineSample &s, size_t pid) -> float {
		if (pid >= s.players.size()) return 0.0f;
		const auto &pt = s.players[pid];
		switch (mode) {
		case TimelineMode::pop_share:
		case TimelineMode::total_units: return (float)pt.pop;
		case TimelineMode::military:    return (float)pt.military;
		case TimelineMode::score:       return (float)std::max(0, pt.score);
		}
		return 0.0f;
	};

	// Determine Y scale for line modes
	float y_max = 100.0f;
	if (mode != TimelineMode::pop_share) {
		float raw_max = 1.0f;
		for (const auto &s : samples)
			for (size_t p = 1; p < n_players; ++p)
				raw_max = std::max(raw_max, sample_val(s, p));
		// Round up to a clean tick value
		float mag = std::pow(10.0f, std::floor(std::log10(raw_max)));
		float norm = raw_max / mag;
		float nice = norm <= 1.2f ? 1.2f : (norm <= 2.0f ? 2.0f : (norm <= 5.0f ? 5.0f : 10.0f));
		y_max = std::max(4.0f, nice * mag);
	}

	// Horizontal gridlines & Y-axis labels
	for (int gi = 0; gi <= 4; ++gi) {
		float frac = (float)gi / 4.0f;
		float gy = plot_b - frac * plot_h;
		dl->AddLine(ImVec2(plot_l, gy), ImVec2(plot_r, gy),
			gi == 0 ? IM_COL32(150, 124, 80, 190) : IM_COL32(90, 76, 54, 90));
		char ylbl[24];
		if (mode == TimelineMode::pop_share)
			std::snprintf(ylbl, sizeof ylbl, "%d%%", gi * 25);
		else
			std::snprintf(ylbl, sizeof ylbl, "%d", (int)std::lround(frac * y_max));
		draw_cell_text(dl, body_font, fsz * 0.85f, x + 4.0f, gy - 8.0f, plot_l - x - 10.0f, 16.0f,
			ylbl, IM_COL32(204, 190, 162, 225), true, false);
	}

	// Vertical time gridlines & X-axis labels
	const int x_ticks = std::clamp((int)(plot_w / 110.0f), 3, 8);
	for (int xi = 0; xi <= x_ticks; ++xi) {
		float frac = (float)xi / (float)x_ticks;
		float gx = plot_l + frac * plot_w;
		dl->AddLine(ImVec2(gx, plot_t), ImVec2(gx, plot_b), IM_COL32(90, 76, 54, 75));
		uint32_t tk = t_min + (uint32_t)std::lround(frac * (float)(t_max - t_min));
		std::string tstr = format_time_hms(tk);
		draw_cell_text(dl, body_font, fsz * 0.85f, gx - 28.0f, plot_b + 4.0f, 56.0f, 18.0f,
			tstr.c_str(), IM_COL32(204, 190, 162, 230), false, true);
	}

	// Draw data series
	if (mode == TimelineMode::pop_share) {
		// Classic AoE1 100% stacked population bands
		std::vector<float> prev_top(samples.size(), 0.0f);
		std::vector<float> next_top(samples.size(), 0.0f);

		for (size_t pid = 1; pid < n_players; ++pid) {
			ImVec4 pc = mp_player_color((uint8_t)pid);
			// Rich opaque band fill (blended slightly toward dark parchment) prevents subpixel quad seams
			ImU32 fill_col = IM_COL32(
				(int)(pc.x * 208.0f + 14.0f),
				(int)(pc.y * 208.0f + 11.0f),
				(int)(pc.z * 208.0f + 9.0f),
				255);
			ImU32 edge_col = mp_player_color_u32((uint8_t)pid, 255);

			for (size_t si = 0; si < samples.size(); ++si) {
				float tot = 0.0f;
				for (size_t p = 1; p < n_players; ++p)
					tot += sample_val(samples[si], p);
				float share = tot > 0.0f ? sample_val(samples[si], pid) / tot : 0.0f;
				next_top[si] = std::min(1.0f, prev_top[si] + share);
			}

			for (size_t si = 0; si + 1 < samples.size(); ++si) {
				float x0 = tick_to_x(samples[si].tick);
				float x1 = tick_to_x(samples[si + 1].tick);
				float y0_bot = plot_b - prev_top[si] * plot_h;
				float y1_bot = plot_b - prev_top[si + 1] * plot_h;
				float y0_top = plot_b - next_top[si] * plot_h;
				float y1_top = plot_b - next_top[si + 1] * plot_h;
				if (next_top[si] > prev_top[si] || next_top[si + 1] > prev_top[si + 1]) {
					dl->AddQuadFilled(
						ImVec2(x0, y0_top), ImVec2(x1, y1_top),
						ImVec2(x1, y1_bot), ImVec2(x0, y0_bot),
						fill_col);
					dl->AddLine(ImVec2(x0, y0_top), ImVec2(x1, y1_top), edge_col, 1.5f);
				}
			}
			prev_top = next_top;
		}
	} else {
		// Multi-line chart with subtle under-fill for local player
		for (size_t pid = 1; pid < n_players; ++pid) {
			ImU32 line_col = mp_player_color_u32((uint8_t)pid, 255);
			ImU32 fill_col = mp_player_color_u32((uint8_t)pid, pid == local_pid ? 54 : 22);
			float thick = (pid == local_pid) ? 2.8f : 2.0f;

			for (size_t si = 0; si + 1 < samples.size(); ++si) {
				float x0 = tick_to_x(samples[si].tick);
				float x1 = tick_to_x(samples[si + 1].tick);
				float y0 = plot_b - std::clamp(sample_val(samples[si], pid) / y_max, 0.0f, 1.0f) * plot_h;
				float y1 = plot_b - std::clamp(sample_val(samples[si + 1], pid) / y_max, 0.0f, 1.0f) * plot_h;
				dl->AddQuadFilled(ImVec2(x0, y0), ImVec2(x1, y1), ImVec2(x1, plot_b), ImVec2(x0, plot_b), fill_col);
				dl->AddLine(ImVec2(x0, y0), ImVec2(x1, y1), line_col, thick);
			}
		}
	}

	// Milestone event pins along top of plot
	for (const TimelineEvent &ev : gv.timeline_events) {
		if (ev.playerid == 0 || ev.playerid >= n_players)
			continue;
		float ex = tick_to_x(ev.tick);
		ImU32 ecol = mp_player_color_u32(ev.playerid);
		const char *badge = "II";
		bool major = false;
		switch (ev.kind) {
		case TimelineEventKind::age_tool:    badge = "II";  break;
		case TimelineEventKind::age_bronze:  badge = "III"; break;
		case TimelineEventKind::age_iron:    badge = "IV";  major = true; break;
		case TimelineEventKind::wonder_done: badge = "W";   major = true; break;
		case TimelineEventKind::defeated:    badge = "X";   major = true; break;
		}
		if (major)
			dl->AddLine(ImVec2(ex, plot_t), ImVec2(ex, plot_b), IM_COL32(255, 224, 130, 75), 1.0f);

		float by = plot_t - 12.0f;
		dl->AddCircleFilled(ImVec2(ex, by), 9.0f, IM_COL32(22, 17, 13, 235));
		dl->AddCircle(ImVec2(ex, by), 9.0f, ecol, 16, 1.8f);
		draw_cell_text(dl, body_font, fsz * 0.78f, ex - 10.0f, by - 7.0f, 20.0f, 14.0f,
			badge, ev.kind == TimelineEventKind::defeated ? IM_COL32(240, 110, 96, 255) : IM_COL32(255, 236, 164, 255), false, true);
	}

	// Interactive hover scrubber + rich tooltip
	ImGuiIO &io = ImGui::GetIO();
	ImVec2 mp = io.MousePos;
	if (ImGui::IsWindowHovered() && mp.x >= plot_l && mp.x <= plot_r && mp.y >= plot_t - 18.0f && mp.y <= plot_b) {
		float frac = std::clamp((mp.x - plot_l) / plot_w, 0.0f, 1.0f);
		uint32_t hover_tick = t_min + (uint32_t)std::lround(frac * (float)(t_max - t_min));

		// Nearest sample
		size_t best_si = 0;
		uint32_t best_dt = UINT32_MAX;
		for (size_t si = 0; si < samples.size(); ++si) {
			uint32_t dt = samples[si].tick > hover_tick ? (samples[si].tick - hover_tick) : (hover_tick - samples[si].tick);
			if (dt < best_dt) {
				best_dt = dt;
				best_si = si;
			}
		}

		const TimelineSample &hs = samples[best_si];
		float sx = tick_to_x(hs.tick);
		dl->AddLine(ImVec2(sx, plot_t), ImVec2(sx, plot_b), IM_COL32(255, 224, 128, 210), 1.5f);

		if (mode != TimelineMode::pop_share) {
			for (size_t pid = 1; pid < n_players; ++pid) {
				float vy = plot_b - std::clamp(sample_val(hs, pid) / y_max, 0.0f, 1.0f) * plot_h;
				ImU32 pcol = mp_player_color_u32((uint8_t)pid);
				dl->AddCircleFilled(ImVec2(sx, vy), 4.0f, pcol);
				dl->AddCircle(ImVec2(sx, vy), 4.0f, IM_COL32(255, 255, 255, 230), 12, 1.2f);
			}
		}

		float tot_pop = 0.0f;
		for (size_t pid = 1; pid < n_players; ++pid)
			tot_pop += sample_val(hs, pid);

		ImGui::BeginTooltip();
		ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.45f, 1.0f), "Time %s", format_time_hms(hs.tick).c_str());
		ImGui::Separator();
		for (size_t pid = 1; pid < n_players; ++pid) {
			const PlayerView &pv = gv.players[pid];
			ImVec4 pc = mp_player_color((uint8_t)pid);
			float val = sample_val(hs, pid);
			if (mode == TimelineMode::pop_share) {
				float pct = tot_pop > 0.0f ? (val * 100.0f / tot_pop) : 0.0f;
				ImGui::TextColored(pc, "%-14s  %.0f units (%.0f%%)", pv.init.name.c_str(), val, pct);
			} else {
				ImGui::TextColored(pc, "%-14s  %.0f", pv.init.name.c_str(), val);
			}
		}
		// Any milestones near hovered time
		uint32_t win_ticks = std::max(120u, (t_max - t_min) / 24u);
		bool printed_hdr = false;
		for (const TimelineEvent &ev : gv.timeline_events) {
			uint32_t dt = ev.tick > hs.tick ? (ev.tick - hs.tick) : (hs.tick - ev.tick);
			if (dt <= win_ticks && ev.playerid > 0 && ev.playerid < n_players) {
				if (!printed_hdr) {
					ImGui::Separator();
					printed_hdr = true;
				}
				const char *edesc = "Reached Tool Age";
				switch (ev.kind) {
				case TimelineEventKind::age_tool:    edesc = "Reached Tool Age"; break;
				case TimelineEventKind::age_bronze:  edesc = "Reached Bronze Age"; break;
				case TimelineEventKind::age_iron:    edesc = "Reached Iron Age"; break;
				case TimelineEventKind::wonder_done: edesc = "Completed a Wonder!"; break;
				case TimelineEventKind::defeated:    edesc = "Defeated"; break;
				}
				ImGui::Text("%s: %s (%s)", gv.players[ev.playerid].init.name.c_str(), edesc, format_time_hms(ev.tick).c_str());
			}
		}
		ImGui::EndTooltip();
	}

	// Player legend bar below chart
	float ly = panel_y + panel_h + 8.0f;
	float lx = x + 4.0f;
	for (size_t pid = 1; pid < n_players; ++pid) {
		const PlayerView &pv = gv.players[pid];
		ImU32 pcol = mp_player_color_u32((uint8_t)pid);
		std::string lbl = pv.init.name + " (" + civ_label((uint8_t)pv.init.civ) + ")";
		ImVec2 lsz = body_font ? body_font->CalcTextSizeA(fsz * 0.90f, FLT_MAX, 0.0f, lbl.c_str()) : ImGui::CalcTextSize(lbl.c_str());
		float item_w = 14.0f + lsz.x + 18.0f;
		if (lx + item_w > x + w && lx > x + 4.0f) {
			lx = x + 4.0f;
			ly += 18.0f;
		}
		dl->AddRectFilled(ImVec2(lx, ly + 3.0f), ImVec2(lx + 11.0f, ly + 14.0f), pcol, 2.0f);
		dl->AddRect(ImVec2(lx, ly + 3.0f), ImVec2(lx + 11.0f, ly + 14.0f), IM_COL32(20, 14, 10, 220), 2.0f);
		draw_shadow_text(dl, body_font, fsz * 0.90f, ImVec2(lx + 16.0f, ly + 1.0f),
			lbl.c_str(), pv.alive ? IM_COL32(236, 226, 204, 255) : IM_COL32(158, 146, 128, 220));
		lx += item_w;
	}
}

} // namespace

bool Engine::show_achievements(Frame &f, bool bkg) {
	ZoneScoped;
	(void)f;
	ImGuiIO &io = ImGui::GetIO();
	Assets &a = *assets.get();

	const bool is_end_screen = !bkg;
	const bool is_victory = (menu_state == MenuState::victory) || (cv.gameover && cv.victory);
	const io::DrsId bkg_id = is_end_screen
		? (is_victory ? io::DrsId::bkg_victory : io::DrsId::bkg_defeat)
		: io::DrsId::bkg_achievements;
	const BackgroundColors &bcol = a.bkg_cols.at(bkg_id);

	ImDrawList *dl = ImGui::GetWindowDrawList();
	ImVec2 wpos = ImGui::GetWindowPos();
	ImVec2 cmin = ImGui::GetWindowContentRegionMin();
	ImVec2 cmax = ImGui::GetWindowContentRegionMax();
	float tlx = wpos.x + cmin.x;
	float tly = wpos.y + cmin.y;
	float brx = wpos.x + cmax.x;
	float bry = wpos.y + cmax.y;

	if (bkg) {
		const gfx::ImageRef &ref = a.at(io::DrsId::bkg_achievements);
		dl->AddImage(tex1, ImVec2(tlx, tly), ImVec2(brx, bry), ImVec2(ref.s0, ref.t0), ImVec2(ref.s1, ref.t1));
	}

	const float avail_w = std::max(420.0f, brx - tlx);
	const float avail_h = std::max(360.0f, bry - tly);

	// Centered card layout on full-screen victory/defeat; full-bleed inside in-game Achievements window
	const float card_w = is_end_screen ? std::min(1040.0f, avail_w - 48.0f) : (avail_w - 16.0f);
	const float card_h = is_end_screen ? std::min(680.0f, avail_h - 44.0f) : (avail_h - 16.0f);
	const float card_x = tlx + (avail_w - card_w) * 0.5f;
	const float card_y = tly + (avail_h - card_h) * 0.5f;

	draw_beveled_panel(dl, card_x, card_y, card_w, card_h, bcol, is_end_screen ? 222 : 206);

	ImFont *body_font = fnt.arial ? fnt.arial.fnt : ImGui::GetFont();
	ImFont *head_font = fnt.copper2 ? fnt.copper2.fnt : body_font;
	ImFont *title_font = fnt.copper ? fnt.copper.fnt : head_font;
	const float body_sz = fnt.arial ? fnt.arial.size() : 14.0f;
	const float head_sz = fnt.copper2 ? fnt.copper2.size() : 22.0f;
	const float title_sz = fnt.copper ? fnt.copper.size() : 34.0f;

	const float pad = 18.0f;
	const float inner_x = card_x + pad;
	const float inner_w = card_w - pad * 2.0f;

	// --- Header Banner ---
	float cur_y = card_y + 14.0f;
	const float hdr_block_h = is_end_screen ? 68.0f : 44.0f;
	{
		const char *headline = is_end_screen
			? (is_victory ? "VICTORY!" : "DEFEAT")
			: "ACHIEVEMENTS";
		ImU32 head_col = is_end_screen
			? (is_victory ? IM_COL32(255, 218, 98, 255) : IM_COL32(238, 114, 92, 255))
			: IM_COL32(248, 224, 160, 255);

		ImFont *hf = is_end_screen ? title_font : head_font;
		float hsz = is_end_screen ? title_sz : head_sz;
		draw_shadow_text(dl, hf, hsz, ImVec2(inner_x, cur_y), headline, head_col, IM_COL32(0, 0, 0, 240));

		// Match duration badge on top-right
		std::string time_str = "Game Time  " + format_time_hms(gv.ticks);
		ImVec2 tsz = body_font ? body_font->CalcTextSizeA(body_sz, FLT_MAX, 0.0f, time_str.c_str()) : ImGui::CalcTextSize(time_str.c_str());
		float tbx = inner_x + inner_w - tsz.x - 18.0f;
		float tby = cur_y + 4.0f;
		dl->AddRectFilled(ImVec2(tbx, tby), ImVec2(inner_x + inner_w, tby + tsz.y + 10.0f), IM_COL32(22, 17, 13, 215), 2.0f);
		draw_beveled_border(dl, tbx, tby, tsz.x + 18.0f, tsz.y + 10.0f, bcol, true);
		draw_shadow_text(dl, body_font, body_sz, ImVec2(tbx + 9.0f, tby + 5.0f),
			time_str.c_str(), IM_COL32(242, 224, 176, 255));

		if (is_end_screen) {
			// Winner / outcome subtitle
			std::string sub;
			if (is_victory && cv.playerindex < gv.players.size()) {
				const PlayerView &me = gv.players[cv.playerindex];
				sub = "You led the " + civ_label((uint8_t)me.init.civ) + " empire to triumph!";
			} else if (gv.team_won != 0) {
				std::string winners;
				for (unsigned i = 1; i < gv.players.size(); ++i) {
					if (gv.players[i].init.team == gv.team_won) {
						if (!winners.empty()) winners += ", ";
						winners += gv.players[i].init.name + " (" + civ_label((uint8_t)gv.players[i].init.civ) + ")";
					}
				}
				sub = winners.empty() ? "Your civilization has fallen." : (winners + " claimed victory.");
			} else {
				sub = "Your civilization has fallen.";
			}
			draw_shadow_text(dl, body_font, body_sz * 1.05f, ImVec2(inner_x + 2.0f, cur_y + hsz + 2.0f),
				sub.c_str(), IM_COL32(232, 218, 190, 255));
		}

		cur_y += hdr_block_h;
		dl->AddLine(ImVec2(inner_x, cur_y), ImVec2(inner_x + inner_w, cur_y), IM_COL32(198, 160, 92, 190), 1.5f);
		cur_y += 10.0f;
	}

	// --- Category Tab Bar ---
	static AchTab active_tab = AchTab::summary;
	static TimelineMode tl_mode = TimelineMode::pop_share;
	if (show_timeline && active_tab != AchTab::timeline)
		active_tab = AchTab::timeline;
	else if (!show_timeline && active_tab == AchTab::timeline)
		active_tab = AchTab::summary;

	const char *tab_names[6] = {"Summary", "Military", "Economy", "Religion", "Technology", "Timeline"};
	const float tab_h = 34.0f;
	const float tab_gap = 6.0f;
	const float tab_w = (inner_w - tab_gap * 5.0f) / 6.0f;
	for (int t = 0; t < 6; ++t) {
		float tx = inner_x + (tab_w + tab_gap) * t;
		char tid[32];
		std::snprintf(tid, sizeof tid, "##ach_tab_%d", t);
		if (classic_button(tid, tab_names[t], tx, cur_y, tab_w, tab_h, bcol, sfx, (int)active_tab == t, false, nullptr, false)) {
			active_tab = (AchTab)t;
			show_timeline = (active_tab == AchTab::timeline);
		}
	}
	cur_y += tab_h + 12.0f;

	// --- Main Content Body ---
	const float footer_h = 42.0f;
	const float body_h = std::max(140.0f, (card_y + card_h - pad - footer_h - 10.0f) - cur_y);

	if (active_tab == AchTab::timeline) {
		draw_timeline_view(dl, inner_x, cur_y, inner_w, body_h, bcol, a, gv, cv.playerindex, sfx, tl_mode, body_font, body_sz);
	} else {
		const bool show_awards = (active_tab == AchTab::summary && body_h >= 240.0f && gv.players.size() > 1);
		const float awards_h = show_awards ? 62.0f : 0.0f;
		const float table_h = body_h - (show_awards ? (awards_h + 10.0f) : 0.0f);

		draw_score_table(dl, inner_x, cur_y, inner_w, table_h, bcol, a, gv, cv.playerindex, active_tab, body_font, body_sz);

		if (show_awards) {
			draw_awards_strip(dl, inner_x, cur_y + table_h + 10.0f, inner_w, awards_h, bcol, a, gv, body_font, body_sz);
		}
	}

	// --- Footer Action Bar ---
	const float fy = card_y + card_h - pad - footer_h;
	const float btn_w = std::min(210.0f, (inner_w - 16.0f) * 0.42f);

	if (active_tab == AchTab::timeline) {
		if (classic_button("##ach_to_scores", "Score Summary", inner_x, fy, btn_w, footer_h, bcol, sfx)) {
			active_tab = AchTab::summary;
			show_timeline = false;
		}
	} else {
		if (classic_button("##ach_to_timeline", "View Timeline", inner_x, fy, btn_w, footer_h, bcol, sfx)) {
			active_tab = AchTab::timeline;
			show_timeline = true;
		}
	}

	const char *close_lbl = is_end_screen ? "Main Menu" : "Close";
	if (classic_button("##ach_close", close_lbl, inner_x + inner_w - btn_w, fy, btn_w, footer_h, bcol, sfx)) {
		active_tab = AchTab::summary;
		show_timeline = false;
		return false;
	}

	return true;
}

void Engine::show_multiplayer_achievements() {
	ImGuiIO &io = ImGui::GetIO();

	float w = std::min(980.0f, io.DisplaySize.x - 40.0f);
	float h = std::min(620.0f, io.DisplaySize.y - 48.0f);
	ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Appearing);
	ImGui::SetNextWindowPos(ImVec2((io.DisplaySize.x - w) * 0.5f, (io.DisplaySize.y - h) * 0.5f), ImGuiCond_Appearing);
	ImGui::SetNextWindowSizeConstraints(ImVec2(std::min(640.0f, io.DisplaySize.x - 20.0f), std::min(440.0f, io.DisplaySize.y - 20.0f)),
		ImVec2(io.DisplaySize.x - 16.0f, io.DisplaySize.y - 16.0f));

	Frame f;
	if (!f.begin("Achievements", m_show_achievements, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
		return;

	if (!show_achievements(f, true))
		m_show_achievements = false;
}

}
