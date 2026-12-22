// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the library: the cases of fuzz_adapters, fuzz_tools_roundtrip and
// fuzz_tools_decode.
//
// The expected outputs are output vectors in octets. They were worked out by hand from equations
// 6 to 22, with the octet layouts of the raw vectors and of the framed stream,
// and are typed below; the bits of each one are in the comment before it, with
// a blank between fields. Nothing here is taken from what the code computes. If the library
// disagrees with one of them, the difference is to be settled against the text.
//
// Usage: ccsds124x0b1_gen_library_samples <sample dir> <inventory file>
// for the repository: ccsds124x0b1/sample ccsds124x0b1/doc/vectors-library.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_adapters.hpp"
#include "../fuzz/format_encoder.hpp"
#include "../fuzz/format_tools_decode.hpp"
#include "gen_expected.hpp"
#include "gen_streams.hpp"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace format = inputfmt::encoder;
using format::Builder;
using gen124::Bytes;
using gen124::flips;
using gen124::lines;
using gen124::params;
using gen124::same;
using gen124::vec;

const std::string kAdapters = "fuzz_adapters";
const std::string kRoundtrip = "fuzz_tools_roundtrip";
const std::string kDecode = "fuzz_tools_decode";

/// The vector "A" of ASCII, 0x41, and "C", 0x43: they differ in bit 1.
constexpr const char *kLetterA = "01000001";
constexpr const char *kLetterC = "01000011";

// fuzz_adapters
// ------------------------------------------------------------------------------------------------

/// @return writes of every width from 0 to 32 bits with changing values: 33 * 5 bytes.
Bytes every_width() {
    Bytes ops;
    for (unsigned width = 0; width <= 32; ++width) {
        ops.push_back(static_cast<std::uint8_t>(width));
        for (unsigned j = 0; j < 4; ++j) {
            ops.push_back(static_cast<std::uint8_t>(width * 37U + j * 101U + 11U));
        }
    }
    return ops;
}

/// @return peeks and skips of changing widths for the source.
Bytes reads(unsigned count) {
    Bytes ops;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned width = (i * 13U + 1U) % 33U;
        ops.push_back(static_cast<std::uint8_t>(i % 3U == 0U ? width | 0x80U : width));
    }
    return ops;
}

/// @return `size` bytes of a fixed pattern.
Bytes stream_bytes(std::size_t size) {
    Bytes bytes;
    bytes.reserve(size);
    for (std::size_t i = 0; i < size; ++i) {
        bytes.push_back(static_cast<std::uint8_t>(i * 73U + 29U));
    }
    return bytes;
}

void add_adapters(gen124::Cases &cases) {
    namespace adapters = inputfmt::adapters;
    cases.add(kAdapters, "widths", "writes of 0 to 32 bits into room for all",
              adapters::build(599, 8, every_width(), stream_bytes(80)));
    cases.add(kAdapters, "widths", "writes into a buffer that is too small",
              adapters::build(11, 8, every_width(), stream_bytes(9)));
    cases.add(kAdapters, "widths", "writes into an empty buffer",
              adapters::build(0, 8, every_width(), {}));
    cases.add(kAdapters, "reads", "reads past the end of a stream of 17 bytes",
              adapters::build(32, 24, reads(40), stream_bytes(17)));
    cases.add(kAdapters, "reads", "reads of a stream of 200 bytes",
              adapters::build(32, 24, reads(100), stream_bytes(200)));
    for (const std::uint32_t length : {1U, 7U, 8U, 9U, 31U, 32U, 33U, 63U, 64U, 65U, 65535U}) {
        const std::size_t size = (length + 7U) / 8U;
        const std::size_t given = length > 1000 ? 40 : size;
        cases.add(kAdapters, "layout", "F = " + gen::num(length) + ", a pattern",
                  adapters::build(16, length, reads(4), stream_bytes(given)));
        cases.add(kAdapters, "layout", "F = " + gen::num(length) + ", all ones",
                  adapters::build(16, length, {}, Bytes(size > 1000 ? 8192 : size, 0xFF)));
    }
}

// fuzz_tools_roundtrip
// ------------------------------------------------------------------------------------------------

