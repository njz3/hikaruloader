/*
 * Hikaruloader (formerly Valkyrie)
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

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>

#include <SDL.h>

#include "hl/controls.h"
#include "hl/background-keys.h"
#include "hl/deviceprofiles.h"
#include "hl/pointers.h"
#include "hl/config.h"
#include "hl/input.h"

namespace hl {

/* controls.ini's rows, in the file's order: a section's line (key NULL) its
 * note, then its rows, each its default bindings (the controllers' as
 * linuxloader and windowsloader have them, the pedals on half an axis: a
 * game controller's stick at rest is not half a throttle; the players' keys
 * MAME's, starts, coins, Service, sticks and buttons, the volume on the
 * keypad: a key is the one marked so in the keyboard's layout, and an
 * AZERTY's minus is its 6, Coin 2) and its note. The game's roles are these
 * rows' keys (GameControls), unique in the file */
#define SW Controls::ROW_SWITCH
#define AX Controls::ROW_AXIS
#define LV Controls::ROW_LEVER
#define PD Controls::ROW_PEDAL
#define KY Controls::ROW_KEYS
#define CF Controls::ROW_CONFIG
static const Controls::RowDef row_table[] = {
	{ "Config", NULL, CF, NULL,
	  "Dead zones, 0 to 32767: the part of an axis's travel around its middle, or\n"
	  "of a pedal's from its rest, read as nothing" },
	{ "Config", "Steering_DeadZone", CF, "500", "The steering wheel's dead zone" },
	{ "Config", "Accelerator_DeadZone", CF, "500", "The accelerator's dead zone" },
	{ "Config", "Brake_DeadZone", CF, "500", "The brake's dead zone" },
	{ "Config", "Aim_DeadZone", CF, "4000", "The dead zone of a stick moving a sight" },
	{ "Config", "Aim_Speed", CF, "100", "How fast a stick moves a sight or a lever, in percent" },
	{ "Config", "Axis_Key_Ramp", CF, "500",
	  "A key or a button on an axis (the wheel, a pedal): milliseconds to go all the way, 0 at once" },
	{ "Config", "Axis_Key_Return", CF, "250", "The same, back to the middle when let go or turned the other way" },

	{ "Common", NULL, SW, NULL, "The cabinet's switches" },
	{ "Common", "Test", SW, "KEY_F2", "The Test button" },
	{ "Common", "Service", SW, "KEY_9, KEY_F1", "The Service button" },
	{ "Common", "Coin1", SW, "KEY_5", "Coin 1" },
	{ "Common", "Coin2", SW, "KEY_6", "Coin 2" },
	{ "Common", "Coin3", SW, "KEY_7", "Coin 3 (the four-player cabinets)" },
	{ "Common", "Coin4", SW, "KEY_8", "Coin 4" },
	{ "Common", "Card", SW, "KEY_F8, GC0_BUTTON_GUIDE + GC0_BUTTON_Y",
	  "The player's card in the reader's slot, or taken back (Virtual-On 4, Club Kart...)" },
	{ "Common", "VolumeUp", SW, "KEY_KeypadPlus, GC0_BUTTON_GUIDE + GC0_BUTTON_DPUP", "The cabinet's volume up button" },
	{ "Common", "VolumeDown", SW, "KEY_KeypadMinus, GC0_BUTTON_GUIDE + GC0_BUTTON_DPDOWN", "The volume down button" },

	{ "Player1", NULL, SW, NULL, "Player 1's start, stick and buttons" },
	{ "Player1", "P1_Start", SW, "KEY_1, GC0_BUTTON_START", "Start" },
	{ "Player1", "P1_Up", SW, "KEY_Up, GC0_BUTTON_DPUP, GC0_AXIS_LEFTY_NEGATIVE, JOY0_HAT0_UP", "Up" },
	{ "Player1", "P1_Down", SW, "KEY_Down, GC0_BUTTON_DPDOWN, GC0_AXIS_LEFTY_POSITIVE, JOY0_HAT0_DOWN", "Down" },
	{ "Player1", "P1_Left", SW, "KEY_Left, GC0_BUTTON_DPLEFT, GC0_AXIS_LEFTX_NEGATIVE, JOY0_HAT0_LEFT", "Left" },
	{ "Player1", "P1_Right", SW, "KEY_Right, GC0_BUTTON_DPRIGHT, GC0_AXIS_LEFTX_POSITIVE, JOY0_HAT0_RIGHT", "Right" },
	{ "Player1", "P1_Button1", SW, "KEY_LeftCtrl, GC0_BUTTON_A", "Button 1" },
	{ "Player1", "P1_Button2", SW, "KEY_LeftAlt, GC0_BUTTON_B", "Button 2" },
	{ "Player1", "P1_Button3", SW, "KEY_Space, GC0_BUTTON_X", "Button 3" },
	{ "Player1", "P1_Button4", SW, "KEY_LeftShift, GC0_BUTTON_Y", "Button 4" },
	{ "Player1", "P1_Button5", SW, "KEY_Z, GC0_BUTTON_LEFTSHOULDER", "Button 5" },
	{ "Player1", "P1_Button6", SW, "KEY_X, GC0_BUTTON_RIGHTSHOULDER", "Button 6" },
	{ "Player1", "P1_Kick", PD, "KEY_C, GC0_AXIS_RIGHTTRIGGER", "A kick at the ball, its strength (World Kicks)" },

	{ "Player2", NULL, SW, NULL, "Player 2's start, stick and buttons" },
	{ "Player2", "P2_Start", SW, "KEY_2, GC1_BUTTON_START", "Start" },
	{ "Player2", "P2_Up", SW, "KEY_R, GC1_BUTTON_DPUP, GC1_AXIS_LEFTY_NEGATIVE", "Up" },
	{ "Player2", "P2_Down", SW, "KEY_F, GC1_BUTTON_DPDOWN, GC1_AXIS_LEFTY_POSITIVE", "Down" },
	{ "Player2", "P2_Left", SW, "KEY_D, GC1_BUTTON_DPLEFT, GC1_AXIS_LEFTX_NEGATIVE", "Left" },
	{ "Player2", "P2_Right", SW, "KEY_G, GC1_BUTTON_DPRIGHT, GC1_AXIS_LEFTX_POSITIVE", "Right" },
	{ "Player2", "P2_Button1", SW, "KEY_A, GC1_BUTTON_A", "Button 1" },
	{ "Player2", "P2_Button2", SW, "KEY_S, GC1_BUTTON_B", "Button 2" },
	{ "Player2", "P2_Button3", SW, "KEY_Q, GC1_BUTTON_X", "Button 3" },
	{ "Player2", "P2_Button4", SW, "KEY_W, GC1_BUTTON_Y", "Button 4" },
	{ "Player2", "P2_Button5", SW, "KEY_E, GC1_BUTTON_LEFTSHOULDER", "Button 5" },
	{ "Player2", "P2_Button6", SW, "GC1_BUTTON_RIGHTSHOULDER", "Button 6" },
	{ "Player2", "P2_Kick", PD, "GC1_AXIS_RIGHTTRIGGER", "A kick at the ball, its strength" },

	{ "Player3", NULL, SW, NULL, "Player 3's start, stick and buttons (the four-player games)" },
	{ "Player3", "P3_Start", SW, "KEY_3, GC2_BUTTON_START", "Start" },
	{ "Player3", "P3_Up", SW, "KEY_I, GC2_BUTTON_DPUP, GC2_AXIS_LEFTY_NEGATIVE", "Up" },
	{ "Player3", "P3_Down", SW, "KEY_K, GC2_BUTTON_DPDOWN, GC2_AXIS_LEFTY_POSITIVE", "Down" },
	{ "Player3", "P3_Left", SW, "KEY_J, GC2_BUTTON_DPLEFT, GC2_AXIS_LEFTX_NEGATIVE", "Left" },
	{ "Player3", "P3_Right", SW, "KEY_L, GC2_BUTTON_DPRIGHT, GC2_AXIS_LEFTX_POSITIVE", "Right" },
	{ "Player3", "P3_Button1", SW, "KEY_RightCtrl, GC2_BUTTON_A", "Button 1" },
	{ "Player3", "P3_Button2", SW, "KEY_RightShift, GC2_BUTTON_B", "Button 2" },
	{ "Player3", "P3_Button3", SW, "KEY_Return, GC2_BUTTON_X", "Button 3" },
	{ "Player3", "P3_Button4", SW, "GC2_BUTTON_Y", "Button 4" },
	{ "Player3", "P3_Button5", SW, "GC2_BUTTON_LEFTSHOULDER", "Button 5" },
	{ "Player3", "P3_Button6", SW, "GC2_BUTTON_RIGHTSHOULDER", "Button 6" },
	{ "Player3", "P3_Kick", PD, "GC2_AXIS_RIGHTTRIGGER", "A kick at the ball, its strength" },

	{ "Player4", NULL, SW, NULL, "Player 4's start, stick and buttons (the four-player games)" },
	{ "Player4", "P4_Start", SW, "KEY_4, GC3_BUTTON_START", "Start" },
	{ "Player4", "P4_Up", SW, "KEY_Keypad8, GC3_BUTTON_DPUP, GC3_AXIS_LEFTY_NEGATIVE", "Up" },
	{ "Player4", "P4_Down", SW, "KEY_Keypad2, GC3_BUTTON_DPDOWN, GC3_AXIS_LEFTY_POSITIVE", "Down" },
	{ "Player4", "P4_Left", SW, "KEY_Keypad4, GC3_BUTTON_DPLEFT, GC3_AXIS_LEFTX_NEGATIVE", "Left" },
	{ "Player4", "P4_Right", SW, "KEY_Keypad6, GC3_BUTTON_DPRIGHT, GC3_AXIS_LEFTX_POSITIVE", "Right" },
	{ "Player4", "P4_Button1", SW, "KEY_Keypad0, GC3_BUTTON_A", "Button 1" },
	{ "Player4", "P4_Button2", SW, "KEY_Keypad., GC3_BUTTON_B", "Button 2" },
	{ "Player4", "P4_Button3", SW, "KEY_KeypadEnter, GC3_BUTTON_X", "Button 3" },
	{ "Player4", "P4_Button4", SW, "GC3_BUTTON_Y", "Button 4" },
	{ "Player4", "P4_Button5", SW, "GC3_BUTTON_LEFTSHOULDER", "Button 5" },
	{ "Player4", "P4_Button6", SW, "GC3_BUTTON_RIGHTSHOULDER", "Button 6" },
	{ "Player4", "P4_Kick", PD, "GC3_AXIS_RIGHTTRIGGER", "A kick at the ball, its strength" },

	{ "Driving", NULL, SW, NULL,
	  "The driving games: the wheel and the pedals, their keys (the wheel all the way in\n"
	  "Axis_Key_Ramp), the view change, the gear lever (an H shifter's buttons, each\n"
	  "engaging its gear, kept once let go; or a gear up and down each press)" },
	{ "Driving", "Steering", AX, "GC0_AXIS_LEFTX, JOY0_AXIS_0",
	  "The wheel: an axis (a wheel's goes WHEEL_ROTATION's times further)" },
	{ "Driving", "Steering_Left", KY, "KEY_Left", "The wheel turned to the left" },
	{ "Driving", "Steering_Right", KY, "KEY_Right", "The wheel turned to the right" },
	{ "Driving", "Accelerator", PD, "GC0_AXIS_RIGHTTRIGGER, JOY0_AXIS_1_NEGATIVE_SIDE",
	  "The accelerator: a trigger, an axis or half of one" },
	{ "Driving", "Accelerator_Digital", KY, "KEY_Up", "The accelerator pressed" },
	{ "Driving", "Brake", PD, "GC0_AXIS_LEFTTRIGGER, JOY0_AXIS_2_NEGATIVE_SIDE",
	  "The brake: a trigger, an axis or half of one" },
	{ "Driving", "Brake_Digital", KY, "KEY_Down", "The brake pressed" },
	{ "Driving", "ViewChange", SW, "KEY_V, GC0_BUTTON_Y", "The view change button" },
	{ "Driving", "ShiftUp", SW, "KEY_PageUp, GC0_BUTTON_RIGHTSHOULDER", "Shift up (a paddle, or the lever pushed)" },
	{ "Driving", "ShiftDown", SW, "KEY_PageDown, GC0_BUTTON_LEFTSHOULDER", "Shift down" },
	{ "Driving", "GearReverse", SW, "", "An H shifter's reverse, engaged when pressed, kept once let go" },
	{ "Driving", "GearNeutral", SW, "", "Neutral, engaged when pressed, kept until another gear" },
	{ "Driving", "Gear1", SW, "", "Gear 1, engaged when pressed, kept once let go (SPECS.md)" },
	{ "Driving", "Gear2", SW, "", "Gear 2" },
	{ "Driving", "Gear3", SW, "", "Gear 3" },
	{ "Driving", "Gear4", SW, "", "Gear 4" },
	{ "Driving", "Gear5", SW, "", "Gear 5" },
	{ "Driving", "Gear6", SW, "", "Gear 6" },
	{ "Driving", "Clutch", PD, "", "The clutch pedal (F355 Challenge)" },
	{ "Driving", "Clutch_Digital", KY, "", "The clutch pressed all the way" },
	{ "Driving", "Horn", SW, "KEY_H, GC0_BUTTON_X", "The horn" },
	{ "Driving", "LeftBrake", SW, "KEY_Q, GC0_BUTTON_LEFTSHOULDER", "A handlebar's left brake lever (the brake pulls both)" },
	{ "Driving", "RightBrake", SW, "KEY_E, GC0_BUTTON_RIGHTSHOULDER", "Its right brake lever" },
	{ "Driving", "LeftLever", PD, "GC0_AXIS_LEFTY_NEGATIVE_SIDE",
	  "A pod's left thrust lever, 0 at rest (TWIN_LEVERS = ORIGINAL; COMBINED: the\n"
	  "accelerator and the wheel)" },
	{ "Driving", "LeftLever_Digital", KY, "KEY_A", "The left lever pushed all the way (Axis_Key_Ramp)" },
	{ "Driving", "RightLever", PD, "GC0_AXIS_RIGHTY_NEGATIVE_SIDE", "Its right thrust lever" },
	{ "Driving", "RightLever_Digital", KY, "KEY_D", "The right lever pushed all the way" },

	{ "Flight", NULL, SW, NULL,
	  "The flying games: _Left and _Right the keys moving an axis (Axis_Key_Ramp);\n"
	  "a thrust lever stays where it is left (Aim_Speed)" },
	{ "Flight", "Elevator", AX, "GC0_AXIS_LEFTY, JOY0_AXIS_1", "The control wheel or stick, pushed and pulled" },
	{ "Flight", "Elevator_Left", KY, "KEY_Up", "Pushed" },
	{ "Flight", "Elevator_Right", KY, "KEY_Down", "Pulled" },
	{ "Flight", "Aileron", AX, "GC0_AXIS_LEFTX, JOY0_AXIS_0", "The control wheel or stick, turned" },
	{ "Flight", "Aileron_Left", KY, "KEY_Left", "To the left" },
	{ "Flight", "Aileron_Right", KY, "KEY_Right", "To the right" },
	{ "Flight", "Rudder", AX, "GC0_AXIS_RIGHTX, JOY0_AXIS_3", "The rudder pedals" },
	{ "Flight", "Rudder_Left", KY, "KEY_Comma", "To the left" },
	{ "Flight", "Rudder_Right", KY, "KEY_Period", "To the right" },
	{ "Flight", "ThrustL", LV, "GC0_AXIS_RIGHTY_INVERTED, JOY0_AXIS_2_INVERTED",
	  "The left thrust lever (the only one of a game with one)" },
	{ "Flight", "ThrustL_Left", KY, "KEY_PageDown", "Back" },
	{ "Flight", "ThrustL_Right", KY, "KEY_PageUp", "Forward" },
	{ "Flight", "ThrustR", LV, "GC0_AXIS_RIGHTY_INVERTED, JOY0_AXIS_2_INVERTED", "The right thrust lever" },
	{ "Flight", "ThrustR_Left", KY, "KEY_PageDown", "Back" },
	{ "Flight", "ThrustR_Right", KY, "KEY_PageUp", "Forward" },

	{ "Pointer", NULL, SW, NULL,
	  "The games aimed at the screen (light guns, Brave Firefighters' nozzles) or\n"
	  "played with an analog stick, a mouse or a light gun too: MOUSE0 is the first\n"
	  "mouse or gun, MOUSE1 the second (hikaruloader.log lists them). A sight stays\n"
	  "where the stick or the keys leave it (Aim_Speed)" },
	{ "Pointer", "P1_GunX", LV, "MOUSE0_X, GC0_AXIS_LEFTX", "Player 1's sight, left to right" },
	{ "Pointer", "P1_GunX_Left", KY, "KEY_Left", "To the left" },
	{ "Pointer", "P1_GunX_Right", KY, "KEY_Right", "To the right" },
	{ "Pointer", "P1_GunY", LV, "MOUSE0_Y, GC0_AXIS_LEFTY", "Player 1's sight, top to bottom" },
	{ "Pointer", "P1_GunY_Left", KY, "KEY_Up", "Up" },
	{ "Pointer", "P1_GunY_Right", KY, "KEY_Down", "Down" },
	{ "Pointer", "P1_Trigger", SW, "MOUSE0_BUTTON_LEFT, GC0_BUTTON_A", "Player 1's trigger" },
	{ "Pointer", "P1_Reload", SW, "MOUSE0_OFFSCREEN, GC0_BUTTON_B", "Player 1's gun off the screen, to reload" },
	{ "Pointer", "P1_Fire2", SW, "MOUSE0_BUTTON_RIGHT, GC0_BUTTON_X", "Player 1's second button" },
	{ "Pointer", "P1_Fire3", SW, "MOUSE0_BUTTON_MIDDLE, GC0_BUTTON_Y", "Player 1's third button" },
	{ "Pointer", "P2_GunX", LV, "MOUSE1_X, GC1_AXIS_LEFTX", "Player 2's sight, left to right" },
	{ "Pointer", "P2_GunY", LV, "MOUSE1_Y, GC1_AXIS_LEFTY", "Player 2's sight, top to bottom" },
	{ "Pointer", "P2_Trigger", SW, "MOUSE1_BUTTON_LEFT, GC1_BUTTON_A", "Player 2's trigger" },
	{ "Pointer", "P2_Reload", SW, "MOUSE1_OFFSCREEN, GC1_BUTTON_B", "Player 2's gun off the screen" },
	{ "Pointer", "P2_Fire2", SW, "MOUSE1_BUTTON_RIGHT, GC1_BUTTON_X", "Player 2's second button" },
	{ "Pointer", "P2_Fire3", SW, "MOUSE1_BUTTON_MIDDLE, GC1_BUTTON_Y", "Player 2's third button" },
	{ "Pointer", "P1_StickX", AX, "GC0_AXIS_LEFTX, JOY0_AXIS_0, MOUSE0_X", "Player 1's analog stick, left to right" },
	{ "Pointer", "P1_StickX_Left", KY, "KEY_Left", "To the left" },
	{ "Pointer", "P1_StickX_Right", KY, "KEY_Right", "To the right" },
	{ "Pointer", "P1_StickY", AX, "GC0_AXIS_LEFTY, JOY0_AXIS_1, MOUSE0_Y", "Player 1's analog stick, up to down (INVERT_STICK_Y)" },
	{ "Pointer", "P1_StickY_Left", KY, "KEY_Up", "Up" },
	{ "Pointer", "P1_StickY_Right", KY, "KEY_Down", "Down" },
	{ "Pointer", "P2_StickX", AX, "GC1_AXIS_LEFTX", "Player 2's analog stick, left to right" },
	{ "Pointer", "P2_StickY", AX, "GC1_AXIS_LEFTY", "Player 2's analog stick, up to down" },
	{ "Pointer", "P3_StickX", AX, "GC2_AXIS_LEFTX", "Player 3's analog stick, left to right" },
	{ "Pointer", "P3_StickY", AX, "GC2_AXIS_LEFTY", "Player 3's analog stick, up to down" },
	{ "Pointer", "P4_StickX", AX, "GC3_AXIS_LEFTX", "Player 4's analog stick, left to right" },
	{ "Pointer", "P4_StickY", AX, "GC3_AXIS_LEFTY", "Player 4's analog stick, up to down" },

	{ "Emulator", NULL, SW, NULL, "The emulator's commands" },
	{ "Emulator", "Pause", SW, "KEY_F5, KEY_P, GC0_BUTTON_GUIDE + GC0_BUTTON_X", "Pauses and resumes the game" },
	{ "Emulator", "SaveState", SW, "KEY_F6, GC0_BUTTON_GUIDE + GC0_BUTTON_RIGHTSHOULDER",
	  "Saves the state, as the latest of the five kept" },
	{ "Emulator", "LoadState", SW, "KEY_F7, GC0_BUTTON_GUIDE + GC0_BUTTON_LEFTSHOULDER",
	  "Loads the state chosen, the latest by default" },
	{ "Emulator", "StateNewer", SW, "KEY_F4", "Chooses the state to load: a newer one" },
	{ "Emulator", "StateOlder", SW, "KEY_F3", "Chooses the state to load: an older one" },
	{ "Emulator", "Menu", SW, "KEY_Tab, GC0_BUTTON_BACK, GC0_BUTTON_GUIDE + GC0_BUTTON_BACK", "Opens and closes the settings" },
	{ "Emulator", "Back", SW, "KEY_Escape, GC0_BUTTON_GUIDE + GC0_BUTTON_B",
	  "Back to the picker the game was started from, else quits" },
	{ "Emulator", "Quit", SW, "KEY_F9, GC0_BUTTON_GUIDE + GC0_BUTTON_START", "Quits the emulator" },
	{ "Emulator", "ShowFps", SW, "KEY_F11", "Shows and hides the frame rate" },
	{ "Emulator", "NextScreen", SW, "KEY_F10", "NAOMI cabinets of several boards: the next board's picture" },

	{ "ControllerGUIDs", NULL, CF, NULL,
	  "P<n>_GUID = an SDL joystick GUID: that controller is player n's, JOY<n-1>,\n"
	  "whatever order Windows lists them in (hikaruloader.log gives the GUIDs).\n"
	  "P<n>_Profiled = the controller whose profile (data/devices, devices/) was\n"
	  "put on player n's bindings, once: removed, it is put again" },
};
#undef SW
#undef AX
#undef LV
#undef PD
#undef KY
#undef CF

