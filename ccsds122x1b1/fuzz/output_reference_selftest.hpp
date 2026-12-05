// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// The output that fuzz_reference_selftest defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): the hand-worked cases of the reference model of
// CCSDS 122.1-B-1 (reference/). Every case has its derivation, worked out by hand from the text of
// the standard, in its comment, and the expected result as a literal; the model must give exactly
// that, else the program ends. Input format: format_reference_selftest.hpp.
//
// Notation of the derivations: [x] is the rounding of equation 7 (a tie goes toward zero), floor
// and ceil are equations 5 and 6, and "half-floor" is floor(x + 0.5) of equations 41 to 50. A
// calculator was used for products and square roots only; the equations were evaluated step by
// step as written in the comments.
#ifndef CCSDS122X1B1_FUZZ_OUTPUT_REFERENCE_SELFTEST_HPP
#define CCSDS122X1B1_FUZZ_OUTPUT_REFERENCE_SELFTEST_HPP

#include "format_reference_selftest.hpp"
#include "reference/codec.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace testing122x1 {
namespace selftest {

using reference::AffineOp;
using reference::Bits;
using reference::Cube;
using reference::FlipMode;
using reference::Int;
using reference::Params;
using reference::ReadingSwitches;
using reference::Seq;
using reference::SetupPolicy;
using reference::Size;
using reference::Transform;
using reference::Wide;

/// @param[in] v values.
/// @return them as decimal numbers separated by a space.
inline std::string join(const Seq &v) {
    std::string s;
    for (const Int x : v) {
        s += (s.empty() ? "" : " ") + std::to_string(x);
    }
    return s;
}

/// @param[in] piece a text.
/// @param[in] times a count.
/// @return the text written that many times in a row.
inline std::string repeat(const std::string &piece, int times) {
    std::string s;
    for (int i = 0; i < times; ++i) {
        s += piece;
    }
    return s;
}

/// @param[in] image an image.
/// @param[in] y a line.
/// @param[in] z a band.
/// @return the samples of that line of that band.
inline Seq line_of(const Cube &image, Size y, Size z) {
    Seq s;
    for (Size x = 0; x < image.nx; ++x) {
        s.push_back(image.at(x, y, z));
    }
    return s;
}

/// @param[in] image an image.
/// @param[in] z a band.
/// @return whether every line of the band is equal to its first line.
inline bool lines_all_equal(const Cube &image, Size z) {
    for (Size y = 1; y < image.ny; ++y) {
        if (line_of(image, y, z) != line_of(image, 0, z)) {
            return false;
        }
    }
    return true;
}

/// @param[in] result the result of an encoding that must succeed.
/// @return the value; the program ends otherwise (a case of the self-test is not a refusal).
inline reference::EncodeResult must(std::expected<reference::EncodeResult, std::string> result) {
    if (!result) {
        static_cast<void>(
            std::fprintf(stderr, "the encoder refused: %s\n", result.error().c_str()));
        std::abort();
    }
    return std::move(*result);
}

/// @param[in] a a bit stream.
/// @param[in] b another.
/// @return "same" or "different" (the text of the output of a case).
inline const char *same(const Cube &a, const Cube &b) { return a == b ? "same" : "different"; }

/// A case: its name, how the model produces its text, and the text derived by hand.
struct Case {
    const char *name;
    std::string (*run)();
    std::string (*want)();
};

// ---- Section 3: upshift and downshift -----------------------------------------------------------

/// Equations 11, 12, 13, 14, with U = 2 and D = 2 or 1.
/// Upshift, U = 2: multiply by 4: 0, 5, -3, 255 give 0, 20, -12, 1020.
/// Downshift, D = 2: x / 4 rounded with [.]: 10 gives 2.5, a tie, toward zero: 2; -10 gives -2.5:
/// -2; 11 gives 2.75: 3; -11 gives -2.75: -3; 0 gives 0; 2 gives 0.5, a tie: 0; -2 gives -0.5: 0;
/// 3 gives 0.75: 1; -3 gives -0.75: -1; 1 gives 0.25: 0; -1 gives -0.25: 0.
/// Downshift, D = 1: x / 2: 1 gives 0.5: 0; -1: -0.5: 0; 2: 1; 3: 1.5, a tie: 1; -3: -1.5: -1.
/// Inverse of the upshift (equation 12), [x / 4] with the same brackets as equation 13: 0 gives 0;
/// 20: 5; -11: -2.75, floor(-2.25) = -3; 1019: 254.75, ceil(254.25) = 255; -12: -3; -3: -0.75,
/// floor(-0.25) = -1; 2: 0.5, a tie, ceil(0) = 0; -2: -0.5, a tie, floor(0) = 0; 6: 1.5, a tie,
/// ceil(1) = 1; -6: -1.5, a tie, floor(-1) = -1.
/// Approximate inverse of the downshift (equation 14), 2^D x: 2, -2, 3 with D = 2: 8, -8, 12.
inline std::string shift_run() {
    const auto cube = [](const Seq &v) {
        Cube c(v.size(), 1, 1);
        c.v = v;
        return c;
    };
    std::string s;
    s += "up U=2: " + join(reference::upshift(cube({0, 5, -3, 255}), 2).v) + "\n";
    s += "down D=2: " +
         join(reference::downshift(cube({10, -10, 11, -11, 0, 2, -2, 3, -3, 1, -1}), 2).v) + "\n";
    s += "down D=1: " + join(reference::downshift(cube({1, -1, 2, 3, -3}), 1).v) + "\n";
    s += "undo up U=2: " +
         join(reference::undo_upshift(cube({0, 20, -11, 1019, -12, -3, 2, -2, 6, -6}), 2).v) + "\n";
    s += "undo down D=2: " + join(reference::undo_downshift(cube({2, -2, 3}), 2).v);
    return s;
}
inline std::string shift_want() {
    return "up U=2: 0 20 -12 1020\n"
           "down D=2: 2 -2 3 -3 0 0 0 1 -1 0 0\n"
           "down D=1: 0 0 1 1 -1\n"
           "undo up U=2: 0 5 -3 255 -3 -1 0 0 1 -1\n"
           "undo down D=2: 8 -8 12";
}

// ---- Section 4.3: identity transform and the headers of 5.4
// ---------------------------------------

/// The identity transform with U = 3 and D = 1, NZ = 2, 8-bit unsigned samples, one collection.
/// Band 0 is x on every line, band 1 is 255 - x. I-up = 8 I (equation 11); T = I-up (equation 16);
/// T-down = [T / 2] = 4 I (equation 13, no tie occurs because T is even). So the line 0 of band 0
/// is 0, 4, ..., 64 and the line 16 of band 1 is 4 (255 - x) = 1020, 1016, ..., 956.
/// Header (R = 3, S' = 16, NX = NY = 17: ceil(17/8) = 3, 9 blocks, 1 segment per band, 1
/// collection; R' = (1 - 1) mod 3 + 1 = 1), W = 1, user data 0: Mandatory Metadata = 00000000, 16
/// bits of R' = 1, First 1, Last 1, Setup flag 1, 00000. Setup Metadata (table 5-2) = NTZ 2, U 3 =
/// 0011, D 1 = 0001, sample type 0, 000, bit depth 8 = 1000, W 1 = 001, 000, transform 00. No side
/// information; 72 bits is a multiple of 8, so no padding.
inline std::string identity_run() {
    Params p;
    p.nz = 2;
    p.upshift = 3;
    p.downshift = 1;
    p.transform = Transform::Identity;
    Cube image(17, 17, 2);
    for (Size z = 0; z < 2; ++z) {
        for (Size y = 0; y < 17; ++y) {
            for (Size x = 0; x < 17; ++x) {
                image.at(x, y, z) = z == 0 ? static_cast<Int>(x) : 255 - static_cast<Int>(x);
            }
        }
    }
    const reference::EncodeResult &r = must(reference::encode_cube(p, image));
    return "band 0 line 0: " + join(line_of(r.downshifted, 0, 0)) +
           "\nband 1 line 16: " + join(line_of(r.downshifted, 16, 1)) +
           "\nheaders: " + std::to_string(r.headers.size()) + "\n" + r.headers[0];
}
inline std::string identity_want() {
    return "band 0 line 0: 0 4 8 12 16 20 24 28 32 36 40 44 48 52 56 60 64\n"
           "band 1 line 16: 1020 1016 1012 1008 1004 1000 996 992 988 984 980 976 972 968 964 960 "
           "956\n"
           "headers: 1\n" +
           std::string("00000000"
                       "0000000000000001"
                       "1"
                       "1"
                       "1"
                       "00000") +
           "0000000000000010"
           "0011"
           "0001"
           "0"
           "000"
           "1000"
           "001"
           "000"
           "00";
}

// ---- Section 4.4: integer wavelet transform
// ---------------------------------------------------------

/// Equations 21 to 27 on short sequences (all by hand), each with its inverse checked.
/// N = 1: L = {x0}: 7 stays 7 (equation 21), and all five levels do nothing.
/// N = 2, x = {3, 10}: q = 1, k = q - 1 and N even: h0 = 10 - 3 = 7; l0 (k = 0) = 3 +
/// floor((7+1)/2) = 7. Output L5 H5 H4 H3 H2 H1 = 7 | | | | | 7 (levels 2 to 5 have N = 1) = {7,
/// 7}. N = 2, x = {5, -4}: h0 = -9; l0 = 5 + floor(-8/2) = 1: {1, -9}. N = 3, x = {1, 4, 2}: q = 1,
/// k = 0 = q - 1 but N odd: h0 = 4 - floor((1+2)/2) = 3; l0 = 1 + floor((3+1)/2) = 3, l1 (k = p -
/// 1, N odd) = 2 + floor((3+1)/2) = 4. L1 = {3, 4}, H1 = {3}. Level 2, N = 2: h = 4 - 3 = 1; l = 3
/// + floor(2/2) = 4: L2 = {4}, H2 = {1}. Result L5 H5 H4 H3 H2 H1 = {4, 1, 3}. N = 4, x = {4, 8, 6,
/// 2}: h0 = 8 - floor(10/2) = 3; h1 (k = q - 1, N even) = 2 - 6 = -4; l0 = 4 + floor(4/2) = 6; l1 =
/// 6 + floor((3 - 4 + 2)/4) = 6 + 0 = 6. L1 = {6, 6}, H1 = {3, -4}. Level 2, N = 2: h = 0, l = 6 +
/// floor(1/2) = 6. Result {6, 0, 3, -4}. N = 5, x = {2, -3, 7, 0, 4}: h0 = -3 - floor(9/2) = -7; h1
/// = 0 - floor(11/2) = -5; l0 = 2 + floor(-6/2) = -1; l1 = 7 + floor((-7-5+2)/4) = 7 + floor(-2.5)
/// = 4; l2 (k = p - 1, N odd) = 4 + floor((-5+1)/2) = 2. L1 = {-1, 4, 2}, H1 = {-7, -5}. Level 2, N
/// = 3: h0 = 4 - floor((-1+2)/2) = 4; l0 = -1 + floor(5/2) = 1; l1 = 2 + floor(5/2) = 4: L2 = {1,
/// 4}, H2 = {4}. Level 3, N = 2: h = 4 - 1 = 3; l = 1 + floor(4/2) = 3: L3 = {3}, H3 = {3}. Levels
/// 4 and 5 do nothing. Result L5 H5 H4 H3 H2 H1 = {3, 3, 4, -7, -5} (H5 and H4 are empty). N = 6, x
/// = {-5, 3, -2, -8, 6, 1}: h0 = 3 - floor(-7/2) = 7; h1 = -8 - floor(4/2) = -10; h2 (k = q - 1, N
/// even) = 1 - 6 = -5; l0 = -5 + floor(8/2) = -1; l1 = -2 + floor((7-10+2)/4) = -2 - 1 = -3; l2 = 6
/// + floor((-10-5+2)/4) = 6 + floor(-3.25) = 2. L1 = {-1, -3, 2}, H1 = {7, -10, -5}. Level 2, N =
/// 3: h0 = -3 - floor(1/2) = -3; l0 = -1 + floor(-2/2) = -2; l1 = 2 + floor(-2/2) = 1: L2 = {-2,
/// 1}, H2 = {-3}. Level 3, N = 2: h = 1 + 2 = 3; l = -2 + floor(4/2) = 0. Result {0, 3, -3, 7, -10,
/// -5}. N = 17, x_i = i: all h are 0 at every level (a ramp is predicted exactly): level 1: h_k =
/// (2k+1) - floor((2k + 2k + 2)/2) = 0 for k = 0 to 7; l_k = 2k + floor(2/4) = 2k, and l_8 = 16 +
/// floor(1/2) = 16: L1 = {0, 2, ..., 16} (9 values). Level 2, N = 9: the same: L2 = {0, 4, 8, 12,
/// 16}. Level 3, N = 5: L3 = {0, 8, 16}. Level 4, N = 3: h0 = 8 - floor(16/2) = 0, l = {0, 16}: L4
/// = {0, 16}. Level 5, N = 2: h = 16 - 0 = 16; l = 0 + floor(17/2) = 8. Result L5 H5 H4 H3 H2 H1 =
/// {8}, {16}, {0}, {0, 0}, {0, 0, 0, 0}, 8 zeros: 8, 16 and 15 zeros.
inline std::string iwt_run() {
    const std::vector<Seq> inputs = {
        {7}, {3, 10}, {5, -4}, {1, 4, 2}, {4, 8, 6, 2}, {2, -3, 7, 0, 4}, {-5, 3, -2, -8, 6, 1}};
    std::string s;
    for (const Seq &x : inputs) {
        const Seq y = reference::iwt5_forward(x);
        s += join(y) + (reference::iwt5_inverse(y) == x ? " inv ok\n" : " inv BAD\n");
    }
    Seq ramp;
    for (Int i = 0; i < 17; ++i) {
        ramp.push_back(i);
    }
    const Seq y = reference::iwt5_forward(ramp);
    s += join(y) + (reference::iwt5_inverse(y) == ramp ? " inv ok" : " inv BAD");
    return s;
}
inline std::string iwt_want() {
    return "7 inv ok\n"
           "7 7 inv ok\n"
           "1 -9 inv ok\n"
           "4 1 3 inv ok\n"
           "6 0 3 -4 inv ok\n"
           "3 3 4 -7 -5 inv ok\n"
           "0 3 -3 7 -10 -5 inv ok\n"
           "8 16 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 inv ok";
}

// ---- Section 4.5.4: weights, training parameters, lifting
// -----------------------------------------

/// @param[in] b B.
/// @param[in] c C.
/// @param[in] omega the arithmetic precision.
/// @param[in] balanced the type of the operation.
/// @return "t p r2 | w1 w2 w3" as the model computes them.
inline std::string weights_line(int b, Int c, int omega, bool balanced) {
    const reference::Intermediates q = reference::intermediates(b, c, omega);
    const reference::Weights w = reference::weights(b, c, omega, balanced);
    return std::to_string(q.t) + " " + std::to_string(q.p) + " " + std::to_string(q.r2) + " | " +
           std::to_string(w.w1) + " " + std::to_string(w.w2) + " " + std::to_string(w.w3);
}

/// Equations 41 to 49 at omega = 9 (2^(2 omega) = 2^18, 2^(2 omega + 2) = 2^20 = 1048576,
/// 2^(2 omega + 5) = 2^23 = 8388608), by hand, for five pairs (B, C).
///
/// The constant r2 = floor(sqrt(2^23) + 0.5) is the same everywhere: sqrt(8388608) = 2896.31
/// (2896^2 = 8386816, 2897^2 = 8392609), so r2 = 2896.
///
/// (B = 1, C = 0), balanced. C is neither 127 nor -128, so the third line of (41):
/// floor(sqrt(2^8 * 0 + 2^18) + 0.5) = 512; floor(2^19 * 0 / 512 + 0.5) = 0;
/// t = 1 * floor(sqrt(2^15 - 0) + 0.5) = floor(181.02 + 0.5) = 181 (181^2 = 32761).
/// p = floor(sqrt(2^20 - 16 * 181^2) + 0.5) = floor(sqrt(1048576 - 524176) + 0.5) =
/// floor(sqrt(524400) + 0.5) = floor(724.15 + 0.5) = 724. C >= 0: w1 = floor(2^6 (2896 - 16 * 181)
/// / 724 + 0.5) = floor(0 + 0.5) = 0; w2 = floor(-2896 * 724 / 2^13 + 0.5) =
/// floor(-255.945 + 0.5) = floor(-255.445) = -256; w3 = floor(2^6 (2896 - 8 * 181) / 724 + 0.5) =
/// floor(64 * 1448 / 724 + 0.5) = floor(128.5) = 128.
/// (B = 1, C = 0), unbalanced (47 to 49), C >= 0: inner1 = floor(2896 (2^7 - 181) / 2^9 + 0.5) =
/// floor(2896 * (-53) / 512 + 0.5) = floor(-299.78 + 0.5) = -300; w1 = floor(2^8 * (-300) / 724 +
/// 0.5) = floor(-106.08 + 0.5) = -106; w2 as in the balanced case = -256; inner3 =
/// floor(2896 (2^9 - 181) / 2^11 + 0.5) = floor(2896 * 331 / 2048 + 0.5) = floor(468.05 + 0.5) =
/// 468; w3 = floor(2^8 * 468 / 724 + 0.5) = floor(165.48 + 0.5) = 165.
/// (B = -1, C = -24), balanced. Third line of (41): sqrt(2^8 * 576 + 2^18) = sqrt(409600) = 640
/// exactly, so the divisor is 640; 2^19 * (-24) / 640 = -19660.8; + 0.5 = -19660.3; floor =
/// -19661; 2^15 + 19661 = 52429; sqrt = 228.97; + 0.5 = 229.47; floor = 229; t = -229.
/// p = floor(sqrt(1048576 - 16 * 229^2) + 0.5) = floor(sqrt(1048576 - 839056) + 0.5) =
/// floor(sqrt(209520) + 0.5) = floor(457.73 + 0.5) = 458. C < 0: w1 = floor(2^5 (2 * 458 - 2896) /
/// (-229) + 0.5) = floor(32 * (-1980) / (-229) + 0.5) = floor(276.68 + 0.5) = 277;
/// w2 = floor(2896 * (-229) / 2^12 + 0.5) = floor(-161.91 + 0.5) = floor(-161.41) = -162;
/// w3 = floor(2^5 (4 * 458 - 2896) / (-229) + 0.5) = floor(32 * (-1064) / (-229) + 0.5) =
/// floor(148.68 + 0.5) = 149.
/// (B = -1, C = 127 = 2^7 - 1), balanced and unbalanced: t = 0 (first line of 41),
/// p = floor(sqrt(2^20) + 0.5) = 1024. Balanced C >= 0: w1 = floor(2^6 * 2896 / 1024 + 0.5) =
/// floor(181.5) = 181; w2 = floor(-2896 * 1024 / 2^13 + 0.5) = floor(-362 + 0.5) = -362; w3 = 181.
/// Unbalanced: inner1 = floor(2896 * 2^7 / 2^9 + 0.5) = floor(724.5) = 724; w1 = floor(2^8 * 724 /
/// 1024 + 0.5) = floor(181.5) = 181; w2 = -362; inner3 = floor(2896 * 2^9 / 2^11 + 0.5) = 724;
/// w3 = 181.
/// (B = -1, C = -128 = -2^7), balanced and unbalanced: t = B 2^(omega - 1) = -256 (second line),
/// p = floor(sqrt(2^20 - 16 * 65536) + 0.5) = floor(sqrt(0) + 0.5) = 0 (p is not used when C < 0).
/// Balanced C < 0: w1 = floor(2^5 (0 - 2896) / (-256) + 0.5) = floor(362 + 0.5) = 362;
/// w2 = floor(2896 * (-256) / 2^12 + 0.5) = floor(-181 + 0.5) = -181; w3 = 362.
/// Unbalanced C < 0: inner1 = floor(2896 * 0 / 2^11 + 0.5) = 0; w1 = floor((2^6 * 0 - 2^17) /
/// (-256)
/// + 0.5) = floor(512.5) = 512; w2 = floor(-256 / 2 + 0.5) = floor(-127.5) = -128; inner3 = 0;
/// w3 = floor((2^4 * 0 - 2^17) / (-256) + 0.5) = 512.
inline std::string weights_run() {
    std::string s;
    s += "B=1 C=0 bal: " + weights_line(1, 0, 9, true) + "\n";
    s += "B=1 C=0 unb: " + weights_line(1, 0, 9, false) + "\n";
    s += "B=-1 C=-24 bal: " + weights_line(-1, -24, 9, true) + "\n";
    s += "B=-1 C=127 bal: " + weights_line(-1, 127, 9, true) + "\n";
    s += "B=-1 C=127 unb: " + weights_line(-1, 127, 9, false) + "\n";
    s += "B=-1 C=-128 bal: " + weights_line(-1, -128, 9, true) + "\n";
    s += "B=-1 C=-128 unb: " + weights_line(-1, -128, 9, false);
    return s;
}
inline std::string weights_want() {
    return "B=1 C=0 bal: 181 724 2896 | 0 -256 128\n"
           "B=1 C=0 unb: 181 724 2896 | -106 -256 165\n"
           "B=-1 C=-24 bal: -229 458 2896 | 277 -162 149\n"
           "B=-1 C=127 bal: 0 1024 2896 | 181 -362 181\n"
           "B=-1 C=127 unb: 0 1024 2896 | 181 -362 181\n"
           "B=-1 C=-128 bal: -256 0 2896 | 362 -181 362\n"
           "B=-1 C=-128 unb: -256 0 2896 | 512 -128 512";
}

/// @param[in] x a primary sequence.
/// @param[in] y a secondary sequence.
/// @return "B C bal / B C unb" at omega = 9 for the pair.
inline std::string training_line(const Seq &x, const Seq &y) {
    const reference::Scaled st = reference::scaled_statistics(x, y);
    const reference::Training a = reference::train(st, 9, true);
    const reference::Training b = reference::train(st, 9, false);
    return std::to_string(static_cast<Int>(st.var_x)) + " " +
           std::to_string(static_cast<Int>(st.var_y)) + " " +
           std::to_string(static_cast<Int>(st.cov_xy)) + ": bal " + std::to_string(a.b) + " " +
           std::to_string(a.c) + ", unb " + std::to_string(b.b) + " " + std::to_string(b.c);
}

/// Equations 36 to 39 at omega = 9 (2^(omega - 5) = 16, 2^(omega - 4) = 32, 2^(omega - 2) = 128, so
/// C is limited to -128 .. 127), N = 4.
/// x = {1,2,3,4}, y = {2,4,6,8}: sum x = 10, sum x^2 = 30, sum y = 20, sum y^2 = 120, sum xy = 60:
/// var x = 4 * 30 - 100 = 20; var y = 4 * 120 - 400 = 80; cov = 4 * 60 - 200 = 40. B = 1 (cov > 0).
/// Balanced: C = floor(16 * (20 - 80) / 40) = floor(-24) = -24. Unbalanced: floor(181 * 40 / 128) =
/// floor(56.56) = 56, C = floor(32 * (2 * 20 - 80) / 56) = floor(-1280 / 56) = floor(-22.86) = -23.
/// x = {1,-1,0,0}, y = {0,0,1,-1}: all sums of the values and of xy are 0, sum x^2 = sum y^2 = 2:
/// var x = var y = 8, cov = 0: B = -1 (cov <= 0); cov = 0 and var x >= var y: C = 127 (balanced);
/// unbalanced 2 * 8 >= 8: 127.
/// x = {1,-1,0,0}, y = {0,0,2,-2}: var x = 8, var y = 4 * 8 = 32, cov = 0: B = -1; 8 < 32 so
/// C = -128; unbalanced 2 * 8 = 16 < 32: -128.
/// x = {1,2,3,4}, y = {-1,-2,-3,-4}: var = 20, 20; sum xy = -30; cov = 4 * (-30) - 10 * (-10) =
/// -20; B = -1; balanced C = floor(16 * 0 / 20) = 0; unbalanced: floor(181 * 20 / 128) =
/// floor(28.28) = 28, C = floor(32 * (40 - 20) / 28) = floor(22.86) = 22. x = {10,0,0,0}, y =
/// {1,1,0,0}: var x = 4 * 100 - 100 = 300, var y = 4 * 2 - 4 = 4, cov = 4 * 10 - 10 * 2 = 20; B =
/// 1; balanced floor(16 * 296 / 20) = floor(236.8) = 236, above 127, so min(max(236, -128), 127) =
/// 127; unbalanced: floor(181 * 20 / 128) = 28, floor(32 * 596 / 28) = floor(681.1) = 681, limited
/// to 127. x = {1,1,0,0}, y = {10,0,0,0}: var x = 4, var y = 300, cov = 20: B = 1; balanced
/// floor(16 * (4 - 300) / 20) = floor(-236.8) = -237, limited to -128; unbalanced floor(32 * (8 -
/// 300) / 28) = floor(-333.7) = -334, limited to -128.
inline std::string training_run() {
    std::string s;
    s += training_line({1, 2, 3, 4}, {2, 4, 6, 8}) + "\n";
    s += training_line({1, -1, 0, 0}, {0, 0, 1, -1}) + "\n";
    s += training_line({1, -1, 0, 0}, {0, 0, 2, -2}) + "\n";
    s += training_line({1, 2, 3, 4}, {-1, -2, -3, -4}) + "\n";
    s += training_line({10, 0, 0, 0}, {1, 1, 0, 0}) + "\n";
    s += training_line({1, 1, 0, 0}, {10, 0, 0, 0});
    return s;
}
inline std::string training_want() {
    return "20 80 40: bal 1 -24, unb 1 -23\n"
           "8 8 0: bal -1 127, unb -1 127\n"
           "8 32 0: bal -1 -128, unb -1 -128\n"
           "20 20 -20: bal -1 0, unb -1 22\n"
           "300 4 20: bal 1 127, unb 1 127\n"
           "4 300 20: bal 1 -128, unb 1 -128";
}

/// @param[in] x a primary value.
/// @param[in] y a secondary value.
/// @param[in] b B.
/// @param[in] c C.
/// @param[in] flip the flip input.
/// @param[in] w the weights.
/// @return "(chi, phi)" and whether the inverse returns (x, y).
inline std::string pair_text(Int x, Int y, int b, Int c, bool flip, const reference::Weights &w) {
    const reference::PairValues v = reference::pair_forward(x, y, b, c, flip, w, 9);
    const reference::PairValues back =
        reference::pair_inverse(v.principal, v.detail, b, c, flip, w, 9);
    return "(" + std::to_string(v.principal) + ", " + std::to_string(v.detail) + ")" +
           (back.principal == x && back.detail == y ? " inv ok" : " inv BAD");
}

/// Equations 40 and 50 to 58 at omega = 9: lambda(a, w, b) = a + floor((w b + 128) / 256).
/// Weights (0, -256, 128), B = 1, C = 0 (C >= 0, so s = 1 with flip false): k1 = lambda(y, 0, x) =
/// y + floor(128/256) = y; k2 = lambda(x, -256, y) = x + floor((-256 y + 128) / 256) = x - y
/// (floor(-y + 0.5) = -y); chi = s lambda(k1, 128, k2) = y + floor((128 k2 + 128) / 256) =
/// y + floor((k2 + 1) / 2); phi = -s k2 = y - x. (x, y) = (5, 7): k2 = -2, chi = 7 + floor(-1/2) =
/// 7 - 1 = 6, phi = 2. (3, -2): k2 = 5, chi = -2 + 3 = 1, phi = -5. (-4, -4): k2 = 0, chi = -4 +
/// floor(1/2) = -4, phi = 0.
/// Weights (277, -162, 149) (the (B = -1, C = -24) row of the weights case), B = -1, C = -24 < 0,
/// (x, y) = (10, -15): k1 = -15 + floor((277 * 10 + 128) / 256) = -15 + floor(2898 / 256 = 11.32) =
/// -4; k2 = 10 + floor((-162 * (-4) + 128) / 256) = 10 + floor(776 / 256 = 3.03) = 13;
/// lambda(k1, 149, k2) = -4 + floor((149 * 13 + 128) / 256) = -4 + floor(2065 / 256 = 8.07) = 4.
/// C < 0: chi = s k2, phi = s * 4. Equation 40: C < 0 and B = -1, so s = -1 with flip false and
/// s = 1 with flip true: (-13, -4) and (13, 4).
/// Weights (181, -362, 181), B = -1, C = 127 >= 0, (x, y) = (10, -15): k1 = -15 + floor((1810 +
/// 128) / 256 = 7.57) = -8; k2 = 10 + floor((-362 * (-8) + 128) / 256) = 10 + floor(3024 / 256
/// = 11.8) = 21; lambda(k1, 181, k2) = -8 + floor((181 * 21 + 128) / 256) = -8 + floor(3929 / 256
/// = 15.35) =
/// 7. C >= 0: chi = s * 7, phi = -s * 21. Equation 40: C >= 0, so s = 1 with flip false (the first
/// bracket holds) and s = -1 with flip true (neither bracket holds): (7, -21) and (-7, 21).
inline std::string lifting_run() {
    const reference::Weights w0{0, -256, 128};
    const reference::Weights w1{277, -162, 149};
    const reference::Weights w2{181, -362, 181};
    std::string s;
    s += pair_text(5, 7, 1, 0, false, w0) + "\n";
    s += pair_text(3, -2, 1, 0, false, w0) + "\n";
    s += pair_text(-4, -4, 1, 0, false, w0) + "\n";
    s += pair_text(10, -15, -1, -24, false, w1) + "\n";
    s += pair_text(10, -15, -1, -24, true, w1) + "\n";
    s += pair_text(10, -15, -1, 127, false, w2) + "\n";
    s += pair_text(10, -15, -1, 127, true, w2);
    return s;
}
inline std::string lifting_want() {
    return "(6, 2) inv ok\n"
           "(1, -5) inv ok\n"
           "(-4, 0) inv ok\n"
           "(-13, -4) inv ok\n"
           "(13, 4) inv ok\n"
           "(7, -21) inv ok\n"
           "(-7, 21) inv ok";
}

// ---- Section 4.5.5: the multilevel structure
// ---------------------------------------------------------

/// Equations 62 to 73 for N_Z = 1, 2, 3, 5, 6, 7, 8, by hand.
/// N_Z = 1: no level, R^(0) = M(S^(0)): the text has only "R:".
/// N_Z = 2: one level, M = 2, p = 1, b = FF, operation 0 on (0, 1), balanced; R^(0) = P, R^(1) =
/// D1.0. N_Z = 3: L1: M = 3, p = 1; level 1 is odd so j = 2 i = 0: operation on (0, 1), balanced; M
/// odd, ell odd: U = I^(M - 1) = I^(2). L2: M = ceil(3/2) = 2, p = 1; M_1 odd and ell even: b^(i)
/// is true for i = M - 1 = 1: b = FT; M_2 is even so j = 0, the pair (0, 1) has b^(1) true: I^(1)
/// is the secondary: x = 0, y = 1, unbalanced. R: D2.0, D1.0. N_Z = 5: L1: M = 5, p = 2, operations
/// (0, 1) and (2, 3), U = 4. L2: M = 3, p = 1; ell even, M_1 odd: b^(2) true (b = FFT); M_2 odd and
/// ell even: j = 2 i + 1 = 1: the pair (1, 2), b^(2) true so secondary is 2: x = 1, y = 2,
/// unbalanced; U = I^(0) (ell even) = 0. L3: M = ceil(3/2) = 2, p = 1; M_2 odd, ell = 3 odd: b^(0)
/// true (b = TF); M_3 even, j = 0, b^(0) true: I^(0) is the secondary: x = 1, y = 0, unbalanced
/// (the inputs are permuted, figure 4-10). R: D3.0, D2.0, D1.0, D1.1. N_Z = 6: L1: M = 6, p = 3,
/// operations (0,1) (2,3) (4,5), no U. L2: M = 3, M_1 even so b = FFF; ell even and M odd: j = 1:
/// the pair (1, 2), balanced; U = 0. L3: M = 2; M_2 odd, ell odd: b = TF; x = 1, y = 0, unbalanced.
/// R: D3.0, D2.0, D1.0, D1.1, D1.2. N_Z = 7: L1: M = 7, p = 3, operations (0,1) (2,3) (4,5), U = 6.
/// L2: M = 4, p = 2; M_1 odd, ell even: b^(3) true (b = FFFT); M even: j = 2 i: (0, 1) balanced and
/// (2, 3) with b^(3) true, x = 2, y = 3, unbalanced. L3: M = 2, p = 1, M_2 even: b = FF, balanced.
/// R: D3.0, D2.0, D2.1, D1.0, D1.1, D1.2. N_Z = 8: M = 8, 4, 2, p = 4, 2, 1, all balanced. R: D3.0,
/// D2.0, D2.1, D1.0 to D1.3.
inline std::string plans_run() {
    std::string s;
    for (const Size nz : {1U, 2U, 3U, 5U, 6U, 7U, 8U}) {
        s += "NZ=" + std::to_string(nz) + "\n" + reference::describe_plan(nz) + "\n";
    }
    return s;
}
inline std::string plans_want() {
    return "NZ=1\n"
           "R:\n"
           "NZ=2\n"
           "L1 M=2 p=1 b=FF op0(x=0,y=1,bal)\n"
           "R: D1.0\n"
           "NZ=3\n"
           "L1 M=3 p=1 b=FFF op0(x=0,y=1,bal) U=2\n"
           "L2 M=2 p=1 b=FT op0(x=0,y=1,unb)\n"
           "R: D2.0 D1.0\n"
           "NZ=5\n"
           "L1 M=5 p=2 b=FFFFF op0(x=0,y=1,bal) op1(x=2,y=3,bal) U=4\n"
           "L2 M=3 p=1 b=FFT op0(x=1,y=2,unb) U=0\n"
           "L3 M=2 p=1 b=TF op0(x=1,y=0,unb)\n"
           "R: D3.0 D2.0 D1.0 D1.1\n"
           "NZ=6\n"
           "L1 M=6 p=3 b=FFFFFF op0(x=0,y=1,bal) op1(x=2,y=3,bal) op2(x=4,y=5,bal)\n"
           "L2 M=3 p=1 b=FFF op0(x=1,y=2,bal) U=0\n"
           "L3 M=2 p=1 b=TF op0(x=1,y=0,unb)\n"
           "R: D3.0 D2.0 D1.0 D1.1 D1.2\n"
           "NZ=7\n"
           "L1 M=7 p=3 b=FFFFFFF op0(x=0,y=1,bal) op1(x=2,y=3,bal) op2(x=4,y=5,bal) U=6\n"
           "L2 M=4 p=2 b=FFFT op0(x=0,y=1,bal) op1(x=2,y=3,unb)\n"
           "L3 M=2 p=1 b=FF op0(x=0,y=1,bal)\n"
           "R: D3.0 D2.0 D2.1 D1.0 D1.1 D1.2\n"
           "NZ=8\n"
           "L1 M=8 p=4 b=FFFFFFFF op0(x=0,y=1,bal) op1(x=2,y=3,bal) op2(x=4,y=5,bal) "
           "op3(x=6,y=7,bal)\n"
           "L2 M=4 p=2 b=FFFF op0(x=0,y=1,bal) op1(x=2,y=3,bal)\n"
           "L3 M=2 p=1 b=FF op0(x=0,y=1,bal)\n"
           "R: D3.0 D2.0 D2.1 D1.0 D1.1 D1.2 D1.3\n";
}

// ---- Section 4.5: the POT on hand-worked images
// ----------------------------------------------------

/// @param[in] nz the number of bands.
/// @return the parameters of the hand-worked POT cases: 17 x 17, 8-bit unsigned, omega 9, F = 1
/// (so a region is one line of 17 samples), bypass mode, S' = 16, R = 3, W = 1, user data 0xA5.
inline Params pot_params(Size nz) {
    Params p;
    p.nz = nz;
    p.transform = Transform::Pot;
    p.omega = 9;
    p.region_height = 1;
    p.user_data = 0xA5;
    return p;
}

/// @param[in] nz the number of bands.
/// @param[in] value a function of (band, x, y) that gives the sample.
/// @return an image 17 x 17 x nz.
template <typename Value> Cube make_cube(Size nz, Value value) {
    Cube c(17, 17, nz);
    for (Size z = 0; z < nz; ++z) {
        for (Size y = 0; y < 17; ++y) {
            for (Size x = 0; x < 17; ++x) {
                c.at(x, y, z) = value(z, x, y);
            }
        }
    }
    return c;
}

/// Bits of the fields that every 17-region POT header of these cases shares: Mandatory Metadata
/// of the only collection (R' = 1 segment per band, first, last, setup present), user data
/// 0xA5 = 10100101.
inline std::string mandatory_a5() {
    return "10100101"
           "0000000000000001"
           "1"
           "1"
           "1"
           "00000";
}

/// The POT with NZ = 2, one line per region, every line the same: band 0 is x, band 1 is 84 + 2 x
/// (x = 0 to 16), omega 9, bypass, U = D = 0.
///
/// Region (a line of N = 17): m0 = floor(136 / 17) = 8, m1 = floor((17 * 84 + 2 * 136) / 17) = 100.
/// S(0) - m0 = k, S(1) - m1 = 2 k with k = x - 8 = -8 .. 8 (sum k = 0, sum k^2 = 2 * (1 + 4 + ... +
/// 64) = 408). Level 1 is the only level, balanced, x = k, y = 2 k.
/// Equation 36: var x = 17 * 408 - 0 = 6936, var y = 4 * 6936 = 27744, cov = 17 * 2 * 408 = 13872.
/// B = 1 (37). Balanced (38): C = floor(2^4 (6936 - 27744) / 13872) = floor(16 * (-1.5)) = -24.
/// Weights of the weights case, (B = 1, C = -24): t = +229 (the radicand is the same as for B =
/// -1), p = 458, r2 = 2896; C < 0: w1 = floor(32 (916 - 2896) / 229 + 0.5) = floor(-276.68 + 0.5) =
/// -277; w2 = floor(2896 * 229 / 4096 + 0.5) = floor(161.91 + 0.5) = 162; w3 = floor(32 (1832 -
/// 2896) / 229 + 0.5) = floor(-148.68 + 0.5) = -149. s (40): B = 1 and flip false: s = 1. Equations
/// 53, 54, 51, 52 with lambda(a, w, b) = a + floor((w b + 128) / 256): k = -8: y = -16; k1 = -16 +
/// floor((2216 + 128) / 256) = -16 + 9 = -7;
///   k2 = -8 + floor((-1134 + 128) / 256) = -8 - 4 = -12; lambda(k1, w3, k2) = -7 +
///   floor((1788 + 128) / 256) = -7 + 7 = 0; chi = k2 = -12, phi = 0.
/// k = 1: y = 2; k1 = 2 + floor((-277 + 128) / 256) = 2 - 1 = 1; k2 = 1 + floor((162 + 128) / 256)
/// = 2;
///   lambda(1, w3, 2) = 1 + floor((-298 + 128) / 256) = 1 - 1 = 0; chi = 2, phi = 0.
/// k = 7: y = 14; k1 = 14 + floor((-1939 + 128) / 256) = 14 - 8 = 6; k2 = 7 + floor((972 + 128) /
///   256) = 7 + 4 = 11; lambda(6, w3, 11) = 6 + floor((-1639 + 128) / 256) = 6 - 6 = 0; chi = 11.
/// The other rows are done the same way: (k, k1, k2) = (-7, -6, -11), (-6, -6, -10), (-5, -5, -8),
/// (-4, -4, -7), (-3, -3, -5), (-2, -2, -3), (-1, -1, -2), (0, 0, 0), (2, 2, 3), (3, 3, 5),
/// (4, 4, 7), (5, 5, 8), (6, 6, 10), (8, 7, 12); and lambda(k1, w3, k2) is 0 in every row.
/// So T band 0 = chi = -12 -11 -10 -8 -7 -5 -3 -2 0 2 3 5 7 8 10 11 12 and band 1 = phi = 0 on
/// every line, which is the same for the 17 lines (the 17 regions have identical statistics).
///
/// Header (5.4), W = 1, F = 1: K = 8 * 3 * 16 / (1 * 3) = 128, K' = (17 - 1) mod 128 + 1 = 17.
/// Mandatory Metadata: see mandatory_a5. Setup Metadata: NTZ 2, U 0, D 0, sample type 0, 000, bit
/// depth 8 = 1000, W = 001, 000, transform POT = 10. First piece (table 5-3): 17 regions =
/// 0000000000010001, log2(F) = 000, omega - 9 = 000, flip mode bypass 0, reserved 0. Second piece,
/// 17 times: m0 = 8 = 00001000, m1 = 100 = 01100100, the pair (B = 1, C = -24): E = 2 C + (1 - B) /
/// 2 = -48 in 9 bits two's complement = 512 - 48 = 464 = 111010000. 32 + 40 + 24 + 17 * 25 = 521
/// bits; the padding is 7 zero bits (528 = 66 bytes).
inline std::string pot_nz2_run() {
    const Params p = pot_params(2);
    const Cube image = make_cube(2, [](Size z, Size x, Size) {
        return z == 0 ? static_cast<Int>(x) : 84 + 2 * static_cast<Int>(x);
    });
    const reference::EncodeResult &r = must(reference::encode_cube(p, image));
    const std::expected<Cube, std::string> back =
        reference::decode_cube(p, r.headers, r.downshifted);
    return "band 0 line 0: " + join(line_of(r.downshifted, 0, 0)) +
           "\nband 1 line 0: " + join(line_of(r.downshifted, 0, 1)) + "\nlines equal: " +
           ((lines_all_equal(r.downshifted, 0) && lines_all_equal(r.downshifted, 1)) ? "yes"
                                                                                     : "no") +
           "\ndecode: " + (back ? same(*back, image) : back.error().c_str()) +
           "\nheader bits: " + std::to_string(r.headers[0].size()) + "\n" + r.headers[0];
}
inline std::string pot_nz2_want() {
    return "band 0 line 0: -12 -11 -10 -8 -7 -5 -3 -2 0 2 3 5 7 8 10 11 12\n"
           "band 1 line 0: 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n"
           "lines equal: yes\n"
           "decode: same\n"
           "header bits: 528\n" +
           mandatory_a5() +
           "0000000000000010"
           "0000"
           "0000"
           "0"
           "000"
           "1000"
           "001"
           "000"
           "10" +
           "0000000000010001"
           "000"
           "000"
           "0"
           "0" +
           repeat("00001000"
                  "01100100"
                  "111010000",
                  17) +
           "0000000";
}

/// The POT with NZ = 3, one line per region, every line the same: band 0 is 92 + x, bands 1 and 2
/// are the constants 7 and 200; omega 9, bypass.
///
/// Region: m = (floor(1700 / 17) = 100, 7, 200); after the mean subtraction (68) the sequences are
/// k = -8 .. 8, zeros and zeros. Plan (see the plans case): L1 has the operation (0, 1), balanced,
/// and U = I^(2); L2 has M = 2 with b = FT: the operation (x = 0, y = 1) is unbalanced.
/// Level 1: x = k, y = 0: var x = 17 * 408 = 6936, var y = 0, cov = 0: B = -1 (cov <= 0), balanced,
/// cov = 0 and var x >= var y: C = 127. Weights (the weights case, (B = -1, C = 127)): (181, -362,
/// 181); s = 1 (C >= 0, flip false). With lambda(a, w, b) = a + floor((w b + 128) / 256):
/// k1 = lambda(0, 181, x) = floor((181 x + 128) / 256); k2 = lambda(x, -362, k1) = x + floor((-362
/// k1 + 128) / 256); chi = lambda(k1, 181, k2); phi = -k2. By rows, x: k1, k2, chi1, phi1:
/// -8: -6, 0, -6, 0 | -7: -5, 0, -5, 0 | -6: -4, 0, -4, 0 | -5: -4, 1, -3, -1 | -4: -3, 0, -3, 0 |
/// -3: -2, 0, -2, 0 | -2: -1, -1, -2, 1 | -1: -1, 0, -1, 0 | 0: 0, 0, 0, 0 | 1: 1, 0, 1, 0 |
/// 2: 1, 1, 2, -1 | 3: 2, 0, 2, 0 | 4: 3, 0, 3, 0 | 5: 4, -1, 3, 1 | 6: 4, 0, 4, 0 | 7: 5, 0, 5, 0
/// | 8: 6, 0, 6, 0. (For example x = -5: k1 = floor((-905 + 128) / 256) = floor(-3.04) = -4; k2 =
/// -5 + floor((1448 + 128) / 256) = -5 + 6 = 1; chi = -4 + floor((181 + 128) / 256) = -3.) chi1 =
/// -6 -5 -4 -3 -3 -2 -2 -1 0 1 2 2 3 3 4 5 6, phi1 = 0 0 0 -1 0 0 1 0 0 0 -1 0 0 1 0 0 0. Level 2:
/// x = chi1 (sum 0), y = 0 (the unpaired sequence): var y = 0, cov = 0, 2 var x >= var y: B = -1, C
/// = 127; unbalanced weights (the weights case): (181, -362, 181); s = 1. The same rows: chi1 ->
/// k1, k2, chi2, phi2: -6: -4, 0, -4, 0 | -5: -4, 1, -3, -1 | -4: -3, 0, -3, 0 | -3: -2, 0, -2, 0 |
/// -2: -1, -1, -2, 1 | -1: -1, 0, -1, 0 | 0: 0, 0, 0, 0 | 1: 1, 0, 1, 0 | 2: 1, 1, 2, -1 | 3: 2, 0,
/// 2, 0 | 4: 3, 0, 3, 0 | 5: 4, -1, 3, 1 | 6: 4, 0, 4, 0. Outputs (72), (73): R0 = chi2, R1 = D2.0
/// = phi2, R2 = D1.0 = phi1: R0 = -4 -3 -3 -2 -2 -2 -2 -1 0 1 2 2 2 2 3 3 4, R1 = 0 -1 0 0 0 1 1 0
/// 0 0 -1 -1 0 0 0 1 0, R2 = 0 0 0 -1 0 0 1 0 0 0 -1 0 0 1 0 0 0. Header: setup NTZ = 3; the means
/// 100 = 01100100, 7 = 00000111, 200 = 11001000; the two pairs (B = -1, C = 127): E = 2 * 127 + 1 =
/// 255 = 011111111 each, order R1 then R2 (levels from the last). 24 + 18 = 42 bits per region; 32
/// + 40 + 24 + 17 * 42 = 810 bits; padding 6 bits (816).
inline std::string pot_nz3_run() {
    const Params p = pot_params(3);
    const Cube image = make_cube(3, [](Size z, Size x, Size) {
        return z == 0 ? 92 + static_cast<Int>(x) : (z == 1 ? 7 : 200);
    });
    const reference::EncodeResult &r = must(reference::encode_cube(p, image));
    const std::expected<Cube, std::string> back =
        reference::decode_cube(p, r.headers, r.downshifted);
    std::string s;
    for (Size z = 0; z < 3; ++z) {
        s += "band " + std::to_string(z) + ": " + join(line_of(r.downshifted, 0, z)) + "\n";
    }
    return s + "lines equal: " +
           ((lines_all_equal(r.downshifted, 0) && lines_all_equal(r.downshifted, 1) &&
             lines_all_equal(r.downshifted, 2))
                ? "yes"
                : "no") +
           "\ndecode: " + (back ? same(*back, image) : back.error().c_str()) +
           "\nheader bits: " + std::to_string(r.headers[0].size()) + "\n" + r.headers[0];
}
inline std::string pot_nz3_want() {
    return "band 0: -4 -3 -3 -2 -2 -2 -2 -1 0 1 2 2 2 2 3 3 4\n"
           "band 1: 0 -1 0 0 0 1 1 0 0 0 -1 -1 0 0 0 1 0\n"
           "band 2: 0 0 0 -1 0 0 1 0 0 0 -1 0 0 1 0 0 0\n"
           "lines equal: yes\n"
           "decode: same\n"
           "header bits: 816\n" +
           mandatory_a5() +
           "0000000000000011"
           "0000"
           "0000"
           "0"
           "000"
           "1000"
           "001"
           "000"
           "10" +
           "0000000000010001"
           "000"
           "000"
           "0"
           "0" +
           repeat("01100100"
                  "00000111"
                  "11001000"
                  "011111111"
                  "011111111",
                  17) +
           "000000";
}

/// The POT with NZ = 5, one line per region, every line the same: band 0 is 92 + x, bands 1 to 4
/// are the constants 7, 200, 33, 0; omega 9, bypass. Means (100, 7, 200, 33, 0).
///
/// After the mean subtraction: band 0 is k = -8 .. 8, the other four are zero. Plan (plans case):
/// L1: operations (0,1) balanced and (2,3) balanced, U = I^(4). L2: M = 3, b = FFT, the operation
/// on (1, 2) is unbalanced, U = I^(0). L3: M = 2, b = TF, the operation has x = I^(1), y = I^(0).
/// L1 operation 0 is the one of the NZ = 3 case: x = k, y = 0: B = -1, C = 127, chi1 = -6 -5 -4 -3
/// -3 -2 -2 -1 0 1 2 2 3 3 4 5 6, phi1 = 0 0 0 -1 0 0 1 0 0 0 -1 0 0 1 0 0 0 (see that case).
/// L1 operation 1: x = y = 0: var = cov = 0: B = -1, C = 127 (var x >= var y); with zero inputs
/// k1 = floor(128/256) = 0, k2 = 0, chi = 0, phi = 0: zeros.
/// L2: I_2 = (P_1^(0) = chi1, P_1^(1) = zeros, U_1 = zeros with b true). The operation on (1, 2):
/// x = zeros, y = zeros (secondary is the unpaired): B = -1, C = 127, outputs zeros. U_2 = I_2^(0)
/// = chi1. L3: I_3 = (U_2 = chi1 with b true, P_2^(0) = zeros). b^(0) true: I^(0) = chi1 is the
/// secondary, I^(1) = zeros the primary. x = 0, y = chi1: var x = 0; var y = 17 * 208 - 0 = 3536
/// (the sum of chi1 is 0, the sum of squares is 36+25+16+9+9+4+4+1+0+1+4+4+9+9+16+25+36 = 208); cov
/// = 0. Unbalanced: cov = 0 and 2 var x = 0 < var y: C = -128, B = -1. Weights (weights case, (B =
/// -1, C = -128) unbalanced): (512, -128, 512); s = -1 (C < 0, B = -1, flip false). lambda(a, 512,
/// b) = a + floor((512 b + 128) / 256) = a + 2 b; k1 = lambda(y, 512, 0) = y; k2 = lambda(0, -128,
/// y) = floor((1 - y) / 2); lambda(k1, 512, k2) = y + 2 k2. C < 0: chi = s k2 = -k2 and phi = s (y
/// + 2 k2). By rows y: k2, chi3, phi3: -6: 3 (floor(7/2)), -3, 0 | -5: 3, -3, -1 | -4: 2, -2, 0 |
/// -3: 2, -2, -1 | -3: 2, -2, -1 | -2: 1, -1, 0 | -2: 1, -1, 0 | -1: 1, -1, -1 | 0: 0, 0, 0 | 1: 0,
/// 0, -1 | 2: -1, 1, 0 | 2: -1, 1, 0 | 3: -1, 1, -1 | 3: -1, 1, -1 | 4: -2, 2, 0 | 5: -2, 2, -1 |
/// 6: -3, 3, 0. (For y = -5: k2 = floor(6/2) = 3, y + 2 k2 = 1, phi = -1.) Outputs, in the order R0
/// = P_3^(0), R1 = D3.0, R2 = D2.0, R3 = D1.0, R4 = D1.1: R0 = chi3 = -3 -3 -2 -2 -2 -1 -1 -1 0 0 1
/// 1 1 1 2 2 3; R1 = phi3 = 0 -1 0 -1 -1 0 0 -1 0 -1 0 0 -1 -1 0 -1 0; R2 = zeros; R3 = phi1; R4 =
/// zeros. Header: setup NTZ = 5; per region the five means (100 = 01100100, 7 = 00000111, 200 =
/// 11001000, 33 = 00100001, 0 = 00000000) and the four pairs in the order D3.0 = (B = -1, C =
/// -128): E = -256 + 1 = -255 -> 512 - 255 = 257 = 100000001; D2.0, D1.0, D1.1 = (B = -1, C = 127):
/// 011111111. 40 + 36 = 76 bits per region; 96 + 17 * 76 = 1388; padding 4 bits (1392).
inline std::string pot_nz5_run() {
    const Params p = pot_params(5);
    const Cube image = make_cube(5, [](Size z, Size x, Size) {
        const std::array<Int, 5> constants = {0, 7, 200, 33, 0};
        return z == 0 ? 92 + static_cast<Int>(x) : constants[z];
    });
    const reference::EncodeResult &r = must(reference::encode_cube(p, image));
    const std::expected<Cube, std::string> back =
        reference::decode_cube(p, r.headers, r.downshifted);
    std::string s;
    bool equal = true;
    for (Size z = 0; z < 5; ++z) {
        s += "band " + std::to_string(z) + ": " + join(line_of(r.downshifted, 0, z)) + "\n";
        equal = equal && lines_all_equal(r.downshifted, z);
    }
    return s + "lines equal: " + (equal ? "yes" : "no") +
           "\ndecode: " + (back ? same(*back, image) : back.error().c_str()) +
           "\nheader bits: " + std::to_string(r.headers[0].size()) + "\n" + r.headers[0];
}
inline std::string pot_nz5_want() {
    return "band 0: -3 -3 -2 -2 -2 -1 -1 -1 0 0 1 1 1 1 2 2 3\n"
           "band 1: 0 -1 0 -1 -1 0 0 -1 0 -1 0 0 -1 -1 0 -1 0\n"
           "band 2: 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n"
           "band 3: 0 0 0 -1 0 0 1 0 0 0 -1 0 0 1 0 0 0\n"
           "band 4: 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n"
           "lines equal: yes\n"
           "decode: same\n"
           "header bits: 1392\n" +
           mandatory_a5() +
           "0000000000000101"
           "0000"
           "0000"
           "0"
           "000"
           "1000"
           "001"
           "000"
           "10" +
           "0000000000010001"
           "000"
           "000"
           "0"
           "0" +
           repeat("01100100"
                  "00000111"
                  "11001000"
                  "00100001"
                  "00000000"
                  "100000001"
                  "011111111"
                  "011111111"
                  "011111111",
                  17) +
           "0000";
}

/// The two flip modes (4.5.7), NZ = 2, 17 lines, one line per region. Band 0 is 92 + x on every
/// line. Band 1 is 108 - x on line 0 and 116 - 2 x on the lines 1 to 16. All the means are 100
/// (17 * 108 - 136 = 1700 and 17 * 116 - 2 * 136 = 1700), so the mean-subtracted sequences are
/// x = k = -8 .. 8, and y = -k on line 0 and y = -2 k on the others.
/// Region 0: var x = var y = 6936, cov = -6936: B = -1; balanced C = floor(16 * 0 / 6936) = 0.
/// Weights (B = -1, C = 0): t = -181 (equation 41 gives B times 181), p = 724, r2 = 2896;
/// C >= 0: w1 = floor(2^6 (2896 + 2896) / 724 + 0.5) = floor(512.5) = 512; w2 = floor(-2896 * 724 /
/// 2^13 + 0.5) = -256; w3 = floor(2^6 (2896 + 1448) / 724 + 0.5) = floor(384.5) = 384.
/// Flip false (r = 0): s = 1 (C >= 0). k1 = lambda(y, 512, x) = -k + floor((512 k + 128) / 256) =
/// -k + 2 k = k; k2 = lambda(x, -256, k1) = k + floor((-256 k + 128) / 256) = k - k = 0;
/// lambda(k1, 384, 0) = k + floor(128/256) = k. C >= 0: chi = s k = k, phi = -s k2 = 0.
/// So line 0 of band 0 is -8 .. 8 in both modes.
/// Regions 1 to 16: y = -2 k: var y = 27744, cov = -13872: B = -1; C = floor(16 (6936 - 27744) /
/// 13872) = -24. Weights (B = -1, C = -24): (277, -162, 149), t = -229, p = 458 (weights case).
/// Equation 81 for r = 1: B(1) = B(0) = -1, C(1) = -24 < 0 and C(0) = 0 >= 0: the signs differ, so
/// flip(1) = not flip(0) = true in stable mode (false in bypass). For r >= 2: C(r) and C(r-1) are
/// both -24 < 0: no change, flip(r) = flip(r-1): true in stable mode. Equation 40: C < 0, B = -1: s
/// = -1 with flip false and s = +1 with flip true. k1 = lambda(-2 k, 277, k), k2 = lambda(k, -162,
/// k1), chi = s k2 (C < 0), phi = s lambda(k1, 149, k2): the rows (k: k1, k2) are -8: 7, -12 | -7:
/// 6, -11 | -6: 6, -10 | -5: 5, -8 | -4: 4, -7 | -3: 3, -5 | -2: 2, -3 | -1: 1, -2 | 0: 0, 0 | 1:
/// -1, 2 | 2: -2, 3 | 3: -3, 5 | 4: -4, 7 | 5: -5, 8 | 6: -6, 10 | 7: -6, 11 | 8: -7, 12 and
/// lambda(k1, 149, k2) = 0 in every row (e.g. k = -8: k1 = 16 + floor((-2216 + 128) / 256) = 16 - 9
/// = 7; k2 = -8 + floor((-1134 + 128) / 256) = -12; 7 + floor((-1788 + 128) / 256) = 7 - 7 = 0). So
/// with s = -1 (bypass) chi = 12 11 10 8 7 5 3 2 0 -2 -3 -5 -7 -8 -10 -11 -12 and with s = +1
/// (stable) the same values with the opposite sign: -12 ... 12, phi = 0. In stable mode the line 1
/// continues the sign of line 0 (-8 -> -12, 8 -> 12). Stable header, W = 1, user data 0x5A: as in
/// the NZ = 2 case with flip mode 1; the pair of region 0 is E = 2 * 0 + (1 - (-1)) / 2 = 1 =
/// 000000001 and the pair of regions 1 to 16 is E = -48 + 1 = -47
/// -> 512 - 47 = 465 = 111010001; the third piece (table 5-5) has NZ - 1 = 1 flip of the last
/// region: true = 1. 32 + 40 + 24 + 17 * 25 + 1 = 522 bits, padding 6 (528).
inline Cube flip_cube() {
    return make_cube(2, [](Size z, Size x, Size y) {
        const Int xi = static_cast<Int>(x);
        return z == 0 ? 92 + xi : (y == 0 ? 108 - xi : 116 - 2 * xi);
    });
}
inline std::string flip_run() {
    std::string s;
    const Cube image = flip_cube();
    for (const FlipMode mode : {FlipMode::Bypass, FlipMode::Stable}) {
        Params p = pot_params(2);
        p.user_data = 0x5A;
        p.flip_mode = mode;
        const reference::EncodeResult &r = must(reference::encode_cube(p, image));
        const std::expected<Cube, std::string> back =
            reference::decode_cube(p, r.headers, r.downshifted);
        s += mode == FlipMode::Bypass ? "bypass\n" : "stable\n";
        s += "band 0 line 0: " + join(line_of(r.downshifted, 0, 0)) + "\n";
        s += "band 0 line 1: " + join(line_of(r.downshifted, 1, 0)) + "\n";
        s += "band 0 line 16: " + join(line_of(r.downshifted, 16, 0)) + "\n";
        s += "band 1 line 1: " + join(line_of(r.downshifted, 1, 1)) + "\n";
        s += std::string("decode: ") + (back ? same(*back, image) : back.error().c_str()) + "\n";
        s += "header bits: " + std::to_string(r.headers[0].size()) + "\n";
        if (mode == FlipMode::Stable) {
            s += r.headers[0];
        }
    }
    return s;
}
inline std::string flip_want() {
    return "bypass\n"
           "band 0 line 0: -8 -7 -6 -5 -4 -3 -2 -1 0 1 2 3 4 5 6 7 8\n"
           "band 0 line 1: 12 11 10 8 7 5 3 2 0 -2 -3 -5 -7 -8 -10 -11 -12\n"
           "band 0 line 16: 12 11 10 8 7 5 3 2 0 -2 -3 -5 -7 -8 -10 -11 -12\n"
           "band 1 line 1: 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n"
           "decode: same\n"
           "header bits: 528\n"
           "stable\n"
           "band 0 line 0: -8 -7 -6 -5 -4 -3 -2 -1 0 1 2 3 4 5 6 7 8\n"
           "band 0 line 1: -12 -11 -10 -8 -7 -5 -3 -2 0 2 3 5 7 8 10 11 12\n"
           "band 0 line 16: -12 -11 -10 -8 -7 -5 -3 -2 0 2 3 5 7 8 10 11 12\n"
           "band 1 line 1: 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n"
           "decode: same\n"
           "header bits: 528\n" +
           std::string("01011010"
                       "0000000000000001"
                       "1"
                       "1"
                       "1"
                       "00000") +
           "0000000000000010"
           "0000"
           "0000"
           "0"
           "000"
           "1000"
           "001"
           "000"
           "10" +
           "0000000000010001"
           "000"
           "000"
           "1"
           "0" +
           std::string("01100100"
                       "01100100"
                       "000000001") +
           repeat("01100100"
                  "01100100"
                  "111010001",
                  16) +
           "1" + "000000";
}

/// A POT image with a signed input, an upshift and a downshift: bit depth 6 signed, U = 2, D = 1
/// (U - D = 1 <= 5), NZ = 2, stable mode. Band 0 is the constant -3 and band 1 the constant 5.
/// I-up = 4 I: -12 and 20 (equation 11). The means are m = -12 and 20; they are written with the
/// bit depth 6 + 2 = 8 as two's complement for a signed image: -12 -> 256 - 12 = 244 = 11110100,
/// and 20 = 00010100. After the mean subtraction both sequences are zeros, so every operation has
/// B = -1, C = 127 (cov = 0, var x >= var y): E = 255 = 011111111, and the outputs are zeros;
/// T = 0 and T-down = [0 / 2] = 0. All the regions are alike, so no flip changes: flip = false for
/// the last region: the third piece is a single 0.
/// Header: Mandatory Metadata with user data 0 and the flags 111; Setup Metadata: NTZ 2, U = 2 =
/// 0010, D = 1 = 0001, sample type 1, 000, bit depth 6 = 0110, W = 001, 000, transform 10; first
/// piece: 17 regions, 000, 000, stable 1, 0; 17 regions of 8 + 8 + 9 bits; the third piece 0. 32 +
/// 40 + 24
/// + 425 + 1 = 522; padding 6.
inline std::string pot_signed_run() {
    Params p = pot_params(2);
    p.user_data = 0;
    p.is_signed = true;
    p.bit_depth = 6;
    p.upshift = 2;
    p.downshift = 1;
    p.flip_mode = FlipMode::Stable;
    const Cube image = make_cube(2, [](Size z, Size, Size) { return z == 0 ? -3 : 5; });
    const reference::EncodeResult &r = must(reference::encode_cube(p, image));
    const std::expected<Cube, std::string> back =
        reference::decode_cube(p, r.headers, r.downshifted);
    bool zero = true;
    for (const Int v : r.downshifted.v) {
        zero = zero && v == 0;
    }
    const Cube expect_up = make_cube(2, [](Size z, Size, Size) { return z == 0 ? -12 : 20; });
    return std::string("I-up: ") + same(r.upshifted, expect_up) +
           "\nT-down all zero: " + (zero ? "yes" : "no") +
           "\nheader bits: " + std::to_string(r.headers[0].size()) + "\n" + r.headers[0] +
           "\ndecode keeps the samples: " +
           (back ? (*back == image ? "yes" : "no") : back.error().c_str());
}
inline std::string pot_signed_want() {
    return "I-up: same\n"
           "T-down all zero: yes\n"
           "header bits: 528\n" +
           std::string("00000000"
                       "0000000000000001"
                       "1"
                       "1"
                       "1"
                       "00000") +
           "0000000000000010"
           "0010"
           "0001"
           "1"
           "000"
           "0110"
           "001"
           "000"
           "10" +
           "0000000000010001"
           "000"
           "000"
           "1"
           "0" +
           repeat("11110100"
                  "00010100"
                  "011111111",
                  17) +
           "0" + "000000" + "\ndecode keeps the samples: yes";
}

// ---- Section 4.6: the AAT
// ---------------------------------------------------------------------------

/// @param[in] second the affine operation of the regions after the first, or empty for the same
/// operation in every region.
/// @return the parameters of the AAT cases: 17 x 17, signed 8-bit, NZ = 3, NTZ = 2, psi = 2, F = 8
/// (3 regions of 8, 8 and 1 lines), W = 2, user data 0x3C.
inline Params aat_params(const AffineOp &first, const AffineOp &second) {
    Params p;
    p.transform = Transform::Aat;
    p.nz = 3;
    p.ntz = 2;
    p.psi = 2;
    p.is_signed = true;
    p.region_height = 8;
    p.word_bytes = 2;
    p.user_data = 0x3C;
    p.affine = {first, second, second};
    return p;
}

/// The AAT of an image whose every sample vector is X = (5, -3, 7) (signed 8-bit samples), with
/// psi = 2, V = (0, 1, -1), Q = ((1, 2, 3), (4, 5, 6)). Equation 86: X + V = (5, -2, 6).
/// Output 0: terms q / 4 * (x + v) = 1/4 * 5 = 1.25 -> [1.25] = 1; 2/4 * (-2) = -1 -> -1;
/// 3/4 * 6 = 4.5 -> [4.5] = ceil(4.5 - 0.5) = 4 (a tie goes toward zero); sum = 4.
/// Output 1: 4/4 * 5 = 5; 5/4 * (-2) = -2.5 -> [-2.5] = floor(-2.5 + 0.5) = -2; 6/4 * 6 = 9; sum
/// = 12. So T = (4, 12) with the rounding of each term. If the sum were rounded once (the other
/// interpretation): (5 - 4 + 18) / 4 = 4.75 -> 5 and (20 - 10 + 36) / 4 = 11.5 -> [11.5]
/// = 11. Header, F = 8: K = 8 * 3 * 16 / (8 * 3) = 16, regions = ceil(17 / 8) = 3, K' = (3 - 1) mod
/// 16 + 1 = 3; the three regions have the same (Q, V): Repeat = 1, one instance. W = 2: 16-bit
/// words. Mandatory Metadata (user data 0x3C = 00111100, R' = 1, flags 111). Setup Metadata: NTZ 2,
/// U = D = 0, sample type 1, 000, bit depth 8 = 1000, W = 2 = 010, 000, transform AAT = 11. First
/// piece (table 5-6): 3 regions = 0000000000000011, log2(8) = 011, psi = 00010, input Z size NZ = 3
/// = 0000000000000011, repeat 1, 0000000. Instance (table 5-7): 000, vector bit depth: V = (0, 1,
/// -1) needs 2 bits (-2 .. 1) = 00010, 000, matrix bit depth: Q = 1 .. 6 needs 4 bits (-8 .. 7) =
/// 00100; V in 2 bits: 00 01 11; Q in 4 bits: 0001 0010 0011 0100 0101 0110. 32 + 40 + 48 + 46 =
/// 166 bits; padding to 176 (a multiple of 16): 10 zeros.
inline std::string aat_header_want() {
    return "00111100"
           "0000000000000001"
           "1"
           "1"
           "1"
           "00000"
           "0000000000000010"
           "0000"
           "0000"
           "1"
           "000"
           "1000"
           "010"
           "000"
           "11"
           "0000000000000011"
           "011"
           "00010"
           "0000000000000011"
           "1"
           "0000000"
           "000"
           "00010"
           "000"
           "00100"
           "000111"
           "000100100011010001010110"
           "0000000000";
}
inline AffineOp aat_first() { return AffineOp{{1, 2, 3, 4, 5, 6}, {0, 1, -1}}; }
inline std::string aat_run() {
    const Params p = aat_params(aat_first(), aat_first());
    const Cube image =
        make_cube(3, [](Size z, Size, Size) { return z == 0 ? 5 : (z == 1 ? -3 : 7); });
    const reference::EncodeResult &r = must(reference::encode_cube(p, image));
    ReadingSwitches alt;
    alt.aat_rounding = reference::AatRounding::AfterSum;
    const reference::EncodeResult &r2 = must(reference::encode_cube(p, image, alt));
    const std::expected<Cube, std::string> back =
        reference::decode_cube(p, r.headers, r.downshifted);
    return "T pixel: " + std::to_string(r.downshifted.at(0, 0, 0)) + " " +
           std::to_string(r.downshifted.at(0, 0, 1)) + " bands " +
           std::to_string(r.downshifted.nz) +
           "\nafter-sum reading: " + std::to_string(r2.downshifted.at(16, 16, 0)) + " " +
           std::to_string(r2.downshifted.at(16, 16, 1)) +
           "\nheader bits: " + std::to_string(r.headers[0].size()) + "\n" + r.headers[0] +
           "\ninverse: " + (back ? "decoded" : back.error().c_str());
}
inline std::string aat_want() {
    return "T pixel: 4 12 bands 2\n"
           "after-sum reading: 5 11\n"
           "header bits: 176\n" +
           aat_header_want() +
           "\ninverse: 4.6.3.4: the inverse of the affine transform is user-defined";
}

/// The AAT side information when the regions differ (Repeat = 0): region 0 has the operation above,
/// the regions 1 and 2 have V = (0, 0, 0) and Q = ((1, 0, 0), (0, 1, 0)). The first piece is the
/// same but for Repeat = 0; the second piece has 3 instances. Instance of region 1: 000, vector bit
/// depth 1 (the value 0 fits in one bit) = 00001, 000, matrix bit depth: the value 1 needs 2 bits
/// (-2 .. 1) = 00010; V: 0 0 0; Q in 2 bits: 01 00 00 00 01 00. That is 16 + 3 + 12 = 31 bits.
/// Total 32
/// + 40 + 48 + 46 + 2 * 31 = 228; padding to 240: 12 zeros. Also the Scaling Factor field with
/// psi = 32: refused, or written as 00000 with the other interpretation.
inline std::string aat_repeat0_run() {
    const AffineOp second{{1, 0, 0, 0, 1, 0}, {0, 0, 0}};
    const Params p = aat_params(aat_first(), second);
    const Cube image =
        make_cube(3, [](Size z, Size, Size) { return z == 0 ? 5 : (z == 1 ? -3 : 7); });
    const reference::EncodeResult &r = must(reference::encode_cube(p, image));
    Params p32 = aat_params(aat_first(), aat_first());
    p32.psi = 32;
    const std::expected<reference::EncodeResult, std::string> refused =
        reference::encode_cube(p32, image);
    ReadingSwitches modulo;
    modulo.psi_header = reference::PsiHeader::WriteModulo;
    const std::expected<reference::EncodeResult, std::string> written =
        reference::encode_cube(p32, image, modulo);
    return "header bits: " + std::to_string(r.headers[0].size()) + "\n" + r.headers[0] +
           "\npsi 32: " + (refused ? "written" : refused.error()) + "\npsi 32 modulo: " +
           (written ? written->headers[0].substr(72 + 19, 5) : written.error());
}
inline std::string aat_repeat0_want() {
    return "header bits: 240\n"
           "00111100"
           "0000000000000001"
           "1"
           "1"
           "1"
           "00000"
           "0000000000000010"
           "0000"
           "0000"
           "1"
           "000"
           "1000"
           "010"
           "000"
           "11"
           "0000000000000011"
           "011"
           "00010"
           "0000000000000011"
           "0"
           "0000000"
           "000"
           "00010"
           "000"
           "00100"
           "000111"
           "000100100011010001010110"
           "000"
           "00001"
           "000"
           "00010"
           "000"
           "010000000100"
           "000"
           "00001"
           "000"
           "00010"
           "000"
           "010000000100"
           "000000000000"
           "\npsi 32: table 5-6: the Scaling Factor field has 5 bits and cannot hold 32\n"
           "psi 32 modulo: 00000";
}

// ---- Section 5: layout and headers
// ----------------------------------------------------------------

/// @param[in] nx N_X.
/// @param[in] ny N_Y.
/// @param[in] s_prime S'.
/// @param[in] r R.
/// @param[in] f F (POT).
/// @return the layout as text.
inline std::string layout_text(Size nx, Size ny, Int s_prime, Int r, int f) {
    Params p;
    p.nx = nx;
    p.ny = ny;
    p.s_prime = s_prime;
    p.r_segments = r;
    p.transform = Transform::Pot;
    p.nz = 2;
    p.region_height = f;
    const std::string bad = reference::check_params(p);
    if (!bad.empty()) {
        return "refused: " + bad;
    }
    const reference::Layout l = reference::make_layout(p);
    return "bx=" + std::to_string(l.blocks_x) + " by=" + std::to_string(l.blocks_y) +
           " segs=" + std::to_string(l.segments) + " colls=" + std::to_string(l.collections) +
           " R'=" + std::to_string(l.last_segments) + " S_last=" + std::to_string(l.last_blocks) +
           " regions=" + std::to_string(l.regions) + " K=" + std::to_string(l.k) +
           " K'=" + std::to_string(l.k_last);
}

/// Equations 91 to 96, by hand.
/// N_X = 17, N_Y = 130, S' = 16, R = 3, F = 8: ceil(17/8) = 3 blocks across, ceil(130/8) = 17 block
/// rows, 51 blocks; ceil(51/16) = 4 segments per band; ceil(4/3) = 2 collections; R' = ((4 - 1) mod
/// 3) + 1 = 1; the last segment has S = ((51 - 1) mod 16) + 1 = 3 blocks (94); (S' R) mod 3 =
/// 48 mod 3 = 0 (92). Regions: ceil(130/8) = 17; K = 8 * 3 * 16 / (8 * 3) = 16 (95); K' = ((17 - 1)
/// mod 16) + 1 = 1 (96).
/// N_X = N_Y = 64, S' = 16, R = 1, F = 4: 8 x 8 = 64 blocks, 4 segments, 4 collections, R' = 1, S =
/// 16; (16 * 1) mod 8 = 0; regions 16; K = 8 * 16 / (4 * 8) = 4; K' = ((16 - 1) mod 4) + 1 = 4.
/// N_X = 100, N_Y = 40, S' = 16, R = 13, F = 16: 13 x 5 = 65 blocks, ceil(65/16) = 5 segments, 1
/// collection, R' = ((5 - 1) mod 13) + 1 = 5, S = ((65 - 1) mod 16) + 1 = 1; (16 * 13) mod 13 = 0;
/// F = 16: 8 * 13 * 16 / 13 = 128 and 128 mod 16 = 0 (93); regions ceil(40/16) = 3; K = 8 * 13 * 16
/// / (16 * 13) = 8; K' = ((3 - 1) mod 8) + 1 = 3.
inline std::string layout_run() {
    return layout_text(17, 130, 16, 3, 8) + "\n" + layout_text(64, 64, 16, 1, 4) + "\n" +
           layout_text(100, 40, 16, 13, 16);
}
inline std::string layout_want() {
    return "bx=3 by=17 segs=4 colls=2 R'=1 S_last=3 regions=17 K=16 K'=1\n"
           "bx=8 by=8 segs=4 colls=4 R'=1 S_last=16 regions=16 K=4 K'=4\n"
           "bx=13 by=5 segs=5 colls=1 R'=5 S_last=1 regions=3 K=8 K'=3";
}

/// The headers of an image of 17 x 130 samples, one band, with the identity transform, 16-bit
/// unsigned samples, S' = 16, R = 3: two collections (the layout case). Mandatory Metadata
/// (table 5-1) of the first collection: user data 0, R = 3 = 0000000000000011, First 1, Last 0,
/// Setup flag 1, 00000; of the second: R' = 1, First 0, Last 1, Setup 1. Setup Metadata: NTZ 1, U
/// 0, D 0, sample type 0, 000, bit depth 16 mod 16 = 0000, W, 000, transform 00. W = 8 (64-bit
/// words): W mod 8 = 000; each header is 32 + 40 = 72 bits, 8 W = 64, so the padding is 56 bits
/// (128 bits in all). W = 3, no Setup Metadata (flag 0): 32 bits, words of 24 bits: padding 16 (48
/// bits). W = 5, Setup Metadata only in the first collection: W = 101; 72 bits in words of 40:
/// padding 8 (80 bits); the second header has 32 bits: padding 8 (40 bits).
inline std::string headers_run() {
    Params p;
    p.ny = 130;
    p.bit_depth = 16;
    p.transform = Transform::Identity;
    const Cube image(17, 130, 1);
    std::string s;
    for (const auto &[w, policy] : {std::pair<int, SetupPolicy>{8, SetupPolicy::Always},
                                    std::pair<int, SetupPolicy>{3, SetupPolicy::Never},
                                    std::pair<int, SetupPolicy>{5, SetupPolicy::FirstOnly}}) {
        p.word_bytes = w;
        p.setup = policy;
        const reference::EncodeResult &r = must(reference::encode_cube(p, image));
        const std::expected<Cube, std::string> back =
            reference::decode_cube(p, r.headers, r.downshifted);
        s += "W=" + std::to_string(w) + " headers " + std::to_string(r.headers.size()) +
             " decode " + (back ? same(*back, image) : back.error().c_str()) + "\n";
        for (const Bits &h : r.headers) {
            s += std::to_string(h.size()) + " " + h + "\n";
        }
    }
    return s;
}
inline std::string headers_want() {
    const std::string mand0 = "00000000"
                              "0000000000000011"
                              "1"
                              "0";
    const std::string mand1 = "00000000"
                              "0000000000000001"
                              "0"
                              "1";
    return "W=8 headers 2 decode same\n"
           "128 " +
           mand0 +
           "1"
           "00000"
           "0000000000000001"
           "0000"
           "0000"
           "0"
           "000"
           "0000"
           "000"
           "000"
           "00" +
           repeat("0", 56) +
           "\n"
           "128 " +
           mand1 +
           "1"
           "00000"
           "0000000000000001"
           "0000"
           "0000"
           "0"
           "000"
           "0000"
           "000"
           "000"
           "00" +
           repeat("0", 56) +
           "\n"
           "W=3 headers 2 decode same\n"
           "48 " +
           mand0 +
           "0"
           "00000" +
           repeat("0", 16) +
           "\n"
           "48 " +
           mand1 +
           "0"
           "00000" +
           repeat("0", 16) +
           "\n"
           "W=5 headers 2 decode same\n"
           "80 " +
           mand0 +
           "1"
           "00000"
           "0000000000000001"
           "0000"
           "0000"
           "0"
           "000"
           "0000"
           "101"
           "000"
           "00" +
           repeat("0", 8) +
           "\n"
           "40 " +
           mand1 +
           "0"
           "00000" +
           repeat("0", 8) + "\n";
}

/// What the model refuses, with the text of the reason.
/// NX = 16: below the minimum of 1.7.2.3.1.3. U = 8, D = 1: U - D = 7 > 5 (3.2.1). R = 2 with
/// NX = 17: (S' R) mod ceil(17/8) = 32 mod 3 = 2 (92). F = 16 with S' = 17, R = 3, NX = 17: 8 R S'
/// / 3 = 136 and 136 mod 16 = 8 (93). A header read back: a reserved bit set (bit 30 of the
/// Mandatory Metadata); a padding bit set; a header cut at 50 bits (the Setup Metadata is not
/// complete); one header given for two collections.
inline std::string refusals_run() {
    std::string s;
    Params p;
    p.nx = 16;
    s += reference::check_params(p) + "\n";
    p = Params{};
    p.upshift = 8;
    p.downshift = 1;
    s += reference::check_params(p) + "\n";
    p = Params{};
    p.r_segments = 2;
    s += reference::check_params(p) + "\n";
    p = Params{};
    p.transform = Transform::Pot;
    p.nz = 2;
    p.region_height = 16;
    p.s_prime = 17;
    s += reference::check_params(p) + "\n";
    p = Params{};
    p.ny = 130;
    p.word_bytes = 8;
    p.bit_depth = 16;
    const Cube image(17, 130, 1);
    const reference::EncodeResult r = must(reference::encode_cube(p, image));
    const auto read_error = [&](const std::vector<Bits> &headers) {
        const std::expected<Cube, std::string> back =
            reference::decode_cube(p, headers, r.downshifted);
        return back ? std::string("decoded") : back.error();
    };
    std::vector<Bits> tampered = r.headers;
    tampered[0][30] = '1';
    s += read_error(tampered) + "\n";
    tampered = r.headers;
    tampered[1][100] = '1';
    s += read_error(tampered) + "\n";
    tampered = r.headers;
    tampered[0].resize(50);
    s += read_error(tampered) + "\n";
    s += read_error({r.headers[0]});
    return s;
}
inline std::string refusals_want() {
    return "1.7.2.3.1.3: NX and NY at least 17, NZ at least 1\n"
           "3.2.1: U and D in 0 to 15 with U - D <= 5\n"
           "5.2.2.3 d (equation 92): (S' R) mod ceil(NX / 8) = 0\n"
           "5.2.2.3 e (equation 93): 8 R S' / ceil(NX / 8) mod F = 0 for F = 16, 32\n"
           "table 5-1: the reserved bits are not zero\n"
           "5.4.5.3: a padding bit is not zero\n"
           "the header ends before its fields do\n"
           "the number of headers is not the number of collections";
}

// ---- Properties of the model itself
// ---------------------------------------------------------------

/// A small deterministic generator of test values (the model needs no quality here).
struct Lcg {
    std::uint64_t state = 0x2545F4914F6CDD1DULL;

