// Copyright (c) 2026 shunnag. MIT. Native Yamaha clocks to NP2 host frames.
#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

#if defined(__aarch64__) && !defined(NP2_YMFM_SCALAR)
#include <arm_neon.h>
#endif

namespace np2sound {

// Express the 3.9936 MHz OPN in the same ticks as OPNA. Keeping the exact
// ratio matters, e.g. the FM rate is 55466 2/3 Hz, not an integer.
constexpr uint32_t master = 7987200;
constexpr unsigned phases = 256;
constexpr unsigned history = 512; // power of two, mirrored for contiguous loads

struct Filter {
	uint32_t period;
	unsigned taps;
	std::vector<int16_t> table;
	std::vector<int32_t> step;
	bool narrow32 = false;

	// Windowed sinc. Scale the support with the downsampling ratio. Normalise
	// each phase to the same DC gain after converting the coefficients to Q15.
	Filter(uint32_t rate, uint32_t divider) : period(rate * divider) {
		const double ratio = double(master) / period;
		taps = std::clamp(unsigned(std::ceil(24 * ratio / 8)) * 8, 32u, history);
		table.resize(phases * taps);
#ifndef NP2_YMFM_REFERENCE
		narrow32 = taps == 32;
		// Common SSG divider. Require at least one clock per frame.
		if (divider == 32 && period <= master)
			step.resize(table.size());
#endif
		const double cutoff = 0.88 / std::max(1.0, ratio);
		constexpr double pi = 3.14159265358979323846;
		for (unsigned p = 0; p < phases; ++p) {
			double weights[history], sum = 0;
			for (unsigned i = 0; i < taps; ++i) {
				const double x = double(i) - taps / 2 + double(p) / phases;
				const double w = std::cos(2 * pi * x / taps);
				weights[i] = (0.34 + 0.50*w + 0.16*w*w) *
					(x == 0 ? cutoff : std::sin(pi * cutoff * x) / (pi * x));
				sum += weights[i];
			}
			int16_t *row = table.data() + p * taps;
			int remainder = 32768;
			for (unsigned i = 0; i < taps; ++i) {
				row[i] = int16_t(std::lround(weights[i] * 32768 / sum));
				remainder -= row[i];
			}
			row[taps / 2] += remainder;
			// Bound all partial sums per NEON lane, including -32768
			// samples and negative coefficients. Reject the whole filter
			// if any phase could reach the signed 32-bit limit.
			if (narrow32) {
				uint32_t bound[4] = {};
				for (unsigned i = 0; i < taps; ++i) bound[i & 3] += std::abs(int(row[i]));
				for (auto v : bound) if (v >= 65536) narrow32 = false;
			}
			if (!step.empty()) {
				int32_t integral = 0;
				for (unsigned i = 0; i < taps; ++i)
					step[p * taps + i] = integral += row[i];
			}
		}
	}
};

inline int32_t dot(const int16_t *x, const int16_t *coeff, unsigned n) {
#if defined(__aarch64__) && !defined(NP2_YMFM_SCALAR)
	// Pairwise widening also keeps the negative lobes exact at full scale.
	int64x2_t lo = vdupq_n_s64(0), hi = lo;
#if defined(__clang__)
#pragma clang loop unroll_count(4)
#endif
	for (unsigned i = 0; i < n; i += 8) {
		int16x8_t a = vld1q_s16(x + i), b = vld1q_s16(coeff + i);
		lo = vpadalq_s32(lo, vmull_s16(vget_low_s16(a), vget_low_s16(b)));
		hi = vpadalq_s32(hi, vmull_high_s16(a, b));
	}
	int64_t sum = vaddvq_s64(vaddq_s64(lo, hi));
#else
	int64_t sum = 0;
	for (unsigned i = 0; i < n; ++i)
		sum += int32_t(x[i]) * coeff[i];
#endif
	return int32_t((sum + 16384) >> 15);
}

inline int32_t fm_dot(const Filter &filter, const int16_t *x, const int16_t *coeff) {
#if defined(__aarch64__) && !defined(NP2_YMFM_SCALAR)
	if (filter.narrow32) {
		int32x4_t acc = vdupq_n_s32(0);
		for (unsigned i = 0; i < 32; i += 8) {
			int16x8_t a = vld1q_s16(x + i), b = vld1q_s16(coeff + i);
			acc = vmlal_s16(acc, vget_low_s16(a), vget_low_s16(b));
			acc = vmlal_high_s16(acc, a, b);
		}
		return int32_t((vaddlvq_s32(acc) + 16384) >> 15);
	}
#endif
	return dot(x, coeff, filter.taps);
}

// Only consume ticks belonging to this output interval. The next register
// write may occur before the next frame, even in a one-frame callback.
template<unsigned Channels>
class Stream {
	uint32_t phase = 0, period = 0, cursor = 0;
#ifndef NP2_YMFM_REFERENCE
	// Consecutive equal input pairs, capped at the length of the ring.
	unsigned matching = 0;
	bool known_zero = true;
	// A cache of the newest constant spans in the SSG ring. No change
	// to the chip or the on-disk state. The FM stream has two channels.
	struct Run { uint16_t size; int16_t level; };
	static constexpr unsigned spans = 16;
	std::array<Run, Channels == 1 ? spans : 0> recent{};
	unsigned covered = 0;
#endif
	alignas(16) int16_t data[Channels][2 * history] = {};

public:
	void select(const Filter &filter) {
		if (period == filter.period) return;
		phase = period ? uint32_t(uint64_t(phase) * filter.period / period) : 0;
		period = filter.period;
	}

