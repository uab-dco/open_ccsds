// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_sample_adaptive_extreme, described once for the harness and the case
// generator.
//
//   prefix  2 bytes
//     0     dimension  value % 3: which of NX, NY, NZ is the large one
//     1     size       value % 4: the large dimension is 65536, 65535, 32769 or 2049
//   rest    the input of format_sample_adaptive.hpp. Each of the two small dimensions is
//           1 + value % 3 of its header byte.
#ifndef CCSDS123X0B2_FUZZ_FORMAT_SAMPLE_ADAPTIVE_EXTREME_HPP
#define CCSDS123X0B2_FUZZ_FORMAT_SAMPLE_ADAPTIVE_EXTREME_HPP

#include "sample_adaptive_case.hpp"

#include <array>

namespace inputfmt::sample_adaptive_extreme {

inline constexpr Field kDimension{.offset = 0, .size = 1};
inline constexpr Field kSize{.offset = 1, .size = 1};
inline constexpr std::size_t kPrefixSize = 2;
static_assert(tiles(std::array{kDimension, kSize}, kPrefixSize));

inline constexpr std::array<std::uint32_t, 4> kSizes = {65536U, 65535U, 32769U, 2049U};

struct Input {
    std::uint8_t dimension = 0;
    std::uint8_t size = 0;
    std::span<const std::uint8_t> rest; ///< a view of the parsed bytes
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty; the result refers to it.
/// @return the prefix and the rest.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.dimension = static_cast<std::uint8_t>(get(data, 0, kDimension));
    in.size = static_cast<std::uint8_t>(get(data, 0, kSize));
    const Region rest = tail_region(data.size(), kPrefixSize);
    in.rest = data.subspan(rest.start, rest.size);
    return in;
}

/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(std::uint8_t dimension, std::uint8_t size,
                                                         const sample_adaptive::Input &rest) {
    std::vector<std::uint8_t> out(kPrefixSize, 0);
    put(out, 0, kDimension, dimension);
    put(out, 0, kSize, size);
    const std::vector<std::uint8_t> tail = sample_adaptive::serialize(rest);
    out.insert(out.end(), tail.begin(), tail.end());
    return out;
}

/// @return the dimensions that the prefix and the header stand for.
[[nodiscard]] inline testing123::SaDimensions dimensions(const Input &in,
                                                         const sample_adaptive::Header &header) {
    testing123::SaDimensions out;
    out.nx = 1U + header.nx % 3U;
    out.ny = 1U + header.ny % 3U;
    out.nz = 1U + header.nz % 3U;
    const std::uint32_t large = kSizes[in.size % kSizes.size()];
    if (in.dimension % 3U == 0U) {
        out.nx = large;
    } else if (in.dimension % 3U == 1U) {
        out.ny = large;
    } else {
        out.nz = large;
    }
    return out;
}

} // namespace inputfmt::sample_adaptive_extreme

#endif // CCSDS123X0B2_FUZZ_FORMAT_SAMPLE_ADAPTIVE_EXTREME_HPP
