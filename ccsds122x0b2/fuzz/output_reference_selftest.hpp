// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// The output that fuzz_reference_selftest defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): the hand-worked cases of the reference model of
// CCSDS 122.0-B-2 (reference/). Every case has its derivation, worked out by hand from the text of
// the standard, in its comment, and the expected result as a literal; the model must give exactly
// that, else the program ends. Input format: format_reference_selftest.hpp.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_REFERENCE_SELFTEST_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_REFERENCE_SELFTEST_HPP

#include "format_reference_selftest.hpp"
#include "reference/blocks.hpp"
#include "reference/bpe.hpp"
#include "reference/dwt.hpp"
#include "reference/gaggle.hpp"
#include "reference/header.hpp"
#include "reference/segment.hpp"
#include "reference/tables.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace testing122 {
namespace selftest {

using reference::Bits;
using reference::Block;
using reference::HeaderFields;
using reference::Int;
using reference::Size;

/// @param[in] v values.
/// @return them as decimal numbers separated by a space.
inline std::string join(const std::vector<Int> &v) {
    std::string s;
    for (const Int x : v) {
        s += (s.empty() ? "" : " ") + std::to_string(x);
    }
    return s;
}

/// @param[in] segment the result of the coding of a segment.
/// @return its bits, or the reason of the refusal.
inline std::string bits_or_error(const std::expected<Bits, std::string> &segment) {
    return segment ? *segment : "refused: " + segment.error();
}

/// A header with the Start and End flags set (a one-segment image), the Float DWT (so that no
/// subband is weighted: every BitShift is 0), and no optional part.
inline HeaderFields base_fields() {
    HeaderFields f;
    f.p1.start_image = true;
    f.p1.end_image = true;
    f.p4.integer_dwt = false;
    return f;
}

// ---- Segment headers (4.2) ------------------------------------------------------------------

/// Header of example 1 of Green Book 120.1-G-3 (table 3-2), all four parts, last segment:
/// Part 1A: StartImg 1, EndImg 1, SegmentCount 0 (8 zeros), BitDepthDC 12 = 01100, BitDepthAC 10 =
/// 01010, reserved 0, Part2/3/4 flags 111: 11 00000000 01100 01010 0 111.
/// Part 1B: PadRows 0 = 000, reserved 00000.
/// Part 2: SegByteLimit 2^27 mod 2^27 = 27 zeros, DCStop 0, BitPlaneStop 0 = 00000, StageStop 11,
/// UseFill 0, reserved 0000.
/// Part 3: S = 16 = 20 bits 00000000000000010000, OptDCSelect 1, OptACSelect 1, reserved 00.
/// Part 4: DWTtype 1, reserved 0, ExtendedPixelBitDepthFlag 0, SignedPixels 0, PixelBitDepth 8 =
/// 1000, ImageWidth 32 = 00000000000000100000, TransposeImg 0, CodeWordLength 8-bit = 000,
/// CustomWtFlag 0, 20 zeros of weights, 11 reserved zeros. In all 24 + 8 + 40 + 24 + 64 = 160 bits.
inline std::string header_green_book_example_1() {
    HeaderFields f;
    f.p1 = {true, true, 0, 12, 10, 0};
    f.has_part2 = f.has_part3 = f.has_part4 = true;
    f.p3 = {16, true, true};
    f.p4.integer_dwt = true;
    f.p4.pixel_bit_depth = 8;
    f.p4.image_width = 32;
    return bits_or_error(reference::encode_header(f));
}
// clang-format off
inline constexpr const char *kHeaderGreenBookExample1 =
    "110000000001100010100111" "00000000" "000000000000000000000000000" "0" "00000" "11" "0"
    "0000" "00000000000000010000" "1" "1" "00" "1" "0" "0" "0" "1000" "00000000000000100000"
    "0" "000" "0" "00000000000000000000" "00000000000";
// clang-format on

/// Part 1A alone, a segment in the middle of an image: StartImg 0, EndImg 0, SegmentCount 42 =
/// 00101010, BitDepthDC 3 = 00011, BitDepthAC 2 = 00010, reserved 0, flags 000: no Part 1B.
inline std::string header_part_1a_only() {
    HeaderFields f;
    f.p1 = {false, false, 42, 3, 2, 0};
    return bits_or_error(reference::encode_header(f));
}
// clang-format off
inline constexpr const char *kHeaderPart1aOnly =
    "00" "00101010" "00011" "00010" "0" "000";
// clang-format on

/// Part 4 alone with unusual values: Part 1A: StartImg 1, EndImg 0, count 0, BitDepthDC 1 = 00001,
/// BitDepthAC 0 = 00000, reserved 0, flags 001. Part 4: DWTtype 0 (Float), reserved 0,
/// ExtendedPixelBitDepthFlag 1 (depth 20 > 16), SignedPixels 1, PixelBitDepth 20 mod 16 = 4 =
/// 0100; ImageWidth 1000 = 1111101000 in 20 bits; TransposeImg 1; CodeWordLength 64-bit = 111;
/// CustomWtFlag 1; the ten weights HH1 3 = 11, HL1 2 = 10, LH1 1 = 01, HH2 0 = 00, HL2 3 = 11,
/// LH2 2 = 10, HH3 1 = 01, HL3 0 = 00, LH3 3 = 11, LL3 2 = 10; 11 reserved zeros.
inline std::string header_part_4_extended() {
    HeaderFields f;
    f.p1 = {true, false, 0, 1, 0, 0};
    f.has_part4 = true;
    f.p4.integer_dwt = false;
    f.p4.signed_pixels = true;
    f.p4.pixel_bit_depth = 20;
    f.p4.image_width = 1000;
    f.p4.transpose = true;
    f.p4.code_word_bytes = 8;
    f.p4.custom_weights = true;
    f.p4.weight_exponent = {3, 2, 1, 0, 3, 2, 1, 0, 3, 2};
    return bits_or_error(reference::encode_header(f));
}
// clang-format off
inline constexpr const char *kHeaderPart4Extended =
    "10" "00000000" "00001" "00000" "0" "001" "0" "0" "1" "1" "0100" "00000000001111101000" "1"
    "111" "1" "11" "10" "01" "00" "11" "10" "01" "00" "11" "10" "00000000000";
// clang-format on

// ---- The wavelet transform (section 3) ----------------------------------------------------

/// Equations 5 and 6 with x = 3 -2 8 5 -4 7 (N = 3, so all three boundary forms of D occur):
/// D0 = x1 - floor(9/16 (x0+x2) - 1/16 (x2+x4) + 1/2) = -2 - floor(99/16 - 4/16 + 8/16) =
/// -2 - floor(103/16 = 6.4) = -8; D1 = D(N-2) = x3 - floor(9/16 (x2+x4) - 1/16 (x0+x4) + 1/2) =
/// 5 - floor((36 + 1 + 8)/16 = 2.8) = 3; D2 = x5 - floor(9/8 x4 - 1/8 x2 + 1/2) = 7 -
/// floor((-36 - 8 + 4)/8 = -5) = 12. C0 = x0 - floor(-D0/2 + 1/2) = 3 - floor(4.5) = -1; C1 = x2 -
/// floor(-(D0+D1)/4 + 1/2) = 8 - floor(1.25 + .5) = 7; C2 = x4 - floor(-(D1+D2)/4 + 1/2) = -4 -
/// floor(-3.75 + .5 = -3.25) = 0. The inverse (10, 11) gives x back: x0 = -1 + 4, x2 = 7 + 1, x4 =
/// 0 + (-4), x1 = -8 + 6, x3 = 3 + 2, x5 = 12 + (-5).
inline std::string dwt_int_three() {
    const std::vector<Int> x = {3, -2, 8, 5, -4, 7};
    const std::vector<Int> t = reference::int_forward_1d_literal(x);
    const bool agree = t == reference::int_forward_1d_lifting(x) &&
                       reference::int_inverse_1d_literal(t) == x &&
                       reference::int_inverse_1d_lifting(t) == x;
    return "C " + join({t.begin(), t.begin() + 3}) + "\nD " + join({t.begin() + 3, t.end()}) +
           "\nlifting and inverses agree: " + (agree ? "yes" : "no");
}
// clang-format off
inline constexpr const char *kDwtIntThree =
    "C -1 7 0\nD -8 3 12\nlifting and inverses agree: yes";
// clang-format on

/// N = 4, x = 5 -3 12 7 0 9 -6 4 (j = 1 is the general form of D): D0 = -3 - floor((153 - 12 +
/// 8)/16 = 9.3) = -12; D1 = 7 - floor((9 (12+0) - (5-6) + 8)/16 = 117/16 = 7.3) = 0; D2 = 9 -
/// floor((9 (0-6) - (12-6) + 8)/16 = -52/16 = -3.25) = 13; D3 = 4 - floor((9 (-6) - 0 + 4)/8 =
/// -6.25) = 11. C0 = 5 - floor(13/2 = 6.5) = -1; C1 = 12 - floor((12 + 2)/4 = 3.5) = 9; C2 = 0 -
/// floor((-13 + 2)/4 = -2.75) = 3; C3 = -6 - floor((-24 + 2)/4 = -5.5) = 0.
inline std::string dwt_int_four() {
    const std::vector<Int> x = {5, -3, 12, 7, 0, 9, -6, 4};
    const std::vector<Int> t = reference::int_forward_1d_literal(x);
    const bool agree = t == reference::int_forward_1d_lifting(x) &&
                       reference::int_inverse_1d_literal(t) == x &&
                       reference::int_inverse_1d_lifting(t) == x;
    return "C " + join({t.begin(), t.begin() + 4}) + "\nD " + join({t.begin() + 4, t.end()}) +
           "\nlifting and inverses agree: " + (agree ? "yes" : "no");
}
// clang-format off
inline constexpr const char *kDwtIntFour =
    "C -1 9 3 0\nD -12 0 13 11\nlifting and inverses agree: yes";
// clang-format on

/// A constant 24 x 24 image of 7 (the smallest allowed size). Every D of equation 5 is 7 -
/// floor(7 + 1/2) = 0 (9/16 * 14 - 1/16 * 14 = 7, and the boundary forms give 9/8 * 7 - 1/8 * 7
/// = 7), every C of equation 6 is 7 - floor(0 + 1/2) = 7. So after three levels LL3 (3 x 3) holds
/// 7 and everything else 0; with the weights of table 3-4 LL3 (2^3) holds 56.
inline std::string dwt_int_constant_image() {
    reference::Grid<Int> image(24, 24);
    for (Int &v : image.v) {
        v = 7;
    }
    reference::Grid<Int> literal = image;
    reference::Grid<Int> lifting = image;
    reference::forward_3_levels(literal, reference::int_forward_1d_literal);
    reference::forward_3_levels(lifting, reference::int_forward_1d_lifting);
    reference::Grid<Int> back = literal;
    reference::inverse_3_levels(back, reference::int_inverse_1d_literal);
    reference::Grid<Int> weighted = literal;
    reference::apply_weights(weighted, reference::kStandardWeightExponent);
    std::string out = "LL3 after weights:";
    std::size_t other_nonzero = 0;
    for (Size r = 0; r < 24; ++r) {
        for (Size c = 0; c < 24; ++c) {
            if (r < 3 && c < 3) {
                out += " " + std::to_string(weighted.at(r, c));
            } else if (weighted.at(r, c) != 0) {
                ++other_nonzero;
            }
        }
    }
    out += "\nnonzero elsewhere: " + std::to_string(other_nonzero);
    out += std::string("\nlifting equal: ") + (literal.v == lifting.v ? "yes" : "no");
    out += std::string("\ninverse restores the image: ") + (back.v == image.v ? "yes" : "no");
    return out;
}
// clang-format off
inline constexpr const char *kDwtIntConstantImage =
    "LL3 after weights: 56 56 56 56 56 56 56 56 56\nnonzero elsewhere: 0\nlifting equal: yes\n"
    "inverse restores the image: yes";
// clang-format on

/// Equation 3 on 8 samples of 1: C = sum of the taps h of table 3-2 = 0.852698679009 + 2
/// (0.377402855613
/// - 0.110624404418 - 0.023849465020 + 0.037828455507) = 0.852698679009 + 2 * 0.28075744168 =
/// 1.4142135624 (to 1e-6: 1.414214); D = sum of g = -0.788485616406 + 2 (0.418092273222 +
/// 0.040689417609 - 0.064538882629) = -0.788485616406 + 2 * 0.394242808202 = -2e-12 (0.000000).
/// Equation 8 on C = 1.4142135624, D = 0: x_2j = (q-2 + q0 + q2) C = (0.788485616406 - 2 *
/// 0.040689417609) C = 0.707106781188 * 1.4142135624 = 1.0000000; x_2j+1 = (q-3 + q-1 + q1 + q3) C
/// = (2 * 0.418092273222 - 2 * 0.064538882629) C = 0.707106781188 C = 1.0000000. Values in
/// millionths.
inline std::string dwt_float_constant() {
    const std::vector<reference::Real> x(8, 1.0L);
    const std::vector<reference::Real> t = reference::float_forward_1d(x);
    const std::vector<reference::Real> y = reference::float_inverse_1d(t);
    const auto micro = [](reference::Real v) {
        const Int m = reference::round_to_integer(v * 1000000.0L, reference::TieRule::AwayFromZero);
        return std::to_string(m);
    };
    std::string out = "C";
    for (Size j = 0; j < 4; ++j) {
        out += " " + micro(t[j]);
    }
    out += "\nD";
    for (Size j = 4; j < 8; ++j) {
        out += " " + micro(t[j]);
    }
    out += "\nx";
    for (const reference::Real v : y) {
        out += " " + micro(v);
    }
    return out;
}
// clang-format off
inline constexpr const char *kDwtFloatConstant =
    "C 1414214 1414214 1414214 1414214\nD 0 0 0 0\nx 1000000 1000000 1000000 1000000 1000000 "
    "1000000 1000000 1000000";
// clang-format on

/// A property of the transcription, not a hand-worked case: with a fixed pseudo-random sequence,
/// the Integer DWT of equations 5 and 6 equals its lifting form and is exactly inverted by
/// equations 10 and 11 and by the lifting form (3.4.2 states that a strict inverse exists), for
/// all N from 3 to 40 and for a 32 x 24 image through three levels (3.8).
inline std::string dwt_int_round_trip() {
    std::uint64_t state = 12345;
    const auto next = [&state](int range) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<Int>((state >> 33) % static_cast<std::uint64_t>(range)) - range / 2;
    };
    bool ok = true;
    for (Int n = 3; n <= 40; ++n) {
        for (int rep = 0; rep < 20; ++rep) {
            std::vector<Int> x(reference::to_size(2 * n));
            for (Int &v : x) {
                v = next(1 << 20);
            }
            const std::vector<Int> t = reference::int_forward_1d_literal(x);
            ok = ok && t == reference::int_forward_1d_lifting(x) &&
                 reference::int_inverse_1d_literal(t) == x &&
                 reference::int_inverse_1d_lifting(t) == x;
        }
    }
    reference::Grid<Int> image(32, 24);
    for (Int &v : image.v) {
        v = next(1 << 12);
    }
    reference::Grid<Int> transformed = image;
    reference::forward_3_levels(transformed, reference::int_forward_1d_literal);
    reference::inverse_3_levels(transformed, reference::int_inverse_1d_literal);
    ok = ok && transformed.v == image.v;
    return ok ? "perfect reconstruction" : "RECONSTRUCTION FAILS";
}
// clang-format off
inline constexpr const char *kDwtIntRoundTrip =
    "perfect reconstruction";
