// The OPN and OPL implementation files also define chips which reference
// these engines. Keep all build products out of the dependency checkout.
// Both included units are part of ymfm-fix, BSD-3-Clause.
#include <ymfm_adpcm.cpp>
#ifndef NP2_YMFM_REFERENCE
#include "np2_operators.h"
#endif
#include <ymfm_pcm.cpp>
