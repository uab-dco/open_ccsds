// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_blocks, described once for the harness (parse) and for the case generator
// (serialize). Mode 0xFF runs the exhaustive checks (the other bytes are ignored); else mode % 2:
//
//   0 layout     1 width (W - 24) / 8, mod 6; 2 height (H - 24) / 8, mod 6; 3-4 the number of the
//                block, u16, mod the number of blocks. The array holds, at each position, the index
//                of the position (row * W + column); the output lists where the 64 coefficients
//                of the block came from, by subband and coordinates in the subband.
//   1 segments   1 width, 2 height as above; 3 segment size S - 1, mod 80; 4-7 seed (u32): the
//                array holds pseudo-random numbers from the seed. The image is cut into segments
//                of S blocks (the last one shorter) which are gathered and scattered.
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_BLOCKS_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_BLOCKS_HPP

#include "../../common/fuzz/format_field.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::blocks {

inline constexpr std::uint8_t kEveryMode = 0xFF;

enum class Kind : std::uint8_t { Layout, Segments };

inline constexpr Field kMode{.offset = 0, .size = 1};
inline constexpr Field kWidth{.offset = 1, .size = 1};
inline constexpr Field kHeight{.offset = 2, .size = 1};
inline constexpr Field kBlock{.offset = 3, .size = 2};
inline constexpr Field kSegment{.offset = 3, .size = 1};
inline constexpr Field kSeed{.offset = 4, .size = 4};

struct Input {
    bool every = false;
    Kind kind = Kind::Layout;
    std::uint32_t width = 24;  ///< 24 to 64, a multiple of 8
    std::uint32_t height = 24; ///< 24 to 64, a multiple of 8
    std::uint32_t block = 0;   ///< Layout: below the number of blocks (the file holds it mod 2^16)
    std::uint32_t segment_blocks = 1; ///< Segments: 1 to 80
    std::uint32_t seed = 0;           ///< Segments
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    const auto mode = static_cast<std::uint8_t>(get(data, 0, kMode));
    if (mode == kEveryMode) {
        in.every = true;
        return in;
    }
    in.kind = static_cast<Kind>(mode % 2U);
    in.width = 24U + 8U * static_cast<std::uint32_t>(get(data, 0, kWidth) % 6U);
    in.height = 24U + 8U * static_cast<std::uint32_t>(get(data, 0, kHeight) % 6U);
    const std::uint32_t block_count = in.width / 8U * (in.height / 8U);
    if (in.kind == Kind::Layout) {
        in.block = static_cast<std::uint32_t>(get(data, 0, kBlock) % block_count);
    } else {
        in.segment_blocks = 1U + static_cast<std::uint32_t>(get(data, 0, kSegment) % 80U);
        in.seed = static_cast<std::uint32_t>(get(data, 0, kSeed));
    }
    return in;
}

/// @param[in] in an input with its values in their ranges.
/// @return the bytes of the input file; parse(serialize(in)) is in.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out;
    if (in.every) {
        put(out, 0, kMode, kEveryMode);
        return out;
    }
    require(in.width >= 24 && in.width <= 64 && in.width % 8 == 0 && in.height >= 24 &&
            in.height <= 64 && in.height % 8 == 0);
    put(out, 0, kMode, static_cast<std::uint64_t>(in.kind));
    put(out, 0, kWidth, (in.width - 24U) / 8U);
    put(out, 0, kHeight, (in.height - 24U) / 8U);
    if (in.kind == Kind::Layout) {
        require(in.block < in.width / 8U * (in.height / 8U));
        put(out, 0, kBlock, in.block);
    } else {
        require(in.segment_blocks >= 1 && in.segment_blocks <= 80);
        put(out, 0, kSegment, in.segment_blocks - 1U);
        put(out, 0, kSeed, in.seed);
    }
    return out;
}

} // namespace inputfmt::blocks

#endif // CCSDS122X0B2_FUZZ_FORMAT_BLOCKS_HPP