// clang-format on

/// A property of the transcription: the Float DWT of equations 3 and 4 followed by the synthesis
/// of equations 8 and 9 gives back the signal to within 1e-8 (the filters of tables 3-2 and 3-3
/// have twelve decimals), in one dimension for N from 3 to 12 and for a 24 x 32 image through three
/// levels.
inline std::string dwt_float_round_trip() {
    std::uint64_t state = 777;
    const auto next = [&state](int range) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<reference::Real>(
            static_cast<Int>((state >> 33) % static_cast<std::uint64_t>(range)) - range / 2);
    };
    reference::Real worst = 0.0L;
    for (Int n = 3; n <= 12; ++n) {
        std::vector<reference::Real> x(reference::to_size(2 * n));
        for (reference::Real &v : x) {
            v = next(512);
        }
        const std::vector<reference::Real> y =
            reference::float_inverse_1d(reference::float_forward_1d(x));
        for (Size i = 0; i < x.size(); ++i) {
            worst = std::max(worst, std::abs(x[i] - y[i]));
        }
    }
    reference::Grid<reference::Real> image(24, 32);
    for (reference::Real &v : image.v) {
        v = next(256);
    }
    reference::Grid<reference::Real> t = image;
    reference::forward_3_levels(t, reference::float_forward_1d);
    reference::inverse_3_levels(t, reference::float_inverse_1d);
    for (Size i = 0; i < t.v.size(); ++i) {
        worst = std::max(worst, std::abs(t.v[i] - image.v[i]));
    }
    return worst < 1e-8L ? "reconstruction within 1e-8" : "RECONSTRUCTION FAILS";
}
// clang-format off
inline constexpr const char *kDwtFloatRoundTrip =
    "reconstruction within 1e-8";