    /// @param[in] bound a positive bound.
    /// @return a value in 0 to bound - 1.
    Int next(Int bound) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<Int>((state >> 33) % static_cast<std::uint64_t>(bound));
    }
};

/// For every omega from 9 to 16, every B in {-1, 1}, every C from -2^(omega-2) to 2^(omega-2) - 1
/// and both kinds of operation: the weights exist (no zero divisor, no negative radicand in any of
/// the equations 41 to 49; the model ends the program otherwise), |t| <= 2^(omega-1), p >= 0, and
/// the lifting step inverts on a few values. The count is 4 * (2^8 + 2^9 + ... + 2^15) = 4 *
/// 65280 = 261120.
inline std::string exhaustive_run() {
    Size count = 0;
    for (int omega = 9; omega <= 16; ++omega) {
        for (const int b : {-1, 1}) {
            for (Int c = -(Int{1} << (omega - 2)); c < (Int{1} << (omega - 2)); ++c) {
                const reference::Intermediates q = reference::intermediates(b, c, omega);
                if (q.t > (Int{1} << (omega - 1)) || q.t < -(Int{1} << (omega - 1)) || q.p < 0) {
                    return "intermediate quantity out of range";
                }
                for (const bool balanced : {true, false}) {
                    const reference::Weights w = reference::weights(b, c, omega, balanced);
                    for (const Int v : {-70000, -3, 0, 5, 40000}) {
                        const Int up = reference::lift(v, w.w1, 12345, omega);
                        if (reference::unlift(up, w.w1, 12345, omega) != v) {
                            return "the lifting step does not invert";
                        }
                    }
                    ++count;
                }
            }
        }
    }
    return "weights defined for " + std::to_string(count) + " combinations";
}
inline std::string exhaustive_want() { return "weights defined for 261120 combinations"; }

