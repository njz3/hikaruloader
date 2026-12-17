/*
 * Hikaruloader (formerly Valkyrie)
 * Copyright (C) 2026, Benjamin Maurin (njz3)
 *
 * Derived from src/vk/main.c, Copyright (C) 2011, Stefano Teso.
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

#ifndef __HL_EMULATOR_H__
#define __HL_EMULATOR_H__

#include <map>
#include <string>

#include "hl/core.h"
#include "hl/games.h"
#include "hl/machine.h"

namespace hl {

/* The program's exit codes, one a kind of failure, for the scripts that start
 * it (README, "Command line"). 3 is not ours to give: it is what abort ()
 * leaves on Windows, after HL_ABORT's "FATAL" in the log */
enum ExitCode {
	EXIT_DONE = 0,		/* ended as asked: quit, -h, --version, -L... */
	EXIT_COMMAND_LINE = 1,	/* an option unknown, without its value, wrong */
	EXIT_UNKNOWN_GAME = 2,	/* -r's set is not in data/games.json */
	EXIT_FATAL = 3,		/* HL_ABORT, abort () */
	EXIT_GAME_FILES = 4,	/* the game's files not found or not readable */
	EXIT_MACHINE = 5,	/* its machine did not start, or is not emulated */
	EXIT_GAME_LIST = 6,	/* data/games.json not read */
	EXIT_WINDOW = 7,	/* no window: SDL, OpenGL */
	EXIT_SHELL = 8,		/* the Lua shell (-s, -x, init.lua, agent) */
	EXIT_STATE = 9,		/* -l's state not loaded, in agent mode */
	EXIT_STOPPED = 10,	/* the game was stopped by an emulation error at the end */
};

class Shell;
class Agent;
class Audio;

/* The emulator: the game list, the game and the machine running it, and
 * the main loop, with its pause and frame rate limiter; and what steps it:
 * the Lua shell, the agent. */
class Emulator {
public:
	/* What stopped a frame */
	enum Stop {
		STOP_NONE,
		/* A CPU reached one of its breakpoints */
		STOP_BREAK,
		/* HL_ABORT, recovered (the shell is open): the machine stays as
		 * the abort left it */
		STOP_ABORT
	};

	Emulator ();
	/* Deletes the agent, the shell, the machine, then the game and the
	 * game list */
	~Emulator ();

	Emulator (const Emulator &) = delete;
	Emulator &operator= (const Emulator &) = delete;

	/* data/games.json (Valkyrie's vk-games.json), looked for beside the
	 * program (base) first */
	bool	 load_game_list (const char *base);

	/* Loads the game named name from the settings' games folders (those
	 * the picker's settings may have changed), or the one the picker
	 * returns when name is empty; back to the picker when it cannot be
	 * loaded. False when the player quits, or the named game fails. */
	bool	 load_game (const char *name, const char *log_path);
	/* Why load_game () failed: an ExitCode, EXIT_DONE when the player
	 * quit the picker */
	int	 load_error = 0;
	/* The screens of the game running, 0 without one */
	static int game_screens ();
	/* The game running has a stick whose up and down can be inverted */
	static bool game_has_stick ();
	/* The game running has its screens' views measured (MULTI_SCREEN_VIEW) */
	static bool game_has_views ();
	/* The game running runs on a deluxe cabinet too (NAOMI_BOARDS): its own
	 * cabinet's boards, the deluxe one's and its monitors; false when not */
	static bool game_cabinets (int *own_boards, int *deluxe_boards, int *deluxe_screens);
	/* Frees the machine and its game, for the picker's next one */
	void	 unload_game ();

	/* The save states of F4 and F1: NUM_STATE_SLOTS files in turn,
	 * <game>-0.hlstate the latest and <game>-4.hlstate the oldest (hl::Paths:
	 * in the write directory's <game>/); a <game>.hlstate of an older version
	 * is the latest until the next save. Saving always makes a new latest;
	 * loading takes state_slot, then back to the latest */
	enum { NUM_STATE_SLOTS = 5 };
	int	 load_or_save_state (bool load);
	/* The state F1 will load: one newer (-1) or older (+1), in a circle */
	void	 select_state (int delta);

