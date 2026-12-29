#include "engine.hpp"

#include "engine/sdl.hpp"

#include <cassert>
#include <cstdarg>
#include <cmath>

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_opengl3.h>

#include <minmax.hpp>
#include "ui.hpp"
#include "ui/fullscreenmenu.hpp"
#include "string.hpp"
#include "world/entity_info.hpp"
#include "world/terrain.hpp"

#include "../legacy/strings.hpp"

#include "os.hpp"

namespace aoe {

namespace ui {

static inline bool sfx_process(bool v, Audio &sfx) {
	if (v)
		sfx.play_sfx(SfxId::ui_click);
	return v;
}

bool btn(Frame &f, const char *str, Audio &sfx) {
	return sfx_process(f.btn(str), sfx);
}

bool btn(Frame &f, StrId id, Audio &sfx) {
	return btn(f, old_lang.find(id).c_str(), sfx);
}

bool btn(Frame &f, const char *str, TextHalign ha, Audio &sfx) {
	return sfx_process(f.btn(str, ha), sfx);
}

bool chkbox(Frame &f, const char *str, bool &b, Audio &sfx) {
	return sfx_process(f.chkbox(str, b), sfx);
}

void str(const char *s, TextHalign ha, bool wrap) {
	ImGui::TextUnformatted(s, (int)ha, wrap);
}

Frame::Frame() : open(false), active(false) {}

Frame::~Frame() {
	if (active) // frames always have to be closed
		close();
}

bool Frame::begin(const char *name, ImGuiWindowFlags flags) {
	assert(!open);
	open = ImGui::Begin(name, NULL, flags);
	active = true;
	return open;
}

bool Frame::begin(const char *name, bool &p_open, ImGuiWindowFlags flags) {
	assert(!open);
	open = ImGui::Begin(name, &p_open, flags);
	active = true;
	return open;
}

void Frame::close() {
	assert(active);
	ImGui::End();
	active = open = false;
}

void Frame::str2(const std::string &s, TextHalign ha, const ImVec4 &bg, bool wrap) {
	str2(s.c_str(), ha, bg, wrap);
}

void Frame::str2(const char *s, TextHalign ha, const ImVec4 &bg, bool wrap) {
	ImGui::PushStyleColor(ImGuiCol_Text, bg);
	ImGui::PushStyleColor(ImGuiCol_TextDisabled, bg);

	ImVec2 pos = ImGui::GetCursorPos();

	ImGui::SetCursorPos(ImVec2(pos.x - 2, pos.y + 2));
	ui::str(s, ha, wrap);

	ImGui::PopStyleColor(2);

	ImGui::SetCursorPos(pos);
	ui::str(s, ha, wrap);
}

void Frame::txt2(StrId id, TextHalign ha, const ImVec4 &bg) {
	std::string s(eng->txt(id));
	str2(s, ha, bg);
}

void Frame::str(const std::string &s) {
	str(s.c_str());
}

void Frame::str(const char *s) {
	ImGui::TextUnformatted(s);
}

void Frame::str(StrId id) {
	std::string s(eng->txt(id));
	str(s);
}

void Frame::fmt(const char *s, ...) {
	va_list args;
	va_start(args, s);

	ImGui::TextV(s, args);

	va_end(args);
}

bool chkbox(const char *s, bool &b) {
	return ImGui::Checkbox(s, &b);
}

bool Frame::chkbox(const char *s, bool &b) {
	return ui::chkbox(s, b);
}

bool Frame::btn(const char *s, TextHalign ha, const ImVec2 &sz) {
	return ImGui::Button(s, (int)ha, sz);
}

bool Frame::xbtn(const char *s, TextHalign ha, const ImVec2 &sz) {
	return xbtn(s, NULL, ha, sz);
}

bool Frame::xbtn(const char *s, const char *tooltip, TextHalign ha, const ImVec2 &sz) {
	ImGui::BeginDisabled();
	bool b = btn(s, ha, sz);
	ImGui::EndDisabled();
	if (tooltip && *tooltip && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
		FontGuard fg2(fnt.arial);
		ImGui::Tooltip(tooltip);
	}
	return b;
}

bool combo(const char *label, int &idx, const std::vector<std::string> &lst, int popup_max_height) {
	if (label && *label == '#') {
		ImGui::PushItemWidth(-1);
		bool b = ImGui::Combo(label, idx, lst, popup_max_height);
		ImGui::PopItemWidth();
		return b;
	}

	return ImGui::Combo(label, idx, lst, popup_max_height);
}

bool Frame::combo(const char *label, int &idx, const std::vector<std::string> &lst, int popup_max_height) {
	return ui::combo(label, idx, lst, popup_max_height);
}

static bool scalar(const char *label, int32_t &v, int32_t step) {
	static_assert(sizeof(v) == sizeof(int32_t));
	int32_t v_old = v;
	bool b = false;

	if (label && *label == '#') {
		ImGui::PushItemWidth(-1);
		b = ImGui::InputScalar(label, ImGuiDataType_S32, &v, step ? (const void *)&step : NULL);
		ImGui::PopItemWidth();
	} else {
		b = ImGui::InputScalar(label, ImGuiDataType_S32, &v, step ? (const void *)&step : NULL);
	}

	return b && v != v_old;
}

static bool scalar(const char *label, uint32_t &v, uint32_t step) {
	static_assert(sizeof(v) == sizeof(uint32_t));
	uint32_t v_old = v;
	bool b = false;

	if (label && *label == '#') {
		ImGui::PushItemWidth(-1);
		b = ImGui::InputScalar(label, ImGuiDataType_U32, &v, step ? (const void *)&step : NULL);
		ImGui::PopItemWidth();
	} else {
		b = ImGui::InputScalar(label, ImGuiDataType_U32, &v, step ? (const void *)&step : NULL);
	}

	return b && v != v_old;
}

bool Frame::scalar(const char *label, int32_t &v, int32_t step) {
	return ui::scalar(label, v, step);
}

bool Frame::scalar(const char *label, uint32_t &v, uint32_t step) {
	return ui::scalar(label, v, step);
}

bool Frame::scalar(const char *label, int32_t &v, int32_t step, int32_t min, int32_t max) {
	v = std::clamp(v, min, max);
	int32_t v_old = v;
	bool b = ui::scalar(label, v, step);
	v = std::clamp(v, min, max);
	return b && v != v_old;
}

bool Frame::scalar(const char *label, uint32_t &v, uint32_t step, uint32_t min, uint32_t max) {
	v = std::clamp(v, min, max);
	uint32_t v_old = v;
	bool b = ui::scalar(label, v, step);
	v = std::clamp(v, min, max);
	return b && v != v_old;
}

static bool text(const char *label, std::string &buf, ImGuiInputTextFlags flags) {
	if (label && *label == '#') {
		ImGui::PushItemWidth(-1);
		bool b = ImGui::InputText(label, buf, flags);
		ImGui::PopItemWidth();
		return b;
	}
	return ImGui::InputText(label, buf, flags);
}

bool Frame::text(const char *label, std::string &buf, ImGuiInputTextFlags flags) {
	return ui::text(label, buf, flags);
}

void Frame::sl() {
	ImGui::SameLine();
}

Child::Child() : open(false), active(false) {}

Child::~Child() {
	if (active) // children always have to be closed
		close();
}

bool Child::begin(const char *str_id, const ImVec2 &size, bool border, ImGuiWindowFlags extra_flags) {
	assert(!open);
	open = ImGui::BeginChild(str_id, size, border, extra_flags);
	active = true;
	return open;
}

void Child::close() {
	assert(active);
	ImGui::EndChild();
	active = open = false;
}

Table::Table() : open(false) {}

Table::~Table() {
	if (open)
		close();
}

bool Table::begin(const char *str_id, int columns, ImGuiTableFlags flags) {
	assert(!open);
	open = ImGui::BeginTable(str_id, columns, flags);
	return open;
}

void Table::close() {
	assert(open);
	ImGui::EndTable();
	open = false;
}

void Table::row(int id, std::initializer_list<const char*> lst) {
	ImGui::PushID(id);
	ImGui::TableNextRow();
	ImGui::TableSetColumnIndex(0);

	bool fst = true;

	for (const char *s : lst) {
		if (fst)
			fst = false;
		else
			ImGui::TableNextColumn();

		ImGui::TextUnformatted(s);
	}

	ImGui::PopID();
}

Row::Row(int size, int id) : pos(0), size(size), id(id) {
	ImGui::PushID(id);
	ImGui::TableNextRow();
	ImGui::TableSetColumnIndex(0);
}

Row::~Row() {
	ImGui::PopID();
}

void Row::next() {
	if (pos < size) {
		++pos;
		ImGui::TableNextColumn();
	}
}

void Row::str(const std::string &s) {
	str(s.c_str());
}

void Row::str(const char *s) {
	assert(pos < size);

	ImGui::TextUnformatted(s);
	next();
}

void Row::strs(std::initializer_list<const char*> lst) {
	assert(lst.size() == size);

	for (const char *s : lst)
		str(s);
}

void Row::fmt(const char *s, ...) {
	va_list args;
	va_start(args, s);

	ImGui::TextV(s, args);

	va_end(args);

	next();
}

bool Row::chkbox(const char *s, bool &v) {
	bool b = ui::chkbox(s, v);
	next();
	return b;
}

bool Row::scalar(const char *label, int32_t &v, int32_t step) {
	bool b = ui::scalar(label, v, step);
	next();
	return b;
}

bool Row::scalar(const char *label, uint32_t &v, uint32_t step) {
	bool b = ui::scalar(label, v, step);
	next();
	return b;
}

bool Row::text(const char *label, std::string &buf, ImGuiInputTextFlags flags) {
	bool b = ui::text(label, buf, flags);
	next();
	return b;
}

HSVcol::HSVcol(int i) : i(i) {
	ImGui::PushStyleColor(ImGuiCol_Button, (ImVec4)ImColor::HSV(i / 7.0f, 0.6f, 0.6f));
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, (ImVec4)ImColor::HSV(i / 7.0f, 0.7f, 0.7f));
	ImGui::PushStyleColor(ImGuiCol_ButtonActive, (ImVec4)ImColor::HSV(i / 7.0f, 0.8f, 0.8f));
}

HSVcol::~HSVcol() {
	ImGui::PopStyleColor(3);
}

Popup::Popup(const std::string &description, PopupType type) : active(false), title(""), description(description), type(type) {
	switch (type) {
		case PopupType::error: title = "Error"; break;
		case PopupType::warning: title = "Warning"; break;
		default: title = "???"; break;
	}
}

bool Popup::show() {
	if (!active) {
		active = true;
		ImGui::OpenPopup(title.c_str());
	}

	ImGui::SetNextWindowSize(ImVec2(400, 0));

	if (ImGui::BeginPopupModal(title.c_str(), &active)) {
		ImGui::TextWrapped("%s", description.c_str());
		if (ImGui::Button("OK"))
			active = false;
		ImGui::EndPopup();
	}

	return active;
}

}