/// The single-level and five-level IWT invert on random sequences of 1 to 80 samples (3 each,
/// values within +-2^20), and the output has the length of the input: 240 sequences.
inline std::string iwt_property_run() {
    Lcg rng;
    Size count = 0;
    for (Int n = 1; n <= 80; ++n) {
        for (int rep = 0; rep < 3; ++rep) {
            Seq x;
            for (Int i = 0; i < n; ++i) {
                x.push_back(rng.next(2097152) - 1048576);
            }
            const Seq y = reference::iwt5_forward(x);
            if (y.size() != x.size() || reference::iwt5_inverse(y) != x) {
                return "the IWT does not invert at length " + std::to_string(n);
            }
            const reference::LowHigh one = reference::iwt_forward_single(x);
            if (reference::iwt_inverse_single(one.low, one.high) != x) {
                return "the single level does not invert at length " + std::to_string(n);
            }
            ++count;
        }
    }
    return "IWT inverse exact for " + std::to_string(count) + " sequences";
}
inline std::string iwt_property_want() { return "IWT inverse exact for 240 sequences"; }

/// The pairwise operation inverts exactly, with the training parameters it computes itself: omega
/// 9 to 16, balanced and unbalanced, flip false and true, lengths 1 to 6, 3 repetitions each, one
/// with independent sequences, one with correlated ones and one with a constant secondary:
/// 8 * 2 * 2 * 6 * 3 = 576 operations.
inline std::string pairwise_property_run() {
    Lcg rng;
    Size count = 0;
    for (int omega = 9; omega <= 16; ++omega) {
        for (const bool balanced : {true, false}) {
            for (const bool flip : {false, true}) {
                for (Int n = 1; n <= 6; ++n) {
                    for (int rep = 0; rep < 3; ++rep) {
                        Seq x;
                        Seq y;
                        for (Int i = 0; i < n; ++i) {
                            const Int a = rng.next(4001) - 2000;
                            x.push_back(a);
                            y.push_back(rep == 0 ? rng.next(4001) - 2000
                                                 : (rep == 1 ? 2 * a + rng.next(21) - 10 : 7));
                        }
                        const reference::PairOutput out =
                            reference::pairwise_forward(x, y, balanced, flip, omega);
                        const reference::PairOutput back = reference::pairwise_inverse(
                            out.principal, out.detail, out.train, balanced, flip, omega);
                        if (back.principal != x || back.detail != y ||
                            out.train.c < -(Int{1} << (omega - 2)) ||
                            out.train.c > (Int{1} << (omega - 2)) - 1) {
                            return "the pairwise operation does not invert";
                        }
                        ++count;
                    }
                }
            }
        }
    }
    return "pairwise inverse exact for " + std::to_string(count) + " operations";
}
inline std::string pairwise_property_want() { return "pairwise inverse exact for 576 operations"; }

