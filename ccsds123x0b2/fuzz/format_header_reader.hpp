// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_header_reader, described once for the harness (parse) and for the case
// generator (serialize).
//
//   fixed part, 2 bytes
//     0   control    bits 0-4: the side information that the caller declares (weight
//                    initialization, weight exponent offsets, damping, offsets, accumulator
//                    initialization); bit 5: also read with one memory array an entry short;
//                    bit 6: the side values in the memory are invalid instead of zero
//     1   shorten    which array is an entry short, value % 4: bands, accumulator table,
//                    tables, table elements
//   tail  rest       the compressed image, possibly with something after the header
#ifndef CCSDS123X0B2_FUZZ_FORMAT_HEADER_READER_HPP
#define CCSDS123X0B2_FUZZ_FORMAT_HEADER_READER_HPP

#include "../../common/fuzz/format_field.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::header_reader {

inline constexpr Field kControl{.offset = 0, .size = 1};
inline constexpr Field kShorten{.offset = 1, .size = 1};
inline constexpr std::size_t kFixedSize = 2;
static_assert(tiles(std::array{kControl, kShorten}, kFixedSize));

inline constexpr std::uint8_t kSupplyAll = 0x1F;
inline constexpr std::uint8_t kShortMemory = 0x20;
inline constexpr std::uint8_t kInvalidSideValues = 0x40;

struct Input {
    std::uint8_t control = kSupplyAll;
    std::uint8_t shorten = 0;
    std::vector<std::uint8_t> data; ///< the compressed image
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return the fields and the tail.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.control = static_cast<std::uint8_t>(get(data, 0, kControl));
    in.shorten = static_cast<std::uint8_t>(get(data, 0, kShorten));
    const Region tail = tail_region(data.size(), kFixedSize);
    in.data.assign(data.begin() + static_cast<std::ptrdiff_t>(tail.start), data.end());
    return in;
}

/// @param[in] in an input.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out;
    put(out, 0, kControl, in.control);
    put(out, 0, kShorten, in.shorten);
    out.insert(out.end(), in.data.begin(), in.data.end());
    return out;
}

} // namespace inputfmt::header_reader

#endif // CCSDS123X0B2_FUZZ_FORMAT_HEADER_READER_HPP
