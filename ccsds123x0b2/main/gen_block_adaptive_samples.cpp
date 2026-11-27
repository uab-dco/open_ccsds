// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the block-adaptive coder: builds the hand-made cases of its harnesses with
// the input formats of fuzz/format_block_adaptive.hpp and writes them with their inventory. The
// coded data of the decode cases is written bit by bit from the format of CCSDS 121.0-B-2
// (tables 3-1, 3-2 and 5-1, figures 5-1 to 5-4), and the generator fails if the decoder does not
// give the status that each of these cases is made for.
//
// Usage: ccsds123x0b2_gen_block_adaptive_samples <sample dir> <inventory file>
// for the repository: ccsds123x0b2/sample ccsds123x0b2/doc/vectors-block_adaptive.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds123x0b2/block_adaptive/decoder.hpp>

#include "../fuzz/format_block_adaptive.hpp"
#include "../fuzz/simple_bit_stream.hpp"
#include "gen_support.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

namespace format = format_block_adaptive;
namespace ba = ccsds123::block_adaptive;
using Bytes = std::vector<std::uint8_t>;
using Samples = std::vector<std::uint32_t>;

/// Adds a case to the two harnesses that encode a sequence.
void add_encode(gen::Inventory &inventory, const std::string &folder,
                const std::string &description, const Bytes &bytes) {
    inventory.add("fuzz_block_adaptive_roundtrip", folder, description, bytes);
    inventory.add("fuzz_block_adaptive_reference", folder, description, bytes);
}

/// Extreme and invalid parameters.
void add_parameter_cases(gen::Inventory &inventory) {
    for (const unsigned n : {2U, 3U, 4U, 5U, 8U, 9U, 16U, 17U, 31U, 32U}) {
        for (const bool restricted : {false, true}) {
            if (restricted && n > 5U) {
                continue;
            }
            const std::uint32_t largest = ba::max_sample(n);
            Bytes bytes = format::make_header(n, 16, 4096, restricted);
            format::put_maximum(bytes, 16);
            format::put_literal(bytes, n,
                                {0,       1, 0, 0, 1, 1, 2, 0, 0, 0, 3, 1, 0, 2, 1, 0,
                                 largest, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, largest});
            format::put_zeros(bytes, 48);
            format::put_repeat(bytes, 17, largest / 2);
            add_encode(inventory, "boundary",
                       "n = " + gen::num(n) + (restricted ? ", Restricted set" : ", Basic set") +
                           ": maximum, small, zero and middle values",
                       bytes);
        }
    }
    for (const unsigned j : {8U, 64U}) {
        for (const unsigned r : {1U, 4096U}) {
            Bytes bytes = format::make_header(32, j, r);
            format::put_maximum(bytes, j);
            format::put_zeros(bytes, std::size_t{3} * j);
            format::put_repeat(bytes, j, 1);
            add_encode(inventory, "boundary", "n = 32, J = " + gen::num(j) + ", r = " + gen::num(r),
                       bytes);
        }
    }
    struct Raw {
        unsigned n, j, r;
        const char *what;
    };
    for (const Raw &raw : {
             Raw{.n = 1, .j = 8, .r = 1, .what = "n below 2"},
             Raw{.n = 33, .j = 8, .r = 1, .what = "n above 32"},
             Raw{.n = 8, .j = 0, .r = 1, .what = "J = 0"},
             Raw{.n = 8, .j = 24, .r = 1, .what = "J = 24"},
             Raw{.n = 8, .j = 128, .r = 1, .what = "J = 128"},
             Raw{.n = 8, .j = 8, .r = 0, .what = "r = 0"},
             Raw{.n = 8, .j = 8, .r = 4097, .what = "r = 4097"},
             Raw{.n = 8, .j = 32, .r = 100, .what = "valid raw parameters"},
         }) {
        Bytes bytes = format::make_raw_header(raw.n, raw.j, raw.r);
        format::put_zeros(bytes, 5);
        add_encode(inventory, "parameters", raw.what, bytes);
    }
}

