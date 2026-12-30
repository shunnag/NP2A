// NP2Kai OPN family adapter. Copyright (c) 2026 shunnag. MIT.
// Synthesis and register decoding are supplied by madscient/ymfm-fix.
#include "np2_ymfm.h"
#include "np2_rate.h"
// Compile the clock and output functions alongside their callers so that
// Clang can inline the native-rate loops without LTO. Both are BSD-3-Clause.
#ifndef NP2_YMFM_REFERENCE
#include "np2_ssg.h"
#include "np2_operators.h"
#endif
#include <ymfm_opn.h>
#include "np2_fm.h"

// ymfm::ssg_resampler MixTo1. Three peak levels of 16382 yield 32764.
// Compensate for the YM2203's separate pins in the board mixer below.
static int16_t ssg_level(ymfm::ssg_engine &chip) {
	ymfm::ssg_engine::output_data out;
	chip.clock();
	chip.output(out);
	return int16_t((out.data[0] + out.data[1] + out.data[2]) * 2 / 3);
}

#ifndef NP2_YMFM_REFERENCE
namespace ymfm {
// Equivalent to ticks calls to clock() and output() with no register
// writes in between, when intermediate outputs are not needed.
void ssg_engine::advance_counters(uint64_t ticks) {
	if (!ticks) return;
	auto advance = [ticks](uint32_t &count, uint32_t period) {
		// Reducing the period below a running count causes one edge on
		// the next tick. Zero behaves as one, also for half-rate noise.
		period = std::max(1u, period);
		const uint64_t total = ticks + std::min(count, period - 1);
		count = uint32_t(total % period);
		return total / period;
	};
	for (unsigned c = 0; c < 3; ++c)
		m_tone_state[c] ^= uint32_t(advance(m_tone_count[c], m_regs.ch_tone_period(c)) & 1);

	uint64_t shifts = advance(m_noise_count, 2 * std::max(1u, m_regs.noise_period()));
	// The Yamaha noise generator combines bits 0 and 3. Fourteen
	// consecutive feedback bits are independent of any new bits.
	constexpr auto skip14 = [](uint32_t v) {
		return (v >> 14) | (((v ^ (v >> 3)) & 0x3fff) << 3);
	};
	// A long silent span can contain hundreds of noise shifts.
	// The feedback is linear in the bits, so contributions from
	// three disjoint fields combine by XOR. 768 bytes, no allocation.
	constexpr unsigned jump_size = 224;
	static constexpr auto jump = [=] {
		struct Table { uint32_t part[3][64]; };
		Table table{};
		for (unsigned part = 0; part < 3; ++part) {
			for (unsigned i = 0; i < 64; ++i) {
				uint32_t v = i << (6 * part);
				for (unsigned j = 0; j < jump_size; j += 14) v = skip14(v);
				table.part[part][i] = v;
			}
		}
		return table;
	}();
	while (shifts >= jump_size) {
		const uint32_t v = m_noise_state;
		m_noise_state = jump.part[0][v & 63] ^ jump.part[1][(v >> 6) & 63] ^
		                jump.part[2][(v >> 12) & 31];
		shifts -= jump_size;
	}
	while (shifts >= 14) {
		m_noise_state = skip14(m_noise_state);
		shifts -= 14;
	}
	const uint32_t next = (m_noise_state ^ (m_noise_state >> 3)) & ((1u << shifts) - 1);
	m_noise_state = (m_noise_state >> shifts) | (next << (17 - shifts));

	const uint64_t env = m_envelope_state + advance(m_envelope_count, m_regs.envelope_period());
	m_envelope_state = uint32_t(m_regs.envelope_hold() || !m_regs.envelope_continue()
		? std::min<uint64_t>(env, 32) : env);
}

// Until the next register write, only tone edges can change the output.
// Ask the chip for the three high levels (including its DAC curve), then
// mix the eight possible combinations with the same rounding as ssg_level.
ssg_engine::tone_runs ssg_engine::fixed_tones(uint32_t channels, uint64_t ticks) {
	tone_runs runs;
	runs.state = 0;
	auto first = *this;
	first.clock();
	for (unsigned c = 0; c < 3; ++c) {
		if (channels & (1u << c)) {
			runs.period[c] = std::max(1u, m_regs.ch_tone_period(c));
			runs.left[c] = runs.period[c] - first.m_tone_count[c];
			runs.state |= (first.m_tone_state[c] & 1) << c;
		} else {
			runs.period[c] = runs.left[c] = UINT32_MAX;
		}
		first.m_tone_state[c] = 1;
	}
	output_data high;
	first.output(high);
	for (unsigned i = 0; i < 8; ++i) {
		int32_t sum = 0;
		for (unsigned c = 0; c < 3; ++c)
			if ((i | ~channels) & (1u << c)) sum += high.data[c];
		runs.level[i] = int16_t(sum * 2 / 3);
	}
	// The full chip, including noise and envelope, stops at exactly the
	// last tick of the callback, even if the final tone spans more ticks.
	advance_counters(ticks);
	return runs;
}

uint32_t ssg_engine::tone_runs::next(uint32_t limit, int16_t &value) {
	value = level[state];
	limit = std::min(std::min(left[0], left[1]), std::min(limit, left[2]));
	for (unsigned c = 0; c < 3; ++c) {
		if (period[c] == UINT32_MAX) continue;
		left[c] -= limit;
		if (!left[c]) {
			left[c] = period[c];
			state ^= 1u << c;
		}
	}
	return limit;
}

// Between register writes, only the next edge on a source connected
// to a non-muted channel can affect output. Let the original ymfm-fix
// code handle each edge, including simultaneous ones and period changes.
struct ssg_engine::changing_runs {
	ssg_engine voice;
	uint32_t period[5];

