// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the block coder and its decoder: the hand-made cases of fuzz_encoder and
// fuzz_decode, and cases without an expected output for fuzz_encoder, fuzz_roundtrip and
// fuzz_decode, built with their input formats. Every expected output is written out here as text,
// derived by hand from 3.2 to 3.7, 4.4 and 5.2 and the examples of the Green Book (CCSDS 120.0-G-4,
// 3.2.3.3 and 3.3.3); none of it is computed by the code under test. The streams that the decoder
// is given in the cases without an expected output come from the literal model of the coder
// (fuzz/literal_encoder.hpp), not from the core.
//
// Usage: ccsds121x0b3_gen_encoder_samples <sample dir> <inventory file>
// for the repository: ccsds121x0b3/sample ccsds121x0b3/doc/vectors-encoder.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_decode.hpp"
#include "../fuzz/format_encoder.hpp"
#include "../fuzz/literal_encoder.hpp"
#include "gen_expected.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using ccsds121::Params;
using ccsds121::PreprocessorMode;
using ccsds121::Sense;
using Mode = PreprocessorMode;
using Samples = std::vector<std::int64_t>;
using Bytes = std::vector<std::uint8_t>;

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): n, J and r, as everywhere
Params params_of(std::uint32_t n, std::uint32_t j, std::uint32_t r, Sense sense, Mode mode,
                 bool restricted = false) {
    Params p;
    p.resolution = n;
    p.block_size = j;
    p.reference_interval = r;
    p.sense = sense;
    p.preprocessor = mode;
    p.restricted = restricted;
    return p;
}

/// @param[in] count how many times.
/// @param[in] text a text.
/// @return the text repeated.
std::string times(unsigned count, const std::string &text) {
    std::string out;
    for (unsigned i = 0; i < count; ++i) {
        out += text;
    }
    return out;
}

/// @param[in] option the name of an option.
/// @param[in] bits its coded data set.
/// @return the output line.
std::string line(const std::string &option, const std::string &bits) {
    return option + " " + bits + "\n";
}

/// The cases of the coder with the expected stream, one line per coded data set.
void add_hand_made_encoder_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_encoder";
    const auto add = [&](const std::string &folder, const std::string &what, const Params &p,
                         const Samples &x, const std::string &out) {
        cases.add_worked(harness, folder, what, inputfmt::encoder::serialize(p, x), out);
    };
    const Params unit8 = params_of(8, 8, 1, Sense::Unsigned, Mode::UnitDelay);

    // The Green Book example (3.3.3): one block, the first sample is the reference sample, the
    // other seven give 0, 1, 2, 3, 4, 223 and 155. n = 8: IDs of 3 bits (k = 5 is 110) and of 4.
    // Lengths, with 3 bits of ID and 8 of reference sample: no-compression 3 + 8 + 56 = 67;
    // k = 5: 3 + 8 + (7 + 6 + 4) + 35 = 63, the least (k = 4 gives 68); second extension, whose
    // last pair is (223, 155), is far longer.
    add("green-book", "the example of the Green Book: k = 5 wins with 63 bits", unit8,
        Samples{101, 101, 100, 101, 99, 101, 223, 100},
        line("k5", "110"
                   "01100101"
                   "11111"
                   "0000001"
                   "00001"
                   "00000"
                   "00001"
                   "00010"
                   "00011"
                   "00100"
                   "11111"
                   "11011"));
    // All the samples equal: the block is all zeros apart from its reference sample, so it is a
    // zero-block coded data set that holds the reference sample (3.7.2): ID, reference, "1".
    add("zero-blocks", "two blocks of equal samples, r = 1: each holds its reference sample", unit8,
        Samples(16, 5),
        times(2, line("zero-block", "0000"
                                    "00000101"
                                    "1")));
    // Figure 3-4 of the Green Book: 200 blocks, r = 200, all samples equal. Segments of 64, 64, 64
    // and 8 blocks, each one ID and ROS, the first with the reference sample.
    add("zero-blocks", "Green Book figure 3-4: 200 blocks, segments of 64, 64, 64 and 8",
        params_of(8, 8, 200, Sense::Unsigned, Mode::UnitDelay), Samples(1600, 101),
        line("zero-block", "0000"
                           "01100101"
                           "00001") +
            times(3, line("zero-block", "0000"
                                        "00001")));
    add("zero-blocks", "one segment of 64 all-zeros blocks without a preprocessor: ROS",
        params_of(2, 8, 64, Sense::Unsigned, Mode::Bypass), Samples(512, 0),
        line("zero-block", "0000"
                           "00001"));
    add("zero-blocks", "the most negative reference sample: -4 in 3 bits is 100",
        params_of(3, 8, 1, Sense::Signed, Mode::UnitDelay), Samples(8, -4),
        line("zero-block", "0000"
                           "100"
                           "1"));
    add("zero-blocks", "negative reference sample: -1 in 3 bits is 111",
        params_of(3, 8, 1, Sense::Signed, Mode::UnitDelay), Samples(8, -1),
        line("zero-block", "0000"
                           "111"
                           "1"));
}