/// Runs of all-zeros blocks around segment, interval and sequence ends.
void add_zero_block_cases(gen::Inventory &inventory) {
    for (const unsigned run : {1U, 4U, 5U, 6U, 62U, 63U, 64U, 65U, 128U, 129U}) {
        Bytes at_end = format::make_header(8, 8, 4096);
        format::put_zeros(at_end, std::size_t{8} * run);
        add_encode(inventory, "zero_blocks",
                   "only " + gen::num(run) + " all-zeros blocks, ended by the sequence", at_end);
        Bytes followed = at_end;
        format::put_repeat(followed, 8, 5);
        add_encode(inventory, "zero_blocks",
                   gen::num(run) + " all-zeros blocks, then a block of fives", followed);
    }
    for (const unsigned before : {1U, 59U, 60U, 63U}) {
        Bytes bytes = format::make_header(8, 8, 4096);
        format::put_repeat(bytes, std::size_t{8} * before, 3);
        format::put_zeros(bytes, std::size_t{8} * (64U - before));
        format::put_repeat(bytes, 8, 3);
        add_encode(inventory, "zero_blocks",
                   gen::num(before) + " non-zero blocks, zeros to the end of the segment", bytes);
    }
    for (const unsigned r : {1U, 4U, 5U, 63U, 64U, 65U, 100U, 128U}) {
        Bytes bytes = format::make_header(4, 8, r);
        format::put_zeros(bytes, std::size_t{8} * 210U);
        add_encode(inventory, "zero_blocks", "210 all-zeros blocks with r = " + gen::num(r), bytes);
    }
    Bytes longest = format::make_header(16, 8, 4096);
    format::put_zeros(longest, std::size_t{8} * 4097U);
    add_encode(inventory, "zero_blocks", "4097 all-zeros blocks with r = 4096", longest);
    Bytes largest = format::make_header(16, 64, 4096);
    format::put_zeros(largest, format::kMaxSamples - 1U);
    add_encode(inventory, "zero_blocks", "the longest sequence of the format, J = 64", largest);
}

/// Each option, ties between options, and the padding of the last block.
void add_option_cases(gen::Inventory &inventory) {
    const auto literal_case = [&](unsigned n, const std::string &what, const Samples &samples) {
        Bytes bytes = format::make_header(n, 8, 64);
        format::put_literal(bytes, n, samples);
        add_encode(inventory, "options", what, bytes);
    };
    literal_case(8, "tie: Fundamental Sequence and k = 1 (all ones)", {1, 1, 1, 1, 1, 1, 1, 1});
    literal_case(8, "tie: second extension and Fundamental Sequence", {0, 1, 0, 1, 0, 1, 0, 0});
    literal_case(8, "tie: no compression, k = 6 and k = 7",
                 {127, 127, 127, 127, 127, 127, 127, 127});
    literal_case(8, "second extension: mostly zeros", {0, 0, 0, 1, 0, 0, 1, 0});
    literal_case(2, "second extension symbol above 2^n - 1", {0, 0, 0, 0, 0, 0, 3, 3});
    literal_case(8, "second extension: a pair with a sum above n J", {200, 200, 0, 0, 0, 0, 0, 0});
    for (const unsigned k : {1U, 7U, 14U, 28U, 29U}) {
        const std::uint32_t base = std::uint32_t{1} << k;
        literal_case(32, "sample splitting near k = " + gen::num(k),
                     {base, base + 1U, base - 1U, base, base + base / 2U, base, base / 2U, base});
    }
    for (const unsigned length : {0U, 1U, 7U, 8U, 9U}) {
        Bytes bytes = format::make_header(8, 8, 64);
        format::put_repeat(bytes, length, 9);
        add_encode(inventory, "padding", "sequence of " + gen::num(length) + " nines, J = 8",
                   bytes);
    }
    Bytes zeros_then_partial = format::make_header(8, 16, 64);
    format::put_zeros(zeros_then_partial, 16U * 4U + 1U);
    add_encode(inventory, "padding", "the padded last block completes a run of 5 zero blocks",
               zeros_then_partial);
}

