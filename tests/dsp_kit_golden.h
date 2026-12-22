// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace pmot {

struct GoldenEntry { const char* name; uint64_t hash; };

inline constexpr GoldenEntry kGolden[] = {
    {"math_exp2", 0xb10b1cc9abec252dULL},
    {"math_log2", 0x6b855fcf7487fc3aULL},
    {"math_sin", 0xa305285dbf153598ULL},
    {"math_cos", 0x60cfdbdf6f7f8abeULL},
    {"math_tan_pi", 0x03a053b82716a388ULL},
    {"math_tanh", 0xa521938463f286a4ULL},
    {"math_note_to_freq", 0x465a912a2b652758ULL},
    {"math_db_to_gain", 0x5f3007dbbf854563ULL},
    {"delay_int", 0x11c8faf52d7f10abULL},
    {"delay_lagrange3", 0x11f34f373abf7c97ULL},
    {"svf_lowpass", 0xf2e72f396df003b4ULL},
    {"svf_highpass", 0x1e2b89477b5a41c4ULL},
    {"svf_bandpass", 0x68c1a166dfee2759ULL},
    {"svf_notch", 0xdbcbaf393bc68cf1ULL},
    {"svf_peak", 0x2079756b5333e958ULL},
    {"svf_allpass", 0x62df71873eabb903ULL},
    {"svf_bell", 0x7f7f0b805cc245d5ULL},
    {"svf_low_shelf", 0xdddd9c933d9cf479ULL},
    {"svf_high_shelf", 0x1f8438cbb4655f96ULL},
    {"svf_lowpass_mod", 0x76ed155d3c1dda68ULL},
    {"svf_bell_mod", 0x98b4217950256728ULL},
    {"one_pole_lowpass", 0x6dc145559f770dc8ULL},
    {"one_pole_highpass", 0xa6ebefefdb95d7b7ULL},
    {"one_pole_lowpass_mod", 0xad1acde155a5e644ULL},
    {"dc_blocker", 0x2d86784dc42b4af5ULL},
    {"adaa_hard_clip", 0xd37c5458394380a5ULL},
    {"adaa_tanh", 0xe40fd29284b4ba33ULL},
    {"halfband_up", 0xee21ae045d2633f0ULL},
    {"halfband_down", 0xcf59b367a8c9aabfULL},
    {"halfband_round", 0xcd5a55c3fe31c6f6ULL},
};

}