/// The cases of the options.
void add_option_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_encoder";
    const auto add = [&](const std::string &folder, const std::string &what, const Params &p,
                         const Samples &x, const std::string &out) {
        cases.add_worked(harness, folder, what, inputfmt::encoder::serialize(p, x), out);
    };
    // Second extension: n = 3, no reference sample; the block 0 0 0 0 0 0 0 1 has the gammas 0, 0,
    // 0 and 2: ID 0001 and "1" "1" "1" "001" make 10 bits, against 12 for k = 0 and 27 without
    // compression.
    add("options", "second extension wins with 10 bits",
        params_of(3, 8, 2, Sense::Unsigned, Mode::Bypass), Samples{0, 0, 0, 0, 0, 0, 0, 1},
        line("second-extension", "0001"
                                 "1"
                                 "1"
                                 "1"
                                 "001"));
    // A tie between no-compression and the second extension goes to no-compression (3.7.4 a):
    // Restricted set, n = 2, the block 1 1 1 1 0 1 1 0 has the gammas 4, 4, 2 and 1, so the second
    // extension is 2 + 5 + 5 + 3 + 2 = 17 bits and no-compression 1 + 16 = 17.
    add("options", "a tie between no-compression and the second extension: no-compression",
        params_of(2, 8, 1, Sense::Unsigned, Mode::Bypass, true), Samples{1, 1, 1, 1, 0, 1, 1, 0},
        line("no-compression", "1"
                               "01"
                               "01"
                               "01"
                               "01"
                               "00"
                               "01"
                               "01"
                               "00"));
    // Second extension with a reference sample: delta_1 = 0 (3.4.1). n = 4, the samples 5 5 5 5 5 5
    // 5 4 give 0 0 0 0 0 0 1 after the reference sample, so the gammas are 0, 0, 0 and 2:
    // 4 + 4 + 6 = 14 bits against 15 for k = 0.
    add("options", "second extension with a reference sample: 14 bits",
        params_of(4, 8, 1, Sense::Unsigned, Mode::UnitDelay), Samples{5, 5, 5, 5, 5, 5, 5, 4},
        line("second-extension", "0001"
                                 "0101"
                                 "1"
                                 "1"
                                 "1"
                                 "001"));
    // k = 0 with a reference sample: 5 5 6 5 5 5 5 5 give 0 2 1 0 0 0 0 after the reference: 3 + 4
    // + 10 = 17 bits against 19 for the second extension.
    add("options", "k = 0 with a reference sample: 17 bits",
        params_of(4, 8, 1, Sense::Unsigned, Mode::UnitDelay), Samples{5, 5, 6, 5, 5, 5, 5, 5},
        line("k0", "001"
                   "0101"
                   "1"
                   "001"
                   "01"
                   "1"
                   "1"
                   "1"
                   "1"));
    // No-compression with a reference sample: n = 3, 3 0 7 0 7 0 7 0 give 5 7 7 7 7 7 7: 3 + 3 +
    // 21 = 27 bits, every other option is longer.
    add("options", "no-compression with a reference sample: 27 bits",
        params_of(3, 8, 1, Sense::Unsigned, Mode::UnitDelay), Samples{3, 0, 7, 0, 7, 0, 7, 0},
        line("no-compression", "111"
                               "011"
                               "101"
                               "111"
                               "111"
                               "111"
                               "111"
                               "111"
                               "111"));
}