	// When every previous sample is zero, more zeroes cannot affect
	// the filter. Preserve the exact clock phase and ring position.
	bool empty() {
#ifndef NP2_YMFM_REFERENCE
		if (known_zero) return true;
#endif
		static constexpr int16_t zeros[history] = {};
		for (const auto &line : data)
			if (std::memcmp(line, zeros, sizeof zeros)) return false;
#ifndef NP2_YMFM_REFERENCE
		known_zero = true;
#endif
		return true;
	}

	uint64_t pending(uint32_t frames) const {
		return (phase + uint64_t(frames) * master) / period;
	}

	uint64_t silent(uint32_t frames) {
#ifndef NP2_YMFM_REFERENCE
		if constexpr (Channels == 1) covered = 0;
#endif
		const uint64_t elapsed = phase + uint64_t(frames) * master;
		const uint64_t ticks = elapsed / period;
		phase = uint32_t(elapsed % period);
		cursor = (cursor - uint32_t(ticks)) & (history - 1);
		return ticks;
	}

	template<class Source>
	void sample(const Filter &filter, Source next, int32_t (&out)[Channels]) {
		phase += master;
		while (phase >= period) {
			phase -= period;
			auto source = next();
#ifndef NP2_YMFM_REFERENCE
			known_zero = false;
			if constexpr (Channels == 1) covered = 0;
			else matching = source.data[0] == source.data[1] ? std::min(matching + 1, history) : 0;
#endif
			cursor = (cursor - 1) & (history - 1);
			for (unsigned c = 0; c < Channels; ++c)
				data[c][cursor] = data[c][cursor + history] =
					int16_t(std::clamp(source.data[c], -32768, 32767));
		}
		unsigned row = unsigned(uint64_t(phase) * phases / period);
		const int16_t *coeff = filter.table.data() + row * filter.taps;
		for (unsigned c = 0; c < Channels; ++c) {
#ifndef NP2_YMFM_REFERENCE
			// After a pan change both channels must still include the
			// previous stereo tail until it leaves the whole FIR window.
			if (Channels == 2 && c && matching >= filter.taps) {
				out[c] = out[0];
				break;
			}
#endif
			const int16_t *x = &data[c][cursor];
			out[c] = Channels == 2 ? fm_dot(filter, x, coeff) : dot(x, coeff, filter.taps);
		}
	}

#ifndef NP2_YMFM_REFERENCE
	// Largest number of complete host frames that consume at most
	// limit native samples. Never look past the next register write.
	uint32_t window(unsigned limit, unsigned frames) const {
		return std::min(frames, uint32_t(((limit + 1) * uint64_t(period) - phase - 1) / master));
	}

	template<class Source, class Sink>
	void batch(const Filter &filter, unsigned frames, unsigned n, Source fetch, Sink emit) {
		static_assert(Channels == 2);
		// At very low output rates the FIR can span almost all of the
		// ring. Consume one frame at a time so its tail is not lost.
		if (n + filter.taps > history) {
			unsigned next = 0;
			for (unsigned i = 0; i < frames; ++i) {
				int32_t pair[2];
				sample(filter, [&] { return fetch(next++); }, pair);
				emit(pair[0], pair[1]);
			}
			return;
		}

		// Two contiguous writes across the wrap. Keep the mirrored
		// halves identical so a dot product never has to split.
		known_zero = false;
		const unsigned start = cursor;
		int32_t delta = 0;
		auto fill = [&](unsigned end, unsigned base, unsigned len) {
			for (unsigned i = 0; i < len; ++i) {
				const auto source = fetch(base + i);
				delta |= source.data[0] ^ source.data[1];
				const unsigned pos = end - 1 - i;
				for (unsigned c = 0; c < Channels; ++c)
					data[c][pos] = data[c][pos + history] =
						int16_t(std::clamp(source.data[c], -32768, 32767));
			}
		};
		const unsigned head = std::min(n, start);
		fill(start, 0, head);
		if (head < n) fill(history, head, n - head);
		cursor = (start - n) & (history - 1);

		// Share only when both the preceding tail and this whole block
		// are mono. Underestimating the common tail is safe.
		const bool same = matching >= filter.taps && !delta;
		matching = delta ? 0 : std::min(history, matching + n);
		auto apply = [&](auto mono) {
			const uint32_t whole = master / period, rest = master % period;
			unsigned pos = start;
			for (unsigned i = 0; i < frames; ++i) {
				phase += rest;
				pos = (pos - whole - (phase >= period)) & (history - 1);
				if (phase >= period) phase -= period;
				const unsigned row = unsigned(uint64_t(phase) * phases / period);
				const auto *coeff = filter.table.data() + row * filter.taps;
				const int32_t left = fm_dot(filter, data[0] + pos, coeff);
				const int32_t right = mono ? left : fm_dot(filter, data[1] + pos, coeff);
				emit(left, right);
			}
		};
		if (same) apply(std::true_type{});
		else apply(std::false_type{});
	}