using namespace ui;

bool Engine::locked_settings() const noexcept {
	return server.get() == nullptr || multiplayer_ready;
}

static void DrawScenarioMenu(Frame &f, Audio &sfx, Assets &ass);

void UICache::load() {
	ZoneScoped;

	old_lang.collect_civs(civs);

	Assets &a = *this->e->assets.get();
	t_imgs.emplace_back(a.anim_at(io::DrsId::trn_desert));
	t_imgs.emplace_back(a.anim_at(io::DrsId::trn_desert));
	t_imgs.emplace_back(a.anim_at(io::DrsId::trn_grass));
	t_imgs.emplace_back(a.anim_at(io::DrsId::trn_water));
	t_imgs.emplace_back(a.anim_at(io::DrsId::trn_deepwater));
	t_imgs.emplace_back(a.anim_at(io::DrsId::trn_desert_overlay));
	t_imgs.emplace_back(a.anim_at(io::DrsId::trn_water_desert));
	t_imgs.emplace_back(a.anim_at(io::DrsId::trn_water_overlay));
}

void UICache::str2(const ImVec2 &pos, const char *text, bool invert) {
	ImU32 bg, fg;

	if (invert) {
		bg = IM_COL32(0, 0, 0, 255);
		fg = IM_COL32(255, 255, 255, 255);
	} else {
		bg = IM_COL32(255, 255, 255, 255);
		fg = IM_COL32(0, 0, 0, 255);
	}

	// Original message text draws the back color on the four diagonal offsets, then the face color.
	bkg->AddText(ImVec2(pos.x - 1, pos.y - 1), bg, text);
	bkg->AddText(ImVec2(pos.x - 1, pos.y + 1), bg, text);
	bkg->AddText(ImVec2(pos.x + 1, pos.y - 1), bg, text);
	bkg->AddText(ImVec2(pos.x + 1, pos.y + 1), bg, text);
	bkg->AddText(pos, fg, text);
}

void UICache::strnum(const ImVec2 &pos, int v) {
	char buf[16];
	snprintf(buf, sizeof buf, "%d", v);
	str2(pos, buf);
}

void UICache::str_scream(const char *txt) {
	ImGuiIO &io = ImGui::GetIO();
	FontGuard fg(fnt.copper2);

	ImVec2 sz(ImGui::CalcTextSize(txt));
	ImVec2 pos((io.DisplaySize.x - sz.x) / 2, (io.DisplaySize.y - sz.y) / 2);
	if (bkg)
		bkg->AddRectFilled(ImVec2(pos.x - 8, pos.y - 4), ImVec2(pos.x + sz.x + 8, pos.y + sz.y + 4), IM_COL32(0, 0, 0, 190));
	str2(pos, txt, true);
}

void UICache::game_mouse_process() {
	ZoneScoped;

	ImGuiIO &io = ImGui::GetIO();

	if (io.WantCaptureMouse) {
		hovered = invalid_ref;
		drag_preview.clear();
		return;
	}

	mouse_left_process();
	mouse_right_process();
	update_hover_and_preview();
}

