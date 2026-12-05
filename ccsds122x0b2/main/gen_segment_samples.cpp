// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the coded segment: the hand-made cases of fuzz_segment, built with its input
// format. Every expected output is worked out by hand from 4.1 to 4.5 (the worked lines of the
// header, the data and the fill are in the comments), using the bits of the bit plane coder that
// gen_bpe_samples.cpp works out for the same block (p0 = 5, depth 3). None of it is computed by
// the code under test.
//
// Usage: ccsds122x0b2_gen_segment_samples <sample dir> <inventory file>
// for the repository: ccsds122x0b2/sample ccsds122x0b2/doc/vectors-segment.md
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_segment.hpp"
#include "gen_expected.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace {

namespace segment = inputfmt::segment;

const std::string kHarness = "fuzz_segment";

/// One block with p0 = 5 (BitDepthAC 3, BitDepthDC 1), no weights, the last segment of an image.
segment::Input base() {
    segment::Input in;
    in.weight_mode = 1;
    in.end_image = true;
    in.start_image = true;
    in.limit_units = 64; // no limit
    in.raw.assign(1, std::array<std::int16_t, 64>{});
    in.raw[0][1] = 5;
    return in;
}

std::string summary(unsigned bytes, unsigned coded, bool truncated, const std::string &hex) {
    return "bytes=" + std::to_string(bytes) + " coded=" + std::to_string(coded) +
           " truncated=" + (truncated ? "1" : "0") + "\n" + hex + "\n";
}

void add(gen122::Cases &cases, const std::string &what, const segment::Input &in,
         const std::string &out) {
    cases.add_worked(kHarness, "worked", what, segment::serialize(in), out);
}

