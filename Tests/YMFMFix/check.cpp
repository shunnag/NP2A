// Standalone signal checks. No ROMs, recordings or third-party music.
// Copyright (c) 2026 shunnag. MIT.
#include "np2_ymfm.h"
#include "np2_rate.h"
#ifndef NP2_YMFM_REFERENCE
#include "np2_ssg.h"
#include "np2_operators.h"
#endif
#include <ymfm_opn.h>
#include "np2_opl.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <memory>
#include <random>
#include <vector>

#ifndef NP2_YMFM_REFERENCE
template<class Reg> bool check_operator_tables(ymfm::fm_engine_base<Reg> &engine);
template<class Reg> bool check_sustain(ymfm::fm_engine_base<Reg> &engine, unsigned sl);
#endif

namespace {
using Audio = std::vector<int32_t>;
using Bytes = std::vector<uint8_t>;
using Device = std::unique_ptr<np2_ymfm, decltype(&np2_ymfm_destroy)>;
constexpr np2_ymfm_mix normal{64, 64, 1, 1, 0, 0, 0, NP2_FM_CENTER};
constexpr auto chips = {NP2_YM2203, NP2_YM2608, NP2_YMF288, NP2_YM3438};
constexpr const char *names[] = {"YM2203", "YM2608", "YMF288", "YM3438"};
constexpr double pi = 3.14159265358979323846;
FILE *dump;

#define REQUIRE(expr) do { if (!(expr)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); std::exit(1); } } while (0)

Device device(np2_ymfm_model model, unsigned rate) {
	Device result(np2_ymfm_create(model, rate), np2_ymfm_destroy);
	REQUIRE(result);
	return result;
}

// Keep captures byte-identical with and without --locate. A cmp offset
// only makes sense for the same test revision, chip and capture mode.
struct Capture {
	const char *test, *chip;
	unsigned rate = 0, prescale = 0, channels = 2;
	unsigned block = 0, new_rate = 0;

