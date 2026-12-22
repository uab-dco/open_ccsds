// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of fuzz_reference_selftest: the hand-worked cases of the independent reference
// model of CCSDS 121.0-B-3 (fuzz/reference/). Every expected output below is
// derived by hand from the text of the Blue Book (121.0-B-3: tables 3-1, 3-2 and 5-1, equations
// of 3.4.1 and 4.4, sections 3.5 to 3.7 and 5.2) and the worked example of the Green Book
// (120.0-G-4, 3.3.3, figure 3-4); the derivation is in the comment above each case. None of it
// is computed by the code under test. The line format is that of fuzz/reference/selftest.hpp:
// "<option> <ID>.<reference>.<codewords>.<split bits>" per CDS, then "total <bits>".
//
// Notation of the derivations: delta is the preprocessed sample, c the number of coded values (J
// or J-1), L_k the length of option k: id + [n] + sum(floor(delta/2^k) + 1) + c*k, with [n] the
// reference sample when there is one; L_SE = id + [n] + sum(gamma_j + 1); L_NC = id + [n] + c*n.
//
// Usage: ccsds121x0b3_gen_reference_samples <sample dir> <inventory file>
// for the repository: ccsds121x0b3/sample and any path for the inventory file (its text names
// fuzz/format_*.hpp for the input formats, which is true of the other generators; the format of
// this harness is at the top of fuzz/reference/selftest.hpp, so the file is not kept).
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/reference/selftest.hpp"
#include "gen_expected.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace {

using ref121::Case;
using ref121::Params;
using ref121::Preprocessor;
using Samples = std::vector<std::int64_t>;

constexpr const char *kHarness = "fuzz_reference_selftest";

/// @return parameters.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): n, J and r, as everywhere
Params params_of(unsigned n, unsigned j, unsigned r, bool is_signed, Preprocessor pre, bool restricted) {
    Params p;
    p.n = n;
    p.j = j;
    p.r = r;
    p.is_signed = is_signed;
    p.pre = pre;
    p.restricted = restricted;
    return p;
}

/// @param[in] count how many times.
/// @param[in] text a text.
/// @return the text repeated.
std::string rep(unsigned count, const std::string &text) {
    std::string out;
    for (unsigned i = 0; i < count; ++i) {
        out += text;
    }
    return out;
}

/// @param[in] value a number.
/// @param[in] count how many times.
/// @return the vector of count copies of value.
Samples fill(std::int64_t value, std::size_t count) {
    Samples out(count, value);
    return out;
}

