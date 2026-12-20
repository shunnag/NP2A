// Copyright (c) 2026 shunnag. MIT.
#pragma once
#ifndef NP2_YMFM_REFERENCE
#include <ymfm.h>
#include "np2_operators.h"
#endif
#include <ymfm_opl.h>

namespace np2sound {
void opl_generate(ymfm::ymf262 &chip, ymfm::ymf262::output_data *out, uint32_t ticks);
}
