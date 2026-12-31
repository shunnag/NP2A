/*
 * NP2AAudioRender.h: the real-time audio render callback of NP2A.
 *
 * The callback runs on the audio device's real-time thread. It is written in
 * C/Objective-C with AVFAudio's realtime-safe render block (Swift is not
 * supported on audio real-time threads), and it only reads the emulator's
 * lock-free audio queue (audio_pull of the active core's function table) and
 * converts the samples. It never locks, blocks, allocates or calls into
 * Swift.
 *
 * The active core is defined here: the function table (NP2ACoreAPI.h) of
 * the core that EmulatorCore has initialised, which the callback and
 * NP2Kit's instance-less input and audio calls use. It is the only
 * definition in the process (a core cannot hold it: each would have its own
 * hidden copy).
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#ifndef NP2A_AUDIO_RENDER_H
#define NP2A_AUDIO_RENDER_H

#import <Foundation/Foundation.h>
#import <AVFAudio/AVFAudio.h>

/* The function table of a core (NP2ACoreAPI.h, module NP2CoreAPI). Declared
   here only: NP2CoreAPI is a system library target, which gives the modules
   that import this header no search path to include its headers by. */
struct np2a_core_api;

/* Never blocks, locks or allocates (clang's function effect analysis): the
   attribute of NP2A_NONBLOCKING in NP2A.h. */
#if defined(__has_attribute)
#if __has_attribute(nonblocking)
#define NP2A_RENDER_NONBLOCKING __attribute__((nonblocking))
#endif
#endif
#ifndef NP2A_RENDER_NONBLOCKING
#define NP2A_RENDER_NONBLOCKING
#endif

NS_ASSUME_NONNULL_BEGIN

/**
 * Sets the active core: the core's function table, or NULL when no core is
 * initialised. Called by EmulatorCore only, after the core is initialised
 * and before it is terminated; the session stops the audio output before
 * it ends a core. Not real-time.
 */
void NP2AActiveCoreSet(const struct np2a_core_api *_Nullable api);

/**
 * The active core's function table, or NULL. One atomic load: lock-free and
 * real-time safe. The tables are constant data of the cores, so a pointer
 * read here stays valid after the core is terminated.
 */
const struct np2a_core_api *_Nullable NP2AActiveCoreGet(void) NP2A_RENDER_NONBLOCKING;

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
	/** Stereo frames padded in counted underruns. A partial pull contributes
	    only its shortfall. Priming and silent fast forward contribute none. */
	uint64_t underrunFrames;
	/** Level of the emulator audio the callback outputs, measured before the
	    mixer's volume and mute: the largest absolute sample (0...32768), the
	    sum of the squared samples and the number of samples (both channels). */
	uint32_t peak;
	uint64_t sumSquares;
	uint64_t sampleCount;
} NP2AAudioRenderStats;

/**
 * Creates the source node that plays the active core's audio queue (silence
 * until the target queue level or 50 ms has accumulated, whichever comes
 * first). format must be deinterleaved 32-bit float, two
 * channels, at the core's audio_sample_rate(). Only one node may be
 * rendering at a time (the callback uses a static scratch buffer and the
 * facade allows one consumer).
 */
AVAudioSourceNode *NP2AMakeAudioSourceNode(AVAudioFormat *format);

/**
 * Latency bound: when more than maxQueuedFrames frames wait in the queue at
 * the start of a render call, the callback skips ahead so that
 * targetQueuedFrames remain. A nonzero maximum also caps the target.
 * A zero maximum disables trimming and keeps the startup target.
 * Any thread. Each render call sees one complete pair of limits.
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