	template<class T>
	void operator()(const std::vector<T> &value) {
		if (!dump) return;
#ifdef NP2_YMFM_LOCATE
		++block;
		const long start = std::ftell(dump);
		REQUIRE(start >= 0);
		constexpr auto target = NP2_YMFM_LOCATE - 1;
		if (target >= uint64_t(start) && target - start < value.size() * sizeof(T)) {
			const size_t at = size_t(target - start);
#ifdef NP2_YMFM_REFERENCE
			const char *engine = "reference";
#else
			const char *engine = "optimised";
#endif
			std::fprintf(stderr, "%s byte %llu = 0x%02x, %s %s", engine, NP2_YMFM_LOCATE,
			             unsigned(reinterpret_cast<const unsigned char *>(value.data())[at]), test, chip);
			if (rate) std::fprintf(stderr, " %u Hz", rate);
			if (new_rate) std::fprintf(stderr, " -> %u Hz", new_rate);
			if (prescale) std::fprintf(stderr, " /%u", prescale);
			std::fprintf(stderr, ", record %u, ", block);
			if constexpr (sizeof(T) == 1) {
				std::fprintf(stderr, "state offset %zu\n", at);
			} else {
				size_t sample = at / sizeof(T);
				std::fprintf(stderr, "PCM frame %zu channel %zu value %d\n",
				             sample / channels, sample % channels, int(value[sample]));
			}
		}
#endif
		REQUIRE(std::fwrite(value.data(), sizeof(T), value.size(), dump) == value.size());
	}
};

void finish_capture() {
#ifdef NP2_YMFM_LOCATE
	const long size = std::ftell(dump);
	REQUIRE(size >= 0);
	if (NP2_YMFM_LOCATE > uint64_t(size)) {
		std::fprintf(stderr, "Byte %llu is outside the %ld-byte capture\n", NP2_YMFM_LOCATE, size);
		std::exit(2);
	}
#endif
	REQUIRE(!std::fclose(dump));
}

Bytes save(np2_ymfm *d) {
	const uint8_t *data;
	uint32_t size = np2_ymfm_save(d, &data);
	REQUIRE(size && size <= NP2_YMFM_STATE_MAX);
	return {data, data + size};
}

Audio render(np2_ymfm *d, unsigned frames, np2_ymfm_mix mix = normal, unsigned block = 256) {
	Audio out(2 * frames);
	for (unsigned i = 0; i < frames; i += block)
		np2_ymfm_render(d, out.data() + i * 2, std::min(block, frames - i), &mix);
	return out;
}

template<class Write>
void program(Write write, unsigned channels, int algorithm = 7, int level = 0, bool lfo = false) {
	write(0x29, 0x83);
	if (lfo) write(0x22, 0x0d);
	for (unsigned i = 0; i < channels; ++i) {
		unsigned base = (i >= 3 ? 0x100 : 0) + i % 3;
		for (unsigned op = 0; op < 16; op += 4) {
			write(base + 0x30 + op, 1);
			write(base + 0x40 + op, (op == 12 || algorithm != 7) ? level : 127);
			write(base + 0x50 + op, 31);
			write(base + 0x60 + op, lfo ? 0x80 : 0);
			write(base + 0x70 + op, 0);
			write(base + 0x80 + op, 0x0f);
			write(base + 0x90 + op, 0);
		}
		write(base + 0xb0, algorithm);
		write(base + 0xb4, lfo ? 0xf7 : 0xc0);
		write(base + 0xa4, 0x2c);
		write(base + 0xa0, 0x9d + i * 10);
		write(0x28, 0xf0 + (i >= 3 ? 4 : 0) + i % 3);
	}
}

auto writer(np2_ymfm *chip) {
	return [chip](unsigned reg, unsigned data) { np2_ymfm_write(chip, reg, data); };
}

template<class Write>
void square(Write write) {
	write(0, 125); write(1, 0); write(7, 0x3e); write(8, 15);
}

// Independent convolution and clock indexing. Use the public generate()
// at maximum fidelity, retaining one copy of each repeated chip sample.
// Block boundaries are common edges of the host, FM and SSG clocks.
int32_t convolve(const np2sound::Filter &f, const Audio &input, uint64_t frame) {
	uint64_t now = frame * np2sound::master;
	uint32_t row = (now % f.period) * np2sound::phases / f.period;
	int64_t acc = 16384;
	int index = int(now / f.period) - 1;
	for (unsigned i = 0; i < f.taps && index >= 0; ++i, --index)
		acc += int64_t(f.table[row * f.taps + i]) * std::clamp(input[index], -32768, 32767);
	return int32_t(acc >> 15);
}

// At 48 kHz the 15 Hz DC blocker has an odd Q16 coefficient (129).
// A level step followed by silence exercises both signs of the AC term.
// The reference chip test at 41.6 kHz uses an even coefficient (148).
void ssg_dc() {
	constexpr unsigned rate = 48000, frames = 250;
	constexpr unsigned ticks = frames * np2sound::master / (32 * rate);
	static_assert(ticks == 1300);
	auto d = device(NP2_YM2608, rate);
	const np2sound::Filter filter(rate, 32);
	np2_ymfm_write(d.get(), 7, 0x3f); // constant output, no tone or noise
	Audio signal;
	int32_t dc = 0;
	unsigned at = 0;
	for (int volume : {15, 0}) {
		np2_ymfm_write(d.get(), 8, volume);
		signal.insert(signal.end(), ticks, volume ? 16382 * 2 / 3 : 0);
		const auto pcm = render(d.get(), frames);
		for (unsigned i = 0; i < frames; ++i) {
			const int ac = convolve(filter, signal, ++at) - ((dc + 16384) >> 15);
			dc += (ac * 129) / 2;
			const int expected = ac * 15 / 40;
			REQUIRE(pcm[2 * i] == expected && pcm[2 * i + 1] == expected);
		}
	}
}

// All DAC codes and the four pan states, including changes of just bit 0.
// At 41.6 kHz 48 output frames correspond to exactly 64 chip samples.
void opn2_dac() {
	constexpr unsigned rate = 41600, frames = 48;
	Capture record{__func__, "YM3438", rate};
	const np2sound::Filter filter(rate, 144);
	ymfm::ymfm_interface intf;
	ymfm::ym3438 ref(intf);
	ref.reset();
	auto d = device(NP2_YM3438, rate);
	auto write = [&](unsigned reg, unsigned data) {
		ref.write((reg >> 8) * 2, reg & 255);
		ref.write((reg >> 8) * 2 + 1, data);
		np2_ymfm_write(d.get(), reg, data);
	};
	std::array<ymfm::ym3438::output_data, 64> raw;
	Audio signal[2];
	unsigned at = 0;
	write(0x2b, 0x80);
	for (unsigned pan = 0; pan < 4; ++pan) {
		write(0x1b6, pan << 6);
		for (int code = 0; code < 512; ++code) {
			if (!(code & 1)) write(0x2a, (code >> 1) ^ 0x80);
			write(0x2c, (code & 1) << 3);
			ref.generate(raw.data(), unsigned(raw.size()));
			int amplitude = (code < 256 ? code : code - 512) * 128 / 6;
			for (auto &pair : raw) {
				for (int c = 0; c < 2; ++c) {
					REQUIRE(pair.data[c] == ((pan & (2 >> c)) ? amplitude : 0));
					signal[c].push_back(pair.data[c]);
				}
			}
			const auto pcm = render(d.get(), frames);
			for (unsigned i = 0; i < frames; ++i) {
				++at;
				for (int c = 0; c < 2; ++c)
					REQUIRE(pcm[2 * i + c] == convolve(filter, signal[c], at) * 3 / 2);
			}
			record(pcm);
		}
	}
	std::printf("YM3438 DAC: all 512 codes, four pan settings, %u frames OK\n", at);
}

template<class Chip, np2_ymfm_model Model>
void reference(unsigned prescale = 6) {
	constexpr bool mono = Model == NP2_YM2203;
	constexpr bool ssg = Model != NP2_YM3438;
	constexpr uint32_t rate = 41600, frames = 75;
	Capture record{__func__, names[Model], rate, prescale};
	ymfm::ymfm_interface intf;
	Chip ref(intf);
	ref.reset();
	auto d = device(Model, rate);
	auto raw = [&](unsigned reg, unsigned data) {
		ref.write((reg >> 8) * 2, reg & 255);
		ref.write((reg >> 8) * 2 + 1, data);
	};
	if (ssg) raw(7, 0xbf);
	for (unsigned b = 0; b <= (mono ? 0u : 256u); b += 256) {
		for (unsigned r = 0x30; r < 0x90; ++r) raw(b + r, 0xff);
		for (unsigned r = 0xb4; r <= 0xb6; ++r) raw(b + r, 0xc0);
	}
	auto write = [&](unsigned reg, unsigned data) {
		raw(reg, data);
		np2_ymfm_write(d.get(), reg, data);
	};
	if (prescale != 6) write(prescale == 3 ? 0x2e : 0x2f, 0);
	unsigned step = Model == NP2_YMF288 ? 16 : ssg ? 8 : 144;
	unsigned fm_period = 24 * prescale, ssg_period = prescale == 6 ? 32 : prescale == 3 ? 16 : 8;
	const np2sound::Filter f(rate, fm_period), s(rate, ssg_period);
	std::vector<typename Chip::output_data> buf(frames * (np2sound::master / rate) / step);
	Audio left, right, psg;
	int32_t dc = 0;
	int32_t rc = int32_t(std::lround(65536 * (1 - std::exp(-2 * pi * 15 / rate))));
	for (unsigned block = 0; block < 180; ++block) {
		if (block == 4 && ssg) square(write);
		if (block == 6) program(write, mono ? 3 : 6, 5, 15, !mono);
		if (block == 7 && ssg) {
			write(6, 13); write(7, 0x14); write(8, 0x10); write(9, 11); write(10, 13);
			write(11, 5); write(12, 0); write(13, 0x0a);
		}
		if (block > 8 && block % 10 == 0) {
			// Change SSG-EG mode while sounding, including inverted holds.
			for (unsigned op = 0; op < 16; op += 4) {
				write(0x60 + op, 30); write(0x70 + op, 29);
				write(0x90 + op, 8 | ((block / 10 + op / 4) & 7));
			}
			if (ssg) write(13, block / 10);
			write(0xb0, (block / 10) & 7);
			if (!mono) write(0xb5, block % 20 ? 0x40 : 0x80);
		}
		if (block % 10 == 8) write(0x28, 0);
		if (block % 10 == 9) write(0x28, 0xf0);
		if (Model == NP2_YM3438 && block > 100) {
			write(0x2b, 0x80); write(0x2a, block * 17);
		}
		ref.generate(buf.data(), uint32_t(buf.size()));
		for (unsigned i = 0; i < buf.size(); ++i) {
			const auto &v = buf[i].data;
			if (i * step % fm_period == 0) {
				left.push_back(v[0]);
				right.push_back(v[mono ? 0 : 1]);
			}
			if constexpr (ssg) {
				if (i * step % ssg_period == 0) {
					if constexpr (mono) psg.push_back((v[1] + v[2] + v[3]) * 2 / 3);
					else psg.push_back(v[2]);
				}
			}
		}
		auto out = render(d.get(), frames, normal, 1 + (block * 13) % 75);
		record(out);
		for (unsigned i = 0; i < frames; ++i) {
			unsigned at = frames * block + i + 1;
			int32_t v = 0;
			if (ssg) {
				int ac = convolve(s, psg, at) - ((dc + 16384) >> 15);
				dc += ac * rc / 2;
				v = ac * (mono ? 18 : 15) / 40;
			}
			for (unsigned c = 0; c < 2; ++c) {
				int y = convolve(f, c ? right : left, at) * (mono ? 2 : ssg ? 4 : 3) / 2 + v;
				if (out[i * 2 + c] != y) {
					std::fprintf(stderr, "%s /%u frame %u side %u: got %d expected %d (SSG %d)\n",
						names[Model], prescale, at, c, out[i * 2 + c], y, v);
					std::exit(1);
				}
			}
		}
	}
	std::printf("%s /%u: public generate(), %u frames OK\n", names[Model], prescale, frames * 180);
}

#ifndef NP2_YMFM_REFERENCE
template<class Chip>
void operator_tables() {
	struct Probe : Chip {
		using Chip::Chip;
		using Chip::m_fm;
	};
	constexpr bool opl = Chip::fm_engine::OUTPUTS == 4;
	ymfm::ymfm_interface intf;
	Probe chip(intf);
	chip.reset();
	chip.write(0, opl ? 0xb0 : 0x28);
	chip.write(1, opl ? 0x20 : 0x10); // first operator, zero attack rate
	typename Chip::output_data samples[32];
	for (unsigned sl = 0; sl != 16; ++sl) {
		chip.write(0, 0x80);
		chip.write(1, uint8_t(sl << 4));
		chip.generate(samples, 32);
		REQUIRE(check_sustain(chip.m_fm, sl));
	}
	REQUIRE(check_operator_tables(chip.m_fm));
}
#endif

// No port writes inside a span. Cover zero and shortened periods, all
// envelope shapes and the noise feedback boundary, including zero ticks.
void silent_clock() {
	Capture record{__func__, "SSG"};
	ymfm::ymfm_interface intf;
	ymfm::ssg_engine ssg(intf);
	ssg.reset();
	std::mt19937 random(0x2608);
	for (unsigned i = 0; i < 4096; ++i) {
		for (unsigned reg : {0, 1, 2, 3, 4, 5, 6, 11, 12})
			if (random() & 1) ssg.write(reg, i % 4 == 0 ? 0 : random());
		if (i % 3 == 0) ssg.write(13, i & 15);
		unsigned ticks = i < 64 ? i : (i % 13 == 0 ? random() % 65536 : random() % 1024);
#ifdef NP2_YMFM_REFERENCE
		ymfm::ssg_engine::output_data sample;
		for (unsigned t = 0; t < ticks; ++t) { ssg.clock(); ssg.output(sample); }
#else
		ssg.advance_counters(ticks);
#endif
		Bytes bytes;
		ymfm::ymfm_saved_state state(bytes, true);
		ssg.save_restore(state);
		record(bytes);
	}
}

// Force idle and attenuated fast paths then unmute in-flight notes.
// Rendering one frame per call excludes both clock optimisations.
void wake(np2_ymfm_model model, unsigned rate) {
	Capture record{__func__, names[model], rate};
	auto a = device(model, rate), b = device(model, rate);
	auto write = [&](unsigned reg, unsigned data) {
		np2_ymfm_write(a.get(), reg, data);
		np2_ymfm_write(b.get(), reg, data);
	};
	auto span = [&](unsigned count) {
		auto out = render(a.get(), count, normal, count);
		REQUIRE(out == render(b.get(), count, normal, 1));
		record(out);
	};
	unsigned channels = model == NP2_YM2203 ? 3 : 6;
	for (unsigned i = 0; i < 6; ++i) {
		write(0x2d, 0);
		write(0x2d + i % 3, 0);
		write(7, 0);
		for (unsigned reg : {8, 9, 10}) write(reg, 0);
		write(0, 255); write(1, 13); write(2, 0); write(4, 37);
		write(6, 30); write(11, 13); write(12, 0); write(13, 8 + i);
		write(0x22, 0);
		program(write, channels, 4, 127, i == 5);
		span(3073);
		write(0, 1); write(1, 0); write(6, i); write(11, i);
		span(1); span(15); span(16); span(32771);
		auto snapshot = save(a.get());
		REQUIRE(snapshot == save(b.get()));
		record(snapshot);
		for (unsigned r : {8, 9, 10}) write(r, r == 9 ? 15 : 16);
		for (unsigned r : {0x40, 0x44, 0x48, 0x4c}) write(r, 20);
		span(1031);
		write(0x27, 0x85);
		np2_ymfm_timer_a(a.get());
		np2_ymfm_timer_a(b.get());
		span(131); span(407);
		write(0x27, 0);
		for (unsigned r : {0, 1, 2, 4, 5, 6}) write(0x28, r);
		span(2307); span(521);
		REQUIRE(save(a.get()) == save(b.get()));
	}
}

// A CSM key-on lasts one FM clock. Timer A start and overflow trigger
// the same pulse. Setting CSM while the timer runs does not trigger it.
// Check both sides of the pending key-off before the periodic prepare() sweep.
void csm_clock(np2_ymfm_model model) {
	Capture record{__func__, names[model], 41600};
	constexpr unsigned frames = 2048;
	enum Trigger { start, late, overflow };
	auto setup = [&](Trigger trigger, int attack, int level, unsigned pre = 0) {
		auto d = device(model, 41600);
		auto write = writer(d.get());
		program(write, 3, 7, level);
		for (unsigned ch = 0; ch < 3; ++ch) {
			write(0x28, ch);
			write(0x5c + ch, attack);
		}
		if (pre) render(d.get(), pre);
		if (trigger != start) write(0x27, 0x05);
		write(0x27, 0x85);
		if (trigger == overflow) np2_ymfm_timer_a(d.get());
		return d;
	};
	auto silent = [](const Audio &out) {
		return std::all_of(out.begin(), out.end(), [](int32_t value) { return !value; });
	};
	for (auto trigger : {start, late, overflow}) {
		// The YM2608 envelope does not advance on the CSM clock.
		// Only an instant attack sounds. YMF288 has no CSM.
		// Use the measured attack settings at each divider position.
		// AR 30 reaches the instant rate here after key scaling.
		for (unsigned pre : {0, 1, 2})
			for (int attack : {24, 28})
				REQUIRE(silent(render(setup(trigger, attack, 0, pre).get(), 512)));
		REQUIRE(silent(render(setup(trigger, 31, 127).get(), 512)));
		auto single = setup(trigger, 31, 0);
		auto expected = render(single.get(), frames, normal, 1);
		const bool audible = trigger != late && model != NP2_YMF288;
		if (audible) {
			REQUIRE(*std::max_element(expected.begin(), expected.end()) > 5000);
			REQUIRE(std::all_of(expected.begin() + 2 * 256, expected.end(), [](int32_t v) { return !v; }));
		} else {
			REQUIRE(silent(expected));
		}
		REQUIRE(expected == render(setup(trigger, 30, 0).get(), frames));
		if (trigger == overflow) REQUIRE(expected == render(setup(start, 31, 0).get(), frames));
		record(expected);
		auto state = save(single.get());
		for (unsigned prefix : {0, 1, 2, 96}) {
			auto saved = setup(trigger, 31, 0);
			auto first = render(saved.get(), prefix);
			REQUIRE(std::equal(first.begin(), first.end(), expected.begin()));
			auto capture = save(saved.get());
			auto loaded = device(model, 41600);
			REQUIRE(np2_ymfm_load(loaded.get(), capture.data(), uint32_t(capture.size())));
			for (auto *d : {saved.get(), loaded.get()}) {
				auto rest = render(d, frames - prefix, normal, d == saved.get() ? frames : 211);
				REQUIRE(std::equal(rest.begin(), rest.end(), expected.begin() + 2 * prefix));
				REQUIRE(state == save(d));
			}
		}
		record(state);
	}
}

// A held phase reset applies on every clock, including quiet channels.
// Releasing it must resume from the same phase for single and block calls.
void opn_test_mode(np2_ymfm_model model) {
	Capture record{__func__, names[model], 41600};
	auto a = device(model, 41600), b = device(model, 41600);
	for (auto *d : {a.get(), b.get()}) program(writer(d), 1, 7);
	for (unsigned value : {0, 8, 0}) {
		for (auto *d : {a.get(), b.get()}) writer(d)(0x21, value);
		for (unsigned frames : {31, 4097}) {
			auto expected = render(a.get(), frames, normal, 1);
			REQUIRE(expected == render(b.get(), frames, normal, frames));
			REQUIRE(save(a.get()) == save(b.get()));
			record(expected);
		}
	}
}

// At 41,600 Hz a block of 3,072 frames advances 4,096 /6 FM clocks.
// Compare long blocks and single samples on both sides of prepare(), with
// changing feedback, pan, extended outputs, SSG-EG and hardware modulation.
void channel_blocks(np2_ymfm_model model) {
	Capture record{__func__, names[model], 41600};
	auto a = device(model, 41600), b = device(model, 41600);
	const bool mono = model == NP2_YM2203;
	auto write = [&](unsigned reg, unsigned value) {
		for (auto *chip : {a.get(), b.get()}) np2_ymfm_write(chip, reg, value);
	};
	auto mix = normal;
	auto compare = [&](unsigned frames) {
		auto x = render(a.get(), frames, mix, frames);
		REQUIRE(x == render(b.get(), frames, mix, 1));
		record(x);
	};
	for (unsigned alg = 0; alg < 8; ++alg) {
		program(write, mono ? 3 : 6, alg, 14);
		for (unsigned reg : {0u, 1u, 2u, 0x100u, 0x101u, 0x102u}) {
			if (reg >= 0x100 && mono) break;
			write(reg + 0xb0, alg | ((alg + reg) % 8) << 3);
			write(reg + 0xb4, ((alg + reg) % 4) << 6 | 0x37);
			write(reg + 0x60, 0x80 | alg * 4);
			write(reg + 0x70, alg * 3);
			write(reg + 0x80, 0x4f);
			write(reg + 0x90, alg & 1 ? 8 + alg : 0);
		}
		write(0x22, 0);
		compare(3071 + alg % 3);
		compare(1);
		compare(6148);
		if (model == NP2_YM3438) {
			// The sixth operator group must keep time under the DAC.
			// Restore FM after a prepare() boundary and check feedback.
			write(0x2a, 0x7f + alg);
			write(0x2b, 0x80);
			compare(4103);
			write(0x2b, 0);
			compare(129);
			REQUIRE(save(a.get()) == save(b.get()));
		}
		mix.extended = 0;
		compare(19);
		compare(257);
		mix.extended = 1;
		write(0x22, 0x08 | alg);
		for (unsigned frames : {9, 11, 12, 13, 15, 16, 17, 95, 96, 97, 3074}) compare(frames);
		write(0x22, 0);
		for (unsigned r : {0, 1, 2, 4, 5, 6}) write(0x28, r);
		compare(9201);
		auto state = save(a.get());
		REQUIRE(state == save(b.get()));
		record(state);
	}
}


// Compare fixed-level blocks with one frame at a time. The next note
// makes both feedback history and the phase of formerly quiet slots audible.
void sustained(np2_ymfm_model model) {
	Capture record{__func__, names[model], 44100};
	const bool mono = model == NP2_YM2203;
	auto a = device(model, 44100), b = device(model, 44100);
	auto write = [&](unsigned reg, unsigned value) {
		for (auto *chip : {a.get(), b.get()}) np2_ymfm_write(chip, reg, value);
	};
	auto compare = [&](unsigned n) {
		auto x = render(a.get(), n, normal, n);
		REQUIRE(x == render(b.get(), n, normal, 1));
		REQUIRE(save(a.get()) == save(b.get()));
		record(x);
	};
	for (unsigned alg = 0; alg < 8; ++alg) {
		program(write, mono ? 3 : 6, alg, 9, !mono);
		write(0x22, 8 + alg);
		for (unsigned reg : {0u, 1u, 2u, 0x100u, 0x101u, 0x102u}) {
			if (reg >= 0x100 && mono) break;
			write(0xb0 + reg, alg | (((reg + alg + 4) & 7) << 3));
			write(0xb4 + reg, (((reg + alg) & 3) << 6) | 0x37);
			for (unsigned op : {0, 4, 8, 12}) {
				write(0x40 + reg + op, (reg & 1) && op < 12 ? 104 : op);
				write(0x80 + reg + op, (reg & 1) ? 0x4f : 0x0f);
			}
		}
		compare(3456);
		for (unsigned op : {0, 4, 8}) write(0x41 + op, 103);
		compare(257);
		write(0xb5, 0xc0);
		write(0xb1, alg | 0x38);
		write(0x28, 0x81); // three released operators
		compare(1027);
		write(0x28, 0xf1);
		write(0x22, 0);
		compare(257);
	}
}

// Independent envelopes and key scaling. Caller releases a voice at
// least one frame before programming the next note on that channel.
template<class Write>
void note(Write write, unsigned channel, unsigned n) {
	const unsigned base = (channel >= 3 ? 0x100 : 0) + channel % 3;
	for (unsigned op = 0; op < 16; op += 4) {
		write(base + op + 0x30, 1 + (op + n) % 6);
		write(base + op + 0x40, 24 + (op + 7 * n) % 37);
		write(base + op + 0x50, (((n + op / 4) & 3) << 6) | (17 + (op + n) % 15));
		write(base + op + 0x60, 0x80 | (8 + (op / 4 + n) % 9));
		write(base + op + 0x70, (n + op / 4) % 6);
		write(base + op + 0x80, (((n + op) % 8) << 4) | (4 + n % 12));
	}
	write(base + 0xb0, ((n % 8) << 3) | ((n + channel) % 8));
	write(base + 0xb4, (1 + channel % 3) * 64 + 0x37);
	write(base + 0xa4, 0x1a + (n % 3) * 8);
	write(base + 0xa0, (n * 29 + 127) & 255);
	write(0x28, 0xf0 | (channel >= 3 ? 4 : 0) | (channel % 3));
}

// Exercise all decay rates on either side of envelope transitions. Split
// at callback and prepare boundaries and check the new note after release.
void envelopes(np2_ymfm_model model) {
	Capture record{__func__, names[model], 44100};
	const unsigned channels = model == NP2_YM2203 ? 3 : 6;
	auto a = device(model, 44100), b = device(model, 44100);
	auto write = [&](unsigned reg, unsigned data) {
		for (auto *chip : {a.get(), b.get()}) np2_ymfm_write(chip, reg, data);
	};
	auto compare = [&](unsigned frames) {
		auto actual = render(a.get(), frames, normal, 256);
		REQUIRE(actual == render(b.get(), frames, normal, 1));
		REQUIRE(save(a.get()) == save(b.get()));
		record(actual);
	};
	constexpr unsigned lengths[] = {15, 16, 17, 127, 128, 129, 511, 1024, 4095, 4096, 4097};
	write(0x29, 0x83);
	for (unsigned n = 0; n < 128; ++n) {
		const unsigned ch = n % channels;
		const unsigned base = (ch >= 3 ? 0x100 : 0) + ch % 3;
		write(0x28, (ch >= 3 ? 4 : 0) | (ch % 3));
		compare(1 + n % 83);
		note(write, ch, n);
		write(0x22, n & 15);
		for (unsigned op = 0; op < 16; op += 4) {
			write(base + op + 0x50, (n * 17 + op) & 255);
			write(base + op + 0x60, (n + op) & 31);
			write(base + op + 0x70, (n * 7 + op) & 31);
			write(base + op + 0x90, n % 13 == 0 ? (8 | (n & 7)) : 0);
		}
		compare(lengths[n % std::size(lengths)]);
	}
}

// Exercise every square-wave mixer and edge positions around the fast
// path threshold. Noise or envelope writes must immediately take effect.
void tone_edges(np2_ymfm_model model, unsigned rate) {
	Capture record{__func__, names[model], rate};
	auto d = device(model, rate), single = device(model, rate);
	auto write = [&](unsigned reg, unsigned data) {
		writer(d.get())(reg, data);
		writer(single.get())(reg, data);
	};
	auto compare = [&](unsigned count) {
		auto actual = render(d.get(), count, normal, count);
		REQUIRE(actual == render(single.get(), count, normal, 1));
		REQUIRE(save(d.get()) == save(single.get()));
		return actual;
	};
	std::mt19937 random(0x2203);
	for (unsigned i = 0; i < 320; ++i) {
		if (i % 8 == 0) {
			write(0x2d, 0);
			write(0x2d + (i / 8) % 3, 0);
		}
		for (unsigned c = 0; c < 3; ++c) {
			unsigned period = i % 9 == 0 ? 15 + c : 16 + (random() % 4080);
			write(c * 2, period); write(c * 2 + 1, period >> 8);
			write(c + 8, i % 19 == 0 ? 16 : random() & 15);
		}
		write(6, i); write(11, i); write(13, i);
		write(7, (i % 17 ? 0x38 : 0) | (i & 7));
		const unsigned count = random() % 450 + 1;
		record(compare(count));
		if (i % 13 == 0) record(save(d.get()));
	}
	record(save(d.get()));

	// Equal periods make two or three edges coincide. Change frequency
	// at a callback boundary, even when the counter exceeds its new
	// period. Keep a mix of DC, moving and silent channels in the ring.
	write(0x2d, 0);
	for (unsigned i = 0; i < 64; ++i) {
		constexpr unsigned periods[] = {4095, 0, 1, 2, 8, 15, 16, 62, 67, 68, 122, 125, 136, 145, 275, 376, 512, 500, 2051};
		constexpr unsigned lengths[] = {15, 16, 31, 32, 33, 67, 128, 257, 491, 2049};
		for (unsigned c = 0; c < 3; ++c) {
			unsigned period = periods[(i + (i & 1 ? c : 0)) % std::size(periods)];
			write(2 * c, period); write(2 * c + 1, period >> 8);
			write(8 + c, i % 9 == c ? 0 : 15);
		}
		write(7, 0x38 | (i % 3 == 0 ? 0 : i & 7));
		compare(lengths[i % std::size(lengths)]);
		if (i % 7 == 0) {
			write(7, 0); write(9, 16);
			compare(129);
			auto state = save(d.get());
			d = device(model, rate);
			REQUIRE(np2_ymfm_load(d.get(), state.data(), uint32_t(state.size())));
		}
	}

	// Clock tone, noise and envelope edges together, and just either
	// side of a callback boundary. Reconnect a previously inaudible
	// source without resetting its counter, including after a load.
	for (unsigned shape = 0; shape < 16; ++shape) {
		write(0x2d, 0);
		write(0x2d + shape % 3, 0);
		write(13, shape);
		for (unsigned i = 0; i < 16; ++i) {
			constexpr unsigned lengths[] = {16, 17, 31, 32, 33, 64, 128, 257};
			constexpr unsigned periods[] = {65535, 0, 1, 4, 5, 13, 62, 125, 197, 256, 4095, 511};
			const unsigned period = periods[(shape + i) % std::size(periods)];
			for (unsigned c = 0; c < 3; ++c) {
				const unsigned pitch = (period + (i & 1 ? c : 0)) & 4095;
				write(2 * c, pitch); write(2 * c + 1, pitch >> 8);
				write(8 + c, i % 7 == c ? 0 : i % 3 == c ? 15 : 16);
			}
			write(6, (shape * 9 + i) & 31);
			write(11, period); write(12, period >> 8);
			write(7, i == 12 ? 0x3f : (shape * 13 + 3 * i) & 63);
			compare(lengths[i % std::size(lengths)]);
			if (i == 12) {
				auto state = save(d.get());
				d = device(model, rate);
				REQUIRE(np2_ymfm_load(d.get(), state.data(), uint32_t(state.size())));
			}
		}
	}
}

void parity(np2_ymfm_model model, unsigned rate) {
	Capture record{__func__, names[model], rate};
	auto a = device(model, rate), b = device(model, rate);
	auto write = [&](unsigned r, unsigned v) {
		np2_ymfm_write(a.get(), r, v);
		np2_ymfm_write(b.get(), r, v);
	};
	std::mt19937 random(0x9821);
	auto mix = normal;
	for (unsigned i = 0; i < 260; ++i) {
		if (i == 3) program(write, 1);
		if (i == 8) program(write, model == NP2_YM2203 ? 3 : 6, 4, 13, true);
		if (i == 22) square(write);
		if (i == 28) {
			write(0x27, 0x85);
			np2_ymfm_timer_a(a.get());
			np2_ymfm_timer_a(b.get());
		}
		if (i == 31) write(0x27, 0);
		if (i > 36) {
			for (unsigned j = 0; j < 4; ++j) {
				unsigned reg = random() % 0xb8;
				if (reg >= 0x30 && (random() & 1)) reg += 0x100;
				write(reg, random());
			}
			if (i % 10 == 0) write(0x28, random() & 0xf6);
			if (i % 17 == 0) write(0x2d + random() % 3, 0);
			mix = {uint8_t(random() % 129), uint8_t(random() % 129),
			       uint8_t(random() & 1), uint8_t(random() & 1),
			       uint8_t(random() % 25), uint8_t(random() % 25), uint8_t(random() & 1), uint8_t(i % 3)};
		}
		unsigned count = i < 3 ? 2049 : random() % 267 + 1;
		auto out = render(a.get(), count, mix, count);
		REQUIRE(out == render(b.get(), count, mix, 1 + random() % 17));
		record(out);
		if (i % 19 == 0) {
			auto snapshot = save(a.get());
			REQUIRE(snapshot == save(b.get()));
			record(snapshot);
			b = device(model, rate);
			REQUIRE(np2_ymfm_load(b.get(), snapshot.data(), uint32_t(snapshot.size())));
			REQUIRE(save(b.get()) == snapshot);
		}
	}
	auto valid = save(a.get());
	auto damaged = valid;
	damaged[damaged.size() / 2] ^= 1;
	REQUIRE(!np2_ymfm_load(a.get(), nullptr, 0));
	REQUIRE(!np2_ymfm_load(a.get(), valid.data(), NP2_YMFM_STATE_MAX + 1));
	REQUIRE(!np2_ymfm_load(a.get(), valid.data(), uint32_t(valid.size() - 1)));
	REQUIRE(!np2_ymfm_load(a.get(), damaged.data(), uint32_t(damaged.size())));
	REQUIRE(save(a.get()) == valid);
	auto other = device(model == NP2_YM2608 ? NP2_YMF288 : NP2_YM2608, rate);
	REQUIRE(!np2_ymfm_load(other.get(), valid.data(), uint32_t(valid.size())));
	const unsigned new_rate = rate == 48000 ? 96000 : 48000;
	auto moved = device(model, new_rate);
	record.new_rate = new_rate;
	REQUIRE(np2_ymfm_load(moved.get(), valid.data(), uint32_t(valid.size())));
	record(render(moved.get(), 1027));
}

// Optional long run. Save on either side of a register write, including
// keys that have not been clocked yet. Keep a separate device running one
// frame at a time so a save that itself alters the sound is observable.
void stress() {
	std::mt19937 random(0x594d464d);
	unsigned frames = 0, intervals = 0;
	for (unsigned rate : {11025, 41600, 44100, 48000, 88200, 96000, 384000}) {
		for (auto model : chips) {
			Capture record{__func__, names[model], rate};
			auto single = device(model, rate), block = device(model, rate);
			auto write = [&](unsigned reg, unsigned value) {
				writer(single.get())(reg, value);
				writer(block.get())(reg, value);
			};
			auto mix = normal;
			for (unsigned i = 0; i < 256; ++i) {
				const unsigned tl = i % 6 == 0 ? 127 : i % 6 == 1 ? 0 : random() % 114;
				if (i % 4 == 0) {
					program(write, model == NP2_YM2203 ? 3 : 6, (i >> 2) & 7, tl, i % 16 == 8);
					for (unsigned ch : {0, 1, 2, 4, 5, 6})
						if (ch == 2 || random() % 2) write(0x28, ch);
					write(0x27, 0x85);
					for (auto *d : {single.get(), block.get()}) np2_ymfm_timer_a(d);
				}
				if (i % 4 == 3) {
					write(0x27, 0);
					write(0x4e, tl);
					unsigned slot = random() % 4;
					write(0x40 + 4 * slot + random() % 3, tl);
					write(0x50 + random() % 3, 0x1f);
					unsigned channel = random() % 3;
					write(0x90 + channel, random() % 16);
					write(0x2d, 0);
					write(0x2d + random() % 3, 0);
					for (unsigned r = 0; r <= 13; ++r) write(r, random());
				}
				if (i % 9 == 3) write(0x22, 8 | (random() % 8));
				if (i % 7 == 3) write(0x28, (random() & 0xf0) | 2);
				if (i % 13 == 6) write(0xb6, random());
				if (i % 13 == 8) write(0x29, random());
				if (i % 13 == 9) write(0x2a, random());
				if (i % 13 == 10) write(0x2b, random() & 128);

				auto state = save(block.get());
				if (i % 3 != 2) {
					block = device(model, rate);
					REQUIRE(np2_ymfm_load(block.get(), state.data(), uint32_t(state.size())));
					REQUIRE(state == save(block.get()));
				}
				mix.extended = i % 19 != 7;
				mix.stereo = i % 29 != 26;
				unsigned count = i % 4 == 1 ? 3000 + random() % 7300 :
				                 i % 4 == 0 ? 1 + random() % 96 : 1 + random() % 600;
				auto expected = render(single.get(), count, mix, 1);
				auto actual = render(block.get(), count, mix, i % 5 == 1 ? count : 8 + random() % 390);
				auto end = save(block.get());
				if (expected != actual || (i % 4 == 3 && save(single.get()) != end)) {
					std::fprintf(stderr, "Mismatch at %u Hz, %s, interval %u\n", rate, names[model], i);
					std::exit(1);
				}
				record(actual);
				record(end);
				frames += count;
				++intervals;
			}
		}
	}
	std::printf("OPN save and render checks passed for %u intervals, %u frames\n", intervals, frames);
}


int peak(const Audio &v, unsigned side = 0) {
	int result = 0;
	for (size_t i = side; i < v.size(); i += 2) result = std::max(result, std::abs(v[i]));
	return result;
}

// YM2608 SSG-EG cases from the ymfm-fix hardware notes, issues 49/50.
// The part under test is FM slot 4, independent of the SSG square-wave output.
void ssg_eg() {
	constexpr unsigned rate = 48000;
	auto setup = [](unsigned mode, unsigned decay) {
		auto chip = device(NP2_YM2608, rate);
		auto write = writer(chip.get());
		program(write, 1);
		write(0x28, 0);
		write(0x8c, 0xff);
		write(0x6c, decay);
		write(0x9c, mode);
		write(0xa4, 0x1e); // block 3, key scaling adds one
		write(0xa0, 0x15);
		render(chip.get(), rate / 50);
		return chip;
	};
	// Measure successive peaks every millisecond. A falling sawtooth
	// has a steep positive jump at its reset, a rising one the reverse.
	auto edge = [](const Audio &audio) {
		constexpr size_t window = 2 * rate / 1000;
		int last = -1, rise = 0, fall = 0;
		for (size_t i = 0; i + window <= audio.size(); i += window) {
			int top = 0;
			for (size_t j = i; j < i + window; j += 2) top = std::max(top, std::abs(audio[j]));
			if (last >= 0) {
				rise = std::max(rise, top - last);
				fall = std::max(fall, last - top);
			}
			last = top;
		}
		return rise - fall;
	};
	struct Change { unsigned from, to; };
	constexpr Change changes[] = {{8, 12}, {12, 8}, {0, 12}, {8, 8}};
	for (auto mode : changes) {
		auto chip = setup(mode.from, 18);
		auto write = writer(chip.get());
		write(0x28, 0x80);
		render(chip.get(), rate / 100);
		const int before = edge(render(chip.get(), rate * 19 / 100));
		write(0x9c, mode.to);
		render(chip.get(), rate / 100);
		const int after = edge(render(chip.get(), rate * 29 / 100));
		if (!mode.from) REQUIRE(std::abs(before) < 1000);
		else REQUIRE(mode.from == 8 ? before > 4000 : before < -4000);
		REQUIRE(mode.to == 8 ? after > 4000 : after < -4000);
	}
	// Hold after decay can end at full amplitude or in silence. Which
	// note does so depends on the envelope phase when the note starts.
	for (unsigned mode : {0x0b, 0x0d}) {
		auto chip = setup(mode, 25);
		auto write = writer(chip.get());
		unsigned silent = 0;
		for (unsigned i = 0; i < 100; ++i) {
			write(0x28, 0x80);
			render(chip.get(), rate / 50);
			const int top = peak(render(chip.get(), rate * 3 / 100));
			REQUIRE(top == 0 || top > 8000);
			if (top == 0) ++silent;
			write(0x28, 0);
			render(chip.get(), rate / 50);
		}
		REQUIRE(silent > 0 && silent < 100);
		std::printf("YM2608 SSG-EG %02x: %u of 100 holds silent\n", mode, silent);
	}
}

void levels(np2_ymfm_model model, unsigned rate, bool speak = false) {
	// 998.4 Hz at SSG period 125. Integrate exactly 1664 cycles to
	// exclude overshoot at the edges. Measure the sinusoidal carrier by RMS.
	const unsigned count = rate * 5 / 3;
	auto fm = device(model, rate);
	auto mix = normal;
	mix.speak_board = speak;
	program(writer(fm.get()), 1);
	render(fm.get(), rate / 6, mix);
	auto signal = render(fm.get(), count, mix);
	double squares = 0;
	for (unsigned i = 0; i < count; ++i) squares += double(signal[2*i]) * signal[2*i];
	double amplitude = std::sqrt(2 * squares / count);
	REQUIRE(std::abs(amplitude - 8180.0) < 90);
	auto muted = mix;
	muted.fm = 0;
	REQUIRE(peak(render(fm.get(), 2048, muted)) == 0);
	mix.fm = 128;
	REQUIRE(std::abs(peak(render(fm.get(), 2048, mix)) / amplitude - 2) < 0.02);
	if (model == NP2_YM3438) return;
	auto ssg = device(model, rate);
	square(writer(ssg.get()));
	render(ssg.get(), rate / 6, mix);
	auto square_out = render(ssg.get(), count, mix);
	double c = 0, s = 0, dc = 0;
	for (unsigned i = 0; i < count; ++i) {
		double angle = 2 * pi * 1664 * i / count;
		c += std::cos(angle) * square_out[i * 2];
		s += std::sin(angle) * square_out[i * 2];
		dc += square_out[i * 2];
	}
	double ratio = std::hypot(c, s) * (pi / (2 * count)) / amplitude;
	std::printf("%s%s at %u Hz: FM %.1f, SSG %.2f%%, DC %.2f\n",
		names[model], speak ? " Speak" : "", rate, amplitude, 100 * ratio, dc / count);
	REQUIRE(std::abs(dc / count) < 1);
	REQUIRE(std::abs(ratio - (model == NP2_YM2203 || speak ? 0.3 : 0.25)) < 0.003);
	muted.ssg = 0;
	REQUIRE(peak(render(ssg.get(), 2048, muted)) == 0);
	mix.ssg = 128;
	auto high = render(ssg.get(), count, mix);
	REQUIRE(std::abs(peak(high) - 2 * peak(square_out)) <= 2);
}

// A register-only state holds key data for two banks, even on a 26K.
// Restore each channel in isolation, including the upper bank on OPNA.
void register_state(np2_ymfm_model model) {
	const unsigned channels = model == NP2_YM2203 ? 3 : 6;
	for (unsigned ch = 0; ch < channels; ++ch) {
		auto direct = device(model, 44100), restored = device(model, 44100);
		uint8_t regs[512]{}, keys[8] = {0, 1, 2, 3, 4, 5, 6, 7};
		regs[7] = 0xbf;
		program([&](unsigned reg, unsigned value) {
			if (reg == 0x28) {
				if ((value & 7) != ch + (ch >= 3)) return;
				keys[value & 7] = uint8_t(value);
			} else regs[reg] = uint8_t(value);
			np2_ymfm_write(direct.get(), reg, value);
		}, channels);
		np2_ymfm_restore_registers(restored.get(), regs, keys, 0);
		auto expected = render(direct.get(), 2048);
		REQUIRE(peak(expected) > 8000);
		REQUIRE(render(restored.get(), 2048) == expected);
	}
}

void pan() {
	auto d = device(NP2_YM2608, 48000);
	auto write = writer(d.get());
	program(write, 1);
	write(0xb4, 0x80);
	auto x = render(d.get(), 2048);
	REQUIRE(peak(x) > 8000 && peak(x, 1) == 0);
	auto mix = normal;
	mix.stereo = false;
	render(d.get(), 100, mix);
	x = render(d.get(), 2048, mix);
	REQUIRE(peak(x) == peak(x, 1));
	write(0xb4, 0x40);
	mix.stereo = true;
	render(d.get(), 100, mix);
	x = render(d.get(), 2048, mix);
	REQUIRE(peak(x) == 0 && peak(x, 1) > 8000);
	mix.vr_right = 8;
	x = render(d.get(), 2048, mix);
	REQUIRE(peak(x) > 2000 && peak(x) < 2100);
	program(write, 4);
	for (unsigned i = 0; i < 3; ++i) write(0xb4 + i, 0);
	render(d.get(), 1024);
	REQUIRE(peak(render(d.get(), 1024)) > 8000);
	mix = normal;
	mix.extended = false;
	render(d.get(), 1024, mix);
	REQUIRE(peak(render(d.get(), 1024, mix)) == 0);
	write(0x29, 0x03);
	REQUIRE(peak(render(d.get(), 1024)) == 0);
}

// Cross both ends of the FIR window repeatedly, including a pan
// change and a state load in the middle of a stereo tail.
void stereo_tail() {
	for (unsigned rate : {22050, 44100, 96000, 384000}) {
		auto a = device(NP2_YM2608, rate), b = device(NP2_YM2608, rate);
		auto write = [&](unsigned reg, unsigned data) {
			writer(a.get())(reg, data);
			writer(b.get())(reg, data);
		};
		program(write, 1);
		for (unsigned i = 0; i < 32; ++i) {
			write(0xb4, i % 4 ? 0xc0 : (i & 4 ? 0x40 : 0x80));
			const unsigned n = i % 4 ? 1 + (i * 37 % 191) : 5;
			auto x = render(a.get(), n);
			REQUIRE(x == render(b.get(), n, normal, 1));
			auto state = save(a.get());
			REQUIRE(state == save(b.get()));
			if (i % 4 == 0) REQUIRE(np2_ymfm_load(b.get(), state.data(), uint32_t(state.size())));
		}
	}
}

// Verify every boundary used to advance the half-rate noise counter,
// both sides of a falling period and both parities of the first clock.
void noise_boundaries() {
#ifndef NP2_YMFM_REFERENCE
	ymfm::ymfm_interface intf;
	ymfm::ssg_engine fast(intf), step(intf);
	fast.reset();
	step.reset();
	auto state = [](ymfm::ssg_engine &ssg) {
		Bytes bytes;
		ymfm::ymfm_saved_state save(bytes, true);
		ssg.save_restore(save);
		return bytes;
	};
	for (unsigned span : {14, 224, 448, 672}) {
		for (unsigned period : {31, 1, 0, 2, 7}) {
			fast.write(6, period);
			step.write(6, period);
			for (int delta = -3; delta <= 3; ++delta) {
				unsigned ticks = 2 * std::max(1u, period) * span + delta;
				fast.advance_counters(ticks);
				ymfm::ssg_engine::output_data out;
				for (unsigned i = 0; i < ticks; ++i) { step.clock(); step.output(out); }
				REQUIRE(state(fast) == state(step));
			}
		}
	}
#endif
}

// Advance through many short idle calls and preparation boundaries.
// Restore a playing chip *over* the silent one without a register write.
void resume_idle(np2_ymfm_model model, unsigned rate) {
	auto fast = device(model, rate), step = device(model, rate);
	auto write = [&](unsigned reg, unsigned data) {
		writer(fast.get())(reg, data);
		writer(step.get())(reg, data);
	};
	auto part = [&](unsigned count, np2_ymfm_mix mix = normal) {
		auto out = render(fast.get(), count, mix, count);
		REQUIRE(out == render(step.get(), count, mix, 1));
		REQUIRE(save(fast.get()) == save(step.get()));
		return out;
	};
	auto load = [&](const Bytes &state) {
		for (auto *d : {fast.get(), step.get()})
			REQUIRE(np2_ymfm_load(d, state.data(), uint32_t(state.size())));
	};
	const auto silent = save(fast.get());
	program(write, model == NP2_YM2203 ? 3 : 6);
	part(419);
	const auto playing = save(step.get());
	auto muted = [&] {
		load(silent);
		for (unsigned i = 0; i < 29; ++i)
			for (unsigned n : {256, 65, 16, 15, 1}) part(n);
		part(37);
	};
	muted();
	load(playing);
	REQUIRE(peak(part(531)) > 0);
	muted();
	auto mix = normal;
	mix.stereo = 0;
	part(33, mix);
	part(777);
	if (model == NP2_YM3438) {
		write(0x1b6, 0xc0);
		write(0x2b, 0x80);
		write(0x2a, 0xf8);
		REQUIRE(peak(part(256)) > 0);
		write(0x2b, 0);
		part(19);
	}
	program(write, 1, 7, 127);
	for (unsigned n : {131, 202, 129, 32, 41}) part(n);
	write(0x4c, 3);
	REQUIRE(peak(part(512)) > 0);
}


#ifndef NP2_YMFM_REFERENCE
// Compare both halves of the SSG ring indirectly: the saved copy, plus
// convolutions across every wrap. Exercise the exact sparsity threshold,
// invalidation on single ticks and restoring over populated history.
void ssg_windows() {
	using Stream = np2sound::Stream<1>;
	using Runs = ymfm::ssg_engine::tone_runs;
	Stream block, scalar;
	auto state = [](Stream &stream) {
		Bytes bytes;
		ymfm::ymfm_saved_state save(bytes, true);
		REQUIRE(stream.transfer(save));
		return bytes;
	};
	std::mt19937 random(0x2608);
	unsigned accepted = 0, dense = 0;
	for (unsigned rate : {11025, 22050, 44100, 48000, 88200, 96000, 249600, 8000}) {
		np2sound::Filter f(rate, 32);
		block.select(f);
		scalar.select(f);
		for (unsigned i = 0; i < 160; ++i) {
			// Up to 16 runs at once. Arbitrary first edge and levels
			// model a change of period, mixer or amplitude mid-window.
			Runs source{};
			source.state = random() & 7;
			for (auto &v : source.level) v = i % 7 ? random() % 32765 : 0;
			for (unsigned c = 0; c < 3; ++c) {
				unsigned p = 40 + random() % 440;
				if (i % 8 < 3) p = c ? UINT32_MAX : 35 + i % 8;
				if (i % 8 == 3) p = 1 + c;
				if (i % 8 == 4) p = 512;
				if (i % 8 == 5) p = 103 + c;
				source.period[c] = p;
				source.left[c] = p == UINT32_MAX ? p : 1 + random() % p;
			}
			Runs stepped = source;
			const unsigned count = i % 9 == 0 ? 1 : 16 + random() % 787;
			auto clock = [&](Runs &r) -> ymfm::ymfm_output<1> {
				int16_t value;
				REQUIRE(r.next(1, value) == 1);
				return {{value}};
			};
			unsigned consumed = 0;
			auto check = [&](int32_t actual) {
				int32_t expected[1];
				scalar.sample(f, [&] { return clock(stepped); }, expected);
				REQUIRE(actual == expected[0]);
				++consumed;
			};
			if (count > 1 && Stream::sparse(f, source)) {
				block.tones(f, count, source, check);
				++accepted;
			} else {
				for (unsigned frame = 0; frame < count; ++frame) {
					int32_t level[1];
					block.sample(f, [&] { return clock(source); }, level);
					check(level[0]);
				}
				++dense;
			}
			REQUIRE(consumed == count);
			REQUIRE(source.state == stepped.state);
			for (unsigned c = 0; c < 3; ++c) REQUIRE(source.left[c] == stepped.left[c]);
			auto bytes = state(scalar);
			REQUIRE(state(block) == bytes);
			if (i % 13 == 0) {
				ymfm::ymfm_saved_state load(bytes, false);
				REQUIRE(block.transfer(load));
			}
		}
	}
	REQUIRE(accepted > 600 && dense > 80 && accepted + dense == 1280);
}


// Compare the batched FIR to the streaming path including phase, cursor and
// every history sample, even when clock or output rate changes mid-note.
void filter_batches() {
	using Frame = ymfm::ymfm_output<2>;
	np2sound::Stream<2> stream, batch;
	auto state = [](auto &s) {
		Bytes bytes;
		ymfm::ymfm_saved_state save(bytes, true);
		REQUIRE(s.transfer(save));
		return bytes;
	};
	std::mt19937 random(125);
	bool slow = false, narrow = false, held = false;
	for (unsigned rate : {8000, 11025, 44100, 44101, 48000, 96000, 384000}) {
		for (unsigned divider : {48, 144, 72}) {
			np2sound::Filter f(rate, divider);
			stream.select(f);
			batch.select(f);
			narrow |= f.narrow32;
			for (unsigned pass = 0; pass < 120; ++pass) {
				const unsigned limit = 128;
				const unsigned frames = batch.window(limit, 1 + random() % 300);
				const unsigned n = unsigned(stream.pending(frames));
				REQUIRE(frames && n <= limit);
				slow |= n + f.taps > np2sound::history;
				held |= n == 0;
				Frame input[limit];
				for (unsigned j = 0; j < n; ++j) {
					auto &v = input[j].data;
					v[0] = int32_t(random() % 131072) - 65536;
					v[1] = pass % 7 == 0 && j == 0 ? -v[0] : v[0];
					if (pass % 11 < 3) v[0] = v[1] = 0;
				}
				std::vector<Frame> expected(frames);
				unsigned pos = 0;
				for (auto &pair : expected)
					stream.sample(f, [&] { REQUIRE(pos < n); return input[pos++]; }, pair.data);
				REQUIRE(pos == n);
				unsigned index = 0;
				batch.batch(f, frames, n, [&](unsigned j) {
					REQUIRE(j < n);
					return input[j];
				}, [&](int32_t l, int32_t r) {
					REQUIRE(index < frames);
					REQUIRE(l == expected[index].data[0] && r == expected[index].data[1]);
					++index;
				});
				REQUIRE(index == frames);
				REQUIRE(state(batch) == state(stream));
				REQUIRE(batch.empty() == stream.empty());
			}
		}
	}
	REQUIRE(slow && narrow && held);
}
#endif

void filters() {
	std::mt19937 rnd(42);
	for (unsigned rate : {8000, 11025, 22050, 44100, 48000, 88200, 96000, 192000, 384000}) {
		for (unsigned period : {8, 16, 32, 48, 72, 144}) {
			np2sound::Filter f(rate, period);
			for (unsigned p = 0; p < np2sound::phases; ++p) {
				const auto *t = f.table.data() + p * f.taps;
				int16_t x[np2sound::history];
				int sum = 0;
				int64_t value = 0;
				for (unsigned i = 0; i < f.taps; ++i) {
					sum += t[i];
					if (!f.step.empty()) REQUIRE(f.step[p * f.taps + i] == sum);
					x[i] = p % 3 ? int16_t(rnd()) : int16_t(t[i] < 0 ? -32768 : 32767);
					value += int64_t(t[i]) * x[i];
				}
				REQUIRE(sum == 32768);
				REQUIRE(np2sound::dot(x, t, f.taps) == (value + 16384) >> 15);
				REQUIRE(np2sound::fm_dot(f, x, t) == (value + 16384) >> 15);
				// Exercise both signs at the largest possible magnitudes.
				for (unsigned i = 0; i < f.taps; ++i) x[i] = t[i] < 0 ? 32767 : -32768;
				REQUIRE(np2sound::fm_dot(f, x, t) == np2sound::dot(x, t, f.taps));
			}
		}
	}
}

// NP2's YMF262 permits an off/on pair before another sample is generated.
// Reload the pending request into a new chip. A reset must discard it.
void opl() {
	Capture record{__func__, "YMF262", 0, 0, 4};
	ymfm::ymfm_interface ia, ib;
	ymfm::ymf262 a(ia), b(ib);
	a.reset();
	b.reset();
	auto write = [&](uint8_t r, uint8_t v) { a.write(0, r); a.write(1, v); };
	auto run = [](ymfm::ymf262 &chip) {
		ymfm::ymf262::output_data samples[203];
		np2sound::opl_generate(chip, samples, 203);
		Audio out;
		for (auto &sample : samples) for (int v : sample.data) out.push_back(v);
		return out;
	};
	write(0x20, 1); write(0x23, 0x21); write(0x40, 0x3f); write(0x43, 0);
	write(0x60, 0xf0); write(0x63, 0x60); write(0x80, 15); write(0x83, 15);
	write(0xc0, 0x30); write(0xa0, 0x8f); write(0xb0, 0x36);
	for (unsigned i = 0; i < 10; ++i) run(a);
	write(0xb0, 0x16); write(0xb0, 0x36);
	Bytes bytes;
	ymfm::ymfm_saved_state save_opl(bytes, true);
	a.save_restore(save_opl);
	ymfm::ymfm_saved_state load_opl(bytes, false);
	b.save_restore(load_opl);
	auto out = run(a);
	REQUIRE(peak(out) && out == run(b));
	record(out);
	write(0xb0, 0x16); write(0xb0, 0x36);
	a.reset();
	REQUIRE(peak(run(a)) == 0);
}

using Opl = ymfm::ymf262;

template<class Write>
void program_opl(Write write, unsigned channels) {
	write(0x105, 1);
	for (unsigned ch = 0; ch < channels; ++ch) {
		unsigned bank = ch >= 9 ? 256 : 0;
		unsigned base = bank + ch % 9;
		unsigned op = bank + (ch % 9) / 3 * 8 + ch % 3;
		for (unsigned slot : {op, op + 3}) {
			write(0x20 + slot, 0x21); write(0x40 + slot, 20);
			write(0x60 + slot, 0xf0); write(0x80 + slot, 15);
		}
		write(0xc0 + base, 0x30); write(0xa0 + base, 0x80 + 3 * ch); write(0xb0 + base, 0x36);
	}
}

void opl_parity() {
	Capture record{__func__, "YMF262"};
	ymfm::ymfm_interface ia, ib;
	Opl a(ia), b(ib);
	a.reset(); b.reset();
	auto write = [&](unsigned reg, unsigned data) {
		for (auto *chip : {&a, &b}) {
			chip->write((reg >> 8) * 2, reg & 255);
			chip->write((reg >> 8) * 2 + 1, data);
		}
	};
	auto state = [](Opl &chip) {
		Bytes bytes;
		ymfm::ymfm_saved_state save(bytes, true);
		chip.save_restore(save);
		return bytes;
	};
	auto compare = [&](unsigned count) {
		std::vector<Opl::output_data> x(count), y(count);
		a.generate(x.data(), count);
		np2sound::opl_generate(b, y.data(), count);
		for (unsigned t = 0; t < count; ++t)
			for (unsigned c = 0; c < 4; ++c) REQUIRE(x[t].data[c] == y[t].data[c]);
		auto bytes = state(a);
		REQUIRE(bytes == state(b));
		record(bytes);
	};
	program_opl(write, 0);
	compare(256);
	compare(4097);
	// Phase reset, EG bypass and EG reset can affect even released slots.
	for (unsigned channels : {0, 1}) {
		program_opl(write, channels);
		for (unsigned test : {4, 1, 0x10, 0x15, 0}) {
			write(1, test);
			compare(17);
			compare(4097);
		}
	}
	a.reset(); b.reset();
	program_opl(write, 18);
	for (unsigned i = 0; i < 16; ++i) {
		for (unsigned c = 0; c < 18; ++c) {
			unsigned reg = c % 9 + (c >= 9 ? 256 : 0);
			write(0xc0 + reg, (((i + c) & 15) << 4) | i);
		}
		compare(257);
	}
	for (unsigned mask : {0, 1, 0x15, 0x3f}) {
		write(0x104, mask);
		write(0xbd, 0);
		for (unsigned count : {15, 16, 17, 127, 128, 129, 4095, 4096, 4097}) compare(count);
		write(0x20, 0x61);
		compare(217);
		write(0x20, 0xa1);
		compare(255);
		write(0x20, 0x21);
		write(0xbd, 0x3f);
		compare(211);
	}
	// Non-stationary two- and four-operator voices, without percussion.
	write(0xbd, 0);
	for (unsigned key = 0; key < 32; ++key) {
		write(0x104, (key & 1) ? 0 : 0x3f);
		for (unsigned c = 0; c < 18; ++c) {
			const unsigned bank = c >= 9 ? 256 : 0;
			const unsigned reg = bank + c % 9;
			const unsigned op = bank + (c % 9) / 3 * 8 + c % 3;
			write(0xb0 + reg, 0x16);
			for (unsigned slot : {op, op + 3}) {
				write(0x20 + slot, 1 + c % 5);
				write(0x60 + slot, 0x90 | ((slot + key) & 15));
				write(0x80 + slot, (slot * 13 + key) & 255);
			}
		}
		compare(66 + key);
		for (unsigned c = 0; c < 18; ++c)
			write(0xb0 + (c >= 9 ? 256 : 0) + c % 9, 0x36);
		compare(2047 + key % 3);
	}
	a.reset(); b.reset();
	std::mt19937 random(0x262);
	for (unsigned i = 0; i < 768; ++i) {
		if (i == 5 || i == 60 || i == 121) program_opl(write, i == 5 ? 1 : i == 60 ? 9 : 18);
		if (i < 35) { write(0xe0, i & 7); write(0xe3, i & 7); }
		if (i == 12) { write(0xb0, 0x16); write(0xb0, 0x36); }
		if (i == 20) write(0xb0, 0x16);
		if (i > 30 && i % 9 == 0) write(0xbd, random());
		if (i > 60 && i % 17 == 0) write(0x104, random());
		if (i > 150) {
			for (unsigned j = 0; j < 6; ++j) {
				unsigned reg = random() % 0x200;
				if ((reg & 255) >= 0x20) write(reg, random());
			}
			write(0xb0 + random() % 9, random());
		}
		if (i % 116 == 115) { a.reset(); b.reset(); }
		unsigned count = i % 53 == 0 ? 12003 : random() % 522;
		compare(count);
	}
}

void opl_timing(unsigned seconds) {
	for (unsigned channels : {0, 1, 9, 18}) {
		ymfm::ymfm_interface intf;
		Opl chip(intf);
		chip.reset();
		program_opl([&](unsigned reg, unsigned data) {
			chip.write((reg >> 8) * 2, reg & 255);
			chip.write((reg >> 8) * 2 + 1, data);
		}, channels);
		const unsigned rate = chip.sample_rate(14400000);
		std::vector<Opl::output_data> out(rate * seconds);
		np2sound::opl_generate(chip, out.data(), 1024);
		auto start = std::chrono::steady_clock::now();
		for (unsigned i = 0; i < out.size(); i += 256)
			np2sound::opl_generate(chip, out.data() + i, std::min(256u, unsigned(out.size()) - i));
		double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		int peak = 0; unsigned clipped = 0;
		for (auto &v : out)
			for (int s : v.data) {
				peak = std::max(peak, std::abs(s));
				if (s == 32767 || s == -32768) ++clipped;
			}
		std::printf("%u\topl%u\t%.6f\t%d\t%u\n", rate, channels, ms / seconds, peak, clipped);
	}
}

void timing(unsigned seconds, unsigned rate, bool opn2 = false) {
	const char *labels[] = {"idle", "ssg", "single", "three", "six", "lfo", "quiet", "mixed", "phrase",
	                        "noise", "envelope", "noise-env", "dense"};
	const char *opn2_labels[] = {nullptr, "opn2-dac", "opn2-single", nullptr, "opn2-six",
	                            "opn2-lfo", nullptr, "opn2-fm-dac", "opn2-phrase",
	                            nullptr, nullptr, nullptr, nullptr};
	static_assert(std::size(labels) == std::size(opn2_labels));
	for (unsigned scene = 0; scene < std::size(labels); ++scene) {
		const char *label = opn2 ? opn2_labels[scene] : labels[scene];
		if (!label) continue;
		auto d = device(opn2 ? NP2_YM3438 : NP2_YM2608, rate);
		auto write = writer(d.get());
		if (scene == 1 || scene == 7) {
			if (opn2) {
				write(0x2b, 0x80);
				write(0x2a, 0x91);
			} else square(write);
		}
		if (scene >= 9) {
			write(0, scene == 12 ? 4 : 125);
			write(6, scene == 12 ? 0 : 12);
			write(7, scene == 9 ? 0xb7 : scene == 10 ? 0xbe : 0xb6);
			write(8, scene == 9 ? 15 : 16);
			write(11, scene == 12 ? 1 : 91);
			write(13, 0x0e);
		}
		if (scene >= 2 && scene <= 8) program(write, scene == 2 ? 1 : scene == 3 ? 3 : 6,
			scene <= 3 ? 7 : 4, scene == 6 ? 127 : scene <= 3 ? 0 : 20, scene == 5);
		render(d.get(), 1024);
		Audio out(2 * rate * seconds);
		auto start = std::chrono::steady_clock::now();
		for (unsigned i = 0; i < rate * seconds; i += 256) {
			if (scene == 8) {
				// Rotate through six voices, key off, then change
				// instrument, pitch, pan and levels before retriggering.
				const unsigned n = i / 2048, ch = n % 6;
				if (i % 2048 == 0) write(0x28, (ch >= 3 ? 4 : 0) | (ch % 3));
				if (i % 2048 == 256) note(write, ch, n);
			}
			np2_ymfm_render(d.get(), out.data() + 2 * i, std::min(256u, rate * seconds - i), &normal);
		}
		double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		unsigned clips = 0;
		for (int v : out) if (v > 32767 || v < -32768) ++clips;
		std::printf("%u\t%s\t%.6f\t%d\t%u\n", rate, label, ms / seconds, peak(out), clips);
	}
}
} // namespace