	/* What to write over the game about the states, for ui_overlay (any
	 * thread); a state chosen other than the latest stays written */
	enum StateMessage {
		STATE_NO_MESSAGE, STATE_SELECTED, STATE_EMPTY, STATE_LOADED,
		STATE_LOAD_FAILED, STATE_SAVED, STATE_SAVE_FAILED
	};
	struct StateNotice {
		StateMessage	 message;
		unsigned	 slot;
		int		 age_seconds;
	};
	static StateNotice state_notice ();

	/* Loading a state clears an abort */
	int	 load_state (const char *path);
	int	 save_state (const char *path);
	/* Clears an abort too */
	void	 reset (ResetType type);

	/* Opens the Lua shell, listening on 127.0.0.1:port (not at all when
	 * 0); with a port, aborts stop the machine, not the program */
	bool	 open_shell (unsigned port);
	/* The agent on stdin and stdout, paused: frames run on its commands;
	 * aborts stop the machine, not the program. Needs the shell */
	void	 open_agent ();

	/* Runs until the player quits, or for num_frames when > 0 */
	void	 run (int num_frames);
	/* One frame of the machine, drawn and presented; a breakpoint or a
	 * recovered abort pauses the emulator, stop_message says which */
	Stop	 run_frame ();
	/* HR_HASH=<file>: the machine's memories hashed after each frame;
	 * HR_HASH_BLOCKS=<frame>[,<frame>...]: their 64 KB blocks too there */
	void	 write_hashes ();
	/* Runs frames now, paused or not, from the breakpoints the CPUs
	 * stopped at; stops after the frame where one reaches a breakpoint or
	 * aborts. Returns the frames run, or -1 when the machine has aborted */
	int	 step (int frames);
	/* Unpauses, from the breakpoints the CPUs stopped at; false when the
	 * machine has aborted */
	bool	 resume ();
	/* An abort recovered outside a frame, in a shell command */
	void	 aborted (const char *what);

	/* Saves a state every `every` frames (never when 0) in dir, as
	 * <game>-<frame>.hlstate, keeping the last `keep` ones */
	void	 set_snapshots (unsigned every, unsigned keep, const char *dir);
	/* Goes to frame target: from the last snapshot before it (or from a
	 * hard reset), running the frames up to it. False when a breakpoint
	 * or an abort stopped it on the way */
	bool	 seek (uint64_t target);

	bool		 paused;
	/* The state F1 loads, 0 the latest */
	unsigned	 state_slot = 0;
	/* The machine aborted: it runs again once reset, or a state loaded */
	bool		 crashed;
	/* emu.quit () */
	bool		 quit;
	/* The game came from the picker; Escape left it for the picker */
	bool		 from_picker;
	bool		 back_to_picker;
	/* In run_frame (), its hooks included; and the machine running in it,
	 * when the shell's commands that run the machine cannot */
	bool		 in_frame;
	bool		 in_machine;
	/* What stopped the last frame, and how: "break: ..." or "abort: ..." */
	Stop		 last_stop;
	char		 stop_message[1024];
	/* The snapshots: their frames, and files */
	unsigned	 snapshot_every;
	unsigned	 snapshot_keep;
	std::string	 snapshot_dir;
	std::map<uint64_t, std::string> snapshots;
	GameList	*game_list;
	Game		*game;
	Machine		*mach;
	Shell		*shell;
	Agent		*agent;
	/* The machine's sound, played after each frame */
	Audio		*audio;

private:
	/* True when the player quits */
	bool	 process_events ();
	void	 limit_frame_rate ();
	Machine	*create_machine ();
	void	 take_snapshot ();

	Uint64	 next_frame;
	char	 rom_name[64];
	/* The settings' CPU core the machine's CPUs were told of; -1: not
	 * yet (a new machine) */
	int	 cpu_core = -1;
	/* Likewise, the settings' memory access */
	int	 memory_access = -1;
};

} /* namespace hl */

#endif /* __HL_EMULATOR_H__ */
