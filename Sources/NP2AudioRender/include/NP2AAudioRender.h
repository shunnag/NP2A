/*
 * NP2AAudioRender.h: the real-time audio render callback of NP2A.
 *
 * The callback runs on the audio device's real-time thread. It is written in
 * C/Objective-C with AVFAudio's realtime-safe render block (Swift is not
 * supported on audio real-time threads), and it only reads the emulator's
 * lock-free audio queue (np2a_audio_pull) and converts the samples. It never
 * locks, blocks, allocates or calls into Swift.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#ifndef NP2A_AUDIO_RENDER_H
#define NP2A_AUDIO_RENDER_H

#import <Foundation/Foundation.h>
#import <AVFAudio/AVFAudio.h>

NS_ASSUME_NONNULL_BEGIN

/** Counters of the render callback since the last reset. Any thread. */
typedef struct NP2AAudioRenderStats {
	/** Frames delivered to the output (emulator audio plus padding). */
	uint64_t renderedFrames;
	/** Frames that came from the emulator. */
	uint64_t pulledFrames;
	/** Frames skipped to keep the latency bounded (e.g. in fast forward). */
	uint64_t droppedFrames;
	/** Render calls that ran out of emulator audio and padded with silence
	    while frames had been pulled before (counted after the first sample). */
	uint64_t underruns;
	/** Level of the emulator audio the callback outputs, measured before the
	    mixer's volume and mute: the largest absolute sample (0...32768), the
	    sum of the squared samples and the number of samples (both channels). */
	uint32_t peak;
	uint64_t sumSquares;
	uint64_t sampleCount;
} NP2AAudioRenderStats;

/**
 * Creates the source node that plays the emulator's audio queue. format must
 * be deinterleaved 32-bit float, two channels, at np2a_audio_sample_rate().
 * Only one node may be rendering at a time (the callback uses a static
 * scratch buffer and the facade allows one consumer).
 */
AVAudioSourceNode *NP2AMakeAudioSourceNode(AVAudioFormat *format);

/**
 * Latency bound: when more than maxQueuedFrames frames wait in the queue at
 * the start of a render call, the callback skips ahead so that
 * targetQueuedFrames remain. maxQueuedFrames 0 disables the bound. Any thread.
 */
void NP2AAudioRenderSetLatencyLimit(uint32_t maxQueuedFrames, uint32_t targetQueuedFrames);

/** Reads the counters. Any thread. */
NP2AAudioRenderStats NP2AAudioRenderGetStats(void);

/** Clears the counters. Any thread. */
void NP2AAudioRenderResetStats(void);

/**
 * Returns the largest absolute sample since the previous call (or the last
 * reset) and starts a new interval. Any thread; one caller at a time.
 */
uint32_t NP2AAudioRenderTakeIntervalPeak(void);

NS_ASSUME_NONNULL_END

#endif /* NP2A_AUDIO_RENDER_H */
