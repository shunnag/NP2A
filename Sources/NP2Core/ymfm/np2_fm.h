// Copyright (c) 2026 shunnag. MIT. Common to OPN and OPL.
#pragma once

#include <type_traits>

namespace np2sound {
// The pinned engine refreshes its channels after a write and every 4096
// clocks. In CSM mode the refresh can release a key even on a muted voice.
// Use pointers to base members so no downcast or duplicate engine is needed.
template<class Engine>
struct Preparation : Engine {
	static constexpr uint32_t interval = 4096;
	static constexpr auto dirty = &Preparation::m_modified_channels;
	static constexpr auto enabled = &Preparation::m_active_channels;
	static constexpr auto elapsed = &Preparation::m_prepare_count;
	static constexpr auto total = &Preparation::m_total_clocks;
	static constexpr auto envelope = &Preparation::m_env_counter;

	static bool stable(const Engine &fm, uint64_t ticks) {
		return !(fm.*dirty) && ticks <= interval && fm.*elapsed <= interval - ticks;
	}

	// OPN's envelope counter visits low bits 0, 1, 2, skipping 3.
	// Unsigned wrap is part of the clock. ticks is at most interval.
	static uint32_t opn_counter(uint32_t first, uint32_t ticks) {
		return first + ticks + (ticks + (first & 3)) / 3;
	}

	// Between prepare() calls, clock(0) changes only these counters
	// and the LFO. OPL has a noise source even with modulation off.
	static bool advance_opn(Engine &fm, uint32_t ticks) {
		if constexpr (Engine::OUTPUTS != 4) {
			static_assert(std::remove_reference_t<decltype(fm.regs())>::EG_CLOCK_DIVIDER == 3);
			auto &env = fm.*envelope;
			if (!fm.regs().lfo_enable() && (env & 3) < 3) {
				if (ticks) fm.regs().clock_noise_and_lfo(); // disabled AM is 0x3f on OPNA
				fm.*total += ticks;
				fm.*elapsed += ticks;
				env = opn_counter(env, ticks);
				return true;
			}
		}
		return false;
	}
};
} // namespace np2sound

#ifndef NP2_YMFM_REFERENCE
namespace ymfm {
inline uint32_t attenuation_to_volume(uint32_t input);
}

namespace np2sound {
// Precompute attenuation shifts once from ymfm-fix's own power table.
// OPN and YMF262 waves use at most 12 magnitude bits, envelopes use
// 10 bits shifted left twice. Larger shifts than 12 always return zero.
struct Levels {
	Levels() {
		for (unsigned i = 0; i < 13 * 256; ++i) table[i] = int16_t(ymfm::attenuation_to_volume(i));
	}
	int32_t at(uint32_t wave, uint32_t env) const {
		const uint32_t index = (wave & 0x7fff) + 4 * env;
		assert(index < 8192);
		const int32_t value = table[index];
		return (wave & 0x8000) ? -value : value;
	}
	int16_t table[8192] = {};
};
static const Levels levels;

// Finish the eight OPN algorithms with the chip's shift and saturation order.
template<class Slot>
inline int carriers(unsigned alg, int a, Slot slot, unsigned shift, int limit) {
	using ymfm::clamp;
	int b = 0, c = 0, d;
	switch (alg) {
	case 0: d = slot(3, slot(2, slot(1, a))); break;
	case 1: d = slot(3, slot(2, a + slot(1))); break;
	case 2: d = slot(3, a + slot(2, slot(1))); break;
	case 3: d = slot(3, slot(1, a) + slot(2)); break;
	case 4: b = slot(1, a); d = slot(3, slot(2)); break;
	case 5: b = slot(1, a); c = slot(2, a); d = slot(3, a); break;
	case 6: b = slot(1, a); c = slot(2); d = slot(3); break;
	default: b = slot(1); c = slot(2); d = slot(3); break;
	}
	int v = d >> shift;
	if (alg == 7) v = clamp(v + (a >> shift), -limit - 1, limit);
	if (alg >= 4) v = clamp(v + (b >> shift), -limit - 1, limit);
	if (alg >= 5) v = clamp(v + (c >> shift), -limit - 1, limit);
	return v;
}

// OPN uses the same sine wave for every slot. OPL3 has eight waveforms
// and continues to use the per-operator attenuation lookup above.
const int16_t *opn_sine(unsigned attenuation);

// A channel between envelope, modulation and register changes. This helper
// only touches phase accumulators and feedback, exactly the fields that
// progress while all its operators have fixed levels.
struct Sustained {
	// Only channels with stationary envelopes, no SSG-EG and no
	// phase modulation reach this path. Unsigned arithmetic advances
	// by any tick count, including a product of 0xffffffff, without
	// substituting that value for the dynamic step sentinel.
	template<class Engine>
	static void advance(Engine &fm, uint32_t mask, uint32_t ticks) {
		for (unsigned c = 0; c < Engine::CHANNELS; ++c) {
			if (!(mask & (1u << c))) continue;
			for (auto *op : fm.debug_channel(c)->m_op) {
				if constexpr (Engine::OUTPUTS == 4) {
					if (!op) continue; // two-operator or reassigned OPL channel
				}
				op->m_phase += op->m_cache.phase_step * ticks;
			}
		}
	}

