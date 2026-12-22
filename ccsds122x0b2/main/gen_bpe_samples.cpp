// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the bit plane coder: the hand-made cases of fuzz_bpe_words and fuzz_bpe, built
// with their input formats. Every expected output is worked out by hand from 4.5 (the types of
// 4.5.2, the words of 4.5.3.1, tables 4-12 to 4-18, the stages of 4.5.4), following the
// interpretation of the core where the text leaves a choice open; the worked line of each case is
// in the comment above it. None of it is computed by the code under test.
//
// Usage: ccsds122x0b2_gen_bpe_samples <sample dir> <inventory file>
// for the repository: ccsds122x0b2/sample ccsds122x0b2/doc/vectors-bpe.md
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_bpe.hpp"
#include "gen_expected.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace words = inputfmt::bpe_words;
namespace bpe = inputfmt::bpe;
using Entries = std::vector<std::pair<unsigned, std::int16_t>>; ///< position and raw value

/// A block for fuzz_bpe_words: no shift, the given weights and the given nonzero coefficients.
words::Input block(const Entries &entries, bool standard_weights) {
    words::Input in;
    if (standard_weights) {
        in.weights = {0, 1, 1, 1, 2, 2, 2, 3, 3, 3};
    }
    for (const auto &[position, value] : entries) {
        in.raw[position] = value;
    }
    return in;
}

void add_words(gen122::Cases &cases, const std::string &what, const words::Input &in,
               const std::string &lines) {
    cases.add_worked("fuzz_bpe_words", "worked", what, words::serialize(in), lines);
}

/// A segment for fuzz_bpe: unit weights unless said, no shift, and the nonzero coefficients of each
/// block.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the fields of the case in their order
bpe::Input segment(const std::vector<Entries> &blocks, unsigned dc_q, unsigned stop_plane,
                   unsigned stop_stage) {
    bpe::Input in;
    in.weight_mode = 1;
    in.dc_q = dc_q;
    in.stop_plane = stop_plane;
    in.stop_stage = stop_stage;
    in.raw.assign(blocks.size(), std::array<std::int16_t, 64>{});
    for (std::size_t m = 0; m < blocks.size(); ++m) {
        for (const auto &[position, value] : blocks[m]) {
            in.raw[m][position] = value;
        }
    }
    return in;
}

void add_bpe(gen122::Cases &cases, const std::string &what, const bpe::Input &in,
             const std::string &bits) {
    cases.add_worked("fuzz_bpe", "worked", what, bpe::serialize(in), bits + "\n");
}