/// The cases of the segments.
void add_segment_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_encoder";
    const auto add = [&](const std::string &folder, const std::string &what, const Params &p,
                         const Samples &x, const std::string &out) {
        cases.add_worked(harness, folder, what, inputfmt::encoder::serialize(p, x), out);
    };
    const Params unit8 = params_of(8, 8, 1, Sense::Unsigned, Mode::UnitDelay);
    // Runs of all-zeros blocks inside segments: r = 3, seven blocks of 8 samples, n = 2, the
    // third block is 0 0 0 0 0 0 0 1. Intervals of blocks 0 to 2, 3 to 5 and 6. In the first, two
    // zero blocks (left 3, so not ROS: "01"), the third block, in the second three zero blocks
    // (the whole segment, but fewer than five: "001"), in the third one block ("1").
    Samples seven(56, 0);
    seven[23] = 1;
    add("segments", "r = 3: runs of 2, 3 and 1 blocks, cut at the ends of the intervals",
        params_of(2, 8, 3, Sense::Unsigned, Mode::Bypass), seven,
        line("zero-block", "0000"
                           "01") +
            line("second-extension", "0001"
                                     "1"
                                     "1"
                                     "1"
                                     "001") +
            line("zero-block", "0000"
                               "001") +
            line("zero-block", "0000"
                               "1"));
    // Five blocks at the end of the input are ROS, four are not (3.5.3).
    add("segments", "the input ends with a run of five blocks: ROS",
        params_of(2, 8, 64, Sense::Unsigned, Mode::Bypass), Samples(40, 0),
        line("zero-block", "0000"
                           "00001"));
    add("segments", "the input ends with a run of four blocks: not ROS",
        params_of(2, 8, 64, Sense::Unsigned, Mode::Bypass), Samples(32, 0),
        line("zero-block", "0000"
                           "0001"));
    // The padding of 2.2: 3 samples in a block of 8, padded with zeros after a bypass predictor.
    // The block is 0 0 1 0 0 0 0 0, the gammas are 0, 1, 0 and 0: 4 + 1 + 2 + 1 + 1 = 9 bits,
    // against 12 for k = 0.
    add("segments", "padding: three samples in a block of eight",
        params_of(3, 8, 1, Sense::Unsigned, Mode::Bypass), Samples{0, 0, 1},
        line("second-extension", "0001"
                                 "1"
                                 "01"
                                 "1"
                                 "1"));
    add("segments", "no samples: nothing is coded", unit8, Samples{}, "");
}

/// @param[in] x a seed.
/// @return the next number of a linear congruential generator.
std::uint64_t next_number(std::uint64_t x) {
    return x * 6364136223846793005ULL + 1442695040888963407ULL;
}

