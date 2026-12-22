// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the coding primitives: the hand-made cases of fuzz_fs, fuzz_mapper,
// fuzz_second_ext, fuzz_zero_block and fuzz_ids, built with their input formats. Every expected
// output is written out here as text, derived by hand from tables 3-1, 3-2 and 5-1, equations
// 3.4.1 and 4.4 and the example and the decoding table of the Green Book (CCSDS 120.0-G-4, 3.2.3.3,
// 3.3.3, 5.4); none of it is computed by the code under test. Plain repetition of a character
// (a run of zeros) and decimal text are made with the STL.
//
// Usage: ccsds121x0b3_gen_primitive_samples <sample dir> <inventory file>
// for the repository: ccsds121x0b3/sample ccsds121x0b3/doc/vectors-primitives.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_fs.hpp"
#include "../fuzz/format_ids.hpp"
#include "../fuzz/format_mapper.hpp"
#include "../fuzz/format_second_ext.hpp"
#include "../fuzz/format_zero_block.hpp"
#include "gen_expected.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Bytes = std::vector<std::uint8_t>;
using ccsds121::PreprocessorMode;
using ccsds121::Sense;

/// @param[in] bits characters '0' and '1'; blanks, which separate the fields, are skipped.
/// @return the bits as the bytes of a stream, with the trim that makes it as long as the text.
template <typename Stream> Stream stream_of(std::string_view bits) {
    Stream stream;
    std::size_t count = 0;
    for (const char bit : bits) {
        if (bit == ' ') {
            continue;
        }
        inputfmt::require(bit == '0' || bit == '1');
        if (count % 8 == 0) {
            stream.bytes.push_back(0);
        }
        if (bit == '1') {
            stream.bytes.back() =
                static_cast<std::uint8_t>(stream.bytes.back() | (0x80U >> (count % 8)));
        }
        ++count;
    }
    stream.trim = static_cast<std::uint8_t>(stream.bytes.size() * 8 - count);
    return stream;
}

/// @param[in] zeros the number of zeros.
/// @return the FS codeword with that many zeros, as text.
std::string fs(std::size_t zeros) { return std::string(zeros, '0') + "1"; }

// fuzz_fs ------------------------------------------------------------------------------------

void add_fs_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_fs";
    namespace format = inputfmt::fs;

    // Table 3-1: m = 0 to 2 as printed, 3 from the Green Book example of four symbols (3.2.1),
    // and the lengths around the pieces of 32 bits that the code writes.
    for (const std::uint32_t m :
         {0U, 1U, 2U, 3U, 4U, 7U, 8U, 15U, 16U, 31U, 32U, 33U, 63U, 64U, 65U, 255U, 256U, 65535U}) {
        cases.add_worked(harness, "table", "m = " + gen::num(m), format::serialize_value(m),
                         fs(m) + "\n");
    }
    cases.add(harness, "table", "every m up to 300 and the powers of two",
              format::serialize_every());

    cases.add_worked(harness, "long",
                     "m = 2^32 - 1, the longest codeword of a sample (n = 32, k = 0)",
                     format::serialize_long(32, 0), "long m=4294967295 bits=4294967296\n");
    cases.add_worked(harness, "long", "m = 2^32, the largest value that write_fs accepts",
                     format::serialize_long(32, 1), "long m=4294967296 bits=4294967297\n");
    cases.add_worked(harness, "long", "m = 2^31 - 1", format::serialize_long(31, 0),
                     "long m=2147483647 bits=2147483648\n");
    cases.add_worked(harness, "long", "m = 33, just over one piece", format::serialize_long(5, 2),
                     "long m=33 bits=34\n");

    using Stream = format::Stream;
    const auto stream = [](std::uint32_t limit, std::string_view bits) {
        return format::serialize_stream(limit, stream_of<Stream>(bits));
    };
    cases.add_worked(harness, "streams", "the four symbols of the Green Book, limit 100",
                     stream(100, "1 01 001 0001"), "0\n1\n2\n3\ntruncated\n");
    cases.add_worked(harness, "streams", "a codeword with more zeros than the limit",
                     stream(2, "0001"), "invalid\n");
    cases.add_worked(harness, "streams", "a codeword with exactly the limit zeros",
                     stream(3, "0001 1"), "3\n0\ntruncated\n");
    cases.add_worked(harness, "streams", "the stream ends inside a codeword", stream(100, "001 00"),
                     "2\ntruncated\n");
    cases.add_worked(harness, "streams", "an empty stream", stream(100, ""), "truncated\n");
    cases.add_worked(harness, "streams", "33 zeros and a one, across a piece of 32",
                     stream(100, fs(33)), "33\ntruncated\n");
    cases.add_worked(harness, "streams",
                     "40 zeros and no one, limit 5: whole pieces over the limit",
                     stream(5, std::string(40, '0')), "invalid\n");
    cases.add_worked(harness, "streams", "40 zeros and no one, limit 40: not over the limit",
                     stream(40, std::string(40, '0')), "truncated\n");
    cases.add_worked(harness, "streams", "the limit is 0", stream(0, "1 1 01"), "0\n0\ninvalid\n");
}