void add_word_cases(gen122::Cases &cases) {
    // p0 = 5 (101), unit weights: BitDepthAC_Block 3. Plane 2: p0 has type 1 (4 <= 5 < 8), p1 and
    // p2 type 0: typesb[P] = 100 (entropy coded, 3 bits), signs 0; tmax(B) = 0: tranB = 0, which
    // ends stages 2 and 3. Plane 1: p0 has type 2 (5 >= 4): typesb[P] = 00; tranB 0; stage 4 sends
    // bit 1 of 5, which is 0. Plane 0: the same, with bit 0 of 5, which is 1.
    add_words(cases, "p0 = 5: the parent becomes significant, then refinement bits",
              block({{1, 5}}, false),
              "b2 | P100 r0 | r0 |  | \n"
              "b1 | P00 | r0 |  | R0\n"
              "b0 | P00 | r0 |  | R1\n");
    // C0 member 0 (position 4) = -3 (11), unit weights: depth 2. Plane 1: type 1 for it (2 <= 3 <
    // 4), 0 for the others. Stage 1: typesb[P] = 000. Stage 2: tmax(B) = 1, tranB = 1; tranD lists
    // tmax(D0) = 1, tmax(D1) = 0, tmax(D2) = 0: 100; tmax(D0) > 0 only for i = 0: typesb[C0] = 1000
    // and signsb[C0] = 1 (negative). Stage 3: tranB is 1 and tmax(B) is 1: tranG lists tmax(G0) = 0
    // for i = 0: 0; tmax(G0) is 0, so no tranHi. Plane 0: the coefficient has type 2 (3 >= 2).
    // History: tranB was 1 (so it is null), tmax(D0) was 1 (so tranD lists D1 and D2 only: 00),
    // tmax(D0) was above 0 (so typesb[C0] is coded: the three coefficients of type 0, 000). Stage
    // 3: tranG 0. Stage 4: bit 0 of 3, which is 1.
    add_words(cases, "C0 member 0 = -3: tranB, tranD and the children, then their history",
              block({{4, -3}}, false),
              "b1 | P000 | r1 D100 C1000 r1 | r0 | \n"
              "b0 | P000 | D00 C000 | r0 | R1\n");
    // H00 member 0 (position 16) = 1: depth 1, plane 0. tranB = 1; tranD 100; typesb[C0] = 0000 (4
    // bits, no coefficient significant); stage 3: tranG = 1 (tmax(G0) = 1); tranH0 lists
    // tmax(H00..H03) = 1 0 0 0; typesb[H00] = 1000 with sign 0; the other groups have tmax 0 and
    // are not coded.
    add_words(cases, "H00 member 0 = 1: stage 3 with tranG, tranH and typesb[H00]",
              block({{16, 1}}, false), "b0 | P000 | r1 D100 C0000 | r1 I1000 H1000 r0 | \n");
    // Standard weights (BitShift: p0 3, p1 3, p2 2, children 2 2 1, grandchildren 1 1 0). p0 = 8
    // (raw 1 times 2^3): depth 4. Plane 3: p0 type 1; the others 0: typesb[P] = 100, sign 0, tranB
    // 0. Plane 2: p0 and p1 have type -1 (b < 3), p2 has type 0 (2 >= its BitShift 2): typesb[P] =
    // 0, one bit; tranB 0. Plane 1: p2 has type -1 too (1 < 2): typesb[P] is null; the children HH2
    // (BitShift 1) have type 0, so tmax(B) = 0 and tranB = 0. Plane 0: the same, the grandchildren
    // HH1 have BitShift 0. Stage 4 sends nothing: p0 has type -1 from plane 2 on, not 2.
    add_words(cases, "standard weights: p0 = 8 and the bits below BitShift that are not coded",
              block({{1, 1}}, true),
              "b3 | P100 r0 | r0 |  | \n"
              "b2 | r0 | r0 |  | \n"
              "b1 |  | r0 |  | \n"
              "b0 |  | r0 |  | \n");
    // Every weight 2^3 (BitShift 3 everywhere): p0 = 8 (raw 1). Plane 3: p0 type 1, the rest type
    // 0: typesb[P] = 100, sign 0; tranB 0. Planes 2 to 0: every coefficient has type -1 (b < 3):
    // typesb[P] is null, tmax(B) = -1 so tranB is null and stages 2 and 3 have nothing; stage 4
    // sends nothing.
    words::Input heavy = block({{1, 1}}, false);
    heavy.weights = {3, 3, 3, 3, 3, 3, 3, 3, 3, 3};
    add_words(cases, "every BitShift 3: from plane 2 on every type is -1", heavy,
              "b3 | P100 r0 | r0 |  | \n"
              "b2 |  |  |  | \n"
              "b1 |  |  |  | \n"
              "b0 |  |  |  | \n");
    // Properties only.
    words::Input dense;
    for (unsigned i = 0; i < 64; ++i) {
        dense.raw[i] =
            static_cast<std::int16_t>(static_cast<int>((i * 7919U + 13U) % 2000U) - 1000);
    }
    cases.add("fuzz_bpe_words", "dense", "every coefficient nonzero, unit weights",
              words::serialize(dense));
    dense.weights = {0, 1, 1, 1, 2, 2, 2, 3, 3, 3};
    dense.spread = 5;
    cases.add("fuzz_bpe_words", "dense", "every coefficient nonzero, standard weights, shifted",
              words::serialize(dense));
    words::Input extreme;
    extreme.raw[1] = 32767;
    extreme.raw[63] = -32768;
    extreme.raw[10] = 1;
    cases.add("fuzz_bpe_words", "dense", "the largest and smallest 16-bit coefficients",
              words::serialize(extreme));
}