/// F = 8, M0 = 0, "A" twice with R = 0.
Bytes twice_the_same() {
    Builder stream(8, vec("00000000"));
    stream.cycle(params(0, 0, 1, 1), vec(kLetterA));
    stream.cycle(params(0, 0, 0, 0), same());
    return stream.bytes();
}

/// F = 8, M0 = 0: "A", then "C" four times, with p at t = 2 and t = 4 or never.
Bytes one_change(bool new_masks) {
    const unsigned p = new_masks ? 1U : 0U;
    Builder stream(8, vec("00000000"));
    stream.cycle(params(0, 0, 1, 1), vec(kLetterA));
    stream.cycle(params(0, 0, 0, 0), vec(kLetterC));
    stream.cycle(params(0, p, 0, 0), same());
    stream.cycle(params(0, 0, 0, 0), same());
    stream.cycle(params(0, p, 0, 0), same());
    return stream.bytes();
}

void add_worked_roundtrips(gen124::Cases &cases) {
    // o_0: 10 0000 0, q: 1 10, u: 1 11000110 01000001. o_1: 10 0001 1.
    cases.add_worked(kRoundtrip, "worked", "F = 8, the same vector twice", twice_the_same(),
                     lines({"81b8c820", "86"}));
    // o_1: 11000000 10 0001 0 1, u: 1. o_2: 10 0000 1, u: 1. o_3: 10 0001 1, u: 1.
    // o_4 with p at t = 2 and 4: 11000000 10 0010 1 1 1 1, u: 1. Without: 10 0010 1, u: 1.
    cases.add_worked(kRoundtrip, "worked", "F = 8, one change, then a new mask at t = 2 and 4",
                     one_change(true), lines({"81b8c820", "c08580", "83", "87", "c08be0"}));
    cases.add_worked(kRoundtrip, "worked", "F = 8, one change and no new mask", one_change(false),
                     lines({"81b8c820", "c08580", "83", "87", "8b"}));

    // R = 1: o_0 and o_1 are 10 0001 0, q: 1 10, u: 1 11000110 01000001. o_2: 10 0010 1.
    Builder robust(8, vec("00000000"));
    robust.cycle(params(1, 0, 1, 1), vec(kLetterA));
    robust.cycle(params(1, 0, 1, 1), same());
    robust.cycle(params(1, 0, 0, 0), same());
    cases.add_worked(kRoundtrip, "worked", "F = 8, R = 1", robust.bytes(),
                     lines({"85b8c820", "85b8c820", "8a"}));

    // F = 12: o_0: 10 0000 0, q: 1 10, u: 1 11001010 010000010100. o_1: 10 0001 1.
    Builder twelve(12, flips({}));
    twelve.cycle(params(0, 0, 1, 1), vec("010000010100"));
    twelve.cycle(params(0, 0, 0, 0), same());
    cases.add_worked(kRoundtrip, "worked", "F = 12, fill bits in the input and in o_t",
                     twelve.bytes(), lines({"81b94828", "86"}));

    // t = 2 with f: 10 0010 0, q: 1 10, u: 0. With r only: 10 0010 0, q: 0, u: 1 11000110
    // 01000001.
    for (const bool mask : {true, false}) {
        Builder flags(8, vec("00000000"));
        flags.cycle(params(0, 0, 1, 1), vec(kLetterA));
        flags.cycle(params(0, 0, 0, 0), same());
        flags.cycle(params(0, 0, mask ? 1U : 0U, mask ? 0U : 1U), same());
        cases.add_worked(kRoundtrip, "worked",
                         mask ? "F = 8, the mask alone at t = 2"
                              : "F = 8, the vector alone at t = 2",
                         flags.bytes(), lines({"81b8c820", "86", mask ? "8980" : "88e32080"}));
    }
}