	explicit changing_runs(const ssg_engine &chip) : voice(chip) {
		auto &r = voice.m_regs;
		bool noise = false, env = false;
		for (unsigned c = 0; c < 3; ++c) {
			const bool live = (r.read(c + 8) & 31) != 0;
			period[c] = live && !r.ch_tone_enable_n(c) ? std::max(1u, r.ch_tone_period(c)) : UINT32_MAX;
			noise |= live && !r.ch_noise_enable_n(c);
			env |= live && r.ch_envelope_enable(c);
		}
		period[3] = noise ? 2 * std::max(1u, r.noise_period()) : UINT32_MAX;
		period[4] = env ? std::max(1u, r.envelope_period()) : UINT32_MAX;
	}

	uint32_t next(uint32_t limit, int16_t &value) {
		value = ssg_level(voice);
		for (unsigned c = 0; c < 3; ++c)
			limit = std::min(limit, period[c] - voice.m_tone_count[c]);
		limit = std::min(limit, period[3] - voice.m_noise_count);
		limit = std::min(limit, period[4] - voice.m_envelope_count);
		// This copy is discarded at the next write. Disconnected sources
		// on the real chip are clocked independently by advance_counters.
		for (auto &tone : voice.m_tone_count) tone += limit - 1;
		voice.m_noise_count += limit - 1;
		voice.m_envelope_count += limit - 1;
		return limit;
	}
};

template<> inline int32_t fm_operator<opna_registers>::compute_volume(uint32_t phase, uint32_t am) const {
	if (m_env_attenuation > EG_QUIET || m_cache.total_level >= 13 * 64) return 0;
	const auto wave = m_cache.waveform[phase & (opna_registers::WAVEFORM_LENGTH - 1)];
	const auto env = envelope_attenuation(am);
	return np2sound::levels.at(wave, env);
}

// All OPN slots still clock SSG-EG and phase modulation every tick.
// Static sustain and fully released envelopes have no further steps.
template<> inline void fm_operator<opna_registers>::clock(uint32_t env_counter, int32_t lfo_raw_pm, bool reverb) {
	if (m_regs.op_ssg_eg_enable(m_opoffs)) clock_ssg_eg_state();
	else m_ssg_direction = 0;
	if ((env_counter & 3) == 0 && !m_env_hold &&
	    !(m_env_state == EG_SUSTAIN && !m_cache.eg_rate[EG_SUSTAIN]) &&
	    !(m_env_state == EG_RELEASE && m_env_attenuation == 0x3ff))
		clock_envelope(env_counter >> 2, reverb);
	clock_phase(lfo_raw_pm);
}

// All OPNA channels contain four operators in a fixed order.
template<> inline void fm_channel<opna_registers>::clock(uint32_t counter, int32_t pm) {
	m_feedback[0] = m_feedback[1];
	m_feedback[1] = m_feedback_in;
	static_assert(!opna_registers::EG_HAS_CHANNEL_REVERB);
	for (auto *op : m_op) op->clock(counter, pm, false);
}

// The eight OPN algorithms only use outputs of earlier slots. Keep the
// four signals in registers, preserving all feedback and rounding points.
template<> inline void fm_channel<opna_registers>::output_4op(output_data &out, uint32_t shift, int32_t limit) const {
	const auto am = m_regs.lfo_am_offset(m_choffs);
	auto op = [&](unsigned i, int mod) {
		return m_op[i]->compute_volume(m_op[i]->phase() + mod, am);
	};
	const unsigned fb = m_regs.ch_feedback(m_choffs);
	const int a = m_feedback_in = op(0, fb ? (m_feedback[0] + m_feedback[1]) >> (10 - fb) : 0);
	if (!m_regs.ch_output_any(m_choffs)) return;
	const unsigned alg = m_regs.ch_algorithm(m_choffs);
	auto slot = [&](unsigned i, int mod = 0) { return op(i, mod >> 1); };
	int v = np2sound::carriers(alg, a, slot, shift, limit);
	add_to_output(m_choffs, out, v);
}

} // namespace ymfm
#endif
#include <ymfm_opn.cpp>
#include <ymfm_ssg.cpp>
#include <memory>

