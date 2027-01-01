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
                   const char *path, bool repeat, bool wide)
{
	static uint8_t image[3 * 32768 + 400 * 640 * 3];
	static uint8_t first[sizeof(image)];
	static size_t first_size;
	const size_t plane = wide ? 32768 : 32000;
	const size_t size = 3 * plane + 400 * 640 * 3;
	if (!fb->pixels || fb->format != NP2A_PIXEL_FORMAT_BGRX8888 ||
	    fb->width != 640 || fb->height != 400 || fb->bytes_per_row < 640 * 4) {
		fprintf(stderr, "Unexpected display: %d x %d, stride %d, format %d\n",
		        fb->width, fb->height, fb->bytes_per_row, fb->format);
		return 1;
	}
	uint8_t *out = image;
	for (unsigned p = 0; p < 3; ++p) {
		CHECK(api->debug_read_memory(0xa8000 + p * 0x8000, out, plane));
		out += plane;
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
	FILE *f = fopen(path, "wbx");
	if (!f) return 1;
	size_t n = fwrite(image, 1, size, f);
	return fclose(f) != 0 || n != size;
}

int main(int argc, char **argv)
{
	/* CPU, private directory, disk, controller, graphics chip, clock, multiplier. */
	bool interactive = argc == 10 && !strcmp(argv[9], "key");
	if (argc != 8 && argc != 9 && !interactive) return 2;
	const char *chart = argc >= 9 ? argv[8] : NULL;
	int ready = 0;
	bool captured = false;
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
	CHECK(api->setting_get("DIPswtch", value, sizeof(value)));
	unsigned a, b, c;
	if (sscanf(value, "%x %x %x", &a, &b, &c) != 3) return 1;
	b = fast ? b & ~0x80u : b | 0x80u;	/* SW2-8, active low */
	c = v30 ? c | 0x80u : c & ~0x80u;
	snprintf(value, sizeof(value), "%02x %02x %02x", a, b, c);
	CHECK(api->setting_set("DIPswtch", value));
	if (floppy) {
		CHECK(api->fdd_insert(0, argv[3], false));
	} else {
		CHECK(api->hdd_set(scsi ? NP2A_HDD_SCSI0 : NP2A_HDD_IDE0, argv[3]));
	}
	api->reset();
	char text[81 * 25 + 1] = "";
	uint64_t start = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
	int status = 1;
	for (int i = 1; i <= 12000; i++) {
		api->run_frame();
		np2a_framebuffer fb;
		CHECK(api->get_framebuffer(&fb));
		for (size_t n; (n = api->audio_available()) != 0;) {
			if (n > 8192) n = 8192;
			if (api->audio_pull(pcm, n) != n) return 1;
		}
		if (i % 4) continue;
		if (read_screen(api, text)) return 1;
		if (chart && !captured && strstr(text, "G98:READY")) {
			if (!ready) ready = i;
			if (i == ready + 8 || i == ready + 16) {
				captured = (i == ready + 16);
				if (capture(api, &fb, chart, captured, strstr(text, "G98:READY 32K") != NULL)) return 1;
			}
		}
		if (interactive && ready) {
			if (i == ready + 40) api->key_down(0x34);  /* Space */
			if (i == ready + 44) api->key_up(0x34);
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
		status = strstr(text, "N98:BAD") || !strstr(text, chart ? "G98:OK" : "N98:OK") ||
		         (chart && !captured) || (interactive && i <= ready + 40);
		break;
	}
	printf("%s", text);
	api->terminate();
	return status;
}