/// Samples for the cases that have no expected output: runs of equal samples (zero blocks),
/// small steps and jumps over the whole range.
///
/// @param[in] p valid parameters.
/// @param[in] count how many samples.
/// @param[in] seed the generator seed.
/// @return the samples.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): how many samples and the seed
Samples synthesize(const Params &p, std::size_t count, std::uint64_t seed) {
    const std::int64_t lowest = inputfmt::encoder::minimum(p);
    const std::int64_t size = inputfmt::encoder::range(p);
    Samples out;
    std::int64_t x = lowest + size / 2;
    std::uint64_t state = seed;
    while (out.size() < count) {
        state = next_number(state);
        const std::uint64_t pick = (state >> 40U) % 16U;
        state = next_number(state);
        const auto raw = static_cast<std::int64_t>(state >> 33U);
        if (pick < 8U) {
            // a run of equal samples
            for (std::uint64_t i = 0; i < (state >> 20U) % 70U + 1U && out.size() < count; ++i) {
                out.push_back(x);
            }
        } else if (pick < 14U) {
            x = lowest + (((x - lowest + raw % 7 - 3) % size + size) % size);
            out.push_back(x);
        } else {
            x = lowest + raw % size;
            out.push_back(x);
        }
    }
    return out;
}

/// The cases that have no expected output: properties only.
void add_synthetic_cases(gen121::Cases &cases) {
    struct Case {
        std::uint32_t n;
        std::uint32_t j;
        std::uint32_t r;
        Sense sense;
        Mode mode;
        bool restricted;
        std::size_t count;
    };
    // NOLINTBEGIN(modernize-use-designated-initializers): rows in the order of the struct
    const std::vector<Case> list{
        {8, 16, 4, Sense::Unsigned, Mode::UnitDelay, false, 700},
        {1, 8, 3, Sense::Unsigned, Mode::UnitDelay, false, 200},
        {1, 8, 70, Sense::Unsigned, Mode::Bypass, true, 1500},
        {2, 8, 1, Sense::Unsigned, Mode::Absent, true, 300},
        {3, 32, 2, Sense::Signed, Mode::UnitDelay, true, 500},
        {4, 64, 9, Sense::Signed, Mode::Bypass, true, 900},
        {5, 16, 100, Sense::Unsigned, Mode::UnitDelay, true, 2000},
        {9, 8, 5, Sense::Signed, Mode::UnitDelay, false, 400},
        {12, 64, 64, Sense::Unsigned, Mode::Absent, false, 1000},
        {16, 16, 7, Sense::Signed, Mode::UnitDelay, false, 600},
        {17, 32, 1, Sense::Unsigned, Mode::UnitDelay, false, 300},
        {24, 8, 130, Sense::Signed, Mode::Bypass, false, 1200},
        {31, 16, 3, Sense::Unsigned, Mode::UnitDelay, false, 200},
        {32, 8, 4, Sense::Unsigned, Mode::UnitDelay, false, 250},
        {32, 64, 4096, Sense::Signed, Mode::UnitDelay, false, 4096},
        {32, 32, 2, Sense::Signed, Mode::Bypass, false, 300},
        {13, 8, 1, Sense::Unsigned, Mode::UnitDelay, false, 21},
        {6, 16, 1, Sense::Signed, Mode::UnitDelay, true, 0},
        {7, 64, 4096, Sense::Unsigned, Mode::UnitDelay, false, 1},
    };
    // NOLINTEND(modernize-use-designated-initializers)
    std::uint64_t seed = 12345U;
    for (const Case &c : list) {
        const Params p = params_of(c.n, c.j, c.r, c.sense, c.mode, c.restricted);
        const Samples samples = synthesize(p, c.count, seed++);
        const std::string what = "n = " + gen::num(c.n) + ", J = " + gen::num(c.j) +
                                 ", r = " + gen::num(c.r) + ", " + gen::num(c.count) + " samples";
        const Bytes input = inputfmt::encoder::serialize(p, samples);
        cases.add("fuzz_encoder", "synthetic", what, input);
        cases.add("fuzz_roundtrip", "synthetic", what, input);
        // A stream made by the literal model, to be decoded: the whole stream and the stream cut.
        const Samples padded = literal121::pad(p, samples);
        std::string text;
        for (const literal121::Cds &cds : literal121::encode(p, padded)) {
            text += cds.bits;
        }
        Bytes bytes((text.size() + 7U) / 8U, 0U);
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '1') {
                bytes[i / 8U] = static_cast<std::uint8_t>(bytes[i / 8U] | (0x80U >> (i % 8U)));
            }
        }
        const auto trim = static_cast<std::uint8_t>(bytes.size() * 8U - text.size());
        if (bytes.size() <= inputfmt::decode::kMaxStreamBytes) {
            cases.add("fuzz_decode", "synthetic", what + ", the stream of the literal coder",
                      inputfmt::decode::serialize(p, static_cast<std::uint32_t>(samples.size()),
                                                  bytes, trim));
        }
    }
}

