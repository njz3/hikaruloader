/*
 * Hikaruloader
 * Copyright (C) 2026, Benjamin Maurin (njz3)
 *
 * Hikaruloader is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Hikaruloader is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Hikaruloader.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "hl/background-keys.h"
#include "hl/config.h"
#include "hl/core.h"
#include "hl/window.h"

namespace hl {

static bool held[SDL_NUM_SCANCODES];
static bool any_held;

#ifdef _WIN32

/* SDL's scancodes and the keys' place: the PC keyboard's scan code (set 1,
 * 0xE0 the extended ones), the letters, digits and signs found where the
 * layout puts them (an AZERTY's A is SDL's Q, as SDL itself has it); the
 * others by their virtual key, the keypad's apart from the arrows */
struct Key {
	SDL_Scancode	 scancode;
	unsigned	 scan;		/* set 1, 0: vk instead */
	unsigned	 vk;
};

static const Key keys[] = {
	{ SDL_SCANCODE_ESCAPE, 0, VK_ESCAPE },
	{ SDL_SCANCODE_1, 0x02, 0 }, { SDL_SCANCODE_2, 0x03, 0 }, { SDL_SCANCODE_3, 0x04, 0 },
	{ SDL_SCANCODE_4, 0x05, 0 }, { SDL_SCANCODE_5, 0x06, 0 }, { SDL_SCANCODE_6, 0x07, 0 },
	{ SDL_SCANCODE_7, 0x08, 0 }, { SDL_SCANCODE_8, 0x09, 0 }, { SDL_SCANCODE_9, 0x0A, 0 },
	{ SDL_SCANCODE_0, 0x0B, 0 }, { SDL_SCANCODE_MINUS, 0x0C, 0 }, { SDL_SCANCODE_EQUALS, 0x0D, 0 },
	{ SDL_SCANCODE_BACKSPACE, 0, VK_BACK }, { SDL_SCANCODE_TAB, 0, VK_TAB },
	{ SDL_SCANCODE_Q, 0x10, 0 }, { SDL_SCANCODE_W, 0x11, 0 }, { SDL_SCANCODE_E, 0x12, 0 },
	{ SDL_SCANCODE_R, 0x13, 0 }, { SDL_SCANCODE_T, 0x14, 0 }, { SDL_SCANCODE_Y, 0x15, 0 },
	{ SDL_SCANCODE_U, 0x16, 0 }, { SDL_SCANCODE_I, 0x17, 0 }, { SDL_SCANCODE_O, 0x18, 0 },
	{ SDL_SCANCODE_P, 0x19, 0 }, { SDL_SCANCODE_LEFTBRACKET, 0x1A, 0 }, { SDL_SCANCODE_RIGHTBRACKET, 0x1B, 0 },
	{ SDL_SCANCODE_RETURN, 0, VK_RETURN }, { SDL_SCANCODE_LCTRL, 0, VK_LCONTROL },
	{ SDL_SCANCODE_A, 0x1E, 0 }, { SDL_SCANCODE_S, 0x1F, 0 }, { SDL_SCANCODE_D, 0x20, 0 },
	{ SDL_SCANCODE_F, 0x21, 0 }, { SDL_SCANCODE_G, 0x22, 0 }, { SDL_SCANCODE_H, 0x23, 0 },
	{ SDL_SCANCODE_J, 0x24, 0 }, { SDL_SCANCODE_K, 0x25, 0 }, { SDL_SCANCODE_L, 0x26, 0 },
	{ SDL_SCANCODE_SEMICOLON, 0x27, 0 }, { SDL_SCANCODE_APOSTROPHE, 0x28, 0 }, { SDL_SCANCODE_GRAVE, 0x29, 0 },
	{ SDL_SCANCODE_LSHIFT, 0, VK_LSHIFT }, { SDL_SCANCODE_BACKSLASH, 0x2B, 0 },
	{ SDL_SCANCODE_Z, 0x2C, 0 }, { SDL_SCANCODE_X, 0x2D, 0 }, { SDL_SCANCODE_C, 0x2E, 0 },
	{ SDL_SCANCODE_V, 0x2F, 0 }, { SDL_SCANCODE_B, 0x30, 0 }, { SDL_SCANCODE_N, 0x31, 0 },
	{ SDL_SCANCODE_M, 0x32, 0 }, { SDL_SCANCODE_COMMA, 0x33, 0 }, { SDL_SCANCODE_PERIOD, 0x34, 0 },
	{ SDL_SCANCODE_SLASH, 0x35, 0 }, { SDL_SCANCODE_RSHIFT, 0, VK_RSHIFT },
	{ SDL_SCANCODE_LALT, 0, VK_LMENU }, { SDL_SCANCODE_SPACE, 0, VK_SPACE },
	{ SDL_SCANCODE_CAPSLOCK, 0, VK_CAPITAL }, { SDL_SCANCODE_NONUSBACKSLASH, 0x56, 0 },
	{ SDL_SCANCODE_F1, 0, VK_F1 }, { SDL_SCANCODE_F2, 0, VK_F2 }, { SDL_SCANCODE_F3, 0, VK_F3 },
	{ SDL_SCANCODE_F4, 0, VK_F4 }, { SDL_SCANCODE_F5, 0, VK_F5 }, { SDL_SCANCODE_F6, 0, VK_F6 },
	{ SDL_SCANCODE_F7, 0, VK_F7 }, { SDL_SCANCODE_F8, 0, VK_F8 }, { SDL_SCANCODE_F9, 0, VK_F9 },
	{ SDL_SCANCODE_F10, 0, VK_F10 }, { SDL_SCANCODE_F11, 0, VK_F11 }, { SDL_SCANCODE_F12, 0, VK_F12 },
	{ SDL_SCANCODE_NUMLOCKCLEAR, 0, VK_NUMLOCK }, { SDL_SCANCODE_SCROLLLOCK, 0, VK_SCROLL },
	{ SDL_SCANCODE_KP_7, 0, VK_NUMPAD7 }, { SDL_SCANCODE_KP_8, 0, VK_NUMPAD8 }, { SDL_SCANCODE_KP_9, 0, VK_NUMPAD9 },
	{ SDL_SCANCODE_KP_MINUS, 0, VK_SUBTRACT }, { SDL_SCANCODE_KP_4, 0, VK_NUMPAD4 },
	{ SDL_SCANCODE_KP_5, 0, VK_NUMPAD5 }, { SDL_SCANCODE_KP_6, 0, VK_NUMPAD6 }, { SDL_SCANCODE_KP_PLUS, 0, VK_ADD },
	{ SDL_SCANCODE_KP_1, 0, VK_NUMPAD1 }, { SDL_SCANCODE_KP_2, 0, VK_NUMPAD2 }, { SDL_SCANCODE_KP_3, 0, VK_NUMPAD3 },
	{ SDL_SCANCODE_KP_0, 0, VK_NUMPAD0 }, { SDL_SCANCODE_KP_PERIOD, 0, VK_DECIMAL },
	{ SDL_SCANCODE_KP_MULTIPLY, 0, VK_MULTIPLY }, { SDL_SCANCODE_KP_DIVIDE, 0, VK_DIVIDE },
	{ SDL_SCANCODE_RCTRL, 0, VK_RCONTROL }, { SDL_SCANCODE_RALT, 0, VK_RMENU },
	{ SDL_SCANCODE_HOME, 0, VK_HOME }, { SDL_SCANCODE_UP, 0, VK_UP }, { SDL_SCANCODE_PAGEUP, 0, VK_PRIOR },
	{ SDL_SCANCODE_LEFT, 0, VK_LEFT }, { SDL_SCANCODE_RIGHT, 0, VK_RIGHT }, { SDL_SCANCODE_END, 0, VK_END },
	{ SDL_SCANCODE_DOWN, 0, VK_DOWN }, { SDL_SCANCODE_PAGEDOWN, 0, VK_NEXT },
	{ SDL_SCANCODE_INSERT, 0, VK_INSERT }, { SDL_SCANCODE_DELETE, 0, VK_DELETE },
	{ SDL_SCANCODE_PAUSE, 0, VK_PAUSE }, { SDL_SCANCODE_LGUI, 0, VK_LWIN }, { SDL_SCANCODE_RGUI, 0, VK_RWIN },
	{ SDL_SCANCODE_APPLICATION, 0, VK_APPS },
};
static const unsigned NUM_KEYS = sizeof (keys) / sizeof (keys[0]);

