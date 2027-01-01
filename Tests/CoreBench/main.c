/*
 * Release benchmark driver. Used by benchmark-core and benchmark-sound.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
#include <NP2ACoreAPI.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <zlib.h>

void probe_ia32(int samples);
int probe_ia32_dos_mode(void);
void probe_ia32_graphs(uint64_t *count, uint64_t *parallel);
void probe_ia32_hot(int samples);
void probe_ia32_x87(int samples);
void probe_ia32_simd(int samples);
void probe_ia32_strings(int samples);
void probe_ia32_reppages(int samples);
void probe_ia32_egc(int samples);
void probe_ia32_exits(int samples);
void probe_ia32_irq(int samples);
void probe_ia32_rates(void);
void probe_ia32_far(int samples);
void probe_ia32_wrapped(int samples);
void probe_ia32_flat(int samples);
void probe_ia32_locked(int samples);
void probe_ia32_ports(int samples);
void probe_ia32_links(int samples);
void probe_i286(int samples);

#define CHECK(call) do { \
	np2a_result result = (call); \
	if (result != NP2A_OK) { \
		fprintf(stderr, "%s failed (%d)\n", #call, result); \
		return 1; \
	} \
} while (0)

static int16_t pcm[8192 * 2];

/* Commands use the same input queue as the app. Keys are held for
 * two frames with four frames between keys. Only the temporary hard
 * disk gets writes. The floppy image is mounted read-only. */
static void dos_input(const np2a_core_api *api, int frame, bool hard_disk)
{
	static const struct {
		int start;
		const char *floppy;
		const char *hard_disk;
	} commands[] = {
		{920,  NULL,    "copy command.com np2a.tmp\n"},
		{960,  "ver\n", NULL},
		{1140, "dir\n", NULL},
		{1390, NULL,    "dir np2a.tmp\n"},
		{1450, "mem\n", NULL},
		{1640, NULL,    "echo np2a ready\n"},
		{1890, "echo np2a ready\n", NULL}
	};
	/* Unshifted PC-98 codes 10h through 34h, skipping unused keys. */
	static const char layout[] = "qwertyuiop??\nasdfghjkl???zxcvbnm,./_ ";
	for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
		int t = frame - commands[i].start;
		const char *text = hard_disk ? commands[i].hard_disk : commands[i].floppy;
		if (!text || t < 0 || (size_t)(t / 6) >= strlen(text)) continue;
		char c = text[t / 6];
		const char *pos = strchr(layout, c);
		if (!pos && c != '2') abort();
		uint8_t key = pos ? 0x10 + (uint8_t)(pos - layout) : 0x02;
		if (t % 6 == 0) api->key_down(key);
		if (t % 6 == 2) api->key_up(key);
	}
}

/* Equal traces alone would also accept two identical boot failures. */
static int check_system(const np2a_core_api *api, bool dos, bool hard_disk,
                        int application, uint32_t *progress)
{
	uint8_t cells[80 * 25 * 2];
	char text[80 * 25 + 1];
	CHECK(api->debug_read_memory(0xa0000, cells, sizeof(cells)));
	for (int i = 0; i < 80 * 25; i++) {
		uint8_t c = cells[2 * i];
		text[i] = (!cells[2 * i + 1] && c >= 32 && c <= 126) ? c : ' ';
	}
	text[80 * 25] = '\0';
	if (application) {
		if (!strstr(text, "RS XMS OK") || !strstr(text, "RS SHELL OK") ||
		    (application == 2 && !strstr(text, "RS DPMI OK"))) {
			fprintf(stderr, "DOS application failed\n");
			for (unsigned i = 0; i < 25; ++i) fprintf(stderr, "%.80s\n", text + i * 80);
			return 1;
		}
		*progress = (uint32_t)crc32(0, cells, sizeof(cells));
		return 0;
	}
	const char *result = hard_disk ? "NP2A     TMP        69,638" : "Total memory";
	if (dos ? (!strstr(text, result) || !strstr(text, "  np2a ready "))
	        : (!strstr(text, "ELKS 0.9.2") || !strstr(text, "login:"))) {
		fprintf(stderr, "Expected %s output missing from text RAM\n", dos ? "FreeDOS(98)" : "ELKS");
		return 1;
	}
	*progress = (uint32_t)crc32(0, cells, sizeof(cells));
	return 0;
}

