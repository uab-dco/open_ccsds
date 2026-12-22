// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_fs, described once for the harness (parse) and for the case generator
// (serialize).
//
//   0      mode      0xFF: every m up to kEveryMax and the powers of two and their neighbors up
//                    to 2^32; 0xFE: a very long codeword, checked without storing it; otherwise
//                    value % 2: 0 one codeword, 1 a coded stream
//   one codeword (mode 0)
//     1-2  m         the number of zeros, 0 to 65535
//   very long (mode 0xFE)
//     1    e         value % 33
//     2    plus      value % 3: m = 2^e - 1 + plus, at most 2^32
//   coded stream (mode 1)
//     1-2  limit     the largest number of zeros allowed (read_fs)
//     3    trim      the stream ends (value % 8) bits before the end of its last byte
//     4... stream    at most kMaxStreamBytes bytes
#ifndef CCSDS121X0B3_FUZZ_FORMAT_FS_HPP
#define CCSDS121X0B3_FUZZ_FORMAT_FS_HPP

#include "format_cursor.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::fs {

inline constexpr std::uint8_t kEveryMode = 0xFF;
inline constexpr std::uint8_t kLongMode = 0xFE;
inline constexpr std::size_t kMaxStreamBytes = 1024;
inline constexpr std::uint32_t kEveryMax = 300;

enum class Mode : std::uint8_t { Value, Stream, Every, Long };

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
    std::uint64_t value = 0; ///< m (modes Value and Long)
    std::uint64_t limit = 0; ///< mode Stream
    Stream stream;           ///< mode Stream
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    spec::Cursor cursor(data);
    Input in;
    const auto mode = static_cast<std::uint8_t>(cursor.next(spec::kByte));
    if (mode == kEveryMode) {
        in.mode = Mode::Every;
    } else if (mode == kLongMode) {
        in.mode = Mode::Long;
        const std::uint64_t e = cursor.next(spec::kByte) % 33U;
        const std::uint64_t plus = cursor.next(spec::kByte) % 3U;
        in.value = std::min((std::uint64_t{1} << e) - 1U + plus, std::uint64_t{1} << 32U);
    } else if (mode % 2 == 0) {
        in.value = cursor.next(spec::kHalf);
    } else {
        in.mode = Mode::Stream;
        in.limit = cursor.next(spec::kHalf);
        in.stream.trim = static_cast<std::uint8_t>(cursor.next(spec::kByte) % 8U);
        const std::span<const std::uint8_t> rest = cursor.rest();
        const std::size_t size = std::min(rest.size(), kMaxStreamBytes);
        in.stream.bytes.assign(rest.begin(), rest.begin() + static_cast<std::ptrdiff_t>(size));
    }
    return in;
}

/// @param[in] m the number of zeros, 0 to 65535.
/// @return the bytes of an input of mode Value.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_value(std::uint32_t m) {
    std::vector<std::uint8_t> out{0};
    spec::append(out, spec::kHalf, m);
    return out;
}

/// @return the bytes of an input of mode Every.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_every() { return {kEveryMode}; }

/// @param[in] e 0 to 32.
/// @param[in] plus 0 to 2.
/// @return the bytes of an input of mode Long.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_long(unsigned e, unsigned plus) {
    require(e <= 32U && plus <= 2U);
    std::vector<std::uint8_t> out{kLongMode};
    spec::append(out, spec::kByte, e);
    spec::append(out, spec::kByte, plus);
    return out;
}

/// @param[in] limit the largest number of zeros allowed, 0 to 65535.
/// @param[in] stream a stream of at most kMaxStreamBytes bytes, trim 0 to 7.
/// @return the bytes of an input of mode Stream.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_stream(std::uint32_t limit,
                                                                const Stream &stream) {
    require(stream.bytes.size() <= kMaxStreamBytes && stream.trim < 8U);
    std::vector<std::uint8_t> out{1};
    spec::append(out, spec::kHalf, limit);
    spec::append(out, spec::kByte, stream.trim);
    out.insert(out.end(), stream.bytes.begin(), stream.bytes.end());
    return out;
}

} // namespace inputfmt::fs

#endif // CCSDS121X0B3_FUZZ_FORMAT_FS_HPP
