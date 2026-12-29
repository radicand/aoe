#include "../../engine.hpp"

namespace aoe {

EngineView::EngineView() : lk(m_eng) {
	if (!eng) {
		lk.unlock();
		throw std::runtime_error("engine not running");
	}
}

void EngineView::trigger_async_flags(EngineAsyncTask t) {
	eng->trigger_async_flags(t);
}

void EngineView::goto_menu(MenuState ms) {
	next_menu_state = ms;
}

void EngineView::play_sfx(SfxId id, int loops) {
	eng->sfx.play_sfx(id, loops);
}

void EngineView::play_world_sfx(SfxId id, float wx, float wy, unsigned owner_pid) {
	if (!eng)
		return;
	if (owner_pid != eng->cv.playerindex && eng->ui.tile_fog_threadsafe((int)wx, (int)wy) < 2)
		return;
	float tw = (float)std::max(32, eng->tw);
	float th = (float)std::max(16, eng->th);
	float px = (tw * 0.5f) * (wx + wy);
	float py = (th * 0.5f) * (wx - wy);
	float dx = (px - eng->cam_x) / 640.0f;
	float dy = (py - eng->cam_y) / 440.0f;
	float dist = std::sqrt(dx * dx + dy * dy);
	if (dist > 2.5f)
		return;
	float gain = dist <= 0.85f ? 1.0f : (1.0f - (dist - 0.85f) / 1.65f);
	gain *= gain;
	float pan = std::clamp(dx * 0.55f, -0.65f, 0.65f);
	eng->sfx.play_sfx_spatial(id, gain, pan, 0);
}

}