/// Packs a string of '0' and '1' (spaces ignored) into bytes, the first bit most significant.
Bytes pack(const std::string &bits) {
    testing123::SimpleBitSink sink;
    for (const char bit : bits) {
        if (bit != ' ') {
            sink.write_bits(bit == '1' ? 1U : 0U, 1U);
        }
    }
    return sink.bytes();
}

/// @return the Fundamental Sequence codeword of m.
std::string fs(std::size_t m) { return std::string(m, '0') + "1"; }

/// @return the text repeated.
std::string repeat(const std::string &text, unsigned times) {
    std::string out;
    for (unsigned i = 0; i < times; ++i) {
        out += text;
    }
    return out;
}

/// A decode case with the status that it must give.
struct DecodeSpec {
    unsigned n = 8;
    unsigned r = 4096;
    std::size_t count = 8; ///< samples, with J = 8
    std::string bits;
    ba::Status status = ba::Status::Ok;
    bool restricted = false;
};

void add_decode(gen::Inventory &inventory, const std::string &folder,
                const std::string &description, const DecodeSpec &spec) {
    const Bytes bytes = format::make_decode_case(
        format::make_header(spec.n, 8, spec.r, spec.restricted), spec.count, pack(spec.bits));
    const format::DecodeCase parsed = format::parse_decode(bytes);
    ba::Decoder decoder;
    ba::Status status = decoder.init(parsed.header.params, parsed.sample_count);
    testing123::SimpleBitSource source(parsed.stream);
    for (std::size_t i = 0; i < parsed.sample_count && status == ba::Status::Ok; ++i) {
        std::uint32_t sample = 0;
        status = decoder.decode(source, sample);
    }
    if (status == ba::Status::Ok) {
        status = decoder.finish(source);
    }
    if (status != spec.status) {
        static_cast<void>(std::fprintf(stderr, "wrong status %d: %s\n", static_cast<int>(status),
                                       description.c_str()));
        std::abort();
    }
    inventory.add("fuzz_block_adaptive_decode", folder, description, bytes);
}

/// Coded data that a compliant encoder can write, as the one here writes it or not.
void add_valid_streams(gen::Inventory &inventory) {
    // With n = 8 and the Basic set, L = 3: zero block 0000, second extension 0001, FS 001,
    // k = 1 010, k = 5 110, no compression 111.
    add_decode(inventory, "valid", "no compression", {.bits = "111" + repeat("10000001", 8)});
    add_decode(inventory, "valid", "Fundamental Sequence", {.bits = "001" + repeat(fs(2), 8)});
    add_decode(inventory, "valid", "sample splitting k = 1",
               {.bits = "010" + repeat(fs(1), 8) + "10101010"});
    add_decode(inventory, "valid", "second extension, pair (0, 1) is symbol 2",
               {.bits = "0001" + fs(2) + repeat(fs(0), 3)});
    add_decode(inventory, "valid", "second extension with n = 16",
               {.n = 16, .bits = "00001" + fs(2) + repeat(fs(0), 3)});
    add_decode(inventory, "valid", "second extension with n = 32",
               {.n = 32, .bits = "000001" + fs(2) + repeat(fs(0), 3)});
    add_decode(inventory, "valid", "second extension on a tie with the Fundamental Sequence",
               {.bits = "0001" + fs(4) + fs(2) + repeat(fs(0), 2)});
    add_decode(inventory, "valid", "no compression on a tie with the second extension",
               {.n = 2, .bits = "1 01 01 01 01 00 01 01 00", .restricted = true});
    add_decode(inventory, "valid", "one zero block", {.bits = "0000 1"});
    add_decode(inventory, "valid", "ROS for a run of 5 that the sequence ends",
               {.count = 40, .bits = "0000 00001"});
    add_decode(inventory, "valid", "63 zero blocks, then a block",
               {.count = 512, .bits = "0000" + fs(63) + "001" + repeat(fs(1), 8)});
    add_decode(inventory, "valid", "ROS for a whole segment of 64, then one zero block",
               {.count = 520, .bits = "0000 00001 0000 1"});
    add_decode(inventory, "accepted", "a run of 2 as two runs of 1: segments of 1 block",
               {.count = 16, .bits = "0000 1 0000 1"});
    add_decode(inventory, "accepted", "two runs of 6 blocks: segments of 6 blocks",
               {.count = 96, .bits = "0000" + fs(6) + "0000" + fs(6)});
    add_decode(inventory, "accepted", "runs of 8 and 4 blocks: segments of 8 blocks",
               {.count = 96, .bits = "0000" + fs(8) + "0000 0001"});
    add_decode(inventory, "accepted", "runs apart from each other are no split",
               {.count = 120, .bits = "0000" + fs(6) + "001" + repeat(fs(1), 8) + "0000" + fs(8)});
    add_decode(inventory, "accepted", "a run of 6 at the segment end written as 6, not ROS",
               {.count = 48, .bits = "0000" + fs(6)});
    add_decode(inventory, "valid", "Restricted set, n = 2: no compression has identifier 1",
               {.n = 2, .bits = "1" + repeat("11", 8), .restricted = true});
    add_decode(inventory, "valid", "Restricted set, n = 4: k = 1 has identifier 10",
               {.n = 4, .bits = "10" + repeat(fs(1), 8) + repeat("1", 8), .restricted = true});
    add_decode(inventory, "valid", "fill bits after the last coded data set are not read",
               {.bits = "0000 1 0000000000000000"});
    add_decode(inventory, "valid", "empty sequence", {.count = 0, .bits = ""});
}

