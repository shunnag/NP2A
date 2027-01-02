/*
 * Boot a private FreeDOS(98) test disk and observe the real DOS program.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
 */
#include <NP2ACoreAPI.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CHECK(call) do { \
	np2a_result result = (call); \
	if (result != NP2A_OK) { \
		fprintf(stderr, "%s failed (%d)\n", #call, result); \
		return 1; \
	} \
} while (0)

static int16_t pcm[8192 * 2];

static int read_screen(const np2a_core_api *api, char *text)
{
	uint8_t cells[80 * 25 * 2];
	CHECK(api->debug_read_memory(0xa0000, cells, sizeof(cells)));
	for (int y = 0; y < 25; y++) {
		char *line = text;
		for (int x = 0; x < 80; x++) {
			const uint8_t *p = cells + 2 * (y * 80 + x);
			*text++ = !p[1] && p[0] >= 32 && p[0] < 127 ? (char)p[0] : ' ';
		}
		while (text > line && text[-1] == ' ') --text;
		*text++ = '\n';
	}
	*text = 0;
	return 0;
}

/* The caller compares raw memory, the actual scanout and two times within
 * the same still image. Do not use the core's palette to build a reference. */
static int capture(const np2a_core_api *api, const np2a_framebuffer *fb,
                   FILE *file, bool repeat, bool wide, bool text)
{
	static uint8_t image[3 * 32768 + 400 * 640 * 3];
	static uint8_t first[sizeof(image)];
	static size_t first_size;
	const size_t plane = wide ? 32768 : 32000;
	const size_t size = (text ? 6000 : 3 * plane) + 400 * 640 * 3;
	if (!fb->pixels || fb->format != NP2A_PIXEL_FORMAT_BGRX8888 ||
	    fb->width != 640 || fb->height != 400 || fb->bytes_per_row < 640 * 4) {
		fprintf(stderr, "Unexpected display: %d x %d, stride %d, format %d\n",
		        fb->width, fb->height, fb->bytes_per_row, fb->format);
		return 1;
	}
	uint8_t *out = image;
	if (text) {
		uint8_t attrs[4000];
		CHECK(api->debug_read_memory(0xa0000, out, 4000));
		out += 4000;
		CHECK(api->debug_read_memory(0xa2000, attrs, sizeof(attrs)));
		for (size_t k = 0; k < sizeof(attrs); k += 2) *out++ = attrs[k];
	} else {
		for (unsigned p = 0; p < 3; ++p) {
			CHECK(api->debug_read_memory(0xa8000 + p * 0x8000, out, plane));
			out += plane;
		}
	}
	for (int y = 0; y < 400; ++y) {
		const uint8_t *row = fb->pixels + y * fb->bytes_per_row;
		for (int x = 0; x < 640; ++x, row += 4) {
			*out++ = row[2];
			*out++ = row[1];
			*out++ = row[0];
		}
	}
	if (!repeat) {
		memcpy(first, image, size);
		first_size = size;
		return 0;
	}
	if (first_size != size || memcmp(first, image, size)) {
		fprintf(stderr, "The test card changed between frames\n");
		return 1;
	}
	return fwrite(image, 1, size, file) != size;
}