const Controls::RowDef *
Controls::row_def (const char *key)
{
	for (const RowDef &r : row_table)
		if (r.key && !strcasecmp (r.key, key))
			return &r;
	return NULL;
}

const Controls::RowDef *
Controls::row_defs (size_t *count)
{
	*count = sizeof (row_table) / sizeof (row_table[0]);
	return row_table;
}

/* A new file's text, from the table */
static const std::string &
default_file ()
{
	static std::string text;

	if (text.empty ())
		for (const auto &r : row_table) {
			if (!r.key)
				text += std::string (text.empty () ? "" : "\n") + "[" + r.section + "]\n";
			else
				text += std::string (r.key) + " = " + (r.bindings ? r.bindings : "") + "\n";
		}
	return text;
}

/* The file's comments, written again at each save: the syntax, then above
 * each section and each row what it is (and the row's default) */
static const char *file_notes =
	"# Hikaruloader's controls, in linuxloader's syntax (windowsloader's too).\n"
	"# Written by the Controls page (Tab, Controls): each change writes the whole\n"
	"# file again, these comments with it; comments of your own would be lost.\n"
	"# A line left out takes its default, given above it. Each game reads the rows\n"
	"# of the controls it has (data/games.json), whatever its machine.\n"
	"#\n"
	"# ACTION = BINDING, BINDING...    any of them; A + B: both held together\n"
	"#   KEY_<name>                    a key, by SDL's name: KEY_F5, KEY_Return...\n"
	"#   JOY<n>_BUTTON_<b>             button b of controller n, from 0 as SDL\n"
	"#                                 counts (the page can show them from 1)\n"
	"#   JOY<n>_HAT<h>_<UP|DOWN|LEFT|RIGHT>\n"
	"#   JOY<n>_AXIS_<a>               an axis\n"
	"#   GC<n>_BUTTON_<name>           a game controller's button: A, B, X, Y,\n"
	"#                                 START, BACK, DPUP, LEFTSHOULDER...\n"
	"#   GC<n>_AXIS_<name>             its axis: LEFTX, LEFTY, RIGHTX, RIGHTY,\n"
	"#                                 LEFTTRIGGER, RIGHTTRIGGER\n"
	"#   MOUSE<n>_X, MOUSE<n>_Y, MOUSE<n>_BUTTON_<LEFT|RIGHT|MIDDLE|X1|X2>,\n"
	"#   MOUSE<n>_OFFSCREEN            a mouse's or a light gun's\n"
	"# After an axis: _POSITIVE or _NEGATIVE, half the axis as a button;\n"
	"#   _POSITIVE_SIDE or _NEGATIVE_SIDE, half the axis as a pedal (at rest in\n"
	"#   the middle); _INVERTED, the axis the other way round.\n"
	"# <n> is the player's controller, from 0: JOY0 is [ControllerGUIDs] P1_GUID's\n"
	"#   (GC0 too when SDL knows it as a game controller); the others follow in\n"
	"#   SDL's order.\n"
	"# Hotkeys, as RetroArch has them: GC<n>_BUTTON_GUIDE + GC<n>_BUTTON_<name>.\n"
	"#   While a game controller's Guide is held, its buttons and its hat are the\n"
	"#   hotkeys' alone: the game sees none of them (a button pressed then stays\n"
	"#   hidden until let go).\n";