/// Coded data whose meaning is defined but that no compliant encoder writes.
void add_unselected_streams(gen::Inventory &inventory) {
    constexpr ba::Status kInvalid = ba::Status::InvalidCodedData;
    add_decode(inventory, "invalid", "k = 2 takes 27 bits where k = 0 takes 19",
               {.bits = "011" + repeat(fs(0), 8) + repeat("01", 8), .status = kInvalid});
    add_decode(inventory, "invalid", "k = 0 takes 12 bits where second extension takes 10",
               {.bits = "001" + repeat(fs(0), 7) + fs(1), .status = kInvalid});
    add_decode(inventory, "invalid", "k = 1 on a tie with the Fundamental Sequence",
               {.bits = "010" + repeat(fs(0), 8) + repeat("1", 8), .status = kInvalid});
    add_decode(inventory, "invalid", "Fundamental Sequence on a tie with the second extension",
               {.bits = "001 01 01 1 01 1 1 1 1", .status = kInvalid});
    add_decode(inventory, "invalid", "second extension on a tie with no compression",
               {.n = 2,
                .bits = "01" + fs(4) + fs(4) + fs(2) + fs(1),
                .status = kInvalid,
                .restricted = true});
    add_decode(inventory, "invalid", "all zeros coded without the zero-block option",
               {.bits = "001" + repeat(fs(0), 8), .status = kInvalid});
    add_decode(inventory, "invalid", "k = 5 with n = 2: longer than no compression",
               {.n = 2, .bits = "110" + repeat(fs(0), 8) + repeat("00011", 8), .status = kInvalid});
    add_decode(inventory, "invalid", "runs of 7 and 30 blocks: no segment size explains them",
               {.count = 296, .bits = "0000" + fs(7) + "0000" + fs(30), .status = kInvalid});
    add_decode(inventory, "invalid", "runs of 6 and 8 blocks: no segment size explains them",
               {.count = 112, .bits = "0000" + fs(6) + "0000" + fs(8), .status = kInvalid});
    add_decode(inventory, "invalid", "a third run leaves segments of 4, which the first crosses",
               {.count = 104, .bits = "0000" + fs(8) + "0000 0001 0000 1", .status = kInvalid});
}

