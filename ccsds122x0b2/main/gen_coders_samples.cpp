// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the DC and AC bit depth coders: the hand-made cases of fuzz_gaggle, fuzz_dc and
// fuzz_depths, built with their input formats. Every expected output is worked out by hand from
// equations 12 to 22 and tables 4-8 to 4-10 (the worked line of each case is in the comment above
// it, with the mapped values, the sum, the option and the pieces of the stream written as the
// figures 4-8 and 4-9 lay them out); none of it is computed by the code under test.
//
// Usage: ccsds122x0b2_gen_coders_samples <sample dir> <inventory file>
// for the repository: ccsds122x0b2/sample ccsds122x0b2/doc/vectors-coders.md
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_dc.hpp"
#include "../fuzz/format_depths.hpp"
#include "../fuzz/format_gaggle.hpp"
#include "gen_expected.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace {

namespace gaggle = inputfmt::gaggle;
namespace dc = inputfmt::dc;
namespace depths = inputfmt::depths;
using Values = std::vector<std::int32_t>;

// NOLINTBEGIN(bugprone-easily-swappable-parameters): the fields of a case in the order of its
// format
void add_gaggle(gen122::Cases &cases, const std::string &folder, const std::string &what,
                unsigned n, bool is_signed, bool optimum, const Values &values,
                const std::string &bits) {
    gaggle::Input in;
    in.n = n;
    in.is_signed = is_signed;
    in.optimum = optimum;
    in.values = values;
    cases.add_worked("fuzz_gaggle", folder,
                     "N = " + gen::num(n) + (is_signed ? ", signed, " : ", unsigned, ") +
                         (optimum ? "optimum" : "heuristic") + ": " + what,
                     gaggle::serialize(in), bits + "\n");
}

void add_dc(gen122::Cases &cases, const std::string &what, const Values &values, unsigned depth_ac,
            unsigned shift, bool optimum, const std::string &first_line, const std::string &bits) {
    dc::Input in;
    in.dc = values;
    in.bit_depth_ac = depth_ac;
    in.bit_shift = shift;
    in.optimum = optimum;
    cases.add_worked("fuzz_dc", "worked", what + (optimum ? " (optimum)" : " (heuristic)"),
                     dc::serialize(in), first_line + "\n" + bits + "\n");
}

void add_depths(gen122::Cases &cases, const std::string &what, const Values &magnitudes,
                const Values &dc_values, bool optimum, const std::string &first_line,
                const std::string &bits) {
    depths::Input in;
    in.optimum = optimum;
    for (std::size_t i = 0; i < magnitudes.size(); ++i) {
        depths::BlockContent block;
        block.ac = magnitudes[i];
        block.dc = dc_values.empty() ? 0 : dc_values[i];
        in.blocks.push_back(block);
    }
    cases.add_worked("fuzz_depths", "worked", what + (optimum ? " (optimum)" : " (heuristic)"),
                     depths::serialize(in), first_line + "\n" + bits + "\n");
}
// NOLINTEND(bugprone-easily-swappable-parameters)