static const char *
note_of (const std::string &section, const char *key)
{
	for (const auto &r : row_table)
		if (!strcasecmp (r.section, section.c_str ()) &&
		    (key ? r.key && !strcasecmp (r.key, key) : !r.key))
			return r.note;
	return NULL;
}

/* "# " before each line of text */
static void
write_note (FILE *fp, const std::string &text)
{
	size_t start = 0;

	while (start < text.size ()) {
		size_t end = text.find ('\n', start);
		if (end == std::string::npos)
			end = text.size ();
		fprintf (fp, "# %s\n", text.substr (start, end - start).c_str ());
		start = end + 1;
	}
}

/****************************************************************************
 Bindings
****************************************************************************/

enum SourceKind {
	SRC_KEY,
	SRC_JOY_BUTTON,
	SRC_JOY_HAT,
	SRC_JOY_AXIS,
	SRC_GC_BUTTON,
	SRC_GC_AXIS,
	SRC_MOUSE_AXIS,		/* index 0 X, 1 Y */
	SRC_MOUSE_BUTTON,
	SRC_MOUSE_OFFSCREEN
};

enum AxisPart {
	PART_FULL,
	PART_POSITIVE,		/* half an axis as a button */
	PART_NEGATIVE,
	PART_POSITIVE_HALF,	/* half an axis as a pedal: 0 at the middle */
	PART_NEGATIVE_HALF
};

struct Controls::Source {
	SourceKind kind;
	int player;
	int index;	/* a key's scancode, a button's, axis's, hat's number */
	int hat_dir;
	AxisPart part;
	bool inverted;
};

/* Its alternatives, each of up to three inputs held together ("A + B") */
struct Controls::Binding {
	std::vector<std::vector<Source>> alternatives;
};

static std::string
trim (const std::string &s)
{
	size_t a = s.find_first_not_of (" \t\r\n"), b = s.find_last_not_of (" \t\r\n");
	return (a == std::string::npos) ? "" : s.substr (a, b - a + 1);
}

/* "Left Shift", "left_shift" and "LEFTSHIFT" are the same name */
static std::string
normalize (const std::string &s)
{
	std::string out;
	for (char c : s)
		if (c != ' ' && c != '_')
			out += (char) toupper ((unsigned char) c);
	return out;
}

static bool
ends_with (std::string &s, const char *suffix)
{
	size_t n = strlen (suffix);
	if (s.size () <= n || strcasecmp (s.c_str () + s.size () - n, suffix))
		return false;
	s.resize (s.size () - n);
	return true;
}

/* A key's name, as linuxloader and SDL write it, to its scancode */
static int
key_scancode (const std::string &name)
{
	static std::map<std::string, int> names;
	static const struct { const char *alias, *name; } aliases[] = {
		{ "ESC", "ESCAPE" }, { "ENTER", "RETURN" }, { "ARROWLEFT", "LEFT" },
		{ "ARROWRIGHT", "RIGHT" }, { "ARROWUP", "UP" }, { "ARROWDOWN", "DOWN" },
		{ "LSHIFT", "LEFTSHIFT" }, { "RSHIFT", "RIGHTSHIFT" }, { "LCTRL", "LEFTCTRL" },
		{ "RCTRL", "RIGHTCTRL" }, { "LALT", "LEFTALT" }, { "RALT", "RIGHTALT" },
		{ "COMMA", "," }, { "PERIOD", "." }, { "PAGEUP", "PAGEUP" },
		/* A plus in a name is a combination's: Plus written */
		{ "PLUS", "+" }, { "KEYPADPLUS", "KEYPAD+" }, { "KPPLUS", "KEYPAD+" },
		{ "MINUS", "-" }, { "KEYPADMINUS", "KEYPAD-" }, { "KPMINUS", "KEYPAD-" },
	};
	std::string n = normalize (name);
	int sc;

	/* The keys' names in the keyboard's layout first (KEY_A is the key
	 * marked A, on an AZERTY keyboard too), then the US names left */
	if (names.empty ()) {
		for (sc = 1; sc < SDL_NUM_SCANCODES; sc++) {
			SDL_Keycode key = SDL_GetKeyFromScancode ((SDL_Scancode) sc);
			const char *kn = key != SDLK_UNKNOWN ? SDL_GetKeyName (key) : "";
			if (kn[0] && !names.count (normalize (kn)))
				names[normalize (kn)] = sc;
		}
		for (sc = 1; sc < SDL_NUM_SCANCODES; sc++) {
			const char *kn = SDL_GetScancodeName ((SDL_Scancode) sc);
			if (kn[0] && !names.count (normalize (kn)))
				names[normalize (kn)] = sc;
		}
	}
	for (const auto &a : aliases)
		if (n == a.alias)
			n = a.name;
	if (n.size () > 2 && n.compare (0, 2, "KP") == 0 && isdigit ((unsigned char) n.back ()))
		n = std::string ("KEYPAD") + n.back ();
	auto it = names.find (n);
	return (it != names.end ()) ? it->second : 0;
}

