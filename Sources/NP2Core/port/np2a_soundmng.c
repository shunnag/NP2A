/*
 * NP2A port layer: sound manager.
 *
 * How samples move: the core mixes into its own stream buffer; it renders the
 * samples up to the current CPU clock whenever a sound chip register changes
 * (sound_sync) and hands out one buffer of "samples" frames per
 * sound_pcmlock() call. After each emulated frame the facade calls
 * np2a_sound_drain() on the emulation thread with the CPU clocks that frame
 * took; it works out how many output frames that time is worth and takes that
 * many from the core in chunks of NP2A_SOUND_CHUNK frames, converts them to
 * signed 16-bit stereo and puts them into a single-producer single-consumer
 * ring. The audio thread only reads the ring (np2a_audio_pull), so it never
 * touches core state and never blocks.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#define NP2A_PORT_SOURCE 1
#include <compiler.h>
#include "np2a_port.h"

#include <stdatomic.h>

#include <pccore.h>
#include <sound/sound.h>
#include <soundmng.h>
#if defined(NP2A_RS)
#include "../rs/rs_display.h"
#endif

/* Frames per sound_pcmlock() chunk: small, so that the queue is topped up in
   fine steps (about 5.8 ms at 44.1 kHz). */
#define NP2A_SOUND_CHUNK	256

/* Ring capacity in stereo frames; a power of two. 32768 frames is 0.74 s at
   44.1 kHz and 0.17 s at 192 kHz. */
#define NP2A_RING_FRAMES	32768u

static int16_t s_ring[NP2A_RING_FRAMES * 2];
static _Atomic size_t s_write;	/* frames written since init (producer) */
static _Atomic size_t s_read;	/* frames read since init (consumer) */
/* Frames before this one were discarded (producer, np2a_sound_discard). The
   consumer skips to it when it is ahead of s_read, by at most the ring's
   capacity; the producer only ever moves it to its own s_write, so it stays
   within reach of s_read until the consumer passes it. */
static _Atomic size_t s_discard;
/* One writer (core), one observer (render callback). An epoch also covers
   both transitions happening between two consecutive audio callbacks. */
static _Atomic uint32_t s_output_epoch;
static uint64_t s_skipped;
static _Atomic UINT32 s_rate;

static UINT s_chunk;
static UINT64 s_owed_rem;	/* remainder of (clocks * rate) / realclock */
static UINT32 s_owed;		/* frames owed to the queue */
static BOOL s_reverse;
/* The port's streams are in the core's table: cleared by every restart of
   the stream (sound_create() and sound_reset() call soundmng_create() and
   soundmng_reset() before they empty the table; sound_destroy() calls
   soundmng_destroy()). */
static BOOL s_host_streams_bound;
/* Frames the drain took from the core since the stream last restarted
   (whether or not push() kept them), for the MIDI liveness check. */
static UINT32 s_drained;

UINT soundmng_create(UINT rate, UINT ms)
{
	(void)ms;
	s_chunk = NP2A_SOUND_CHUNK;
	s_owed = 0;
	s_owed_rem = 0;
	s_host_streams_bound = FALSE;
	s_drained = 0;
	atomic_store_explicit(&s_rate, (UINT32)rate, memory_order_release);
	np2a_midi_stream_created(rate);
	return s_chunk;
}

void soundmng_destroy(void)
{
	atomic_store_explicit(&s_rate, 0, memory_order_release);
	s_chunk = 0;
	s_host_streams_bound = FALSE;
	s_drained = 0;
	np2a_midi_stream_destroyed();
}

void soundmng_reset(void)
{
	s_owed = 0;
	s_owed_rem = 0;
	s_host_streams_bound = FALSE;
	s_drained = 0;
	np2a_midi_stream_restarted();
}

/*
 * The port's own sound sources: the MIDI ports' synthesizers
 * (np2a_midi_bind_streams). They are registered here and nowhere else, after
 * the core's sources, so MIDI is always last in the core's table. The table
 * silently drops any stream beyond its size (STREAM_CBMAX in sound/sound.c):
 * 32 with Patches/NP2kai/0003, which every configuration fits (20 at most
 * for PX2 without fmgen and all MIDI ports, plus one for RS-Mix). Upstream's
 * 16 left MIDI out on PX2 and on the 86 + 118 + SB16 without fmgen. Should a
 * combination of sound boards ever fill it, the stream that is dropped is
 * MIDI, on every path alike, never a source of the emulated machine (the
 * MIDI status reports it as dropped).
 */
void np2a_sound_bind_host_streams(void)
{
	if (s_host_streams_bound || (s_chunk == 0)) {
		return;
	}
	s_host_streams_bound = TRUE;
#if defined(NP2A_RS)
	rs_mix_bind();
#endif
	np2a_midi_bind_streams();
}

UINT32 np2a_sound_stream_frames(void)
{
	return s_drained;
}

UINT32 np2a_sound_liveness_frames(void)
{
	const UINT32 rate = atomic_load_explicit(&s_rate, memory_order_relaxed);
	if ((rate == 0) || (s_chunk == 0)) {
		return 0;
	}
	/* The stream buffer holds a chunk and the reserve (sound_create); the
	   chip writes of a frame can fill all of it before the drain binds, and
	   sound_pcmlock() renders only once more than the reserve is free. */
	return 2 * (s_chunk + rate * SOUNDRESERVE / 1000);
}

void soundmng_play(void)
{
}

void soundmng_stop(void)
{
}

void soundmng_sync(void)
{
}

void soundmng_setreverse(BOOL reverse)
{
	s_reverse = reverse;
}

