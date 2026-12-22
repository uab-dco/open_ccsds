// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_tools_decode, described once for the harness (parse) and the case
// generator (serialize).
//
//   header   5 bytes, little endian
//     0      raw    bits 0-1 layout % 3 (BSQ, BIP, BIL); bit 2 little endian; bit 3: 4-byte
//                   containers instead of the smallest that holds D
//     1-4    seed   seed of the side information that an omitted table gets; 0: every value 0
//   tail     rest   the compressed image: any bytes
#ifndef CCSDS123X0B2_FUZZ_FORMAT_TOOLS_DECODE_HPP
#define CCSDS123X0B2_FUZZ_FORMAT_TOOLS_DECODE_HPP

#include "../../common/fuzz/format_field.hpp"

namespace inputfmt::tools_decode {

inline constexpr Field kRaw{.offset = 0, .size = 1};
inline constexpr Field kSeed{.offset = 1, .size = 4};
inline constexpr std::size_t kHeaderSize = 5;
static_assert(tiles(std::array{kRaw, kSeed}, kHeaderSize));

struct Input {
    std::uint8_t raw = 0;
    std::uint32_t seed = 0;
    std::span<const std::uint8_t> image; ///< refers to the parsed or the caller's bytes
};

/// @param[in] data any byte string; it must outlive the result.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.raw = static_cast<std::uint8_t>(get(data, 0, kRaw));
    in.seed = static_cast<std::uint32_t>(get(data, 0, kSeed));
    const Region tail = tail_region(data.size(), kHeaderSize);
    in.image = data.subspan(tail.start, tail.size);
    return in;
}

/// @param[in] in an input.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out(kHeaderSize, 0);
    put(out, 0, kRaw, in.raw);
    put(out, 0, kSeed, in.seed);
    out.insert(out.end(), in.image.begin(), in.image.end());
    return out;
}

} // namespace inputfmt::tools_decode

#endif // CCSDS123X0B2_FUZZ_FORMAT_TOOLS_DECODE_HPP
