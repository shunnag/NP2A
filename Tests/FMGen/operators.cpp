// NP2A independent fmgen arithmetic test.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include "fmgen_headers.h"
#include "fmgen_misc.h"
#include "fmgen_fmgen.h"
#include "fmgen_fmgeninl.h"

using namespace FM;

static Chip chip;
static Channel4 channels[8];
static uint32_t state = 21;
static uint32_t nextValue() {
    state = state * 1664525 + 1013904223;
    return state >> 4;
}

static void setTone(Channel4& ch, int mode) {
    ch.KeyControl(0);
    ch.SetFNum(mode ? nextValue() & 0x3fff : 0x226a);
    ch.SetFB(mode ? nextValue() % 8 : 0);
    for (int j = 0; j < 4; ++j) {
        auto& slot = ch.op[j];
        slot.SetDT(mode ? nextValue() % 8 : 0);
        slot.SetMULTI(mode ? nextValue() % 16 : 1);
        slot.SetTL(mode ? nextValue() % (mode == 1 ? 48 : 128) : (j ? 127 : 8), false);
        slot.SetKS(mode ? nextValue() % 4 : 0);
        slot.SetAR(mode ? nextValue() % 32 * 2 : 62);
        slot.SetDR(mode ? nextValue() % 32 * 2 : 0);
        slot.SetSR(mode ? nextValue() % 32 * 2 : 0);
        slot.SetSL(mode ? nextValue() % 15 * 4 : 0);
        slot.SetRR(mode ? nextValue() % 16 * 4 + 2 : 10);
        slot.SetSSGEC(mode == 2 ? nextValue() % 16 : 0);
        slot.SetAMON(mode == 3 || mode == 6);
        slot.Mute(mode == 4 && nextValue() % 2);
    }
    ch.KeyControl(mode == 4 ? nextValue() % 16 : (mode ? 15 : 1));
}

// Probe signed SSG values and both sides of the zero cutoff. Keep
// PG, the feedback history and the delayed output in the comparison.
static void setEnvelope(Channel4& ch, int n) {
    constexpr int levels[] = {-16, -8, 0, 8, 7000, 7160, 7167, 7168, 7169, 7176, 8184, 8192};
    Channel4Data saved = {};
    ch.DataSave(&saved);
    for (auto& op : saved.op) {
        op.eg_out_ = levels[n++ % 12];
        op.eg_count_ = 100000;
        op.eg_count_diff_ = 0;
    }
    ch.DataLoad(&saved);
}

int main() {
    const unsigned rates[] = {11025, 22050, 32000, 44100, 48000, 88200, 96000, 192000};
    for (int mode = 0; mode < 8; ++mode) {
        bool lfo = mode == 3 || mode == 6;
        for (int i = 0; i < 8; ++i) {
            Channel4& ch = channels[i];
            ch.SetChip(&chip);
            ch.SetType(mode == 5 || mode == 6 ? typeM : typeN);
            ch.Reset();
            ch.SetAlgorithm(i);
            ch.SetMS(lfo ? 0x37 : 0);
        }
        for (unsigned rate : rates) {
            chip.SetRatio(((55466 << FM_RATIOBITS) + rate/2) / rate);
            for (int block = 0; block < 32; ++block) {
                int i = 0;
                for (auto& ch : channels) {
                    if (block % 4 == 0) setTone(ch, mode);
                    if (mode && block % 4 == 3) ch.KeyControl(0);
                    ch.Prepare();
                    if (mode == 7) setEnvelope(ch, block + i);
                    ++i;
                }
                int32_t audio[1024][8];
                for (int frame = 0; frame < 1024; ++frame) {
                    if (lfo) {
                        chip.SetAML(frame & 255);
                        chip.SetPML((frame + 32) & 255);
                    }
                    for (int k = 0; k < 8; ++k) {
                        Channel4& ch = channels[k];
                        switch (mode) {
                        case 3: audio[frame][k] = ch.CalcL(); break;
                        case 5: audio[frame][k] = ch.CalcN(nextValue()); break;
                        case 6: audio[frame][k] = ch.CalcLN(nextValue()); break;
                        default: audio[frame][k] = ch.Calc(); break;
                        }
                    }
                }
                if (std::fwrite(audio, sizeof(audio), 1, stdout) != 1) return 1;
                for (auto& ch : channels) {
                    Channel4Data saved;
                    std::memset(&saved, 0, sizeof(saved));
                    ch.DataSave(&saved);
                    if (std::fwrite(&saved, sizeof(saved), 1, stdout) != 1) return 1;
                }
            }
        }
    }
    return std::fflush(stdout) != 0;
}
