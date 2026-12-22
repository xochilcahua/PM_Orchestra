// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/dsp/svf.h>
#include <pmo/dsp/one_pole.h>
#include <pmo/dsp/dc_blocker.h>
#include <pmo/dsp/delay_line.h>
#include <pmo/dsp/adaa.h>
#include <pmo/dsp/halfband.h>
#include <pmo/lanes.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "support/dsp_common.h"

using pmo::f4;
using pmo::m4;
using pmo::dsp::Svf;
using pmo::dsp::SvfMode;
using pmo::dsp::OnePole;
using pmo::dsp::OnePoleMode;
using pmo::dsp::DcBlocker;
using pmo::dsp::DelayLine;
using pmo::dsp::AdaaHardClip;
using pmo::dsp::AdaaTanh;
using pmo::dsp::HalfbandUp;
using pmo::dsp::HalfbandDown;

namespace {

inline std::array<std::vector<float>, 4> make_lane_inputs(size_t n, uint64_t seed_base) {
    std::array<std::vector<float>, 4> in;
    for (int l = 0; l < 4; ++l) {
        in[l] = pmot::make_noise(n, seed_base + l * 0x9e3779b97f4a7c15ull, 0.5f);
    }
    return in;
}

template <class Proc, class InVec>
std::array<std::vector<float>, 4> run_lanes(Proc& obj, const InVec& in, size_t n) {
    std::array<std::vector<float>, 4> out;
    for (int l = 0; l < 4; ++l) out[l].resize(n);
    for (size_t i = 0; i < n; ++i) {
        f4 x(in[0][i], in[1][i], in[2][i], in[3][i]);
        f4 y = obj.process(x);
        for (int l = 0; l < 4; ++l) out[l][i] = y[l];
    }
    return out;
}

std::array<std::vector<float>, 4> run_delay_lanes(DelayLine<f4>& dl, const std::array<std::vector<float>, 4>& in, size_t n, float delay) {
    std::array<std::vector<float>, 4> out;
    for (int l = 0; l < 4; ++l) out[l].resize(n);
    for (size_t i = 0; i < n; ++i) {
        f4 x(in[0][i], in[1][i], in[2][i], in[3][i]);
        dl.push(x);
        f4 y = dl.read_lagrange3(f4(delay));
        for (int l = 0; l < 4; ++l) out[l][i] = y[l];
    }
    return out;
}

std::array<std::array<std::vector<float>, 4>, 2> run_halfband_up_lanes(HalfbandUp<f4>& hb, const std::array<std::vector<float>, 4>& in, size_t n) {
    std::array<std::array<std::vector<float>, 4>, 2> out;
    for (int k = 0; k < 2; ++k) for (int l = 0; l < 4; ++l) out[k][l].resize(n);
    for (size_t i = 0; i < n; ++i) {
        f4 x(in[0][i], in[1][i], in[2][i], in[3][i]);
        f4 y0, y1;
        hb.process(x, y0, y1);
        for (int l = 0; l < 4; ++l) {
            out[0][l][i] = y0[l];
            out[1][l][i] = y1[l];
        }
    }
    return out;
}

std::array<std::vector<float>, 4> run_halfband_down_lanes(HalfbandDown<f4>& hb,
    const std::array<std::vector<float>, 4>& in_first,
    const std::array<std::vector<float>, 4>& in_second,
    size_t n) {
    std::array<std::vector<float>, 4> out;
    for (int l = 0; l < 4; ++l) out[l].resize(n);
    for (size_t i = 0; i < n; ++i) {
        f4 x0(in_first[0][i], in_first[1][i], in_first[2][i], in_first[3][i]);
        f4 x1(in_second[0][i], in_second[1][i], in_second[2][i], in_second[3][i]);
        f4 y = hb.process(x0, x1);
        for (int l = 0; l < 4; ++l) out[l][i] = y[l];
    }
    return out;
}

void check_masked_identical(const std::array<std::vector<float>, 4>& a,
                            const std::array<std::vector<float>, 4>& b,
                            m4 mask,
                            const char* tag) {
    for (int l = 0; l < 4; ++l) {
        if (mask[l]) {
            CHECK_MESSAGE(a[l] == b[l],
                tag << " lane " << l << ": outputs differ after masked reset");
        }
    }
}

void check_unmasked_identical(const std::array<std::vector<float>, 4>& a,
                              const std::array<std::vector<float>, 4>& b,
                              m4 mask,
                              const char* tag) {
    for (int l = 0; l < 4; ++l) {
        if (!mask[l]) {
            CHECK_MESSAGE(a[l] == b[l],
                tag << " lane " << l << ": unmasked lane changed after masked reset");
        }
    }
}

static const m4 kMasks[] = {
    m4(false),
    m4(true),
    m4(true, false, false, false),
    m4(false, true, false, false),
    m4(false, false, true, false),
    m4(false, false, false, true),
    m4(true, false, true, false)
};
static const char* kMaskNames[] = {
    "none", "all", "lane0", "lane1", "lane2", "lane3", "lanes0and2"
};

template <class Proc, class Factory>
void test_reset_protocol(Factory make_proc, const char* name) {
    const size_t n1 = 200, n2 = 200;
    const auto in = make_lane_inputs(n1 + n2, 0x123456789abcdeFull);

    std::array<std::vector<float>, 4> in_second;
    for (int l = 0; l < 4; ++l) {
        in_second[l].assign(in[l].begin() + n1, in[l].end());
    }

    for (size_t mi = 0; mi < sizeof(kMasks)/sizeof(kMasks[0]); ++mi) {
        m4 mask = kMasks[mi];
        const char* mname = kMaskNames[mi];

        Proc a = make_proc();
        auto a_full = run_lanes(a, in, n1 + n2);

        Proc b = make_proc();
        auto b_first = run_lanes(b, in, n1);
        b.reset(mask);
        auto b_second = run_lanes(b, in_second, n2);

        Proc c = make_proc();
        auto c_second = run_lanes(c, in_second, n2);

        std::array<std::vector<float>, 4> a_second;
        for (int l = 0; l < 4; ++l) {
            a_second[l].assign(a_full[l].begin() + n1, a_full[l].end());
        }
        check_unmasked_identical(a_second, b_second, mask, (std::string(name) + "/" + mname + "/unmasked").c_str());
        check_masked_identical(c_second, b_second, mask, (std::string(name) + "/" + mname + "/masked").c_str());
    }
}

template <class Factory>
void test_reset_protocol_delay(Factory make_proc, const char* name, float delay) {
    const size_t n1 = 200, n2 = 200;
    const auto in = make_lane_inputs(n1 + n2, 0x123456789abcdeFull);

    std::array<std::vector<float>, 4> in_second;
    for (int l = 0; l < 4; ++l) {
        in_second[l].assign(in[l].begin() + n1, in[l].end());
    }

    for (size_t mi = 0; mi < sizeof(kMasks)/sizeof(kMasks[0]); ++mi) {
        m4 mask = kMasks[mi];
        const char* mname = kMaskNames[mi];

        DelayLine<f4> a = make_proc();
        auto a_full = run_delay_lanes(a, in, n1 + n2, delay);

        DelayLine<f4> b = make_proc();
        auto b_first = run_delay_lanes(b, in, n1, delay);
        b.reset(mask);
        auto b_second = run_delay_lanes(b, in_second, n2, delay);

        DelayLine<f4> c = make_proc();
        auto c_second = run_delay_lanes(c, in_second, n2, delay);

        std::array<std::vector<float>, 4> a_second;
        for (int l = 0; l < 4; ++l) {
            a_second[l].assign(a_full[l].begin() + n1, a_full[l].end());
        }
        check_unmasked_identical(a_second, b_second, mask, (std::string(name) + "/" + mname + "/unmasked").c_str());
        check_masked_identical(c_second, b_second, mask, (std::string(name) + "/" + mname + "/masked").c_str());
    }
}

template <class Factory>
void test_reset_protocol_hbup(Factory make_proc, const char* name) {
    const size_t n1 = 200, n2 = 200;
    const auto in = make_lane_inputs(n1 + n2, 0x123456789abcdeFull);

    std::array<std::vector<float>, 4> in_second;
    for (int l = 0; l < 4; ++l) {
        in_second[l].assign(in[l].begin() + n1, in[l].end());
    }

    for (size_t mi = 0; mi < sizeof(kMasks)/sizeof(kMasks[0]); ++mi) {
        m4 mask = kMasks[mi];
        const char* mname = kMaskNames[mi];

        HalfbandUp<f4> a = make_proc();
        auto a_full = run_halfband_up_lanes(a, in, n1 + n2);

        HalfbandUp<f4> b = make_proc();
        auto b_first = run_halfband_up_lanes(b, in, n1);
        b.reset(mask);
        auto b_second = run_halfband_up_lanes(b, in_second, n2);

        HalfbandUp<f4> c = make_proc();
        auto c_second = run_halfband_up_lanes(c, in_second, n2);

        for (int k = 0; k < 2; ++k) {
            std::array<std::vector<float>, 4> a_second, b_second_k, c_second_k;
            for (int l = 0; l < 4; ++l) {
                a_second[l].assign(a_full[k][l].begin() + n1, a_full[k][l].end());
                b_second_k[l] = b_second[k][l];
                c_second_k[l] = c_second[k][l];
            }
            check_unmasked_identical(a_second, b_second_k, mask, (std::string(name) + "/" + mname + "/out" + std::to_string(k) + "/unmasked").c_str());
            check_masked_identical(c_second_k, b_second_k, mask, (std::string(name) + "/" + mname + "/out" + std::to_string(k) + "/masked").c_str());
        }
    }
}

template <class Factory>
void test_reset_protocol_hbdown(Factory make_proc, const char* name) {
    const size_t n1 = 200, n2 = 200;
    const auto in_first = make_lane_inputs(n1 + n2, 0x123456789abcdeFull);
    const auto in_second = make_lane_inputs(n1 + n2, 0xfedcba9876543210ull);

    std::array<std::vector<float>, 4> in_first_second, in_second_second;
    for (int l = 0; l < 4; ++l) {
        in_first_second[l].assign(in_first[l].begin() + n1, in_first[l].end());
        in_second_second[l].assign(in_second[l].begin() + n1, in_second[l].end());
    }

    for (size_t mi = 0; mi < sizeof(kMasks)/sizeof(kMasks[0]); ++mi) {
        m4 mask = kMasks[mi];
        const char* mname = kMaskNames[mi];

        HalfbandDown<f4> a = make_proc();
        auto a_full = run_halfband_down_lanes(a, in_first, in_second, n1 + n2);

        HalfbandDown<f4> b = make_proc();
        auto b_first = run_halfband_down_lanes(b, in_first, in_second, n1);
        b.reset(mask);
        auto b_second = run_halfband_down_lanes(b, in_first_second, in_second_second, n2);

        HalfbandDown<f4> c = make_proc();
        auto c_second = run_halfband_down_lanes(c, in_first_second, in_second_second, n2);

        std::array<std::vector<float>, 4> a_second;
        for (int l = 0; l < 4; ++l) {
            a_second[l].assign(a_full[l].begin() + n1, a_full[l].end());
        }
        check_unmasked_identical(a_second, b_second, mask, (std::string(name) + "/" + mname + "/unmasked").c_str());
        check_masked_identical(c_second, b_second, mask, (std::string(name) + "/" + mname + "/masked").c_str());
    }
}

}