/* One input ("JOY0_AXIS_1_INVERTED"), false when not understood */
static bool
parse_source (const std::string &text, Controls::Source *s)
{
	std::string t = trim (text), p;
	bool gc;

	memset ((void *) s, 0, sizeof (*s));
	if (!strncasecmp (t.c_str (), "KEY_", 4)) {
		s->kind = SRC_KEY;
		s->index = key_scancode (t.substr (4));
		return s->index != 0;
	}

	if (!strncasecmp (t.c_str (), "MOUSE", 5)) {
		static const char *const buttons[Pointers::BUTTONS] = { "LEFT", "RIGHT", "MIDDLE", "X1", "X2" };
		unsigned b;

		p = t.substr (5);
		s->player = atoi (p.c_str ());
		while (!p.empty () && isdigit ((unsigned char) p[0]))
			p.erase (0, 1);
		if (p.empty () || p[0] != '_')
			return false;
		p.erase (0, 1);
		s->inverted = ends_with (p, "_INVERTED");
		if (!strncasecmp (p.c_str (), "X", 1) && (p.size () == 1 || p[1] == '_')) {
			s->kind = SRC_MOUSE_AXIS;
			s->index = 0;
			return true;
		}
		if (!strncasecmp (p.c_str (), "Y", 1) && (p.size () == 1 || p[1] == '_')) {
			s->kind = SRC_MOUSE_AXIS;
			s->index = 1;
			return true;
		}
		if (!strcasecmp (p.c_str (), "OFFSCREEN")) {
			s->kind = SRC_MOUSE_OFFSCREEN;
			return true;
		}
		if (strncasecmp (p.c_str (), "BUTTON_", 7))
			return false;
		for (b = 0; b < Pointers::BUTTONS; b++)
			if (!strcasecmp (p.c_str () + 7, buttons[b])) {
				s->kind = SRC_MOUSE_BUTTON;
				s->index = (int) b;
				return true;
			}
		return false;
	}

	gc = !strncasecmp (t.c_str (), "GC", 2);
	if (!gc && strncasecmp (t.c_str (), "JOY", 3))
		return false;
	p = t.substr (gc ? 2 : 3);
	s->player = atoi (p.c_str ());
	while (!p.empty () && isdigit ((unsigned char) p[0]))
		p.erase (0, 1);
	if (p.empty () || p[0] != '_')
		return false;
	p.erase (0, 1);

	s->inverted = ends_with (p, "_INVERTED");
	if (ends_with (p, "_POSITIVE_SIDE") || ends_with (p, "_POSITIVE_HALF"))
		s->part = PART_POSITIVE_HALF;
	else if (ends_with (p, "_NEGATIVE_SIDE") || ends_with (p, "_NEGATIVE_HALF"))
		s->part = PART_NEGATIVE_HALF;
	else if (ends_with (p, "_POSITIVE"))
		s->part = PART_POSITIVE;
	else if (ends_with (p, "_NEGATIVE"))
		s->part = PART_NEGATIVE;
	if (!s->inverted)
		s->inverted = ends_with (p, "_INVERTED");

	if (!strncasecmp (p.c_str (), "BUTTON_", 7)) {
		s->kind = gc ? SRC_GC_BUTTON : SRC_JOY_BUTTON;
		if (gc) {
			std::string n = normalize (p.substr (7));
			if (!n.compare (0, 4, "DPAD"))
				n = "DP" + n.substr (4);
			std::transform (n.begin (), n.end (), n.begin (), ::tolower);
			s->index = SDL_GameControllerGetButtonFromString (n.c_str ());
		} else
			s->index = atoi (p.c_str () + 7);
		return s->index >= 0;
	}
	if (!strncasecmp (p.c_str (), "AXIS_", 5)) {
		s->kind = gc ? SRC_GC_AXIS : SRC_JOY_AXIS;
		if (gc) {
			std::string n = normalize (p.substr (5));
			if (n == "TRIGGERLEFT")
				n = "LEFTTRIGGER";
			else if (n == "TRIGGERRIGHT")
				n = "RIGHTTRIGGER";
			std::transform (n.begin (), n.end (), n.begin (), ::tolower);
			s->index = SDL_GameControllerGetAxisFromString (n.c_str ());
		} else
			s->index = atoi (p.c_str () + 5);
		return s->index >= 0;
	}
	if (!gc && !strncasecmp (p.c_str (), "HAT", 3)) {
		size_t us = p.find ('_');
		std::string dir;
		s->kind = SRC_JOY_HAT;
		s->index = atoi (p.c_str () + 3);
		if (us == std::string::npos)
			return false;
		dir = normalize (p.substr (us + 1));
		s->hat_dir = (dir == "UP") ? SDL_HAT_UP : (dir == "DOWN") ? SDL_HAT_DOWN :
		             (dir == "LEFT") ? SDL_HAT_LEFT : (dir == "RIGHT") ? SDL_HAT_RIGHT : 0;
		return s->hat_dir != 0;
	}
	return false;
}

std::string
Controls::default_for (const std::string &value, int player, bool game_controller)
{
	std::string out = value, own = "JOY" + std::to_string (player) + "_";
	size_t at = 0;

	if (player <= 0 || player >= MOUSE_PLAYER || game_controller)
		return out;
	while ((at = out.find ("JOY0_", at)) != std::string::npos) {
		out.replace (at, 5, own);
		at += own.size ();
	}
	return out;
}

std::vector<std::string>
Controls::alternatives (const std::string &value)
{
	std::vector<std::string> out;
	size_t start = 0;

	while (start <= value.size ()) {
		size_t comma = value.find (',', start);
		std::string t = trim (value.substr (start, comma == std::string::npos ?
		                                    std::string::npos : comma - start));
		if (!t.empty ())
			out.push_back (t);
		if (comma == std::string::npos)
			break;
		start = comma + 1;
	}
	return out;
}

std::string
Controls::join (const std::vector<std::string> &tokens)
{
	std::string out;
	for (const auto &t : tokens)
		out += (out.empty () ? "" : ", ") + t;
	return out;
}

bool
Controls::owns (int player, const std::string &token)
{
	char joy[16], gc[16];

	if (player < 0)
		return !strncasecmp (token.c_str (), "KEY_", 4);
	if (player >= MOUSE_PLAYER) {
		char mouse[16];

		snprintf (mouse, sizeof (mouse), "MOUSE%d_", player - MOUSE_PLAYER);
		return !strncasecmp (token.c_str (), mouse, strlen (mouse));
	}
	snprintf (joy, sizeof (joy), "JOY%d_", player);
	snprintf (gc, sizeof (gc), "GC%d_", player);
	return !strncasecmp (token.c_str (), joy, strlen (joy)) ||
	       !strncasecmp (token.c_str (), gc, strlen (gc));
}

/****************************************************************************
 The file
****************************************************************************/

Controls &
Controls::get ()
{
	static Controls controls;
	return controls;
}

Controls::Controls () :
	enabled (true),
	capturing (false),
	capture_started (false),
	capture_player (-1),
	capture_kind (CAPTURE_BUTTON)
{
}

/* The file as sections of rows, the lines but those dropped */
static std::vector<std::pair<std::string, std::vector<Controls::Row>>>
parse_ini (const std::string &text)
{
	std::vector<std::pair<std::string, std::vector<Controls::Row>>> out;
	size_t start = 0;

	while (start < text.size ()) {
		size_t end = text.find ('\n', start);
		std::string line = trim (text.substr (start, end == std::string::npos ?
		                                      std::string::npos : end - start));
		start = (end == std::string::npos) ? text.size () : end + 1;
		if (line.empty () || line[0] == ';' || line[0] == '#')
			continue;
		if (line[0] == '[') {
			size_t close = line.find (']');
			out.push_back ({ line.substr (1, close == std::string::npos ? std::string::npos : close - 1), {} });
			continue;
		}
		size_t eq = line.find ('=');
		if (eq == std::string::npos || out.empty ())
			continue;
		out.back ().second.push_back ({ trim (line.substr (0, eq)), trim (line.substr (eq + 1)) });
	}
	return out;
}

void
Controls::load (const char *path, const char *save_to)
{
	base_read = path;
	base_save = save_to ? save_to : path;
	/* The devices' profiles: the shipped ones, the user's beside it */
	DeviceProfiles::get ().load ((std::filesystem::path (base_save).parent_path () / "devices").string ());
	read (path, save_to);
}

std::string
Controls::game_file () const
{
	if (game_name.empty () || base_save.empty ())
		return "";
	return (std::filesystem::path (base_save).parent_path () / "controls" / (game_name + ".ini")).string ();
}

void
Controls::set_game (const char *name)
{
	std::string own;
	std::error_code ec;

	game_name = name ? name : "";
	own = game_file ();
	if (!own.empty () && std::filesystem::exists (own, ec))
		read (own.c_str (), NULL);
	else if (!base_read.empty () && file != base_save)
		read (base_read.c_str (), base_save.c_str ());
}

bool
Controls::save_for_game ()
{
	std::string own = game_file ();
	std::error_code ec;

	if (own.empty ())
		return false;
	std::filesystem::create_directories (std::filesystem::path (own).parent_path (), ec);
	file = own;
	save ();
	HL_PRINT ("controls: %s's own bindings in '%s'", game_name.c_str (), own.c_str ());
	return true;
}

void
Controls::use_common ()
{
	std::string own = game_file ();
	std::error_code ec;

	if (!own.empty ())
		std::filesystem::remove (own, ec);
	if (!base_read.empty ())
		read (base_read.c_str (), base_save.c_str ());
	HL_PRINT ("controls: the common bindings for %s", game_name.c_str ());
}

/* A file of bindings: controls.ini, or a game's own */
void
Controls::read (const char *path, const char *save_to)
{
	auto defaults = parse_ini (default_file ());
	bool created = false, added = false;

	file = path;
	{
		std::ifstream in (file, std::ios::binary);
		if (in) {
			std::string text ((std::istreambuf_iterator<char> (in)), std::istreambuf_iterator<char> ());
			sections = parse_ini (text);
		} else {
			sections = defaults;
			created = true;
		}
	}
	if (save_to)
		file = save_to;

	/* The rows the file has stay as the user left them, older ones too
	 * (an earlier version's file gets no hotkey on its rows: the user
	 * binds them, or deletes the file for the defaults) */
	/* The default lines it lacks: a newer version's actions */
	for (const auto &ds : defaults) {
		auto it = std::find_if (sections.begin (), sections.end (),
		                        [&] (const auto &s) { return !strcasecmp (s.first.c_str (), ds.first.c_str ()); });
		if (it == sections.end ()) {
			sections.push_back (ds);
			added = true;
			continue;
		}
		for (const auto &row : ds.second)
			if (std::none_of (it->second.begin (), it->second.end (),
			                  [&] (const Row &r) { return !strcasecmp (r.key.c_str (), row.key.c_str ()); })) {
				it->second.push_back (row);
				added = true;
			}
	}

	parse_all ();
	open_devices ();
	if (created || added) {
		save ();
		HL_PRINT ("controls: %s %s", file.c_str (), created ? "created" : "completed with the default bindings");
	} else
		HL_PRINT ("controls: the bindings from '%s'", path);
}

void
Controls::save () const
{
	FILE *fp = fopen (file.c_str (), "w");

	if (!fp) {
		HL_ERROR ("controls: cannot write '%s'", file.c_str ());
		return;
	}
	fputs (file_notes, fp);
	for (const auto &s : sections) {
		const char *note = note_of (s.first, NULL);
		fprintf (fp, "\n");
		if (note)
			write_note (fp, note);
		fprintf (fp, "[%s]\n", s.first.c_str ());
		for (const auto &row : s.second) {
			std::string text = note_of (s.first, row.key.c_str ()) ? note_of (s.first, row.key.c_str ()) : "";
			std::string def = default_value (s.first.c_str (), row.key.c_str ());
			/* The default on the note's line when it fits, else below */
			if (!def.empty ()) {
				if (text.empty ())
					text = "Default: " + def;
				else if (text.size () + def.size () + 13 <= 79)
					text += "; default: " + def;
				else
					text += "\nDefault: " + def;
			}
			if (!text.empty ())
				fprintf (fp, "\n");
			write_note (fp, text);
			fprintf (fp, "%s = %s\n", row.key.c_str (), row.value.c_str ());
		}
	}
	fclose (fp);
}

std::vector<Controls::Row>
Controls::rows (const char *section) const
{
	for (const auto &s : sections)
		if (!strcasecmp (s.first.c_str (), section))
			return s.second;
	return {};
}