// fuzz_mapper --------------------------------------------------------------------------------

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of the format
Bytes mapper_map(std::uint32_t n, Sense sense, std::int64_t predicted, std::int64_t x) {
    return inputfmt::mapper::serialize(inputfmt::mapper::Mode::Map, n, sense, predicted, x);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of the format
Bytes mapper_unmap(std::uint32_t n, Sense sense, std::int64_t predicted, std::int64_t delta) {
    return inputfmt::mapper::serialize(inputfmt::mapper::Mode::Unmap, n, sense, predicted, delta);
}

void add_mapper_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_mapper";
    const auto map = mapper_map;
    const auto unmap = mapper_unmap;

    // The example of the Green Book (3.3.3), n = 8, unsigned: x, xhat, theta, delta.
    struct Row {
        std::int64_t x;
        std::int64_t predicted;
        std::int64_t theta;
        std::int64_t delta;
    };
    // NOLINTBEGIN(modernize-use-designated-initializers): rows of numbers in the order of their
    // struct
    const Row rows[] = {{101, 101, 101, 0}, {100, 101, 101, 1}, {101, 100, 100, 2},
                        {99, 101, 101, 3},  {101, 99, 99, 4},   {223, 101, 101, 223},
                        {100, 223, 32, 155}};
    // NOLINTEND(modernize-use-designated-initializers)
    for (const Row &row : rows) {
        const std::string what =
            "x = " + gen::num(static_cast<unsigned long long>(row.x)) +
            ", xhat = " + gen::num(static_cast<unsigned long long>(row.predicted));
        cases.add_worked(harness, "green-book", what, map(8, Sense::Unsigned, row.predicted, row.x),
                         "delta " + std::to_string(row.delta) + " theta " +
                             std::to_string(row.theta) + "\n");
        cases.add_worked(harness, "green-book-inverse", what + ", inverse",
                         unmap(8, Sense::Unsigned, row.predicted, row.delta),
                         "x " + std::to_string(row.x) + " theta " + std::to_string(row.theta) +
                             "\n");
    }
}

void add_mapper_small_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_mapper";
    const auto map = mapper_map;
    const auto unmap = mapper_unmap;

    // Small resolutions, worked from the three cases of the equation.
    // n = 1, unsigned: x in {0, 1}. xhat = 0: theta = min(0, 1) = 0; xhat = 1: theta = min(1, 0) =
    // 0.
    cases.add_worked(harness, "small", "n = 1 unsigned, xhat = 0, x = 1",
                     map(1, Sense::Unsigned, 0, 1), "delta 1 theta 0\n");
    cases.add_worked(harness, "small", "n = 1 unsigned, xhat = 1, x = 0",
                     map(1, Sense::Unsigned, 1, 0), "delta 1 theta 0\n");
    cases.add_worked(harness, "small", "n = 1 unsigned, xhat = 1, x = 1",
                     map(1, Sense::Unsigned, 1, 1), "delta 0 theta 0\n");
    cases.add_worked(harness, "small", "n = 1 unsigned, xhat = 0, delta = 1, inverse",
                     unmap(1, Sense::Unsigned, 0, 1), "x 1 theta 0\n");
    // n = 2, signed: x in -2 to 1. xhat = 0: theta = min(2, 1) = 1.
    cases.add_worked(harness, "small", "n = 2 signed, xhat = 0, x = 1", map(2, Sense::Signed, 0, 1),
                     "delta 2 theta 1\n");
    cases.add_worked(harness, "small", "n = 2 signed, xhat = 0, x = -1",
                     map(2, Sense::Signed, 0, -1), "delta 1 theta 1\n");
    cases.add_worked(harness, "small", "n = 2 signed, xhat = 0, x = -2",
                     map(2, Sense::Signed, 0, -2), "delta 3 theta 1\n");
    cases.add_worked(harness, "small", "n = 2 signed, xhat = 0, x = 0", map(2, Sense::Signed, 0, 0),
                     "delta 0 theta 1\n");
    cases.add_worked(harness, "small", "n = 2 signed, xhat = 0, delta = 3, inverse",
                     unmap(2, Sense::Signed, 0, 3), "x -2 theta 1\n");
    // n = 8 signed: x in -128 to 127. xhat = 127: theta = 0; x = 126: error -1, third case, 1.
    cases.add_worked(harness, "small", "n = 8 signed, xhat = 127, x = 126",
                     map(8, Sense::Signed, 127, 126), "delta 1 theta 0\n");
    cases.add_worked(harness, "small", "n = 8 signed, xhat = -128, x = -128",
                     map(8, Sense::Signed, -128, -128), "delta 0 theta 0\n");
    cases.add_worked(harness, "small", "n = 8 signed, xhat = -1, x = 1",
                     map(8, Sense::Signed, -1, 1), "delta 4 theta 127\n");
}