#ifndef NP2_YMFM_REFERENCE
namespace np2sound {
// One direct lookup per operator between envelope steps. The largest
// value from the chip's 13-bit power table is zero after 13 shifts.
// Keep a final row of zeros for all greater attenuations.
const int16_t *opn_sine(unsigned attenuation) {
	struct Table {
		static_assert(ymfm::opn_registers::WAVEFORM_LENGTH == 1024 &&
		              ymfm::opna_registers::WAVEFORM_LENGTH == 1024);
		// An extra 64 bytes per row reduces cache conflicts between
		// operators with different levels on Apple silicon.
		alignas(64) int16_t row[13 * 64 + 1][1024 + 32] = {};
		Table() {
			for (unsigned i = 0; i < 13 * 64; ++i) {
				for (unsigned p = 0; p < 512; ++p) {
					const int v = int(ymfm::attenuation_to_volume(ymfm::abs_sin_attenuation(p) + 4 * i));
					row[i][p] = int16_t(v);
					row[i][p + 512] = int16_t(-v);
				}
			}
		}
	};
	static const Table table;
	return table.row[std::min(attenuation, 13u * 64)];
}
} // namespace np2sound
#endif

namespace {
using namespace np2sound;

// NP2 sets one sample rate for all boards. Build tables only on a rate
// change, outside the render loop, including both alternative prescalers.
struct Rates {
	explicit Rates(uint32_t hz) : rate(hz), dc(int32_t(std::lround(65536 * (1 - std::exp(-2 * 3.141592653589793 * 15 / hz))))),
		fm{{hz, 144}, {hz, 72}, {hz, 48}}, ssg{{hz, 32}, {hz, 16}, {hz, 8}} {}
	uint32_t rate;
	int32_t dc;
	Filter fm[3], ssg[3];
};

std::shared_ptr<const Rates> tables(uint32_t rate) {
	// Like g_opna, confined to the core's emulation thread.
	static std::shared_ptr<const Rates> last;
	if (!last || last->rate != rate) last = std::make_shared<Rates>(rate);
	return last;
}
} // namespace

struct np2_ymfm : public ymfm::ymfm_interface {
	explicit np2_ymfm(uint32_t rate) : rates(tables(rate)) {}
	virtual ~np2_ymfm() = default;
	virtual void write_reg(uint16_t reg, uint8_t data) = 0;
	virtual void mix_to(int32_t *dest, uint32_t count, const np2_ymfm_mix &mix) = 0;
	virtual bool transfer(ymfm::ymfm_saved_state &state) = 0;
	virtual void timer_a() = 0;
	virtual void restore_keys(const uint8_t *keys) = 0;

	std::shared_ptr<const Rates> rates;
	std::vector<uint8_t> bytes;
};

namespace {
using namespace np2sound;

// Tap ymfm-fix's FM and SSG at their individual hardware clocks. In the
// ordinary OPNA configuration generate() at maximum fidelity repeats each
// FM sample 18 times and each SSG sample 4 times. Taking each just once
// also lets us filter before downsampling and keep independent gain controls.
// The board's WAV rhythm and ADPCM-B (including CPU streaming) are separate
// NP2 streams. Their registers must not start a second voice in the chip.
template<class Chip, np2_ymfm_model Model>
class Device final : public np2_ymfm, private Chip {
	static constexpr bool mono = Model == NP2_YM2203;
	static constexpr bool opn2 = Model == NP2_YM3438;
	static constexpr bool has_ssg = !opn2;
	static constexpr bool prescaler = mono || Model == NP2_YM2608;
	using Engine = typename Chip::fm_engine;
	using Frame = typename Engine::output_data;
	Stream<2> fm;
	Stream<1> ssg;
	int32_t dc = 0;
	bool stereo = true;
	// Valid only between writes and engine preparation boundaries.
	bool resting = false;
	uint8_t pan[3] = {0xc0, 0xc0, 0xc0};