// NOLINTNEXTLINE(readability-function-size): a list of hand-made cases
void add_cases(gen122::Cases &cases) {
    // Part 1A: StartImgFlag 1, EndImgFlag 1, SegmentCount 0, BitDepthDC 1 (00001), BitDepthAC 3
    // (00011), reserved 0 and the flags of Parts 2, 3 and 4: bits 11 00000000 00001 00011 0 000 =
    // c0 02 30 (with Part 2: the flag is bit 21: 0x34). Part 1B: PadRows 0: 00. Data: the DC
    // coefficient 0 with N = 1: 0; the AC bit depth 3 for one block, N = 2: identifier of the
    // uncoded option 1, reference 11: 111; the planes, as in gen_bpe_samples.cpp: 110100001000101.
    // All 19 bits: 0111 1101 0000 1000 101, then 5 zero bits to the end of the byte: 7d 08 a0.
    add(cases, "p0 = 5 alone, no optional part, no limit: header, data and padding to the byte",
        base(), summary(7, 51, false, "c00230007d08a0"));
    // Part 2 with SegByteLimit 14 (14 << 13 = 0x1c000), DCStop 0, BitPlaneStop 0, StageStop 11,
    // UseFill 1, reserved 0000: the low 13 bits are 0 00000 11 1 0000 = 0x070: 00 00 01 c0 70. The
    // header is 9 bytes, the data 3: 12 bytes, and UseFill pads with zero bytes to the 14 of the
    // limit.
    segment::Input fill = base();
    fill.write_part2 = true;
    fill.use_fill = true;
    fill.limit_units = 4; // 10 + 4 = 14 bytes of 1-byte words
    add(cases, "UseFill: zeros up to SegByteLimit 14", fill,
        summary(14, 91, false, "c0023400000001c0707d08a00000"));
    // SegByteLimit 16 with 8-byte words and no UseFill: 12 bytes of header and data, then zeros to
    // a whole number of words, 16 (16 << 13 = 0x20000, low bits 0x060: 00 00 02 00 60).
    segment::Input word = base();
    word.write_part2 = true;
    word.word_bytes = 8;
    word.limit_units = 300;
    add(cases, "8-byte words: zeros to the end of the word", word,
        summary(16, 91, false,
                "c00234000000020060"
                "7d08a0"
                "00000000"));
    // SegByteLimit 10: 9 bytes of header and one byte of data, 7d: the segment is cut (the data is
    // 19 bits). 10 << 13 = 0x14000, low bits 0x060: 00 00 01 40 60.
    segment::Input cut = base();
    cut.write_part2 = true;
    cut.limit_units = 300; // 10 + 0
    add(cases, "SegByteLimit 10: the coded data is cut after one byte", cut,
        summary(10, 80, true,
                "c0023400"
                "0000014060"
                "7d"));
    // DCStop 1 (bit 27 of Part 2, so the low bits are 1 00000 11 0 0000 = 0x1060; limit 16: 0x20000
    // + 0x1060): the segment ends after the DC data, the single bit 0: one byte of padding after
    // the 9 of the header.
    segment::Input dc_stop = base();
    dc_stop.write_part2 = true;
    dc_stop.dc_stop = true;
    dc_stop.limit_units = 6; // 10 + 6 = 16
    add(cases, "DCStop: only the DC data", dc_stop,
        summary(10, 73, false,
                "c0023400"
                "0000021060"
                "00"));
    // BitPlaneStop 3 is above BitDepthAC - 1 = 2: the same, with BitPlaneStop 00011 and StageStop
    // 11 (low bits 0 00011 11 0 0000 = 0x1e0).
    segment::Input beyond = dc_stop;
    beyond.dc_stop = false;
    beyond.bit_plane_stop = 3;
    add(cases, "BitPlaneStop above the planes: only the DC data", beyond,
        summary(10, 73, false,
                "c0023400"
                "00000201e0"
                "00"));
    // BitPlaneStop 2 and StageStop 01 (stage 2): the data are the DC bit 0, the AC depth 111 and
    // stages 1 and 2 of plane 2, 1101000 (gen_bpe_samples.cpp): 01111101000 and 5 zero bits: 7d 00.
    // Low bits of Part 2: 0 00010 01 0 0000 = 0x120; limit 16: 00 00 02 01 20.
    segment::Input stage2 = dc_stop;
    stage2.dc_stop = false;
    stage2.bit_plane_stop = 2;
    stage2.stage_stop = 1;
    add(cases, "BitPlaneStop 2, StageStop 2: the segment ends after stage 2 of plane 2", stage2,
        summary(11, 83, false,
                "c0023400"
                "0000020120"
                "7d00"));
    // Refusals: the limit does not leave a byte after a header of 20 bytes; fewer than 16 blocks in
    // a segment that is not the last of its image.
    segment::Input tight = base();
    tight.write_part2 = true;
    tight.write_part3 = true;
    tight.write_part4 = true;
    tight.limit_units = 300;
    add(cases, "SegByteLimit 10 with a header of 20 bytes: no room for data", tight, "invalid\n");
    segment::Input unsaid = tight;
    unsaid.write_part2 = false; // the limit counts the header also when it is not written there
    add(cases, "a SegByteLimit in force of 10 with a header of 15 bytes, without Part 2", unsaid,
        "invalid\n");
    segment::Input small = base();
    small.end_image = false;
    add(cases, "one block in a segment that is not the last of its image", small, "invalid\n");
    // Properties only.
    segment::Input dense;
    dense.write_part2 = dense.write_part3 = dense.write_part4 = true;
    dense.end_image = true;
    dense.weight_mode = 0;
    dense.spread = 6;
    dense.limit_units = 64;
    dense.raw.assign(20, std::array<std::int16_t, 64>{});
    for (std::size_t m = 0; m < dense.raw.size(); ++m) {
        for (unsigned i = 0; i < 64; ++i) {
            dense.raw[m][i] = static_cast<std::int16_t>(
                static_cast<int>(((m * 61U + i) * 7919U + 13U) % 6000U) - 3000);
        }
    }
    cases.add(kHarness, "dense", "20 dense blocks, standard weights, every part, no limit",
              segment::serialize(dense));
    dense.limit_units = 250;
    dense.use_fill = true;
    dense.word_bytes = 4;
    cases.add(kHarness, "dense", "the same filled to a byte limit, 4-byte words",
              segment::serialize(dense));
    dense.use_fill = false;
    dense.limit_units = 100;
    dense.dc_stop = false;
    dense.opt_dc = dense.opt_ac = true;
    cases.add(kHarness, "dense", "the same cut at a byte limit, optimum selection",
              segment::serialize(dense));
    dense.integer_dwt = false;
    dense.weight_mode = 2;
    dense.custom = {3, 2, 1, 0, 3, 2, 1, 0, 3, 2};
    cases.add(kHarness, "dense", "float DWT with custom weights flagged (ignored)",
              segment::serialize(dense));
    dense.raw.resize(40);
    dense.raw.assign(40, dense.raw[0]);
    dense.end_image = false;
    dense.limit_units = 64;
    dense.bit_plane_stop = 5;
    dense.stage_stop = 2;
    cases.add(kHarness, "dense", "40 equal blocks, stop at plane 5 stage 3",
              segment::serialize(dense));
}

} // namespace

// NOLINTNEXTLINE(readability-function-size): a list of hand-made cases
int main(int argc, char **argv) {
    gen122::Cases cases;
    add_cases(cases);
    segment::Input every;
    every.every = true;
    cases.add_worked(kHarness, "exhaustive",
                     "many pseudo-random segments with stops, limits and fills",
                     segment::serialize(every), "all segments consistent\n");
    const gen122::Module module{.title = "Hand-made vectors of the coded segment",
                                .program = "ccsds122x0b2_gen_segment_samples",
                                .harnesses = {kHarness}};
    return gen122::run_generator_with_expected(module, cases, argc, argv);
}