void UICache::collect(std::vector<IdPoolRef> &dst, const SDL_Rect &area, bool filter) {
	dst.clear();

	std::vector<std::pair<float, size_t>> selected;
	const float ax0 = (float)area.x;
	const float ay0 = (float)area.y;
	const float ax1 = (float)(area.x + area.w);
	const float ay1 = (float)(area.y + area.h);

	// Match entities whose core sprite rect or ground position intersects the drag area.
	for (size_t i = 0; i < entities.size(); ++i) {
		VisualEntity &v = entities[i];
		if (Entity *ent = e->gv.try_get(v.ref); ent && is_stump(ent->type))
			continue;

		float ix = v.w * 0.15f;
		float iy = v.h * 0.15f;
		float vx0 = v.x + ix, vy0 = v.y + iy;
		float vx1 = v.x + v.w - ix, vy1 = v.y + v.h - iy;
		bool hit = (vx1 >= ax0 && vx0 <= ax1 && vy1 >= ay0 && vy0 <= ay1);

		if (!hit) {
			if (Entity *ent = e->gv.try_get(v.ref)) {
				int gx = std::clamp((int)ent->x, 0, (int)e->gv.t.w - 1);
				int gy = std::clamp((int)ent->y, 0, (int)e->gv.t.h - 1);
				uint8_t h = e->gv.t.h_at(gx, gy);
				ImVec2 pos = is_building(ent->type) ? building_pos(ent->type, ent->x, ent->y) : e->mappos(ent->x, ent->y, left, top, h);
				hit = (pos.x >= ax0 && pos.x <= ax1 && pos.y >= ay0 && pos.y <= ay1);
			}
		}

		if (hit)
			selected.emplace_back(v.z, i);
	}

	std::set<IdPoolRef> refs;

	// second pass to remove duplicates
	for (auto it = selected.begin(); it != selected.end();) {
		VisualEntity &v = entities[it->second];

		// ignore if already added
		if (!refs.emplace(v.ref).second) {
			it = selected.erase(it);
			continue;
		}

		++it;
	}

	// sort on Z-order. NOTE: order is flipped compared to drawing
	std::sort(selected.begin(), selected.end(), [](const auto &lhs, const auto &rhs) { return lhs.first > rhs.first; });

	// store entities and filter invalid and dead ones
	for (auto kv : selected) {
		VisualEntity &v = entities[kv.second];

		if (filter) {
			Entity *ent = e->gv.try_get(v.ref);
			if (ent && ent->is_alive())
				dst.emplace_back(v.ref);
		} else {
			dst.emplace_back(v.ref);
		}
	}
}

static bool sprite_mask_hit(const VisualEntity &v, const gfx::ImageRef &r, float off_x, float off_y, int margin) {
	if (off_x < v.x - margin || off_x >= v.x + v.w + margin || off_y < v.y - margin || off_y >= v.y + v.h + margin)
		return false;

	if (r.mask.empty())
		return true;

	int iy = (int)std::floor(off_y - v.y);
	int ix = (int)std::floor(off_x - v.x);
	int y0 = std::max(0, iy - margin);
	int y1 = std::min((int)r.mask.size() - 1, iy + margin);

	for (int y = y0; y <= y1; ++y) {
		auto row = r.mask.at((size_t)y);
		if (row.second <= row.first)
			continue;
		int rx0 = v.xflip ? (v.w - row.second) : row.first;
		int rx1 = v.xflip ? (v.w - row.first) : row.second;
		if (ix >= rx0 - margin && ix < rx1 + margin)
			return true;
	}
	return false;
}

static bool point_in_diamond(float px, float py, const ImVec2 &tl, const ImVec2 &tb, const ImVec2 &tr, const ImVec2 &tt) {
	float cx = (tl.x + tr.x) * 0.5f;
	float cy = (tt.y + tb.y) * 0.5f;
	float hw = std::max(1.0f, std::fabs(tr.x - tl.x) * 0.5f);
	float hh = std::max(1.0f, std::fabs(tb.y - tt.y) * 0.5f);
	return std::fabs(px - cx) / hw + std::fabs(py - cy) / hh <= 1.0f;
}

void UICache::collect(std::vector<IdPoolRef> &dst, float off_x, float off_y, bool filter) {
	dst.clear();

	struct HitCandidate {
		int tier;     // 0 = direct sprite hit, 1 = building footprint hit, 2 = generous proximity fallback
		float z;      // frontmost first for tier 0/1
		float dist2;  // closest first for tier 2
		float depth;  // isometric front-to-back tie-breaker (ent.x + ent.y)
		IdPoolRef ref;
	};

	Assets &a = *e->assets.get();
	std::map<IdPoolRef, HitCandidate> best;

	auto consider = [&](IdPoolRef ref, int tier, float z, float dist2, float depth) {
		auto it = best.find(ref);
		if (it == best.end()) {
			best.emplace(ref, HitCandidate{tier, z, dist2, depth, ref});
			return;
		}
		HitCandidate &cur = it->second;
		bool better = false;
		if (tier != cur.tier)
			better = tier < cur.tier;
		else if (tier < 2)
			better = (z != cur.z) ? (z > cur.z) : (depth > cur.depth);
		else
			better = (dist2 != cur.dist2) ? (dist2 < cur.dist2) : (depth > cur.depth);
		if (better)
			cur = HitCandidate{tier, z, dist2, depth, ref};
	};

	for (size_t i = 0; i < entities.size(); ++i) {
		const VisualEntity &v = entities[i];
		Entity *ent = e->gv.try_get(v.ref);
		if (ent && is_stump(ent->type))
			continue;
		if (filter && (!ent || (!ent->is_alive() && !ent->is_harvestable_carcass())))
			continue;

		const float depth = ent ? (ent->x + ent->y) : v.z;
		const gfx::ImageRef &r = a.at(v.imgref);
		bool is_res = ent && (is_resource(ent->type) || is_fish(ent->type) || is_tree(ent->type) || ent->is_harvestable_carcass());
		bool is_bld = ent && is_building(ent->type);

		int mask_margin = is_res ? 5 : 3;
		if (sprite_mask_hit(v, r, off_x, off_y, mask_margin)) {
			consider(v.ref, 0, v.z, 0.0f, depth);
			continue;
		}

		// Buildings with open courtyards (e.g. Town Center, Farms) should also be clickable anywhere on their footprint.
		if (is_bld) {
			int ix = (int)ent->x, iy = (int)ent->y;
			uint8_t h = e->gv.t.h_at((unsigned)std::clamp(ix, 0, (int)e->gv.t.w - 1), (unsigned)std::clamp(iy, 0, (int)e->gv.t.h - 1));
			int span = std::max(1, (int)entity_info.at((unsigned)ent->type).size);
			int bx = ix - span / 2, by = iy - span / 2;
			ImVec2 tl(e->mappos(bx, by, left, top, h));
			ImVec2 tb(e->mappos(bx + span, by, left, top, h));
			ImVec2 tr(e->mappos(bx + span, by + span, left, top, h));
			ImVec2 tt(e->mappos(bx, by + span, left, top, h));
			if (point_in_diamond(off_x, off_y, tl, tb, tr, tt)) {
				consider(v.ref, 1, v.z, 0.0f, depth);
				continue;
			}
		}

		// Generous proximity fallback so slightly off-pixel clicks near thin units/resources still work effortlessly.
		float pad = is_bld ? 8.0f : 12.0f;
		if (off_x >= v.x - pad && off_x < v.x + v.w + pad && off_y >= v.y - pad && off_y < v.y + v.h + pad) {
			float cx = v.x + v.w * 0.5f;
			float cy = v.y + v.h * 0.5f;
			float dx = off_x - cx, dy = off_y - cy;
			consider(v.ref, 2, v.z, dx * dx + dy * dy, depth);
		}
	}

	std::vector<HitCandidate> hits;
	hits.reserve(best.size());
	for (auto &kv : best)
		hits.push_back(kv.second);

	std::sort(hits.begin(), hits.end(), [](const HitCandidate &lhs, const HitCandidate &rhs) {
		if (lhs.tier != rhs.tier)
			return lhs.tier < rhs.tier;
		if (lhs.tier < 2) {
			if (lhs.z != rhs.z)
				return lhs.z > rhs.z;
			if (lhs.depth != rhs.depth)
				return lhs.depth > rhs.depth;
			return lhs.ref < rhs.ref;
		}
		if (lhs.dist2 != rhs.dist2)
			return lhs.dist2 < rhs.dist2;
		if (lhs.depth != rhs.depth)
			return lhs.depth > rhs.depth;
		return lhs.ref < rhs.ref;
	});

	for (const HitCandidate &h : hits)
		dst.emplace_back(h.ref);
}

