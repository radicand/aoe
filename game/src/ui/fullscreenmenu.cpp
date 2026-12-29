#include "fullscreenmenu.hpp"
#include "../engine/audio.hpp"

#include <cassert>

namespace aoe {
namespace ui {

static inline void dec(unsigned &v, unsigned min=0)
{
	if (v > min)
		--v;
	else
		v = min;
}

static inline void inc_to(unsigned &v, unsigned max)
{
	if (v < max)
		++v;
	else
		v = max;
}

static inline void inc(unsigned &v, unsigned max)
{
	if (v < max)
		++v;
	else
		v = 0;
}

MenuButton quitButton({ true, 6, 24, 32 }, "X", (unsigned)MenuButtonState::hidden);

void FullscreenMenu::reshape(ImGuiViewport *vp) {
	for (unsigned i = 0; i < ogCount; ++i)
		orthogonal[i].reshape(vp);

	quitButton.reshape(vp);

	if (labelCount) {
		MenuLabel *lbl = labels;
		for (unsigned i = 0; i < labelCount; ++i, ++lbl)
			lbl->reshape(vp);
	}
}

FullscreenMenu::FullscreenMenu(MenuState menuState, OrthogonalGroup &orthogonal,
	const char *frameTitle, const char *title,
	MenuLabel *labels, unsigned labelCount)
	: FullscreenMenu(menuState, &orthogonal, 1, frameTitle, title, labels, labelCount) {}

FullscreenMenu::FullscreenMenu(MenuState menuState, OrthogonalGroup *orthogonal,
	unsigned ogCount,
	const char *frameTitle, const char *title,
	MenuLabel *labels, unsigned labelCount)
	: menuState(menuState), orthogonal(orthogonal), ogIndex(0), ogCount(ogCount), selecting(SelectMode::wait)
	, frameTitle(frameTitle), title(title)
	, labels(labels), labelCount(labelCount)
{
	assert(!labelCount || (labelCount && labels));

	for (unsigned i = 1; i < ogCount; ++i)
		orthogonal[i].unfocus();
}

static inline bool PointInFRect(const SDL_FPoint &p, const SDL_FRect &r)
{
	return p.x >= r.x && p.x < r.x + r.w && p.y >= r.y && p.y < r.y + r.h;
}

static inline bool PointInMenuButton(const MenuButton *btn, int mx, int my)
{
	assert(btn);
	SDL_FPoint pt{ mx, my };

	return PointInFRect(pt, btn->bnds);
}

static inline bool is_interactive(const MenuButton &btn) noexcept
{
	return !(btn.state & ((unsigned)MenuButtonState::hidden | (unsigned)MenuButtonState::disabled));
}

void FullscreenMenu::mouse_down(int mx, int my, Audio &sfx) {
	if (selecting != SelectMode::wait)
		return;

	// special button that cannot be selected using keyboard navigation
	if (PointInMenuButton(&quitButton, mx, my) && is_interactive(quitButton)) {
		quitButton.activate();
		selecting = SelectMode::mouse;
		sfx.play_sfx(SfxId::ui_click);
		return;
	}

	bool any_activated = false;

	for (unsigned j = 0; j < ogCount; ++j) {
		OrthogonalGroup &og = orthogonal[j];
		og.activated = false;

		for (unsigned i = 0; i < og.buttonCount; ++i) {
			MenuButton &btn = og.buttons[i];

			if (!any_activated && is_interactive(btn) && PointInMenuButton(&btn, mx, my)) {
				any_activated = true;
				og.activated = true; // only one button can be activated
				btn.activate();
				og.selected = i;
				selecting = SelectMode::mouse;
				sfx.play_sfx(SfxId::ui_click);
				ogIndex = j;
			} else {
				btn.deactivate();
			}
		}
	}

	if (!any_activated && ogIndex < ogCount) {
		OrthogonalGroup &og = orthogonal[ogIndex];
		if (og.selected < og.buttonCount)
			og.buttons[og.selected].select();
		selecting = SelectMode::mouse;
	}
}

void FullscreenMenu::mouse_up(int mx, int my) {
	if (selecting != SelectMode::mouse)
		return;

	selecting = SelectMode::wait;

	const unsigned mselected = (unsigned)MenuButtonState::selected;
	const unsigned mactive = (unsigned)MenuButtonState::active;
	OrthogonalGroup &og = orthogonal[ogIndex];

	// special button that cannot be selected using keyboard navigation
	if (PointInMenuButton(&quitButton, mx, my) && is_interactive(quitButton) && (quitButton.state & mactive))
		throw 0;

	quitButton.state &= ~mactive;

	if (!og.activated || og.selected >= og.buttonCount)
		return;

	MenuButton *btn = &og.buttons[og.selected];
	og.activated = false;

	if (PointInMenuButton(btn, mx, my) && is_interactive(*btn)) {
		btn->state = (btn->state | mselected) & ~mactive;
		og.fnActivate(og.selected);
	} else {
		btn->state &= ~mactive;
	}
}

void FullscreenMenu::key_tapped(GameKey key) {
	if (selecting != SelectMode::keyboard)
		return;

	OrthogonalGroup &og = orthogonal[ogIndex];

	if (key == GameKey::ui_select || key == GameKey::ui_back) {
		selecting = SelectMode::wait;
		og.key_tapped(key, og.selected);
	}
}

void FullscreenMenu::key_down(GameKey key, Audio &sfx) {
	if (selecting != SelectMode::wait)
		return;

	OrthogonalGroup &og = orthogonal[ogIndex];
	if (og.buttonCount == 0)
		return;

	if (key == GameKey::ui_back || key == GameKey::ui_select) {
		if (key == GameKey::ui_select && (og.selected >= og.buttonCount || !is_interactive(og.buttons[og.selected])))
			return;
		selecting = SelectMode::keyboard;
		sfx.play_sfx(SfxId::ui_click);

		if (key == GameKey::ui_select)
			og.buttons[og.selected].state |= (unsigned)MenuButtonState::active;

		return;
	}

	unsigned old = og.selected;
	unsigned next = og.selected;

	if (key == GameKey::ui_tabulate) {
		if (ogCount > 1) {
			tabulate();
			return;
		}

		for (unsigned step = 0; step < og.buttonCount; ++step) {
			inc(next, og.buttonCount - 1);
			if (is_interactive(og.buttons[next])) {
				og.selected = next;
				break;
			}
		}
	} else if (key == GameKey::ui_prev) {
		for (unsigned step = 0; step < og.buttonCount; ++step) {
			if (next == 0)
				break;
			dec(next);
			if (is_interactive(og.buttons[next])) {
				og.selected = next;
				break;
			}
		}
	} else if (key == GameKey::ui_next) {
		for (unsigned step = 0; step < og.buttonCount; ++step) {
			if (next + 1 >= og.buttonCount)
				break;
			inc_to(next, og.buttonCount - 1);
			if (is_interactive(og.buttons[next])) {
				og.selected = next;
				break;
			}
		}
	} else if (og.fnCustom) {
		og.fnCustom(key);
	}

	if (og.selected != old) {
		unsigned mask = (unsigned)MenuButtonState::selected;

		og.buttons[old].state &= ~mask;
		og.buttons[og.selected].state |= mask;
	}
}

void FullscreenMenu::tabulate(unsigned steps) {
	unsigned index = (ogIndex + steps) % ogCount;

	// special case: reset
	if (steps == 0)
		index = 0;

	if (index == ogIndex)
		return;

	selecting = SelectMode::wait;

	OrthogonalGroup &old = orthogonal[ogIndex];
	OrthogonalGroup &next = orthogonal[ogIndex = index];

	old.unfocus();
	next.focus(next.selected);
}

void FullscreenMenu::drawButtons(Frame &f, BackgroundColors &col, Assets &ass, Audio &sfx) {
	for (unsigned i = 0; i < ogCount; ++i)
		orthogonal[i].show(f, col);

	quitButton.show(f, col);

	if (labelCount) {
		for (unsigned i = 0; i < labelCount; ++i)
			labels[i].show(f);
	}
}

}
}