// NOLINTNEXTLINE(readability-function-size): a list of hand-made cases
void add_gaggle_cases(gen122::Cases &cases) {
    // Values 0 1 3 3 2, N = 2 unsigned (xmin 0, xmax 3). Mapped values by equation 19:
    // m1: previous 0, theta 0, d = 1 > 0: theta + |d| = 1; m2: previous 1, theta 1, d = 2: 1 + 2 =
    // 3; m3: previous 3, theta 0, d = 0: 0; m4: previous 3, theta 0, d = -1: 0 + 1 = 1. J = 4,
    // sum 5. Heuristic: 64 5 = 320 < 23 4 4 = 368; 207 4 = 828 > 128 5 = 640: k = 0. Identifier of
    // k = 0 for N = 2 is 0; reference 00; first parts of 1, 3, 0, 1: 01, 0001, 1, 01.
    add_gaggle(cases, "worked", "values 0 1 3 3 2, k = 0 (12 bits)", 2, false, false,
               {0, 1, 3, 3, 2}, std::string("0") + "00" + "01" + "0001" + "1" + "01");
    // Optimum: uncoded 4 x 2 = 8 bits; k = 0: (1+1) + (3+1) + (0+1) + (1+1) = 9: uncoded,
    // identifier 1, reference 00, values 01 11 00 01.
    add_gaggle(cases, "worked", "the same values, the uncoded option is shorter (11 bits)", 2,
               false, true, {0, 1, 3, 3, 2}, std::string("1") + "00" + "01" + "11" + "00" + "01");
    // Values -1 2 -3, N = 3 signed (xmin -4, xmax 3): m1: previous -1, theta min(3, 4) = 3, d = 3
    // <= 3: 6; m2: previous 2, theta min(6, 1) = 1, d = -5, |d| > theta: 1 + 5 = 6. Sum 12, J = 2.
    // Heuristic: 64 12 = 768 >= 23 2 8 = 368: uncoded. Optimum: uncoded 6 bits; k = 0: 14, k = 1:
    // 10, k = 2: 8: uncoded. Identifier 11, reference -1 = 111, values 110 110.
    for (const bool optimum : {false, true}) {
        add_gaggle(cases, "worked", "values -1 2 -3, uncoded (11 bits)", 3, true, optimum,
                   {-1, 2, -3}, std::string("11") + "111" + "110" + "110");
    }
    // Values 8 8 9 9, N = 4 unsigned: mapped 0, 2, 0 (d = 0, d = 1 <= theta 7, d = 0), J = 3,
    // sum 2. Heuristic: 128 < 23 3 16; 207 3 = 621 > 256: k = 0. Optimum: uncoded 12; k = 0: 2 + 3
    // + 1... = (0+1) + (2+1) + (0+1) = 5, the least. Identifier 00, reference 1000, first parts 1,
    // 001, 1.
    for (const bool optimum : {false, true}) {
        add_gaggle(cases, "worked", "values 8 8 9 9, k = 0 (11 bits)", 4, false, optimum,
                   {8, 8, 9, 9}, std::string("00") + "1000" + "1" + "001" + "1");
    }
    // Values 16 20 20 24, N = 5 unsigned: mapped 8 (d = 4 <= theta 15, 2 d), 0, 8 (previous 20,
    // theta 11, d = 4); J = 3, sum 16. Heuristic: not uncoded (1024 < 2208), not k = 0 (621 <
    // 2048), not k = 3 (3 2^10 = 3072 > 2048 + 147), the largest k <= 3 with 3 2^(k+7) <= 2195
    // is 2. Optimum: uncoded 15; k = 0..6: 19, 14, 13, 14, 15, 18, 21: k = 2. Identifier of k = 2
    // for N = 5: 010; reference 10000; first parts 8 >> 2 = 2, 0, 2: 001, 1, 001; second parts: 00
    // each.
    for (const bool optimum : {false, true}) {
        add_gaggle(cases, "worked", "values 16 20 20 24, k = 2 (21 bits)", 5, false, optimum,
                   {16, 20, 20, 24},
                   std::string("010") + "10000" + "001" + "1" + "001" + "00" + "00" + "00");
    }
    // One value: the first gaggle has no mapped value and the option is uncoded (both rules).
    for (const bool optimum : {false, true}) {
        add_gaggle(cases, "worked",
                   "a single value -2: identifier of the uncoded option and the reference", 3, true,
                   optimum, {-2}, std::string("11") + "110");
    }
    // N = 1: the bits.
    add_gaggle(cases, "worked", "N = 1 sends the bits (two's complement: -1 is 1)", 1, true, false,
               {-1, 0, -1, -1}, "1011");
    add_gaggle(cases, "worked", "N = 1 unsigned", 1, false, true, {0, 1, 1}, "011");
    // Two gaggles: S = 18, all values 0, N = 2: mapped values all 0. First gaggle J = 15: sum 0, k
    // = 0 (207 15 > 0); second gaggle J = 2, k = 0. Streams: 0, 00, 15 ones, then 0, 11.
    for (const bool optimum : {false, true}) {
        add_gaggle(cases, "worked", "18 zeros: a gaggle of 15 values and one of 2", 2, false,
                   optimum, Values(18, 0),
                   std::string("0") + "00" + std::string(15, '1') + "0" + "11");
    }
    // The ties. Values 0 1 0, N = 2: mapped 1 and 1 (m2: previous 1, theta 1, d = -1: 2 1 - 1 = 1);
    // uncoded 4 bits, k = 0 also (1+1) + (1+1) = 4: the optimum is uncoded, the heuristic (207 2 =
    // 414 > 128 2 = 256) is k = 0.
    add_gaggle(cases, "ties", "a tie between uncoded and k = 0 goes to uncoded", 2, false, true,
               {0, 1, 0}, std::string("1") + "00" + "01" + "01");
    add_gaggle(cases, "ties", "the same values, the heuristic gives k = 0", 2, false, false,
               {0, 1, 0}, std::string("0") + "00" + "01" + "01");
    // Values 7 8 9, N = 4: mapped 2 and 2. The optimum: uncoded 8; k = 0, 1 and 2 all 6: the
    // smallest, 0: identifier 00, reference 0111, first parts 001 001. Heuristic: J = 2, sum 4: 256
    // < 736; 414 <= 512; 2 2^9 = 1024 > 512 + 98; the largest k <= 2 with 2 2^(k+7) <= 610 is 1:
    // identifier 01, reference 0111, first parts 1 and 1: 01 01, second parts 0 and 0.
    add_gaggle(cases, "ties", "a tie between k = 0, 1 and 2 goes to the smallest", 4, false, true,
               {7, 8, 9}, std::string("00") + "0111" + "001" + "001");
    add_gaggle(cases, "ties", "the same values, the heuristic gives k = 1", 4, false, false,
               {7, 8, 9}, std::string("01") + "0111" + "01" + "01" + "0" + "0");

    // Properties only: the lengths around the gaggle size, the extreme values, N = 10.
    for (const std::size_t length : {15U, 16U, 17U, 31U, 32U, 33U}) {
        Values values;
        for (std::size_t i = 0; i < length; ++i) {
            values.push_back(static_cast<std::int32_t>((i * 37U + 5U) % 1024U) - 512);
        }
        for (const bool optimum : {false, true}) {
            gaggle::Input in;
            in.n = 10;
            in.is_signed = true;
            in.optimum = optimum;
            in.values = values;
            cases.add("fuzz_gaggle", "boundary",
                      "N = 10 signed, S = " + gen::num(length) +
                          (optimum ? ", optimum" : ", heuristic"),
                      gaggle::serialize(in));
        }
    }
    gaggle::Input extremes;
    extremes.n = 10;
    extremes.is_signed = false;
    extremes.optimum = true;
    extremes.values = {0, 1023, 0, 1023, 1023, 0, 0, 1023};
    cases.add("fuzz_gaggle", "boundary",
              "N = 10 unsigned, the smallest and largest values alternate",
              gaggle::serialize(extremes));
    gaggle::Input constant;
    constant.n = 6;
    constant.is_signed = true;
    constant.values = Values(40, -32);
    cases.add("fuzz_gaggle", "boundary", "N = 6 signed, 40 times the smallest value",
              gaggle::serialize(constant));
}