void add_roundtrip(gen124::Cases &cases) {
    add_worked_roundtrips(cases);
    cases.add_worked(kRoundtrip, "refusals", "F = 0", Builder(0, flips({})).bytes(),
                     "init refused\n");
    cases.add_worked(kRoundtrip, "refusals", "F = 65536", Builder(65536, flips({})).bytes(),
                     "init refused\n");
    Builder refused(2, vec("00"));
    refused.refused_cycle(params(0, 0, 0, 1), vec("11"))
        .cycle(params(0, 0, 1, 1), vec("00"))
        .refused_cycle(params(8, 0, 1, 1), vec("11"))
        .cycle(params(0, 0, 0, 0), same());
    // o_0: 10 0000 0, q: 1 10, u: 1 11000000 00. o_1: 10 0001 1.
    cases.add_worked(kRoundtrip, "refusals", "refused cycles leave no trace", refused.bytes(),
                     lines({"refused", "81b800", "refused", "86"}));
    cases.add(kRoundtrip, "streams", "H1", gen124::stream_h1());
    for (const std::uint32_t length : {1U, 7U, 8U, 9U, 31U, 32U, 33U, 65U, 1000U}) {
        cases.add(kRoundtrip, "sparse", "F = " + gen::num(length) + ", 80 cycles with rare changes",
                  gen124::sparse_stream(length, 80, 977 + length));
    }
    for (const std::uint32_t length : {65535U, 65529U}) {
        Builder large(length, gen124::fill(0x66666666U));
        large.cycle(params(1, 0, 1, 1), gen124::fill(0));
        large.cycle(params(1, 1, 1, 1), gen124::exclusive_or(0x33333333U));
        large.cycle(params(1, 1, 0, 0), same());
        large.cycle(params(0, 0, 0, 0), same());
        cases.add(kRoundtrip, "extremes", "F = " + gen::num(length) + ", long output vectors",
                  large.bytes());
    }
}

// fuzz_tools_decode
// ------------------------------------------------------------------------------------------------

/// @return the first output vector of a stream of F = 100 and an input of zeros:
///         10 0000 0, q: 1 10, u: 1 11101100010 and 100 zeros.
Bytes hundred_zeros() {
    Bytes stream{0x81, 0xBD, 0x88};
    stream.resize(16, 0);
    return stream;
}

void add_worked_decodes(gen124::Cases &cases) {
    namespace decode = inputfmt::tools_decode;
    const auto add = [&cases](const std::string &name, std::uint32_t length, unsigned memory,
                              const Bytes &stream, const std::string &expected) {
        cases.add_worked(kDecode, "worked", name, decode::build(length, memory, stream), expected);
    };
    // The streams of the worked cases of fuzz_tools_roundtrip.
    const Bytes same_twice{0x81, 0xB8, 0xC8, 0x20, 0x86};
    const auto spaced = [](std::initializer_list<const char *> entries) {
        std::string out;
        for (const char *const entry : entries) {
            out += std::string(entry) + "\n";
        }
        return out;
    };
    const std::string two = spaced({"ok V=0 bits=27 I=41", "ok V=1 bits=7 I=41"});
    add("two output vectors, F given", 8, 0, same_twice, two);
    add("two output vectors, F learned", 0, 0, same_twice, two);
    add("one change and two new masks", 8, 0,
        {0x81, 0xB8, 0xC8, 0x20, 0xC0, 0x85, 0x80, 0x83, 0x87, 0xC0, 0x8B, 0xE0},
        spaced({"ok V=0 bits=27 I=41", "ok V=1 bits=17 I=43", "ok V=0 bits=8 I=43",
                "ok V=1 bits=8 I=43", "ok V=2 bits=19 I=43"}));
    add("F = 12", 0, 0, {0x81, 0xB9, 0x48, 0x28, 0x86},
        spaced({"ok V=0 bits=31 I=4140", "ok V=1 bits=7 I=4140"}));
    add("an empty stream", 0, 0, {}, "");
    add("a fill bit at '1' in the first output vector", 8, 0, {0x81, 0xB8, 0xC8, 0x21, 0x86},
        "invalid\n");
    add("a fill bit at '1' in the second output vector", 8, 0, {0x81, 0xB8, 0xC8, 0x20, 0x87},
        spaced({"ok V=0 bits=27 I=41", "invalid"}));
    add("an octet of zeros after the stream is no output vector", 8, 0,
        {0x81, 0xB8, 0xC8, 0x20, 0x86, 0x00},
        spaced({"ok V=0 bits=27 I=41", "ok V=1 bits=7 I=41", "truncated"}));
    add("the end inside the first output vector", 8, 0, {0x81, 0xB8, 0xC8}, "truncated\n");
    add("a stream that starts at o_1, F given", 8, 0, {0x86}, "undecodable\n");
    add("a stream that starts at o_1, F unknown", 0, 0, {0x86}, "undecodable\n");
    add("an output vector with the mask alone", 8, 0, {0x89, 0x80}, "undecodable\n");
    add("another F than the one given", 16, 0, same_twice, "invalid\n");
    add("F = 100 with memory for 64", 0, 0, hundred_zeros(), "memory\n");
    add("F = 100 with memory for 1000", 0, 1, hundred_zeros(),
        "ok V=0 bits=122 I=" + std::string(26, '0') + "\n");
}