	unsigned index() const {
		if constexpr (!prescaler) return 0;
		const unsigned p = this->m_fm.clock_prescale();
		return p == 6 ? 0 : p == 3 ? 1 : 2;
	}

	void set_pan(unsigned ch) {
		resting = false;
		// On the 86 the first bank is mono until the extended ports open.
		uint8_t value = stereo ? pan[ch] : uint8_t(pan[ch] | 0xc0);
		Chip::write(0, uint8_t(0xb4 + ch));
		Chip::write(1, value);
	}

#ifndef NP2_YMFM_REFERENCE
	uint32_t opn2_mask() const {
		return this->m_dac_enable ? Engine::ALL_CHANNELS ^ (1u << 5) : Engine::ALL_CHANNELS;
	}

	// In DAC mode the sixth FM channel still clocks but is replaced
	// at its pan outputs. Sum the signed 9-bit values before scaling.
	Frame multiplex(Frame sample) {
		if (this->m_dac_enable) {
			const int dac = int16_t(this->m_dac_data << 7) >> 7;
			if (this->m_fm.regs().ch_output_0(0x102)) sample.data[0] += dac;
			if (this->m_fm.regs().ch_output_1(0x102)) sample.data[1] += dac;
		}
		for (int32_t &v : sample.data) v = (v * 128) / 6;
		return sample;
	}
#endif

	ymfm::ymfm_output<2> fm_tick(bool extended, uint32_t active = Engine::ALL_CHANNELS) {
		if constexpr (mono) {
			this->m_fm.clock(active);
			this->m_fm.output(this->m_last_fm.clear(), 0, 32767, active);
			this->m_last_fm.roundtrip_fp();
			int32_t s = this->m_last_fm.data[0];
			return {{s, s}};
		} else if constexpr (opn2) {
			Frame out;
#ifndef NP2_YMFM_REFERENCE
			if (active != Engine::ALL_CHANNELS) {
				this->m_fm.clock(active);
				this->m_fm.output(out.clear(), 5, 256, active & opn2_mask());
				return multiplex(out);
			}
#endif
			Chip::generate(&out);
			return out;
		} else {
			// As in clock_fm_and_adpcm(), with NP2 handling ADPCM.
			this->m_fm.clock(active);
			uint32_t mask = (extended && (this->m_irq_enable & 0x80)) ? 0x3f : 0x07;
			Frame out;
			this->m_fm.output(out.clear(), 1, 32767, mask & active);
			return out;
		}
	}

#ifndef NP2_YMFM_REFERENCE
	// Only bulk-clock slots that have finished releasing, are fully
	// attenuated and have a constant phase increment. The group is the
	// whole channel, including silent modulators and feedback paths.
	uint32_t silent_channels() {
		uint32_t mask = 0;
		for (unsigned c = 0; c < Engine::CHANNELS; ++c) {
			auto *channel = this->m_fm.debug_channel(c);
			unsigned i = 0;
			for (; i < 4; ++i) {
				auto *op = channel->debug_operator(i);
				auto &cache = op->debug_cache();
				// A completely released operator or a held, stationary
				// envelope. The 13-bit power table shifts to zero at
				// attenuation 13*64 even at the peak of the sine wave.
				const unsigned level = op->debug_eg_attenuation();
				const auto state = op->debug_eg_state();
				if (!((state == ymfm::EG_RELEASE && level == 0x3ff) ||
				      (state == ymfm::EG_SUSTAIN && !cache.eg_rate[ymfm::EG_SUSTAIN] &&
				       (level >> cache.eg_shift) + cache.total_level >= 13 * 64)) ||
				    op->regs().op_ssg_eg_enable(op->opoffs()) ||
				    cache.phase_step == ymfm::opdata_cache::PHASE_STEP_DYNAMIC)
					break;
			}
			if (i == 4) mask |= 1u << c;
		}
		// Don't discard a DAC-only signal or its feedback history.
		if constexpr (opn2) mask &= opn2_mask();
		return mask;
	}