void add_dc_cases(gen122::Cases &cases) {
    // DC 100 104 96, BitDepthAC 5, BitShift(LL3) 3. BitDepthDC: 1 + ceil(log2 105) = 8. Table 4-8:
    // 8 - (1 + 2) = 5 is between 2 and 10: q' = 3 (1 + floor(5 / 2)); q = max(3, 3) = 3, N = 5;
    // quantized floor(c / 8): 12 13 12. Mapped: m1 previous 12, theta min(28, 3) = 3, d = 1: 2;
    // m2 previous 13, theta min(29, 2) = 2, d = -1: 1. J = 2, sum 3: 207 2 = 414 > 128 3 = 384: k =
    // 0; the optimum: uncoded 10, k = 0: 5, k = 1: 5: k = 0. q = 3 is not above max(5, 3): no extra
    // planes. Identifier 000, reference 01100, first parts 001 and 01.
    for (const bool optimum : {false, true}) {
        add_dc(cases, "DC 100 104 96, BitDepthAC 5, BitShift(LL3) 3", {100, 104, 96}, 5, 3, optimum,
               "depth=8 q'=3 q=3 n=5 planes=0", std::string("000") + "01100" + "001" + "01");
    }
    // DC -300 5 200, BitDepthAC 0. BitDepthDC: -300: 1 + ceil(log2 300) = 10; 200: 1 + ceil(log2
    // 201) = 9. 10 - (1 + 0) = 9: q' = 1 + 0 = 1, q = 1, N = 9. Quantized floor(c / 2): -150 2 100.
    // Mapped: m1 previous -150, theta min(106, 405) = 106, d = 152 > 106: 106 + 152 = 258; m2
    // previous 2, theta min(258, 253) = 253, d = 98: 196. Sum 454: 64 454 = 29056 >= 23 2 512 =
    // 23552: uncoded (the optimum: uncoded 18 bits, every k >= 19). Identifier 1111, reference -150
    // = 101101010, values 100000010 and 011000100. One additional plane (q = 1 > max(0, 0)): bit 0
    // of -300, 5, 200: 0 1 0.
    for (const bool optimum : {false, true}) {
        add_dc(cases, "DC -300 5 200, BitDepthAC 0: one additional plane", {-300, 5, 200}, 0, 0,
               optimum, "depth=10 q'=1 q=1 n=9 planes=1",
               std::string("1111") + "101101010" + "100000010" + "011000100" + "010");
    }
    // DC 0 -1 -1 0: BitDepthDC 1, q' = 0, N = 1: the bits 0 1 1 0.
    add_dc(cases, "DC 0 -1 -1 0: one bit each", {0, -1, -1, 0}, 0, 0, false,
           "depth=1 q'=0 q=0 n=1 planes=0", "0110");
    // BitShift(LL3) 3 with DC 0 -1: q = 3, N = max(1 - 3, 1) = 1, floor(0 / 8) = 0, floor(-1 / 8) =
    // -1.
    add_dc(cases, "DC 0 -1 with BitShift(LL3) 3: q = 3 above BitDepthDC", {0, -1}, 0, 3, false,
           "depth=1 q'=0 q=3 n=1 planes=0", "01");
    // DC 5000 -3000, BitDepthAC 0: BitDepthDC 14 (5000: 1 + ceil(log2 5001) = 14); 14 - 1 = 13 >
    // 10: q' = 14 - 10 = 4, q = 4, N = 10. Quantized floor(c / 16): 312 -188. Mapped: previous 312,
    // theta min(824, 199) = 199, d = -500: 199 + 500 = 699; J = 1: 64 699 >= 23 1024: uncoded (and
    // the optimum: 10 bits against 11 or more). Identifier 1111, reference 312 = 0100111000, value
    // 699 = 1010111011. Four planes (q = 4 > 0), bits 3 2 1 0 of 5000 = ...1000 and of -3000 =
    // ...1000 in two's complement (-3000 = ~2999, 2999 = ...0111): plane 3 is 1 1, planes 2 to 0
    // are 0 0.
    for (const bool optimum : {false, true}) {
        add_dc(cases, "DC 5000 -3000, BitDepthAC 0: q' = 14 - 10 and four additional planes",
               {5000, -3000}, 0, 0, optimum, "depth=14 q'=4 q=4 n=10 planes=4",
               std::string("1111") + "0100111000" + "1010111011" + "11" + "00" + "00" + "00");
    }
    // Properties only: S = 16, 17 and 40, the extremes of BitDepthDC.
    Values ramp;
    for (int i = 0; i < 17; ++i) {
        ramp.push_back(1000 + 3 * i);
    }
    dc::Input in;
    in.dc = ramp;
    in.bit_depth_ac = 6;
    cases.add("fuzz_dc", "boundary", "S = 17, a slow ramp of DC values", dc::serialize(in));
    in.dc = Values(16, -2147483647 - 1);
    in.bit_depth_ac = 0;
    cases.add("fuzz_dc", "boundary", "S = 16, every DC coefficient the smallest 32-bit value",
              dc::serialize(in));
    in.dc = Values(40, 2147483647);
    in.optimum = true;
    cases.add("fuzz_dc", "boundary", "S = 40, every DC coefficient the largest 32-bit value",
              dc::serialize(in));
}