// clang-format on

// ---- The numbers of 4.2 to 4.4 ----------------------------------------------------------------

/// Equation 12: c < 0: 1 + ceil(log2 |c|); c >= 0: 1 + ceil(log2 (1 + c)): -5 -> 1 + 3 = 4,
/// -4 -> 1 + 2 = 3, -1 -> 1 + 0 = 1, 0 -> 1 + 0 = 1, 1 -> 1 + 1 = 2, 3 -> 1 + 2 = 3, 4 -> 1 + 3
/// = 4. Equation 13: ceil(log2 (1 + max |x|)): 0 -> 0, 1 -> 1, 2 -> ceil(log2 3) = 2, 3 -> 2, 4 ->
/// ceil(log2 5) = 3, 7 -> 3, 8 -> ceil(log2 9) = 4. Table 4-8 with e = BitDepthDC - (1 + floor
/// (BitDepthAC/2)): (1,0) and (3,5): BitDepthDC <= 3: 0; (4,0): e = 3: 1 + 0 = 1; (4,2): e = 2:
/// 1 + 1 = 2; (4,4): e = 1 <= 1: 4 - 3 = 1; (5,8): e = 0: 5 - 3 = 2; (11,0): e = 10: otherwise
/// 1 + 0 = 1; (12,0): e = 11 > 10: 12 - 10 = 2; (12,4): e = 9: 1 + 2 = 3; (12,10): e = 6: 1 + 5 =
/// 6; (14,0): e = 13: 14 - 10 = 4; (14,10): e = 8: 6.
inline std::string numbers_of_the_depths() {
    std::string out = "bits needed";
    for (const Int c : {-5, -4, -1, 0, 1, 3, 4}) {
        out += " " + std::to_string(c) + ":" + std::to_string(reference::dc_bits_needed(c));
    }
    out += "\nblock depth";
    for (const Int m : {0, 1, 2, 3, 4, 7, 8}) {
        out += " " + std::to_string(m) + ":" + std::to_string(reference::ceil_log2(1 + m));
    }
    out += "\nq prime";
    static const std::array<std::array<int, 2>, 12> pairs = {{{1, 0},
                                                              {3, 5},
                                                              {4, 0},
                                                              {4, 2},
                                                              {4, 4},
                                                              {5, 8},
                                                              {11, 0},
                                                              {12, 0},
                                                              {12, 4},
                                                              {12, 10},
                                                              {14, 0},
                                                              {14, 10}}};
    for (const std::array<int, 2> &p : pairs) {
        out += " (" + std::to_string(p[0]) + "," + std::to_string(p[1]) +
               "):" + std::to_string(reference::dc_quantization_q_prime(p[0], p[1]));
    }
    return out;
}
// clang-format off
inline constexpr const char *kNumbersOfTheDepths =
    "bits needed -5:4 -4:3 -1:1 0:1 1:2 3:3 4:4\nblock depth 0:0 1:1 2:2 3:2 4:3 7:3 8:4\nq prime "
    "(1,0):0 (3,5):0 (4,0):1 (4,2):2 (4,4):1 (5,8):2 (11,0):1 (12,0):2 (12,4):3 (12,10):6 "
    "(14,0):4 (14,10):6";
// clang-format on

/// @param[in] in what to code.
/// @return the optimum and the heuristic selection of the code option, as text.
inline std::string both_selections(reference::GaggleInput in) {
    const reference::ReadingSwitches switches;
    in.optimum = true;
    std::string out = "optimum " + reference::encode_gaggles(in, switches);
    in.optimum = false;
    out += "\nheuristic " + reference::encode_gaggles(in, switches);
    return out;
}

/// Quantized DC values 1 3 -2 -2, N = 3 (xmin -4, xmax 3). m = 1: theta = min(1 + 4, 3 - 1) = 2,
/// delta' = 2: 2 delta' = 4. m = 2: theta = min(3 + 4, 3 - 3) = 0, delta' = -5: neither of the
/// first two rules, theta + 5 = 5. m = 3: theta = min(-2 + 4, 3 + 2) = 2, delta' = 0: 0. J = 3,
/// Delta = 9. Option k = 0 costs 5 + 6 + 1 = 12, k = 1 costs (2+2) + (2+2) + (0+2) = 10, uncoded
/// 3 * 3 = 9: uncoded. Table 4-9, N = 3: uncoded 11. Reference 1 in 3 bits 001, then 100 101 000.
/// Heuristic: 64 * 9 = 576 >= 23 * 3 * 8 = 552: uncoded.
inline std::string gaggle_uncoded() {
    reference::GaggleInput in;
    in.values = {1, 3, -2, -2};
    in.n = 3;
    in.xmin = -4;
    in.xmax = 3;
    return both_selections(in);
}
// clang-format off
inline constexpr const char *kGaggleUncoded =
    "optimum 11" "001" "100" "101" "000\nheuristic 11" "001" "100" "101" "000";
// clang-format on

/// Values 2 2 3 2 2 2, N = 4 (xmin -8, xmax 7): deltas 0, 2 (diff 1, theta 5), 1 (diff -1, theta
/// min(11, 4) = 4: 2 * 1 - 1), 0, 0. J = 5, Delta = 3. Costs of the optimum: k = 0: 1+3+2+1+1 = 8,
/// k = 1: 2+3+2+2+2 = 11, k = 2: 15, uncoded 20: k = 0, ID 00 (table 4-9, N <= 4). Reference 2 =
/// 0010. First parts 1, 001, 01, 1, 1; no second parts. Heuristic: 64 * 3 < 23 * 5 * 16, 207 * 5 >
/// 128 * 3: k = 0.
inline std::string gaggle_k_zero() {
    reference::GaggleInput in;
    in.values = {2, 2, 3, 2, 2, 2};
    in.n = 4;
    in.xmin = -8;
    in.xmax = 7;
    return both_selections(in);
}
// clang-format off
inline constexpr const char *kGaggleKZero =
    "optimum 00" "0010" "1" "001" "01" "1" "1\nheuristic 00" "0010" "1" "001" "01" "1" "1";
// clang-format on

/// Values 0 2 4 3, N = 4: deltas 4 (theta 7), 4 (theta min(10, 5) = 5), 1 (diff -1, theta 3).
/// Costs: uncoded 12, k = 0: 5+5+2 = 12 (a tie: uncoded wins over k), k = 1: 4+4+2 = 10, k = 2:
/// 4+4+3 = 11: k = 1, ID 01, reference 0000, first parts 001 001 1, second parts (1 bit each) 0 0
/// 1. Heuristic: Delta = 9, J = 3: 576 < 1104; 621 <= 1152; 3 * 2^9 = 1536 > 1299 = 128 * 9 +
/// 49 * 3; largest k <= 2 with 3 * 2^(k+7) <= 1299: k = 2: 1536 no; k = 1: 768 yes.
inline std::string gaggle_k_one() {
    reference::GaggleInput in;
    in.values = {0, 2, 4, 3};
    in.n = 4;
    in.xmin = -8;
    in.xmax = 7;
    return both_selections(in);
}
// clang-format off
inline constexpr const char *kGaggleKOne =
    "optimum 01" "0000" "001" "001" "1" "0" "0" "1\nheuristic 01" "0000" "001" "001" "1" "0"
    "0" "1";
// clang-format on

/// 17 values 0, N = 2 (xmin -2, xmax 1): all deltas 0. Gaggle 0 has the reference and 15 deltas:
/// k = 0 costs 15, uncoded 30: ID 0 (table 4-9, N = 2), reference 00, fifteen 1. Gaggle 1 has one
/// delta: k = 0 costs 1, uncoded 2: ID 0, then 1. Heuristic: 207 * 15 > 0 and 207 * 1 > 0: k = 0.
inline std::string gaggle_two_gaggles() {
    reference::GaggleInput in;
    in.values = std::vector<Int>(17, 0);
    in.n = 2;
    in.xmin = -2;
    in.xmax = 1;
    return both_selections(in);
}
// clang-format off
inline constexpr const char *kGaggleTwoGaggles =
    "optimum 0" "00" "111111111111111" "0" "1\nheuristic 0" "00" "111111111111111" "0" "1";