const gfx::ImageRef &UICache::imgtile(uint16_t id) {
	TileType type = Terrain::tile_type(id);
	unsigned subimage = Terrain::tile_img(id);
	if (Terrain::tile_hasoverlay(id) && (subimage & 0x1e00u)) {
		type = Terrain::tile_base(id);
		subimage &= ~0x1e00u;
	}

	Assets &a = *e->assets.get();
	unsigned tidx = (unsigned)type;
	if (tidx >= t_imgs.size() || t_imgs[tidx].imgs.empty())
		tidx = 0;
	const auto &imgs = t_imgs[tidx].imgs;
	if (subimage >= imgs.size())
		subimage = 0;
	return a.at(imgs[subimage]);
}

namespace {

struct SilhouetteShader {
	GLuint prog = 0;
	GLint u_proj = -1;
	GLint u_tex = -1;
	bool init_tried = false;

	bool ensure() {
		if (prog)
			return true;
		if (init_tried)
			return false;
		init_tried = true;

		static const char *vs_src =
			"#version 330 core\n"
			"layout (location = 0) in vec2 Position;\n"
			"layout (location = 1) in vec2 UV;\n"
			"layout (location = 2) in vec4 Color;\n"
			"uniform mat4 ProjMtx;\n"
			"out vec2 Frag_UV;\n"
			"out vec4 Frag_Color;\n"
			"void main() {\n"
			"    Frag_UV = UV;\n"
			"    Frag_Color = Color;\n"
			"    gl_Position = ProjMtx * vec4(Position.xy, 0.0, 1.0);\n"
			"}\n";

		static const char *fs_src =
			"#version 330 core\n"
			"in vec2 Frag_UV;\n"
			"in vec4 Frag_Color;\n"
			"uniform sampler2D Texture;\n"
			"out vec4 Out_Color;\n"
			"void main() {\n"
			"    float a = smoothstep(0.45, 0.75, texture(Texture, Frag_UV.st).a);\n"
			"    Out_Color = vec4(Frag_Color.rgb, a * Frag_Color.a);\n"
			"}\n";

		GLuint vs = glCreateShader(GL_VERTEX_SHADER);
		glShaderSource(vs, 1, &vs_src, nullptr);
		glCompileShader(vs);
		GLint ok = 0;
		glGetShaderiv(vs, GL_COMPILE_STATUS, &ok);
		if (!ok) {
			glDeleteShader(vs);
			return false;
		}

		GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
		glShaderSource(fs, 1, &fs_src, nullptr);
		glCompileShader(fs);
		glGetShaderiv(fs, GL_COMPILE_STATUS, &ok);
		if (!ok) {
			glDeleteShader(vs);
			glDeleteShader(fs);
			return false;
		}

		prog = glCreateProgram();
		glAttachShader(prog, vs);
		glAttachShader(prog, fs);
		glLinkProgram(prog);
		glDeleteShader(vs);
		glDeleteShader(fs);

		glGetProgramiv(prog, GL_LINK_STATUS, &ok);
		if (!ok) {
			glDeleteProgram(prog);
			prog = 0;
			return false;
		}

		u_proj = glGetUniformLocation(prog, "ProjMtx");
		u_tex = glGetUniformLocation(prog, "Texture");
		return true;
	}
};

SilhouetteShader g_sil_shader;

void silhouette_draw_cb(const ImDrawList*, const ImDrawCmd *cmd) {
	if (!g_sil_shader.ensure())
		return;
	ImDrawData *dd = ImGui::GetDrawData();
	if (!dd)
		return;

	float L = dd->DisplayPos.x;
	float R = dd->DisplayPos.x + dd->DisplaySize.x;
	float T = dd->DisplayPos.y;
	float B = dd->DisplayPos.y + dd->DisplaySize.y;
	const float ortho[4][4] = {
		{ 2.0f / (R - L),     0.0f,               0.0f, 0.0f },
		{ 0.0f,               2.0f / (T - B),     0.0f, 0.0f },
		{ 0.0f,               0.0f,              -1.0f, 0.0f },
		{ (R + L) / (L - R),  (T + B) / (B - T),  0.0f, 1.0f },
	};

	glUseProgram(g_sil_shader.prog);
	glUniform1i(g_sil_shader.u_tex, 0);
	glUniformMatrix4fv(g_sil_shader.u_proj, 1, GL_FALSE, &ortho[0][0]);

	glEnableVertexAttribArray(0);
	glEnableVertexAttribArray(1);
	glEnableVertexAttribArray(2);
	glVertexAttribPointer(0, 2, GL_FLOAT,         GL_FALSE, sizeof(ImDrawVert), (const GLvoid*)offsetof(ImDrawVert, pos));
	glVertexAttribPointer(1, 2, GL_FLOAT,         GL_FALSE, sizeof(ImDrawVert), (const GLvoid*)offsetof(ImDrawVert, uv));
	glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE,  sizeof(ImDrawVert), (const GLvoid*)offsetof(ImDrawVert, col));

	bool additive = (cmd->UserCallbackData != nullptr);
	if (additive) {
		glBlendEquation(GL_FUNC_ADD);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE);
	} else {
		glBlendEquation(GL_FUNC_ADD);
		glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	}
}

} // namespace