void add_depth_cases(gen122::Cases &cases) {
    // AC magnitudes 5 2 3 0 (BitDepthAC_Block ceil(log2(1 + x)): 3 2 2 0), BitDepthAC 3, N =
    // ceil(log2 4) = 2, xmin 0, xmax 3. Mapped: m1 previous 3, theta min(3, 0) = 0, d = -1: 0 + 1 =
    // 1; m2 previous 2, theta min(2, 1) = 1, d = 0: 0; m3 previous 2, theta 1, d = -2: 1 + 2 = 3. J
    // = 3, sum 4. Heuristic: 256 < 276; 621 > 512: k = 0: identifier 0, reference 11, first parts
    // 01, 1, 0001. Optimum: uncoded 6 bits against k = 0: 7: identifier 1, reference 11, values 01
    // 00 11.
    add_depths(cases, "AC 5 2 3 0", {5, 2, 3, 0}, {}, false, "dc=1 ac=3 depths=3,2,2,0",
               std::string("0") + "11" + "01" + "1" + "0001");
    add_depths(cases, "AC 5 2 3 0", {5, 2, 3, 0}, {}, true, "dc=1 ac=3 depths=3,2,2,0",
               std::string("1") + "11" + "01" + "00" + "11");
    // BitDepthAC 1: one bit per block.
    add_depths(cases, "AC 1 0 0 1", {1, 0, 0, 1}, {}, false, "dc=1 ac=1 depths=1,0,0,1", "1001");
    // BitDepthAC 0: nothing is coded.
    add_depths(cases, "AC 0 0 0", {0, 0, 0}, {}, false, "dc=1 ac=0 depths=0,0,0", "");
    // BitDepthDC: -129: 1 + ceil(log2 129) = 9; 127: 1 + ceil(log2 128) = 8.
    add_depths(cases, "DC -129 127 0", {0, 0, 0}, {-129, 127, 0}, false, "dc=9 ac=0 depths=0,0,0",
               "");
    add_depths(cases, "DC -128 127 -1", {0, 0, 0}, {-128, 127, -1}, false, "dc=8 ac=0 depths=0,0,0",
               "");
    // The magnitude 2^k - 1 has depth k and 2^k has depth k + 1: 31 -> 5, 32 -> 6, 1 -> 1, 2 -> 2,
    // 3 -> 2, 4 -> 3. BitDepthAC 6, N = ceil(log2 7) = 3, unsigned (xmax 7). Mapped: m1 previous 5,
    // theta min(5, 2) = 2, d = 1: 2; m2 previous 6, theta 1, d = -5: 1 + 5 = 6; m3 previous 1,
    // theta 1, d = 1: 2; m4: d = 0: 0; m5 previous 2, theta 2, d = 1: 2. J = 5, sum 12. Heuristic:
    // 768 < 920; 1035 <= 1536; 5 2^8 = 1280 <= 1536 + 245: k = N - 2 = 1: identifier 01, reference
    // 101, first parts of 1 3 1 0 1: 01 0001 01 1 01, second parts 0 0 0 0 0. Optimum: uncoded 15
    // bits; k = 0, 1, 2: 17, 16, 16: uncoded: identifier 11, reference 101, values 010 110 010 000
    // 010.
    add_depths(cases, "AC 31 32 1 2 3 4", {31, -32, 1, -2, 3, 4}, {}, false,
               "dc=1 ac=6 depths=5,6,1,2,2,3",
               std::string("01") + "101" + "01" + "0001" + "01" + "1" + "01" + "00000");
    add_depths(cases, "AC 31 32 1 2 3 4", {31, -32, 1, -2, 3, 4}, {}, true,
               "dc=1 ac=6 depths=5,6,1,2,2,3",
               std::string("11") + "101" + "010" + "110" + "010" + "000" + "010");
    // Properties only: the largest depths.
    depths::Input in;
    in.blocks.assign(5, depths::BlockContent{});
    in.blocks[0].ac = 2147483647;
    in.blocks[1].ac = -2147483647;
    in.blocks[3].ac = 1;
    in.blocks[4].ac = 1073741824;
    cases.add("fuzz_depths", "boundary", "depths 31, 31, 0, 1, 31", depths::serialize(in));
    in.optimum = true;
    in.blocks.assign(33, depths::BlockContent{});
    for (std::size_t i = 0; i < in.blocks.size(); ++i) {
        in.blocks[i].ac = static_cast<std::int32_t>((i * i * 7919U) % 5000U);
        in.blocks[i].position = 1 + static_cast<unsigned>(i % 63);
    }
    cases.add("fuzz_depths", "boundary", "S = 33 with depths up to 13, optimum",
              depths::serialize(in));
}

} // namespace

