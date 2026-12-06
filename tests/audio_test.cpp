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

/* The sound output's tests: the resampler (its latency, its error on a
 * sine, its continuity when the ratio changes), the rate control against
 * a simulated sound card, whose clock drifts from the frame limiter's, and
 * the peak limiter. Run by ctest, or alone: audiotest; audiotest WAV GAIN
 * gives a game's sound (HR_WAV) the limiter at that gain, its peaks said */

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "hl/audio.h"

static int failures, checks;

#define CHECK(name_, ok_, fmt_, ...) \
	do { \
		checks++; \
		if (!(ok_)) { \
			failures++; \
			fprintf (stderr, "FAIL %s: " fmt_ "\n", name_, ##__VA_ARGS__); \
		} \
	} while (0)

static const double PI = 3.14159265358979323846;
static const unsigned IN_RATE = 44100, FRAME = 735;

/* A frame of a sine, both channels, from input sample `at` */
static void
sine_frame (std::vector<int16_t> &v, size_t at, double hz, double amp)
{
	v.resize (FRAME * 2);
	for (size_t i = 0; i < FRAME; i++) {
		double x = amp * sin (2.0 * PI * hz * (double) (at + i) / IN_RATE);
		v[2 * i] = v[2 * i + 1] = (int16_t) lrint (x);
	}
}

/* At ratio 1, the input two samples late, exactly */
static void
test_identity ()
{
	hl::Resampler rs;
	std::vector<int16_t> in;
	std::vector<float> out;
	size_t i, bad = 0;

	rs.reset (2);
	for (i = 0; i < 20; i++) {
		sine_frame (in, i * FRAME, 997.0, 20000.0);
		rs.run (in.data (), FRAME, 1.0, out);
	}
	CHECK ("identity count", out.size () == 20 * FRAME * 2, "%zu", out.size () / 2);
	for (i = 2; i < out.size () / 2; i++) {
		double want = lrint (20000.0 * sin (2.0 * PI * 997.0 * (double) (i - 2) / IN_RATE));
		if (out[2 * i] != (float) want || out[2 * i + 1] != (float) want)
			bad++;
	}
	CHECK ("identity values", bad == 0, "%zu samples differ", bad);
}

/* Varying ratios, a frame each, around 48 kHz: each output against the
 * sine at its own position (tracked here as the resampler does). Returns
 * the error's level under the sine, in dB */
static double
sine_error (double hz, const std::vector<double> &ratios)
{
	hl::Resampler rs;
	std::vector<int16_t> in;
	std::vector<float> out;
	double pos = 1.0, err = 0.0, sig = 0.0;
	size_t n = 0, f;

	rs.reset (2);
	for (f = 0; f < ratios.size (); f++) {
		double step = 1.0 / ratios[f];

		out.clear ();
		sine_frame (in, f * FRAME, hz, 16000.0);
		rs.run (in.data (), FRAME, ratios[f], out);
		for (size_t k = 0; k < out.size () / 2; k++) {
			/* pos counts from the history's first: 3 before the frame */
			double t = (double) (f * FRAME) + pos - 3.0;
			double want = 16000.0 * sin (2.0 * PI * hz * t / IN_RATE);

			if (t > 4.0) {
				err += (out[2 * k] - want) * (out[2 * k] - want);
				sig += want * want;
				n++;
			}
			pos += step;
		}
		pos -= FRAME;
	}
	return (n && sig > 0.0) ? 10.0 * log10 (err / sig) : 0.0;
}

static void
test_sine ()
{
	std::vector<double> fixed (200, 48000.0 / IN_RATE), wobbly;
	double e;

	for (size_t i = 0; i < 200; i++)
		wobbly.push_back (48000.0 / IN_RATE * (1.0 + 0.005 * ((i % 3) - 1.0)));
	e = sine_error (1000.0, fixed);
	printf ("  1 kHz to 48 kHz: error %.1f dB\n", e);
	CHECK ("1 kHz to 48 kHz", e < -60.0, "error %.1f dB", e);
	e = sine_error (5000.0, fixed);
	printf ("  5 kHz to 48 kHz: error %.1f dB\n", e);
	CHECK ("5 kHz to 48 kHz", e < -38.0, "error %.1f dB", e);
	e = sine_error (1000.0, wobbly);
	printf ("  1 kHz, ratio changing each frame: error %.1f dB\n", e);
	CHECK ("1 kHz, ratio changing each frame", e < -60.0, "error %.1f dB", e);
}

/* The output's queue in time: the frames come every 1 / fps seconds (plus
 * the limiter's jitter) and are resampled as Audio::play does; the card
 * takes card frames each card / (rate * (1 + drift)) seconds (512, fewer for
 * a short latency, as Audio::open asks). Ten minutes: after the first
 * seconds, it never runs dry nor overflows, and the queue stays near its
 * target, the latency */
static void
test_rate (const char *name, unsigned out_rate, double fps, double drift, double jitter,
           double latency = 0.05, double card = 512.0)
{
	hl::Resampler rs;
	hl::AudioRate rate;
	std::vector<int16_t> in (FRAME * 2, 0);
	std::vector<float> out;
	const double lead = latency * out_rate, max = 4.0 * lead;
	double queued = lead, next_pull = card / (out_rate * (1.0 + drift));
	double lo = 1e9, hi = 0.0;
	unsigned dry = 0, dropped = 0, f, frames = (unsigned) (600 * fps);
	unsigned seed = 12345;

	rs.reset (2);
	rate.reset (lead);
	for (f = 0; f < frames; f++) {
		double now, nominal, ratio;

		/* The limiter's wake-up, a few ms off */
		seed = seed * 1103515245u + 12345u;
		now = (f + 1) / fps + jitter * (((seed >> 16) & 0x7FFF) / 32767.0 - 0.5);
		while (next_pull <= now) {
			if (queued < card) {
				dry++;
				queued = lead;
				rate.level = lead;
			} else
				queued -= card;
			next_pull += card / (out_rate * (1.0 + drift));
		}
		if (queued > max) {
			dropped++;
			continue;
		}
		nominal = (double) out_rate / (FRAME * fps);
		ratio = rate.update (queued, nominal);
		out.clear ();
		rs.run (in.data (), FRAME, ratio, out);
		queued += out.size () / 2;
		if (f > 10 * fps) {
			lo = (queued < lo) ? queued : lo;
			hi = (queued > hi) ? queued : hi;
		}
	}
	printf ("  %s: queue %.1f-%.1f ms (target %.0f)\n", name, 1000.0 * lo / out_rate, 1000.0 * hi / out_rate, 1000.0 * lead / out_rate);
	CHECK (name, dry == 0 && dropped == 0 && lo > 0.2 * lead && hi < 3.0 * lead,
	       "dry %u, dropped %u, queue %.0f-%.0f (target %.0f)", dry, dropped, lo, hi, lead);
}

/* The peak limiter, stereo at 48 kHz, on a 1 kHz sine of amp (both
 * channels, the right at half): the frames out, the look-ahead's delay
 * dropped */
static std::vector<float>
limit_sine (hl::PeakLimiter &lim, double amp, size_t frames, double from = 0.0, double to = -1.0)
{
	std::vector<float> out;
	float frame[2];

	for (size_t i = 0; i < frames; i++) {
		double t = (double) i / 48000.0;
		double a = (t >= from && (to < 0.0 || t < to)) ? amp : amp / 8.0;
		float x = (float) (a * sin (2.0 * PI * 1000.0 * t));

		frame[0] = x;
		frame[1] = x * 0.5f;
		lim.run (frame);
		out.push_back (frame[0]);
		out.push_back (frame[1]);
	}
	return out;
}

/* Under the ceiling, the input as it was, the look-ahead later; over it,
 * never past the ceiling, the channels' ratio kept; the gain back up after
 * a burst */
static void
test_limiter (void)
{
	hl::PeakLimiter lim;
	const unsigned delay = 96;	/* 2 ms at 48 kHz */
	std::vector<float> out;
	float worst = 0.0f, ratio_err = 0.0f;
	bool same = true;

	lim.reset (2, 48000);
	out = limit_sine (lim, 20000.0, 48000);
	for (size_t i = delay; i < 48000; i++) {
		float x = (float) (20000.0 * sin (2.0 * PI * 1000.0 * (double) (i - delay) / 48000.0));

		if (fabsf (out[2 * i] - x) > 0.01f || fabsf (out[2 * i + 1] - 0.5f * x) > 0.01f)
			same = false;
	}
	CHECK ("limiter: quiet", same && lim.limited == 0, "%llu frames limited under the ceiling",
	       (unsigned long long) lim.limited);

	/* Four times full scale for 0.5 s, then quiet */
	lim.reset (2, 48000);
	out = limit_sine (lim, 4.0 * 32767.0, 96000, 0.25, 0.75);
	for (size_t i = 0; i < 96000; i++) {
		worst = std::max (worst, fabsf (out[2 * i]));
		if (fabsf (out[2 * i]) > 100.0f)
			ratio_err = std::max (ratio_err, fabsf (out[2 * i + 1] / out[2 * i] - 0.5f));
	}
	CHECK ("limiter: ceiling", worst <= hl::PeakLimiter::CEILING * 1.01f, "peak %.0f over %.0f", worst,
	       hl::PeakLimiter::CEILING);
	CHECK ("limiter: linked", ratio_err < 0.001f, "the channels' ratio off by %f", ratio_err);
	/* 0.75 s on, quiet (1/8 of 4 FS, under the ceiling): 1 s later, the
	 * gain back to some 1 */
	float late = 0.0f;
	for (size_t i = 94000; i < 96000; i++)
		late = std::max (late, fabsf (out[2 * i]));
	CHECK ("limiter: release", late > 0.98f * (float) (4.0 * 32767.0 / 8.0), "the quiet part at %.0f", late);
	CHECK ("limiter: lowest", lim.lowest > 0.2f && lim.lowest < 0.3f, "lowest gain %f", lim.lowest);
}

/* audiotest WAV GAIN: the game's sound (16-bit PCM, HR_WAV) at GAIN through
 * the limiter, as Audio::play gives it (a 4-channel's rear folded at -3 dB):
 * its peaks before and after, the frames limited */
static int
limit_wav (const char *path, double gain)
{
	FILE *fp = fopen (path, "rb");
	unsigned char h[44];
	std::vector<int16_t> pcm;
	unsigned channels, rate;
	hl::PeakLimiter lim;
	double before = 0.0, after = 0.0;
	size_t frames, i, over_before = 0, over_after = 0, under1 = 0, under3 = 0, under6 = 0;

	if (!fp || fread (h, 1, 44, fp) != 44 || memcmp (h, "RIFF", 4) || memcmp (h + 36, "data", 4)) {
		fprintf (stderr, "audiotest: %s: not a WAV as HR_WAV writes it\n", path);
		return 2;
	}
	channels = h[22] | (h[23] << 8);
	rate = h[24] | (h[25] << 8) | (h[26] << 16) | ((unsigned) h[27] << 24);
	for (int16_t s; fread (&s, 2, 1, fp) == 1;)
		pcm.push_back (s);
	fclose (fp);
	frames = pcm.size () / channels;
	lim.reset (2, rate);
	for (i = 0; i < frames; i++) {
		const int16_t *in = &pcm[i * channels];
		float frame[2];

		frame[0] = (float) (in[0] * gain);
		frame[1] = (float) (in[channels > 1 ? 1 : 0] * gain);
		if (channels >= 4) {
			frame[0] += (float) (in[2] * gain * 0.70710678);
			frame[1] += (float) (in[3] * gain * 0.70710678);
		}
		before = std::max (before, (double) std::max (fabsf (frame[0]), fabsf (frame[1])));
		if (std::max (fabsf (frame[0]), fabsf (frame[1])) > 32767.0f)
			over_before++;
		lim.run (frame);
		under1 += lim.level () < 0.8913f;
		under3 += lim.level () < 0.7079f;
		under6 += lim.level () < 0.5012f;
		after = std::max (after, (double) std::max (fabsf (frame[0]), fabsf (frame[1])));
		if (std::max (fabsf (frame[0]), fabsf (frame[1])) > 32767.0f)
			over_after++;
	}
	const double all = (double) std::max<size_t> (frames, 1);

	printf ("%s x%.2f: %zu frames, peak %.1f %% (%zu over full scale) -> %.1f %% (%zu over); the gain "
	        "under -1 dB %.2f %% of the time, -3 dB %.2f %%, -6 dB %.2f %%, %.1f dB at the most\n",
	        path, gain, frames, 100.0 * before / 32767.0, over_before, 100.0 * after / 32767.0, over_after,
	        100.0 * under1 / all, 100.0 * under3 / all, 100.0 * under6 / all, 20.0 * log10 ((double) lim.lowest));
	return 0;
}

/* SDL's main, through hl/core.h */
int
main (int argc, char **argv)
{
	if (argc == 3)
		return limit_wav (argv[1], atof (argv[2]));

	test_identity ();
	test_sine ();
	test_limiter ();
	test_rate ("48 kHz, 60 fps", 48000, 60.0, 0.0, 0.004);
	test_rate ("48 kHz, card 0.3 % fast", 48000, 60.0, 0.003, 0.004);
	test_rate ("48 kHz, card 0.3 % slow", 48000, 60.0, -0.003, 0.004);
	test_rate ("44.1 kHz, card 0.1 % fast", 44100, 60.0, 0.001, 0.004);
	test_rate ("96 kHz, limiter at 57.5 fps", 96000, 57.5, 0.0, 0.004);
	test_rate ("48 kHz, 30 ms, card 0.3 % fast", 48000, 60.0, 0.003, 0.004, 0.030, 256.0);
	test_rate ("48 kHz, 20 ms, card 0.3 % slow", 48000, 60.0, -0.003, 0.004, 0.020, 128.0);
	test_rate ("48 kHz, 200 ms, card 0.3 % fast", 48000, 60.0, 0.003, 0.004, 0.200, 512.0);
	printf ("audiotest: %d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
