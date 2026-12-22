// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_tools_streams, described once for the harness (parse) and the case
// generator (serialize).
//
//   header   4 bytes, little endian
//     0-1    capacity  bytes of the buffer of the sink under test = value % 600
//     2-3    length    bytes of the operations region (clamped to what remains)
//   ops      `length` bytes. They drive both phases:
//     writing: 5 bytes per field: count = byte 0 % 33, value = bytes 1-4 reduced to count bits
//     reading: one byte per step: count = byte % 33; bit 7 set: peek only, else peek and skip
//   tail     rest      the bytes that the two sources read, forwards and backwards
#ifndef CCSDS123X0B2_FUZZ_FORMAT_TOOLS_STREAMS_HPP
#define CCSDS123X0B2_FUZZ_FORMAT_TOOLS_STREAMS_HPP

#include "../../common/fuzz/format_field.hpp"

#include <algorithm>

namespace inputfmt::tools_streams {

inline constexpr Field kCapacity{.offset = 0, .size = 2};
inline constexpr Field kLength{.offset = 2, .size = 2};
inline constexpr std::size_t kHeaderSize = 4;
static_assert(tiles(std::array{kCapacity, kLength}, kHeaderSize));

inline constexpr std::size_t kMaxData = 1U << 14U;

struct Input {
    std::uint16_t capacity = 0;
    std::vector<std::uint8_t> ops;
    std::vector<std::uint8_t> stream;
};

/// @param[in] data any byte string.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.capacity = static_cast<std::uint16_t>(get(data, 0, kCapacity));
    const Region ops = prefixed_region(data, 0, kLength);
    const Region stream = tail_region(data.size(), ops.start + ops.size);
    const auto copy = [data](const Region &region) {
        const std::size_t size = std::min(region.size, kMaxData);
        return std::vector<std::uint8_t>(data.begin() + static_cast<std::ptrdiff_t>(region.start),
                                         data.begin() +
                                             static_cast<std::ptrdiff_t>(region.start + size));
    };
    in.ops = copy(ops);
    in.stream = copy(stream);
    return in;
}

/// @param[in] in an input whose regions have at most kMaxData bytes.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    require(in.ops.size() <= kMaxData && in.stream.size() <= kMaxData);
    std::vector<std::uint8_t> out(kHeaderSize, 0);
    put(out, 0, kCapacity, in.capacity);
    put(out, 0, kLength, in.ops.size());
    out.insert(out.end(), in.ops.begin(), in.ops.end());
    out.insert(out.end(), in.stream.begin(), in.stream.end());
    return out;
}

} // namespace inputfmt::tools_streams

#endif // CCSDS123X0B2_FUZZ_FORMAT_TOOLS_STREAMS_HPP