/* Time equal work between two guest markers. The unit observed by the
 * host is one whole frame. Count it explicitly and keep audio and device
 * updates active, without sleeping, on all paths. */
static int fixed_work(const np2a_core_api *api, unsigned groups, int pixels, bool package)
{
	uint64_t start = 0, guest_start = 0, samples = 0;
	bool turbo = package && getenv("NP2A_TEST_BOOST");
	unsigned first = 0;
	if (groups < 1 || groups > 65534) return 2;
	for (unsigned frame = 1; frame <= 4096 + 128 * groups; ++frame) {
		api->run_frame();
		np2a_framebuffer fb;
		CHECK(api->get_framebuffer(&fb));
		for (size_t n; (n = api->audio_available()) != 0;) {
			if (n > 8192) n = 8192;
			if (api->audio_pull(pcm, n) != n) return 1;
			samples += n;
		}
		uint32_t state[16];
		CHECK(api->debug_read_memory(0x26000, state, sizeof(state)));
		if ((state[0] >> 16) != 0x5253) continue;
		unsigned done = state[0] & 0xffff;
		if (!start && done) {
			if (done != 1) return 1;
			first = frame;
			if (turbo) CHECK(api->rs_select(NP2A_RS_TURBO));
			guest_start = api->emulated_time_ns();
			samples = 0;
			start = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
		}
		if (done != groups + 1 || state[2] != 0x9821) continue;
		uint64_t end = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
		if (!start || frame <= first) return 1;
		if (package) {
			np2a_rs_status status;
			CHECK(api->rs_get_status(&status));
			unsigned n = status.processors;
			if (turbo && (status.requested != NP2A_RS_TURBO || !status.boost)) return 1;
			fprintf(stderr, "RS guest_ns=%llu pcm_frames=%llu\n",
			        (unsigned long long)(api->emulated_time_ns() - guest_start), (unsigned long long)samples);
			if (n < 1 || n > 8 || state[1] != n || status.online_mask != (1u << n) - 1) return 1;
			if (state[4] == 8) n = 8;  /* A fixed set of eight results, independent of CPU count. */
			printf("%u %llu", frame - first, (unsigned long long)(end - start));
			for (unsigned i = 0; i < n; i++) {
				CHECK(api->debug_read_memory(0x26100 + 64 * i, state, sizeof(state)));
				for (unsigned j = 0; j < (pixels ? 12 : 8); j++)
					printf(" %08x", state[j >= 8 ? j : j ^ 4]);
			}
			putchar('\n');
			return 0;
		}
		uint8_t label[20];
		CHECK(api->debug_read_memory(0xa0284, label, sizeof(label)));
		if (label[0] != 'O' || label[2] != 'K') {
			fprintf(stderr, "Guest reported failure: %08x\n", state[1]);
			return 1;
		}
		printf("%u %llu %08x", frame - first, (unsigned long long)(end - start), state[1]);
		for (unsigned j = 4; j < (pixels ? 16 : 12); ++j) printf(" %08x", state[j]);
		putchar('\n');
		return 0;
	}
	fprintf(stderr, "Guest did not finish the fixed workload\n");
	return 1;
}

/* Wait for the real shell prompt, then type "smp" via the PC-98
 * keyboard. All other evidence comes from the read-only transcript
 * and per-processor trap counters, inspected by test-rs-xv6. */