/// @param[in] bits characters '0' and '1'; blanks are skipped.
/// @param[out] bytes the bits packed, the first bit the most significant.
/// @param[out] trim the number of bits missing from the last byte.
void pack(std::string_view bits, Bytes &bytes, std::uint8_t &trim) {
    bytes.clear();
    std::size_t count = 0;
    for (const char bit : bits) {
        if (bit == ' ') {
            continue;
        }
        if (count % 8U == 0U) {
            bytes.push_back(0);
        }
        if (bit == '1') {
            bytes.back() = static_cast<std::uint8_t>(bytes.back() | (0x80U >> (count % 8U)));
        }
        ++count;
    }
    trim = static_cast<std::uint8_t>(bytes.size() * 8U - count);
}

void add_refused_decoder_cases(gen121::Cases &cases);

/// The hand-made cases of the decoder.
void add_hand_made_decoder_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_decode";
    const auto add = [&](const std::string &folder, const std::string &what, const Params &p,
                         std::uint32_t count, std::string_view bits, const std::string &out) {
        Bytes bytes;
        std::uint8_t trim = 0;
        pack(bits, bytes, trim);
        cases.add_worked(harness, folder, what, inputfmt::decode::serialize(p, count, bytes, trim),
                         out);
    };
    const Params bypass3 = params_of(3, 8, 4096, Sense::Unsigned, Mode::Bypass);
    const Params unit8 = params_of(8, 8, 1, Sense::Unsigned, Mode::UnitDelay);
    const std::string zeros7 = times(7, "0\n");

    add("streams", "the second-extension block of the coder cases", bypass3, 8, "0001111001",
        zeros7 + "1\ndone 10 bits\n");
    add("streams", "the Green Book example (k = 5 with a reference sample)", unit8, 8,
        "110"
        "01100101"
        "11111"
        "0000001"
        "00001"
        "00000"
        "00001"
        "00010"
        "00011"
        "00100"
        "11111"
        "11011",
        "101\n101\n100\n101\n99\n101\n223\n100\ndone 63 bits\n");
    add("streams", "negative reference sample, 8 samples",
        params_of(3, 8, 1, Sense::Signed, Mode::UnitDelay), 8,
        "0000"
        "111"
        "1",
        times(8, "-1\n") + "done 8 bits\n");
    add("streams", "the most negative reference sample, -4, 8 samples",
        params_of(3, 8, 1, Sense::Signed, Mode::UnitDelay), 8,
        "0000"
        "100"
        "1",
        times(8, "-4\n") + "done 8 bits\n");
    add("streams", "second extension with a reference sample",
        params_of(4, 8, 1, Sense::Unsigned, Mode::UnitDelay), 8,
        "0001"
        "0101"
        "1"
        "1"
        "1"
        "001",
        times(7, "5\n") + "4\ndone 14 bits\n");
    add("streams", "no-compression, Restricted set, n = 2",
        params_of(2, 8, 1, Sense::Unsigned, Mode::Bypass, true), 8,
        "1"
        "01"
        "01"
        "01"
        "01"
        "00"
        "01"
        "01"
        "00",
        "1\n1\n1\n1\n0\n1\n1\n0\ndone 17 bits\n");
    add("streams", "three zero blocks in one coded data set", bypass3, 24,
        "0000"
        "001",
        times(24, "0\n") + "done 7 bits\n");
    add("streams", "ROS with five blocks left: 40 samples", bypass3, 40,
        "0000"
        "00001",
        times(40, "0\n") + "done 9 bits\n");
    add("streams", "no samples", bypass3, 0, "", "done 0 bits\n");
}