	void silent_clocks(uint64_t ticks) {
		using P = Preparation<Engine>;
		auto &engine = this->m_fm;
		if (P::stable(engine, ticks) && P::advance_opn(engine, uint32_t(ticks))) return;
		for (uint64_t i = 0; i < ticks; ++i) engine.clock(0);
	}

	// For fixed amplitudes, samples between tone edges can be generated
	// as one run. Handle noise and envelopes separately.
	int tone_mask() {
		auto &r = this->m_ssg.regs();
		int mask = 0;
		for (unsigned c = 0; c < 3; ++c) {
			if (!(r.read(c + 8) & 31)) continue;
			if (r.ch_envelope_enable(c) || !r.ch_noise_enable_n(c)) return -1;
			if (!r.ch_tone_enable_n(c)) mask |= 1u << c;
		}
		return mask;
	}

	bool muted_ssg() {
		auto &regs = this->m_ssg.regs();
		return ((regs.read(8) | regs.read(9) | regs.read(10)) & 31) == 0;
	}
#endif

public:
	explicit Device(uint32_t rate) : np2_ymfm(rate), Chip(static_cast<ymfm::ymfm_interface &>(*this)) {
#ifndef NP2_YMFM_REFERENCE
		(void)opn_sine(0); // initialise once, outside the mixer
#endif
		Chip::reset();
		if constexpr (has_ssg) write_reg(7, 0xbf);
		for (unsigned bank = 0; bank < (mono ? 1u : 2u); ++bank) {
			for (unsigned i = 0x30; i < 0x90; ++i) write_reg((bank << 8) + i, 0xff);
			for (unsigned i = 0xb4; i < 0xb7; ++i) write_reg((bank << 8) + i, 0xc0);
		}
	}

	void restore_keys(const uint8_t *keys) override {
		// YM2203 ignores bit 2 of register 28h. Replaying the unused
		// second bank's key-offs would release all three held notes.
		for (unsigned i : {0, 1, 2}) write_reg(0x28, keys[i]);
		if constexpr (!mono)
			for (unsigned i : {4, 5, 6}) write_reg(0x28, keys[i]);
	}

	void timer_a() override {
		resting = false;
		m_engine->engine_timer_expired(0);
	}

	void write_reg(uint16_t reg, uint8_t data) override {
		resting = false;
		if (reg >= 0x200 || (reg >= 0x100 && (mono || reg < 0x130))) return;
		if (reg < 0x20 && (!has_ssg || reg >= 0x10)) return;
		if constexpr (!mono && has_ssg) {
			if (reg >= 0xb4 && reg <= 0xb6) {
				pan[reg - 0xb4] = data;
				set_pan(reg - 0xb4);
				return;
			}
		}
		unsigned port = reg >> 8;
		Chip::write(2 * port, uint8_t(reg));
		// On YM2203 and YM2608 the prescaler is selected by the
		// address cycle alone. Do not send a synthetic data cycle.
		if constexpr (prescaler) if (reg >= 0x2d && reg <= 0x2f) return;
		Chip::write(2 * port + 1, data);
	}