void add_mapper_extreme_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_mapper";
    namespace format = inputfmt::mapper;
    const auto map = mapper_map;
    const auto unmap = mapper_unmap;

    // n = 32: the ends of the range.
    cases.add_worked(harness, "extremes", "n = 32 unsigned, xhat = 0, x = 2^32 - 1",
                     map(32, Sense::Unsigned, 0, 4294967295LL), "delta 4294967295 theta 0\n");
    cases.add_worked(harness, "extremes", "n = 32 unsigned, xhat = 2^32 - 1, x = 0",
                     map(32, Sense::Unsigned, 4294967295LL, 0), "delta 4294967295 theta 0\n");
    cases.add_worked(harness, "extremes", "n = 32 signed, xhat = -2^31, x = 2^31 - 1",
                     map(32, Sense::Signed, -2147483648LL, 2147483647LL),
                     "delta 4294967295 theta 0\n");
    cases.add_worked(harness, "extremes", "n = 32 signed, xhat = 2^31 - 1, x = -2^31",
                     map(32, Sense::Signed, 2147483647LL, -2147483648LL),
                     "delta 4294967295 theta 0\n");
    cases.add_worked(harness, "extremes", "n = 32 unsigned, xhat = 2^31, x = 2^31 + 5",
                     map(32, Sense::Unsigned, 2147483648LL, 2147483653LL),
                     "delta 10 theta 2147483647\n");
    cases.add_worked(
        harness, "extremes", "n = 32 unsigned, xhat = 2^31 - 1, x = 2^32 - 1, inverse of 2^32 - 1",
        unmap(32, Sense::Unsigned, 2147483647LL, 4294967295LL), "x 4294967295 theta 2147483647\n");
    cases.add(harness, "every", "n up to 8, both senses, every pair and every value",
              format::serialize_every());
}

// fuzz_second_ext ----------------------------------------------------------------------------

void add_second_ext_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_second_ext";
    namespace format = inputfmt::second_ext;

    // gamma = (a + b)(a + b + 1) / 2 + b.
    struct Pair {
        std::uint32_t n;
        std::uint32_t first;
        std::uint32_t second;
        const char *gamma;
    };
    // NOLINTBEGIN(modernize-use-designated-initializers): rows of numbers in the order of their
    // struct
    const Pair pairs[] = {{8, 0, 0, "0"},
                          {8, 1, 0, "1"},
                          {8, 0, 1, "2"},
                          {8, 2, 0, "3"},
                          {8, 1, 1, "4"},
                          {8, 0, 2, "5"},
                          {8, 3, 0, "6"},
                          {8, 2, 1, "7"},
                          {8, 1, 2, "8"},
                          {8, 0, 3, "9"},
                          {8, 255, 255, "130560"},
                          {1, 1, 1, "4"},
                          {32, 4294967295U, 0, "9223372034707292160"},
                          {32, 0, 4294967295U, "9223372039002259455"},
                          {32, 4294967295U, 1, "saturated"},
                          {32, 2147483648U, 2147483648U, "saturated"},
                          {32, 2147483647U, 2147483648U, "9223372036854775808"},
                          {32, 2147483647U, 2147483647U, "9223372032559808512"}};
    // NOLINTEND(modernize-use-designated-initializers)
    for (const Pair &p : pairs) {
        cases.add_worked(harness, "pairs",
                         "n = " + gen::num(p.n) + ", pair (" + gen::num(p.first) + ", " +
                             gen::num(p.second) + ")",
                         format::serialize_pair(p.n, p.first, p.second),
                         std::string("gamma ") + p.gamma + "\n");
    }
}