/// The whole chain inverts: identity, IWT and POT (omega 9, 12, 16; F 1, 2, 8; both flip modes), NZ
/// in {1, 2, 3, 4, 5, 7, 9}, unsigned and signed 8-bit samples, U = 3, D = 0, an image of 17 x 20
/// samples per band with random content; the headers are written and read back on the way.
/// Count: identity 7 * 2, IWT 7 * 2, POT 7 * 2 * 3 * 3 * 2 = 252: 280 images.
inline std::string codec_property_run() {
    Lcg rng;
    Size count = 0;
    for (const Size nz : {1U, 2U, 3U, 4U, 5U, 7U, 9U}) {
        for (const bool is_signed : {false, true}) {
            std::vector<Params> list;
            Params base;
            base.ny = 20;
            base.nz = nz;
            base.is_signed = is_signed;
            base.upshift = 3;
            base.user_data = static_cast<int>(rng.next(256));
            base.transform = Transform::Identity;
            list.push_back(base);
            base.transform = Transform::Iwt;
            list.push_back(base);
            base.transform = Transform::Pot;
            for (const int omega : {9, 12, 16}) {
                for (const int f : {1, 2, 8}) {
                    for (const FlipMode mode : {FlipMode::Bypass, FlipMode::Stable}) {
                        base.omega = omega;
                        base.region_height = f;
                        base.flip_mode = mode;
                        list.push_back(base);
                    }
                }
            }
            for (const Params &p : list) {
                Cube image(p.nx, p.ny, p.nz);
                for (Int &v : image.v) {
                    v = rng.next(256) - (is_signed ? 128 : 0);
                }
                const std::expected<reference::EncodeResult, std::string> r =
                    reference::encode_cube(p, image);
                if (!r) {
                    return "encoder refused: " + r.error();
                }
                const std::expected<Cube, std::string> back =
                    reference::decode_cube(p, r->headers, r->downshifted);
                if (!back || !(*back == image)) {
                    return "the chain does not invert: " +
                           (back ? std::string("different") : back.error());
                }
                ++count;
            }
        }
    }
    return "chain inverse exact for " + std::to_string(count) + " images";
}
inline std::string codec_property_want() { return "chain inverse exact for 280 images"; }