std::string
Controls::value (const char *section, const char *key) const
{
	for (const auto &s : sections)
		if (!strcasecmp (s.first.c_str (), section))
			for (const auto &row : s.second)
				if (!strcasecmp (row.key.c_str (), key))
					return row.value;
	return "";
}

void
Controls::set_value (const char *section, const char *key, const std::string &val)
{
	auto it = std::find_if (sections.begin (), sections.end (),
	                        [&] (const auto &s) { return !strcasecmp (s.first.c_str (), section); });
	if (it == sections.end ()) {
		sections.push_back ({ section, {} });
		it = sections.end () - 1;
	}
	auto row = std::find_if (it->second.begin (), it->second.end (),
	                         [&] (const Row &r) { return !strcasecmp (r.key.c_str (), key); });
	if (row == it->second.end ())
		it->second.push_back ({ key, val });
	else
		row->value = val;
	parse_all ();
	if (!strcasecmp (section, "ControllerGUIDs"))
		open_devices ();
	save ();
}

std::string
Controls::default_value (const char *section, const char *key) const
{
	for (const auto &s : parse_ini (default_file ()))
		if (!strcasecmp (s.first.c_str (), section))
			for (const auto &row : s.second)
				if (!strcasecmp (row.key.c_str (), key))
					return row.value;
	return "";
}

void
Controls::parse_all ()
{
	for (auto &p : parsed)
		delete p.second;
	parsed.clear ();

	for (const auto &s : sections) {
		if (!strcasecmp (s.first.c_str (), "Config") || !strcasecmp (s.first.c_str (), "ControllerGUIDs"))
			continue;
		for (const auto &row : s.second) {
			Binding *b = new Binding;
			for (const auto &alt : alternatives (row.value)) {
				std::vector<Source> parts;
				size_t start = 0;
				while (start <= alt.size () && parts.size () < 3) {
					size_t plus = alt.find ('+', start);
					Source src;
					std::string part = alt.substr (start, plus == std::string::npos ?
					                               std::string::npos : plus - start);
					if (parse_source (part, &src))
						parts.push_back (src);
					else
						HL_ERROR ("controls: [%s] %s: '%s' not understood",
						          s.first.c_str (), row.key.c_str (), trim (part).c_str ());
					if (plus == std::string::npos)
						break;
					start = plus + 1;
				}
				if (!parts.empty ())
					b->alternatives.push_back (parts);
			}
			parsed[normalize (s.first) + "/" + normalize (row.key)] = b;
		}
	}
}

const Controls::Binding *
Controls::binding (const char *section, const char *key)
{
	auto it = parsed.find (normalize (section) + "/" + normalize (key));
	return (it != parsed.end ()) ? it->second : NULL;
}

void
Controls::close_devices ()
{
	for (auto &p : players) {
		if (p.controller)
			SDL_GameControllerClose ((SDL_GameController *) p.controller);
		else if (p.joystick)
			SDL_JoystickClose ((SDL_Joystick *) p.joystick);
	}
	players.clear ();
}

void
Controls::open_devices ()
{
	int count = SDL_NumJoysticks (), i, p;
	std::vector<bool> taken (count > 0 ? count : 0, false);
	char guid[64];

	close_devices ();
	if (count <= 0)
		return;
	players.assign (count, Player { -1, NULL, NULL, "", "", 0, 0, NULL, 0, 0 });

	/* The players named by their GUID first */
	for (p = 0; p < count; p++) {
		char key[16];
		snprintf (key, sizeof (key), "P%d_GUID", p + 1);
		std::string want = value ("ControllerGUIDs", key);
		if (want.empty ())
			continue;
		for (i = 0; i < count; i++) {
			SDL_JoystickGetGUIDString (SDL_JoystickGetDeviceGUID (i), guid, sizeof (guid));
			if (!taken[i] && !strcasecmp (guid, want.c_str ())) {
				players[p].instance = i;
				taken[i] = true;
				break;
			}
		}
	}
	for (i = 0, p = 0; i < count; i++) {
		if (taken[i])
			continue;
		while (p < count && players[p].instance >= 0)
			p++;
		if (p == count)
			break;
		players[p].instance = i;
		taken[i] = true;
	}

	/* instance holds the device index until opened */
	for (p = 0; p < count; p++) {
		Player &pl = players[p];
		int index = pl.instance;
		if (index < 0)
			continue;
		if (SDL_IsGameController (index)) {
			pl.controller = SDL_GameControllerOpen (index);
			pl.joystick = pl.controller ? SDL_GameControllerGetJoystick ((SDL_GameController *) pl.controller) : NULL;
		}
		if (!pl.joystick)
			pl.joystick = SDL_JoystickOpen (index);
		pl.instance = pl.joystick ? SDL_JoystickInstanceID ((SDL_Joystick *) pl.joystick) : -1;
		pl.name = pl.joystick ? SDL_JoystickName ((SDL_Joystick *) pl.joystick) : "";
		SDL_JoystickGetGUIDString (SDL_JoystickGetDeviceGUID (index), guid, sizeof (guid));
		pl.guid = guid;
		pl.vendor = SDL_JoystickGetDeviceVendor (index);
		pl.product = SDL_JoystickGetDeviceProduct (index);
		HL_PRINT ("controls: player %d = %s (%s, GUID %s, %04X:%04X)", p + 1, pl.name.c_str (),
		          pl.controller ? "game controller" : "joystick", guid, pl.vendor, pl.product);
	}
	match_profiles (true);
}

void
Controls::match_profiles (bool apply)
{
	bool changed = false;

	for (size_t p = 0; p < players.size (); p++) {
		Player &pl = players[p];
		char key[24];

		pl.profile = pl.joystick ? DeviceProfiles::get ().match (pl.name, pl.vendor, pl.product) : NULL;
		if (!apply || !pl.joystick)
			continue;
		/* A device with a profile new on that player: its profile on the
		 * player's bindings, once; one without where one with was: the
		 * defaults back (the other's profile no longer on it) */
		snprintf (key, sizeof (key), "P%d_Profiled", (int) p + 1);
		std::string was = value ("ControllerGUIDs", key);
		if (!strcasecmp (was.c_str (), pl.guid.c_str ()) || (!pl.profile && was.empty ()))
			continue;
		put_device_defaults ((int) p);
		auto it = std::find_if (sections.begin (), sections.end (),
		                        [] (const auto &s) { return !strcasecmp (s.first.c_str (), "ControllerGUIDs"); });
		if (it == sections.end ()) {
			sections.push_back ({ "ControllerGUIDs", {} });
			it = sections.end () - 1;
		}
		auto row = std::find_if (it->second.begin (), it->second.end (),
		                         [&] (const Row &r) { return !strcasecmp (r.key.c_str (), key); });
		if (!pl.profile) {
			if (row != it->second.end ())
				it->second.erase (row);
			HL_PRINT ("controls: player %d's bindings back to the defaults (%s, no profile)", (int) p + 1, pl.name.c_str ());
		} else {
			if (row == it->second.end ())
				it->second.push_back ({ key, pl.guid });
			else
				row->value = pl.guid;
			HL_PRINT ("controls: player %d's bindings from the profile of %s ('%s')", (int) p + 1,
			          pl.profile->name.c_str (), pl.profile->file.c_str ());
		}
		changed = true;
	}
	if (changed) {
		parse_all ();
		save ();
	}
}

/* Player n's inputs in every row replaced by its device's defaults (its
 * profile's, else the rows' own), the others' kept */
void
Controls::put_device_defaults (int player)
{
	const bool gc = players[player].controller != NULL;

	for (auto &s : sections) {
		if (!strcasecmp (s.first.c_str (), "Config") || !strcasecmp (s.first.c_str (), "ControllerGUIDs"))
			continue;
		for (auto &row : s.second) {
			std::vector<std::string> kept;

			for (const auto &alt : alternatives (row.value))
				if (!owns (player, alt))
					kept.push_back (alt);
			for (const auto &alt : alternatives (device_default (s.first.c_str (), row.key.c_str (), player, gc)))
				if (owns (player, alt))
					kept.push_back (alt);
			row.value = join (kept);
		}
	}
}

std::string
Controls::device_default (const char *section, const char *key, int player, bool game_controller) const
{
	if (player >= 0 && player < MOUSE_PLAYER && player < (int) players.size () && players[player].profile)
		return DeviceProfiles::to_player (players[player].profile->value (section, key), player);
	return default_for (default_value (section, key), player, game_controller);
}

std::string
Controls::save_profile (int player)
{
	DeviceProfile p;
	std::string path;

	if (player < 0 || player >= (int) players.size () || !players[player].joystick)
		return "";
	p.name = players[player].name;
	p.vendor = players[player].vendor;
	p.product = players[player].product;
	for (const auto &s : sections) {
		if (!strcasecmp (s.first.c_str (), "Config") || !strcasecmp (s.first.c_str (), "ControllerGUIDs"))
			continue;
		std::vector<std::pair<std::string, std::string>> rows;
		for (const auto &row : s.second) {
			std::vector<std::string> mine;

			for (const auto &alt : alternatives (row.value))
				if (owns (player, alt))
					mine.push_back (alt);
			if (!mine.empty ())
				rows.push_back ({ row.key, DeviceProfiles::from_player (join (mine), player) });
		}
		if (!rows.empty ())
			p.sections.push_back ({ s.first, rows });
	}
	path = DeviceProfiles::get ().save (p);
	/* The profiles read again: each player's found again (this one's own
	 * now, not put on it again) */
	match_profiles (false);
	return path;
}

void
Controls::devices_changed ()
{
	capturing = false;
	open_devices ();
}

std::vector<Controls::Device>
Controls::devices () const
{
	std::vector<Device> out;

	out.push_back ({ -1, false, "" });
	for (size_t p = 0; p < players.size (); p++)
		if (players[p].joystick) {
			const DeviceProfile *profile = players[p].profile;

			out.push_back ({ (int) p, players[p].controller != NULL, players[p].name, players[p].guid,
			                 profile ? profile->name : "", profile ? profile->file : "" });
		}
	const std::vector<std::string> mice = Pointers::names ();
	for (size_t m = 0; m < mice.size (); m++)
		out.push_back ({ MOUSE_PLAYER + (int) m, false, mice[m] });
	return out;
}

/****************************************************************************
 Reading
****************************************************************************/

static bool
keyboard_focus ()
{
	return SDL_GetKeyboardFocus () != NULL;
}

/* An alternative with a game controller's Guide in it: a hotkey */
static bool
is_hotkey (const std::vector<Controls::Source> &alt)
{
	for (const auto &s : alt)
		if (s.kind == SRC_GC_BUTTON && s.index == SDL_CONTROLLER_BUTTON_GUIDE)
			return true;
	return false;
}

