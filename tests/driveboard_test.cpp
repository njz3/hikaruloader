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

/* The simulated EPR-20512 drive board's tests: its start-up, how it takes
 * the commands, the torques it writes to the servo board, its replies; then
 * the torque's swings told apart from its force (DriveBoard::find_swing),
 * on EPR-19338A's road effects as its Z80 writes them. Run by ctest, or
 * alone: driveboardtest. */

#include <math.h>
#include <stdio.h>

#include <algorithm>
#include <vector>

#include "hl/driveboard.h"
#include "hl/ffb.h"
#include "hl/config.h"
#include "hl/machine.h"

static int failures, checks;

#define CHECK(name_, got_, want_) \
	do { \
		unsigned g_ = (unsigned) (got_), w_ = (unsigned) (want_); \
		checks++; \
		if (g_ != w_) { \
			failures++; \
			fprintf (stderr, "FAIL %s: %s = %X, expected %X\n", name_, #got_, g_, w_); \
		} \
	} while (0)

/* The servo board: what was written, the last value of each register */
class TestServo : public hl::DriveBoardProgram::Servo {
public:
	std::vector<std::pair<uint8_t, uint8_t>> writes;
	uint8_t reg[256];

	TestServo () { memset (reg, 0, sizeof (reg)); }
	void servo_write (uint8_t r, uint8_t v) override
	{
		writes.push_back ({ r, v });
		reg[r] = v;
	}
};

/* 128 NMIs of EPR-19338A's road effects 01, 04, 05 (swings of some 21, 27
 * and 12 Hz), 06 (8.6 Hz: slow enough for a force a frame) and 02 (a bump:
 * a torque of one NMI at 00, then a ramp), the wheel at its centre, as its
 * Z80 writes them to the servo board's FE (tests/driveboard_z80_test.cpp,
 * DRIVEBOARD_LIST) */
static const uint8_t effect_01[128] = {
	0x82, 0x81, 0x81, 0x80, 0x80, 0x7F, 0x7F, 0x7E, 0x7E, 0x7D, 0x7D, 0x7D, 0x7C, 0x7C, 0x7C, 0x7C,
	0x7C, 0x7D, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x7F, 0x7F, 0x7F, 0x7F, 0x80, 0x80,
	0x80, 0x80, 0x81, 0x81, 0x81, 0x81, 0x82, 0x82, 0x82, 0x83, 0x83, 0x83, 0x83, 0x83, 0x83, 0x83,
	0x83, 0x83, 0x80, 0x8A, 0x89, 0x86, 0x83, 0x7E, 0x7B, 0x77, 0x76, 0x78, 0x79, 0x7B, 0x7E, 0x82,
	0x85, 0x88, 0x89, 0x87, 0x87, 0x85, 0x83, 0x81, 0x7E, 0x7B, 0x79, 0x78, 0x79, 0x7A, 0x7B, 0x7C,
	0x7E, 0x80, 0x82, 0x84, 0x85, 0x87, 0x87, 0x85, 0x85, 0x85, 0x84, 0x82, 0x81, 0x80, 0x7E, 0x7D,
	0x7B, 0x7A, 0x7A, 0x7A, 0x7C, 0x7C, 0x7C, 0x7D, 0x7E, 0x7F, 0x80, 0x81, 0x82, 0x83, 0x84, 0x84,
	0x85, 0x85, 0x85, 0x83, 0x83, 0x83, 0x83, 0x82, 0x82, 0x81, 0x81, 0x80, 0x7F, 0x7F, 0x7E, 0x7D,
};
static const uint8_t effect_04[128] = {
	0x82, 0x81, 0x80, 0x7E, 0x7D, 0x7B, 0x79, 0x78, 0x77, 0x77, 0x77, 0x77, 0x78, 0x79, 0x79, 0x7A,
	0x7C, 0x7D, 0x7F, 0x80, 0x81, 0x81, 0x81, 0x81, 0x80, 0x7F, 0x7E, 0x7D, 0x7B, 0x7A, 0x78, 0x77,
	0x76, 0x75, 0x75, 0x75, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7B, 0x7C, 0x7E, 0x7F, 0x80, 0x80, 0x80,
	0x80, 0x80, 0x7E, 0x7B, 0x78, 0x76, 0x75, 0x75, 0x77, 0x79, 0x7C, 0x7F, 0x81, 0x81, 0x80, 0x7D,
	0x7A, 0x79, 0x77, 0x77, 0x78, 0x7B, 0x7E, 0x81, 0x83, 0x84, 0x84, 0x82, 0x80, 0x7D, 0x7B, 0x7A,
	0x7B, 0x7D, 0x7F, 0x83, 0x86, 0x87, 0x87, 0x87, 0x84, 0x81, 0x80, 0x7E, 0x7E, 0x7F, 0x82, 0x85,
	0x88, 0x8A, 0x8A, 0x8B, 0x89, 0x86, 0x83, 0x81, 0x80, 0x80, 0x82, 0x84, 0x87, 0x8A, 0x8B, 0x8B,
	0x8A, 0x87, 0x84, 0x82, 0x80, 0x80, 0x81, 0x83, 0x86, 0x89, 0x8B, 0x8A, 0x8A, 0x88, 0x85, 0x82,
};
static const uint8_t effect_05[128] = {
	0x7A, 0x7A, 0x7A, 0x7A, 0x7A, 0x7A, 0x7A, 0x7A, 0x7A, 0x7B, 0x7C, 0x7C, 0x7D, 0x7E, 0x7F, 0x80,
	0x80, 0x81, 0x82, 0x82, 0x83, 0x84, 0x84, 0x85, 0x85, 0x85, 0x85, 0x85, 0x85, 0x85, 0x85, 0x85,
	0x84, 0x84, 0x83, 0x83, 0x82, 0x81, 0x80, 0x80, 0x7F, 0x7E, 0x7D, 0x7D, 0x7C, 0x7B, 0x7B, 0x7A,
	0x7A, 0x7A, 0x7A, 0x7A, 0x7A, 0x7A, 0x7A, 0x7A, 0x7B, 0x7B, 0x7C, 0x7C, 0x7D, 0x7E, 0x7F, 0x80,
	0x80, 0x80, 0x81, 0x82, 0x83, 0x84, 0x84, 0x85, 0x85, 0x85, 0x85, 0x85, 0x85, 0x85, 0x84, 0x83,
	0x83, 0x82, 0x81, 0x80, 0x80, 0x7F, 0x7E, 0x7D, 0x7C, 0x7B, 0x7B, 0x7A, 0x7A, 0x7A, 0x7A, 0x7A,
	0x7A, 0x7A, 0x7B, 0x7B, 0x7C, 0x7D, 0x7E, 0x7F, 0x80, 0x80, 0x81, 0x82, 0x83, 0x83, 0x84, 0x85,
	0x85, 0x85, 0x85, 0x85, 0x85, 0x85, 0x85, 0x85, 0x84, 0x83, 0x83, 0x82, 0x81, 0x80, 0x80, 0x7E,
};
static const uint8_t effect_06[128] = {
	0x8A, 0x8B, 0x8C, 0x8D, 0x8D, 0x8E, 0x8F, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90,
	0x90, 0x90, 0x8F, 0x8F, 0x8E, 0x8D, 0x8D, 0x8B, 0x8B, 0x8B, 0x8A, 0x89, 0x88, 0x88, 0x87, 0x87,
	0x87, 0x86, 0x86, 0x86, 0x86, 0x86, 0x86, 0x86, 0x86, 0x86, 0x86, 0x87, 0x87, 0x88, 0x89, 0x89,
	0x8A, 0x8B, 0x8B, 0x8C, 0x8D, 0x8E, 0x8E, 0x90, 0x90, 0x90, 0x91, 0x91, 0x91, 0x91, 0x91, 0x91,
	0x91, 0x91, 0x91, 0x91, 0x90, 0x90, 0x90, 0x8F, 0x8F, 0x8E, 0x8D, 0x8D, 0x8C, 0x8B, 0x8A, 0x8A,
	0x89, 0x88, 0x88, 0x87, 0x87, 0x87, 0x87, 0x87, 0x87, 0x87, 0x87, 0x87, 0x87, 0x88, 0x88, 0x89,
	0x8A, 0x8A, 0x8B, 0x8C, 0x8C, 0x8D, 0x8E, 0x8F, 0x8F, 0x90, 0x91, 0x91, 0x93, 0x93, 0x93, 0x93,
	0x93, 0x93, 0x93, 0x93, 0x93, 0x93, 0x92, 0x91, 0x91, 0x90, 0x90, 0x8F, 0x8E, 0x8E, 0x8D, 0x8C,
};
static const uint8_t effect_02[128] = {
	0x00, 0x76, 0x76, 0x76, 0x76, 0x76, 0x76, 0x77, 0x78, 0x78, 0x79, 0x7A, 0x7A, 0x7B, 0x7C, 0x7D,
	0x7D, 0x7E, 0x7F, 0x80, 0x81, 0x82, 0x82, 0x83, 0x84, 0x85, 0x85, 0x86, 0x87, 0x87, 0x88, 0x88,
	0x89, 0x89, 0x89, 0x89, 0x89, 0x8A, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80,
	0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80,
	0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80,
	0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80,
	0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80,
	0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80,
};

/* A swing found, its frequency and half amplitude in their ranges */
static void
check_swing (const char *name, const uint8_t *s, unsigned n, bool want, float lo_hz = 0, float hi_hz = 0,
             float lo_amp = 0, float hi_amp = 0)
{
	hl::DriveBoard::Swing swing = {};
	bool found = hl::DriveBoard::find_swing (s, n, swing);
	char what[96];

	snprintf (what, sizeof (what), "%s: a swing", name);
	CHECK (what, found, want);
	if (!found || !want)
		return;
	float hz = hl::DriveBoard::NMI_HZ / swing.period;
	snprintf (what, sizeof (what), "%s: %.1f Hz", name, hz);
	CHECK (what, hz >= lo_hz && hz <= hi_hz, 1);
	snprintf (what, sizeof (what), "%s: %.1f steps", name, swing.amplitude);
	CHECK (what, swing.amplitude >= lo_amp && swing.amplitude <= hi_amp, 1);
	snprintf (what, sizeof (what), "%s: the mean %.1f", name, swing.mean);
	CHECK (what, swing.mean > 0x78 && swing.mean < 0x88, 1);
}

static void
test_swings ()
{
	uint8_t s[128];
	unsigned i;

	check_swing ("road effect 01", effect_01, 128, true, 15, 30, 7, 12);
	check_swing ("road effect 04", effect_04, 128, true, 15, 35, 6, 11);
	check_swing ("road effect 05", effect_05, 128, true, 10, 15, 4, 8);
	check_swing ("road effect 06, slow", effect_06, 128, false);
	check_swing ("road effect 02, a bump", effect_02, 128, false);
	for (i = 0; i < 128; i++)
		s[i] = (uint8_t) lrintf (128 + 8 * sinf (2 * 3.14159265f * 20 * i / 500));
	check_swing ("a sine of 20 Hz", s, 128, true, 19, 21, 7, 9);
	check_swing ("too few samples", s, 100, false);
	for (i = 0; i < 128; i++)
		s[i] = 0x80;
	check_swing ("no torque", s, 128, false);
	for (i = 0; i < 128; i++)
		s[i] = i < 60 ? 0x80 : 0x6B;
	check_swing ("a push", s, 128, false);
	for (i = 0; i < 128; i++)
		s[i] = (i / 30) % 2 ? 0x6B : 0x80;
	check_swing ("pushes every 60 ms", s, 128, false);
	for (i = 0; i < 128; i++)
		s[i] = (uint8_t) (0x70 + i / 8);
	check_swing ("a ramp", s, 128, false);
	for (i = 0; i < 128; i++)
		s[i] = (i / 9) % 2 ? 0x83 : 0x80;
	check_swing ("a force a frame, 3 steps", s, 128, false);
	for (i = 0; i < 128; i++)
		s[i] = (i / 35) % 2 ? 0x99 : 0x67;
	check_swing ("a shake of 5A 6A", s, 128, false);
}

/* Jambo! Safari's board simulated: the registers EPR-19338A writes */
static void
jambo (hl::DriveBoardJambo &b, TestServo &sv, uint8_t command, unsigned nmis, std::vector<uint8_t> *fe = NULL)
{
	for (unsigned i = 0; i < nmis; i++) {
		size_t before = sv.writes.size ();
		b.nmi (command, 0x80, sv);
		if (fe)
			for (size_t k = before; k < sv.writes.size (); k++)
				if (sv.writes[k].first == 0xFE)
					fe->push_back (sv.writes[k].second);
	}
}

static void
test_jambo ()
{
	hl::DriveBoardJambo b (NULL);
	TestServo sv;
	std::vector<uint8_t> fe;
	hl::DriveBoard::Swing swing = {};

	jambo (b, sv, 0xC1, 4);
	CHECK ("jambo C1: the motor free", sv.reg[0xFF], 0xFF);
	jambo (b, sv, 0xC7, 4);
	CHECK ("jambo C7: the gain", sv.reg[0xFB], 0xFF);
	CHECK ("jambo C7: the spring 0's FC", sv.reg[0xFC], 0x2C);
	CHECK ("jambo C7: its FD", sv.reg[0xFD], 0x24);
	CHECK ("jambo C7: no torque", sv.reg[0xFE], 0x80);
	jambo (b, sv, 0x25, 4);
	CHECK ("jambo 25: FB", sv.reg[0xFB], 0xAF);
	jambo (b, sv, 0x20, 4);
	CHECK ("jambo 20: FB", sv.reg[0xFB], 0x87);
	jambo (b, sv, 0x11, 4);
	CHECK ("jambo 11: FC", sv.reg[0xFC], 0x34);
	CHECK ("jambo 11: FD", sv.reg[0xFD], 0x25);
	jambo (b, sv, 0x17, 4);
	CHECK ("jambo 17: FC", sv.reg[0xFC], 0x64);
	CHECK ("jambo 17: FD", sv.reg[0xFD], 0x4A);
	jambo (b, sv, 0x54, 4);
	CHECK ("jambo 54: a push right", sv.reg[0xFE], 0x63);
	CHECK ("jambo 54: FD 00", sv.reg[0xFD], 0x00);
	jambo (b, sv, 0x64, 4);
	CHECK ("jambo 64: a push left", sv.reg[0xFE], 0x9D);
	jambo (b, sv, 0x01, 10);
	CHECK ("jambo 01 pushed: no road effect", sv.reg[0xFE], 0x9D);
	jambo (b, sv, 0x10, 4);
	CHECK ("jambo 10: the push ended, the road effect on again", sv.reg[0xFE] != 0x9D, 1);
	jambo (b, sv, 0x01, 200, &fe);
	CHECK ("jambo 01: a swing", hl::DriveBoard::find_swing (fe.data () + fe.size () - 128, 128, swing), 1);
	CHECK ("jambo 01: some 21 Hz", swing.period >= 20 && swing.period <= 28, 1);
	fe.clear ();
	jambo (b, sv, 0x02, 300, &fe);
	CHECK ("jambo 02: a bump at the end of the scale", std::count (fe.begin (), fe.end (), 0x00) >= 1, 1);
	jambo (b, sv, 0x00, 4);
	CHECK ("jambo 00: no road effect", sv.reg[0xFE], 0x80);
	jambo (b, sv, 0x9C, 4);
	CHECK ("jambo 9C: the motor idle", sv.reg[0xFF], 0xFF);
	sv.reg[0xFC] = 0;
	jambo (b, sv, 0x9C, 40);
	CHECK ("jambo 9C: then the spring", sv.reg[0xFC], 0x2C);
	jambo (b, sv, 0xCA, 4);
	jambo (b, sv, 0x81, 4);
	CHECK ("jambo test 81: a roll right", sv.reg[0xFE], 0x69);
	jambo (b, sv, 0x82, 4);
	CHECK ("jambo test 82: a roll left", sv.reg[0xFE], 0x97);
	jambo (b, sv, 0x80, 4);
	CHECK ("jambo test 80: stopped", sv.reg[0xFE], 0x80);
}

/* The servo board's own vibration (3x): EPR-19338A's writes, as its Z80 makes
 * them in Supermodel's journal (E8 09 AA 0B for 31), and the strength
 * DriveBoard takes from them, through the board's frames */
class TestMachine : public hl::Machine {
public:
	TestMachine () : hl::Machine (NULL) {}
	int run_frame () override { return 0; }
	const char *debug_string () override { return "driveboardtest"; }
};

static void
frames (TestMachine &m, hl::DriveBoard &d, uint8_t command, unsigned n)
{
	for (unsigned i = 0; i < n; i++) {
		m.frame++;
		d.write (command);
	}
}

/* The FC writes alone (the program writes FE at each NMI too) */
static void
fc_only (TestServo &sv)
{
	sv.writes.erase (std::remove_if (sv.writes.begin (), sv.writes.end (),
	                                 [] (const std::pair<uint8_t, uint8_t> &w) { return w.first != 0xFC; }),
	                 sv.writes.end ());
}

static void
test_servo_vibration ()
{
	hl::DriveBoardJambo b (NULL);
	TestServo sv;

	jambo (b, sv, 0xC7, 4);
	sv.writes.clear ();
	jambo (b, sv, 0x31, 4);
	fc_only (sv);
	CHECK ("31: four FC writes", sv.writes.size (), 4);
	if (sv.writes.size () == 4) {
		CHECK ("31: FC 0", sv.writes[0].second, 0xE8);
		CHECK ("31: FC 1", sv.writes[1].second, 0x09);
		CHECK ("31: FC 2", sv.writes[2].second, 0xAA);
		CHECK ("31: FC 3", sv.writes[3].second, 0x0B);
	}
	sv.writes.clear ();
	jambo (b, sv, 0x38, 4);
	fc_only (sv);
	CHECK ("38: FC 0 to 3", sv.writes.size () == 4 && sv.writes[0].second == 0x08 &&
	       sv.writes[1].second == 0x19 && sv.writes[2].second == 0xEA && sv.writes[3].second == 0x0B, 1);

	/* The machine deletes its devices, the board among them. No device
	 * of this PC's takes the forces: one of no such name asked for */
	snprintf (hl::Config::get ()->ffb_device, sizeof (hl::Config::get ()->ffb_device), "driveboardtest: none");
	TestMachine m;
	hl::DriveBoard &d = *new hl::DriveBoard (&m, new hl::DriveBoardJambo (&m));
	frames (m, d, 0xC7, 4);
	CHECK ("C7: no vibration", d.shake_strength, 0);
	frames (m, d, 0x31, 4);
	CHECK ("31: 6 %", d.shake_strength, 0x0F);
	frames (m, d, 0x38, 4);
	CHECK ("38: the 8th step", d.shake_strength, 0x7F);
	frames (m, d, 0x3F, 4);
	CHECK ("3F: 94 %", d.shake_strength, 0xEF);
	frames (m, d, 0x30, 4);
	CHECK ("30: stopped", d.shake_strength, 0);
	frames (m, d, 0x3F, 4);
	frames (m, d, 0xC7, 4);
	CHECK ("a mode's FC 0A 0B: stopped", d.shake_strength, 0);
}

static hl::DriveBoardSr2 *board;
static TestServo *servo;

static void
run (uint8_t command, unsigned nmis, uint8_t wheel = 0x80)
{
	while (nmis--)
		board->nmi (command, wheel, *servo);
}

/* Through the start-up, to the main loop */
static void
start (void)
{
	board->reset ();
	run (0xFF, 4000 + 3 * 500);
}

/* SDL's main, through hl/core.h */
/* A board's force as the wheel is told it (ForceFeedback::board): twice, up
 * to 0.8; over it rounded off, below the full scale, the order kept */
static void
test_board_forces ()
{
	float last = 0.0f;
	bool rising = true;

	CHECK ("board: 0", hl::ForceFeedback::board (0.0f) == 0.0f, 1);
	CHECK ("board: 0.2 twice", fabsf (hl::ForceFeedback::board (0.2f) - 0.4f) < 1e-6f, 1);
	CHECK ("board: 0.4 twice", fabsf (hl::ForceFeedback::board (0.4f) - 0.8f) < 1e-6f, 1);
	CHECK ("board: -0.3, the other way", fabsf (hl::ForceFeedback::board (-0.3f) + 0.6f) < 1e-6f, 1);
	CHECK ("board: 1 under the full scale", hl::ForceFeedback::board (1.0f) < 1.0f, 1);
	CHECK ("board: 1 near it", hl::ForceFeedback::board (1.0f) > 0.999f, 1);
	CHECK ("board: 0.5 rounded off", fabsf (hl::ForceFeedback::board (0.5f) - 0.926424f) < 1e-4f, 1);
	for (int i = 1; i <= 1000; i++) {
		float f = hl::ForceFeedback::board (i / 1000.0f);

		rising = rising && f > last;
		last = f;
	}
	CHECK ("board: always rising", rising, 1);
}

int
main (int argc, char **argv)
{
	(void) argc;
	(void) argv;
	board = new hl::DriveBoardSr2 ();
	servo = new TestServo ();

	/* The start-up's replies and lengths */
	board->reset ();
	run (0xFF, 1);
	CHECK ("set-up", board->reply (), 0xCF);
	CHECK ("set-up: the servo board idle", servo->reg[0xFF], 0xFF);
	run (0xFF, 3998);
	CHECK ("8 s of CF", board->reply (), 0xCF);
	run (0xFF, 1);
	CHECK ("then CE", board->reply (), 0xCE);
	/* The cockpit's centre in CE, the wheel's in CD */
	run (0x70, 500);
	CHECK ("then CD", board->reply (), 0xCD);
	run (0x78, 499);
	CHECK ("1 s of CD", board->reply (), 0xCD);
	run (0x78, 1);
	CHECK ("then CC, ready", board->reply (), 0xCC);
	run (0xB1, 500);
	CHECK ("then the status", board->reply (), 0x07);
	CHECK ("the motor free", servo->reg[0xFF], 0xFF);
	run (0xD3, 4);
	CHECK ("D3: the wheel's centre", board->reply (), 0x78);
	run (0xD4, 4);
	CHECK ("D4: the cockpit's centre", board->reply (), 0x70);

	/* A command counts at 4 NMIs */
	start ();
	run (0xF5, 3);
	CHECK ("3 NMIs: not yet", board->reply (), 0x07);
	run (0xF5, 1);
	CHECK ("4 NMIs: the echo", board->reply (), 0xF5);
	run (0xD1, 4);
	CHECK ("D1: DIP 1, the strength's row 4", board->reply (), 0xEF);
	run (0xD5, 4, 0x9A);
	CHECK ("D5: the wheel", board->reply (), 0x9A);
	run (0xD0, 4);
	CHECK ("D0: the status", board->reply (), 0x07);

	/* The torques, in a game only */
	start ();
	servo->writes.clear ();
	run (0x20, 4);
	CHECK ("a torque outside a game: nothing", servo->writes.size (), 0);
	run (0xC7, 4);
	CHECK ("C7: the strength's FD", servo->reg[0xFD], 0x31);
	CHECK ("C7: the strength's FC", servo->reg[0xFC], 0x2C);
	CHECK ("C7: the gain", servo->reg[0xFB], 0xFF);
	run (0x10, 4);
	CHECK ("10: left, FE 90", servo->reg[0xFE], 0x90);
	CHECK ("a torque's FD 11", servo->reg[0xFD], 0x11);
	run (0x3F, 4);
	CHECK ("3F: FE BF", servo->reg[0xFE], 0xBF);
	run (0x45, 4);
	CHECK ("45: right, FE 7B", servo->reg[0xFE], 0x7B);
	servo->writes.clear ();
	run (0x45, 40);
	CHECK ("the same torque again: nothing more", servo->writes.size (), 0);
	CHECK ("held", servo->reg[0xFE], 0x7B);
	/* Too short a command: not taken */
	run (0x30, 2);
	run (0x45, 10);
	CHECK ("a command of 2 NMIs: lost", servo->writes.size (), 0);

	/* Attract: the motor free; C2's shake, then FE 80 held */
	run (0xC1, 4);
	CHECK ("C1: the motor free", servo->reg[0xFF], 0xFF);
	servo->writes.clear ();
	run (0xC2, 4);
	run (0xC2, 300);
	CHECK ("C2: a torque an NMI", servo->writes.size (), 300);
	CHECK ("then FE 80", servo->reg[0xFE], 0x80);
	run (0x10, 4);
	CHECK ("a torque in attract: nothing", servo->reg[0xFE], 0x80);

	/* The test: CA, then 81 / 82 */
	run (0xCA, 4);
	run (0x81, 4);
	CHECK ("test 81: a push right", servo->reg[0xFE], 0x69);
	run (0x82, 4);
	CHECK ("test 82: a push left", servo->reg[0xFE], 0x97);

	/* CB: the start-up again from CE */
	run (0xCB, 4);
	CHECK ("CB: CE again", board->reply (), 0xCE);
	run (0xCB, 1000);
	CHECK ("then CC", board->reply (), 0xCC);

	delete board;
	delete servo;
	test_swings ();
	test_jambo ();
	test_servo_vibration ();
	test_board_forces ();
	printf ("driveboardtest: %d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