void UICache::show_selections() {
	ZoneScoped;

	ImDrawList *lst = ImGui::GetBackgroundDrawList();

	// Compute visual top-center bounds for selected entities so HP bars sit cleanly above sprites,
	// and draw a subtle x-ray silhouette for selected units occluded behind trees or buildings.
	std::map<IdPoolRef, ImVec2> top_anchor;
	std::map<IdPoolRef, float> sprite_w;
	if (!selected.empty()) {
		std::set<IdPoolRef> sel_set(selected.begin(), selected.end());
		static const float kGhostDirs[4][2] = {
			{ 1.25f, 0.0f }, { -1.25f, 0.0f }, { 0.0f, 1.25f }, { 0.0f, -1.25f }
		};

		for (size_t i = 0; i < entities.size(); ++i) {
			const VisualEntity &v = entities[i];
			if (!sel_set.count(v.ref))
				continue;

			float cx = v.x + v.w * 0.5f;
			float top_y = v.y;
			auto it = top_anchor.find(v.ref);
			if (it == top_anchor.end()) {
				top_anchor[v.ref] = ImVec2(cx, top_y);
				sprite_w[v.ref] = (float)v.w;
			} else {
				it->second.y = std::min(it->second.y, top_y);
				sprite_w[v.ref] = std::max(sprite_w[v.ref], (float)v.w);
			}

			// If a selected mobile unit is behind a tree or building, draw a subtle x-ray silhouette through it.
			Entity *ent = e->gv.try_get(v.ref);
			if (ent && ent->is_alive() && !is_building(ent->type) && !is_resource(ent->type)) {
				bool occluded = false;
				for (size_t j = i + 1; j < entities.size(); ++j) {
					const VisualEntity &o = entities[j];
					if (o.ref == v.ref)
						continue;
					if (o.x < v.x + v.w && o.x + o.w > v.x && o.y < v.y + v.h && o.y + o.h > v.y) {
						Entity *oent = e->gv.try_get(o.ref);
						if (oent && (is_tree(oent->type) || is_building(oent->type))) {
							occluded = true;
							break;
						}
					}
				}
				if (occluded) {
					lst->AddCallback(silhouette_draw_cb, nullptr);
					for (int d = 0; d < 4; ++d) {
						lst->AddImage(e->tex1,
							ImVec2(v.x + kGhostDirs[d][0], v.y + kGhostDirs[d][1]),
							ImVec2(v.x + v.w + kGhostDirs[d][0], v.y + v.h + kGhostDirs[d][1]),
							ImVec2(v.s0, v.t0), ImVec2(v.s1, v.t1), IM_COL32(255, 244, 165, 95));
					}
					lst->AddImage(e->tex1, ImVec2(v.x, v.y), ImVec2(v.x + v.w, v.y + v.h),
						ImVec2(v.s0, v.t0), ImVec2(v.s1, v.t1), IM_COL32(255, 248, 195, 55));
					lst->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
				}
			}
		}
	}

	// Draw compact, crisp health bars above selected living units & buildings.
	for (IdPoolRef ref : selected) {
		Entity *ent = e->gv.try_get(ref);
		if (!ent || !ent->is_alive() || is_resource(ent->type) || ent->stats.maxhp == 0)
			continue;

		auto it = top_anchor.find(ref);
		if (it == top_anchor.end())
			continue;

		float ratio = std::clamp((float)ent->stats.hp / (float)ent->stats.maxhp, 0.0f, 1.0f);
		float bw = is_building(ent->type)
			? std::clamp(sprite_w[ref] * 0.40f, 34.0f, 56.0f)
			: std::clamp(sprite_w[ref] * 0.85f, 22.0f, 34.0f);
		float bh = 4.0f;
		float bx = std::floor(it->second.x - bw * 0.5f);
		float by = std::floor(it->second.y - bh - 5.0f);

		ImU32 fill = ratio > 0.55f ? IM_COL32(72, 224, 88, 245)
			: (ratio > 0.25f ? IM_COL32(242, 198, 52, 245) : IM_COL32(236, 68, 56, 245));

		lst->AddRectFilled(ImVec2(bx - 1.0f, by - 1.0f), ImVec2(bx + bw + 1.0f, by + bh + 1.0f), IM_COL32(12, 12, 12, 210));
		lst->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + bh), IM_COL32(48, 22, 20, 220));
		if (ratio > 0.0f)
			lst->AddRectFilled(ImVec2(bx, by), ImVec2(bx + std::max(1.0f, bw * ratio), by + bh), fill);
	}

	if (multi_select) {
		ImGuiIO &io = ImGui::GetIO();
		ImVec2 p0(std::min(start_x, io.MousePos.x), std::min(start_y, io.MousePos.y));
		ImVec2 p1(std::max(start_x, io.MousePos.x), std::max(start_y, io.MousePos.y));
		lst->AddRectFilled(p0, p1, IM_COL32(220, 248, 190, 28));
		lst->AddRect(p0, p1, IM_COL32(246, 250, 215, 220), 0.0f, 0, 1.5f);
	}
}

void UICache::show_entities() {
	ZoneScoped;
	entities.clear();
	entities_deceased.clear();

	load_entities();

	game_mouse_process();

	std::sort(entities_deceased.begin(), entities_deceased.end(), [](const VisualEntity &lhs, const VisualEntity &rhs){ return lhs.z < rhs.z; });
	std::sort(entities.begin(), entities.end(), [](const VisualEntity &lhs, const VisualEntity &rhs){ return lhs.z < rhs.z; });

	ImDrawList *lst = ImGui::GetBackgroundDrawList();

	// push deceased entities first to make sure they are always below any other entities
	for (VisualEntity &v : entities_deceased) {
		lst->AddImage(e->tex1, ImVec2(v.x, v.y), ImVec2(v.x + v.w, v.y + v.h), ImVec2(v.s0, v.t0), ImVec2(v.s1, v.t1));
	}

	std::set<IdPoolRef> sel_set(selected.begin(), selected.end());
	std::set<IdPoolRef> prev_set(drag_preview.begin(), drag_preview.end());
	const unsigned me = player_index();

	struct HighlightSpec {
		ImU32 inner_col = 0;
		ImU32 outer_col = 0;
		ImU32 lift_col = 0;
		float inner_r = 0.0f;
		float outer_r = 0.0f;
	};

	auto highlight_style = [&](IdPoolRef ref, HighlightSpec &out) -> bool {
		bool is_sel = sel_set.count(ref) != 0;
		bool is_prev = !is_sel && prev_set.count(ref) != 0;
		bool is_hov = !is_sel && !is_prev && (ref == hovered);
		if (!is_sel && !is_prev && !is_hov)
			return false;

		Entity *ent = e->gv.try_get(ref);
		bool is_res = ent && (is_resource(ent->type) || is_fish(ent->type) || is_tree(ent->type) || ent->is_harvestable_carcass());
		bool is_bld = ent && is_building(ent->type);
		bool is_enemy = ent && !is_res && ent->playerid != me && (ent->playerid != Player::gaia || is_predator(ent->type));

		int r = 255, g = 244, b = 176; // warm white-gold for friendly
		if (is_prev) {
			r = 200; g = 255; b = 165; // crisp mint-gold for drag preview
		} else if (is_enemy) {
			r = 255; g = 104; b = 82;  // coral-red for enemy/predator
		} else if (is_res) {
			r = 255; g = 216; b = 96;  // warm amber for resources/trees/berries
		}

		if (is_sel) {
			// Feathered two-ring silhouette aura: refined & crisp on units, slightly softer on detailed buildings.
			out.inner_col = IM_COL32(r, g, b, is_bld ? 175 : 225);
			out.outer_col = IM_COL32(r, g, b, is_bld ? 55 : 75);
			out.lift_col  = IM_COL32(r, g, b, is_bld ? 26 : 36);
			out.inner_r   = is_bld ? 1.25f : 1.35f;
			out.outer_r   = is_bld ? 2.4f  : 2.5f;
		} else if (is_prev) {
			out.inner_col = IM_COL32(r, g, b, 195);
			out.outer_col = IM_COL32(r, g, b, 55);
			out.lift_col  = IM_COL32(r, g, b, 24);
			out.inner_r   = 1.25f;
			out.outer_r   = 2.1f;
		} else {
			out.inner_col = IM_COL32(r, g, b, is_bld ? 95 : 125);
			out.outer_col = 0;
			out.lift_col  = IM_COL32(r, g, b, 18);
			out.inner_r   = 1.15f;
			out.outer_r   = 0.0f;
		}
		return true;
	};

	static const float kDirs[8][2] = {
		{ 1.0f,  0.0f }, { -1.0f,  0.0f }, { 0.0f,  1.0f }, {  0.0f, -1.0f },
		{ 0.707f, 0.707f }, { -0.707f, 0.707f }, { 0.707f, -0.707f }, { -0.707f, -0.707f },
	};

	for (VisualEntity &v : entities) {
		HighlightSpec hs;
		if (highlight_style(v.ref, hs)) {
			// 1. Feathered silhouette aura around the entity's actual shape
			lst->AddCallback(silhouette_draw_cb, nullptr);
			if (hs.outer_col && hs.outer_r > 0.0f) {
				for (int d = 0; d < 8; ++d) {
					float ox = kDirs[d][0] * hs.outer_r;
					float oy = kDirs[d][1] * hs.outer_r;
					lst->AddImage(e->tex1, ImVec2(v.x + ox, v.y + oy), ImVec2(v.x + v.w + ox, v.y + v.h + oy),
						ImVec2(v.s0, v.t0), ImVec2(v.s1, v.t1), hs.outer_col);
				}
			}
			for (int d = 0; d < 8; ++d) {
				float ox = kDirs[d][0] * hs.inner_r;
				float oy = kDirs[d][1] * hs.inner_r;
				lst->AddImage(e->tex1, ImVec2(v.x + ox, v.y + oy), ImVec2(v.x + v.w + ox, v.y + v.h + oy),
					ImVec2(v.s0, v.t0), ImVec2(v.s1, v.t1), hs.inner_col);
			}
			lst->AddCallback(ImDrawCallback_ResetRenderState, nullptr);

			// 2. Normal sprite
			lst->AddImage(e->tex1, ImVec2(v.x, v.y), ImVec2(v.x + v.w, v.y + v.h), ImVec2(v.s0, v.t0), ImVec2(v.s1, v.t1));

			// 3. Subtle warm additive lift so the highlighted entity pops off the terrain
			lst->AddCallback(silhouette_draw_cb, (void*)1);
			lst->AddImage(e->tex1, ImVec2(v.x, v.y), ImVec2(v.x + v.w, v.y + v.h),
				ImVec2(v.s0, v.t0), ImVec2(v.s1, v.t1), hs.lift_col);
			lst->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
		} else {
			lst->AddImage(e->tex1, ImVec2(v.x, v.y), ImVec2(v.x + v.w, v.y + v.h), ImVec2(v.s0, v.t0), ImVec2(v.s1, v.t1));
		}
	}
}

