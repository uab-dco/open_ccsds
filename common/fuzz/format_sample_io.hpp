// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_sample_io, described once for the harness (parse) and for the sample
// generator (serialize).
//
//   header   3 bytes  offset 0: buffer offset = byte % 8
//                     offset 1: destination size selector d
//                     offset 2: spare room selector r
//   tail     rest     the sample bytes, arbitrary; a trailing partial sample is allowed
//
// A byte of the header past the end of the input reads as zero. Meaning of the header fields:
// see fuzz_sample_io.cpp.
#ifndef COMMON_FUZZ_FORMAT_SAMPLE_IO_HPP
#define COMMON_FUZZ_FORMAT_SAMPLE_IO_HPP

#include "format_field.hpp"

namespace inputfmt::sample_io {

inline constexpr Field kOffset{.offset = 0, .size = 1};
inline constexpr Field kDestination{.offset = 1, .size = 1};
inline constexpr Field kRoom{.offset = 2, .size = 1};
inline constexpr std::size_t kHeaderSize = 3;
static_assert(tiles(std::array{kOffset, kDestination, kRoom}, kHeaderSize));
inline constexpr unsigned kOffsetModulus = 8;
static_assert(kOffsetModulus <= max_value(kOffset) + 1);

struct Input {
    unsigned offset; ///< 0..7
    unsigned d;
    unsigned r;
    std::vector<std::uint8_t> payload;
    bool operator==(const Input &) const = default;
};

/// Parses any byte string. Total: nothing makes it fail.
///
/// @param[in] data the input, possibly empty or shorter than the header.
/// @return the header fields and the payload (empty when the input is shorter than the header).
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    const Region tail = tail_region(data.size(), kHeaderSize);
    return Input{.offset = static_cast<unsigned>(get(data, 0, kOffset) % kOffsetModulus),
                 .d = static_cast<unsigned>(get(data, 0, kDestination)),
                 .r = static_cast<unsigned>(get(data, 0, kRoom)),
                 .payload = std::vector<std::uint8_t>(
                     data.begin() + static_cast<std::ptrdiff_t>(tail.start), data.end())};
}

/// Serializes an input. Aborts on out-of-range fields.
///
/// @param[in] in the header fields (offset below 8) and the payload.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    require(in.offset < kOffsetModulus);
    std::vector<std::uint8_t> out;
    put(out, 0, kOffset, in.offset);
    put(out, 0, kDestination, in.d);
    put(out, 0, kRoom, in.r);
    out.insert(out.end(), in.payload.begin(), in.payload.end());
    return out;
}

} // namespace inputfmt::sample_io

#endif // COMMON_FUZZ_FORMAT_SAMPLE_IO_HPP