// clang-format on

/// 4.4 c: BitDepthAC_Block 3 1 0 3, BitDepthAC = 3, N = ceil(log2 4) = 2, xmin 0, xmax 3, unsigned
/// reference. Deltas: m = 1: diff -2, theta = min(3, 0) = 0: 0 + 2 = 2; m = 2: diff -1, theta =
/// min(1, 2) = 1: 2 * 1 - 1 = 1; m = 3: diff 3, theta = 0: 0 + 3 = 3. Uncoded costs 6, k = 0 costs
/// 3
/// + 2 + 4 = 9: uncoded, ID 1; reference 11; 10 01 11. Heuristic: 64 * 6 = 384 >= 23 * 3 * 4 = 276.
inline std::string ac_depth_coding() {
    reference::GaggleInput in;
    in.values = {3, 1, 0, 3};
    in.n = 2;
    in.xmin = 0;
    in.xmax = 3;
    in.signed_reference = false;
    return both_selections(in);
}
// clang-format off
inline constexpr const char *kAcDepthCoding =
    "optimum 1" "11" "10" "01" "11\nheuristic 1" "11" "10" "01" "11";
// clang-format on

// ---- Whole segments (4.1 to 4.5) --------------------------------------------------------------

/// One block, DC 5, AC all zero; last segment, no optional part, Float DWT (BitShift 0).
/// BitDepthDC = 1 + ceil(log2 6) = 4, BitDepthAC = 0. Table 4-8: e = 4 - 1 = 3: q' = 1 + 0 = 1,
/// q = max(1, 0) = 1, N = 4 - 1 = 3, c' = floor(5/2) = 2. Gaggle without differences:
/// ID (N = 3, uncoded) 11, reference 010. 4.3.3: q = 1 > max(0, 0): one bit, bit 0 of 5 =
/// 1. BitDepthAC = 0: no AC bit depths, no bit plane. Header: Part 1A 11 00000000 00100 00000 0
/// 000, Part 1B 00000000. 24 + 8 + 6 = 38 bits, filled to 40.
inline std::string segment_dc_only() {
    Block b;
    b.dc = 5;
    return bits_or_error(reference::encode_segment({b}, base_fields()));
}
// clang-format off
inline constexpr const char *kSegmentDcOnly =
    "11" "00000000" "00100" "00000" "0" "000" "00000000" "11" "010" "1" "00";
// clang-format on

/// DC 5 and one parent p0 = 1. BitDepthDC 4, BitDepthAC 1. q' = 1 + floor(1/2) = 1 (e = 3), q = 1,
/// N = 3: 11 010 as before; no 4.3.3 bits (q = 1 is not > max(1, 0) = 1). 4.4 b: BitDepthAC = 1:
/// the block's depth, 1. Plane 0: stage 0 (0 >= BitShift 0 and 0 < q): bit 0 of 5 = 1. Types at
/// b = 0: p0 = 1 type 1, p1 and p2 type 0: types[P] = 100 (symbol 2, table 4-13), signs 0. Option
/// of the 3-bit words: code option 0 and 1 and uncoded all cost 3 bits (001, 010, 010): uncoded,
/// ID 11, codeword 010 (the symbol 2). Stage 1: 11 010 0. Stage 2: tmax(B) = 0, tranB = 0: 0.
/// Stages 3 and 4: nothing. Header: BitDepthDC 00100, BitDepthAC 00001.
inline std::string segment_stage_zero() {
    Block b;
    b.dc = 5;
    b.parent[0] = 1;
    return bits_or_error(reference::encode_segment({b}, base_fields()));
}
// clang-format off
inline constexpr const char *kSegmentStageZero =
    "11" "00000000" "00100" "00001" "0" "000" "00000000" "11" "010" "1" "1" "11" "010" "0" "0"
    "00";
// clang-format on

/// One block with p0 = 2, p1 = -1, C1[2] = 1, DC 0; last segment. BitDepthDC 1 (q = 0, N = 1: the
/// bit 0), BitDepthAC = ceil(log2 3) = 2. 4.4 c: N = 2, one value: ID (uncoded) 1, reference 10.
/// Plane 1: types: p0 = 2 is type 1 (2 <= 2 < 4), p1 = -1 and the rest type 0. types[P] = bits 1 of
/// 2, 1, 0 = 100, signs 0; as in the previous case: 11 010 0. tmax(B) = 0: tranB = 0. Plane 0:
/// p0 type 2 (2 >= 2), p1 type 1, C1[2] type 1. Stage 1: types[P] = 10 (p1, p2), symbol 1, sign 1
/// (p1 < 0); the 2-bit options cost 2 (01) and 2 (01): uncoded, ID 1, code 01: 1 01 1. Stage 2:
/// tmax(B) = 1, tranB = 1; tranD over the three families (none was 1 before) = 010, symbol 0
/// (table 4-13, tranD column): option 0 costs 1, so ID 00 and code 1; types[C1] = 0010 (symbol 3,
/// table 4-14): option 0 '0001' 4, option 1 '011' 3, option 2 '111' 3, uncoded 4: option 1, ID 01,
/// code 011, sign 0. Stage 2: 1 001 01 011 0. Stage 3: tranG over the families with tmax(D) > 0
/// (family 1): tmax(G1) = 0: 0. Stage 4: p0, bit 0 of 2: 0. Total 32 + 1 + 3 + 7 + 16 = 59 bits,
/// filled to 64.
inline std::string segment_tiny_planes() {
    Block b;
    b.parent = {2, -1, 0};
    b.child[1][2] = 1;
    return bits_or_error(reference::encode_segment({b}, base_fields()));
}
// clang-format off
inline constexpr const char *kSegmentTinyPlanes =
    "11" "00000000" "00001" "00010" "0" "000" "00000000" "0" "1" "10" "11" "010" "0" "0" "1"
    "01" "1" "1" "001" "01" "011" "0" "0" "0" "00000";
// clang-format on

/// Two blocks, p0 = 1 in block 0 and p1 = -1 in block 1, DC 0. BitDepthDC 1, BitDepthAC 1; N = 1:
/// the DC bits 0 0; 4.4 b: depths 1 1. Plane 0, stage 1: block 0 types[P] = 100 (symbol 2), sign 0;
/// block 1 types[P] = 010 (symbol 0), sign 1. One gaggle: option 0 costs 3 + 1 = 4, option 1 3 + 2
/// = 5, uncoded 6: option 0, ID 00 before the first codeword. Block 0: 00 001 0, block 1: 1 1.
/// Stage 2: tranB = 0 twice. Total 32 + 14 = 46 bits, filled to 48.
inline std::string segment_two_blocks() {
    Block a;
    a.parent[0] = 1;
    Block b;
    b.parent[1] = -1;
    return bits_or_error(reference::encode_segment({a, b}, base_fields()));
}
// clang-format off
inline constexpr const char *kSegmentTwoBlocks =
    "11" "00000000" "00001" "00001" "0" "000" "00000000" "00" "11" "00" "001" "0" "1" "1" "0"
    "0" "00";
// clang-format on

/// 17 blocks of a segment in the middle of an image (no Part 1B): blocks 0 and 16 as in the
/// previous case (p0 = 1, p1 = -1), the others zero; segment count 1. DC: 17 bits of 0. AC depths:
/// BitDepthAC = 1: 1, fifteen 0, 1. Plane 0: only blocks 0 and 16 have a depth above b,
/// so the blocks of zero depth write nothing. Gaggle 0 (block 0): types[P] = 100,
/// symbol 2, all options cost 3: uncoded, ID 11, 010, sign 0. Gaggle 1 (block 16): 010, symbol 0:
/// option 0, ID 00, code 1, sign 1. Stage 2: tranB 0 for block 0 and for block 16.
inline std::string segment_two_gaggles() {
    std::vector<Block> blocks(17);
    blocks[0].parent[0] = 1;
    blocks[16].parent[1] = -1;
    HeaderFields f = base_fields();
    f.p1.start_image = false;
    f.p1.end_image = false;
    f.p1.segment_count = 1;
    return bits_or_error(reference::encode_segment(blocks, f));
}
// clang-format off
inline constexpr const char *kSegmentTwoGaggles =
    "00" "00000001" "00001" "00001" "0" "000" "00000000000000000" "1" "000000000000000" "1"
    "11" "010" "0" "00" "1" "1" "0" "0" "00";
