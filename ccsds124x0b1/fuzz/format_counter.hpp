// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_counter, described once for the harness (parse) and for the case generator
// (serialize).
//
//   0      mode      0xFF: every integer; else value % 2: 0 one integer, 1 a coded stream
//   one integer
//     1-2  value     A; 0 stands for 1
//   coded stream
//     1    trim      the stream ends (value % 8) bits before the end of its last byte
//     2... stream    at most kMaxStreamBytes bytes
#ifndef CCSDS124X0B1_FUZZ_FORMAT_COUNTER_HPP
#define CCSDS124X0B1_FUZZ_FORMAT_COUNTER_HPP

#include "format_vector.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::counter {

inline constexpr std::uint8_t kEveryMode = 0xFF;
inline constexpr std::size_t kMaxStreamBytes = 1024;

enum class Mode : std::uint8_t { Value, Stream, Every };

/// A coded stream that may end inside a byte.
struct Stream {
    std::vector<std::uint8_t> bytes;
    std::uint8_t trim = 0; ///< 0 to 7; no effect on an empty stream
    /// @return the number of bits of the stream.
    [[nodiscard]] std::size_t bit_count() const {
        return bytes.empty() ? 0 : bytes.size() * 8 - trim;
    }
};

struct Input {
    Mode mode = Mode::Value;
    std::uint16_t value = 1; ///< A, 1 to 65535 (mode Value)
    Stream stream;           ///< mode Stream
};

/// @param[in,out] cursor the input at the trim byte; the rest of it is the stream.
/// @return the stream.
[[nodiscard]] inline Stream parse_stream(vector_spec::Cursor &cursor) {
    Stream stream;
    stream.trim = static_cast<std::uint8_t>(cursor.next(vector_spec::kByte) % 8U);
    const std::span<const std::uint8_t> rest = cursor.rest();
    const std::size_t size = std::min(rest.size(), kMaxStreamBytes);
    stream.bytes.assign(rest.begin(), rest.begin() + static_cast<std::ptrdiff_t>(size));
    return stream;
}

/// @param[in,out] out the input being built.
/// @param[in] stream a stream of at most kMaxStreamBytes bytes.
inline void append_stream(std::vector<std::uint8_t> &out, const Stream &stream) {
    require(stream.bytes.size() <= kMaxStreamBytes && stream.trim < 8);
    out.push_back(stream.trim);
    out.insert(out.end(), stream.bytes.begin(), stream.bytes.end());
}

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    vector_spec::Cursor cursor(data);
    Input in;
    const auto mode = static_cast<std::uint8_t>(cursor.next(vector_spec::kByte));
    if (mode == kEveryMode) {
        in.mode = Mode::Every;
    } else if (mode % 2 == 0) {
        const auto value = static_cast<std::uint16_t>(cursor.next(vector_spec::kHalf));
        in.value = value == 0 ? std::uint16_t{1} : value;
    } else {
        in.mode = Mode::Stream;
        in.stream = parse_stream(cursor);
    }
    return in;
}

/// @param[in] in an input; a value of 1 to 65535 in mode Value.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out;
    if (in.mode == Mode::Every) {
        out.push_back(kEveryMode);
    } else if (in.mode == Mode::Value) {
        require(in.value != 0);
        out.push_back(0);
        vector_spec::append(out, vector_spec::kHalf, in.value);
    } else {
        out.push_back(1);
        append_stream(out, in.stream);
    }
    return out;
}

} // namespace inputfmt::counter

#endif // CCSDS124X0B1_FUZZ_FORMAT_COUNTER_HPP