	// A released OPN channel can still have stale feedback samples.
	// An SSG-EG mode change can also leave direction to clear.
	template<class Reg>
	static bool settled(const ymfm::fm_channel<Reg> &ch, bool quiet) {
		static_assert(Reg::OPERATORS == 4 * Reg::CHANNELS);
		if (quiet && (ch.m_feedback[0] || ch.m_feedback[1] || ch.m_feedback_in)) return false;
		for (auto *op : ch.m_op)
			if (op->m_ssg_direction) return false;
		return true;
	}

	template<bool opl>
	struct Slot {
		uint32_t phase, step, env;
		const std::conditional_t<opl, uint16_t, int16_t> *wave;

		Slot() = default;
		template<class Reg>
		Slot(ymfm::fm_operator<Reg> *op, uint32_t am)
			: phase(op->m_phase), step(op->m_cache.phase_step),
			  env(op->m_env_attenuation > op->EG_QUIET ? 1023 : op->envelope_attenuation(am)) {
			if constexpr (opl) wave = op->m_cache.waveform;
			else wave = opn_sine(env);
			static_assert(Reg::WAVEFORM_LENGTH == 1024 && !Reg::EG_LOW_PRECISION && !Reg::EG_HAS_REVERB);
		}

		int sample(int mod) {
			phase += step;
			const unsigned index = ((phase >> 10) + mod) & 1023;
			if constexpr (opl) return levels.at(wave[index], env);
			else return wave[index];
		}
	};

	template<unsigned shift, int limit, class Reg>
	static void mix(ymfm::fm_channel<Reg> &ch, ymfm::ymfm_output<Reg::OUTPUTS> *dst, unsigned n) {
		// OPL3's two-operator mode has four output buses. Four-operator
		// OPL3 and percussion use ymfm-fix's original output path.
		constexpr bool pair = Reg::OUTPUTS == 4;
		static_assert(!pair || !Reg::MODULATOR_DELAY);
		const auto &r = ch.m_regs;
		const unsigned off = ch.m_choffs;
		const unsigned am = r.lfo_am_offset(off);
		const unsigned fb = r.ch_feedback(off), alg = r.ch_algorithm(off);
		const unsigned routes = r.ch_output_0(off) | (r.ch_output_1(off) << 1) |
		                        (r.ch_output_2(off) << 2) | (r.ch_output_3(off) << 3);
		int first = ch.m_feedback[0], second = ch.m_feedback[1], input = ch.m_feedback_in;
		Slot<pair> a(ch.m_op[0], am), b(ch.m_op[1], am);
		Slot<pair> c, d;
		if constexpr (!pair) {
			c = Slot<pair>(ch.m_op[2], am);
			d = Slot<pair>(ch.m_op[3], am);
			// With three silent operators, all eight algorithms reduce
			// to the last carrier. Three ticks also clear the feedback.
			if (n >= 3 && std::min({a.env, b.env, c.env}) >= 13 * 64) {
				for (unsigned i = 0; i < n; ++i) {
					const int v = d.sample(0) >> shift;
					for (unsigned j = 0; j < Reg::OUTPUTS; ++j)
						if (routes & (1u << j)) dst[i].data[j] += v;
				}
				ch.m_op[0]->m_phase += n * a.step;
				ch.m_op[1]->m_phase += n * b.step;
				ch.m_op[2]->m_phase += n * c.step;
				ch.m_op[3]->m_phase = d.phase;
				ch.m_feedback[0] = ch.m_feedback[1] = ch.m_feedback_in = 0;
				return;
			}
		}
		for (unsigned i = 0; i < n; ++i) {
			first = second;
			second = input;
			input = a.sample(fb ? (first + second) >> (10 - fb) : 0);
			int v;
			if constexpr (pair) {
				// Two unshifted 14-bit outputs fit without clipping.
				v = (alg & 1) ? input + b.sample(0) : b.sample(input >> 1);
			} else {
				auto slot = [&](unsigned j, int mod = 0) {
					return (j == 1 ? b : j == 2 ? c : d).sample(mod >> 1);
				};
				v = carriers(alg, input, slot, shift, limit);
			}
			for (unsigned j = 0; j < Reg::OUTPUTS; ++j)
				dst[i].data[j] += ((routes >> j) & 1) ? v : 0;
		}
		ch.m_feedback[0] = int16_t(first);
		ch.m_feedback[1] = int16_t(second);
		ch.m_feedback_in = int16_t(input);
		ch.m_op[0]->m_phase = a.phase;
		ch.m_op[1]->m_phase = b.phase;
		if constexpr (!pair) {
			ch.m_op[2]->m_phase = c.phase;
			ch.m_op[3]->m_phase = d.phase;
		}
	}
};


// Between register writes and ymfm-fix's periodic prepare() calls, each FM
// channel owns its operators and feedback. Clock global state in sample order,
// then each channel in turn. OPL percussion uses phases across channels.
template<class Engine, bool opn2 = false>
struct ChannelBlock {
	// YM3438 shares OPNA registers but clips the sum after each
	// carrier at 9-bit precision. Match ym3438::generate() exactly.
	static constexpr unsigned shift = opn2 ? 5 : Engine::OUTPUTS == 2 ? 1 : 0;
	static constexpr int limit = opn2 ? 256 : 32767;
	static constexpr unsigned span = 128;
	static constexpr unsigned minimum = 12;

