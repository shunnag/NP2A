// Copyright (c) 2026 shunnag. MIT.
// Use the inline log-to-linear conversion without instantiating a second
// copy of the engine in the translation unit that constructs the chips.
#include "np2_ssg.h"
#include "np2_operators.h"
#include <ymfm_opn.h>
#include <ymfm_opl.h>
#include <ymfm_fm.ipp>
#include "np2_fm.h"
#include <cstdio>

// Use the chip's live register cache but check 10-bit attenuation against
// the original ranges, including SL=15 and steps that skip the band.
template<class Reg>
bool check_sustain(ymfm::fm_engine_base<Reg> &engine, unsigned sl) {
	using Block = np2sound::ChannelBlock<ymfm::fm_engine_base<Reg>>;
	const uint32_t target = engine.debug_channel(0)->debug_operator(0)->debug_cache().eg_sustain;
	const unsigned low = (sl == 15 ? 31 : sl) * 32;
	for (unsigned level = 0; level != 1024; ++level) {
		const bool expected = level >= low && level < low + (Reg::OUTPUTS == 4 ? 32 : 16);
		if (Block::template at_sustain<Reg>(level, target) != expected) {
			std::fprintf(stderr, "Sustain mismatch at SL %u, attenuation %u\n", sl, level);
			return false;
		}
	}
	return true;
}

template bool check_sustain(ymfm::fm_engine_base<ymfm::opn_registers> &, unsigned);
template bool check_sustain(ymfm::fm_engine_base<ymfm::opna_registers> &, unsigned);
template bool check_sustain(ymfm::fm_engine_base<ymfm::opl3_registers> &, unsigned);

// Exhaust the lookup table against the chip's own waveform and
// power conversion. Also exercise fixed_span across the counter wrap.
template<class Reg>
bool check_operator_tables(ymfm::fm_engine_base<Reg> &engine) {
	auto *channel = engine.debug_channel(0);
	using Block = np2sound::ChannelBlock<ymfm::fm_engine_base<Reg>>;
	constexpr bool opl = Reg::OUTPUTS == 4;
	auto *op = channel->debug_operator(0);
	if (op->debug_eg_state() != ymfm::EG_ATTACK || !op->debug_eg_attenuation()) return false;
	auto &cache = op->debug_cache();
	// Compare the actual saved phase, including its ten fractional bits.
	// The first product is exactly PHASE_STEP_DYNAMIC even though the
	// oscillator is static. Test unsigned wrap in both operands as well.
	auto capture = [&] {
		std::vector<uint8_t> bytes;
		ymfm::ymfm_saved_state state(bytes, true);
		op->save_restore(state);
		// Phase is the first field of ymfm-fix fm_operator::save_restore.
		uint32_t phase = 0;
		ymfm::ymfm_saved_state read(bytes, false);
		read.save_restore(phase);
		return phase;
	};
	const uint32_t initial_step = cache.phase_step;
	for (uint32_t step : {0x55555555u, 0x7fffffffu, 0xfffffffdu, 0u, 1u}) {
		cache.phase_step = step;
		for (unsigned n : {3, 1, 127, 128, 4095}) {
			const auto start = capture();
			const uint32_t expected = uint32_t(start + uint64_t(n) * step);
			np2sound::Sustained::advance(engine, 1, n);
			if (capture() != expected || cache.phase_step != step) return false;
		}
	}
	cache.phase_step = initial_step;
	if constexpr (!opl) {
		using P = np2sound::Preparation<ymfm::fm_engine_base<Reg>>;
		for (uint32_t start : {0u, 1u, 2u, 0xfffffffcu, 0xfffffffdu, 0xfffffffeu, 1024u, 1025u, 1026u}) {
			uint32_t counter = start;
			for (unsigned n = 0; n <= P::interval; ++n) {
				if (P::opn_counter(start, n) != counter) return false;
				if ((++counter & 3) == 3) ++counter;
			}
		}
		for (unsigned level = 0; level < 1024; ++level) {
			auto *row = np2sound::opn_sine(level);
			for (unsigned p = 0; p < 1024; ++p) {
				const auto wave = cache.waveform[p];
				const int v = int(ymfm::attenuation_to_volume((wave & 0x7fff) + 4 * level));
				if (row[p] != ((wave & 0x8000) ? -v : v)) {
					std::fprintf(stderr, "OPN amplitude mismatch at level %u, phase %u\n", level, p);
					return false;
				}
			}
		}
	}
	// The slowest envelope repeats its step opportunity every 2048
	// envelope clocks. Check the first and last such periods, tick by tick.
	for (unsigned rate = 1; rate < 64; ++rate) {
		cache.eg_rate[ymfm::EG_ATTACK] = uint8_t(rate);
		for (unsigned c = 0; c < 8192; ++c) {
			if ((c & 3) >= (opl ? 1u : 3u)) continue;
			for (uint32_t start : {c, c + 0xffffe000u}) {
				uint32_t counter = start;
				unsigned n = 0;
				while (n < Block::span) {
					if (!(counter & 3) && !(((counter >> 2) << (rate >> 2)) & 2047)) break;
					if (opl) counter += 4;
					else if ((++counter & 3) == 3) ++counter;
					++n;
				}
				if (Block::fixed_span(channel, start, Block::span) != n) {
					std::fprintf(stderr, "Envelope mismatch at rate %u, counter %08x\n", rate, start);
					return false;
				}
			}
		}
	}
	return true;
}

template bool check_operator_tables(ymfm::fm_engine_base<ymfm::opn_registers> &);
template bool check_operator_tables(ymfm::fm_engine_base<ymfm::opna_registers> &);
template bool check_operator_tables(ymfm::fm_engine_base<ymfm::opl3_registers> &);