void add_second_ext_table_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_second_ext";
    namespace format = inputfmt::second_ext;

    // The decoding table of the Green Book (5.4, table 5-1): the first and last gamma of each row.
    struct Row {
        std::uint32_t gamma;
        std::uint32_t beta;
        std::uint32_t ms;
    };
    // NOLINTBEGIN(modernize-use-designated-initializers): rows of numbers in the order of their
    // struct
    const Row rows[] = {{0, 0, 0},   {1, 1, 1},   {2, 1, 1},   {3, 2, 3},   {4, 2, 3},
                        {5, 2, 3},   {6, 3, 6},   {9, 3, 6},   {10, 4, 10}, {14, 4, 10},
                        {15, 5, 15}, {20, 5, 15}, {21, 6, 21}, {27, 6, 21}, {28, 7, 28},
                        {35, 7, 28}, {36, 8, 36}, {44, 8, 36}};
    // NOLINTEND(modernize-use-designated-initializers)
    for (const Row &row : rows) {
        const std::uint32_t second = row.gamma - row.ms; // delta_(2j) = gamma - ms
        const std::uint32_t first = row.beta - second;   // delta_(2j-1) = beta - delta_(2j)
        cases.add_worked(harness, "green-book-table", "gamma = " + gen::num(row.gamma) + ", n = 8",
                         format::serialize_inverse(8, row.gamma),
                         "beta " + std::to_string(row.beta) + " ms " + std::to_string(row.ms) +
                             " first " + std::to_string(first) + " second " +
                             std::to_string(second) + "\n");
    }
}

void add_second_ext_refused_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_second_ext";
    namespace format = inputfmt::second_ext;

    // The inverse of a codeword value that no n-bit pair gives.
    cases.add_worked(harness, "refused", "gamma = 10, n = 2: delta_(2j-1) = 4 does not fit",
                     format::serialize_inverse(2, 10), "beta 4 ms 10 first 4 second 0 invalid\n");
    cases.add_worked(harness, "refused", "gamma = 5, n = 1: delta_(2j) = 2 does not fit",
                     format::serialize_inverse(1, 5), "beta 2 ms 3 first 0 second 2 invalid\n");
    cases.add_worked(harness, "refused", "gamma = 3, n = 1: delta_(2j-1) = 2 does not fit",
                     format::serialize_inverse(1, 3), "beta 2 ms 3 first 2 second 0 invalid\n");
    // The largest value that the inverse accepts: beta = 2^32 - 1, delta_(2j) = beta.
    cases.add_worked(
        harness, "extremes", "the largest gamma that the inverse accepts, n = 32",
        format::serialize_inverse(32, (std::uint64_t{1} << 63U) + (std::uint64_t{1} << 31U) - 1U),
        "beta 4294967295 ms 9223372034707292160 first 0 second 4294967295\n");
    cases.add_worked(harness, "extremes", "the first gamma of the row beta = 2^32 - 1, n = 32",
                     format::serialize_inverse(32, 9223372034707292160ULL),
                     "beta 4294967295 ms 9223372034707292160 first 4294967295 second 0\n");
    cases.add(harness, "every", "all pairs for n up to 6, the table rows up to 5000, the ends",
              format::serialize_every());
}

// fuzz_zero_block ----------------------------------------------------------------------------

/// @param[in] count the blocks of a run.
/// @param[in] ros whether the run is coded as ROS.
/// @return the line "zero <count> <kind> <bits>" for it, with the codeword of table 3-2: count - 1
///         zeros and a one for 1 to 4 blocks, count zeros and a one for 5 to 63, "00001" for ROS.
std::string zero_line(unsigned count, bool ros) {
    const std::string bits = ros ? "00001" : fs(count < 5 ? count - 1U : count);
    return "zero " + std::to_string(count) + (ros ? " ros " : " fs ") + bits + "\n";
}

/// @param[in] interval r.
/// @param[in] flags 'N' for a block that is not all zeros, '.' for an all-zeros block.
/// @return the input of fuzz_zero_block with these blocks.
Bytes zero_blocks_input(std::uint32_t interval, std::string_view flags) {
    std::vector<bool> nonzero;
    std::ranges::transform(flags, std::back_inserter(nonzero),
                           [](char flag) { return flag == 'N'; });
    return inputfmt::zero_block::serialize_blocks(interval, nonzero);
}