TEST_CASE("dsp kit: Svf reset(m4) per lane") {
    test_reset_protocol<Svf<f4>>([]{
        Svf<f4> s;
        s.prepare(48000.0f);
        s.set(SvfMode::Lowpass, f4(200.0f, 500.0f, 1000.0f, 5000.0f), f4(0.7f, 1.0f, 2.0f, 5.0f));
        return s;
    }, "svf");
}

TEST_CASE("dsp kit: OnePole reset(m4) per lane") {
    test_reset_protocol<OnePole<f4>>([]{
        OnePole<f4> p;
        p.prepare(48000.0f);
        p.set(OnePoleMode::Lowpass, f4(100.0f, 300.0f, 1000.0f, 3000.0f));
        return p;
    }, "onepole_lowpass");

    test_reset_protocol<OnePole<f4>>([]{
        OnePole<f4> p;
        p.prepare(48000.0f);
        p.set(OnePoleMode::Highpass, f4(100.0f, 300.0f, 1000.0f, 3000.0f));
        return p;
    }, "onepole_highpass");
}

TEST_CASE("dsp kit: DcBlocker reset(m4) per lane") {
    test_reset_protocol<DcBlocker<f4>>([]{
        DcBlocker<f4> d;
        d.set_pole(f4(0.99f, 0.995f, 0.999f, 0.9999f));
        return d;
    }, "dcblocker");
}

TEST_CASE("dsp kit: DelayLine reset(m4) per lane") {
    test_reset_protocol_delay([]{
        DelayLine<f4> dl;
        dl.prepare(1024);
        return dl;
    }, "delayline", 10.5f);
}

TEST_CASE("dsp kit: AdaaHardClip reset(m4) per lane") {
    test_reset_protocol<AdaaHardClip<f4>>([]{
        AdaaHardClip<f4> s;
        return s;
    }, "adaa_hardclip");
}

TEST_CASE("dsp kit: AdaaTanh reset(m4) per lane") {
    test_reset_protocol<AdaaTanh<f4>>([]{
        AdaaTanh<f4> s;
        return s;
    }, "adaa_tanh");
}

TEST_CASE("dsp kit: HalfbandUp reset(m4) per lane") {
    test_reset_protocol_hbup([]{
        HalfbandUp<f4> hb;
        return hb;
    }, "halfband_up");
}

TEST_CASE("dsp kit: HalfbandDown reset(m4) per lane") {
    test_reset_protocol_hbdown([]{
        HalfbandDown<f4> hb;
        return hb;
    }, "halfband_down");
}