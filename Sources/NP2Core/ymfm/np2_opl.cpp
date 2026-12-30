// Copyright (c) 2026 shunnag. MIT. The included ymfm-fix source is BSD-3-Clause.
#include "np2_opl.h"
#include "np2_fm.h"

// Keep NP2Kai's OPL3 retrigger when a driver writes key off and on between
// two samples. Store it in the operator's resettable, serialised key state.
// This avoids the uninitialised, unsaved latch in the older mamebsd copy.
namespace ymfm {
template<>
void fm_operator<opl3_registers>::keyonoff(uint32_t on, keyon_type type) {
	uint8_t before = m_keyon_live;
	m_keyon_live = (before & ~(1u << type)) | ((on & 1) << type);
	if (m_key_state && !before && m_keyon_live) m_key_state = 2;
}

template<>
void fm_operator<opl3_registers>::clock_keystate(uint32_t key) {
	if (key == m_key_state) return;
	bool retrigger = m_key_state == 2;
	m_key_state = uint8_t(key);
	if (!key) start_release();
	else if (!retrigger) start_attack();
	else {
		m_env_state = EG_RELEASE;
		start_attack(true);
	}
}

#ifndef NP2_YMFM_REFERENCE
template<> inline int32_t fm_operator<opl3_registers>::compute_volume(uint32_t phase, uint32_t am) const {
	if (m_env_attenuation > EG_QUIET && !m_regs.eg_bypass()) return 0;
	const auto wave = m_cache.waveform[phase & (opl3_registers::WAVEFORM_LENGTH - 1)];
	return np2sound::levels.at(wave, envelope_attenuation(am));
}
#endif
} // namespace ymfm

// Instantiate the templates here, with the specialisations above visible.
#include <ymfm_opl.cpp>

namespace np2sound {
#ifndef NP2_YMFM_REFERENCE
// Access the existing engine through a pointer to a base-class member.
// NP2 owns a plain ymf262 object. No cast or duplicate chip state.
struct OplAccess : ymfm::ymf262 {
	static constexpr auto engine = &OplAccess::m_fm;
};

static uint32_t released(ymfm::ymf262::fm_engine &fm) {
	uint32_t mask = 0;
	const bool rhythm = fm.regs().rhythm_enable();
	for (unsigned c = 0; c < ymfm::ymf262::fm_engine::CHANNELS; ++c) {
		// Percussion uses cross-channel phases even on silent slots.
		if (rhythm && c >= 6 && c <= 8) continue;
		auto *channel = fm.debug_channel(c);
		unsigned i = 0;
		for (; i < 4; ++i) {
			auto *op = channel->debug_operator(i);
			if (op && (op->debug_eg_state() != ymfm::EG_RELEASE ||
			           op->debug_eg_attenuation() != 0x3ff ||
			           op->debug_cache().phase_step == ymfm::opdata_cache::PHASE_STEP_DYNAMIC))
				break;
		}
		if (i == 4) mask |= 1u << c;
	}
	return mask;
}
#endif

void opl_generate(ymfm::ymf262 &chip, ymfm::ymf262::output_data *out, uint32_t ticks) {
#ifndef NP2_YMFM_REFERENCE
	// Test modes can play released slots or reset phases on every tick.
	const auto &regs = (chip.*OplAccess::engine).regs();
	if (ticks >= 16 && !regs.phase_reset() && !regs.eg_bypass() && !regs.eg_level_reset()) {
		// Run normal preparation (including OPL3 operator remapping,
		// retriggers, key changes) and drain the two feedback registers.
		chip.generate(out, 3);
		ticks -= 3;
		out += 3;
		auto &fm = chip.*OplAccess::engine;
		const uint32_t silent = released(fm);
		const uint32_t active = ymfm::ymf262::fm_engine::ALL_CHANNELS ^ silent;
		// Empty blocks still advance the global clocks before phase catch-up.
		if (ChannelBlock<ymfm::ymf262::fm_engine>::generate(fm, out, ticks, active, active)) {
			for (uint32_t i = 0; i < ticks; ++i) out[i].clamp16();
			if (silent) Sustained::advance(fm, silent, ticks);
			return;
		}
		if (silent) {
			for (uint32_t i = 0; i < ticks; ++i) {
				fm.clock(active);
				out[i].clear();
				if (active) {
					fm.output(out[i], 0, 32767, active);
					out[i].clamp16();
				}
			}
			Sustained::advance(fm, silent, ticks);
			return;
		}
	}
#endif
	chip.generate(out, ticks);
}
} // namespace np2sound