// clang-format on

/// One block, the only non-zero coefficient a grandchild: H02[1] = 5 (family 0, group 2, member
/// 1). BitDepthAC = ceil(log2 6) = 3, BitDepthDC 1 (bit 0). 4.4 c: N = 2: 1 11. Plane 2: x has
/// type 1 (4 <= 5 < 8). Stage 1: types[P] = 000 (symbol 1, table 4-13). Stage 2: tmax(B) = 1:
/// tranB = 1; tranD = 100 (symbol 1, tranD column); family 0 is known: types[C0] = 0000 (symbol 10,
/// table 4-14), no signs. Stage 3: tranG = 1 (tmax(G0) = 1); tranH0 = 0010 (symbol 3, groups
/// column); types[H02] = 0100 (symbol 2), sign 0. Options: the 3-bit words (symbols 1 and 1):
/// option 0 2 + 2, option 1 2 + 2, uncoded 6: option 0, ID 00 (tie: the smaller). The 4-bit words
/// (symbols 10, 3, 2): option 0 8 + 4 + 3 = 15, option 1 6 + 3 + 3 = 12, option 2 5 + 3 + 3 = 11,
/// uncoded 12: option 2, ID 10, whose first codeword is in stage 2. Stage 1: 00 01. Stage 2: 1, 01,
/// 10 00110. Stage 3: 1, 111, 110, 0. Plane 1: x is type 2 (5 >= 4). Stage 1: 000 (symbol 1). Stage
/// 2: tranB null (it was 1 at plane 2); tranD over families 1 and 2 only (family 0 had tmax(D) = 1
/// at plane 2): 00 (symbol 0); family 0: types[C0] = 0000. Stage 3: tranG null (tmax(G0) = 2 is not
/// 0 or 1); tmax(G0) = 2: tranH0 over the groups with type 0 or 1: 000 (group 2 has type 2);
/// types[H02]: the members that are not type 2: 000. Stage 4: bit 1 of 5 = 0. Options: 2-bit word
/// symbol 0: option 0 (cost 1 < 2), ID 0; 3-bit words (symbols 1, 1, 1): option 0 (2 each, tie with
/// 1), ID 00; the 4-bit word 0000 (symbol 10): option 0 8, option 1 6, option 2 5, uncoded 4:
/// uncoded, ID 11, code 1010. Stage 1: 00 01. Stage 2: 0 1, 11 1010. Stage 3: 01, 01. Stage 4: 0.
/// Plane 0 is the same with bit 0 of 5 = 1 in stage 4. Total 32 + 1 + 3 + 22 + 17 + 17 = 92
/// bits, filled to 96.
inline std::string segment_stage_three() {
    Block b;
    b.grand[0][2][1] = 5;
    return bits_or_error(reference::encode_segment({b}, base_fields()));
}
// clang-format off
inline constexpr const char *kSegmentStageThree =
    "11" "00000000" "00001" "00011" "0" "000" "00000000" "0" "1" "11" "00" "01" "1" "01" "10"
    "00110" "1" "111" "110" "0" "00" "01" "01" "111010" "01" "01" "0" "00" "01" "01" "111010"
    "01" "01" "1" "0000";
// clang-format on

/// BitShift: the Integer DWT with the weights of table 3-4 (exponents HL3 3, LH3 3, HH3 2, HL2
/// 2, ...), one block with p0 = 8 (a multiple of 2^3, in HL3), DC 0. BitDepthAC = ceil(log2 9) = 4,
/// BitDepthDC 1. q' = 0, BitShift(LL3) = 3, so q = 3 and N = max(1 - 3, 1) = 1: bit 0. 4.4 c: N =
/// ceil(log2 5) = 3, one value: ID 11 (N = 3), reference 100. 4.3.3 needs q > max(4, 3): no.
/// Plane 3: p0 type 1, p1 (shift 3) and p2 type 0: types[P] = 100 (symbol 2): 11 010 0; tranB = 0.
/// Plane 2: p0 and p1 are type -1 (2 < 3), p2 (shift 2) type 0: types[P] = 0 (one bit, not
/// coded); tranB = 0. Plane 1: P all -1 (p2: 1 < 2): no word; tranB = 0 (the children of shift 2
/// are -1, the others type 0). Plane 0: no word; tranB = 0 (HH1 has shift 0). Stage 4 nothing:
/// p0 is -1 below plane 3. Total 32 + 17 = 49 bits, filled to 56.
inline std::string segment_bit_shift() {
    Block b;
    b.parent[0] = 8;
    HeaderFields f = base_fields();
    f.p4.integer_dwt = true;
    return bits_or_error(reference::encode_segment({b}, f));
}
// clang-format off
inline constexpr const char *kSegmentBitShift =
    "11" "00000000" "00001" "00100" "0" "000" "00000000" "0" "11" "100" "11" "010" "0" "0" "0"
    "0" "0" "0" "0000000";
// clang-format on

/// The block of segment_tiny_planes with Part 2 (Part2Flag set, 5 more bytes): SegByteLimit 20 =
/// 22 zeros then 10100, DCStop 0, BitPlaneStop 1, StageStop 00 (stage 1), UseFill 0. The coding
/// stops after stage 1 of plane 1: the body 0 110 then 11 010 0 (10 bits). Header 32 + 40 bits, in
/// all 82 bits, filled with zeros to the byte: 88 (20 bytes is not reached).
inline HeaderFields tiny_with_part_2(Int limit, int plane_stop, int stage_stop, bool fill,
                                     bool dc_stop) {
    HeaderFields f = base_fields();
    f.has_part2 = true;
    f.p2.seg_byte_limit = limit;
    f.p2.bit_plane_stop = plane_stop;
    f.p2.stage_stop = stage_stop;
    f.p2.use_fill = fill;
    f.p2.dc_stop = dc_stop;
    return f;
}
inline Block tiny_block() {
    Block b;
    b.parent = {2, -1, 0};
    b.child[1][2] = 1;
    return b;
}
inline std::string segment_plane_stop() {
    return bits_or_error(
        reference::encode_segment({tiny_block()}, tiny_with_part_2(20, 1, 0, false, false)));
}
// clang-format off
inline constexpr const char *kSegmentPlaneStop =
    "11" "00000000" "00001" "00010" "0" "100" "00000000" "0000000000000000000000" "10100" "0"
    "00001" "00" "0" "0000" "0" "110" "110100" "000000";
// clang-format on

/// SegByteLimit 10 = 23 zeros then 1010, no stop (BitPlaneStop 0, StageStop 11). The header has 9
/// bytes, so one byte of data fits: the first 8 bits of the body 0 110 1101000 ...: 01101101. The
/// coded segment is cut at 10 bytes = 80 bits.
inline std::string segment_byte_limit() {
    return bits_or_error(
        reference::encode_segment({tiny_block()}, tiny_with_part_2(10, 0, 3, false, false)));
}
// clang-format off
inline constexpr const char *kSegmentByteLimit =
    "11" "00000000" "00001" "00010" "0" "100" "00000000" "00000000000000000000000" "1010" "0"
    "00000" "11" "0" "0000" "01101101";
// clang-format on

/// As the plane stop case, with SegByteLimit 12 = 23 zeros then 1100 and UseFill 1: the 82 bits
/// are filled with zeros up to 12 bytes = 96 bits (14 zeros).
inline std::string segment_fill() {
    return bits_or_error(
        reference::encode_segment({tiny_block()}, tiny_with_part_2(12, 1, 0, true, false)));
}
// clang-format off
inline constexpr const char *kSegmentFill =
    "11" "00000000" "00001" "00010" "0" "100" "00000000" "00000000000000000000000" "1100" "0"
    "00001" "00" "1" "0000" "0" "110" "110100" "00000000000000";
// clang-format on

/// DCStop 1 (BitPlaneStop and StageStop ignored), SegByteLimit 20: the body stops after the DC
/// information (4.3.2, 4.3.3): the single bit 0; 72 + 1 bits, filled to the byte: 80.
inline std::string segment_dc_stop() {
    return bits_or_error(
        reference::encode_segment({tiny_block()}, tiny_with_part_2(20, 0, 3, false, true)));
}
// clang-format off
inline constexpr const char *kSegmentDcStop =
    "11" "00000000" "00001" "00010" "0" "100" "00000000" "0000000000000000000000" "10100" "1"
    "00000" "11" "0" "0000" "0" "0000000";