static int xv6_input(const np2a_core_api *api, int frame, int *first)
{
	uint32_t meta[3];
	CHECK(api->debug_read_memory(0x19000, meta, sizeof(meta)));
	if (meta[0] != 0x78869821) return 0;
	if ((meta[1] >> 24) == 255 || meta[2] >= 8192) return -1;
	char line[8192];
	CHECK(api->debug_read_memory(0x1a000, line, meta[2]));
	line[meta[2]] = 0;
	if (strstr(line, "panic:") || strstr(line, "RS FAIL") || strstr(line, "kill proc")) return -1;
	if (meta[2] >= 2 && !strcmp(line + meta[2] - 2, "$ ")) {
		if (strstr(line, "RS OK 16 children")) return 1;
		if (*first < 0) *first = frame;
	}
	static const uint8_t keys[] = {0x1e, 0x2f, 0x19, 0x1c};
	int t = frame - *first;
	if (*first >= 0 && t >= 0 && t / 6 < (int)sizeof(keys)) {
		if (!(t % 6)) api->key_down(keys[t / 6]);
		if (t % 6 == 2) api->key_up(keys[t / 6]);
	}
	return 0;
}

/* The Linux/98 console scrolls in the 4K character ring. Do not
 * rely on arbitrary contents of the synthetic test sector mailbox. */
static int read_tram(const np2a_core_api *api, char *text)
{
	uint8_t cells[8192];
	CHECK(api->debug_read_memory(0xa0000, cells, sizeof(cells)));
	for (unsigned i = 0; i < sizeof(cells) / 2; ++i) {
		unsigned c = cells[2 * i];
		text[i] = c >= 32 && c <= 126 ? (char)c : ' ';
	}
	text[4096] = 0;
	return 0;
}

/* Time only run_frame(), omitting boot, host CRCs, stdout and the
 * following COW/FPU test. Include the frames displaying both markers.
 * Each endpoint can include up to one extra video frame of other work. */
typedef struct {
	uint64_t last_ns, sum_ns, graphs, parallel;
	unsigned frames;
	bool active, done;
} FilterTiming;

static int linux98_done(const np2a_core_api *api, FilterTiming *time, int frame)
{
	char text[4097];
	if (read_tram(api, text)) return 1;
	if (!time->done) {
		if (!time->active && strstr(text, "RS PCM BEGIN")) time->active = true;
		if (time->active) {
			time->sum_ns += time->last_ns;
			time->frames++;
			if (strstr(text, "PCM jobs = 16")) {
				uint64_t count, parallel;
				probe_ia32_graphs(&count, &parallel);
				fprintf(stderr, "RS filter_ns=%llu filter_frames=%u filter_graph=%llu filter_parallel=%llu\n",
				        (unsigned long long)time->sum_ns, time->frames,
				        (unsigned long long)(count - time->graphs), (unsigned long long)(parallel - time->parallel));
				time->done = true;
			}
		}
	}
	if (frame & 7) return 0; /* Preserve the original boot-test sampling point. */
	const char *msg = "RS LINUX98 PASS CPUs=";
	const char *pos = strstr(text, msg);
	return (pos && pos[strlen(msg)] >= '1' && pos[strlen(msg)] <= '8') ||
	       strstr(text, "Kernel panic:") || strstr(text, "RS LINUX98 FAIL");
}

/* Standalone PC-98 floppies. Change media only when the real loader asks.
 * Send Enter after the ejection/reinsertion delay, not on a fixed frame. */