#define MAPSIZE_STEP 4

#pragma clang diagnostic ignored "-Wparentheses"

void Engine::show_gameover() {
	ZoneScoped;
	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowSize(vp->WorkSize);
	ImGui::SetNextWindowPos(vp->WorkPos);

	Frame f;

	if (!f.begin("start", ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBackground))
		return;

	if (!show_achievements(f))
		next_menu_state = MenuState::start;
}

void Engine::open_help() {
	ZoneScoped;
	sdl->window.set_fullscreen(false);
	open_url("https://github.com/FolkertVanVerseveld/aoe");
}

#define ARRAY_SIZE(a) (sizeof(a) / sizeof(a[0])) // NOTE a is compile constant and evaluated twice

MenuButton mainMenuButtons[] = {
	{284, "Single Player"},
	{364, "Multiplayer"},
	{444, "Help"},
	{524, "Scenario Builder"},
	{604, "Exit"},
};

MenuButton singleplayerMenuButtons[] = {
	{188, "Random Map"},
	{268, "Campaign"},
	{348, "Death Match"},
	{428, "Scenario"},
	{508, "Saved Game"},
	{588, "Cancel"},
};

MenuButton scenarioMenuButtons[] = {
	{272, "Create Scenario"},
	{352, "Edit Scenario"},
	{432, "Campaign Editor"},
	{512, "Cancel"},
};

const MenuButtonLayoutRelative splSettings{ 682, 96, 316, 48 };
const MenuButtonLayoutRelative splStart{ 112, 704, 380, 48 };
const MenuButtonLayoutRelative splCancel{ 528, 704, 380, 48 };

const MenuButtonLayoutRelative splTeams[] = {
	{608, 136 + 0 * 38, 48, 32},
	{608, 136 + 1 * 38, 48, 32},
	{608, 136 + 2 * 38, 48, 32},
	{608, 136 + 3 * 38, 48, 32},
	{608, 136 + 4 * 38, 48, 32},
	{608, 136 + 5 * 38, 48, 32},
	{608, 136 + 6 * 38, 48, 32},
	{608, 136 + 7 * 38, 48, 32},
};

const MenuButtonLayoutRelative splPlayers[] = {
	{133, 515, 32, 40},
	{133 + 32 + 6, 515, 32, 40},
	{133 + 2 * (32 + 6), 515, 200, 40},
};

MenuButton singleplayerHostButtons[] = {
	{MenuButtonLayoutType::relative, splSettings, "Settings"},
	{MenuButtonLayoutType::relative, splStart, "Start Game"},
	{MenuButtonLayoutType::relative, splCancel, "Cancel"},
};

const MenuButtonLayoutRelative splCivs[] = {
	{346, 136 + 0 * 38, 200, 32},
	{346, 136 + 1 * 38, 200, 32},
	{346, 136 + 2 * 38, 200, 32},
	{346, 136 + 3 * 38, 200, 32},
	{346, 136 + 4 * 38, 200, 32},
	{346, 136 + 5 * 38, 200, 32},
	{346, 136 + 6 * 38, 200, 32},
	{346, 136 + 7 * 38, 200, 32},
};

MenuButton singleplayerHostTeamButtons[max_legacy_players - 1] = {
	{MenuButtonLayoutType::relative, splTeams[0], "-"},
	{MenuButtonLayoutType::relative, splTeams[1], "-"},
	{MenuButtonLayoutType::relative, splTeams[2], "-"},
	{MenuButtonLayoutType::relative, splTeams[3], "-"},
	{MenuButtonLayoutType::relative, splTeams[4], "-"},
	{MenuButtonLayoutType::relative, splTeams[5], "-"},
	{MenuButtonLayoutType::relative, splTeams[6], "-"},
	{MenuButtonLayoutType::relative, splTeams[7], "-"},
};

MenuButton singleplayerHostCivButtons[max_legacy_players - 1] = {
	{MenuButtonLayoutType::relative, splCivs[0], "Egyptian"},
	{MenuButtonLayoutType::relative, splCivs[1], "Greek"},
	{MenuButtonLayoutType::relative, splCivs[2], "Babylonian"},
	{MenuButtonLayoutType::relative, splCivs[3], "Assyrian"},
	{MenuButtonLayoutType::relative, splCivs[4], "Minoan"},
	{MenuButtonLayoutType::relative, splCivs[5], "Hittite"},
	{MenuButtonLayoutType::relative, splCivs[6], "Phoenician"},
	{MenuButtonLayoutType::relative, splCivs[7], "Sumerian"},
};

MenuButton singleplayerHostPlayerButtons[3] = {
	{MenuButtonLayoutType::relative, splPlayers[0], "-"},
	{MenuButtonLayoutType::relative, splPlayers[1], "+"},
	{MenuButtonLayoutType::relative, splPlayers[2], "Randomize"},
};

