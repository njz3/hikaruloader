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

#ifndef HL_BACKGROUND_KEYS_H
#define HL_BACKGROUND_KEYS_H

#include <SDL.h>

namespace hl {

/* [Input] BACKGROUND_KEYBOARD: the keyboard read while another window has
 * the focus (a cabinet's front end in front, the game started behind it).
 * SDL gives the keys to the window with the focus alone; here, without it,
 * the keys' physical state is read from the system at each poll () (on
 * Windows; nothing elsewhere), by their place on the keyboard as SDL's
 * scancodes are: each change sent as SDL's key events (the hotkeys: Escape,
 * F9...), each key held answered by down () (the game's controls). With the
 * focus back, the keys held are let go and SDL has them again */
class BackgroundKeys {
public:
	/* Before each round of SDL's events */
	static void	 poll ();
	/* That key held while the window has not the focus */
	static bool	 down (SDL_Scancode scancode);
};

} /* namespace hl */

#endif /* HL_BACKGROUND_KEYS_H */