void add_zero_block_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_zero_block";
    namespace format = inputfmt::zero_block;

    // Table 3-2, in a segment of 64 blocks (the run does not reach its end, except for 64).
    for (const unsigned count : {1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 63U}) {
        cases.add_worked(harness, "table-3-2", "run of " + gen::num(count) + " blocks, 64 left",
                         format::serialize_run(count, 64),
                         "fs " + fs(count < 5 ? count - 1U : count) + "\n");
    }
    cases.add_worked(harness, "table-3-2", "run of 64 blocks, 64 left: the whole segment, ROS",
                     format::serialize_run(64, 64), "ros 00001\n");
    // ROS in smaller segments (3.5.3: also in the last segment of an interval or of the input).
    for (const unsigned count : {5U, 6U, 10U, 63U}) {
        cases.add_worked(harness, "ros",
                         "run of " + gen::num(count) + " blocks, " + gen::num(count) +
                             " left: the rest of a short segment",
                         format::serialize_run(count, count), "ros 00001\n");
    }
    // A run of 1 to 4 blocks that ends its segment is not ROS (it needs five or more).
    for (const unsigned count : {1U, 2U, 3U, 4U}) {
        cases.add_worked(harness, "ros",
                         "run of " + gen::num(count) + " blocks, " + gen::num(count) +
                             " left: too short for ROS",
                         format::serialize_run(count, count), "fs " + fs(count - 1U) + "\n");
    }
    cases.add_worked(harness, "ros", "run of 5 blocks, 6 left: not the rest of the segment",
                     format::serialize_run(5, 6), "fs 000001\n");
    cases.add_worked(harness, "ros", "run of 63 blocks, 64 left: one block short of the end",
                     format::serialize_run(63, 64), "fs " + fs(63) + "\n");

    // Blocks of an input. Flags: 'N' a block that is not all zeros, '.' an all-zeros block.
    const auto blocks = zero_blocks_input;
    const std::string sixty_four_ros = "zero 64 ros 00001\n";
    // Green Book 3.2.3.3, figure 3-4: 200 blocks all zero (after the unit-delay predictor,
    // the first block is zero apart from its reference sample): segments of 64, 64, 64 and 8, each
    // one ROS.
    cases.add_worked(harness, "green-book",
                     "200 blocks, r = 200, all zeros: segments 64, 64, 64, 8",
                     blocks(200, std::string(200, '.')),
                     sixty_four_ros + sixty_four_ros + sixty_four_ros + "zero 8 ros 00001\n");

    cases.add_worked(harness, "segments", "r = 64, 64 blocks, all zeros",
                     blocks(64, std::string(64, '.')), sixty_four_ros);
    cases.add_worked(harness, "segments", "r = 4096, 1024 blocks, all zeros: sixteen segments",
                     blocks(4096, std::string(1024, '.')), [&] {
                         std::string out;
                         for (int i = 0; i < 16; ++i) {
                             out += sixty_four_ros;
                         }
                         return out;
                     }());
    cases.add_worked(
        harness, "segments", "r = 64, 130 blocks, all zeros: intervals of 64, 64 and 2",
        blocks(64, std::string(130, '.')), sixty_four_ros + sixty_four_ros + "zero 2 fs 01\n");
    cases.add_worked(harness, "segments", "r = 3, 7 blocks, all zeros: intervals of 3, 3 and 1",
                     blocks(3, std::string(7, '.')), "zero 3 fs 001\nzero 3 fs 001\nzero 1 fs 1\n");
    cases.add_worked(harness, "segments",
                     "r = 1, 3 blocks, all zeros: every block its own interval", blocks(1, "..."),
                     "zero 1 fs 1\nzero 1 fs 1\nzero 1 fs 1\n");
    cases.add_worked(harness, "segments", "r = 65, 65 blocks, 63 zeros inside the first segment",
                     blocks(65, "N" + std::string(63, '.') + "N"),
                     "block\n" + zero_line(63, true) + "block\n");
    cases.add_worked(harness, "segments", "r = 128, 128 blocks, all zeros: two full segments",
                     blocks(128, std::string(128, '.')), sixty_four_ros + sixty_four_ros);
    cases.add_worked(harness, "segments",
                     "r = 100, 150 blocks, all zeros: 64, 36, 50 (the second interval has 50)",
                     blocks(100, std::string(150, '.')),
                     sixty_four_ros + "zero 36 ros 00001\nzero 50 ros 00001\n");
    cases.add_worked(harness, "segments", "r = 10, 20 blocks, all zeros: two short segments",
                     blocks(10, std::string(20, '.')), "zero 10 ros 00001\nzero 10 ros 00001\n");
}