	// ymfm caches the high bits of the target. OPN compares six bits,
	// OPL3 five. Using a threshold would also accept a skipped band.
	template<class Reg>
	static bool at_sustain(uint32_t level, uint32_t target) {
		return (level >> Reg::EG_SUSTAIN_SHIFT) == target;
	}

	// Return only the ticks *before* the first possible envelope event.
	// SSG-EG may change direction or restart a phase on any tick.
	template<class Reg>
	static unsigned fixed_span(ymfm::fm_channel<Reg> *ch, uint32_t first, unsigned count) {
		unsigned fastest = 0;
		for (unsigned i = 0; i < 4; ++i) {
			auto *op = ch->debug_operator(i);
			if (!op) continue;
			if (op->regs().op_ssg_eg_enable(op->opoffs())) return 0;
			const auto state = op->debug_eg_state();
			const auto &cache = op->debug_cache();
			const auto level = op->debug_eg_attenuation();
			if (state == ymfm::EG_RELEASE && level == 0x3ff) continue;
			// ymfm tests both state transitions before testing the rate.
			if ((state == ymfm::EG_ATTACK && level == 0) ||
			    (state == ymfm::EG_DECAY && at_sustain<Reg>(level, cache.eg_sustain))) return 0;
			fastest = std::max(fastest, unsigned(cache.eg_rate[state]));
		}
		if (!fastest) return count;
		constexpr unsigned divider = Reg::EG_CLOCK_DIVIDER;
		static_assert(divider == 1 || divider == 3);
		// The low two bits cycle through 0, 1, 2 on OPN and stay at
		// zero on OPL3. Only a low value of zero clocks the envelope.
		// clock_envelope() uses the high bits of that tick and
		// only steps when (counter << (rate / 4)) has 11 zero low bits.
		// All four periods are powers of two, so the fastest covers all.
		const unsigned step = 1u << (11 - std::min(11u, fastest >> 2));
		const uint32_t next = (first + 3) >> 2;
		const unsigned wait = (0u - next) & (step - 1);
		const unsigned phase = first & 3;
		if (phase >= divider) return 0;
		return std::min(count, (phase ? divider - phase : 0) + wait * divider);
	}

	// Use ymfm-fix itself to find spans with identical AM and PM. Compute
	// dynamic phase steps once per span, restoring the cache afterwards.
	static void modulated(Engine &fm, typename Engine::output_data *dst, uint32_t ticks,
	                      uint32_t active, uint32_t play) {
		static_assert(Engine::OPERATORS <= 32);
		auto preview = fm.regs();
		struct Lfo : decltype(preview) {
			static auto amplitude() { return &Lfo::m_lfo_am; }
		};
		int32_t next_pm = preview.clock_noise_and_lfo();
		while (ticks) {
			const int32_t pm = next_pm;
			const auto am = preview.*Lfo::amplitude();
			unsigned n = 1;
			for (; n < ticks; ++n) {
				next_pm = preview.clock_noise_and_lfo();
				if (next_pm != pm || preview.*Lfo::amplitude() != am) break;
			}
			constexpr auto dynamic = ymfm::opdata_cache::PHASE_STEP_DYNAMIC;
			uint32_t changed = 0;
			bool fallback = false;
			for (unsigned i = 0; i < Engine::OPERATORS; ++i) {
				auto *op = fm.debug_operator(i);
				auto &cache = op->debug_cache();
				if (cache.phase_step != dynamic) continue;
				cache.phase_step = fm.regs().compute_phase_step(op->choffs(), op->opoffs(), cache, pm);
				// A real phase increment may also equal ymfm's sentinel.
				// In that case the original clock must see the actual PM.
				fallback |= cache.phase_step == dynamic;
				changed |= 1u << i;
			}
			if (!fallback) {
				generate_channels(fm, dst, n, active, play);
			} else {
				for (unsigned i = 0; i < n; ++i) {
					fm.clock(active);
					fm.output(dst[i].clear(), shift, limit, play & active);
				}
			}
			for (unsigned i = 0; i < Engine::OPERATORS; ++i)
				if (changed & (1u << i)) fm.debug_operator(i)->debug_cache().phase_step = dynamic;
			dst += n;
			ticks -= n;
		}
	}