void add_segment_cases(gen122::Cases &cases) {
    // One block, p0 = 5, unit weights, q = 0 (no stage 0). Words as in the first case of
    // fuzz_bpe_words. Plane 2: the only 3-bit word is typesb[P] = 100, symbol 2 (table 4-13):
    // option 0 gives 001, option 1 010, the uncoded option 010: 3 bits each, so the uncoded option:
    // identifier 11 (table 4-18), code 010, sign 0, then tranB 0. Planes 1 and 0: the only 2-bit
    // word is typesb[P] = 00, symbol 0: option 0 gives 1 (1 bit) and the uncoded option 00 (2
    // bits): option 0, identifier 0, code 1; tranB 0; stage 4 bit 0 then 1.
    add_bpe(cases, "p0 = 5, one block", segment({{{1, 5}}}, 0, 0, 4),
            std::string("11") + "010" + "0" + "0" + "0" + "1" + "0" + "0" + "0" + "1" + "0" + "1");
    // C0 member 0 = -3. Plane 1: 3-bit words typesb[P] = 000 and tranD = 100 (symbols 1 and 1,
    // tranD column): option 0 gives 01 each (4 bits), option 1 gives 11 each (4), uncoded 6: option
    // 0 (the tie with option 1 goes to the smaller), identifier 00 before the first, in stage 1;
    // 4-bit word typesb[C0] = 1000, symbol 0: option 0 gives 1: identifier 00 (table 4-18) before
    // it, in stage 2. Stage 1: 00 01. Stage 2: tranB 1; tranD code 01 (no identifier: already
    // sent); identifier 00, code 1; sign 1. Stage 3: tranG 0. Plane 0: 3-bit words typesb[P] = 000
    // and typesb[C0] = 000 (symbol 1 both): option 0, identifier 00 in stage 1; the 2-bit word
    // tranD = 00, symbol 0: option 0, identifier 0 in stage 2. Stage 1: 00 01. Stage 2: 0 1
    // (identifier and code of tranD), 01 (typesb[C0]). Stage 3: tranG 0. Stage 4: 1.
    const bpe::Input c0 = segment({{{4, -3}}}, 0, 0, 4);
    add_bpe(cases, "C0 member 0 = -3, one block", c0,
            std::string("00") + "01" + "1" + "01" + "00" + "1" + "1" + "0" + // plane 1
                "00" + "01" + "0" + "1" + "01" + "0" + "1");                 // plane 0
    // Stopping after stage 2 of plane 1: only stages 1 and 2 of plane 1.
    add_bpe(cases, "the same, stopping after stage 2 of plane 1", segment({{{4, -3}}}, 0, 1, 2),
            std::string("00") + "01" + "1" + "01" + "00" + "1" + "1");
    add_bpe(cases, "the same, stopping after stage 1 of plane 1", segment({{{4, -3}}}, 0, 1, 1),
            std::string("00") + "01");
    // Stopping after stage 3 of plane 0: plane 0 without its stage 4.
    add_bpe(cases, "the same, stopping after stage 3 of plane 0", segment({{{4, -3}}}, 0, 0, 3),
            std::string("00") + "01" + "1" + "01" + "00" + "1" + "1" + "0" + "00" + "01" + "0" +
                "1" + "01" + "0");
    // BitPlaneStop above BitDepthAC - 1: nothing.
    add_bpe(cases, "BitPlaneStop 5 above the planes: nothing is coded here",
            segment({{{4, -3}}}, 0, 5, 4), "");
    // H00 member 0 = 1, plane 0 only: 3-bit words typesb[P] = 000 and tranD = 100 (option 0:
    // identifier 00, codes 01 and 01); 4-bit words typesb[C0] = 0000 (symbol 10), tranH0 = 1000 and
    // typesb[H00] = 1000 (symbol 0 in the second column): option 0 costs 8 + 1 + 1 = 10, option 1 6
    // + 2 + 2 = 10, option 2 5 + 3 + 3 = 11, uncoded 12: option 0 (tie), identifier 00 in stage 2
    // before typesb[C0] (code 00001010). Stage 1: 00 01. Stage 2: tranB 1, 01, 00, 00001010. Stage
    // 3: tranG 1, tranH0 code 1, typesb[H00] code 1, sign 0.
    add_bpe(cases, "H00 member 0 = 1, one block", segment({{{16, 1}}}, 0, 0, 4),
            std::string("00") + "01" + "1" + "01" + "00" + "00001010" + "1" + "1" + "1" + "0");
    // Two blocks in one gaggle, plane 0: p0 = 1 in block 0 and p1 = -1 in block 1. Stage 1 words
    // typesb[P] = 100 (symbol 2) and 010 (symbol 0): option 0 costs 3 + 1, option 1 3 + 2, uncoded
    // 6: option 0, identifier 00 before the first word (block 0). Block 0: 00, 001, sign 0; block
    // 1: 1, sign
    // 1. Stage 2: tranB 0 for each block.
    add_bpe(cases, "two blocks in one gaggle: one identifier before the first word",
            segment({Entries{{1, 1}}, Entries{{2, -1}}}, 0, 0, 4),
            std::string("00") + "001" + "0" + "1" + "1" + "0" + "0");
    // Stage 0: DC 5 and 2 with q = 2; block 0 has p0 = 3 (depth 2), block 1 no AC. Plane 1: stage 0
    // sends bit 1 of the DC coefficients: 0 1. Stage 1 (block 0 only): typesb[P] = 100, symbol 2:
    // the uncoded option (3 bits each): identifier 11, code 010, sign 0; tranB 0. Plane 0: stage 0
    // sends bit 0: 1 0. Stage 1: p0 has type 2: typesb[P] = 00, option 0, identifier 0, code 1;
    // tranB 0; stage 4: bit 0 of 3 = 1.
    add_bpe(cases, "DC bits in stage 0 for blocks with and without AC coefficients",
            segment({Entries{{0, 5}, {1, 3}}, Entries{{0, 2}}}, 2, 0, 4),
            std::string("01") + "11" + "010" + "0" + "0" + "10" + "0" + "1" + "0" + "1");
}

} // namespace

// NOLINTNEXTLINE(readability-function-size): a list of hand-made cases
int main(int argc, char **argv) {
    gen122::Cases cases;
    add_word_cases(cases);
    add_segment_cases(cases);
    words::Input words_every;
    words_every.every = true;
    cases.add_worked("fuzz_bpe_words", "exhaustive", "many pseudo-random blocks, dense and sparse",
                     words::serialize(words_every), "all blocks consistent\n");
    bpe::Input bpe_every;
    bpe_every.every = true;
    cases.add_worked("fuzz_bpe", "exhaustive", "many pseudo-random segments with stops and limits",
                     bpe::serialize(bpe_every), "all segments consistent\n");
    const gen122::Module module{.title = "Hand-made vectors of the bit plane coder",
                                .program = "ccsds122x0b2_gen_bpe_samples",
                                .harnesses = {"fuzz_bpe_words", "fuzz_bpe"}};
    return gen122::run_generator_with_expected(module, cases, argc, argv);
}