/// @param[in] bits '0' and '1' in transmission order, with blanks anywhere.
/// @return them as octets, with zero bits up to a whole octet.
Bytes packed(std::string_view bits) {
    Bytes bytes;
    unsigned count = 0;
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
    return bytes;
}

/// Streams of one output vector that is refused, so that each refusal of the decoder is also met
/// through the library (the decoder's own cases are those of fuzz_decode). N-1 to N-7 are
/// refusals of doc/architecture.md, section 9. A stream here holds whole octets, so zero bits
/// follow the
/// bits that are written down.
void add_refused_decodes(gen124::Cases &cases) {
    namespace decode = inputfmt::tools_decode;
    const auto add = [&cases](const std::string &name, std::uint32_t length, std::string_view bits,
                              const std::string &status) {
        cases.add_worked(kDecode, "refusals", name, decode::build(length, 0, packed(bits)),
                         status + "\n");
    };
    add("N-1: 11 zeros after '111'", 8, "111 00000000000 1", "invalid");
    add("N-1: a count of 65537", 8, "111 0000000000 1111111111111111", "invalid");
    add("N-2: a position of F in X", 8, "11000111 10 0000 1", "invalid");
    add("N-2: X beyond the F of the same output vector", 0,
        "11000100 10 0000 0  1 10  1 11000000 00", "invalid");
    add("N-2: the sent mask beyond the F of the same output vector", 0,
        "10 0000 0  1 11000111 10  1 11000110 00000000", "invalid");
    add("N-3: '10' where COUNT(F) must be", 8, "10 0000 0  110  1 10", "invalid");
    add("N-4: e = '1' and k all zeros", 8, "010 0001 1 0 0 1", "invalid");
    add("N-5: d = 0 with f = r = 0", 8, "10 0000 0  0  0", "invalid");
    add("N-7: e = '0' and a sent mask with 0 at X", 2, "010 0001 0 0  1 10  0", "invalid");
    add("N-6: the end in the zeros of a long count", 8, "111 00000", "truncated");
    add("N-6: the end inside the number of a long count", 8, "111 00001", "truncated");
    add("N-6: the end before q, at an octet boundary", 8, "010 0000 0", "truncated");
}

void add_decode(gen124::Cases &cases) {
    add_refused_decodes(cases);
    namespace decode = inputfmt::tools_decode;
    add_worked_decodes(cases);
    for (const unsigned memory : {2U, 3U}) {
        cases.add(kDecode, "memory", "F learned, memory size " + gen::num(memory),
                  decode::build(0, memory, hundred_zeros()));
    }
    cases.add(kDecode, "memory", "F = 65535 given, an output vector of F = 100",
              decode::build(65535, 0, {0x81, 0xBD, 0x88, 0x00}));
}

} // namespace

int main(int argc, char **argv) {
    gen124::Cases cases;
    add_adapters(cases);
    add_roundtrip(cases);
    add_decode(cases);
    const gen124::Module module{.title = "Hand-made vectors of the library",
                                .program = "ccsds124x0b1_gen_library_samples",
                                .harnesses = {kAdapters, kRoundtrip, kDecode}};
    return gen124::run_generator_with_expected(module, cases, argc, argv);
}