/// The cases of the decoder whose bits have a meaning that no encoder gives them: an option that is
/// not the shortest (3.7.3), an all-zeros block that is not coded by the zero-block option (3.7.2),
/// and a segment that is not coded as 3.5.3 says; with their accepted neighbors.
void add_refused_choice_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_decode";
    const auto add = [&](const std::string &folder, const std::string &what, const Params &p,
                         std::uint32_t count, std::string_view bits, const std::string &out) {
        Bytes bytes;
        std::uint8_t trim = 0;
        pack(bits, bytes, trim);
        cases.add_worked(harness, folder, what, inputfmt::decode::serialize(p, count, bytes, trim),
                         out);
    };
    const Params plain8 = params_of(8, 8, 4096, Sense::Unsigned, Mode::Absent);
    add("refused", "k = 2 takes 27 bits where k = 0 takes 19", plain8, 8,
        "011"
        "11111111"
        "0101010101010101",
        "invalid\n");
    add("refused", "second extension takes 24 bits where k = 0 takes 19", plain8, 8,
        "0001"
        "00001"
        "00001"
        "00001"
        "00001",
        "invalid\n");
    add("refused", "no-compression takes 67 bits where k = 0 takes 19", plain8, 8,
        "111"
        "0000000100000001000000010000000100000001000000010000000100000001",
        "invalid\n");
    add("refused", "k = 0 takes 12 bits where second extension takes 10", plain8, 8,
        "001"
        "1111111"
        "01",
        "invalid\n");
    add("refused", "a block of zeros coded with k = 0", plain8, 8,
        "001"
        "11111111",
        "invalid\n");
    add("refused", "zeros after a reference sample coded with k = 0",
        params_of(8, 8, 1, Sense::Unsigned, Mode::UnitDelay), 8,
        "001"
        "01100100"
        "1111111",
        "invalid\n");
}

/// The cases of the decoder about options of equal length: the one of 3.7.4 is accepted and the
/// others are refused (no-compression, then the second extension, then the smallest k).
void add_tie_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_decode";
    const auto add = [&](const std::string &folder, const std::string &what, const Params &p,
                         std::uint32_t count, std::string_view bits, const std::string &out) {
        Bytes bytes;
        std::uint8_t trim = 0;
        pack(bits, bytes, trim);
        cases.add_worked(harness, folder, what, inputfmt::decode::serialize(p, count, bytes, trim),
                         out);
    };
    const Params bypass3 = params_of(3, 8, 4096, Sense::Unsigned, Mode::Bypass);
    const Params plain8 = params_of(8, 8, 4096, Sense::Unsigned, Mode::Absent);
    // Eight ones take 19 bits with k = 0 and with k = 1: ID, then one or two bits each.
    add("streams", "k = 0 on a tie with k = 1", plain8, 8,
        "001"
        "0101010101010101",
        times(8, "1\n") + "done 19 bits\n");
    add("refused", "k = 1 on a tie with k = 0", plain8, 8,
        "010"
        "11111111"
        "11111111",
        "invalid\n");
    // 1, 1, 0, 1 and four zeros: the pairs have gamma 4, 2, 0, 0.
    add("streams", "second extension on a tie with k = 0", plain8, 8,
        "0001"
        "00001"
        "001"
        "11",
        "1\n1\n0\n1\n0\n0\n0\n0\ndone 14 bits\n");
    add("refused", "k = 0 on a tie with the second extension", plain8, 8,
        "001"
        "01011011111",
        "invalid\n");
    // Eight twos of 3 bits take 27 bits with no-compression, k = 0, k = 1 and k = 2.
    add("streams", "no-compression on a tie with every split", bypass3, 8,
        "111"
        "010010010010010010010010",
        times(8, "2\n") + "done 27 bits\n");
    add("refused", "k = 0 on a tie with no-compression", bypass3, 8,
        "001"
        "001001001001001001001001",
        "invalid\n");
}

