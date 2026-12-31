/*
 * NP2AAudioRender.m: the real-time audio render callback (see the header).
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#import "NP2AAudioRender.h"

#include <stdatomic.h>

#include "NP2ACoreAPI.h"

/* Frames converted per audio_pull() call. */
#define NP2A_SCRATCH_FRAMES	1024u

static int16_t s_scratch[NP2A_SCRATCH_FRAMES * 2];

/* The active core (NP2AActiveCoreSet). The render callback loads it once
   per call, without a lock. */
static _Atomic(const np2a_core_api *) s_active_core;
_Static_assert(ATOMIC_POINTER_LOCK_FREE == 2, "the active core must be a lock-free atomic");

/* One snapshot per render call. Mixing an old maximum with a larger
   new target could make available - target wrap in drop_excess(). */
static _Atomic uint64_t s_queue_limits;
_Static_assert(ATOMIC_LLONG_LOCK_FREE == 2, "audio queue limits must be lock-free");

static _Atomic uint64_t s_rendered;
static _Atomic uint64_t s_pulled;
static _Atomic uint64_t s_dropped;
static _Atomic uint64_t s_underruns;
static _Atomic uint64_t s_underrun_frames;
static _Atomic uint32_t s_peak;
static _Atomic uint32_t s_interval_peak;
static _Atomic uint64_t s_sum_squares;
static _Atomic uint64_t s_sample_count;

/* Lock-free maximum: a compare-and-swap loop that ends as soon as the stored
   value is at least value. */
static void atomic_max_u32(_Atomic uint32_t *target, uint32_t value) NP2A_NONBLOCKING
{
	uint32_t current = atomic_load_explicit(target, memory_order_relaxed);
	while ((value > current) &&
	       !atomic_compare_exchange_weak_explicit(target, &current, value,
						      memory_order_relaxed, memory_order_relaxed)) {
	}
}

/* Level of the samples a pull returned (frames stereo frames in s_scratch). */
static void measure(size_t frames) NP2A_NONBLOCKING
{
	uint64_t sum = 0;
	uint32_t peak = 0;
	size_t i;

	if (frames == 0) {
		return;
	}
	for (i = 0; i < frames * 2; i++) {
		int32_t v = s_scratch[i];
		uint32_t magnitude = (uint32_t)((v < 0) ? -v : v);
		sum += (uint64_t)magnitude * magnitude;
		if (magnitude > peak) {
			peak = magnitude;
		}
	}
	atomic_fetch_add_explicit(&s_sum_squares, sum, memory_order_relaxed);
	atomic_fetch_add_explicit(&s_sample_count, frames * 2, memory_order_relaxed);
	atomic_max_u32(&s_peak, peak);
	atomic_max_u32(&s_interval_peak, peak);
}

static void drop_excess(const np2a_core_api *api, uint32_t max_queued, uint32_t target) NP2A_NONBLOCKING
{
	size_t available;
	size_t excess;

	if (max_queued == 0) {
		return;
	}
	available = api->audio_available();
	if (available <= max_queued) {
		return;
	}
	excess = available - target;
	atomic_fetch_add_explicit(&s_dropped, excess, memory_order_relaxed);
	while (excess > 0) {
		size_t n = (excess < NP2A_SCRATCH_FRAMES) ? excess : NP2A_SCRATCH_FRAMES;
		api->audio_pull(s_scratch, n);
		excess -= n;
	}
}

/* What a pull returns with no core: frames of silence, none from the
   emulator. */
static size_t pull_silence(size_t frames) NP2A_NONBLOCKING
{
	size_t i;

	for (i = 0; i < frames * 2; i++) {
		s_scratch[i] = 0;
	}
	return 0;
}

typedef struct {
	uint32_t epoch;
	uint32_t cap;
	uint32_t preroll;
} Playback;