void add_zero_run_at_end_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_zero_block";
    const auto blocks = zero_blocks_input;

    // Runs of c all-zeros blocks at the end of a segment of 64 blocks, after 64 - c other blocks.
    for (const unsigned count : {1U, 2U, 3U, 4U, 5U, 6U, 63U}) {
        std::string expected;
        for (unsigned i = 0; i < 64U - count; ++i) {
            expected += "block\n";
        }
        expected += zero_line(count, count >= 5U);
        cases.add_worked(
            harness, "run-at-end",
            "r = 64, a run of " + gen::num(count) + " all-zeros blocks ends the segment",
            blocks(64, std::string(64 - count, 'N') + std::string(count, '.')), expected);
    }
    // The same in a segment of 10 blocks (r = 10).
    for (const unsigned count : {1U, 2U, 3U, 4U, 5U, 6U, 9U, 10U}) {
        std::string expected;
        for (unsigned i = 0; i < 10U - count; ++i) {
            expected += "block\n";
        }
        expected += zero_line(count, count >= 5U);
        cases.add_worked(
            harness, "run-at-end-short",
            "r = 10, a run of " + gen::num(count) + " all-zeros blocks ends the segment",
            blocks(10, std::string(10 - count, 'N') + std::string(count, '.')), expected);
    }
}

void add_zero_run_inside_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_zero_block";
    const auto blocks = zero_blocks_input;

    // Runs inside a segment, between blocks that are not all zeros.
    for (const unsigned count : {1U, 2U, 3U, 4U, 5U, 6U, 62U}) {
        cases.add_worked(harness, "run-inside",
                         "r = 64, a run of " + gen::num(count) +
                             " all-zeros blocks between two other blocks",
                         blocks(64, "N" + std::string(count, '.') + "N"),
                         "block\n" + zero_line(count, false) + "block\n");
    }
    cases.add_worked(
        harness, "run-inside", "r = 64, runs of 3 and 5 and a block, then the rest zeros",
        blocks(64, "..."
                   "N"
                   "....."
                   "N" +
                       std::string(54, '.')),
        zero_line(3, false) + "block\n" + zero_line(5, false) + "block\n" + zero_line(54, true));
    cases.add_worked(harness, "run-inside",
                     "r = 64, the input ends inside the segment: 5 zeros are its rest",
                     blocks(64, "NN....."), "block\nblock\n" + zero_line(5, true));
    cases.add_worked(harness, "run-inside",
                     "r = 64, the input ends inside the segment: 4 zeros are not ROS",
                     blocks(64, "NN...."), "block\nblock\n" + zero_line(4, false));
    cases.add_worked(harness, "run-inside", "r = 64, no zero blocks", blocks(64, "NNNN"),
                     "block\nblock\nblock\nblock\n");
    cases.add_worked(harness, "run-inside", "no blocks", blocks(7, ""), "");
    cases.add_worked(harness, "run-inside", "r = 4, a run is cut at the end of each interval",
                     blocks(4, "N..N"
                               "...."
                               "..N."),
                     "block\n" + zero_line(2, false) + "block\n" + zero_line(4, false) +
                         zero_line(2, false) + "block\n" + zero_line(1, false));
}

void add_zero_decode_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_zero_block";
    namespace format = inputfmt::zero_block;

    // Decoding: streams of codewords with the segment's remaining blocks fixed.
    using Stream = format::Stream;
    const auto stream = [](std::uint32_t left, std::string_view bits) {
        return format::serialize_stream(left, stream_of<Stream>(bits));
    };
    cases.add_worked(harness, "decode", "table 3-2 in order, 64 left",
                     stream(64, "1 01 001 0001 00001 000001"),
                     "count 1\ncount 2\ncount 3\ncount 4\ncount 64\ncount 5\ntruncated\n");
    cases.add_worked(harness, "decode", "a run longer than the rest of the segment",
                     stream(3, "0001"), "invalid\n");
    cases.add_worked(harness, "decode", "ROS with four blocks left: it denotes five or more",
                     stream(4, "00001"), "invalid\n");
    cases.add_worked(harness, "decode", "ROS with five blocks left", stream(5, "00001"),
                     "count 5\ntruncated\n");
    cases.add_worked(harness, "decode",
                     "a count of the whole rest of a segment: ROS or not is the caller's",
                     stream(8, "000000001"), "count 8\ntruncated\n");
    cases.add_worked(harness, "decode", "63 zeros: a run of 63 blocks", stream(64, fs(63)),
                     "count 63\ntruncated\n");
    cases.add_worked(harness, "decode", "64 zeros: more than the table has", stream(64, fs(64)),
                     "invalid\n");
    cases.add_worked(harness, "decode", "the stream ends inside a codeword", stream(64, "000"),
                     "truncated\n");
    cases.add_worked(harness, "decode", "an empty stream", stream(64, ""), "truncated\n");
    cases.add_worked(harness, "decode", "a run of 2 blocks with 1 left", stream(1, "01"),
                     "invalid\n");
    cases.add_worked(harness, "decode", "a run of 1 block with 1 left", stream(1, "1"),
                     "count 1\ntruncated\n");
    cases.add(harness, "every", "every run, and the decoding of every number of zeros",
              format::serialize_every());
}