// NOLINTNEXTLINE(readability-function-size): a list of hand-made cases
int main(int argc, char **argv) {
    gen122::Cases cases;
    add_gaggle_cases(cases);
    add_dc_cases(cases);
    add_depth_cases(cases);
    gaggle::Input gaggle_every;
    gaggle_every.every = true;
    cases.add_worked("fuzz_gaggle", "exhaustive",
                     "all small sequences, many pseudo-random ones for every N",
                     gaggle::serialize(gaggle_every), "all sequences consistent\n");
    dc::Input dc_every;
    dc_every.every = true;
    cases.add_worked("fuzz_dc", "exhaustive", "the depth of every small value and many segments",
                     dc::serialize(dc_every), "all segments consistent\n");
    depths::Input depths_every;
    depths_every.every = true;
    cases.add_worked("fuzz_depths", "exhaustive",
                     "the depth of every small magnitude and many segments",
                     depths::serialize(depths_every), "all segments consistent\n");
    const gen122::Module module{.title = "Hand-made vectors of the DC and AC bit depth coders",
                                .program = "ccsds122x0b2_gen_coders_samples",
                                .harnesses = {"fuzz_gaggle", "fuzz_dc", "fuzz_depths"}};
    return gen122::run_generator_with_expected(module, cases, argc, argv);
}