/// Equations 91 to 97 agree with each other: for many valid combinations of N_X, N_Y, S', R and F,
/// the number of collections counted from the segments equals the one counted from the regions,
/// (collections - 1) R + R' = segments per band, (collections - 1) K + K' = regions, and every
/// region has a collection index below the count.
inline std::string layout_property_run() {
    Size checked = 0;
    for (const Size nx : {17U, 24U, 64U, 100U, 129U, 200U}) {
        for (const Size ny : {17U, 33U, 64U, 130U, 257U, 1000U}) {
            for (const Int s_prime : {16, 17, 32, 48, 100}) {
                for (const Int r : {1, 2, 3, 4, 5, 6, 8, 13, 17, 25}) {
                    for (const int f : {1, 2, 4, 8, 16, 32}) {
                        Params p;
                        p.nx = nx;
                        p.ny = ny;
                        p.s_prime = s_prime;
                        p.r_segments = r;
                        p.transform = Transform::Pot;
                        p.nz = 2;
                        p.region_height = f;
                        if (!reference::check_params(p).empty()) {
                            continue;
                        }
                        const reference::Layout l = reference::make_layout(p);
                        const Size by_regions = (l.regions + l.k - 1) / l.k;
                        const bool ok =
                            by_regions == l.collections &&
                            (l.collections - 1) * reference::to_size(r) + l.last_segments ==
                                l.segments &&
                            (l.collections - 1) * l.k + l.k_last == l.regions;
                        if (!ok) {
                            return "layout equations disagree at " +
                                   layout_text(nx, ny, s_prime, r, f);
                        }
                        ++checked;
                    }
                }
            }
        }
    }
    return checked > 100 ? "layout equations agree" : "too few combinations";
}
inline std::string layout_property_want() { return "layout equations agree"; }