/* The player of an SDL joystick instance, -1 none */
int
Controls::player_of (int instance) const
{
	for (size_t p = 0; p < players.size (); p++)
		if (instance >= 0 && players[p].instance == instance)
			return (int) p;
	return -1;
}

bool
Controls::guide_held (int player) const
{
	const Player *p = (player >= 0 && player < (int) players.size ()) ? &players[player] : NULL;

	return p && p->controller &&
	       SDL_GameControllerGetButton ((SDL_GameController *) p->controller, SDL_CONTROLLER_BUTTON_GUIDE);
}

/* The hotkeys' alone, not the game's: a button or the hat of a game
 * controller whose Guide is held, or a button pressed while it was, until
 * let go (Guide let go first, the game would see it pressed) */
bool
Controls::hidden (const Source &s) const
{
	const Player *p;

	if (s.kind != SRC_JOY_BUTTON && s.kind != SRC_JOY_HAT && s.kind != SRC_GC_BUTTON)
		return false;
	if (s.kind == SRC_GC_BUTTON && s.index == SDL_CONTROLLER_BUTTON_GUIDE)
		return false;
	if (s.player < 0 || s.player >= (int) players.size ())
		return false;
	p = &players[s.player];
	if (guide_held (s.player))
		return true;
	if (s.kind == SRC_GC_BUTTON)
		return s.index < 32 && ((p->hidden_gc >> s.index) & 1);
	if (s.kind == SRC_JOY_BUTTON)
		return s.index < 64 && ((p->hidden_joy >> s.index) & 1);
	return false;
}

void
Controls::track (const SDL_Event *event)
{
	int p, button;
	bool down;

	switch (event->type) {
	case SDL_CONTROLLERBUTTONDOWN:
	case SDL_CONTROLLERBUTTONUP:
		p = player_of (event->cbutton.which);
		button = event->cbutton.button;
		down = event->type == SDL_CONTROLLERBUTTONDOWN;
		if (p < 0 || button >= 32 || button == SDL_CONTROLLER_BUTTON_GUIDE)
			return;
		if (down && guide_held (p))
			players[p].hidden_gc |= 1u << button;
		else if (!down)
			players[p].hidden_gc &= ~(1u << button);
		break;
	case SDL_JOYBUTTONDOWN:
	case SDL_JOYBUTTONUP:
		/* Guide's own number among a joystick's buttons is not known:
		 * Guide too, pressed, is hidden as such until let go */
		p = player_of (event->jbutton.which);
		button = event->jbutton.button;
		down = event->type == SDL_JOYBUTTONDOWN;
		if (p < 0 || button >= 64)
			return;
		if (down && guide_held (p))
			players[p].hidden_joy |= 1ull << button;
		else if (!down)
			players[p].hidden_joy &= ~(1ull << button);
		break;
	}
}

double
Controls::steer (double axis, double scale)
{
	double v = axis * scale;
	return (v < -1.0) ? -1.0 : (v > 1.0) ? 1.0 : v;
}

double
Controls::source_axis (const Source &s)
{
	const Player *p = (s.player >= 0 && s.player < (int) players.size ()) ? &players[s.player] : NULL;
	double a = 0.0;

	if (s.kind == SRC_MOUSE_AXIS) {
		Pointers::State m = Pointers::get ((unsigned) s.player);
		a = s.index ? m.y : m.x;
	} else if (s.kind == SRC_JOY_AXIS && p && p->joystick)
		a = SDL_JoystickGetAxis ((SDL_Joystick *) p->joystick, s.index) / 32767.0;
	else if (s.kind == SRC_GC_AXIS && p && p->controller)
		a = SDL_GameControllerGetAxis ((SDL_GameController *) p->controller,
		                               (SDL_GameControllerAxis) s.index) / 32767.0;
	if (a < -1.0)
		a = -1.0;
	return s.inverted ? -a : a;
}

bool
Controls::source_pressed (const Source &s, bool hotkey)
{
	const Player *p = (s.player >= 0 && s.player < (int) players.size ()) ? &players[s.player] : NULL;

	if (!hotkey && hidden (s))
		return false;
	switch (s.kind) {
	case SRC_KEY: {
		int n = 0;
		const Uint8 *keys = SDL_GetKeyboardState (&n);
		/* Alt+Enter is the window's */
		if (s.index == SDL_SCANCODE_RETURN && (SDL_GetModState () & KMOD_ALT))
			return false;
		return (keyboard_focus () && s.index < n && keys[s.index]) ||
		       BackgroundKeys::down ((SDL_Scancode) s.index);
	}
	case SRC_MOUSE_BUTTON:
		return (Pointers::get ((unsigned) s.player).buttons >> s.index) & 1;
	case SRC_MOUSE_OFFSCREEN:
		return Pointers::get ((unsigned) s.player).off_screen;
	case SRC_JOY_BUTTON:
		return p && p->joystick && SDL_JoystickGetButton ((SDL_Joystick *) p->joystick, s.index);
	case SRC_JOY_HAT:
		return p && p->joystick && (SDL_JoystickGetHat ((SDL_Joystick *) p->joystick, s.index) & s.hat_dir);
	case SRC_GC_BUTTON:
		return p && p->controller &&
		       SDL_GameControllerGetButton ((SDL_GameController *) p->controller,
		                                    (SDL_GameControllerButton) s.index);
	default: {
		double a = source_axis (s);
		return (s.part == PART_NEGATIVE || s.part == PART_NEGATIVE_HALF) ? a < -0.5 : a > 0.5;
	}
	}
}

/* A pedal 0..1 from one input: a trigger's own range, an axis from end to
 * end, half an axis from its middle */
double
Controls::source_pedal (const Source &s)
{
	if (s.kind != SRC_JOY_AXIS && s.kind != SRC_GC_AXIS)
		return source_pressed (s) ? 1.0 : 0.0;

	double a = source_axis (s);
	switch (s.part) {
	case PART_POSITIVE_HALF:
		return a > 0 ? a : 0;
	case PART_NEGATIVE_HALF:
		return a < 0 ? -a : 0;
	case PART_POSITIVE:
	case PART_NEGATIVE:
		return source_pressed (s) ? 1.0 : 0.0;
	default:
		if (s.kind == SRC_GC_AXIS && (s.index == SDL_CONTROLLER_AXIS_TRIGGERLEFT ||
		                              s.index == SDL_CONTROLLER_AXIS_TRIGGERRIGHT))
			return a > 0 ? a : 0;
		return (a + 1.0) / 2.0;
	}
}

static double
apply_deadzone (double v, double dz)
{
	double m = fabs (v);
	if (m <= dz)
		return 0.0;
	return (v > 0 ? 1.0 : -1.0) * (m - dz) / (1.0 - dz);
}

/* [Config] <Action>_DeadZone, the action without its P<n>_ */
double
Controls::deadzone (const char *key) const
{
	std::string k = key;
	if (k.size () > 3 && (k[0] == 'P' || k[0] == 'p') && isdigit ((unsigned char) k[1]) && k[2] == '_')
		k.erase (0, 3);
	std::string v = value ("Config", (k + "_DeadZone").c_str ());
	double dz = v.empty () ? 0.0 : atoi (v.c_str ()) / 32767.0;
	return dz < 0 ? 0 : dz > 0.95 ? 0.95 : dz;
}

bool
Controls::pressed (const char *section, const char *key)
{
	const double *h = held_value (section, key);
	if (h)
		return *h >= 0.5;

	const Binding *b = enabled ? binding (section, key) : NULL;

	if (!b)
		return false;
	for (const auto &alt : b->alternatives) {
		bool all = true, hotkey = is_hotkey (alt);
		for (const auto &s : alt)
			all = all && source_pressed (s, hotkey);
		if (all)
			return true;
	}
	return false;
}

/* An axis's value before the event: each axis's last two values, rolled on
 * a new event (the rows asked about one event see the same) */
double
Controls::axis_before (const SDL_Event *event, int player)
{
	bool joy = event->type == SDL_JOYAXISMOTION;
	int axis = joy ? event->jaxis.axis : event->caxis.axis;
	int value = joy ? event->jaxis.value : event->caxis.value;
	AxisMemo &m = axis_memo[(player * 2 + (joy ? 0 : 1)) * 64 + (axis & 63)];

	if (m.stamp != event->common.timestamp || m.value != value) {
		m.before = m.now;
		m.now = value / 32767.0;
		m.stamp = event->common.timestamp;
		m.value = value;
	}
	return m.before;
}

/* A key event's scancode; from its key when it has none (keys sent by
 * another program) */
static int
event_scancode (const SDL_Event *event)
{
	if (event->key.keysym.scancode != SDL_SCANCODE_UNKNOWN)
		return event->key.keysym.scancode;
	return SDL_GetScancodeFromKey (event->key.keysym.sym);
}

bool
Controls::pressed_by (const char *section, const char *key, const SDL_Event *event)
{
	const Binding *b = enabled ? binding (section, key) : NULL;
	int player = -1, which = -1;

	if (!b)
		return false;
	switch (event->type) {
	case SDL_KEYDOWN:
		if (event->key.repeat)
			return false;
		break;
	case SDL_JOYBUTTONDOWN:	which = event->jbutton.which; break;
	case SDL_JOYHATMOTION:	which = event->jhat.which; break;
	case SDL_JOYAXISMOTION:	which = event->jaxis.which; break;
	case SDL_CONTROLLERBUTTONDOWN: which = event->cbutton.which; break;
	case SDL_CONTROLLERAXISMOTION: which = event->caxis.which; break;
	default:
		return false;
	}
	player = player_of (which);

	/* The event's own input is read from the event: SDL may have seen its
	 * release already (a tap within a frame); the others' from their state.
	 * With Guide held, the controller's buttons are the hotkeys' alone */
	for (const auto &alt : b->alternatives) {
		bool mine = false, all = true, hotkey = is_hotkey (alt);
		for (const auto &s : alt) {
			bool hit = false;
			switch (event->type) {
			case SDL_KEYDOWN:
				hit = s.kind == SRC_KEY && s.index == event_scancode (event);
				break;
			case SDL_JOYBUTTONDOWN:
				hit = s.kind == SRC_JOY_BUTTON && s.player == player && s.index == event->jbutton.button;
				break;
			case SDL_JOYHATMOTION:
				hit = s.kind == SRC_JOY_HAT && s.player == player && s.index == event->jhat.hat &&
				      (event->jhat.value & s.hat_dir);
				break;
			case SDL_CONTROLLERBUTTONDOWN:
				hit = s.kind == SRC_GC_BUTTON && s.player == player && s.index == event->cbutton.button;
				break;
			default: {
				/* Half an axis just past its half way */
				bool joy = event->type == SDL_JOYAXISMOTION;
				int axis = joy ? event->jaxis.axis : event->caxis.axis;
				if (s.kind == (joy ? SRC_JOY_AXIS : SRC_GC_AXIS) && s.player == player && s.index == axis &&
				    (s.part == PART_POSITIVE || s.part == PART_NEGATIVE)) {
					double sign = s.inverted ? -1.0 : 1.0;
					double now = (joy ? event->jaxis.value : event->caxis.value) / 32767.0 * sign;
					double before = axis_before (event, player) * sign;
					if (s.part == PART_NEGATIVE)
						hit = now < -0.5 && !(before < -0.5);
					else
						hit = now > 0.5 && !(before > 0.5);
				}
				break;
			}
			}
			if (!hotkey && hidden (s))
				hit = false;
			mine |= hit;
			all = all && (hit || source_pressed (s, hotkey));
		}
		if (mine && all)
			return true;
	}
	return false;
}