MenuLabel singleplayerHostLabels[] = {
	{{46, 94, 180, 48}, "Name", TextHalign::left},
	{{346, 94, 180, 48}, "Civilization", TextHalign::left},
	{{632 - 80 / 2, 94, 80, 48}, "Team", TextHalign::center},
	{{46, 474, 180, 48}, "Number of Players", TextHalign::left},
	{{46, 515, 180, 48}, "4", TextHalign::left, fnt.arial},
	{{46, 136 + 0 * 38, 220, 32}, "You", TextHalign::left},
	{{46, 136 + 0 * 38, 1, 1}, "", TextHalign::left},
	{{46, 136 + 1 * 38, 220, 32}, "Computer", TextHalign::left},
	{{46, 136 + 1 * 38, 1, 1}, "", TextHalign::left},
	{{46, 136 + 2 * 38, 220, 32}, "Computer", TextHalign::left},
	{{46, 136 + 2 * 38, 1, 1}, "", TextHalign::left},
	{{46, 136 + 3 * 38, 220, 32}, "Computer", TextHalign::left},
	{{46, 136 + 3 * 38, 1, 1}, "", TextHalign::left},
	{{46, 136 + 4 * 38, 220, 32}, "", TextHalign::left},
	{{46, 136 + 4 * 38, 1, 1}, "", TextHalign::left},
	{{46, 136 + 5 * 38, 220, 32}, "", TextHalign::left},
	{{46, 136 + 5 * 38, 1, 1}, "", TextHalign::left},
	{{46, 136 + 6 * 38, 220, 32}, "", TextHalign::left},
	{{46, 136 + 6 * 38, 1, 1}, "", TextHalign::left},
	{{46, 136 + 7 * 38, 220, 32}, "", TextHalign::left},
	{{46, 136 + 7 * 38, 1, 1}, "", TextHalign::left},
	{{682, 160, 300, 32}, "Map Size: 48", TextHalign::left},
	{{682, 196, 300, 32}, "Age: Default", TextHalign::left},
	{{682, 232, 300, 32}, "Resources: Default", TextHalign::left},
	{{682, 268, 300, 32}, "Difficulty: Easy", TextHalign::left},
	{{682, 304, 300, 32}, "", TextHalign::left},
	{{682, 340, 300, 32}, "", TextHalign::left},
	{{682, 376, 300, 32}, "", TextHalign::left},
	{{682, 412, 300, 32}, "", TextHalign::left},
};

OrthogonalGroup ogMain(mainMenuButtons, ARRAY_SIZE(mainMenuButtons), StartMenuButtonActivate);
OrthogonalGroup ogSingleplayer(singleplayerMenuButtons, ARRAY_SIZE(singleplayerMenuButtons), SingleplayerMenuButtonActivate);
OrthogonalGroup ogScenario(scenarioMenuButtons, ARRAY_SIZE(scenarioMenuButtons), EditorMenuButtonActivate);

OrthogonalGroup opSinglePlayerHost[] = {
	{singleplayerHostButtons, ARRAY_SIZE(singleplayerHostButtons), SingleplayerHostButtonActivate},
	{singleplayerHostTeamButtons, ARRAY_SIZE(singleplayerHostTeamButtons), SingleplayerHostTeamButtonActivate, (unsigned)-1},
	{singleplayerHostCivButtons, ARRAY_SIZE(singleplayerHostCivButtons), SingleplayerHostCivButtonActivate, (unsigned)-1},
	{singleplayerHostPlayerButtons, ARRAY_SIZE(singleplayerHostPlayerButtons), SingleplayerHostPlayerButtonActivate, (unsigned)-1, SingleplayerHostPlayerButtonCustom},
};

MenuButton singleplayerSettingsButtons[] = {
	{188, "Map Size"},
	{268, "Starting Age"},
	{348, "Resources"},
	{428, "Difficulty"},
	{508, "Reveal Map"},
	{588, "OK"},
	{668, "Cancel"},
};

OrthogonalGroup ogSingleplayerSettings(singleplayerSettingsButtons, ARRAY_SIZE(singleplayerSettingsButtons), SingleplayerSettingsButtonActivate);

FullscreenMenu mainMenu(MenuState::start, ogMain, "start", NULL);
FullscreenMenu singleplayerMenu(MenuState::singleplayer_menu, ogSingleplayer, "singleplayer menu", "Single Player");
FullscreenMenu scenarioMenu(MenuState::editor_menu, ogScenario, "editor menu", "Scenario Editor");

FullscreenMenu singleplayerHostMenu(MenuState::singleplayer_host, opSinglePlayerHost, ARRAY_SIZE(opSinglePlayerHost), "singleplayer host", "Single Player Game", singleplayerHostLabels, ARRAY_SIZE(singleplayerHostLabels));
FullscreenMenu singleplayerSettingsMenu(MenuState::singleplayer_settings, ogSingleplayerSettings, "singleplayer settings", "Game Settings");

void DrawFullscreenMenu(FullscreenMenu &mm, Audio &sfx, Assets &ass)
{
	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(vp->WorkPos);
	ImGui::SetNextWindowSize(vp->WorkSize);
	float old_x = ImGui::GetCursorPosX();
	MenuState state = mm.menuState;

	Frame f;

	if (!f.begin(mm.frameTitle, ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBackground))
		return; // should never happen, but just in case

	// optional: title
	if (mm.title) {
		FontGuard fg(fnt.copper2);

		ImGui::SetCursorPosY(38.0f / href * vp->WorkSize.y);
		f.str2(mm.title, TextHalign::center);
	}

	{
		FontGuard fg(fnt.copper);
		mm.reshape(vp);

		const MenuInfo &mi = GetMenuInfo(state);
		BackgroundColors col = ass.bkg_cols.at(mi.border_col);

		mm.drawButtons(f, col, ass, sfx);
	}

	// footer check
	if (state == MenuState::start) {
		ImGui::SetCursorPos(ImVec2(old_x, (710.0f - 40.0f) / href * vp->WorkSize.y));
		if (ass.native_pack)
			f.str2("Dawn of Antiquity - Free & Open-Source Ancient RTS", TextHalign::center);
		else
			f.str2("Trademark reserved by Microsoft. Remake by Folkert van Verseveld.", TextHalign::center);
	}
}

static const std::vector<std::string> music_ids{ "menu", "success", "fail", "game" };

void Engine::show_init() {
	ZoneScoped;
	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(vp->WorkPos);

	Frame f;

	if (!f.begin("init", ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoCollapse))
		return;

	ImGui::SetWindowSize(vp->WorkSize);
	ImGui::GetIO().FontGlobalScale = 1.35f;

	f.str("Dawn of Antiquity - Game Setup");

	ImGui::TextWrapped("%s", "In this menu, you can change general settings how the game behaves and where the game assets will be loaded from.");
	ImGui::TextWrapped("%s", "This game is free software. If you have paid for this free software remake, you have been fooled!");


	if (!fnt.loaded()) {
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
		ImGui::TextWrapped("%s", "Cannot continue setup. Game fonts are not installed. Reinstall the game from CD-ROM and restart the setup. If you don't have a CD-ROM drive, copy the game directory and game fonts from a machine where the original game has been installed. If you don't own the game, you can buy it on Amazon or your favorite online retailer. The steam edition is not supported!");
		ImGui::PopStyleColor();

		ui::HSVcol col(0);

		if (f.btn("Quit"))
			throw 0;

		return;
	}

	if (assets_good) {
		if (f.btn("Start")) {
			next_menu_state = MenuState::start;
			cfg.game_dir = game_dir;
			cfg.save("config.ini");
		}
	} else {
		f.xbtn("Start", "Game directory must be set before the game can be run.");
	}

	f.sl();

	if (f.btn("Quit"))
		throw 0;

	f.sl();

	if (f.btn("Set game directory"))
		fd2.Open();

	fd2.Display();

	if (fd2.HasSelected()) {
		std::string path(fd2.GetSelected().string());
		verify_game_data(path);
		fd2.ClearSelected();
	}

	f.combo("music id", music_id, music_ids);

	if (f.btn("Open music"))
		fd.Open();

	fd.Display();

	if (fd.HasSelected()) {
		std::string path(fd.GetSelected().string());

		MusicId id = (MusicId)music_id;
		sfx.jukebox[id] = path;
		sfx.play_music(id);

		fd.ClearSelected();
	}

	f.sl();

	if (f.btn("Play"))
		sfx.play_music((MusicId)music_id);

	f.sl();

	if (f.btn("Stop"))
		sfx.stop_music();

	show_general_settings();

	ImGui::TextWrapped("%s", "Dawn of Antiquity - Free & Open-Source Ancient RTS. Engine originally forked from Folkert van Verseveld.");
}

