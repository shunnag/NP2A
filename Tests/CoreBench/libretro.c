/*
 * Minimal frontend for Scripts/test-core-patch. Each process runs one
 * upstream IA-32 build, with no NP2A objects or installed configuration.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
#include <dlfcn.h>
#include <libretro.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static const char *directory;
static const char *cirrus, *engine;
static unsigned audible;
static bool mixer;
static unsigned peaks[5];
static enum retro_pixel_format format;
static unsigned frames, width, height;
static unsigned long long samples;
static uLong picture, pcm;

/* Test the second board alone. Master starts muted. Then unmute, mute
 * just FM, mute the master again, and restore both. Allow buffered
 * audio to drain before measuring each change. */
static unsigned stage(void)
{
	return frames < 800 ? 0 : frames < 880 ? 1 : frames < 960 ? 2 : frames < 1040 ? 3 : 4;
}

static bool environment(unsigned cmd, void *data)
{
	switch (cmd) {
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
		format = *(const enum retro_pixel_format *)data;
		return true;
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
		*(const char **)data = directory;
		return true;
	case RETRO_ENVIRONMENT_GET_CAN_DUPE:
		*(bool *)data = true;
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
		*(bool *)data = mixer && (frames == 800 || frames == 880 || frames == 960 || frames == 1040);
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE: {
		struct retro_variable *v = data;
		if (!strcmp(v->key, "np2kai_clk_mult")) v->value = "8";
		else if (!strcmp(v->key, "np2kai_CLGD_en")) v->value = cirrus;
		else if (!strcmp(v->key, "np2kai_async_cpu")) v->value = "OFF";
		else if (!strcmp(v->key, "np2kai_SNDboard"))
			v->value = mixer ? "PC9801-86 + Speak Board" : "PC9801-86";
		else if (mixer && !strcmp(v->key, "np2kai_volume_M"))
			v->value = stage() == 0 || stage() == 3 ? "0" : "100";
		else if (mixer && !strcmp(v->key, "np2kai_volume_F"))
			v->value = stage() == 2 ? "0" : "64";
		else if (engine && !strcmp(v->key, "np2kai_usefmgen"))
			v->value = !strcmp(engine, "fmgen") ? "fmgen" : "Default";
		else return false;
		return true;
	}
	default:
		return false;
	}
}

static void video(const void *pixels, unsigned w, unsigned h, size_t pitch)
{
	width = w;
	height = h;
	if (pixels) picture = crc32(0, pixels, (uInt)(pitch * h));
	frames++;
}

static size_t audio(const int16_t *data, size_t count)
{
	samples += count;
	if (mixer && frames >= 760 + 80 * stage()) {
		for (size_t i = 0; i < count * 2; ++i) {
			unsigned v = (unsigned)abs(data[i]);
			if (v > peaks[stage()]) peaks[stage()] = v;
		}
	}
	/* Ignore power-on transients and BIOS beeps. */
	if (frames >= 1118) {
		for (size_t i = 0; i < count * 2; ++i) {
			if (data[i] > 256 || data[i] < -256) {
				++audible;
				break;
			}
		}
	}
	pcm = crc32(pcm, (const Bytef *)data, (uInt)(count * 4));
	return count;
}

static void poll_input(void) {}

static int16_t input(unsigned port, unsigned device, unsigned index, unsigned id)
{
	(void)port;
	(void)device;
	(void)index;
	(void)id;
	return 0;
}