	void mix_to(int32_t *dest, uint32_t count, const np2_ymfm_mix &mix) override {
		if constexpr (!mono && has_ssg) {
			if (stereo != bool(mix.stereo)) {
				stereo = bool(mix.stereo);
				for (unsigned ch = 0; ch < 3; ++ch) set_pan(ch);
			}
		}
		const auto &f = rates->fm[index()];
		// One TL=0 carrier peaks at about 8190 (OPN), 4095 (OPNA,
		// OPN3-L) or 5460 (OPN2C). Match them at -12 dBFS at volume 64.
		constexpr int fm_scale = mono ? 2 : Model == NP2_YM3438 ? 3 : 4;
		const int fm_gain = mix.fm * fm_scale;
		fm.select(f);
#ifndef NP2_YMFM_REFERENCE
		const uint64_t total = fm.pending(count);
		using P = Preparation<Engine>;
		// A write can change phase increments. A CSM key-on also needs
		// the next clock to release the key. Let ymfm handle both.
		const bool refresh = !P::stable(this->m_fm, total);
		uint32_t quiet = 0;
		unsigned live = 0;
		// Test register 21h can reset every slot before each phase step.
		// Neither a skipped slot nor a block of steady tones does that.
		const bool phase_reset = this->m_fm.regs().phase_reset();
		if (phase_reset) {
			resting = false;
		} else if (resting && !refresh) {
			quiet = Engine::ALL_CHANNELS;
		} else {
			if (count >= 16 && !(this->m_fm.*P::dirty) && !(refresh && this->m_fm.regs().csm()))
				quiet = silent_channels();
			// A pending write, a phase reversal or a newly quiet channel
			// gets three live ticks to settle both feedback registers and
			// their input. Otherwise we can batch from the first frame.
			if (refresh || count < 16) {
				live = 3;
			} else {
				for (unsigned c = 0; c < Engine::CHANNELS; ++c) {
					if (!Sustained::settled(*this->m_fm.debug_channel(c), quiet & (1u << c))) {
						live = 3;
						break;
					}
				}
			}
			resting = !live && quiet == Engine::ALL_CHANNELS;
		}
		if (quiet == Engine::ALL_CHANNELS && fm.empty()) {
			uint64_t ticks = fm.silent(count);
			for (unsigned i = 0; i < live && ticks; ++i, --ticks) fm_tick(mix.extended);
			silent_clocks(ticks);
			if (ticks) Sustained::advance(this->m_fm, quiet, uint32_t(ticks));
		} else
#endif
		{
			int32_t *out = dest;
			auto put_fm = [&](int32_t left, int32_t right) {
				if constexpr (mono) {
					if (mix.split == NP2_FM_LEFT) right = 0;
					if (mix.split == NP2_FM_RIGHT) left = 0;
				}
				if (mix.vr_left | mix.vr_right) {
					int32_t l = left * mix.vr_left, r = right * mix.vr_right;
					left += (r >> 5) + (l >> 7);
					right += (l >> 5) + (r >> 7);
				}
				out[0] += left * fm_gain / 128;
				out[1] += right * fm_gain / 128;
				out += 2;
			};
#ifndef NP2_YMFM_REFERENCE
			uint64_t ticks = 0;
			using Block = ChannelBlock<Engine, opn2>;
			Frame buffer[Block::span];
			uint32_t play = Engine::ALL_CHANNELS;
			if constexpr (opn2) {
				play = opn2_mask();
			} else if constexpr (!mono) {
				if (!mix.extended || !(this->m_irq_enable & 0x80)) play = 7;
			}
#endif
			for (uint32_t i = 0; i < count;) {
#ifndef NP2_YMFM_REFERENCE
				if (!phase_reset && ticks >= live && total - ticks >= Block::minimum) {
					const unsigned frames = fm.window(Block::span, count - i);
					const unsigned n = uint32_t(fm.pending(frames));
					if (Block::generate(this->m_fm, buffer, n, Engine::ALL_CHANNELS ^ quiet, play)) {
						fm.batch(f, frames, n, [&](unsigned j) {
							if constexpr (mono) {
								this->m_last_fm = buffer[j];
								this->m_last_fm.roundtrip_fp();
								const auto v = this->m_last_fm.data[0];
								return ymfm::ymfm_output<2>{{v, v}};
							} else if constexpr (opn2) {
								return multiplex(buffer[j]);
							} else {
								return buffer[j];
							}
						}, put_fm);
						i += frames;
						ticks += n;
						continue;
					}
				}
#endif
				int32_t pair[2];
				fm.sample(f, [&] {
#ifndef NP2_YMFM_REFERENCE
					const uint32_t inactive = ticks++ < live ? 0 : quiet;
					return fm_tick(mix.extended, Engine::ALL_CHANNELS ^ inactive);
#else
					return fm_tick(mix.extended);
#endif
				}, pair);
				put_fm(pair[0], pair[1]);
				++i;
			}
#ifndef NP2_YMFM_REFERENCE
			if (quiet && ticks > live) Sustained::advance(this->m_fm, quiet, uint32_t(ticks - live));
#endif
		}
#ifndef NP2_YMFM_REFERENCE
		// Outside CSM a skipped channel is stationary through the sweep.
		// Restore its active bit, even if all operators are attenuated.
		if (refresh && quiet) {
			for (unsigned c = 0; c < Engine::CHANNELS; ++c)
				if ((quiet & (1u << c)) && this->m_fm.debug_channel(c)->prepare())
					this->m_fm.*P::enabled |= 1u << c;
		}
#endif
		if constexpr (has_ssg) mix_ssg(dest, count, mix);
	}

