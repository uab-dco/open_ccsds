// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the integer wavelet transform: the hand-made cases of fuzz_iwt, built with
// its input format (fuzz/format_iwt.hpp). Every expected output is written out here as text,
// derived by hand from equations 21 to 23 and 27; none of it is computed by the code under test.
// The worked values are explained next to each case.
//
// Usage: ccsds122x1b1_gen_iwt_samples <sample dir> <inventory file>
// for the repository: ccsds122x1b1/sample ccsds122x1b1/doc/vectors-iwt.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_iwt.hpp"
#include "gen_expected.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

namespace iwt = inputfmt::iwt;

/// @param[in] values the sequence.
/// @return "[v0 v1 ...]".
std::string list(const std::vector<std::int64_t> &values) {
    std::string out = "[";
    for (std::size_t i = 0; i < values.size(); ++i) {
        out += (i == 0 ? "" : " ") + std::to_string(values[i]);
    }
    return out + "]";
}

/// A hand case: signed 8-bit samples, 32-bit type.
void add_iwt_case(gen122x1::Cases &cases, const std::string &folder, const std::string &description,
                  const std::vector<std::int64_t> &x, const std::vector<std::int64_t> &single,
                  const std::vector<std::int64_t> &five, bool single_only) {
    iwt::Input in;
    in.length = x.size();
    in.depth = 8;
    in.is_signed = true;
    in.single_only = single_only;
    in.data = iwt::data_for(in, x);
    const std::string text = "iwt N=" + gen::num(x.size()) + " depth=8 signed 32\nsingle " +
                             list(single) + "\n" + (single_only ? "" : "five " + list(five) + "\n");
    cases.add_worked("fuzz_iwt", folder, description, iwt::serialize(in), text);
}

void add_iwt_worked(gen122x1::Cases &cases) {
    // Equations 21 to 23, by hand. N = 1: L = {x0}.
    add_iwt_case(cases, "worked", "N = 1: the sample is its own L", {7}, {7}, {7}, false);
    // N = 2: h0 = x1 - x0 (k = q - 1 and N even); l0 = x0 + floor((h0 + 1) / 2).
    // {3, 10}: h0 = 7, l0 = 3 + 4 = 7.
    add_iwt_case(cases, "worked", "N = 2, {3, 10}: h0 = 7, l0 = 7", {3, 10}, {7, 7}, {7, 7}, false);
    // {-4, 1}: h0 = 5, l0 = -4 + floor(6 / 2) = -1.
    add_iwt_case(cases, "worked", "N = 2, {-4, 1}: h0 = 5, l0 = -1", {-4, 1}, {-1, 5}, {-1, 5},
                 false);
    // N = 3: h0 = x1 - floor((x0 + x2) / 2); l0 = x0 + floor((h0 + 1) / 2) (k = 0);
    // l1 = x2 + floor((h0 + 1) / 2) (k = p - 1, N odd). {4, -2, 9}: h0 = -2 - 6 = -8;
    // l0 = 4 + floor(-7 / 2) = 4 - 4 = 0; l1 = 9 - 4 = 5. Five levels: L1 = {0, 5} has N = 2:
    // h = 5, l = 0 + floor(6 / 2) = 3, so L2 = {3}, H2 = {5}; output L5 H5 H4 H3 H2 H1 = {3, 5,
    // -8}.
    add_iwt_case(cases, "worked", "N = 3, {4, -2, 9}", {4, -2, 9}, {0, 5, -8}, {3, 5, -8}, false);
    // N = 4: h0 = x1 - floor((x0 + x2) / 2); h1 = x3 - x2 (k = q - 1, N even);
    // l0 = x0 + floor((h0 + 1) / 2); l1 = x2 + floor((h0 + h1 + 2) / 4).
    // {1, -5, 2, 6}: h0 = -5 - 1 = -6; h1 = 4; l0 = 1 + floor(-5 / 2) = 1 - 3 = -2;
    // l1 = 2 + floor(0 / 4) = 2. Five levels: L1 = {-2, 2}: h = 4, l = -2 + 2 = 0; output {0, 4,
    // -6, 4}.
    add_iwt_case(cases, "worked", "N = 4, {1, -5, 2, 6}", {1, -5, 2, 6}, {-2, 2, -6, 4},
                 {0, 4, -6, 4}, false);
    // N = 5: h0 = -3 - floor(13 / 2) = -9; h1 = 0 - floor(1 / 2) = 0; l0 = 5 + floor(-8 / 2) = 1;
    // l1 = 8 + floor(-7 / 4) = 8 - 2 = 6; l2 = -7 + floor(1 / 2) = -7. Five levels: L1 = {1, 6, -7}
    // (N = 3): h0 = 6 - floor(-6 / 2) = 9; l0 = 1 + 5 = 6; l1 = -7 + 5 = -2; L2 = {6, -2}, H2 =
    // {9}; L2 (N = 2): h = -8, l = 6 + floor(-7 / 2) = 2; L3 = {2}, H3 = {-8}; levels 4 and 5 do
    // nothing.
    add_iwt_case(cases, "worked", "N = 5, {5, -3, 8, 0, -7}", {5, -3, 8, 0, -7}, {1, 6, -7, -9, 0},
                 {2, -8, 9, -9, 0}, false);
    // G120.3 5.2.1: N = 256, nonzero samples x126 .. x130 = 100, -50, 31, 77, -9 only.
    // h62 = x125 - floor((x124 + x126) / 2) = -50; h63 = -50 - floor((100 + 31) / 2) = -115;
    // h64 = 77 - floor((31 - 9) / 2) = 66; h65 = 0 - floor(-9 / 2) = 5; the others are 0.
    // l62 = floor((h61 + h62 + 2) / 4) = -12; l63 = 100 + floor(-163 / 4) = 59;
    // l64 = 31 + floor((-115 + 66 + 2) / 4) = 31 - 12 = 19 (the closed form of G120.3 gives
    // 31 + floor(-11.75) too); l65 = -9 + floor(73 / 4) = 9; l66 = floor((5 + 0 + 2) / 4) = 1.
    std::vector<std::int64_t> x(256, 0);
    std::vector<std::int64_t> single(256, 0);
    const std::int64_t nonzero[5] = {100, -50, 31, 77, -9};
    for (std::size_t i = 0; i < 5; ++i) {
        x[126 + i] = nonzero[i];
    }
    const std::int64_t low[5] = {-12, 59, 19, 9, 1}; // l62 .. l66
    for (std::size_t i = 0; i < 5; ++i) {
        single[62 + i] = low[i];
    }
    const std::int64_t high[4] = {-50, -115, 66, 5}; // h62 .. h65
    for (std::size_t i = 0; i < 4; ++i) {
        single[128 + 62 + i] = high[i];
    }
    add_iwt_case(cases, "worked",
                 "N = 256 with five nonzero samples: l64 = 19 and h64 = 66", x, single, {},
                 true);
}