// fuzz_ids -----------------------------------------------------------------------------------

/// @param[in] n resolution.
/// @param[in] restricted the set.
/// @return valid parameters, with the other fields at their default.
ccsds121::Params params_of(std::uint32_t n, bool restricted) {
    ccsds121::Params p;
    p.resolution = n;
    p.restricted = restricted;
    return p;
}

/// Table 5-1, one column per string, as the output of the harness lists it.
const char *const kColumn12 =
    "column restricted-1-2\nzero-block 00\nsecond-extension 01\nno-compression 1\n";
const char *const kColumn34 = "column restricted-3-4\nzero-block 000\nsecond-extension 001\nk0 "
                              "01\nk1 10\nno-compression 11\n";
const char *const kColumn8 =
    "column up-to-8\nzero-block 0000\nsecond-extension 0001\nk0 001\nk1 010\nk2 011\nk3 100\n"
    "k4 101\nk5 110\nno-compression 111\n";
const char *const kColumn16 =
    "column up-to-16\nzero-block 00000\nsecond-extension 00001\nk0 0001\nk1 0010\nk2 0011\n"
    "k3 0100\nk4 0101\nk5 0110\nk6 0111\nk7 1000\nk8 1001\nk9 1010\nk10 1011\nk11 1100\n"
    "k12 1101\nk13 1110\nno-compression 1111\n";

/// @return the column of n > 16 as the harness lists it: k = 0 to 29 have the IDs 00001 to 11110.
std::string column32() {
    std::string out = "column up-to-32\nzero-block 000000\nsecond-extension 000001\n";
    for (unsigned k = 0; k < 30; ++k) {
        std::string bits;
        for (unsigned bit = 5; bit != 0; --bit) {
            bits.push_back((((k + 1U) >> (bit - 1U)) & 1U) != 0U ? '1' : '0');
        }
        out += "k" + std::to_string(k) + " " + bits + "\n";
    }
    return out + "no-compression 11111\n";
}

void add_ids_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_ids";
    namespace format = inputfmt::ids;
    const std::string column_32 = column32();

    struct Column {
        std::uint32_t n;
        bool restricted;
        std::string listing;
    };
    // NOLINTBEGIN(modernize-use-designated-initializers): rows of numbers in the order of their
    // struct
    const std::vector<Column> columns{
        {1, true, kColumn12},  {2, true, kColumn12},   {3, true, kColumn34},
        {4, true, kColumn34},  {5, true, kColumn8},    {8, true, kColumn8},
        {9, true, kColumn16},  {16, true, kColumn16},  {17, true, column_32},
        {32, true, column_32}, {1, false, kColumn8},   {2, false, kColumn8},
        {3, false, kColumn8},  {4, false, kColumn8},   {8, false, kColumn8},
        {9, false, kColumn16}, {16, false, kColumn16}, {17, false, column_32},
        {32, false, column_32}};
    // NOLINTEND(modernize-use-designated-initializers)
    for (const Column &c : columns) {
        const std::string what =
            "n = " + gen::num(c.n) + (c.restricted ? ", Restricted set" : ", Basic set");
        cases.add_worked(harness, "table-5-1", what,
                         format::serialize_coded(params_of(c.n, c.restricted)), c.listing);
    }
    cases.add(harness, "table-5-1", "every n and set", format::serialize_every());
}

void add_ids_refused_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_ids";
    namespace format = inputfmt::ids;

    // Refused parameters, each range on its own.
    const auto refused = [&](const std::string &what, const ccsds121::Params &p) {
        cases.add_worked(harness, "refused", what, format::serialize_raw(p), "invalid\n");
    };
    ccsds121::Params p;
    p.resolution = 0;
    refused("n = 0", p);
    p = ccsds121::Params{};
    p.resolution = 33;
    refused("n = 33", p);
    p.resolution = 255;
    refused("n = 255", p);
    for (const std::uint32_t j : {0U, 4U, 7U, 9U, 12U, 24U, 48U, 65U, 128U, 255U}) {
        p = ccsds121::Params{};
        p.block_size = j;
        refused("J = " + gen::num(j), p);
    }
    p = ccsds121::Params{};
    p.reference_interval = 0;
    refused("r = 0", p);
    p.reference_interval = 4097;
    refused("r = 4097", p);
    p.reference_interval = 65535;
    refused("r = 65535", p);
    p = ccsds121::Params{};
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange): a refused raw value is the case
    p.sense = static_cast<Sense>(2);
    refused("data sense 2", p);
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange): a refused raw value is the case
    p.sense = static_cast<Sense>(255);
    refused("data sense 255", p);
    p = ccsds121::Params{};
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange): a refused raw value is the case
    p.preprocessor = static_cast<PreprocessorMode>(3);
    refused("preprocessor mode 3", p);
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange): a refused raw value is the case
    p.preprocessor = static_cast<PreprocessorMode>(255);
    refused("preprocessor mode 255", p);
    p = ccsds121::Params{};
    p.preprocessor = PreprocessorMode::Absent;
    p.sense = Sense::Signed;
    refused("signed samples without a preprocessor", p);
}