/// @param[in] a samples.
/// @param[in] b samples.
/// @return a followed by b.
Samples cat(Samples a, const Samples &b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

/// Adds a case with an expected output.
void worked(gen121::Cases &cases, const std::string &folder, const std::string &description,
            const Params &p, const Samples &samples, const std::string &expected) {
    cases.add_worked(kHarness, folder, description, ref121::case_bytes(Case{.params = p, .samples = samples}), expected);
}

constexpr Preprocessor kAbsent = Preprocessor::Absent;
constexpr Preprocessor kBypass = Preprocessor::Bypass;
constexpr Preprocessor kUnitDelay = Preprocessor::UnitDelay;

/// The worked example of the Green Book and the ID/option cases.
void add_option_cases(gen121::Cases &cases) {
    // Green Book 3.3.3: 8-bit samples 101 101 100 101 99 101 223 100 (J = 8, unit delay, r = 1,
    // basic set: table 5-1 column n <= 8: ZB 0000, SE 0001, FS 001, k=1..5 010..110, NC 111).
    // Reference x1 = 101 = 01100101. Mapper (4.4), predicted value = previous sample:
    //   101 after 101: D = 0,  d = 0;   100 after 101: D = -1, theta = 101, d = 2*1-1 = 1;
    //   101 after 100: D = 1,  d = 2;   99 after 101: D = -2, d = 3;
    //   101 after 99: D = 2,   d = 4;   223 after 101: theta = min(101, 154) = 101, D = 122 > theta,
    //   d = 101 + 122 = 223;   100 after 223: theta = min(223, 32) = 32, D = -123, d = 32 + 123 = 155.
    // So delta_2..8 = 0 1 2 3 4 223 155 (c = 7). Lengths (id + 8 + ...):
    //   FS 3+8+395 = 406; k1 3+8+(192+7)+7 = 217; k2 3+8+(94+7)+14 = 126; k3 3+8+(46+7)+21 = 85;
    //   k4 3+8+(22+7)+28 = 68; k5 3+8+(10+7)+35 = 63; NC 3+8+56 = 67; SE: the pair (223,155)
    //   has gamma = 378*379/2 + 155 = 71786, far larger. The minimum is k=5, ID 110.
    //   floor(delta/32) = 0 0 0 0 0 6 4: FS codewords 1 1 1 1 1 0000001 00001 (17 bits).
    //   Split bits, 5 LSBs: 00000 00001 00010 00011 00100 11111 (223 = 11011111) 11011 (155 = 10011011).
    worked(cases, "green_book", "Green Book 3.3.3 example block, k=5 wins",
           params_of(8, 8, 1, false, kUnitDelay, false), {101, 101, 100, 101, 99, 101, 223, 100},
           "K5 110.01100101.11111000000100001.00000000010001000011001001111111011\ntotal 63\n");

    // Green Book figure 3-4: 200 blocks of constant data after the unit-delay predictor, r = 200:
    // segments of 64, 64, 64 and 8 blocks, each ending in ROS; the first CDS carries the
    // reference x1 = 77 = 01001101. Each segment is all zeros, the run reaches its end and has
    // five or more blocks: ROS 00001. Zero-Block ID is 0000 (n = 8).
    // Bits: (4 + 8 + 5) + 3 * (4 + 5) = 44.
    worked(cases, "green_book", "Green Book figure 3-4: 200 constant blocks, four ROS",
           params_of(8, 8, 200, false, kUnitDelay, false), fill(77, 1600),
           "ZB 0000.01001101.00001\nZB 0000.00001\nZB 0000.00001\nZB 0000.00001\ntotal 44\n");

    // Second extension with a reference sample (3.4.1, 5.2.6). n = 8, J = 8, unit delay.
    // x = 10 10 11 11 10 10 10 10: ref 10 = 00001010; delta_2..8 = 0 2 0 1 0 0 0 (11 after 10:
    // D = 1, d = 2; 10 after 11: D = -1, d = 1). With delta_1 = 0 the pairs are (0,0) (2,0) (1,0)
    // (0,0): gamma = 0, 2*3/2 + 0 = 3, 1*2/2 + 0 = 1, 0. L_SE = 4 + 8 + (1+4+2+1) = 20;
    // L_FS = 3 + 8 + 10 = 21; L_k1 = 3 + 8 + 8 + 7 = 26; L_NC = 67. SE wins; codewords 1 0001 01 1.
    worked(cases, "reference", "second extension in a block with reference",
           params_of(8, 8, 1, false, kUnitDelay, false), {10, 10, 11, 11, 10, 10, 10, 10},
           "SE 0001.00001010.10001011\ntotal 20\n");

    // Padding (2.2): five samples 1 2 3 4 5 become 1 2 3 4 5 5 5 5 (padded deltas are zero).
    // ref 1 = 00000001; delta_2..5 = 2 2 2 2 (each Delta = +1 with theta = previous sample, so
    // d = 2), delta_6..8 = 0. L_FS = 3 + 8 + (4*3 + 3) = 26; L_k1 = 3 + 8 + 11 + 7 = 29;
    // L_k2 = 3 + 8 + 7 + 14 = 32; L_SE = 4 + 8 + (6 + 13 + 4 + 1) = 36 (pairs (0,2) (2,2) (2,0) (0,0));
    // L_NC = 67. FS wins: 001 001 001 001 111.
    worked(cases, "padding", "five samples padded to a block by repeating the last one",
           params_of(8, 8, 1, false, kUnitDelay, false), {1, 2, 3, 4, 5},
           "FS 001.00000001.001001001001111\ntotal 26\n");

    // Option k=29 and the 6-bit Zero-Block column (n = 32, table 5-1 last column; NC 11111,
    // k=29 11110). No preprocessor, J = 8: delta = x = 4294967295 4294967294 0 0 0 0 0 0.
    // L_k29 = 5 + (8 + 8 + 6) + 8*29 = 259 (floor(delta/2^29) = 7 for both large values);
    // L_k28 = 5 + (16+16+6) + 224 = 267; L_NC = 5 + 256 = 261; k29 wins by two bits.
    // FS codewords: 7 -> 00000001 twice, then six 1. Split bits: 29 ones, 28 ones and a zero
    // (4294967294 ends in 0), then six times 29 zeros.
    worked(cases, "extremes", "n = 32, k=29 wins over no-compression by two bits",
           params_of(32, 8, 1, false, kAbsent, false), {4294967295LL, 4294967294LL, 0, 0, 0, 0, 0, 0},
           "K29 11110.0000000100000001111111." + rep(29, "1") + rep(28, "1") + "0" + rep(6 * 29, "0") +
               "\ntotal 259\n");

    // 16-bit column and a reference sample in no-compression (table 5-1: NC 1111). n = 16, unit
    // delay, J = 8, x = 1000 65535 0 65535 0 65535 0 65535. ref 1000 = 0000001111101000.
    // 65535 after 1000: theta = min(1000, 64535) = 1000, D = 64535 > theta, d = 1000 + 64535 = 65535;
    // 0 after 65535: theta = min(65535, 0) = 0, D = -65535, d = 0 + 65535; likewise for all: delta
    // = 65535 x 7. L_NC = 4 + 16 + 112 = 132; L_k13 = 4 + 16 + (7*8 + 7) + 91 = 167. NC wins.
    worked(cases, "reference", "16-bit samples, no-compression with a reference",
           params_of(16, 8, 1, false, kUnitDelay, false), {1000, 65535, 0, 65535, 0, 65535, 0, 65535},
           "NC 1111.0000001111101000." + rep(7, "1111111111111111") + "\ntotal 132\n");
}

/// Reference samples in the wide columns of table 5-1, and several intervals.
void add_reference_cases(gen121::Cases &cases) {
    // n = 20 (table 5-1 last column, Zero-Block ID 000000), unit delay, constant 5: reference
    // 5 as 20 bits, all deltas zero, one block of one segment: count 1 = 1. Bits 6 + 20 + 1 = 27.
    worked(cases, "reference", "n = 20, zero block with a 20-bit reference",
           params_of(20, 8, 1, false, kUnitDelay, false), fill(5, 8),
           "ZB 000000.00000000000000000101.1\ntotal 27\n");

    // n = 12 signed (column 8 < n <= 16, Zero-Block ID 00000), unit delay, constant -1: the
    // reference is written as 12 bits of two's complement, 111111111111.
    // Bits 5 + 12 + 1 = 18.
    worked(cases, "reference", "n = 12 signed, reference written in two's complement",
           params_of(12, 8, 1, true, kUnitDelay, false), fill(-1, 8),
           "ZB 00000.111111111111.1\ntotal 18\n");

    // Unit delay, r = 2, n = 8, J = 8, four blocks: 20 x 8, 20 x 7 then 21, 21 x 8, 21 x 8.
    // Intervals: blocks 0-1 and blocks 2-3. Block 0: reference 20 = 00010100, deltas zero, the run
    // stops at the nonzero block 1: count 1 = 1. Block 1 has no reference; its last sample is 21
    // after 20: theta = min(20, 235) = 20, D = 1, delta = 2; the others are zero. L_FS = 3 + (7 + 3) =
    // 13; L_SE = 4 + (1 + 1 + 1 + 6) = 13 (the last pair (0,2) has gamma = 2*3/2 + 2 = 5); L_k1 = 20.
    // FS and SE tie: SE (3.7.4 b). Blocks 2 and 3 start the second interval with reference 21 =
    // 00010101 and are zero blocks to the end of a 2-block segment: count 2 = 01.
    // Bits 13 + 13 + 14 = 40.
    worked(cases, "reference", "unit delay, r = 2, two intervals with a tie in between",
           params_of(8, 8, 2, false, kUnitDelay, false),
           cat(cat(fill(20, 8), cat(fill(20, 7), {21})), fill(21, 16)),
           "ZB 0000.00010100.1\nSE 0001.111000001\nZB 0000.00010101.01\ntotal 40\n");
}

/// The zero-block option: codewords of table 3-2, segments, runs.
void add_zero_block_cases(gen121::Cases &cases) {
    const Params absent8 = params_of(8, 8, 2, false, kAbsent, false);
    // Two All-Zeros blocks, r = 2 (one segment of two blocks): the run reaches the end of the
    // segment but has fewer than five blocks, so no ROS: 2 blocks = 01. ID 0000.
    worked(cases, "zero_block", "two zero blocks in a segment of two, count 2", absent8, fill(0, 16),
           "ZB 0000.01\ntotal 6\n");

    // Four zero blocks, r = 4: still fewer than five: count 4 = 0001.
    worked(cases, "zero_block", "four zero blocks to the end of the segment, count 4",
           params_of(8, 8, 4, false, kAbsent, false), fill(0, 32), "ZB 0000.0001\ntotal 8\n");

    // Five zero blocks, r = 5: the remainder of the segment is five blocks: ROS = 00001.
    worked(cases, "zero_block", "five zero blocks to the end of the segment, ROS",
           params_of(8, 8, 5, false, kAbsent, false), fill(0, 40), "ZB 0000.00001\ntotal 9\n");

    // r = 6: five zero blocks, then a block 0 0 0 0 0 0 0 1. The run does not reach the end of
    // the segment, so it is coded by its count: 5 = 000001 (table 3-2, five zeros and a one).
    // The last block, delta = x: L_FS = 3 + 8 + 1 = 12; L_k1 = 3 + 8 + 8 = 19 (and more for
    // larger k); gamma = 0 0 0 and (0,1): s = 1, 1*2/2 + 1 = 2, so L_SE = 4 + (1+1+1+3) = 10;
    // L_NC = 67. SE wins with codewords 1 1 1 001.
    worked(cases, "zero_block", "run of five not at the end of a segment, then a nonzero block",
           params_of(8, 8, 6, false, kAbsent, false), cat(fill(0, 40), {0, 0, 0, 0, 0, 0, 0, 1}),
           "ZB 0000.000001\nSE 0001.111001\ntotal 20\n");

    // r = 70, 70 blocks: segments of 64 and 6 blocks. Blocks 0..6 are zero (7 blocks, not at the
    // end of the segment: 7 = 00000001), block 7 is 0 .. 0 1 (SE, 0001.111001 as above), blocks
    // 8..63 are zero (56 blocks reaching the end of the segment: ROS), blocks 64..69 are zero (6
    // blocks reaching the end of the second segment: ROS). Bits: 12 + 10 + 9 + 9 = 40.
    Samples seventy = fill(0, std::size_t{7} * 8U);
    seventy = cat(seventy, {0, 0, 0, 0, 0, 0, 0, 1});
    seventy = cat(seventy, fill(0, std::size_t{62} * 8U));
    worked(cases, "zero_block", "70 blocks: runs of 7, ROS to the end of a 64-segment, ROS of the next",
           params_of(8, 8, 70, false, kAbsent, false), seventy,
           "ZB 0000.00000001\nSE 0001.111001\nZB 0000.00001\nZB 0000.00001\ntotal 40\n");

    // Unit-delay predictor with r = 2 and three blocks of constants 50 50 60 (n = 8): the
    // intervals are blocks 0-1 and block 2. Block 0 has the reference 50 = 00110010 and all its
    // deltas are zero: Zero-Block with the reference (3.7.2, 5.2.5), and the run continues with
    // block 1 (zero) to the end of the 2-block segment: count 2 = 01. Block 2 starts a new
    // interval with reference 60 = 00111100, a segment of one block, count 1 = 1.
    worked(cases, "zero_block", "zero blocks with a reference sample, two intervals",
           params_of(8, 8, 2, false, kUnitDelay, false), cat(fill(50, 16), fill(60, 8)),
           "ZB 0000.00110010.01\nZB 0000.00111100.1\ntotal 27\n");
}

/// Option selection ties (3.7.4).
void add_tie_cases(gen121::Cases &cases) {
    // No-compression wins ties (3.7.4 a). n = 3, J = 8, no preprocessor: delta = 3 x 8. Basic
    // set, table 5-1 column n <= 8 (ID 3 bits). L_NC = 3 + 24 = 27; L_FS = 3 + 8*4 = 35;
    // L_k1 = 3 + 8*(1+1) + 8 = 27; L_k2 = 3 + 8*1 + 16 = 27; L_k3 = 3 + 8 + 24 = 35; L_SE: the
    // pair (3,3) has gamma = 21 + 3 = 24, L_SE = 4 + 4*25 = 104. Three options give 27, NC is chosen.
    worked(cases, "tie_rules", "no-compression ties with k=1 and k=2",
           params_of(3, 8, 1, false, kAbsent, false), fill(3, 8),
           "NC 111." + rep(8, "011") + "\ntotal 27\n");

    // Second extension wins over FS (3.7.4 b). n = 8, J = 8, no preprocessor: delta = 0 1 0 1 0 1 0 0.
    // L_FS = 3 + (8 + 3) = 14; gamma of (0,1) is s = 1: 1*2/2 + 1 = 2 (three times), (0,0) gives 0:
    // L_SE = 4 + (3+3+3+1) = 14; L_k1 = 3 + 8 + 8 = 19. FS and SE tie, SE is chosen: 001 001 001 1.
    worked(cases, "tie_rules", "second extension ties with FS",
           params_of(8, 8, 1, false, kAbsent, false), {0, 1, 0, 1, 0, 1, 0, 0},
           "SE 0001.0010010011\ntotal 14\n");

    // The smallest k wins (3.7.4 c). n = 8, J = 8, no preprocessor, delta = 2 x 8:
    // L_FS = 3 + 8*3 = 27; L_k1 = 3 + 8*2 + 8 = 27; L_k2 = 3 + 8 + 16 = 27; L_k3 = 35; L_NC = 67;
    // L_SE: pair (2,2) has gamma = 10 + 2 = 12, 4*13 + 4 = 56. FS (k = 0) is chosen.
    worked(cases, "tie_rules", "FS ties with k=1 and k=2",
           params_of(8, 8, 1, false, kAbsent, false), fill(2, 8),
           "FS 001." + rep(8, "001") + "\ntotal 27\n");

    // 16-bit table column (ID 4 bits, k=7 is 1000). n = 10, J = 8, delta = 200 x 8.
    // L_k = 4 + 8*(floor(200/2^k) + 1) + 8k: k5 = 100, k6 = 84, k7 = 4 + 16 + 56 = 76,
    // k8 = 4 + 8 + 64 = 76, k9 = 84, k10 = 92; NC = 4 + 80 = 84. k7 and k8 tie, the smaller wins.
    // floor(200/128) = 1 -> FS codeword 01; the 7 LSBs of 200 = 0011001000 are 1001000.
    worked(cases, "tie_rules", "k=7 ties with k=8, 4-bit IDs",
           params_of(10, 8, 1, false, kAbsent, false), fill(200, 8),
           "K7 1000." + rep(8, "01") + "." + rep(8, "1001000") + "\ntotal 76\n");

    // J = 64 (3.1.6): n = 8, delta = 1 x 64. L_FS = 3 + 64*2 = 131; L_k1 = 3 + 64*1 + 64 = 131,
    // tie, FS wins; L_SE: (1,1) has gamma = 3 + 1 = 4, 4 + 32*5 = 164; L_NC = 3 + 512.
    worked(cases, "block_sizes", "J = 64, FS ties with k=1", params_of(8, 64, 1, false, kAbsent, false),
           fill(1, 64), "FS 001." + rep(64, "01") + "\ntotal 131\n");
}

/// Restricted set of code options, signed samples, other block sizes.
void add_restricted_cases(gen121::Cases &cases) {
    // Restricted, n = 2 (table 5-1 first column: ZB 00, SE 01, NC 1, no FS or k): eight zeros,
    // r = 1: one block, count 1 = 1.
    worked(cases, "restricted", "n = 2 restricted, zero block", params_of(2, 8, 1, false, kAbsent, true),
           fill(0, 8), "ZB 00.1\ntotal 3\n");

    // n = 2 restricted, delta = 3 0 0 0 0 0 0 0 (no preprocessor). Only SE and NC exist.
    // gamma of (3,0): s = 3, 3*4/2 + 0 = 6: 0000001; three more zero pairs: 1 1 1. L_SE = 2 + 7 + 3
    // = 12; L_NC = 1 + 16 = 17. SE wins.
    worked(cases, "restricted", "n = 2 restricted, second extension",
           params_of(2, 8, 1, false, kAbsent, true), {3, 0, 0, 0, 0, 0, 0, 0},
           "SE 01.0000001111\ntotal 12\n");

    // n = 1 restricted, unit delay, x = 1 x 8: reference 1 (1 bit), all deltas zero: ZB 00, the
    // reference, count 1 = 1.
    worked(cases, "restricted", "n = 1 restricted, zero block with reference",
           params_of(1, 8, 1, false, kUnitDelay, true), fill(1, 8), "ZB 00.1.1\ntotal 4\n");

    // n = 1 restricted, unit delay, x = 0 1 0 1 0 1 0 1: reference 0; every following sample
    // differs from its predictor by +-1 and theta = 0, so delta = theta + |D| = 1 (seven times).
    // L_NC = 1 + 1 + 7 = 9; L_SE = 2 + 1 + (3 + 5 + 5 + 5) = 21 (pairs (0,1) gamma 2, (1,1) gamma 4).
    worked(cases, "restricted", "n = 1 restricted, no-compression with a reference",
           params_of(1, 8, 1, false, kUnitDelay, true), {0, 1, 0, 1, 0, 1, 0, 1},
           "NC 1.0.1111111\ntotal 9\n");

    // n = 4 restricted (column n = 3, 4: ZB 000, SE 001, FS 01, k=1 10, NC 11), signed, unit delay,
    // x = -8 7 -8 7 0 0 0 0, xmin = -8, xmax = 7. Reference -8 = 1000.
    // 7 after -8: theta = min(0, 15) = 0, D = 15, delta = 0 + 15; -8 after 7: theta = 0, D = -15,
    // delta = 15; 7 after -8: 15; 0 after 7: theta = 0, D = -7, delta = 7; 0 after 0: theta = 7, D = 0, 0.
    // delta_2..8 = 15 15 15 7 0 0 0. L_NC = 2 + 4 + 28 = 34; L_k1 = 2 + 4 + 31 + 7 = 44; L_FS = 65;
    // L_SE: pair (0,15) alone has gamma 135. NC wins.
    worked(cases, "restricted", "n = 4 restricted, signed, extreme mapper values",
           params_of(4, 8, 1, true, kUnitDelay, true), {-8, 7, -8, 7, 0, 0, 0, 0},
           "NC 11.1000." + rep(3, "1111") + "0111" + rep(3, "0000") + "\ntotal 34\n");

    // n = 4 Basic (column n <= 8: ID 3 bits), signed, bypass predictor (predicted value 0, no
    // reference), x = -8 -1 0 7 3 -5 2 1: theta = min(8, 7) = 7. -8: D = -8 is not in [-7, 0), so
    // delta = 7 + 8 = 15; -1: 2*1-1 = 1; 0: 0; 7: 14; 3: 6; -5: 2*5-1 = 9; 2: 4; 1: 2.
    // delta = 15 1 0 14 6 9 4 2, c = 8. L_FS = 3 + 59 = 62; L_k1 = 3 + 32 + 8 = 43; L_k2 = 3 + 18 + 16
    // = 37; L_k3 = 3 + 11 + 24 = 38; L_k4 = 43; L_NC = 3 + 32 = 35. NC wins.
    worked(cases, "restricted", "n = 4 basic set, signed, bypass predictor",
           params_of(4, 8, 1, true, kBypass, false), {-8, -1, 0, 7, 3, -5, 2, 1},
           "NC 111.11110001000011100110100101000010\ntotal 35\n");

    // Restricted set with n = 6 (> 4): the same codes as the Basic set (column 4 < n <= 8).
    // delta = 1 1 1 1 0 0 0 0, no preprocessor: L_FS = 3 + (8 + 4) = 15; L_SE: (1,1) gamma 4 twice,
    // (0,0) twice: 4 + 5 + 5 + 1 + 1 = 16; L_k1 = 3 + 8 + 8 = 19. FS wins.
    worked(cases, "restricted", "n = 6 restricted equals the basic set",
           params_of(6, 8, 1, false, kAbsent, true), {1, 1, 1, 1, 0, 0, 0, 0},
           "FS 001.010101011111\ntotal 15\n");

    // J = 16: n = 8, delta = 1 0 ... 0 (16 values). gamma of (1,0) is 1 (1*2/2 + 0): codeword 01;
    // seven zero pairs: 1 x 7. L_SE = 4 + 2 + 7 = 13; L_FS = 3 + 16 + 1 = 20. SE wins.
    worked(cases, "block_sizes", "J = 16, second extension", params_of(8, 16, 1, false, kAbsent, false),
           cat({1}, fill(0, 15)), "SE 0001.01" + rep(7, "1") + "\ntotal 13\n");

    // J = 32: delta = 0 .. 0 1 (the 1 in last position). gamma of (0,1) = 2: 001; fifteen zero pairs.
    // L_SE = 4 + 15 + 3 = 22; L_FS = 3 + 32 + 1 = 36. SE wins.
    worked(cases, "block_sizes", "J = 32, second extension", params_of(8, 32, 1, false, kAbsent, false),
           cat(fill(0, 31), {1}), "SE 0001." + rep(15, "1") + "001\ntotal 22\n");
}

} // namespace

int main(int argc, char **argv) {
    gen121::Cases cases;
    add_option_cases(cases);
    add_reference_cases(cases);
    add_zero_block_cases(cases);
    add_tie_cases(cases);
    add_restricted_cases(cases);
    const gen121::Module module{.title = "Vectors of the independent reference model (fuzz_reference_selftest)",
                                .program = "ccsds121x0b3_gen_reference_samples",
                                .harnesses = {kHarness}};
    return gen121::run_generator_with_expected(module, cases, argc, argv);
}