/// The cases of the decoder about the padding of the last block (2.2): the samples after the last
/// one preprocess to zero.
void add_padding_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_decode";
    const auto add = [&](const std::string &folder, const std::string &what, const Params &p,
                         std::uint32_t count, std::string_view bits, const std::string &out) {
        Bytes bytes;
        std::uint8_t trim = 0;
        pack(bits, bytes, trim);
        cases.add_worked(harness, folder, what, inputfmt::decode::serialize(p, count, bytes, trim),
                         out);
    };
    const Params bypass3 = params_of(3, 8, 4096, Sense::Unsigned, Mode::Bypass);
    const Params unit8 = params_of(8, 8, 1, Sense::Unsigned, Mode::UnitDelay);
    // The second-extension block 1, 0, 0, 0, 0, 0, 0, 0: the pairs have gamma 1, 0, 0, 0.
    add("streams", "three samples of a block of eight, the padding preprocesses to zero", bypass3,
        3,
        "0001"
        "01"
        "111",
        "1\n0\n0\ndone 9 bits\n");
    // The block 0, 0, 0, 0, 0, 0, 0, 1: the last pair has gamma 2.
    add("refused", "three samples of a block of eight, the last padded one is 1", bypass3, 3,
        "0001"
        "111001",
        "invalid\n");
    add("streams", "one sample with a reference, the padding repeats it", unit8, 1,
        "0000"
        "01100100"
        "1",
        "100\ndone 13 bits\n");
    add("refused", "one sample with a reference, the first padded delta is 1", unit8, 1,
        "0001"
        "01100100"
        "001111",
        "invalid\n");
}

/// The cases of the decoder about how a segment is coded (3.5.3): ROS, and one codeword for each
/// sequence of all-zeros blocks; with their accepted neighbors.
void add_refused_segment_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_decode";
    const auto add = [&](const std::string &folder, const std::string &what, const Params &p,
                         std::uint32_t count, std::string_view bits, const std::string &out) {
        Bytes bytes;
        std::uint8_t trim = 0;
        pack(bits, bytes, trim);
        cases.add_worked(harness, folder, what, inputfmt::decode::serialize(p, count, bytes, trim),
                         out);
    };
    const Params bypass3 = params_of(3, 8, 4096, Sense::Unsigned, Mode::Bypass);
    // ROS denotes five blocks or more (3.5.3).
    add("refused", "ROS with one block left", bypass3, 8,
        "0000"
        "00001",
        "invalid\n");
    add("refused", "ROS with four blocks left", bypass3, 32,
        "0000"
        "00001",
        "invalid\n");
    // A sequence of all-zeros blocks within a segment has one codeword (3.5.3).
    add("refused", "two blocks of zeros in two codewords", bypass3, 16,
        "0000"
        "1"
        "0000"
        "1",
        times(8, "0\n") + "invalid\n");
    add("streams", "two codewords of zeros in two intervals of one block",
        params_of(3, 8, 1, Sense::Unsigned, Mode::Bypass), 16,
        "0000"
        "1"
        "0000"
        "1",
        times(16, "0\n") + "done 10 bits\n");
    add("streams", "65 blocks of zeros: ROS for the first segment, then one block", bypass3, 520,
        "0000"
        "00001"
        "0000"
        "1",
        times(520, "0\n") + "done 14 bits\n");
    // The remainder of a segment of five blocks or more has the ROS codeword (3.5.3).
    add("refused", "the last five blocks counted instead of ROS", bypass3, 40,
        "0000"
        "000001",
        "invalid\n");
    add("streams", "five blocks counted where one more follows", bypass3, 48,
        "0000"
        "000001"
        "0001"
        "111001",
        times(47, "0\n") + "1\ndone 20 bits\n");
}