/// Coded data that is refused.
void add_invalid_streams(gen::Inventory &inventory) {
    constexpr ba::Status kInvalid = ba::Status::InvalidCodedData;
    constexpr ba::Status kTruncated = ba::Status::TruncatedData;
    add_decode(inventory, "invalid", "ROS where only 4 blocks remain in the sequence",
               {.count = 32, .bits = "0000 00001", .status = kInvalid});
    add_decode(inventory, "invalid", "ROS where only 4 blocks remain in the interval",
               {.r = 4, .count = 80, .bits = "0000 00001", .status = kInvalid});
    add_decode(inventory, "invalid", "run of 2 where 1 block remains in the sequence",
               {.bits = "0000 01", .status = kInvalid});
    add_decode(inventory, "invalid", "run of 6 across the end of an interval of 5",
               {.r = 5, .count = 80, .bits = "0000" + fs(6), .status = kInvalid});
    add_decode(inventory, "invalid", "zero-block codeword above 63",
               {.count = 800, .bits = "0000" + fs(64), .status = kInvalid});
    add_decode(inventory, "invalid", "Fundamental Sequence value above 2^n - 1",
               {.n = 2, .bits = "001" + fs(4) + repeat(fs(0), 7), .status = kInvalid});
    add_decode(inventory, "invalid", "long Fundamental Sequence value above its limit",
               {.bits = "001" + fs(300), .status = kInvalid});
    add_decode(inventory, "invalid", "split bits that make a value above 2^n - 1",
               {.n = 2, .bits = "110" + repeat(fs(0), 8) + repeat("00100", 8), .status = kInvalid});
    add_decode(inventory, "invalid", "second-extension pair with a value above 2^n - 1",
               {.n = 2, .bits = "0001" + fs(14) + repeat(fs(0), 3), .status = kInvalid});
    add_decode(inventory, "invalid", "second-extension pair (4, 0): only the first is too large",
               {.n = 2, .bits = "0001" + fs(10) + repeat(fs(0), 3), .status = kInvalid});
    add_decode(inventory, "invalid", "second-extension symbol above the largest",
               {.n = 2, .bits = "0001" + fs(25) + repeat(fs(0), 3), .status = kInvalid});
    add_decode(inventory, "invalid", "non-zero padding in the last block",
               {.count = 7, .bits = "001" + repeat(fs(1), 8), .status = kInvalid});
    add_decode(inventory, "truncated", "no coded data at all", {.bits = "", .status = kTruncated});
    add_decode(inventory, "truncated", "ends inside a no-compression block",
               {.bits = "111" + repeat("1", 30), .status = kTruncated});
    add_decode(inventory, "truncated", "ends inside a run of zeros of a codeword",
               {.n = 32, .bits = "00001" + repeat("0", 200), .status = kTruncated});
    add_decode(inventory, "truncated", "ends inside the split bits",
               {.bits = "110" + repeat(fs(0), 8) + "000", .status = kTruncated});
    add_decode(inventory, "truncated", "ends inside the second extension",
               {.bits = "0001" + fs(0) + "00", .status = kTruncated});
    add_decode(inventory, "truncated", "second block missing",
               {.count = 16, .bits = "001" + repeat(fs(1), 8), .status = kTruncated});
}

} // namespace

int main(int argc, char **argv) {
    gen::Inventory inventory;
    add_parameter_cases(inventory);
    add_zero_block_cases(inventory);
    add_option_cases(inventory);
    add_valid_streams(inventory);
    add_unselected_streams(inventory);
    add_invalid_streams(inventory);
    const gen123::Module module = {.title = "Hand-made vectors of the block-adaptive coder",
                                   .program = "ccsds123x0b2_gen_block_adaptive_samples",
                                   .harnesses = {"fuzz_block_adaptive_roundtrip",
                                                 "fuzz_block_adaptive_reference",
                                                 "fuzz_block_adaptive_decode"}};
    return gen123::run_generator(module, inventory, argc, argv);
}