// ---- The list of cases
// -----------------------------------------------------------------------------

inline std::string iwt_pairwise_run();
inline std::string iwt_pairwise_want();
inline std::string chain_layout_run();
inline std::string chain_layout_want();

/// @return the cases, in the order of the case number of the input.
inline const std::array<Case, 20> &cases() {
    static const std::array<Case, 20> list = {{
        {"shift", &shift_run, &shift_want},
        {"identity", &identity_run, &identity_want},
        {"iwt", &iwt_run, &iwt_want},
        {"pairwise_weights", &weights_run, &weights_want},
        {"pairwise_training", &training_run, &training_want},
        {"pairwise_lifting", &lifting_run, &lifting_want},
        {"multilevel_plans", &plans_run, &plans_want},
        {"pot_nz2", &pot_nz2_run, &pot_nz2_want},
        {"pot_nz3", &pot_nz3_run, &pot_nz3_want},
        {"pot_nz5", &pot_nz5_run, &pot_nz5_want},
        {"pot_flip_modes", &flip_run, &flip_want},
        {"pot_signed_upshift", &pot_signed_run, &pot_signed_want},
        {"aat", &aat_run, &aat_want},
        {"aat_regions_psi", &aat_repeat0_run, &aat_repeat0_want},
        {"layout", &layout_run, &layout_want},
        {"headers_padding", &headers_run, &headers_want},
        {"refusals", &refusals_run, &refusals_want},
        {"property_weights", &exhaustive_run, &exhaustive_want},
        {"property_iwt_pairwise", &iwt_pairwise_run, &iwt_pairwise_want},
        {"property_chain_layout", &chain_layout_run, &chain_layout_want},
    }};
    return list;
}