/* Sampled drive and relay sounds (seek noise) are not supported yet. */
BRESULT soundmng_pcmplay(UINT num, BOOL loop)
{
	(void)num;
	(void)loop;
	return FAILURE;
}

void soundmng_pcmstop(UINT num)
{
	(void)num;
}

/* ---- ring --------------------------------------------------------------- */

static int16_t saturate(SINT32 v)
{
	if (v > 32767) {
		return 32767;
	}
	if (v < -32768) {
		return -32768;
	}
	return (int16_t)v;
}

/* Producer side. Drops the chunk if the ring is full. */
static void push(const SINT32 *pcm, UINT frames)
{
	size_t w = atomic_load_explicit(&s_write, memory_order_relaxed);
	size_t r = atomic_load_explicit(&s_read, memory_order_acquire);
	UINT i;

	if ((NP2A_RING_FRAMES - (w - r)) < frames) {
		return;
	}
	for (i = 0; i < frames; i++) {
		size_t pos = ((w + i) & (NP2A_RING_FRAMES - 1)) * 2;
		int16_t l = saturate(pcm[i * 2 + 0]);
		int16_t rr = saturate(pcm[i * 2 + 1]);
		s_ring[pos + 0] = s_reverse ? rr : l;
		s_ring[pos + 1] = s_reverse ? l : rr;
	}
	atomic_store_explicit(&s_write, w + frames, memory_order_release);
}

void np2a_sound_init(void)
{
	/* np2a_initialize() must not run concurrently with np2a_audio_pull(). */
	atomic_store_explicit(&s_write, 0, memory_order_relaxed);
	atomic_store_explicit(&s_read, 0, memory_order_relaxed);
	atomic_store_explicit(&s_discard, 0, memory_order_relaxed);
	atomic_store_explicit(&s_output_epoch, 0, memory_order_relaxed);
	s_skipped = 0;
	s_owed = 0;
	s_owed_rem = 0;
	s_reverse = FALSE;
}

void np2a_sound_term(void)
{
	atomic_store_explicit(&s_rate, 0, memory_order_release);
}

uint64_t np2a_sound_fast_forward(bool enabled)
{
	uint32_t epoch = atomic_load_explicit(&s_output_epoch, memory_order_relaxed);
	if (((epoch & 1u) != 0) != enabled) {
		atomic_store_explicit(&s_output_epoch, epoch + 1u, memory_order_release);
		if (enabled) {
			np2a_sound_discard();
		}
	}
	return s_skipped;
}

uint32_t np2a_sound_output_epoch(void)
{
	return atomic_load_explicit(&s_output_epoch, memory_order_acquire);
}

void np2a_sound_drain(UINT32 clocks)
{
	UINT32 rate = atomic_load_explicit(&s_rate, memory_order_relaxed);

	if ((rate == 0) || (s_chunk == 0) || (pccore.realclock == 0)) {
		return;
	}
	s_owed_rem += (UINT64)clocks * rate;
	s_owed += (UINT32)(s_owed_rem / pccore.realclock);
	s_owed_rem %= pccore.realclock;

	np2a_sound_bind_host_streams();
	/* Render what the chips produced up to now at the right positions;
	   pcmlock then only pads the last chunk. */
	sound_sync();
	while (s_owed >= s_chunk) {
		const SINT32 *pcm = sound_pcmlock();
		if (pcm == NULL) {
			break;
		}
		if (atomic_load_explicit(&s_output_epoch, memory_order_relaxed) & 1u) {
			s_skipped += s_chunk;
		} else {
			push(pcm, s_chunk);
		}
		sound_pcmunlock(pcm);
		s_owed -= s_chunk;
		if (s_drained <= UINT32_MAX - s_chunk) {
			s_drained += s_chunk;
		}
	}
}

UINT np2a_sound_rate(void)
{
	return atomic_load_explicit(&s_rate, memory_order_relaxed);
}

void np2a_sound_discard(void)
{
	size_t w = atomic_load_explicit(&s_write, memory_order_relaxed);
	atomic_store_explicit(&s_discard, w, memory_order_release);
}

/*
 * The consumer's read position r, moved past discarded frames. Loads
 * s_discard before s_write: the producer stores s_discard after the s_write
 * value it copies, so a later load of s_write cannot return less than the
 * discard position.
 */
static size_t skip_discarded(size_t r) NP2A_NONBLOCKING
{
	size_t d = atomic_load_explicit(&s_discard, memory_order_acquire);
	return ((size_t)(d - r - 1) < NP2A_RING_FRAMES) ? d : r;
}

size_t np2a_sound_pull(int16_t *dst, size_t frames)
{
	size_t r = skip_discarded(atomic_load_explicit(&s_read, memory_order_relaxed));
	size_t w = atomic_load_explicit(&s_write, memory_order_acquire);
	size_t avail = w - r;
	size_t n = (frames < avail) ? frames : avail;
	size_t i;

	for (i = 0; i < n; i++) {
		size_t pos = ((r + i) & (NP2A_RING_FRAMES - 1)) * 2;
		dst[i * 2 + 0] = s_ring[pos + 0];
		dst[i * 2 + 1] = s_ring[pos + 1];
	}
	if (n < frames) {
		memset(dst + n * 2, 0, (frames - n) * 2 * sizeof(int16_t));
	}
	atomic_store_explicit(&s_read, r + n, memory_order_release);
	return n;
}

size_t np2a_sound_available(void)
{
	/* s_read first: s_write only grows, so w - r cannot underflow. */
	size_t r = skip_discarded(atomic_load_explicit(&s_read, memory_order_acquire));
	size_t w = atomic_load_explicit(&s_write, memory_order_acquire);
	return w - r;
}

size_t np2a_sound_capacity(void)
{
	return NP2A_RING_FRAMES;
}