	void mix_ssg(int32_t *dest, uint32_t count, const np2_ymfm_mix &mix) {
		const auto &s = rates->ssg[index()];
		ssg.select(s);
#ifndef NP2_YMFM_REFERENCE
		if (count >= 16 && ((dc + 16384) >> 15) == 0 && muted_ssg() && ssg.empty()) {
			this->m_ssg.advance_counters(ssg.silent(count));
			return;
		}
#endif
		// One level-15 square wave swings +/-5460 after AC coupling.
		// YMF288 data sheet 5-2-2: one SSG channel / one FM slot = 25%.
		// Board estimates: 25% for 86 and 30% for 26K and Speak Board.
		const int ssg_gain = mix.ssg * (mono || mix.speak_board ? 18 : 15);
		int32_t next_dc = dc;
		const int32_t alpha = rates->dc;
		auto put = [&](int32_t level) {
			// The SSG is unipolar. AC-couple before gain and stereo mixing.
			int32_t ac = level - ((next_dc + 16384) >> 15);
#ifndef NP2_YMFM_REFERENCE
			// Preserve truncation toward zero. Only even coefficients
			// (including 44.1 and 96 kHz) may be divided in advance.
			next_dc += (alpha & 1) ? ac * alpha / 2 : ac * (alpha / 2);
#else
			next_dc += ac * alpha / 2;
#endif
			int32_t psg = ac * ssg_gain / 2560;
			if (!mono || mix.split != NP2_FM_LEFT) dest[0] += psg;
			if (!mono || mix.split != NP2_FM_RIGHT) dest[1] += psg;
			dest += 2;
		};
		auto render = [&](auto next) {
			for (; count; --count) {
				int32_t level[1];
				ssg.sample(s, next, level);
				put(level[0]);
			}
		};
#ifndef NP2_YMFM_REFERENCE
		auto send = [&](auto &runs) {
			if (count >= 32 && ssg.sparse(s, runs)) {
				ssg.tones(s, count, runs, put);
				return;
			}
			uint32_t repeat = 0;
			int16_t value = 0;
			render([&]() -> ymfm::ymfm_output<1> {
				if (!repeat) repeat = runs.next(UINT32_MAX, value);
				--repeat;
				return {{value}};
			});
		};
		if (count >= 16) {
			const int mask = tone_mask();
			const auto ticks = ssg.pending(count);
			if (mask >= 0) {
				auto runs = this->m_ssg.fixed_tones(mask, ticks);
				send(runs);
			} else {
				ymfm::ssg_engine::changing_runs runs(this->m_ssg);
				this->m_ssg.advance_counters(ticks);
				// Above one possible edge per four clocks, running
				// the stock chip directly costs less than finding edges.
				unsigned density = 0;
				for (auto p : runs.period) density += 256 / p;
				if (density <= 64) {
					send(runs);
				} else {
					render([&]() -> ymfm::ymfm_output<1> { return {{ssg_level(runs.voice)}}; });
				}
			}
		} else
#endif
			render([&]() -> ymfm::ymfm_output<1> { return {{ssg_level(this->m_ssg)}}; });
		dc = next_dc;
	}

	bool transfer(ymfm::ymfm_saved_state &state) override {
		if (!state.saving()) resting = false;
		uint32_t tag = 0x594d0200u | Model;
		state.save_restore(tag);
		if (tag != (0x594d0200u | Model)) return false;
		state.save_restore(pan);
		state.save_restore(stereo);
		state.save_restore(dc);
		// Q15 DC estimate follows a signal between 0 and 32764 with
		// headroom for the finite impulse response's transient overshoot.
		if (dc < -0x40000000 || dc > 0x60000000) return false;
		if (!fm.transfer(state) || (has_ssg && !ssg.transfer(state))) return false;
		// ymfm-fix invalidates its caches on both save and restore. A
		// premature prepare() would also release a pending CSM note.
		// Preserve the exact refresh schedule, including unclocked writes.
		using P = Preparation<Engine>;
		auto &engine = this->m_fm;
		uint32_t dirty = engine.*P::dirty;
		state.save_restore(dirty);
		state.save_restore(engine.*P::enabled);
		state.save_restore(engine.*P::elapsed);
		if (((dirty | engine.*P::enabled) & ~Engine::ALL_CHANNELS) || engine.*P::elapsed > P::interval)
			return false;
		Chip::save_restore(state);
		engine.*P::dirty = dirty;
		if (!state.saving() && !dirty) {
			// Rebuild only the derived parameters. Do not clock keys.
			for (unsigned i = 0; i < Engine::OPERATORS; ++i) {
				auto *op = engine.debug_operator(i);
				engine.regs().cache_operator_data(op->choffs(), op->opoffs(), op->debug_cache());
			}
		}
		if constexpr (prescaler) {
			unsigned p = this->m_fm.clock_prescale();
			if (p != 6 && p != 3 && p != 2) return false;
			if (!state.saving()) this->update_prescale(p);
		}
		return true;
	}
};

// Catch partial or damaged sound records before deserialising ymfm's
// internal enums and tables. This is not an authentication mechanism.
uint32_t checksum(const uint8_t *data, size_t size) {
	uint32_t sum = 2166136261u;
	for (size_t i = 0; i < size; ++i) sum = (sum ^ data[i]) * 16777619u;
	return sum;
}
} // namespace