void Engine::multiplayer_set_localhost() {
	strncpy0(connection_host, "127.0.0.1", sizeof(connection_host));
}

#define SetRelY(ry) ImGui::SetCursorPosY((ry) / href * vp->WorkSize.y)

void Engine::show_singleplayer_host() {
	using namespace ImGui;
	ZoneScoped;

	ImGuiViewport *vp = GetMainViewport();
	SetNextWindowPos(vp->WorkPos);

	Frame f;

	if (!f.begin("singleplayer host", ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBackground))
		return;

	SetWindowSize(vp->WorkSize);

	{
		FontGuard fg(fnt.copper2);

		SetRelY(14.0f);
		f.str2("Single Player Game", TextHalign::center);
	}

	{
		Child lf;
		if (lf.begin("LeftFrame", ImVec2(GetContentRegionAvail().x * 0.7f, GetWindowHeight() * (frame_height - 0.05f)))) {
			Child pf;
			if (pf.begin("PlayerFrame", ImVec2(GetContentRegionAvail().x, GetWindowHeight() * player_height), false, ImGuiWindowFlags_HorizontalScrollbar))
				show_player_game_table(f);
		}
		SetRelY(515);
		f.scalar("Player count", sp_player_ui_count, 1, 1, max_legacy_players - 1);

		if (btn(f, "Randomize", sfx)) {
			sp_player_count = sp_player_ui_count + 1;
			sp_game_settings_randomize();
		}

		f.sl();
		chkbox(f, "teams as well", sp_randomize_teams, sfx);
	}

	f.sl();

	{
		Child c;
		if (c.begin("SettingsFrame", ImVec2(GetContentRegionAvail().x * 0.3f, GetWindowHeight() * (frame_height - 0.05f)), false, ImGuiWindowFlags_HorizontalScrollbar))
			show_scenario_settings(f, sp_scn);
	}

	if (btn(f, "Start Game", sfx)) {
		sp_player_count = sp_player_ui_count + 1;
		start_singleplayer_game();
	}

	f.sl();

	if (btn(f, StrId::btn_cancel, sfx))
		next_menu_state = MenuState::singleplayer_menu;
}

void FillRect(float x0, float y0, float x1, float y1, SDL_Color col)
{
	bkg->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(col.r, col.g, col.b, col.a), 0);
}

void DrawLine(float x0, float y0, float x1, float y1, SDL_Color col)
{
	bkg->AddLine(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(col.r, col.g, col.b, SDL_ALPHA_OPAQUE), 1);
}

void DrawBorderInv(float x0, float y0, float x1, float y1, const BackgroundColors &bkgcol)
{
	BackgroundColors bkgcol2;
	bkgcol2.border[0] = bkgcol.border[3];
	bkgcol2.border[1] = bkgcol.border[4];
	bkgcol2.border[2] = bkgcol.border[5];
	bkgcol2.border[3] = bkgcol.border[0];
	bkgcol2.border[4] = bkgcol.border[1];
	bkgcol2.border[5] = bkgcol.border[2];

	DrawBorder(x0, y0, x1, y1, bkgcol2);
}

void DrawBorder(float x0, float y0, float x1, float y1, const BackgroundColors &bkgcol)
{
	DrawLine(x0, y0, x1, y0, bkgcol.border[0]);
	DrawLine(x1 - 1, y0, x1 - 1, y1 - 1, bkgcol.border[0]);

	DrawLine(x0 + 1, y0 + 1, x1 - 1, y0 + 1, bkgcol.border[1]);
	DrawLine(x1 - 2, y0 + 1, x1 - 2, y1 - 2, bkgcol.border[1]);

	DrawLine(x0 + 2, y0 + 2, x1 - 2, y0 + 2, bkgcol.border[2]);
	DrawLine(x1 - 3, y0 + 2, x1 - 3, y1 - 3, bkgcol.border[2]);

	DrawLine(x0, y0, x0, y1, bkgcol.border[5]);
	DrawLine(x0, y1 - 1, x1, y1 - 1, bkgcol.border[5]);

	DrawLine(x0 + 1, y0 + 1, x0 + 1, y1 - 1, bkgcol.border[4]);
	DrawLine(x0 + 1, y1 - 2, x1 - 1, y1 - 2, bkgcol.border[4]);

	DrawLine(x0 + 2, y0 + 2, x0 + 2, y1 - 2, bkgcol.border[3]);
	DrawLine(x0 + 2, y1 - 3, x1 - 2, y1 - 3, bkgcol.border[3]);
}

void DrawTextWrapped(const std::string &s)
{
	if (!s.empty())
		ImGui::TextWrapped("%s", s.c_str());
}

void Engine::draw_background_border() {
	ZoneScoped;
	assert(assets.get());
	Assets &a = *assets.get();

	BackgroundColors col = a.bkg_cols.at(GetMenuInfo(menu_state).border_col);
	ImGuiIO &io = ImGui::GetIO();
	GLfloat right = io.DisplaySize.x, bottom = io.DisplaySize.y;

	DrawBorder(0, 0, right, bottom, col);
}

}

/**
 * ImGui helper functions that will eventually be replaced once ImGui has become redundant or for debug use only
 */

#include <imgui_internal.h>

namespace aoe {
namespace ui {

void DrawText(const SDL_Rect &bnds, const char *str, ImU32 col, TextHalign halign, bool vmiddle)
{
	// no-op when fully transparent
	if (!(col & IM_COL32_A_MASK))
		return;

	ImVec2 pos(bnds.x, bnds.y);

	// skip CalcTextSize in simple case
	if (halign == TextHalign::left && !vmiddle) {
		bkg->AddText(NULL, 0.0f, pos, col, str);
		return;
	}

	ImVec2 text_size = ImGui::CalcTextSize(str);

	if (halign == TextHalign::right)
		pos.x = bnds.x + bnds.w - text_size.x;
	else if (halign == TextHalign::center)
		pos.x = bnds.x + 0.5f * bnds.w - 0.5f * text_size.x;

	if (vmiddle)
		pos.y = bnds.y + 0.5f * bnds.h - 0.5f * text_size.y;

	bkg->AddText(NULL, 0.0f, pos, col, str);
}

void DrawTextShadow(const SDL_Rect &bnds, const char *str, ImU32 col, TextHalign halign, bool vmiddle, int margin, ImU32 bgcol)
{
	SDL_Rect sh_bnds{ bnds.x - margin, bnds.y + margin, bnds.w, bnds.h };
	DrawText(sh_bnds, str, bgcol, halign, vmiddle);
	DrawText(bnds, str, col, halign, vmiddle);
}

}
}