int
Controls::holder (const char *section, const char *key)
{
	const Binding *b = enabled ? binding (section, key) : NULL;

	if (!b)
		return NOBODY;
	for (const auto &alt : b->alternatives) {
		bool held = !alt.empty ();

		for (const Source &s : alt)
			held = held && source_pressed (s, is_hotkey (alt));
		if (!held)
			continue;
		switch (alt[0].kind) {
		case SRC_KEY:
			return -1;
		case SRC_MOUSE_AXIS:
		case SRC_MOUSE_BUTTON:
		case SRC_MOUSE_OFFSCREEN:
			return MOUSE_PLAYER + alt[0].player;
		default:
			return alt[0].player;
		}
	}
	return NOBODY;
}

/* From one side of the picture to its middle in some 0.7 s, the stick pushed
 * all the way */
#define AIM_RATE	1.4

double
Controls::aim (const char *section, const char *key)
{
	const double *h = held_value (section, key);
	if (h)
		return std::clamp (*h, -1.0, 1.0);

	const Binding *b = enabled ? binding (section, key) : NULL;
	Aim &a = aims[key];
	Uint64 now = SDL_GetPerformanceCounter ();
	double dt = a.last ? std::min ((double) (now - a.last) / (double) SDL_GetPerformanceFrequency (), 0.05) : 0.0;
	std::string zone_text = value ("Config", "Aim_DeadZone"), speed_text = value ("Config", "Aim_Speed");
	double zone = (zone_text.empty () ? 4000 : atoi (zone_text.c_str ())) / 32767.0;
	double speed = (speed_text.empty () ? 100 : atoi (speed_text.c_str ())) / 100.0;
	double rate = 0.0;

	a.last = now;
	if (b)
		for (const auto &alt : b->alternatives) {
			const Source &s = alt[0];

			if (s.kind == SRC_MOUSE_AXIS) {
				double m = source_axis (s);

				if (a.mouse_seen && fabs (m - a.mouse) > 1e-6)
					a.position = m;
				a.mouse = m;
				a.mouse_seen = true;
			} else if ((s.kind == SRC_JOY_AXIS || s.kind == SRC_GC_AXIS) && s.part == PART_FULL) {
				/* Squared: slowly near the centre, to aim */
				double v = apply_deadzone (source_axis (s), zone);

				v *= fabs (v);
				if (fabs (v) > fabs (rate))
					rate = v;
			} else if (source_pressed (s, is_hotkey (alt)))
				rate = (s.part == PART_NEGATIVE) ? -1.0 : 1.0;
		}
	if (pressed (section, (std::string (key) + "_Left").c_str ()))
		rate = -1.0;
	if (pressed (section, (std::string (key) + "_Right").c_str ()))
		rate = 1.0;
	a.position = std::clamp (a.position + rate * AIM_RATE * speed * dt, -1.0, 1.0);
	return a.position;
}

double
Controls::axis (const char *section, const char *key)
{
	const double *h = held_value (section, key);
	if (h)
		return std::clamp (*h, -1.0, 1.0);

	const Binding *b = enabled ? binding (section, key) : NULL;
	double v = 0.0, dz = deadzone (key);
	bool plus = false, minus = false;
	/* The steering wheel: a wheel's axis goes that much further ([Input]
	 * WHEEL_ROTATION), a game controller's stick its own way */
	double scale = (!strcasecmp (section, "Driving") && !strcasecmp (key, "Steering")) ?
	               Config::get ()->wheel_scale () : 1.0;

	/* The input turned furthest wins; the keys and buttons are ramped */
	if (b)
		for (const auto &alt : b->alternatives) {
			const Source &s = alt[0];
			double a;
			if (s.kind == SRC_MOUSE_AXIS)
				a = source_axis (s);
			else if ((s.kind == SRC_JOY_AXIS || s.kind == SRC_GC_AXIS) && s.part == PART_FULL) {
				a = apply_deadzone (source_axis (s), dz);
				if (s.kind == SRC_JOY_AXIS)
					a = steer (a, scale);
			} else {
				if (source_pressed (s, is_hotkey (alt)))
					(s.part == PART_NEGATIVE ? minus : plus) = true;
				continue;
			}
			if (fabs (a) > fabs (v))
				v = a;
		}
	if (pressed (section, (std::string (key) + "_Left").c_str ()))
		minus = true;
	if (pressed (section, (std::string (key) + "_Right").c_str ()))
		plus = true;

	{
		double k = ramp_keys (section, key, (plus ? 1.0 : 0.0) - (minus ? 1.0 : 0.0));

		if (fabs (k) > fabs (v))
			v = k;
	}
	return v;
}

/* As MAME's keys on an analog control: up to the end in Axis_Key_Ramp ms,
 * back to the middle in Axis_Key_Return when let go, both held, or turned
 * the other way (then on from the middle at the first speed) */
double
Controls::ramp_keys (const char *section, const char *key, double target)
{
	KeyAxis &k = key_axes[normalize (section) + "/" + normalize (key)];
	Uint64 now = SDL_GetPerformanceCounter ();
	double dt = k.last ? std::min ((double) (now - k.last) / (double) SDL_GetPerformanceFrequency (), 0.05) : 0.0;
	std::string ramp_text = value ("Config", "Axis_Key_Ramp"), return_text = value ("Config", "Axis_Key_Return");
	double ramp = (ramp_text.empty () ? 500 : atoi (ramp_text.c_str ())) / 1000.0;
	double back = (return_text.empty () ? 250 : atoi (return_text.c_str ())) / 1000.0;
	auto toward = [] (double from, double to, double step) {
		return from < to ? std::min (from + step, to) : std::max (from - step, to);
	};

	k.last = now;
	if (target == 0.0 || (k.value != 0.0 && (k.value > 0.0) != (target > 0.0)))
		k.value = back > 0.0 ? toward (k.value, 0.0, dt / back) : 0.0;
	else
		k.value = ramp > 0.0 ? toward (k.value, target, dt / ramp) : target;
	return k.value;
}

void
Controls::hold (const char *section, const char *key, double value)
{
	held[normalize (section) + "/" + normalize (key)] = value;
}

void
Controls::release_held (const char *section, const char *key)
{
	if (!key)
		held.clear ();
	else
		held.erase (normalize (section) + "/" + normalize (key));
}

const double *
Controls::held_value (const char *section, const char *key) const
{
	if (held.empty ())
		return NULL;
	auto it = held.find (normalize (section) + "/" + normalize (key));
	return (it == held.end ()) ? NULL : &it->second;
}

double
Controls::pedal (const char *section, const char *key)
{
	const double *h = held_value (section, key);
	if (h)
		return std::clamp (*h, 0.0, 1.0);

	const Binding *b = enabled ? binding (section, key) : NULL;
	bool down = pressed (section, (std::string (key) + "_Digital").c_str ());
	double v = 0.0, dz = deadzone (key);

	if (b)
		for (const auto &alt : b->alternatives) {
			const Source &s = alt[0];
			double p;

			/* A key, a button, half an axis as one: ramped */
			if ((s.kind != SRC_JOY_AXIS && s.kind != SRC_GC_AXIS) ||
			    s.part == PART_POSITIVE || s.part == PART_NEGATIVE) {
				down |= source_pressed (s);
				continue;
			}
			p = apply_deadzone (source_pedal (s), dz);
			if (p > v)
				v = p;
		}
	return std::max (v, ramp_keys (section, key, down ? 1.0 : 0.0));
}

int
Controls::input_state (const std::string &token, bool *on, int *raw)
{
	std::vector<Source> parts;
	size_t start = 0;

	*on = false;
	*raw = 0;
	while (start <= token.size ()) {
		size_t plus = token.find ('+', start);
		Source s;
		if (parse_source (token.substr (start, plus == std::string::npos ?
		                                std::string::npos : plus - start), &s))
			parts.push_back (s);
		if (plus == std::string::npos)
			break;
		start = plus + 1;
	}
	if (parts.empty ())
		return 0;

	const Source &s = parts[0];
	if (s.kind == SRC_MOUSE_AXIS) {
		*raw = (int) lround (source_axis (s) * 32767.0);
		return 2;
	}
	if (s.kind != SRC_KEY && s.kind != SRC_MOUSE_BUTTON && s.kind != SRC_MOUSE_OFFSCREEN) {
		const Player *p = (s.player < (int) players.size ()) ? &players[s.player] : NULL;
		bool gc = s.kind == SRC_GC_AXIS || s.kind == SRC_GC_BUTTON;
		if (!p || !(gc ? p->controller : p->joystick))
			return 0;
	}
	if (parts.size () == 1 && (s.kind == SRC_JOY_AXIS || s.kind == SRC_GC_AXIS) && s.part != PART_POSITIVE &&
	    s.part != PART_NEGATIVE) {
		*raw = (int) lround (source_axis (s) * 32767.0);
		return 2;
	}
	*on = true;
	for (const auto &part : parts)
		*on = *on && source_pressed (part, is_hotkey (parts));
	return 1;
}

/****************************************************************************
 Capture
****************************************************************************/

void
Controls::capture (int player, CaptureKind kind)
{
	capturing = true;
	capture_started = false;
	capture_player = player;
	capture_kind = kind;
	capture_found.clear ();
}

/* KEY_<name> of a key, "" for none */
static std::string
key_token (int scancode)
{
	std::string name = SDL_GetKeyName (SDL_GetKeyFromScancode ((SDL_Scancode) scancode)), out;

	/* A plus would be a combination's (KEY_Keypad+): Plus */
	for (char c : name)
		if (c == '+')
			out += "Plus";
		else if (c != ' ')
			out += c;
	return out.empty () ? "" : "KEY_" + out;
}