np2_ymfm *np2_ymfm_create(np2_ymfm_model model, uint32_t rate) {
	if (rate < 8000 || rate > 384000) return nullptr;
	switch (model) {
	case NP2_YM2203: return new Device<ymfm::ym2203, NP2_YM2203>(rate);
	case NP2_YM2608: return new Device<ymfm::ym2608, NP2_YM2608>(rate);
	case NP2_YMF288: return new Device<ymfm::ymf288, NP2_YMF288>(rate);
	case NP2_YM3438: return new Device<ymfm::ym3438, NP2_YM3438>(rate);
	}
	return nullptr;
}

void np2_ymfm_destroy(np2_ymfm *chip) { delete chip; }
void np2_ymfm_write(np2_ymfm *chip, uint16_t reg, uint8_t value) { chip->write_reg(reg, value); }
void np2_ymfm_timer_a(np2_ymfm *chip) { chip->timer_a(); }

void np2_ymfm_render(np2_ymfm *chip, int32_t *stereo, uint32_t count, const np2_ymfm_mix *mix) {
	chip->mix_to(stereo, count, *mix);
}

uint32_t np2_ymfm_save(np2_ymfm *chip, const uint8_t **data) {
	ymfm::ymfm_saved_state state(chip->bytes, true);
	if (!chip->transfer(state) || chip->bytes.size() + 4 > NP2_YMFM_STATE_MAX) return 0;
	uint32_t sum = checksum(chip->bytes.data(), chip->bytes.size());
	state.save_restore(sum);
	*data = chip->bytes.data();
	return uint32_t(chip->bytes.size());
}

int np2_ymfm_load(np2_ymfm *chip, const uint8_t *data, uint32_t size) {
	const uint8_t *current;
	if (!data || size < 4 || size > NP2_YMFM_STATE_MAX) return 0;
	uint32_t sum = checksum(data, size - 4);
	for (unsigned i = 0; i < 4; ++i)
		if (data[size - 4 + i] != uint8_t(sum >> (i * 8))) return 0;
	std::vector<uint8_t> bytes(data, data + size);
	if (np2_ymfm_save(chip, &current) != size) return 0;
	ymfm::ymfm_saved_state state(bytes, false);
	if (chip->transfer(state)) return 1;
	ymfm::ymfm_saved_state previous(chip->bytes, false);
	chip->transfer(previous);
	return 0;
}

// Register-only states can reproduce a held note, but lack its envelope
// and phase. New saves resume those directly through transfer().
int np2_ymfm_needs_fmgen;

void np2_ymfm_restore_registers(np2_ymfm *chip, const uint8_t *reg, const uint8_t *keys, int reverse) {
	auto write = [&](unsigned r) {
		uint8_t value = reg[r];
		if (reverse && (r & 0xfc) == 0xb4 && ((value & 0xc0) == 0x40 || (value & 0xc0) == 0x80))
			value ^= 0xc0;
		chip->write_reg(uint16_t(r), value);
	};
	for (unsigned r = 0; r < 0x0e; ++r) write(r);
	for (unsigned r : {0x22, 0x24, 0x25, 0x26, 0x27, 0x29}) write(r);
	for (unsigned bank : {0, 0x100}) {
		for (unsigned r = 0x30; r < 0xb8; ++r) {
			if ((r & 3) == 3 || (r >= 0xa0 && r < 0xb0)) continue;
			write(bank + r);
		}
		for (unsigned r : {0xa0, 0xa1, 0xa2, 0xa8, 0xa9, 0xaa}) {
			write(bank + r + 4);
			write(bank + r);
		}
	}
	chip->restore_keys(keys);
}