static void render(AudioBufferList *abl, AVAudioFrameCount frames, Playback *playback) NP2A_NONBLOCKING
{
	/* One load per callback: the whole callback uses one core's table. */
	const np2a_core_api *api = NP2AActiveCoreGet();
	uint64_t limits = atomic_load_explicit(&s_queue_limits, memory_order_relaxed);
	uint32_t target = (uint32_t)limits;
	float *left;
	float *right;
	AVAudioFrameCount done = 0;
	uint64_t got_total = 0;
	const float scale = 1.0f / 32768.0f;

	if ((abl->mNumberBuffers < 1) || (abl->mBuffers[0].mData == NULL)) {
		return;
	}
	left = (float *)abl->mBuffers[0].mData;
	right = ((abl->mNumberBuffers > 1) && (abl->mBuffers[1].mData != NULL))
		? (float *)abl->mBuffers[1].mData : NULL;

	/* Fast frames have no playback samples. Re-prime even when a very short
	   fast forward began and ended between calls. Only the consumer moves
	   the read cursor beyond any pre-transition samples. */
	if (api != NULL) {
		uint32_t epoch = api->audio_output_epoch();
		if (epoch != playback->epoch) {
			playback->epoch = epoch;
			playback->preroll = playback->cap;
			api->audio_pull(s_scratch, 0);
		}
		if (epoch & 1u) {
			api = NULL;
		}
	}
	/* The first video frame supplies only about 17 ms of audio. Allow
	   the requested queue to build before playing any of it, so that the
	   first burst of device callbacks cannot split the startup sound.
	   Never wait on the producer or delay the tail once playback starts. */
	if (api != NULL && playback->preroll != 0) {
		size_t available = api->audio_available();
		if (available >= target || available >= playback->preroll) {
			playback->preroll = 0;
		} else {
			/* Retire any pre-reset frames, even in a full queue. */
			api->audio_pull(s_scratch, 0);
			api = NULL;
		}
	}
	if (api != NULL) {
		drop_excess(api, (uint32_t)(limits >> 32), target);
	}
	while (done < frames) {
		AVAudioFrameCount n = frames - done;
		size_t got;
		AVAudioFrameCount i;
		if (n > NP2A_SCRATCH_FRAMES) {
			n = NP2A_SCRATCH_FRAMES;
		}
		got = (api != NULL) ? api->audio_pull(s_scratch, n) : pull_silence(n);
		got_total += got;
		measure(got);
		if (right != NULL) {
			for (i = 0; i < n; i++) {
				left[done + i] = (float)s_scratch[i * 2 + 0] * scale;
				right[done + i] = (float)s_scratch[i * 2 + 1] * scale;
			}
		} else {
			for (i = 0; i < n; i++) {
				left[done + i] = ((float)s_scratch[i * 2 + 0] + (float)s_scratch[i * 2 + 1]) * (0.5f * scale);
			}
		}
		done += n;
	}
	atomic_fetch_add_explicit(&s_rendered, frames, memory_order_relaxed);
	if (api != NULL && got_total < frames && api->audio_output_epoch() == playback->epoch) {
		if (atomic_load_explicit(&s_pulled, memory_order_relaxed) > 0) {
			atomic_fetch_add_explicit(&s_underruns, 1, memory_order_relaxed);
			atomic_fetch_add_explicit(&s_underrun_frames, frames - got_total, memory_order_relaxed);
		}
	}
	atomic_fetch_add_explicit(&s_pulled, got_total, memory_order_relaxed);
}

void NP2AActiveCoreSet(const np2a_core_api *api)
{
	/* Release: whatever the core's initialisation wrote is visible to a
	   thread that sees the table. */
	atomic_store_explicit(&s_active_core, api, memory_order_release);
}

const np2a_core_api *NP2AActiveCoreGet(void) NP2A_NONBLOCKING
{
	return atomic_load_explicit(&s_active_core, memory_order_acquire);
}

AVAudioSourceNode *NP2AMakeAudioSourceNode(AVAudioFormat *format)
{
	/* Per source, touched only by its render thread. Cap startup buffering
	   at 50 ms even for a custom latency longer than the ring can hold. */
	uint32_t cap = (uint32_t)(format.sampleRate * 0.05);
	__block Playback playback = { 0, cap, cap };
	return [[AVAudioSourceNode alloc] initWithFormat:format
		realtimeSafeRenderBlock:^OSStatus(BOOL *isSilence, const AudioTimeStamp *timestamp,
						  AVAudioFrameCount frameCount, AudioBufferList *outputData) {
			(void)isSilence;
			(void)timestamp;
			render(outputData, frameCount, &playback);
			return noErr;
		}];
}

void NP2AAudioRenderSetLatencyLimit(uint32_t maxQueuedFrames, uint32_t targetQueuedFrames)
{
	if ((maxQueuedFrames != 0) && (targetQueuedFrames > maxQueuedFrames)) {
		targetQueuedFrames = maxQueuedFrames;
	}
	atomic_store_explicit(&s_queue_limits, ((uint64_t)maxQueuedFrames << 32) | targetQueuedFrames,
			      memory_order_relaxed);
}

NP2AAudioRenderStats NP2AAudioRenderGetStats(void)
{
	NP2AAudioRenderStats stats;
	stats.renderedFrames = atomic_load_explicit(&s_rendered, memory_order_relaxed);
	stats.pulledFrames = atomic_load_explicit(&s_pulled, memory_order_relaxed);
	stats.droppedFrames = atomic_load_explicit(&s_dropped, memory_order_relaxed);
	stats.underruns = atomic_load_explicit(&s_underruns, memory_order_relaxed);
	stats.underrunFrames = atomic_load_explicit(&s_underrun_frames, memory_order_relaxed);
	stats.peak = atomic_load_explicit(&s_peak, memory_order_relaxed);
	stats.sumSquares = atomic_load_explicit(&s_sum_squares, memory_order_relaxed);
	stats.sampleCount = atomic_load_explicit(&s_sample_count, memory_order_relaxed);
	return stats;
}

void NP2AAudioRenderResetStats(void)
{
	atomic_store_explicit(&s_rendered, 0, memory_order_relaxed);
	atomic_store_explicit(&s_pulled, 0, memory_order_relaxed);
	atomic_store_explicit(&s_dropped, 0, memory_order_relaxed);
	atomic_store_explicit(&s_underruns, 0, memory_order_relaxed);
	atomic_store_explicit(&s_underrun_frames, 0, memory_order_relaxed);
	atomic_store_explicit(&s_peak, 0, memory_order_relaxed);
	atomic_store_explicit(&s_interval_peak, 0, memory_order_relaxed);
	atomic_store_explicit(&s_sum_squares, 0, memory_order_relaxed);
	atomic_store_explicit(&s_sample_count, 0, memory_order_relaxed);
}

uint32_t NP2AAudioRenderTakeIntervalPeak(void)
{
	return atomic_exchange_explicit(&s_interval_peak, 0, memory_order_relaxed);
}