static int freebsd_input(const np2a_core_api *api, int frame, int *sequence, int *key)
{
	static const struct { const char *prompt; int disk; } media[] = {
		{"Kernel floppy 1", 1}, {"Kernel floppy 2", 2}, {"Kernel floppy 3", 3},
		{"Insert boot floppy and press Enter", 0},
		{"Memory Filesystem floppy 1", 4}, {"Memory Filesystem floppy 2", 5},
		{"Insert boot floppy and press Enter", 0}
	};
	enum { SWAPS = sizeof(media) / sizeof(media[0]) };
	if (*key >= 0) {
		if (*key == frame) {
			api->key_up(0x1c);
			*key = -1;
		}
		return 0;
	}
	if (*key == -2) {
		np2a_fdd_state state;
		CHECK(api->fdd_get(0, NULL, 0, &state));
		if (state.pending) return 0;
		if (!state.ready || !state.read_only) return 1;
		api->key_down(0x1c);
		*key = frame + 2;
		return 0;
	}
	if (frame & 7) return 0;
	char text[4097];
	if (read_tram(api, text)) return 1;
	text[80 * 25] = 0;
	const char *prompt = *sequence < SWAPS ? strstr(text, media[*sequence].prompt) : NULL;
	/* The original request remains on the screen after loading /mfsroot. */
	if (*sequence == SWAPS - 1 && prompt) prompt = strstr(prompt + 1, media[*sequence].prompt);
	if (*sequence == SWAPS && strstr(text, "Country Selection") && strstr(text, "Japan") && strstr(text, "Cancel")) {
		api->key_down(0x1c);
		*key = frame + 2;
		++*sequence;
	}
	if (prompt) {
		char path[32];
		snprintf(path, sizeof(path), "disk%d.hdm", media[(*sequence)++].disk);
		CHECK(api->fdd_insert(0, path, true));
		*key = -2;
		fprintf(stderr, "swap=%d frame=%d\n", *sequence, frame);
	}
	if (strstr(text, "panic:") || strstr(text, "BTX halted")) return 1;
	if (*sequence > SWAPS && strstr(text, "sysinstall Main Menu")) {
		/* Give the console and framebuffer a full refresh before inspection. */
		if (++*sequence == SWAPS + 5) return 1;
	}
	return 0;
}

