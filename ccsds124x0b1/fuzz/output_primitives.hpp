// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that each harness of the coding primitives defines for an input: text, so that
// expected outputs worked out by hand can be read and reviewed. The harnesses call these
// functions and check properties; main/check_expected.cpp compares the same text with the files
// under sample/out/. Bit strings are written as '0' and '1' in transmission order. Test code, not
// library code.
//
//   fuzz_counter     one integer: its codeword. A stream: one line per codeword read (A in
//                    decimal, or "end" for '10') up to the first line "truncated" or "invalid".
//                    Every integer: "every integer".
//   fuzz_run_length  a vector v: RLE(<v>). A stream: "positions:" and the positions of the '1'
//                    bits of v, rising, or "truncated" or "invalid".
//   fuzz_bit_extract three lines: BE(a, b), BE(<a>, <b>), and a XOR (a<<) from bit F-1 down.
#ifndef CCSDS124X0B1_FUZZ_OUTPUT_PRIMITIVES_HPP
#define CCSDS124X0B1_FUZZ_OUTPUT_PRIMITIVES_HPP

#include <ccsds124x0b1/core/bit_extract.hpp>
#include <ccsds124x0b1/core/counter_code.hpp>
#include <ccsds124x0b1/core/mask_transform.hpp>
#include <ccsds124x0b1/core/run_length.hpp>

#include "core_vectors.hpp"
#include "format_bit_extract.hpp"
#include "format_counter.hpp"
#include "format_run_length.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace testing124 {

/// @param[in] status a status of a reading function other than Status::Ok.
/// @return its name in the outputs.
[[nodiscard]] inline std::string refusal_name(ccsds124::Status status) {
    require(status == ccsds124::Status::TruncatedData ||
            status == ccsds124::Status::InvalidCodedData);
    return status == ccsds124::Status::TruncatedData ? "truncated" : "invalid";
}

/// @param[in] data an input of fuzz_counter.
/// @return the output of the harness.
[[nodiscard]] inline std::string counter_output(std::span<const std::uint8_t> data) {
    namespace format = inputfmt::counter;
    const format::Input in = format::parse(data);
    if (in.mode == format::Mode::Every) {
        return "every integer\n";
    }
    if (in.mode == format::Mode::Value) {
        SimpleBitSink sink;
        ccsds124::write_count(in.value, sink);
        return sink.text() + "\n";
    }
    SimpleBitSource source(in.stream.bytes, in.stream.bit_count());
    std::string out;
    for (;;) { // every successful read consumes at least one bit of a finite stream
        std::uint32_t value = 0;
        const ccsds124::Status status = ccsds124::read_count(source, value);
        if (status != ccsds124::Status::Ok) {
            return out + refusal_name(status) + "\n";
        }
        out +=
            (value == ccsds124::kRunTerminator ? std::string("end") : std::to_string(value)) + "\n";
    }
}

/// @param[in] data an input of fuzz_run_length.
/// @return the output of the harness.
[[nodiscard]] inline std::string run_length_output(std::span<const std::uint8_t> data) {
    namespace format = inputfmt::run_length;
    const format::Input in = format::parse(data);
    if (in.mode == format::Mode::Vector) {
        const Words words = to_words(in.vector);
        SimpleBitSink sink;
        ccsds124::write_reversed_run_length(view(words), sink);
        return sink.text() + "\n";
    }
    SimpleBitSource source(in.stream.bytes, in.stream.bit_count());
    Words words((in.length + 31U) / 32U, 0U);
    const ccsds124::Status status =
        ccsds124::read_reversed_run_length(source, in.length, view(words));
    if (status != ccsds124::Status::Ok) {
        return refusal_name(status) + "\n";
    }
    const inputfmt::vector_spec::Bits vector = from_words(words, in.length);
    std::string out = "positions:";
    for (std::size_t i = 0; i < vector.size(); ++i) {
        if (vector[i]) {
            out += " " + std::to_string(i);
        }
    }
    return out + "\n";
}

/// @param[in] data an input of fuzz_bit_extract.
/// @return the output of the harness.
[[nodiscard]] inline std::string bit_extract_output(std::span<const std::uint8_t> data) {
    const inputfmt::bit_extract::Input in = inputfmt::bit_extract::parse(data);
    const Words a = to_words(in.a);
    const Words b = to_words(in.b);
    SimpleBitSink straight;
    ccsds124::write_bit_extract(view(a), view(b), straight);
    SimpleBitSink backwards;
    ccsds124::write_reversed_bit_extract(view(a), view(b), false, backwards);
    Words transformed(a.size(), 0U);
    std::uint32_t below = 0U;
    for (std::uint32_t w = 0; w < a.size(); ++w) {
        transformed[w] =
            ccsds124::mask_transform_word(a[w], below, ccsds124::word_mask(in.length, w));
        below = a[w];
    }
    return straight.text() + "\n" + backwards.text() + "\n" +
           inputfmt::vector_spec::to_text(from_words(transformed, in.length)) + "\n";
}

} // namespace testing124

#endif // CCSDS124X0B1_FUZZ_OUTPUT_PRIMITIVES_HPP