void add_ids_limit_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_ids";
    namespace format = inputfmt::ids;
    const std::string column_32 = column32();

    // The limits of every range, accepted.
    const auto accepted = [&](const std::string &what, const ccsds121::Params &q,
                              const std::string &listing) {
        cases.add_worked(harness, "limits", what, format::serialize_raw(q), listing);
    };
    ccsds121::Params p;
    p.resolution = 1;
    p.block_size = 8;
    p.reference_interval = 1;
    accepted("n = 1, J = 8, r = 1", p, kColumn8);
    p.resolution = 32;
    p.block_size = 64;
    p.reference_interval = 4096;
    accepted("n = 32, J = 64, r = 4096", p, column_32);
    p.block_size = 16;
    accepted("J = 16", p, column_32);
    p.block_size = 32;
    accepted("J = 32", p, column_32);
    p.preprocessor = PreprocessorMode::Bypass;
    p.sense = Sense::Signed;
    accepted("bypass predictor with signed samples", p, column_32);
    p.preprocessor = PreprocessorMode::Absent;
    p.sense = Sense::Unsigned;
    accepted("no preprocessor, unsigned samples", p, column_32);
}

void add_ids_stream_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_ids";
    namespace format = inputfmt::ids;

    // Streams of IDs.
    using Stream = format::Stream;
    const auto stream = [](std::uint32_t n, bool restricted, std::string_view bits) {
        return format::serialize_stream(n, restricted, stream_of<Stream>(bits));
    };
    cases.add_worked(
        harness, "streams", "n = 8: every kind of ID, then the end",
        stream(8, false, "0000 0001 001 010 011 100 101 110 111"),
        "zero-block\nsecond-extension\nk0\nk1\nk2\nk3\nk4\nk5\nno-compression\ntruncated\n");
    cases.add_worked(
        harness, "streams", "n = 1 Restricted: the three IDs", stream(1, true, "00 01 1 1 00"),
        "zero-block\nsecond-extension\nno-compression\nno-compression\nzero-block\ntruncated\n");
    cases.add_worked(harness, "streams", "n = 4 Restricted: the five IDs",
                     stream(4, true, "000 001 01 10 11"),
                     "zero-block\nsecond-extension\nk0\nk1\nno-compression\ntruncated\n");
    cases.add_worked(harness, "streams", "n = 32: the stream ends inside an ID",
                     stream(32, false, "00001 000"), "k0\ntruncated\n");
    cases.add_worked(harness, "streams", "n = 32: k = 15, k = 29 and no-compression",
                     stream(32, false, "10000 11110 11111"),
                     "k15\nk29\nno-compression\ntruncated\n");
    cases.add_worked(harness, "streams", "n = 16: k = 13 and k = 6", stream(16, false, "1110 0111"),
                     "k13\nk6\ntruncated\n");
    cases.add_worked(harness, "streams", "an empty stream", stream(8, false, ""), "truncated\n");
}

} // namespace

int main(int argc, char **argv) {
    gen121::Cases cases;
    add_fs_cases(cases);
    add_mapper_cases(cases);
    add_mapper_small_cases(cases);
    add_mapper_extreme_cases(cases);
    add_second_ext_cases(cases);
    add_second_ext_table_cases(cases);
    add_second_ext_refused_cases(cases);
    add_zero_block_cases(cases);
    add_zero_run_at_end_cases(cases);
    add_zero_run_inside_cases(cases);
    add_zero_decode_cases(cases);
    add_ids_cases(cases);
    add_ids_refused_cases(cases);
    add_ids_limit_cases(cases);
    add_ids_stream_cases(cases);
    const gen121::Module module{
        .title = "Hand-made vectors of the coding primitives",
        .program = "ccsds121x0b3_gen_primitive_samples",
        .harnesses = {"fuzz_fs", "fuzz_mapper", "fuzz_second_ext", "fuzz_zero_block", "fuzz_ids"}};
    return gen121::run_generator_with_expected(module, cases, argc, argv);
}