void add_iwt_generated(gen122x1::Cases &cases) {
    struct Style {
        unsigned depth;
        bool is_signed;
        bool wide;
        bool extremes;
    };
    const std::vector<Style> styles{
        Style{.depth = 16, .is_signed = true, .wide = false, .extremes = false},
        Style{.depth = 8, .is_signed = false, .wide = false, .extremes = false},
        Style{.depth = 16, .is_signed = true, .wide = true, .extremes = true},
        Style{.depth = 29, .is_signed = true, .wide = false, .extremes = true},
        Style{.depth = 29, .is_signed = false, .wide = false, .extremes = true},
        Style{.depth = 31, .is_signed = true, .wide = true, .extremes = true},
        Style{.depth = 31, .is_signed = false, .wide = true, .extremes = true},
        Style{.depth = 24, .is_signed = true, .wide = true, .extremes = true},
        Style{.depth = 24, .is_signed = false, .wide = true, .extremes = true}};
    const std::vector<std::uint8_t> spread{0x9E, 0x37, 0x79, 0xB9, 0x85, 0xEB, 0xCA, 0x87,
                                           0x27, 0xD4, 0xEF, 0xA5, 0x31, 0x62, 0x99, 0x0C,
                                           0xF1, 0x58, 0x23, 0xAD, 0x44, 0x7E, 0xC0, 0x13};
    const std::vector<std::uint8_t> pattern{1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0,
                                            1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    for (const std::size_t length :
         {1U,  2U,  3U,  4U,  5U,  6U,   7U,   8U,   9U,    16U,    17U,   18U,
          31U, 32U, 33U, 64U, 65U, 255U, 256U, 257U, 1000U, 65535U, 65536U}) {
        for (const Style &style : styles) {
            iwt::Input in;
            in.length = length;
            in.depth = style.depth;
            in.is_signed = style.is_signed;
            in.wide_samples = style.wide;
            in.extremes = style.extremes;
            in.data = style.extremes ? pattern : spread;
            cases.add("fuzz_iwt", "lengths",
                      "N = " + gen::num(length) + ", m = " + gen::num(style.depth) +
                          (style.is_signed ? ", signed" : ", unsigned") +
                          (style.wide ? ", 64-bit" : ", 32-bit") +
                          (style.extremes ? ", extremes" : ", spread"),
                      iwt::serialize(in));
        }
    }
    iwt::Input every;
    every.every_signal = true;
    cases.add_worked(
        "fuzz_iwt", "exhaustive",
        "every sequence of length 1 to 7 with values -1 to 2, of 8 to 12 with the values -2 and 3, "
        "lengths 1 to 70, 250 to 262, 1000, 4095, 4096",
        iwt::serialize(every), "exhaustive\n");
}

} // namespace

int main(int argc, char **argv) {
    gen122x1::Cases cases;
    add_iwt_worked(cases);
    add_iwt_generated(cases);
    const gen122x1::Module module{.title = "Hand-made vectors of the integer wavelet transform",
                                  .program = "ccsds122x1b1_gen_iwt_samples",
                                  .harnesses = {"fuzz_iwt"}};
    return gen122x1::run_generator_with_expected(module, cases, argc, argv);
}