// clang-format on

/// DCStop 1 with Part 2 and Part 4 (Float, unsigned, 8 bits, width 32, 4-byte words, no custom
/// weights): Part 1A flags 101, header 4 + 5 + 8 = 17 bytes = 136 bits, body 0: 137 bits, filled
/// to the 4-byte word boundary: 160 bits (20 bytes, the limit).
inline std::string segment_word_fill() {
    HeaderFields f = tiny_with_part_2(20, 0, 3, false, true);
    f.has_part4 = true;
    f.p4.integer_dwt = false;
    f.p4.pixel_bit_depth = 8;
    f.p4.image_width = 32;
    f.p4.code_word_bytes = 4;
    return bits_or_error(reference::encode_segment({tiny_block()}, f));
}
// clang-format off
inline constexpr const char *kSegmentWordFill =
    "11" "00000000" "00001" "00010" "0" "101" "00000000" "0000000000000000000000" "10100" "1"
    "00000" "11" "0" "0000" "0" "0" "0" "0" "1000" "00000000000000100000" "0" "110" "0"
    "00000000000000000000" "00000000000" "0" "00000000000000000000000";
// clang-format on

/// BitPlaneStop 5 above BitDepthAC - 1 = 1 (the NOTE of 4.2.3.2.3): the segment ends
/// after the DC information, as with DCStop. Part 2: limit 20, DCStop 0, BitPlaneStop 5 = 00101,
/// StageStop 00. 72 + 1 bits, filled to 80.
inline std::string segment_plane_stop_beyond() {
    return bits_or_error(
        reference::encode_segment({tiny_block()}, tiny_with_part_2(20, 5, 0, false, false)));
}
// clang-format off
inline constexpr const char *kSegmentPlaneStopBeyond =
    "11" "00000000" "00001" "00010" "0" "100" "00000000" "0000000000000000000000" "10100" "0"
    "00101" "00" "0" "0000" "0" "0000000";
// clang-format on

// ---- More cases: blocks, weights, padding, rounding, and other interpretations ------------------

/// 4.1, tables 4-1 and 4-2, figure 3-2: on a 24 x 24 grid with value 100 r + c at row r and column
/// c (LL3 is 3 x 3), the block of DC (r, c) = (1, 2) is block 5 of 9. Its DC is 102. Parents (LL3
/// is 3 x 3, HL3 starts at column 3, LH3 at row 3): p0 = HL3 (1, 2) = grid (1, 5) = 105; p1 = LH3 =
/// grid (4, 2) = 402; p2 = HH3 = grid (4, 5) = 405. Children (HL2 starts at column 6, LH2 at row 6,
/// HH2 at both), C_i member m at (2r + dr, 2c + dc) = (2 + dr, 4 + dc): C0[0] = grid (2, 10) = 210;
/// C1[3] (offset 1, 1) = grid (6 + 3, 5) = 905; C2[1] (offset 0, 1) = grid (6 + 2, 6 + 5) = 811.
/// Grandchildren (HL1 starts at column 12, LH1 at row 12, HH1 at both), group j member m at (4r +
/// dr, 4c + dc) = (4 + dr, 8 + dc): H02[3] (offset 3, 1) = grid (7, 12 + 9) = 721; H23[0] (offset
/// 2, 2) = grid (12 + 6, 12 + 10) = 1822; H11[2] (offset 1, 2) = grid (12 + 5, 10) = 1710. Weights
/// of table 3-4 on a grid of ones: the sum is 9 * 8 + 9 * (8 + 8 + 4) + 36 * (4 + 4 + 2) + 144 * (2
/// + 2 + 1) = 72 + 180 + 360 + 720 = 1332; the weight at (0,0) LL3 is 8, (0,3) HL3 8, (3,3) HH3 4,
/// (0,6) HL2 4, (6,6) HH2 2, (0,12) HL1 2, (12,0) LH1 2, (12,12) HH1 1.
inline std::string blocks_and_weights() {
    reference::Grid<Int> g(24, 24);
    for (Size r = 0; r < 24; ++r) {
        for (Size c = 0; c < 24; ++c) {
            g.at(r, c) = static_cast<Int>(100 * r + c);
        }
    }
    const std::vector<Block> blocks = reference::extract_blocks(g);
    const Block &b = blocks[5];
    std::string out =
        "blocks " + std::to_string(blocks.size()) + "; block 5: dc " + std::to_string(b.dc) +
        " p " + std::to_string(b.parent[0]) + " " + std::to_string(b.parent[1]) + " " +
        std::to_string(b.parent[2]) + " c0[0] " + std::to_string(b.child[0][0]) + " c1[3] " +
        std::to_string(b.child[1][3]) + " c2[1] " + std::to_string(b.child[2][1]) + " h02[3] " +
        std::to_string(b.grand[0][2][3]) + " h23[0] " + std::to_string(b.grand[2][3][0]) +
        " h11[2] " + std::to_string(b.grand[1][1][2]);
    reference::Grid<Int> ones(24, 24);
    for (Int &v : ones.v) {
        v = 1;
    }
    reference::apply_weights(ones, reference::kStandardWeightExponent);
    Int sum = 0;
    for (const Int v : ones.v) {
        sum += v;
    }
    out += "\nweights: sum " + std::to_string(sum);
    for (const std::array<Size, 2> p :
         {std::array<Size, 2>{0, 0}, {0, 3}, {3, 3}, {0, 6}, {6, 6}, {0, 12}, {12, 0}, {12, 12}}) {
        out += " (" + std::to_string(p[0]) + "," + std::to_string(p[1]) +
               "):" + std::to_string(ones.at(p[0], p[1]));
    }
    return out;
}
// clang-format off
inline constexpr const char *kBlocksAndWeights =
    "blocks 9; block 5: dc 102 p 105 402 405 c0[0] 210 c1[3] 905 c2[1] 811 h02[3] 721 h23[0] 1822 "
    "h11[2] 1710\n"
    "weights: sum 1332 (0,0):8 (0,3):8 (3,3):4 (0,6):4 (6,6):2 (0,12):2 (12,0):2 (12,12):1";
// clang-format on

/// 3.2.5: a 17 x 18 image with value 100 r + c is padded to 24 x 24 by copying the right-most
/// column and then the last row: (3, 19) is a copy of (3, 17) = 317, (17, 5) is a copy of (16, 5) =
/// 1605, (23, 23) is a copy of (16, 17) = 1617.
/// 3.1 rounding of 2.5, -2.5, 3.5, -3.5, 2.4, -2.6: away from zero 3 -3 4 -4 2 -3; to even 2 -2 4
/// -4 2 -3; floor(v + 1/2) 3 -2 4 -3 2 -3.
inline std::string padding_and_rounding() {
    reference::Grid<Int> image(17, 18);
    for (Size r = 0; r < 17; ++r) {
        for (Size c = 0; c < 18; ++c) {
            image.at(r, c) = static_cast<Int>(100 * r + c);
        }
    }
    const reference::Grid<Int> padded = reference::pad_image(image);
    std::string out = "padded " + std::to_string(padded.rows) + " x " +
                      std::to_string(padded.cols) + " (3,19):" + std::to_string(padded.at(3, 19)) +
                      " (17,5):" + std::to_string(padded.at(17, 5)) +
                      " (23,23):" + std::to_string(padded.at(23, 23));
    const std::array<reference::Real, 6> values = {2.5L, -2.5L, 3.5L, -3.5L, 2.4L, -2.6L};
    for (const reference::TieRule rule :
         {reference::TieRule::AwayFromZero, reference::TieRule::ToEven,
          reference::TieRule::TowardPositive}) {
        out += rule == reference::TieRule::AwayFromZero
                   ? "\naway:"
                   : (rule == reference::TieRule::ToEven ? "\neven:" : "\nup:");
        for (const reference::Real v : values) {
            out += " " + std::to_string(reference::round_to_integer(v, rule));
        }
    }
    return out;
}
// clang-format off
inline constexpr const char *kPaddingAndRounding =
    "padded 24 x 24 (3,19):317 (17,5):1605 (23,23):1617\naway: 3 -3 4 -4 2 -3\neven: 2 -2 4 -4 2 -3\n"
    "up: 3 -2 4 -3 2 -3";
// clang-format on

