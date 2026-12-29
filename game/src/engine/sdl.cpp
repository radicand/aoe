#include "sdl.hpp"

#include <cstdlib>
#include <stdexcept>
#include <string>

#include <tracy/Tracy.hpp>

#include "../legacy/legacy.hpp"

#include "../debug.hpp"
#include "../ui/fullscreenmenu.hpp"

namespace aoe {

SDLguard::SDLguard(Uint32 flags) : flags(flags)
#if defined(IMGUI_IMPL_OPENGL_ES2)
	, glsl_version("#version 100")
#elif defined(__APPLE__)
	, glsl_version("#version 150")
#else
	, glsl_version("#version 130")
#endif
{
	ZoneScoped;
	if (const char *playtest = std::getenv("AOE_PLAYTEST_DIR"); playtest && playtest[0])
		SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");

	if (!SDL_Init(flags))
		throw std::runtime_error(std::string("SDL_Init failed: ") + SDL_GetError());

	// Decide GL+GLSL versions
#if defined(IMGUI_IMPL_OPENGL_ES2)
	// GL ES 2.0 + GLSL 100
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#elif defined(__APPLE__)
	// GL 3.2 Core + GLSL 150
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG); // Always required on Mac
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
#else
	// GL 3.0 + GLSL 130
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif

	// Create window with graphics context
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
	SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
}

SDLguard::~SDLguard() {
	ZoneScoped;

	SDL_Quit();
}

float SDL::fnt_scale = 1.0f;
int SDL::max_h = WINDOW_HEIGHT_MIN;

SDL::SDL(Uint32 flags) : guard(flags)
	, window("Dawn of Antiquity", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, WINDOW_WIDTH_MIN, WINDOW_HEIGHT_MIN)
	, gl_context(window), cursors()
{
	SDL_SetWindowMinimumSize(window, WINDOW_WIDTH_MIN, WINDOW_HEIGHT_MIN);
	gl_context.enable(window);
	gl_context.set_vsync(1);

	cursors.emplace_back(SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT), SDL_DestroyCursor);

	SDL_SetCursor(cursors.front().get());

	// find tallest display
	int count = 0;
	SDL_DisplayID *displays = SDL_GetDisplays(&count);
	int hmax = href;

	for (int i = 0; i < count; ++i) {
		SDL_Rect bnds;
		if (SDL_GetDisplayBounds(displays[i], &bnds))
			hmax = std::max(hmax, bnds.h);
	}
	SDL_free(displays);

	fnt_scale = (float)hmax / href;
	max_h = hmax;
}

void SDL::set_cursor(unsigned idx) {
	const auto &c = cursors.at(idx);
	SDL_SetCursor(c.get());
}

Window::Window(const char *title, int x, int y, int w, int h)
#pragma warning(disable: 26812)
	: flags((SDL_WindowFlags)(SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE
		| ((std::getenv("AOE_PLAYTEST_DIR") && std::getenv("AOE_PLAYTEST_DIR")[0]) ? SDL_WINDOW_HIDDEN : 0)))
#pragma warning(default: 26812)
	, win(SDL_CreateWindow(title, w, h, flags), SDL_DestroyWindow)
	, mode_def{ 0 }, mode_full{ 0 }, pos_def{ 0 }, pos_full{ 0 }, disp_full(-1)
#if _WIN32
	, old_clip(), is_clipped(false)
#endif
	{
	if (!win)
		throw std::runtime_error(std::string("SDL_CreateWindow failed: ") + SDL_GetError());
	SDL_SetWindowPosition(win.get(), x, y);
}

GLctx::GLctx(SDL_Window *win) : gl_context(SDL_GL_CreateContext(win)) {}

GLctx::~GLctx() {
	SDL_GL_DestroyContext(gl_context);
}

void GLctx::enable(SDL_Window *win) {
	SDL_GL_MakeCurrent(win, gl_context);
}

void GLctx::set_vsync(int mode) {
	SDL_GL_SetSwapInterval(mode);
}

int GLctx::get_vsync() {
	int interval = 0;
	SDL_GL_GetSwapInterval(&interval);
	return interval;
}

bool Window::is_fullscreen() {
	return (SDL_GetWindowFlags(win.get()) & SDL_WINDOW_FULLSCREEN) != 0;
}

#if _WIN32
static bool getWindowRect(SDL_Window *win, RECT &rect)
{
	HWND hwnd = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(win), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
	if (!hwnd)
		return false;

	return GetWindowRect(hwnd, &rect);
}
#endif

static void UpdateUiFullscreen(bool v) {
	ui::quitButton.hide(!v);
}

void Window::set_fullscreen(bool v) {
	if (v == is_fullscreen()) {
		UpdateUiFullscreen(v);
		return;
	}

	SDL_Window *w = win.get();

	if (v) {
		SDL_DisplayID disp = SDL_GetDisplayForWindow(w);
		disp_full = (int)disp;

		const SDL_DisplayMode *cur = SDL_GetWindowFullscreenMode(w);
		if (cur)
			mode_def = *cur;
		else
			mode_def = {};

		const SDL_DisplayMode *full = SDL_GetCurrentDisplayMode(disp);
		if (full)
			mode_full = *full;

		SDL_GetWindowPosition(w, &pos_def.x, &pos_def.y);
		SDL_GetWindowSize(w, &pos_def.w, &pos_def.h);
		SDL_GetDisplayBounds(disp, &pos_full);

		SDL_SetWindowPosition(w, pos_full.x, pos_full.y);
		SDL_SetWindowSize(w, pos_full.w, pos_full.h);

		SDL_SetWindowFullscreenMode(w, full);
		SDL_SetWindowFullscreen(w, true);
	} else {
		SDL_SetWindowFullscreen(w, false);
		if (pos_def.w > 0 && pos_def.h > 0) {
			SDL_SetWindowSize(w, pos_def.w, pos_def.h);
			SDL_SetWindowPosition(w, pos_def.x, pos_def.y);
		} else {
			SDL_SetWindowSize(w, WINDOW_WIDTH_MIN, WINDOW_HEIGHT_MIN);
		}
	}

#if _WIN32
	reclip();
#endif

	UpdateUiFullscreen(v);
}

void Window::size(int &w, int &h) {
	SDL_GetWindowSize(win.get(), &w, &h);
}

#if _WIN32
void Window::reclip() {
	if (!is_clipped)
		return;

	RECT new_clip;
	if (!getWindowRect(*this, new_clip) || !ClipCursor(&new_clip)) {
		LOGF("%s: clipping error: %s\n", __func__, GetLastError());

		// disable and retry
		SetLastError(0);
		set_clipping(false);
		if (!set_clipping(true))
			LOGF("%s: clipping failed: %s\n", __func__, GetLastError());
	}
}

bool Window::set_clipping(bool enable) {
	if (enable == is_clipped)
		return true;

	bool v;

	if (!enable) {
		if ((v = ClipCursor(&old_clip)) == true)
			is_clipped = false;

		return v;
	}

	RECT clip, new_clip;

	v = GetClipCursor(&clip) && getWindowRect(*this, new_clip) && ClipCursor(&new_clip);
	if (v) {
		old_clip = clip;
		is_clipped = true;
	}

	return v;
}
#else
void Window::reclip() {}

bool Window::set_clipping(bool enable) {
	return false;
}
#endif

}