int main(int argc, char **argv)
{
	/* core, directory, disk, mode, warmup, frames, multiplier, rate, [state] */
	if (argc != 9 && argc != 10) return 2;
	bool ia32 = !strcmp(argv[1], "pc9821");
	const np2a_core_api *api = ia32 ? np2a_core_ia32() : np2a_core_i286();
	void (*probe)(int) = ia32 ? probe_ia32 : probe_i286;
	const char *mode = argv[4];
	if ((!strcmp(mode, "save") || !strcmp(mode, "resume")) && argc != 10) return 2;
	int warmup = atoi(argv[5]), frames = atoi(argv[6]);
	bool timed = !strcmp(mode, "time");
	bool xv6 = ia32 && !strcmp(mode, "xv6");
	bool linux98 = ia32 && !strcmp(mode, "linux98");
	bool freebsd = ia32 && !strcmp(mode, "freebsd");
	int sequence = 0;
	int shell_frame = -1;
	bool scsi = strstr(argv[3], "/scsi.hdi") != NULL;
	bool hard_disk = scsi || strstr(argv[3], "/hdd.hdi");
	bool dos = hard_disk || strstr(argv[3], "/freedos.hdm");
	int application = !ia32 ? 0 : strstr(argv[3], "/rsdpmi.hdm") ? 2 :
	                  strstr(argv[3], "/rsdos.hdm") ? 1 : 0;
	int vm86 = 0, user32 = 0;
	uint64_t first32 = 0, last32 = 0;
	int first_frame = 0, last_frame = 0;
	bool system_disk = application || dos || strstr(argv[3], "/elks.hdm");
	bool audible = false;
	np2a_config config;
	api->config_init(&config);
	config.base_dir = argv[2];
	config.cpu_multiplier = atoi(argv[7]);
	config.sample_rate = atoi(argv[8]);
	config.deterministic = true;
	CHECK(api->initialize(&config));
	api->set_save_on_terminate(false);
	const char *cpu = getenv("NP2A_TEST_CPU");
	const char *cpus = getenv("NP2A_TEST_CPUS");
	if (cpus) {
		if (!ia32 || !cpu || !cpus[0] || cpus[1]) return 2;
		CHECK(api->rs_processors((uint32_t)(cpus[0] - '0')));
	}
	/* The default PC-9821 persona on the comparison branch predates
	 * SSE2. Use the same explicit, pre-existing CPUID on both sides. */
	if (!cpu && (strstr(argv[3], "/mmx.hdm") || strstr(argv[3], "/sse2.hdm") ||
	             strstr(argv[3], "/xmm-float.hdm") || !strcmp(mode, "simd")))
		cpu = "Intel Core i Gen 1";
	if (ia32 && cpu) {
		size_t i = 0;
		while (i < api->cpu_preset_count() && strcmp(cpu, api->cpu_preset_name(i))) ++i;
		if (i == api->cpu_preset_count()) {
			fprintf(stderr, "Unknown test CPU %s\n", cpu);
			return 1;
		}
		CHECK(api->cpu_preset_apply(i));
		api->reset();
		if (api->cpu_preset_current() != (int)i) return 1;
	}
	const char *engine = getenv("NP2A_TEST_SYNTH");
	if (engine) {
		char value[16];
		CHECK(api->setting_get("USEFMGEN", value, sizeof(value)));
		if (strcmp(value, !strcmp(engine, "fmgen") ? "true" : "false")) {
			fprintf(stderr, "Expected %s, USEFMGEN is %s\n", engine, value);
			return 1;
		}
	}
	char multiplier[32];
	CHECK(api->setting_get("clk_mult", multiplier, sizeof(multiplier)));
	if (api->audio_sample_rate() != config.sample_rate ||
	    strtoul(multiplier, NULL, 10) != config.cpu_multiplier) {
		fprintf(stderr, "Guest settings differ from the requested CPU multiplier or audio rate\n");
		return 1;
	}

	if (ia32 && !strcmp(mode, "rates")) {
		probe_ia32_rates();
		api->terminate();
		return 0;
	}
	if (ia32 && (!strcmp(mode, "hot") || !strcmp(mode, "x87") ||
	             !strcmp(mode, "simd") || !strcmp(mode, "strings") || !strcmp(mode, "exits") ||
	             !strcmp(mode, "rep-pages") || !strcmp(mode, "flat") || !strcmp(mode, "locked") || !strcmp(mode, "ports") || !strcmp(mode, "irqflags") || !strcmp(mode, "egc-fill") ||
	             !strcmp(mode, "far") || !strcmp(mode, "wrapped") || !strcmp(mode, "links"))) {
		if (!strcmp(mode, "hot")) probe_ia32_hot(frames);
		else if (!strcmp(mode, "x87")) probe_ia32_x87(frames);
		else if (!strcmp(mode, "simd")) probe_ia32_simd(frames);
		else if (!strcmp(mode, "strings")) probe_ia32_strings(frames);
		else if (!strcmp(mode, "rep-pages")) probe_ia32_reppages(frames);
		else if (!strcmp(mode, "egc-fill")) probe_ia32_egc(frames);
		else if (!strcmp(mode, "exits")) probe_ia32_exits(frames);
		else if (!strcmp(mode, "irqflags")) probe_ia32_irq(frames);
		else if (!strcmp(mode, "far")) probe_ia32_far(frames);
		else if (!strcmp(mode, "wrapped")) probe_ia32_wrapped(frames);
		else if (!strcmp(mode, "ports")) probe_ia32_ports(frames);
		else if (!strcmp(mode, "locked")) probe_ia32_locked(frames);
		else if (!strcmp(mode, "flat")) probe_ia32_flat(frames);
		else probe_ia32_links(frames);
		api->terminate();
		return 0;
	}
	if (!strcmp(mode, "stress")) {
		probe(frames);
		api->terminate();
		return 0;
	}
	if (hard_disk) {
		CHECK(api->hdd_set(scsi ? NP2A_HDD_SCSI0 : NP2A_HDD_IDE0, argv[3]));
		api->reset();
	} else {
		CHECK(api->fdd_insert(0, argv[3], true));
	}
	if (ia32 && (!strcmp(mode, "work") || !strcmp(mode, "scale"))) {
		bool vectors = strstr(argv[3], "/pixels.hdm") || strstr(argv[3], "/shuffle.hdm") ||
		               strstr(argv[3], "/floating.hdm") || strstr(argv[3], "/dot.hdm") ||
		               strstr(argv[3], "/lanes.hdm") || strstr(argv[3], "/fp-stream.hdm");
		int result = fixed_work(api, (unsigned)frames, vectors, !strcmp(mode, "scale"));
		api->terminate();
		return result;
	}
	if (!strcmp(mode, "resume")) CHECK(api->state_load(argv[9]));
	if (!strcmp(mode, "reject") && (argc != 10 || api->state_load(argv[9]) != NP2A_ERROR_FAILED)) return 1;

	/* A stalled guest can still play a sustained FM note. Check the
	 * last 32 frames of both the original and restored mixed loop. */
	bool watch_mixed = !timed && frames >= 32 && strstr(argv[3], "/mixed.hdm");
	uint32_t earlier = 0;
	FilterTiming filter = {0};
	uint64_t samples = 0, started = 0;
	for (int i = -warmup; i < frames; i++) {
		if (watch_mixed && i == frames - 32) {
			CHECK(api->debug_read_memory(0x26000, &earlier, sizeof(earlier)));
		}
		if (!i && timed) {
			if (!system_disk) {
				uint32_t ready;
				CHECK(api->debug_read_memory(0x26000, &ready, sizeof(ready)));
				if (!ready) {
					fprintf(stderr, "Guest has not completed a loop before timing\n");
					return 1;
				}
			}
			samples = 0;
			started = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
		}
		if (dos) dos_input(api, i, hard_disk);
		if (freebsd && freebsd_input(api, i, &sequence, &shell_frame)) break;
		if (xv6 && xv6_input(api, i, &shell_frame)) break;
		if (linux98 && linux98_done(api, &filter, i)) break;
		if (application) {
			int cpu_mode = probe_ia32_dos_mode();
			vm86 += cpu_mode == 1;
			if (cpu_mode == 2) {
				/* Same sampling point for both cores, including any
				 * intervening guest interrupts and page faults. */
				if (timed) last32 = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
				last_frame = i;
				if (!user32++) {
					first32 = last32;
					first_frame = i;
				}
			}
		}
		if (linux98 && !filter.active) probe_ia32_graphs(&filter.graphs, &filter.parallel);
		uint64_t before = linux98 ? clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) : 0;
		api->run_frame();
		if (linux98) filter.last_ns = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - before;
		np2a_framebuffer fb;
		CHECK(api->get_framebuffer(&fb));
		uLong sound = 0;
		for (size_t n; (n = api->audio_available()) != 0;) {
			if (n > 8192) n = 8192;
			if (api->audio_pull(pcm, n) != n) return 1;
			samples += n;
			if (!timed) {
				sound = crc32(sound, (const Bytef *)pcm, (uInt)n * 4);
				if (!audible && i >= frames - 32) {
					for (size_t j = 0; j < 2 * n; j++) {
						if (pcm[j]) {
							audible = true;
							break;
						}
					}
				}
			}
		}
		if (!timed) {
			uLong video = 0;
			for (int y = 0; y < fb.height; y++) {
				video = crc32(video, fb.pixels + y * (size_t)fb.bytes_per_row, fb.width * 4);
			}
			printf("%llu %llu %dx%d %d %d %llu %08lx %08lx ",
			       (unsigned long long)api->frame_count(), (unsigned long long)api->emulated_time_ns(),
			       fb.width, fb.height, fb.dirty, fb.size_changed, (unsigned long long)samples, sound, video);
			probe(0);
		}
	}
	uint64_t elapsed = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - started;
	uint32_t progress[6] = {0};
	if (system_disk) {
		if (application) fprintf(stderr, "VM86 frames=%d user32=%d start=%d end=%d client_ns=%llu\n",
		                         vm86, user32, first_frame, last_frame, last32 - first32);
		if (application == 2 && user32 < 100) {
			fprintf(stderr, "Expected a sustained 32-bit DPMI client at CPL 3\n");
			return 1;
		}
		if (check_system(api, dos, hard_disk, application, progress)) return 1;
	} else if (linux98 || freebsd) {
		progress[0] = 1; /* the guest tests check text output and the AP lifecycle */
	} else {
		CHECK(api->debug_read_memory(xv6 ? 0x19000 : 0x26000, progress, sizeof(progress)));
	}
	if (watch_mixed && progress[0] == earlier) {
		fprintf(stderr, "Mixed workload stalled at loop %u\n", earlier);
		return 1;
	}
	if ((!system_disk && !progress[0]) || (!samples && (!timed || frames >= 60))) {
		fprintf(stderr, "Guest did not make progress or produced no audio frames\n");
		return 1;
	}
	if (!timed && !audible && (strstr(argv[3], "/fm.hdm") || strstr(argv[3], "/mixed.hdm"))) {
		fprintf(stderr, "FM output was silent in the last 32 frames\n");
		return 1;
	}
	if (strstr(argv[3], "/v86.hdm") &&
	    (progress[0] != 0x52539821 || progress[1] != 9 || progress[2] != 1)) {
		fprintf(stderr, "Expected V86 success with nine #GP and one #PF, got %08x %u %u\n",
		        progress[0], progress[1], progress[2]);
		return 1;
	}
	bool write_protected = strstr(argv[3], "/pg-wp.hdm") != NULL;
	bool scan = strstr(argv[3], "/pg-user-s.hdm") != NULL;
	bool compare = strstr(argv[3], "/pg-user-c.hdm") != NULL;
	bool user_read = scan || compare || strstr(argv[3], "/pg-user-r.hdm");
	bool user_write = strstr(argv[3], "/pg-user-w.hdm") != NULL;
	/* Error bits P, W/R, U/S. User cases repair a single protection fault. */
	unsigned error = user_read ? 5 : user_write ? 7 : write_protected ? 3 : 2;
	unsigned destination = user_read && !scan ? 0x57000 : 0x53000;
	if ((strstr(argv[3], "/pg-fault.hdm") || write_protected || user_read || user_write) &&
	    (!progress[1] || ((user_read || user_write) && progress[1] != 1) ||
	     progress[2] != destination || progress[3] != (scan ? 4096 : 1024) ||
	     progress[4] != 0x53000 || (progress[5] & 7) != error)) {
		fprintf(stderr, "Unexpected page fault, EDI=%x ECX=%u CR2=%x error=%x\n",
		        progress[2], progress[3], progress[4], progress[5]);
		return 1;
	}
	if (strstr(argv[3], "/pg-code.hdm") &&
	    (!progress[1] || progress[2] != 0x73124567 || progress[3] != 0x60fff ||
	     progress[4] != 0x61000 || (progress[5] & 7))) {
		fprintf(stderr, "Unexpected ModR/M fault, EAX=%x EIP=%x CR2=%x error=%x\n",
		        progress[2], progress[3], progress[4], progress[5]);
		return 1;
	}
	if (strstr(argv[3], "/pm-limit.hdm") &&
	    (!progress[1] || progress[2] != 0x400 || progress[3] != 256)) {
		fprintf(stderr, "Segment limit did not stop REP at the first invalid element\n");
		return 1;
	}
	if (strstr(argv[3], "/pm-cs.hdm") &&
	    (!progress[1] || progress[2] != 0x3fc || progress[3] != 24 ||
	     progress[4] != 0x3ff || progress[5] != 24)) {
		fprintf(stderr, "Unexpected code limit faults at %x:%x and %x:%x\n",
		        progress[3], progress[2], progress[5], progress[4]);
		return 1;
	}
	if (strstr(argv[3], "/irq.hdm") &&
	    (!(progress[1] >> 16) || (progress[2] >> 16) + 2 * (progress[2] & 0xffff) != 65536)) {
		fprintf(stderr, "Expected an interrupt inside REP with consistent DI and CX, got %x %x\n",
		        progress[1], progress[2]);
		return 1;
	}
	if (cpus) {
		np2a_rs_status status;
		CHECK(api->rs_get_status(&status));
		fprintf(stderr, "processors=%u online=%u starts=%llu slices=%llu ipis=%llu\n",
		        status.processors, status.online_mask, (unsigned long long)status.starts,
		        (unsigned long long)status.slices, (unsigned long long)status.ipis);
	}
	if (timed) {
		printf("%.9f %llu %llu %u\n", elapsed * 1e-9, (unsigned long long)samples,
		       (unsigned long long)api->emulated_time_ns(), progress[0]);
	} else {
		probe(-1);
		if (xv6 || linux98 || freebsd || !strcmp(mode, "physical") || (cpus && argc == 10)) probe(-2);
		if (!strcmp(mode, "save")) CHECK(api->state_save(argv[9]));
	}
	api->terminate();
	return 0;
}