	static bool generate(Engine &fm, typename Engine::output_data *dst, uint32_t ticks,
	                     uint32_t active, uint32_t play) {
		if (YMFM_DEBUG_LOG_WAVFILES || ticks < minimum || !Preparation<Engine>::stable(fm, ticks))
			return false;
		if constexpr (Engine::OUTPUTS == 4) {
			// OPL AM and PM depend on the exact global sample. Keep
			// the original loop for either form of modulation.
			if (fm.regs().rhythm_enable()) return false;
			for (unsigned i = 0; i < Engine::OPERATORS; ++i) {
				auto offset = fm.debug_operator(i)->opoffs();
				if (fm.regs().op_lfo_am_enable(offset) || fm.regs().op_lfo_pm_enable(offset)) return false;
			}
		} else if constexpr (Engine::OUTPUTS == 2) {
			if (fm.regs().lfo_enable()) {
				if (ticks < 18) return false;
				modulated(fm, dst, ticks, active, play);
				return true;
			}
		}

		generate_channels(fm, dst, ticks, active, play);
		return true;
	}

	static void generate_channels(Engine &fm, typename Engine::output_data *dst, uint32_t ticks,
	                              uint32_t active, uint32_t play) {
		play &= (fm.*Preparation<Engine>::enabled) & ymfm::debug::GLOBAL_FM_CHANNEL_MASK;
		while (ticks) {
			uint32_t env[span];
			const uint32_t n = std::min(ticks, span);
			using P = Preparation<Engine>;
			const uint32_t first = fm.*P::envelope;
			const bool plain = P::advance_opn(fm, n);
			if (!plain)
				for (unsigned i = 0; i < n; ++i) env[i] = fm.clock(0);
			auto counter = [&](unsigned i) {
				// clock() returns the full counter for ADPCM-A. Only the
				// channel input wraps at the chip's envelope width.
				using Reg = std::remove_reference_t<decltype(fm.regs())>;
				uint32_t raw = plain ? P::opn_counter(first, i + 1) : env[i];
				return ymfm::bitfield(raw, 0, Reg::EG_COUNTER_BITS + 2);
			};
			for (unsigned i = 0; i < n; ++i) dst[i].clear();
			for (unsigned c = 0; c < Engine::CHANNELS; ++c) {
				if (!(active & (1u << c))) continue;
				auto *ch = fm.debug_channel(c);
				if (!(play & (1u << c))) {
					for (unsigned i = 0; i < n; ++i) ch->clock(counter(i), 0);
					continue;
				}

				auto tick = [&](unsigned i) {
					ch->clock(counter(i), 0);
					if (ch->is4op()) ch->output_4op(dst[i], shift, limit);
					else ch->output_2op(dst[i], shift, limit);
				};
				unsigned i = 0;
				while (i < n) {
					const unsigned run = fixed_span(ch, counter(i), n - i);
					// Avoid repeated setup for very short intervals.
					if (run < 4 && run != n - i) break;
					if constexpr (Engine::OUTPUTS == 4) {
						if (ch->is4op()) {
							// OPL3 four-operator mode keeps its own routing.
							for (unsigned j = 0; j < run; ++j) {
								ch->clock(1, 0);
								ch->output_4op(dst[i + j], shift, limit);
							}
						} else Sustained::mix<shift, limit>(*ch, dst + i, run);
					} else Sustained::mix<shift, limit>(*ch, dst + i, run);
					i += run;
					// A step can change the rate of the next envelope.
					if (i < n) tick(i++);
				}
				for (; i < n; ++i) tick(i);
			}
			dst += n;
			ticks -= n;
		}
	}
};

} // namespace np2sound
#endif
