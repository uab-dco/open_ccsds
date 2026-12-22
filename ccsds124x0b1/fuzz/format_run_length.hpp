// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_run_length, described once for the harness (parse) and for the case
// generator (serialize).
//
//   0-1    length    F; 0 stands for 1
//   2      mode      value % 2: 0 a vector, 1 a coded stream
//   vector
//     3... one vector record (format_vector.hpp) with a base of F zeros: the vector v that the
//          harness codes as RLE(<v>)
//   coded stream
//     3    trim      the stream ends (value % 8) bits before the end of its last byte
//     4... stream    read as RLE(<v>) with positions below F
#ifndef CCSDS124X0B1_FUZZ_FORMAT_RUN_LENGTH_HPP
#define CCSDS124X0B1_FUZZ_FORMAT_RUN_LENGTH_HPP

#include "format_counter.hpp"
#include "format_vector.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::run_length {

enum class Mode : std::uint8_t { Vector, Stream };

struct Input {
    std::uint16_t length = 1; ///< F, 1 to 65535
    Mode mode = Mode::Vector;
    vector_spec::Bits vector; ///< mode Vector: v, F bits
    counter::Stream stream;   ///< mode Stream
};

/// @param[in,out] cursor the input at the length field.
/// @return F, 1 to 65535.
[[nodiscard]] inline std::uint16_t parse_length(vector_spec::Cursor &cursor) {
    const auto length = static_cast<std::uint16_t>(cursor.next(vector_spec::kHalf));
    return length == 0 ? std::uint16_t{1} : length;
}

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    vector_spec::Cursor cursor(data);
    Input in;
    in.length = parse_length(cursor);
    if (cursor.next(vector_spec::kByte) % 2 == 0) {
        in.vector = vector_spec::read_vector(cursor, vector_spec::Bits(in.length, false));
    } else {
        in.mode = Mode::Stream;
        in.stream = counter::parse_stream(cursor);
    }
    return in;
}

/// @param[in] length F, 1 to 65535.
/// @param[in] record a vector record (format_vector.hpp) for a vector of F bits.
/// @return the bytes of an input file in mode Vector.
[[nodiscard]] inline std::vector<std::uint8_t>
serialize_vector(std::uint16_t length, const std::vector<std::uint8_t> &record) {
    require(length != 0);
    std::vector<std::uint8_t> out;
    vector_spec::append(out, vector_spec::kHalf, length);
    out.push_back(0);
    out.insert(out.end(), record.begin(), record.end());
    return out;
}

/// @param[in] length F, 1 to 65535.
/// @param[in] stream the coded stream.
/// @return the bytes of an input file in mode Stream.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_stream(std::uint16_t length,
                                                                const counter::Stream &stream) {
    require(length != 0);
    std::vector<std::uint8_t> out;
    vector_spec::append(out, vector_spec::kHalf, length);
    out.push_back(1);
    counter::append_stream(out, stream);
    return out;
}

} // namespace inputfmt::run_length

#endif // CCSDS124X0B1_FUZZ_FORMAT_RUN_LENGTH_HPP