/* Each key's virtual key in the layout in use, looked for again at each
 * loss of the focus (the layout may have changed meanwhile) */
static unsigned vks[NUM_KEYS];

static void
find_vks ()
{
	for (unsigned i = 0; i < NUM_KEYS; i++)
		vks[i] = keys[i].scan ? MapVirtualKeyW (keys[i].scan, MAPVK_VSC_TO_VK_EX) : keys[i].vk;
}

#endif

/* A key event as SDL sends it, to the window, the modifiers as SDL has them
 * (none known without the focus: those held here) */
static void
send (SDL_Scancode scancode, bool pressed)
{
	SDL_Event e;
	SDL_Window *window = Window::sdl_window ();
	unsigned mod = KMOD_NONE;

	if (held[SDL_SCANCODE_LSHIFT]) mod |= KMOD_LSHIFT;
	if (held[SDL_SCANCODE_RSHIFT]) mod |= KMOD_RSHIFT;
	if (held[SDL_SCANCODE_LCTRL]) mod |= KMOD_LCTRL;
	if (held[SDL_SCANCODE_RCTRL]) mod |= KMOD_RCTRL;
	if (held[SDL_SCANCODE_LALT]) mod |= KMOD_LALT;
	if (held[SDL_SCANCODE_RALT]) mod |= KMOD_RALT;
	memset (&e, 0, sizeof (e));
	e.type = pressed ? SDL_KEYDOWN : SDL_KEYUP;
	e.key.timestamp = SDL_GetTicks ();
	e.key.windowID = window ? SDL_GetWindowID (window) : 0;
	e.key.state = pressed ? SDL_PRESSED : SDL_RELEASED;
	e.key.keysym.scancode = scancode;
	e.key.keysym.sym = SDL_GetKeyFromScancode (scancode);
	e.key.keysym.mod = (Uint16) mod;
	SDL_PushEvent (&e);
}