void
Controls::capture_event (const SDL_Event *event)
{
	char found[64];
	int sc;

	if (!capturing || !capture_started || !capture_found.empty ())
		return;
	switch (event->type) {
	case SDL_KEYDOWN:
		sc = event_scancode (event);
		/* Escape cancels, Tab is the menu's */
		if (capture_player < 0 && !event->key.repeat &&
		    sc != SDL_SCANCODE_ESCAPE && sc != SDL_SCANCODE_TAB)
			capture_found = key_token (sc);
		break;
	case SDL_JOYBUTTONDOWN:
		/* With Guide held, the game controller's event names the hotkey */
		if (capture_player >= 0 && capture_player < (int) players.size () &&
		    players[capture_player].instance == event->jbutton.which && capture_kind == CAPTURE_BUTTON &&
		    !guide_held (capture_player)) {
			snprintf (found, sizeof (found), "JOY%d_BUTTON_%d", capture_player, event->jbutton.button);
			capture_found = found;
		}
		break;
	case SDL_CONTROLLERBUTTONDOWN:
		/* Guide held and another button: a hotkey */
		if (capture_player >= 0 && capture_player < (int) players.size () &&
		    players[capture_player].instance == event->cbutton.which && capture_kind == CAPTURE_BUTTON &&
		    event->cbutton.button != SDL_CONTROLLER_BUTTON_GUIDE && guide_held (capture_player)) {
			const char *name = SDL_GameControllerGetStringForButton ((SDL_GameControllerButton) event->cbutton.button);
			std::string upper = name ? name : "";
			std::transform (upper.begin (), upper.end (), upper.begin (), ::toupper);
			if (upper.empty ())
				break;
			snprintf (found, sizeof (found), "GC%d_BUTTON_GUIDE + GC%d_BUTTON_%s",
			          capture_player, capture_player, upper.c_str ());
			capture_found = found;
		}
		break;
	}
}

/* A mouse's or a light gun's: a button pressed, for a switch; for an axis,
 * the way it moved the most */
bool
Controls::capture_mouse (std::string &token)
{
	static const char *const buttons[Pointers::BUTTONS] = { "LEFT", "RIGHT", "MIDDLE", "X1", "X2" };
	unsigned n = (unsigned) (capture_player - MOUSE_PLAYER), b;
	Pointers::State now = Pointers::get (n);
	char found[64] = "";

	if (!capture_started) {
		capture_started = true;
		mouse_buttons = now.buttons;
		mouse_x = now.x;
		mouse_y = now.y;
		return false;
	}
	if (capture_kind == CAPTURE_BUTTON) {
		for (b = 0; b < Pointers::BUTTONS && !found[0]; b++)
			if ((now.buttons & ~mouse_buttons) >> b & 1)
				snprintf (found, sizeof (found), "MOUSE%u_BUTTON_%s", n, buttons[b]);
		mouse_buttons = now.buttons;
	} else {
		double dx = fabs (now.x - mouse_x), dy = fabs (now.y - mouse_y);

		if (std::max (dx, dy) > 0.15)
			snprintf (found, sizeof (found), "MOUSE%u_%c", n, dx > dy ? 'X' : 'Y');
	}
	if (!found[0])
		return false;
	token = found;
	capturing = false;
	HL_PRINT ("controls: captured %s", found);
	return true;
}

bool
Controls::capture_step (std::string &token)
{
	static const char *dirs[4] = { "UP", "RIGHT", "DOWN", "LEFT" };
	char found[64] = "";
	int n = 0, p, i;
	const Uint8 *keys = SDL_GetKeyboardState (&n);

	if (!capturing)
		return false;
	if (capture_player >= MOUSE_PLAYER)
		return capture_mouse (token);

	/* The state at the start: only a change counts (a pedal held, an
	 * axis off centre are no input) */
	if (!capture_started) {
		capture_started = true;
		base_keys.assign (keys, keys + n);
		base_axes.assign (players.size (), {});
		base_buttons.assign (players.size (), {});
		base_hats.assign (players.size (), {});
		for (p = 0; p < (int) players.size (); p++) {
			SDL_Joystick *j = (SDL_Joystick *) players[p].joystick;
			if (!j)
				continue;
			for (i = 0; i < SDL_JoystickNumAxes (j); i++)
				base_axes[p].push_back (SDL_JoystickGetAxis (j, i) / 32767.0);
			for (i = 0; i < SDL_JoystickNumButtons (j); i++)
				base_buttons[p].push_back (SDL_JoystickGetButton (j, i));
			for (i = 0; i < SDL_JoystickNumHats (j); i++)
				base_hats[p].push_back (SDL_JoystickGetHat (j, i));
		}
		return false;
	}

	/* A press seen by its event (let go within the frame), else a change
	 * of state */
	if (!capture_found.empty ())
		snprintf (found, sizeof (found), "%s", capture_found.c_str ());
	if (capture_player < 0 && keyboard_focus () && !found[0]) {
		for (i = 1; i < n && i < (int) base_keys.size () && !found[0]; i++) {
			/* Escape cancels, Tab is the menu's */
			if (i == SDL_SCANCODE_ESCAPE || i == SDL_SCANCODE_TAB)
				continue;
			if (keys[i] && !base_keys[i])
				snprintf (found, sizeof (found), "%s", key_token (i).c_str ());
			if (!keys[i])
				base_keys[i] = 0;
		}
	}

	/* Not while Guide is held: a hotkey, which its event names */
	p = capture_player;
	if (p >= 0 && p < (int) players.size () && players[p].joystick && !found[0] && !guide_held (p)) {
		SDL_Joystick *j = (SDL_Joystick *) players[p].joystick;
		for (i = 0; i < SDL_JoystickNumButtons (j) && i < (int) base_buttons[p].size () && !found[0]; i++)
			if (SDL_JoystickGetButton (j, i) && !base_buttons[p][i])
				snprintf (found, sizeof (found), "JOY%d_BUTTON_%d", p, i);
		for (i = 0; i < SDL_JoystickNumHats (j) && i < (int) base_hats[p].size () && !found[0]; i++) {
			int now = SDL_JoystickGetHat (j, i) & ~base_hats[p][i];
			for (int d = 0; d < 4 && !found[0]; d++)
				if (now & (1 << d))
					snprintf (found, sizeof (found), "JOY%d_HAT%d_%s", p, i, dirs[d]);
		}
		for (i = 0; i < SDL_JoystickNumAxes (j) && i < (int) base_axes[p].size () && !found[0]; i++) {
			double a0 = base_axes[p][i], a1 = SDL_JoystickGetAxis (j, i) / 32767.0;
			const char *suffix;
			if (fabs (a1 - a0) < 0.5)
				continue;
			if (capture_kind == CAPTURE_STEERING)
				/* Turned to the left: SDL's left is negative */
				suffix = (a1 < a0) ? "" : "_INVERTED";
			else if (capture_kind == CAPTURE_PEDAL)
				/* At rest near an end: the whole axis; in the middle (the
				 * BFF's and vJoy's pedals): the half it went through */
				suffix = (fabs (a0) > 0.8) ? ((a0 > 0) ? "_INVERTED" : "") :
				         ((a1 > a0) ? "_POSITIVE_SIDE" : "_NEGATIVE_SIDE");
			else
				suffix = (a1 > a0) ? "_POSITIVE" : "_NEGATIVE";
			snprintf (found, sizeof (found), "JOY%d_AXIS_%d%s", p, i, suffix);
		}
	}

	if (!found[0])
		return false;
	token = found;
	capturing = false;
	HL_PRINT ("controls: captured %s", found);
	return true;
}

/****************************************************************************
 Names
****************************************************************************/

static std::string
axis_suffix (const std::string &s, const char *(*tr) (const char *))
{
	if (!strcasecmp (s.c_str (), "_POSITIVE"))
		return " +";
	if (!strcasecmp (s.c_str (), "_NEGATIVE"))
		return " -";
	if (!strcasecmp (s.c_str (), "_POSITIVE_HALF") || !strcasecmp (s.c_str (), "_NEGATIVE_HALF"))
		return std::string (s[1] == 'P' || s[1] == 'p' ? " +" : " -") + tr (" (half)");
	if (!strcasecmp (s.c_str (), "_POSITIVE_SIDE") || !strcasecmp (s.c_str (), "_NEGATIVE_SIDE"))
		return std::string (s[1] == 'P' || s[1] == 'p' ? " +" : " -") + tr (" (pedal)");
	if (!strcasecmp (s.c_str (), "_INVERTED"))
		return tr (" (inverted)");
	return s;
}

std::string
Controls::describe (const std::string &token, const char *(*tr) (const char *), bool buttons_from_one)
{
	char out[160], name[32];
	int device = 0, number = 0, length = 0;

	if (token.find ('+') != std::string::npos) {
		std::string all;
		size_t start = 0;
		while (start <= token.size ()) {
			size_t plus = token.find ('+', start);
			std::string part = trim (token.substr (start, plus == std::string::npos ?
			                                       std::string::npos : plus - start));
			all += (all.empty () ? "" : " + ") + describe (part, tr, buttons_from_one);
			if (plus == std::string::npos)
				break;
			start = plus + 1;
		}
		return all;
	}

	const char *t = token.c_str ();
	if (!strncasecmp (t, "KEY_", 4))
		return token.substr (4);
	if (sscanf (t, "MOUSE%d_BUTTON_%31s", &device, name) == 2)
		return !strcasecmp (name, "LEFT") ? tr ("Left button") : !strcasecmp (name, "RIGHT") ? tr ("Right button") :
		       !strcasecmp (name, "MIDDLE") ? tr ("Middle button") : !strcasecmp (name, "X1") ? tr ("Side button 1") :
		       tr ("Side button 2");
	if (sscanf (t, "MOUSE%d_%31s", &device, name) == 2) {
		std::string rest (name);
		std::string inverted = ends_with (rest, "_INVERTED") ? std::string (" ") + tr ("inverted") : "";

		if (!strncasecmp (name, "OFFSCREEN", 9))
			return tr ("Off the screen");
		return std::string (toupper ((unsigned char) name[0]) == 'X' ? tr ("Left and right") : tr ("Up and down")) + inverted;
	}
	if (sscanf (t, "JOY%d_BUTTON_%d%n", &device, &number, &length) == 2 && !t[length]) {
		/* Only the name: the file keeps SDL's number */
		snprintf (out, sizeof (out), tr ("Button %d"), number + (buttons_from_one ? 1 : 0));
		return out;
	}
	if (sscanf (t, "JOY%d_AXIS_%d%n", &device, &number, &length) == 2) {
		snprintf (out, sizeof (out), tr ("Axis %d"), number);
		return out + axis_suffix (t + length, tr);
	}
	if (sscanf (t, "JOY%d_HAT%d_%31s", &device, &number, name) == 3) {
		const char *dir = !strcasecmp (name, "UP") ? tr ("up") : !strcasecmp (name, "DOWN") ? tr ("down") :
		                  !strcasecmp (name, "LEFT") ? tr ("left") : tr ("right");
		snprintf (out, sizeof (out), tr ("Hat %d"), number);
		return std::string (out) + " " + dir;
	}
	if (sscanf (t, "GC%d_BUTTON_%31s", &device, name) == 2)
		return name;
	if (sscanf (t, "GC%d_AXIS_%31[^_]%n", &device, name, &length) == 2)
		return name + axis_suffix (t + length, tr);
	return token;
}

} /* namespace hl */