#define LOAD(fn) \
	__typeof__(&fn) call_##fn = dlsym(handle, #fn); \
	if (!call_##fn) { fprintf(stderr, "Missing %s\n", #fn); return 2; }

int main(int argc, char **argv)
{
	if (argc != 5) return 2;
	void *handle = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
	if (!handle) {
		fprintf(stderr, "%s\n", dlerror());
		return 2;
	}
	directory = argv[2];
	struct retro_game_info disk = {.path = argv[3]};
	cirrus = argv[4];
	engine = getenv("NP2A_TEST_SYNTH");
	mixer = getenv("NP2A_TEST_MIXER") != NULL;
	LOAD(retro_set_environment)
	LOAD(retro_set_video_refresh)
	LOAD(retro_set_audio_sample_batch)
	LOAD(retro_set_input_poll)
	LOAD(retro_set_input_state)
	LOAD(retro_init)
	LOAD(retro_load_game)
	LOAD(retro_run)
	LOAD(retro_unload_game)
	LOAD(retro_deinit)
	/* Upstream exposes only extended RAM via retro_get_memory_data.
	 * Its macOS build also exports the conventional memory array. */
	const uint8_t *ram = dlsym(handle, "mem");
	if (!ram) {
		fprintf(stderr, "Upstream did not export conventional RAM\n");
		return 2;
	}
	FILE *trace = fopen("trace", "w");
	if (!trace) return 2;
	call_retro_set_environment(environment);
	call_retro_set_video_refresh(video);
	call_retro_set_audio_sample_batch(audio);
	call_retro_set_input_poll(poll_input);
	call_retro_set_input_state(input);
	call_retro_init();
	if (!call_retro_load_game(&disk)) return 1;
	uint32_t progress = 0;
	/* The first call initialises the machine. Allow the BIOS to test
	 * memory before evaluating progress from the boot sector. */
	for (int i = 0; i <= 1150; i++) {
		pcm = 0;
		call_retro_run();
		memcpy(&progress, ram + 0x26000, sizeof(progress));
		fprintf(trace, "%u %u %u %d %llu %08lx %08lx %08x %08lx %08lx\n",
		        frames, width, height, format, samples, picture, pcm, progress,
		        crc32(0, ram + 0x26000, 24), crc32(0, ram + 0x30000, 0x70000));
	}
	if (fclose(trace)) return 2;
	if (engine) {
		const uint8_t *fmgen = dlsym(handle, "enable_fmgen");
		if (!dlsym(handle, "np2_ymfm_render") ||
		    (fmgen && *fmgen) != !strcmp(engine, "fmgen")) {
			fprintf(stderr, "Expected %s in Libretro\n", engine);
			return 1;
		}
	}
	if (mixer && (peaks[0] || peaks[2] || peaks[3] || peaks[1] < 256 ||
	              abs((int)peaks[1] - (int)peaks[4]) > (int)peaks[1] / 100)) {
		fprintf(stderr, "Second OPNA peaks: %u %u %u %u %u\n",
		        peaks[0], peaks[1], peaks[2], peaks[3], peaks[4]);
		return 1;
	}
	if (getenv("NP2A_TEST_TONE") && audible < 16) {
		fprintf(stderr, "Only %u audible buffers near the end of the FM test\n", audible);
		return 1;
	}
	/* Check the public state API on both engines and board layouts.
	 * A frontend must not keep a partial state or load a bad header. */
	if (engine && (mixer || getenv("NP2A_TEST_TONE"))) {
		LOAD(retro_serialize_size)
		LOAD(retro_serialize)
		LOAD(retro_unserialize)
		size_t size = call_retro_serialize_size();
		uint8_t *state = malloc(size + 32);
		if (!state || size < 48 || call_retro_serialize(state, size - 1) ||
		    !call_retro_serialize(state, size + 32)) {
			fprintf(stderr, "Failed to save %s state (%zu bytes)\n", engine, size);
			return 1;
		}
		for (size_t i = size; i < size + 32; ++i)
			if (state[i]) return 1;
		uLong saved = crc32(0, ram, 0xa0000);
		if (call_retro_unserialize(state, 47) || saved != crc32(0, ram, 0xa0000) ||
		    !call_retro_unserialize(state, size) || saved != crc32(0, ram, 0xa0000)) {
			fprintf(stderr, "Failed to restore %s state (%zu bytes)\n", engine, size);
			return 1;
		}
		free(state);
	}
	call_retro_unload_game();
	call_retro_deinit();
	enum retro_pixel_format expected = !strcmp(cirrus, "ON")
		? RETRO_PIXEL_FORMAT_XRGB8888 : RETRO_PIXEL_FORMAT_RGB565;
	if (format != expected || frames != 1150 || !width || !height || !samples ||
	    !progress || progress == UINT32_MAX) {
		fprintf(stderr, "Unexpected output, format %d, frames %u, progress %x\n",
		        format, frames, progress);
		return 1;
	}
	return 0;
}