/* Every key held let go, its release sent */
static void
release_all ()
{
	if (!any_held)
		return;
	for (unsigned i = 0; i < SDL_NUM_SCANCODES; i++)
		if (held[i]) {
			held[i] = false;
			send ((SDL_Scancode) i, false);
		}
	any_held = false;
}

void
BackgroundKeys::poll ()
{
#ifdef _WIN32
	static bool reading;
	SDL_Window *window = Window::sdl_window ();
	bool want = Config::get ()->background_keyboard && window && SDL_GetKeyboardFocus () == NULL;

	if (!want) {
		if (reading)
			HL_PRINT ("keyboard: read by the window again (BACKGROUND_KEYBOARD)");
		reading = false;
		release_all ();
		return;
	}
	if (!reading) {
		HL_PRINT ("keyboard: read in the background, the window without the focus (BACKGROUND_KEYBOARD)");
		reading = true;
		find_vks ();
	}
	for (unsigned i = 0; i < NUM_KEYS; i++) {
		bool now = vks[i] && (GetAsyncKeyState ((int) vks[i]) & 0x8000) != 0;
		SDL_Scancode sc = keys[i].scancode;

		if (now == held[sc])
			continue;
		held[sc] = now;
		any_held = any_held || now;
		send (sc, now);
	}
#endif
}

bool
BackgroundKeys::down (SDL_Scancode scancode)
{
	return (unsigned) scancode < SDL_NUM_SCANCODES && held[scancode];
}

} /* namespace hl */
