// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the coding primitives: the hand-made cases of fuzz_counter, fuzz_run_length
// and fuzz_bit_extract, built with their input formats. Every expected output is written out here
// as text, derived by hand from table 5-1, equations 10, 11 and 21, figure 5-1 and the examples
// of 1.6.1; none of it is computed by the code under test.
//
// Usage: ccsds124x0b1_gen_primitive_samples <sample dir> <inventory file>
// for the repository: ccsds124x0b1/sample ccsds124x0b1/doc/vectors-primitives.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_bit_extract.hpp"
#include "../fuzz/format_counter.hpp"
#include "../fuzz/format_run_length.hpp"
#include "../fuzz/format_vector.hpp"
#include "gen_expected.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace counter = inputfmt::counter;
namespace run_length = inputfmt::run_length;
namespace bit_extract = inputfmt::bit_extract;
namespace spec = inputfmt::vector_spec;
using Bytes = std::vector<std::uint8_t>;

/// @param[in] bits characters '0' and '1'; blanks, which separate the fields, are skipped.
/// @return the stream with these bits.
counter::Stream stream_of(std::string_view bits) {
    counter::Stream stream;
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

/// @param[in] text a string with blanks that separate fields.
/// @return it without them, and with the newline that ends an output line.
std::string line(std::string_view text) {
    std::string out;
    std::ranges::copy_if(text, std::back_inserter(out), [](char c) { return c != ' '; });
    return out + "\n";
}

Bytes raw(const spec::Bits &vector) {
    Bytes record;
    spec::append_raw(record, vector);
    return record;
}

Bytes fill(std::uint32_t word) {
    Bytes record;
    spec::append_fill(record, word);
    return record;
}

Bytes flips(const std::vector<std::uint16_t> &positions) {
    Bytes record;
    spec::append_flips(record, positions);
    return record;
}

/// COUNT (5.2.2): the rows of table 5-1, their limits, and what is no codeword.
void add_counter_cases(gen124::Cases &cases) {
    const std::string harness = "fuzz_counter";
    const auto value_input = [](std::uint32_t value) {
        counter::Input in;
        in.value = static_cast<std::uint16_t>(value);
        return counter::serialize(in);
    };
    struct Worked {
        std::uint32_t value;
        const char *code;
    };
    // '110' then BIT_5(A - 2) from 2 to 33; '111' then BIT_E(A - 2) from 34, E of equation 9.
    for (const Worked &w :
         {Worked{.value = 1, .code = "0"}, Worked{.value = 2, .code = "110 00000"},
          Worked{.value = 3, .code = "110 00001"},
          Worked{.value = 5, .code = "110 00011"}, // holds BIT_5(3), the example of 1.6.1
          Worked{.value = 33, .code = "110 11111"}, Worked{.value = 34, .code = "111 100000"},
          Worked{.value = 35, .code = "111 100001"}, Worked{.value = 65, .code = "111 111111"},
          Worked{.value = 66, .code = "111 0 1000000"},
          Worked{.value = 65535, .code = "111 0000000000 1111111111111101"}}) {
        cases.add_worked(harness, "table", "A = " + gen::num(w.value), value_input(w.value),
                         line(w.code));
    }
    cases.add(harness, "boundary", "A = 32, the last but one of the short form", value_input(32));
    cases.add(harness, "boundary", "A = 65534", value_input(65534));
    // A - 2 gets one more bit between 2^k + 1 and 2^k + 2.
    for (unsigned k = 6; k <= 15; ++k) {
        for (const std::uint32_t value : {(1U << k) + 1U, (1U << k) + 2U}) {
            if (value != 65U && value != 66U) {
                cases.add(harness, "boundary", "A = " + gen::num(value), value_input(value));
            }
        }
    }
    counter::Input every;
    every.mode = counter::Mode::Every;
    cases.add(harness, "exhaustive", "every A from 1 to 65535", counter::serialize(every));

    const auto stream_input = [](std::string_view bits) {
        counter::Input in;
        in.mode = counter::Mode::Stream;
        in.stream = stream_of(bits);
        return counter::serialize(in);
    };
    struct Coded {
        const char *what;
        const char *bits;
        const char *output;
    };
    for (const Coded &c :
         {Coded{.what = "empty stream", .bits = "", .output = "truncated\n"},
          Coded{.what = "the '10' of RLE", .bits = "10", .output = "end\ntruncated\n"},
          Coded{.what = "codewords 1, 5, 34 and '10'",
                .bits = "0 11000011 111100000 10",
                .output = "1\n5\n34\nend\ntruncated\n"},
          Coded{.what = "one bit of a longer prefix", .bits = "1", .output = "truncated\n"},
          Coded{.what = "two bits of a longer prefix", .bits = "11", .output = "truncated\n"},
          Coded{.what = "cut inside BIT_5", .bits = "110 000", .output = "truncated\n"},
          Coded{.what = "cut inside BIT_E", .bits = "111 0 11", .output = "truncated\n"},
          Coded{.what = "cut after ten zeros of BIT_E",
                .bits = "111 0000000000",
                .output = "truncated\n"},
          Coded{
              .what = "eleven zeros after '111'", .bits = "111 00000000000", .output = "invalid\n"},
          Coded{.what = "A = 65536",
                .bits = "111 0000000000 1111111111111110",
                .output = "invalid\n"},
          Coded{.what = "A = 65537",
                .bits = "111 0000000000 1111111111111111",
                .output = "invalid\n"}}) {
        cases.add_worked(harness, "streams", c.what, stream_input(c.bits), c.output);
    }
}

/// RLE (5.2.3) of <v>. In RLE(<v>) the first count starts at bit 0 of v.
void add_run_length_cases(gen124::Cases &cases) {
    const std::string harness = "fuzz_run_length";
    const auto vector_input = [](std::uint32_t length, const Bytes &record) {
        return run_length::serialize_vector(static_cast<std::uint16_t>(length), record);
    };

    // Figure 5-1 without the part behind its ellipsis: the vector a is, from its most
    // significant bit, 0001 000001 1 000001 00001 0000001 001 and sixteen zeros; the counts are
    // 4, 6, 1, 6, 5, 7 and 3. Here v = <a>, so bit i of v is character i of a: ones at 3, 9, 10,
    // 16, 21, 28 and 31 of 48 bits.
    cases.add_worked(harness, "standard", "figure 5-1 without the elided part",
                     vector_input(48, raw(spec::ones_at(48, {3, 9, 10, 16, 21, 28, 31}))),
                     line("11000010 11000100 0 11000100 11000011 11000101 11000001 10"));
    // Counts 1 and 2.
    cases.add_worked(harness, "standard", "v = 101: counts 1 and 2",
                     vector_input(3, raw(spec::from_text("101"))), line("0 11000000 10"));

    for (const std::uint32_t length : {1U, 33U, 65535U}) {
        cases.add_worked(harness, "extremes", "F = " + gen::num(length) + ", no '1'",
                         vector_input(length, flips({})), line("10"));
    }
    for (const std::uint32_t length : {1U, 31U, 32U, 33U, 63U, 64U, 65U}) {
        cases.add_worked(harness, "extremes", "F = " + gen::num(length) + ", all ones",
                         vector_input(length, fill(0xFFFFFFFFU)),
                         std::string(length, '0') + "10\n");
    }
    cases.add(harness, "extremes", "F = 65535, all ones", vector_input(65535, fill(0xFFFFFFFFU)));
    for (const std::uint32_t word : {0x55555555U, 0xAAAAAAAAU}) {
        for (const std::uint32_t length : {64U, 65U, 65535U}) {
            cases.add(harness, "extremes",
                      "F = " + gen::num(length) + ", alternating from " +
                          (word == 0x55555555U ? "'1'" : "'0'"),
                      vector_input(length, fill(word)));
        }
    }
    cases.add_worked(harness, "extremes", "single '1' at bit 0", vector_input(65535, flips({0})),
                     line("0 10"));
    cases.add_worked(harness, "extremes", "single '1' at bit 65534: A = 65535",
                     vector_input(65535, flips({65534})),
                     line("111 0000000000 1111111111111101 10"));

    cases.add_worked(harness, "counts", "'1' at 31 and 32, on both sides of a word boundary",
                     vector_input(34, flips({31, 32})), line("11011110 0 10"));
    cases.add_worked(harness, "counts", "counts 33 and 34", vector_input(67, flips({32, 66})),
                     line("11011111 111100000 10"));
    cases.add_worked(harness, "counts", "counts 65 and 66", vector_input(131, flips({64, 130})),
                     line("111111111 11101000000 10"));
    cases.add(harness, "counts", "a word without ones between two ones",
              vector_input(96, flips({0, 95})));
}

/// The reading of RLE: what is accepted, what is truncated and what no vector gives.
void add_run_length_stream_cases(gen124::Cases &cases) {
    const std::string harness = "fuzz_run_length";
    struct Coded {
        const char *what;
        std::uint16_t length;
        const char *bits;
        const char *output;
    };
    for (const Coded &c :
         {Coded{.what = "empty code", .length = 1, .bits = "10", .output = "positions:\n"},
          Coded{.what = "bits after '10' are left alone",
                .length = 8,
                .bits = "10 1111111",
                .output = "positions:\n"},
          Coded{.what = "position F - 1",
                .length = 4,
                .bits = "11000010 10",
                .output = "positions: 3\n"},
          Coded{.what = "positions 4 and F - 1",
                .length = 8,
                .bits = "11000011 11000001 10",
                .output = "positions: 4 7\n"},
          Coded{.what = "first position at F",
                .length = 4,
                .bits = "11000011 10",
                .output = "invalid\n"},
          Coded{.what = "later position at F",
                .length = 8,
                .bits = "11000011 11000010 10",
                .output = "invalid\n"},
          Coded{.what = "one more run than bits",
                .length = 2,
                .bits = "0 0 0 10",
                .output = "invalid\n"},
          Coded{.what = "empty stream", .length = 8, .bits = "", .output = "truncated\n"},
          Coded{.what = "no '10'", .length = 8, .bits = "0 0", .output = "truncated\n"},
          Coded{.what = "cut inside '10'", .length = 8, .bits = "0 1", .output = "truncated\n"},
          Coded{.what = "no codeword after a run",
                .length = 65535,
                .bits = "0 111 00000000000",
                .output = "invalid\n"}}) {
        cases.add_worked(harness, "streams", c.what,
                         run_length::serialize_stream(c.length, stream_of(c.bits)), c.output);
    }
}

/// BE (5.2.4) and the mask transform of equation 21.
void add_bit_extract_cases(gen124::Cases &cases) {
    const std::string harness = "fuzz_bit_extract";
    const auto input = [](std::uint32_t length, const Bytes &a, const Bytes &b, const Bytes &c) {
        return bit_extract::serialize(static_cast<std::uint16_t>(length), a, b, c);
    };
    const auto text = [](const char *a) { return raw(spec::from_text(a)); };

    // The ones of b are at g0 = 3 and g1 = 1, so BE(a, b) = a1 a3 = '10'. BE(<a>, <b>) takes a3
    // then a1. a XOR (a<<) = 10110 XOR 01100.
    cases.add_worked(harness, "standard", "a = 10110, b = 01010: the order of BE",
                     input(5, text("10110"), text("01010"), text("11111")), "10\n01\n11010\n");
    // The vector of the examples of 1.6.1: a<< = 01110 and <a> = 11101, which is BE(a, 11111).
    cases.add_worked(harness, "standard", "the vector of the examples of 1.6.1, all of it",
                     input(5, text("10111"), text("11111"), text("00000")),
                     "11101\n10111\n11001\n");
    cases.add_worked(harness, "standard", "b without a '1': BE is empty",
                     input(5, text("11111"), text("00000"), text("10101")), "\n\n00001\n");
    cases.add_worked(harness, "standard", "F = 1", input(1, text("1"), text("1"), text("1")),
                     "1\n1\n1\n");

    // 34 bits: a has ones at 33, 31 and 0; b selects 33, 32, 31 and 0. a<< has ones at 32 and 1
    // (the one of bit 33 is dropped).
    cases.add_worked(harness, "words", "F = 34, selected bits on both sides of a word boundary",
                     input(34, flips({33, 31, 0}), flips({33, 32, 31, 0}), fill(0xA5A5A5A5U)),
                     "1101\n1011\n111" + std::string(29, '0') + "11\n");

    for (const std::uint32_t length : {31U, 32U, 33U, 63U, 64U, 65U}) {
        const std::string f = "F = " + gen::num(length);
        cases.add(harness, "words", f + ", select all",
                  input(length, fill(0x9E3779B9U), fill(0xFFFFFFFFU), fill(0x0F0F0F0FU)));
        cases.add(harness, "words", f + ", alternating selection",
                  input(length, fill(0x12345678U), fill(0xAAAAAAAAU), fill(0xFFFFFFFFU)));
        cases.add(harness, "words", f + ", transform that carries across every word",
                  input(length, fill(0x80000001U), fill(0x80000001U), flips({0})));
    }
    cases.add(harness, "extremes", "F = 65535, select all",
              input(65535, fill(0xDEADBEEFU), fill(0xFFFFFFFFU), fill(0xFFFFFFFFU)));
    cases.add(harness, "extremes", "F = 65535, one selected bit at each end",
              input(65535, flips({0, 65534}), flips({0, 65534}), flips({})));
}

} // namespace

int main(int argc, char **argv) {
    gen124::Cases cases;
    add_counter_cases(cases);
    add_run_length_cases(cases);
    add_run_length_stream_cases(cases);
    add_bit_extract_cases(cases);
    const gen124::Module module{
        .title = "Hand-made vectors of the coding primitives",
        .program = "ccsds124x0b1_gen_primitive_samples",
        .harnesses = {"fuzz_counter", "fuzz_run_length", "fuzz_bit_extract"}};
    return gen124::run_generator_with_expected(module, cases, argc, argv);
}
