/*
 * NP2AAudioRender.m: the real-time audio render callback (see the header).
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#import "NP2AAudioRender.h"

#include <stdatomic.h>

#include "NP2A.h"

/* Frames converted per np2a_audio_pull() call. */
#define NP2A_SCRATCH_FRAMES	1024u

static int16_t s_scratch[NP2A_SCRATCH_FRAMES * 2];

static _Atomic uint32_t s_max_queued;
static _Atomic uint32_t s_target_queued;

static _Atomic uint64_t s_rendered;
static _Atomic uint64_t s_pulled;
static _Atomic uint64_t s_dropped;
static _Atomic uint64_t s_underruns;

static void drop_excess(void) NP2A_NONBLOCKING
{
	uint32_t max_queued = atomic_load_explicit(&s_max_queued, memory_order_relaxed);
	uint32_t target = atomic_load_explicit(&s_target_queued, memory_order_relaxed);
	size_t available;
	size_t excess;

	if (max_queued == 0) {
		return;
	}
	available = np2a_audio_available();
	if (available <= max_queued) {
		return;
	}
	excess = available - target;
	atomic_fetch_add_explicit(&s_dropped, excess, memory_order_relaxed);
	while (excess > 0) {
		size_t n = (excess < NP2A_SCRATCH_FRAMES) ? excess : NP2A_SCRATCH_FRAMES;
		np2a_audio_pull(s_scratch, n);
		excess -= n;
	}
}

static void render(AudioBufferList *abl, AVAudioFrameCount frames) NP2A_NONBLOCKING
{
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

	drop_excess();
	while (done < frames) {
		AVAudioFrameCount n = frames - done;
		size_t got;
		AVAudioFrameCount i;
		if (n > NP2A_SCRATCH_FRAMES) {
			n = NP2A_SCRATCH_FRAMES;
		}
		got = np2a_audio_pull(s_scratch, n);
		got_total += got;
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
	if (got_total < frames) {
		if (atomic_load_explicit(&s_pulled, memory_order_relaxed) > 0) {
			atomic_fetch_add_explicit(&s_underruns, 1, memory_order_relaxed);
		}
	}
	atomic_fetch_add_explicit(&s_pulled, got_total, memory_order_relaxed);
}

AVAudioSourceNode *NP2AMakeAudioSourceNode(AVAudioFormat *format)
{
	return [[AVAudioSourceNode alloc] initWithFormat:format
		realtimeSafeRenderBlock:^OSStatus(BOOL *isSilence, const AudioTimeStamp *timestamp,
						  AVAudioFrameCount frameCount, AudioBufferList *outputData) {
			(void)isSilence;
			(void)timestamp;
			render(outputData, frameCount);
			return noErr;
		}];
}

void NP2AAudioRenderSetLatencyLimit(uint32_t maxQueuedFrames, uint32_t targetQueuedFrames)
{
	if ((maxQueuedFrames != 0) && (targetQueuedFrames > maxQueuedFrames)) {
		targetQueuedFrames = maxQueuedFrames;
	}
	atomic_store_explicit(&s_target_queued, targetQueuedFrames, memory_order_relaxed);
	atomic_store_explicit(&s_max_queued, maxQueuedFrames, memory_order_relaxed);
}

NP2AAudioRenderStats NP2AAudioRenderGetStats(void)
{
	NP2AAudioRenderStats stats;
	stats.renderedFrames = atomic_load_explicit(&s_rendered, memory_order_relaxed);
	stats.pulledFrames = atomic_load_explicit(&s_pulled, memory_order_relaxed);
	stats.droppedFrames = atomic_load_explicit(&s_dropped, memory_order_relaxed);
	stats.underruns = atomic_load_explicit(&s_underruns, memory_order_relaxed);
	return stats;
}

void NP2AAudioRenderResetStats(void)
{
	atomic_store_explicit(&s_rendered, 0, memory_order_relaxed);
	atomic_store_explicit(&s_pulled, 0, memory_order_relaxed);
	atomic_store_explicit(&s_dropped, 0, memory_order_relaxed);
	atomic_store_explicit(&s_underruns, 0, memory_order_relaxed);
}
