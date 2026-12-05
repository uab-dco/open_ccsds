// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_ids, described once for the harness (parse) and for the case generator
// (serialize).
//
//   0      mode      0xFF: every n and set; 0xFE: a stream of IDs; otherwise value % 2:
//                    0 a raw record of parameters, 1 a coded record (format_params.hpp)
//   parameters (modes 0 and 1)
//     1-7  record    format_params.hpp
//   stream (mode 0xFE)
//     1    n         1 + value % 32
//     2    set       value % 2: 1 Restricted
//     3    trim      the stream ends (value % 8) bits before the end of its last byte
//     4... stream    at most kMaxStreamBytes bytes
#ifndef CCSDS121X0B3_FUZZ_FORMAT_IDS_HPP
#define CCSDS121X0B3_FUZZ_FORMAT_IDS_HPP

#include "format_cursor.hpp"
#include "format_params.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::ids {

inline constexpr std::uint8_t kEveryMode = 0xFF;
inline constexpr std::uint8_t kStreamMode = 0xFE;
inline constexpr std::size_t kMaxStreamBytes = 1024;

enum class Mode : std::uint8_t { Params, Every, Stream };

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
    Mode mode = Mode::Params;
    ccsds121::Params params;       ///< mode Params
    std::uint32_t resolution = 1U; ///< mode Stream
    bool restricted = false;       ///< mode Stream
    Stream stream;                 ///< mode Stream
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
    } else if (mode == kStreamMode) {
        in.mode = Mode::Stream;
        in.resolution = 1U + static_cast<std::uint32_t>(cursor.next(spec::kByte) % 32U);
        in.restricted = cursor.next(spec::kByte) % 2U != 0U;
        in.stream.trim = static_cast<std::uint8_t>(cursor.next(spec::kByte) % 8U);
        const std::span<const std::uint8_t> rest = cursor.rest();
        const std::size_t size = std::min(rest.size(), kMaxStreamBytes);
        in.stream.bytes.assign(rest.begin(), rest.begin() + static_cast<std::ptrdiff_t>(size));
    } else {
        in.params = mode % 2 == 0 ? params::parse_raw(cursor) : params::parse_coded(cursor);
    }
    return in;
}

/// @param[in] p any parameters.
/// @return the bytes of an input of mode Params, in the raw form.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_raw(const ccsds121::Params &p) {
    std::vector<std::uint8_t> out{0};
    params::append_raw(out, p);
    return out;
}

/// @param[in] p valid parameters.
/// @return the bytes of an input of mode Params, in the coded form.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_coded(const ccsds121::Params &p) {
    std::vector<std::uint8_t> out{1};
    params::append_coded(out, p);
    return out;
}

/// @return the bytes of an input of mode Every.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_every() { return {kEveryMode}; }

/// @param[in] resolution n, 1 to 32.
/// @param[in] restricted the set.
/// @param[in] stream a stream of at most kMaxStreamBytes bytes, trim 0 to 7.
/// @return the bytes of an input of mode Stream.
[[nodiscard]] inline std::vector<std::uint8_t>
serialize_stream(std::uint32_t resolution, bool restricted, const Stream &stream) {
    require(resolution >= 1U && resolution <= 32U && stream.bytes.size() <= kMaxStreamBytes &&
            stream.trim < 8U);
    std::vector<std::uint8_t> out{kStreamMode};
    spec::append(out, spec::kByte, resolution - 1U);
    spec::append(out, spec::kByte, restricted ? 1U : 0U);
    spec::append(out, spec::kByte, stream.trim);
    out.insert(out.end(), stream.bytes.begin(), stream.bytes.end());
    return out;
}

} // namespace inputfmt::ids

#endif // CCSDS121X0B3_FUZZ_FORMAT_IDS_HPP