int main(int argc, char **argv) {
	if (argc == 3 && !std::strcmp(argv[1], "--stress")) {
		dump = std::fopen(argv[2], "wb");
		REQUIRE(dump);
		stress();
		finish_capture();
		return 0;
	}
	if (argc == 4 && !std::strcmp(argv[1], "--time")) {
		unsigned seconds = std::atoi(argv[2]), rate = std::atoi(argv[3]);
		REQUIRE(seconds > 0 && seconds <= 60 && rate >= 8000 && rate <= 384000);
		timing(seconds, rate);
		if (rate == 44100) {
			timing(seconds, rate, true);
			opl_timing(seconds);
		}
		return 0;
	}
	if (argc == 2) {
		dump = std::fopen(argv[1], "wb");
		REQUIRE(dump);
	}
	REQUIRE(!np2_ymfm_create(NP2_YM2608, 0));
	REQUIRE(!np2_ymfm_create(NP2_YM2608, 384001));
#ifndef NP2_YMFM_REFERENCE
	filter_batches();
	ssg_windows();
	operator_tables<ymfm::ym2203>();
	operator_tables<ymfm::ym2608>();
	operator_tables<ymfm::ymf262>();
	std::puts("OPN waveform tables and OPN/OPL3 envelope schedules match");
	std::puts("SSG FIR: 1280 windows, including edge limits, wraps and loads, match");
	std::puts("Batched FIR: 2520 blocks, including wrap, clipping and rate changes, match");
#endif
	filters();
	for (unsigned p : {6, 3, 2}) {
		reference<ymfm::ym2203, NP2_YM2203>(p);
		reference<ymfm::ym2608, NP2_YM2608>(p);
	}
	reference<ymfm::ymf288, NP2_YMF288>();
	reference<ymfm::ym3438, NP2_YM3438>();
	ssg_dc();
	opn2_dac();
	for (auto model : chips) {
		register_state(model);
		csm_clock(model);
		opn_test_mode(model);
	}
	ssg_eg();
	for (unsigned rate : {11025, 22050, 44100, 48000, 88200, 96000}) {
		for (auto model : chips) levels(model, rate);
		levels(NP2_YM2608, rate, true);
	}
	pan();
	stereo_tail();
	opl();
	opl_parity();
	silent_clock();
	noise_boundaries();
	for (unsigned rate : {8000, 44100, 96000, 384000})
		for (auto model : chips) resume_idle(model, rate);
	for (auto model : chips) {
		channel_blocks(model);
		sustained(model);
		envelopes(model);
	}
	for (unsigned rate : {11025, 44100, 96000, 384000})
		for (auto model : {NP2_YM2203, NP2_YM2608, NP2_YMF288}) tone_edges(model, rate);
	for (unsigned rate : {44100, 96000})
		for (auto model : chips) wake(model, rate);
	for (unsigned rate : {8000, 11025, 22050, 44100, 48000, 88200, 96000, 192000, 384000})
		for (auto model : chips) parity(model, rate);
	if (dump) finish_capture();
	std::puts("SSG: 3072 noise and envelope transitions match single-frame clocks");
	std::puts("Filters, gains, pan, rate changes, chunking and state checks passed");
}