/// The cases of the decoder that are refused.
void add_refused_decoder_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_decode";
    const auto add = [&](const std::string &folder, const std::string &what, const Params &p,
                         std::uint32_t count, std::string_view bits, const std::string &out) {
        Bytes bytes;
        std::uint8_t trim = 0;
        pack(bits, bytes, trim);
        cases.add_worked(harness, folder, what, inputfmt::decode::serialize(p, count, bytes, trim),
                         out);
    };
    const Params bypass3 = params_of(3, 8, 4096, Sense::Unsigned, Mode::Bypass);
    const Params unit8 = params_of(8, 8, 1, Sense::Unsigned, Mode::UnitDelay);
    add("refused", "the stream is empty", bypass3, 8, "", "truncated\n");
    add("refused", "the coded data set is cut after nine bits", bypass3, 8, "000111100",
        "truncated\n");
    add("refused", "the reference sample is cut", unit8, 8,
        "0000"
        "0110",
        "truncated\n");
    add("refused", "second extension: the pair (4, 0) does not fit in 2 bits",
        params_of(2, 8, 1, Sense::Unsigned, Mode::Bypass, true), 8,
        "01"
        "00000000001",
        "invalid\n");
    add("refused", "second extension: the pair (0, 4) does not fit in 2 bits",
        params_of(2, 8, 1, Sense::Unsigned, Mode::Bypass, true), 8,
        "01"
        "00000000000000"
        "1",
        "invalid\n");
    add("refused", "a run of two blocks with one block left", bypass3, 8,
        "0000"
        "01",
        "invalid\n");
    add("refused", "a run of three blocks with two left", bypass3, 16,
        "0000"
        "001",
        "invalid\n");
    add("refused", "a run of 64 zeros in a codeword of the zero-block option", bypass3, 8,
        "0000" + std::string(64, '0') + "1", "invalid\n");
    add("refused", "k = 4 with n = 3: a value of 8", bypass3, 8,
        "101"
        "11111111"
        "1000",
        "invalid\n");
    add("refused", "k = 4 with n = 3: a high part of 3 is refused before the data ends", bypass3, 8,
        "101"
        "0001",
        "invalid\n");
    add("refused", "k = 0 with n = 3: a codeword of eight zeros", bypass3, 8,
        "001"
        "000000001",
        "invalid\n");
    add("refused", "second extension with a reference sample: delta_1 must be 0",
        params_of(3, 8, 1, Sense::Unsigned, Mode::UnitDelay), 8,
        "0001"
        "000"
        "01",
        "invalid\n");
    // The samples before a coded data set that is refused are delivered: the first block is a run
    // of one block and the second is cut.
    add("refused", "the first block is delivered, the second is cut",
        params_of(3, 8, 1, Sense::Unsigned, Mode::Bypass), 16,
        "0000"
        "1"
        "0001"
        "11",
        times(8, "0\n") + "truncated\n");
    add_refused_choice_cases(cases);
    add_refused_segment_cases(cases);
    add_tie_cases(cases);
    add_padding_cases(cases);
    // Parameters that are refused.
    Params p = params_of(3, 8, 1, Sense::Unsigned, Mode::UnitDelay);
    p.block_size = 12;
    cases.add_worked(harness, "refused", "J = 12", inputfmt::decode::serialize_raw(p),
                     "invalid parameters\n");
}

} // namespace

int main(int argc, char **argv) {
    gen121::Cases cases;
    add_hand_made_encoder_cases(cases);
    add_option_cases(cases);
    add_segment_cases(cases);
    add_synthetic_cases(cases);
    add_hand_made_decoder_cases(cases);
    add_refused_decoder_cases(cases);
    const gen121::Module module{.title = "Hand-made vectors of the block coder and the decoder",
                                .program = "ccsds121x0b3_gen_encoder_samples",
                                .harnesses = {"fuzz_encoder", "fuzz_roundtrip", "fuzz_decode"}};
    return gen121::run_generator_with_expected(module, cases, argc, argv);
}