int main(int argc, char **argv)
{
	/* CPU, private directory, disk, controller, graphics chip, clock, multiplier. */
	const char *action = argc == 10 ? argv[9] : "";
	enum { text_phases = 8 };
	int escape = 0;
	if (!strncmp(action, "esc", 3) && action[3] >= '1' &&
	    action[3] <= '0' + text_phases && !action[4]) {
		escape = action[3] - '0';
	}
	bool step = !strcmp(action, "step") || escape;
	bool text_card = step || !strcmp(action, "text");
	bool interactive = step || !strcmp(action, "key");
	bool trailing = !strcmp(action, "vsirrchk-end");
	bool vsync = (trailing || !strcmp(action, "vsirrchk")) && !strcmp(argv[8], "-");
	bool blit = !strcmp(action, "blitperf");
	if (blit && (strcmp(argv[1], "ia32") || strcmp(argv[4], "fd") ||
	             (strcmp(argv[8], "1996800") && strcmp(argv[8], "2457600")))) return 2;
	if (argc != 8 && argc != 9 && !text_card && !interactive && !vsync && !blit) return 2;
	bool capture_file = argc >= 9 && !vsync && !blit;
	FILE *chart = capture_file ? fopen(argv[8], "wbx") : NULL;
	if (capture_file && !chart) return 1;
	const int phases = escape ? escape : (text_card ? text_phases : 1);
	const int length = interactive ? 40 : 32;
	int ready = 0, captured = 0;
	bool ia32 = !strcmp(argv[1], "ia32");
	bool v30 = !strcmp(argv[1], "v30");
	bool floppy = !strcmp(argv[4], "fd");
	bool scsi = !strcmp(argv[4], "scsi");
	bool fast = !strcmp(argv[6], "5");
	const char *chip = !strcmp(argv[5], "72020") ? "true" : "false";
	const np2a_core_api *api = ia32 ? np2a_core_ia32() : np2a_core_i286();
	np2a_config config;
	api->config_init(&config);
	config.base_dir = argv[2];
	config.cpu_multiplier = atoi(argv[7]);
	config.deterministic = true;
	CHECK(api->initialize(&config));
	api->set_save_on_terminate(false);
	char value[64];
	CHECK(api->setting_set("uPD72020", chip));
	CHECK(api->setting_get("uPD72020", value, sizeof(value)));
	if (strcmp(value, chip)) return 1;
	if (blit) {
		CHECK(api->setting_set("clk_base", argv[8]));
		CHECK(api->setting_get("clk_base", value, sizeof(value)));
		if (strcmp(value, argv[8])) return 1;
		CHECK(api->setting_get("VRAMwait", value, sizeof(value)));
		printf("CLOCK %s VRAMwait %s\n", argv[8], value);
		CHECK(api->setting_get("VSIRQEND", value, sizeof(value)));
		if (strcmp(value, "false")) return 1;
	}
	if (vsync) {
		/* Measure the normal run on a fresh configuration, without
		   writing the preference. Check that the other run opts in. */
		if (trailing) CHECK(api->setting_set("VSIRQEND", "true"));
		CHECK(api->setting_get("VSIRQEND", value, sizeof(value)));
		if (strcmp(value, trailing ? "true" : "false")) return 1;
	}
	CHECK(api->setting_get("DIPswtch", value, sizeof(value)));
	unsigned a, b, c;
	if (sscanf(value, "%x %x %x", &a, &b, &c) != 3) return 1;
	b = fast ? b & ~0x80u : b | 0x80u;	/* SW2-8, active low */
	c = v30 ? c | 0x80u : c & ~0x80u;
	snprintf(value, sizeof(value), "%02x %02x %02x", a, b, c);
	CHECK(api->setting_set("DIPswtch", value));
	if (floppy) {
		CHECK(api->fdd_insert(0, argv[3], blit));
	} else {
		CHECK(api->hdd_set(scsi ? NP2A_HDD_SCSI0 : NP2A_HDD_IDE0, argv[3]));
	}
	api->reset();
	char text[81 * 25 + 1] = "";
	uint64_t start = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
	int status = 1;
	for (int i = 1; i <= (blit ? 180000 : 12000); i++) {
		api->run_frame();
		np2a_framebuffer fb;
		CHECK(api->get_framebuffer(&fb));
		for (size_t n; (n = api->audio_available()) != 0;) {
			if (n > 8192) n = 8192;
			if (api->audio_pull(pcm, n) != n) return 1;
		}
		if (i % 4) continue;
		if (read_screen(api, text)) return 1;
		if (chart && !ready && strstr(text, text_card ? "T98:READY" : "G98:READY")) ready = i;
		if (ready) {
			int age = i - ready;
			int offset = age - length * captured;
			if (captured < phases && (offset == 8 || offset == 16)) {
				if (!strstr(text, text_card ? "T98:READY" : "G98:READY")) return 1;
				if (capture(api, &fb, chart, offset == 16,
				            strstr(text, "G98:READY 32K") != NULL, text_card)) return 1;
				if (offset == 16) ++captured;
			}
			if (interactive && age >= length) {
				/* Step with Space, then escape from the requested screen. */
				uint8_t key = escape && age >= escape * length ? 0x00 : 0x34;
				if (age <= phases * length && age % length == 0) api->key_down(key);
				if (age <= phases * length + 4 && age % length == 4) api->key_up(key);
			}
		}
		const char *end = strstr(text, "N98:DONE");
		if (!end) continue;
		double ms = (clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - start) / 1e6;
		uint8_t bios, cpu;
		CHECK(api->debug_read_memory(0x501, &cpu, 1));
		if (!ia32 && !!(cpu & 0x40) != v30) {
			fprintf(stderr, "CPU switch did not select %s\n", argv[1]);
			break;
		}
		CHECK(api->debug_read_memory(0x54d, &bios, 1));
		printf("HOST %s %s %s %s x%s dip=%s 54d=%02x frames=%d ms=%.1f\n",
		       argv[1], argv[4], argv[5], argv[6], argv[7], value, bios, i, ms);
		const char *success = blit ? "Sprite count:" : vsync ? "VSIRRCHK:" :
		                      text_card ? "T98:OK" : chart ? "G98:OK" : "N98:OK";
		status = strstr(text, "N98:BAD") || !strstr(text, success) ||
		         (chart && captured != phases) || (interactive && i <= ready + length * phases);
		break;
	}
	printf("%s", text);
	api->terminate();
	if (chart && fclose(chart)) return 1;
	return status;
}