	// In any FIR window, a connected source can change at most
	// ceil(taps / period) times, including a first edge on the next
	// clock. Reserve one more span for a split at the ring boundary.
	template<class Runs>
	static bool sparse(const Filter &filter, const Runs &runs) {
		if (filter.step.empty()) return false;
		unsigned bound = 1;
		for (auto p : runs.period) {
			if (p != UINT32_MAX) bound += 1 + (filter.taps - 1) / p;
		}
		// For denser signals an eight-wide NEON dot is cheaper.
		return bound <= std::min(spans, filter.taps / 8);
	}

	// A window spanning constant levels can use sums of coefficients
	// between each transition. Every row sums to 32768. Round only once.
	template<class Runs, class Sink>
	void tones(const Filter &filter, uint32_t frames, Runs &runs, Sink emit) {
		static_assert(Channels == 1);
		const unsigned taps = filter.taps;
		const uint32_t interval = period;
		uint32_t pos_phase = phase;
		const uint32_t whole = master / interval, rest = master % interval;
		auto needed = [&] {
			pos_phase += rest;
			uint32_t ticks = whole + uint32_t(pos_phase >= interval);
			if (pos_phase >= interval) pos_phase -= interval;
			return ticks;
		};
		unsigned cached = covered;
		auto last = recent;
		if (!cached || known_zero) last = {};
		if (known_zero) {
			last[0].size = history;
			cached = history;
		}
		known_zero = false;
		uint64_t left = pending(frames);
		uint32_t ticks = needed();
		unsigned initial = taps;
		while (left) {
			// Only the first copy can be overwritten until the window
			// has stopped reading the old samples in the second copy.
			const unsigned end = cursor ? cursor : history;
			int16_t level;
			const unsigned n = runs.next(uint32_t(std::min<uint64_t>(left, end)), level);
			left -= n;
			const unsigned begin = end - n;
			// After one complete window, sparse() guarantees all of
			// its spans are available. Keep the last full ring for the
			// next callback, even if the filter changes or a save follows.
			const bool keep = initial || left < history;
			if (keep) std::fill_n(data[0] + begin, n, level);

			unsigned used = 0;
			while (used + ticks <= n) {
				used += ticks;
				const unsigned base = unsigned(uint64_t(pos_phase) * phases / interval) * taps;
				int32_t output;
				if (used >= taps) {
					output = level;
				} else if (used + last[0].size >= taps) {
					const int32_t before = last[0].level;
					const int64_t x = int64_t(level - before) * filter.step[base + used - 1];
					output = before + int32_t((x + 16384) >> 15);
				} else if (used + cached >= taps) {
					const int32_t *sum = filter.step.data() + base;
					int32_t value = last[0].level;
					int64_t total = int64_t(level - value) * sum[used - 1];
					unsigned offset = used + last[0].size;
					for (unsigned i = 1; i < spans && offset < taps; ++i) {
						total += int64_t(value - last[i].level) * sum[offset - 1];
						value = last[i].level;
						offset += last[i].size;
					}
					output = value + int32_t((total + 16384) >> 15);
				} else {
					// Insufficient cached history after a load or a write
					// that changed the set of audible sources.
					assert(initial);
					output = dot(data[0] + end - used, filter.table.data() + base, taps);
				}
				emit(output);
				if (!--frames) break;
				ticks = needed();
			}
			cursor = begin;
			if (keep) std::fill_n(data[0] + begin + history, n, level);
			initial -= std::min(initial, n);
			ticks -= n - used;
			// Adjacent equal levels can straddle the ring boundary.
			// One run holds fewer than 2 * history ticks.
			cached += n;
			if (last[0].level == level && last[0].size < history) {
				last[0].size += n;
			} else {
				cached -= last.back().size;
				std::move_backward(last.begin(), last.end() - 1, last.end());
				last[0] = {uint16_t(n), level};
			}
		}
		recent = last;
		covered = cached;
		phase = pos_phase;
	}
#endif

	template<class State>
	bool transfer(State &state) {
#ifndef NP2_YMFM_REFERENCE
		// Derived information only. Restart conservatively on a load.
		if (!state.saving()) {
			matching = 0;
			known_zero = false;
			covered = 0;
		}
#endif
		state.save_restore(phase);
		state.save_restore(period);
		state.save_restore(cursor);
		if (cursor >= history || (period ? phase >= period : phase != 0)) return false;
		for (auto &line : data) {
			for (unsigned i = 0; i < history; ++i) state.save_restore(line[i]);
			if (!state.saving()) std::copy_n(line, history, line + history);
		}
		return true;
	}
};

} // namespace np2sound