/// The block of segment_tiny_planes with the other interpretation of the "uncoded" option:
/// the raw word instead of the symbol in binary. Plane 1, stage 1: 11 then the word 100 (not its
/// symbol 2 = 010) then the sign 0. Plane 0, stage 1: 1 then the word 10 (not 01) then the sign 1.
/// The option 1 codewords of the other words are unchanged.
inline std::string segment_tiny_planes_raw_uncoded() {
    reference::ReadingSwitches switches;
    switches.uncoded_writes_symbol = false;
    return bits_or_error(reference::encode_segment({tiny_block()}, base_fields(), switches));
}
// clang-format off
inline constexpr const char *kSegmentTinyPlanesRawUncoded =
    "11" "00000000" "00001" "00010" "0" "000" "00000000" "0" "1" "10" "11" "100" "0" "0"
    "1" "10" "1" "1" "001" "01" "011" "0" "0" "0" "00000";
// clang-format on

/// BitPlaneStop 5 with the other interpretation of the NOTE: the segment ends after the AC bit
/// depths (figure 4-2): 72 header bits, DC 0, the AC bit depth 1 10, 76 bits, filled to 80.
inline std::string segment_plane_stop_beyond_after_depths() {
    reference::ReadingSwitches switches;
    switches.stop_before_ac_depths_when_no_plane = false;
    return bits_or_error(reference::encode_segment(
        {tiny_block()}, tiny_with_part_2(20, 5, 0, false, false), switches));
}
// clang-format off
inline constexpr const char *kSegmentPlaneStopBeyondAfterDepths =
    "11" "00000000" "00001" "00010" "0" "100" "00000000" "0000000000000000000000" "10100" "0"
    "00101" "00" "0" "0000" "0" "1" "10" "0000";
// clang-format on

/// Two blocks, the first with p0 = 1, the second all zero, with the other interpretation
/// (the zero block is coded at plane 0 although its AC bit depth is 0). BitDepthAC 1:
/// the DC bits 0 0, the depths 1 0. Plane 0, stage 1: block 0 types[P] = 100 (symbol 2), block 1
/// types[P] = 000 (symbol 1); the 3-bit options: option 0 3 + 2 = 5, option 1 3 + 2 = 5, uncoded 6:
/// option 0, ID 00. Block 0: 00 001 0 (the sign 0); block 1: 01. Stage 2: tranB 0, tranB 0.
inline std::string segment_zero_block_coded() {
    Block a;
    a.parent[0] = 1;
    reference::ReadingSwitches switches;
    switches.skip_exhausted_blocks = false;
    return bits_or_error(reference::encode_segment({a, Block{}}, base_fields(), switches));
}
// clang-format off
inline constexpr const char *kSegmentZeroBlockCoded =
    "11" "00000000" "00001" "00001" "0" "000" "00000000" "00" "10" "00" "001" "0" "01" "0" "0" "00";
// clang-format on

/// One block with a grandchild of value 1 in family 0 (H00[0]) and one in family 1 (H10[0]);
/// BitDepthAC 1, so only plane 0; BitDepthDC 1: DC bit 0, AC depth 1. Stage 1: types[P] = 000
/// (symbol 1). Stage 2: tranB = 1; tranD = 110 (symbol 2, tranD column); types[C0] and types[C1] =
/// 0000 (symbol 10). Stage 3: tranG = 11 (symbol 3); tranH0 = tranH1 = 1000 (symbol 0, groups
/// column); types[H00] = types[H10] = 1000 (symbol 0), each with the sign 0. Options: 2-bit: option
/// 0 costs 3, uncoded 2: uncoded, ID 1; 3-bit (symbols 1, 2): option 0 2 + 3, option 1 2 + 3,
/// uncoded 6: option 0, ID 00; 4-bit (symbols 10 twice, 0 four times): option 0 8 + 8 + 4 = 20,
/// option 1 6 + 6 + 8 = 20, option 2 5 + 5 + 12 = 22, uncoded 24: option 0, ID 00. Stage 1: 00 01.
/// Stage 2: 1, 001, 00 00001010, 00001010. Stage 3: tranG 1 11; then, in the order of the list
/// of 4.5.3.1.8 c (all tranHi, then all the types words): tranH0 1, tranH1 1, types[H00] 1 and sign
/// 0, types[H10] 1 and sign 0. Total 32 + 2 + 4 + 22 + 9 + ... = 69 bits, filled to 72.
inline Block two_families_block() {
    Block b;
    b.grand[0][0][0] = 1;
    b.grand[1][0][0] = 1;
    return b;
}
inline std::string segment_two_families() {
    return bits_or_error(reference::encode_segment({two_families_block()}, base_fields()));
}
// clang-format off
inline constexpr const char *kSegmentTwoFamilies =
    "11" "00000000" "00001" "00001" "0" "000" "00000000" "0" "1" "0001" "1" "001" "00" "00001010"
    "00001010" "1" "11" "1" "1" "10" "10" "000";
// clang-format on

/// The same block with the other interpretation of the order: stage 3 is tranG, then family by
/// family tranHi followed by the types words of that family: 1 11, tranH0 1, types[H00] 1 0,
/// tranH1 1, types[H10] 1 0.
inline std::string segment_two_families_interleaved() {
    reference::ReadingSwitches switches;
    switches.all_tran_h_first = false;
    return bits_or_error(
        reference::encode_segment({two_families_block()}, base_fields(), switches));
}
// clang-format off
inline constexpr const char *kSegmentTwoFamiliesInterleaved =
    "11" "00000000" "00001" "00001" "0" "000" "00000000" "0" "1" "0001" "1" "001" "00" "00001010"
    "00001010" "1" "11" "1" "10" "1" "10" "000";
// clang-format on

/// A property of the model, not a hand-worked case: random small images (fixed seed) through the
/// Integer or Float DWT, random custom weights, segment sizes, selection methods, word lengths,
/// stops, limits and fill are coded; the model must never meet an impossible word (table 4-11: 000
/// for tranD, 0000 for types[Hij] and tranHi) or a table index out of range (it would end the
/// program), and every segment must be a whole number of words.
inline std::string segment_random_consistency() {
    std::uint64_t state = 99;
    const auto next = [&state](Int range) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<Int>((state >> 33) % static_cast<std::uint64_t>(range));
    };
    bool ok = true;
    for (int iteration = 0; iteration < 80; ++iteration) {
        const Size rows = 8 * (3 + static_cast<Size>(next(3)));
        const Size cols = 8 * (3 + static_cast<Size>(next(4)));
        reference::Grid<Int> image(rows, cols);
        const Int amplitude = Int{1} << (1 + next(14));
        const bool smooth = next(2) == 0;
        for (Size r = 0; r < rows; ++r) {
            for (Size c = 0; c < cols; ++c) {
                image.at(r, c) =
                    smooth ? static_cast<Int>(r * 3 + c * 2) + next(4) : next(amplitude);
            }
        }
        HeaderFields f;
        f.p4.integer_dwt = next(3) != 0;
        f.p4.custom_weights = next(2) == 0;
        for (int &e : f.p4.weight_exponent) {
            e = static_cast<int>(next(4));
        }
        reference::Grid<Int> coefficients = image;
        if (f.p4.integer_dwt) {
            reference::forward_3_levels(coefficients, reference::int_forward_1d_lifting);
            reference::apply_weights(coefficients, reference::effective_exponents(f.p4));
        } else {
            reference::Grid<reference::Real> real(rows, cols);
            for (Size i = 0; i < real.v.size(); ++i) {
                real.v[i] = static_cast<reference::Real>(image.v[i]);
            }
            reference::forward_3_levels(real, reference::float_forward_1d);
            coefficients = reference::round_coefficients(real, reference::TieRule::AwayFromZero);
        }
        const std::vector<Block> blocks = reference::extract_blocks(coefficients);
        const Size size = 1 + static_cast<Size>(next(static_cast<Int>(blocks.size())));
        f.p3.opt_dc_select = next(2) == 0;
        f.p3.opt_ac_select = next(2) == 0;
        f.p4.code_word_bytes = 1 + static_cast<int>(next(8));
        f.has_part2 = next(2) == 0;
        f.has_part4 = next(2) == 0;
        if (f.has_part2) {
            f.p2.seg_byte_limit = f.p4.code_word_bytes * (4 + next(40));
            f.p2.dc_stop = next(5) == 0;
            f.p2.bit_plane_stop = static_cast<int>(next(12));
            f.p2.stage_stop = static_cast<int>(next(4));
            f.p2.use_fill = next(2) == 0;
        }
        for (Size start = 0; start < blocks.size(); start += size) {
            const Size end = std::min(blocks.size(), start + size);
            HeaderFields g = f;
            g.p1.start_image = start == 0;
            g.p1.end_image = end == blocks.size();
            if (end - start < 16 && !g.p1.end_image) {
                continue;
            }
            const std::vector<Block> segment(blocks.begin() + static_cast<std::ptrdiff_t>(start),
                                             blocks.begin() + static_cast<std::ptrdiff_t>(end));
            const auto coded = reference::encode_segment(segment, g);
            if (coded) {
                ok = ok && coded->size() % (8 * static_cast<Size>(g.p4.code_word_bytes)) == 0;
            } else {
                // The only refusal that the random parameters can meet: a limit below the header.
                ok = ok && coded.error() == "SegByteLimit leaves no room for data after the header";
            }
        }
    }
    return ok ? "no impossible word" : "INCONSISTENT";
}
// clang-format off
inline constexpr const char *kSegmentRandomConsistency = "no impossible word";
// clang-format on