/// Two properties in one case each, so that the list stays short.
inline std::string iwt_pairwise_run() {
    return iwt_property_run() + "\n" + pairwise_property_run();
}
inline std::string iwt_pairwise_want() {
    return iwt_property_want() + "\n" + pairwise_property_want();
}
inline std::string chain_layout_run() {
    return codec_property_run() + "\n" + layout_property_run();
}
inline std::string chain_layout_want() {
    return codec_property_want() + "\n" + layout_property_want();
}

} // namespace selftest

/// The output of fuzz_reference_selftest for an input: the name of the case selected by the first
/// byte and the text the model produced for it. The program ends if that text is not the one
/// derived by hand.
///
/// @param[in] bytes the input of the harness.
/// @return the name, a line feed, the text and a line feed.
inline std::string reference_selftest_output(std::span<const std::uint8_t> bytes) {
    const auto &list = selftest::cases();
    const selftest::Case &c = list[inputfmt::reference_selftest::case_number(bytes) % list.size()];
    const std::string got = c.run();
    const std::string want = c.want();
    if (got != want) {
        static_cast<void>(std::fprintf(
            stderr, "case %s differs from the hand-worked result\n got: %s\n want: %s\n", c.name,
            got.c_str(), want.c_str()));
        std::abort();
    }
    return std::string(c.name) + "\n" + got + "\n";
}

} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_OUTPUT_REFERENCE_SELFTEST_HPP