// ---- The retyped tables ------------------------------------------------------------------------

/// @param[in] length 2, 3 or 4.
/// @param[in] option the code option.
/// @return whether the codewords of the option are prefix-free and satisfy Kraft's equality (a
///         complete code): sum of 2^-length = 1.
inline bool code_is_complete(int length, int option) {
    std::vector<Bits> words;
    for (int s = 0; s < (1 << length); ++s) {
        words.push_back(reference::codeword(length, option, s));
    }
    Int kraft_numerator = 0; // in units of 2^-12
    for (std::size_t i = 0; i < words.size(); ++i) {
        kraft_numerator += reference::pow2(12 - static_cast<int>(words[i].size()));
        for (std::size_t j = 0; j < words.size(); ++j) {
            if (i != j && words[j].compare(0, words[i].size(), words[i]) == 0) {
                return false; // words[i] is a prefix of words[j]
            }
        }
    }
    return kraft_numerator == reference::pow2(12);
}

/// @param[in] map a symbol table indexed by word.
/// @param[in] impossible the word that has no symbol (-1), or a large number if none.
/// @return whether it is a permutation of 0 to size - 1 (without the impossible word).
template <std::size_t N>
bool is_symbol_permutation(const std::array<int, N> &map, std::size_t impossible) {
    std::set<int> seen;
    for (std::size_t w = 0; w < N; ++w) {
        if (w == impossible) {
            if (map[w] != -1) {
                return false;
            }
        } else {
            seen.insert(map[w]);
        }
    }
    const std::size_t expected = impossible < N ? N - 1 : N;
    return seen.size() == expected && *seen.begin() == 0 &&
           *seen.rbegin() == static_cast<int>(expected) - 1;
}

/// Tables 4-12 to 4-17 as typed: every code option is prefix-free and complete (Kraft sum 1: table
/// 4-15 option 0: 1/2 + 1/4 + 1/8 + 1/8; table 4-16 option 0: 1/2 + 1/4 + 1/8 + 3/32 + 2/64; and so
/// on); the uncoded option of each table is the symbol in binary; the symbol maps are
/// permutations (table 4-13, second column, has no symbol 7 for the impossible word 000, so it
/// maps the other seven words to 0 to 6).
inline std::string tables_consistent() {
    bool ok = true;
    for (const int length : {2, 3, 4}) {
        for (int option = 0; option < reference::option_count(length); ++option) {
            ok = ok && code_is_complete(length, option);
        }
        for (int s = 0; s < (1 << length); ++s) {
            ok = ok && reference::codeword(length, reference::option_count(length) - 1, s) ==
                           reference::unsigned_bits(s, length);
        }
    }
    ok = ok && is_symbol_permutation(reference::kSymbol2, 99) &&
         is_symbol_permutation(reference::kSymbol3, 99) &&
         is_symbol_permutation(reference::kSymbol3TranD, 0) &&
         is_symbol_permutation(reference::kSymbol4Children, 99) &&
         is_symbol_permutation(reference::kSymbol4Groups, 0);
    return ok ? "tables consistent" : "TABLES INCONSISTENT";
}
// clang-format off
inline constexpr const char *kTablesConsistent =
    "tables consistent";
// clang-format on

// ---- The cases --------------------------------------------------------------------------------

struct Case {
    const char *name;
    std::string (*run)();
    const char *expected;
};

inline const std::array<Case, 36> &cases() {
    static const std::array<Case, 36> list = {{
        {"header_green_book_example_1", &header_green_book_example_1, kHeaderGreenBookExample1},
        {"header_part_1a_only", &header_part_1a_only, kHeaderPart1aOnly},
        {"header_part_4_extended", &header_part_4_extended, kHeaderPart4Extended},
        {"dwt_int_three", &dwt_int_three, kDwtIntThree},
        {"dwt_int_four", &dwt_int_four, kDwtIntFour},
        {"dwt_int_constant_image", &dwt_int_constant_image, kDwtIntConstantImage},
        {"dwt_float_constant", &dwt_float_constant, kDwtFloatConstant},
        {"dwt_int_round_trip", &dwt_int_round_trip, kDwtIntRoundTrip},
        {"dwt_float_round_trip", &dwt_float_round_trip, kDwtFloatRoundTrip},
        {"numbers_of_the_depths", &numbers_of_the_depths, kNumbersOfTheDepths},
        {"gaggle_uncoded", &gaggle_uncoded, kGaggleUncoded},
        {"gaggle_k_zero", &gaggle_k_zero, kGaggleKZero},
        {"gaggle_k_one", &gaggle_k_one, kGaggleKOne},
        {"gaggle_two_gaggles", &gaggle_two_gaggles, kGaggleTwoGaggles},
        {"ac_depth_coding", &ac_depth_coding, kAcDepthCoding},
        {"segment_dc_only", &segment_dc_only, kSegmentDcOnly},
        {"segment_stage_zero", &segment_stage_zero, kSegmentStageZero},
        {"segment_tiny_planes", &segment_tiny_planes, kSegmentTinyPlanes},
        {"segment_two_blocks", &segment_two_blocks, kSegmentTwoBlocks},
        {"segment_two_gaggles", &segment_two_gaggles, kSegmentTwoGaggles},
        {"segment_stage_three", &segment_stage_three, kSegmentStageThree},
        {"segment_bit_shift", &segment_bit_shift, kSegmentBitShift},
        {"segment_plane_stop", &segment_plane_stop, kSegmentPlaneStop},
        {"segment_byte_limit", &segment_byte_limit, kSegmentByteLimit},
        {"segment_fill", &segment_fill, kSegmentFill},
        {"segment_dc_stop", &segment_dc_stop, kSegmentDcStop},
        {"segment_word_fill", &segment_word_fill, kSegmentWordFill},
        {"tables_consistent", &tables_consistent, kTablesConsistent},
        {"blocks_and_weights", &blocks_and_weights, kBlocksAndWeights},
        {"padding_and_rounding", &padding_and_rounding, kPaddingAndRounding},
        {"segment_tiny_planes_raw_uncoded", &segment_tiny_planes_raw_uncoded,
         kSegmentTinyPlanesRawUncoded},
        {"segment_plane_stop_beyond_after_depths", &segment_plane_stop_beyond_after_depths,
         kSegmentPlaneStopBeyondAfterDepths},
        {"segment_zero_block_coded", &segment_zero_block_coded, kSegmentZeroBlockCoded},
        {"segment_two_families", &segment_two_families, kSegmentTwoFamilies},
        {"segment_two_families_interleaved", &segment_two_families_interleaved,
         kSegmentTwoFamiliesInterleaved},
        {"segment_random_consistency", &segment_random_consistency, kSegmentRandomConsistency},
    }};
    return list;
}

} // namespace selftest

/// @param[in] bytes the input of fuzz_reference_selftest.
/// @return the name of the selected case and its result; the program ends if the result differs
///         from the hand-worked one.
inline std::string reference_selftest_output(std::span<const std::uint8_t> bytes) {
    const auto &list = selftest::cases();
    const selftest::Case &c = list[inputfmt::reference_selftest::case_number(bytes) % list.size()];
    const std::string got = c.run();
    if (got != c.expected) {
        static_cast<void>(std::fprintf(
            stderr, "case %s differs from the hand-worked result\n got: %s\n want: %s\n", c.name,
            got.c_str(), c.expected));
        std::abort();
    }
    return std::string(c.name) + "\n" + got + "\n";
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_REFERENCE_SELFTEST_HPP
