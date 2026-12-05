// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_params, described once for the harness (parse) and for the case generator
// (serialize). Kind 0xFF runs every check exhaustively over small ranges (the other bytes are
// ignored); else kind % 3:
//
//   0 geometry   1-4 width (u32, reduced mod 2^20 + 64), 5-8 height (u32, as it is), 9 bit depth
//                (u8, mod 32), 10 flags: bit 0 signed pixels, bit 1 integer DWT
//   1 padding    1 width - 17 (mod 48), 2 height - 17 (mod 48), 3-6 seed (u32), 7 and after: the
//                pixel values, one signed byte each, repeated from the start as many times as
//                needed; with no such byte the pixel of column x and row y is seed + x + 100 y
//   2 height     1-4 width (as in geometry), 5-12 number of blocks (u64), 13 PadRows (u8, mod 10)
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_PARAMS_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_PARAMS_HPP

#include "../../common/fuzz/format_field.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::params {

inline constexpr std::uint8_t kEveryKind = 0xFF;
inline constexpr std::uint64_t kWidthModulus = (std::uint64_t{1} << 20) + 64;

enum class Kind : std::uint8_t { Geometry, Padding, Height, Every };

inline constexpr Field kKind{.offset = 0, .size = 1};
inline constexpr Field kWidth{.offset = 1, .size = 4};
inline constexpr Field kHeight{.offset = 5, .size = 4};
inline constexpr Field kDepth{.offset = 9, .size = 1};
inline constexpr Field kFlags{.offset = 10, .size = 1};
inline constexpr Field kPadWidth{.offset = 1, .size = 1};
inline constexpr Field kPadHeight{.offset = 2, .size = 1};
inline constexpr Field kSeed{.offset = 3, .size = 4};
inline constexpr std::size_t kPixelsOffset = 7;
inline constexpr Field kBlocks{.offset = 5, .size = 8};
inline constexpr Field kPadRows{.offset = 13, .size = 1};

struct Input {
    Kind kind = Kind::Every;
    std::uint32_t width = 17;        ///< Geometry, Height: 0 to 2^20 + 63; Padding: 17 to 64
    std::uint32_t height = 17;       ///< Geometry: any; Padding: 17 to 64
    std::uint32_t bit_depth = 8;     ///< Geometry: 0 to 31
    bool signed_pixels = false;      ///< Geometry
    bool integer_dwt = true;         ///< Geometry
    std::uint32_t seed = 0;          ///< Padding
    std::vector<std::int8_t> pixels; ///< Padding: the pixel values, possibly none
    std::uint64_t blocks = 0;        ///< Height
    std::uint32_t pad_rows = 0;      ///< Height: 0 to 9
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    const auto kind = static_cast<std::uint8_t>(get(data, 0, kKind));
    if (kind == kEveryKind) {
        return in;
    }
    in.kind = static_cast<Kind>(kind % 3U);
    switch (in.kind) {
    case Kind::Geometry:
        in.width = static_cast<std::uint32_t>(get(data, 0, kWidth) % kWidthModulus);
        in.height = static_cast<std::uint32_t>(get(data, 0, kHeight));
        in.bit_depth = static_cast<std::uint32_t>(get(data, 0, kDepth) % 32U);
        in.signed_pixels = (get(data, 0, kFlags) & 1U) != 0U;
        in.integer_dwt = (get(data, 0, kFlags) & 2U) != 0U;
        break;
    case Kind::Padding: {
        in.width = 17U + static_cast<std::uint32_t>(get(data, 0, kPadWidth) % 48U);
        in.height = 17U + static_cast<std::uint32_t>(get(data, 0, kPadHeight) % 48U);
        in.seed = static_cast<std::uint32_t>(get(data, 0, kSeed));
        const Region tail = tail_region(data.size(), kPixelsOffset);
        for (std::size_t i = 0; i < tail.size; ++i) {
            in.pixels.push_back(static_cast<std::int8_t>(data[tail.start + i]));
        }
        break;
    }
    case Kind::Height:
        in.width = static_cast<std::uint32_t>(get(data, 0, kWidth) % kWidthModulus);
        in.blocks = get(data, 0, kBlocks);
        in.pad_rows = static_cast<std::uint32_t>(get(data, 0, kPadRows) % 10U);
        break;
    case Kind::Every:
        break;
    }
    return in;
}

/// @param[in] in an input with its values in their ranges.
/// @return the bytes of the input file; parse(serialize(in)) is in.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out;
    if (in.kind == Kind::Every) {
        put(out, 0, kKind, kEveryKind);
        return out;
    }
    put(out, 0, kKind, static_cast<std::uint64_t>(in.kind));
    switch (in.kind) {
    case Kind::Geometry:
        require(in.width < kWidthModulus && in.bit_depth < 32);
        put(out, 0, kWidth, in.width);
        put(out, 0, kHeight, in.height);
        put(out, 0, kDepth, in.bit_depth);
        put(out, 0, kFlags, (in.signed_pixels ? 1U : 0U) | (in.integer_dwt ? 2U : 0U));
        break;
    case Kind::Padding:
        require(in.width >= 17 && in.width <= 64 && in.height >= 17 && in.height <= 64);
        put(out, 0, kPadWidth, in.width - 17U);
        put(out, 0, kPadHeight, in.height - 17U);
        put(out, 0, kSeed, in.seed);
        out.resize(kPixelsOffset, 0);
        for (const std::int8_t pixel : in.pixels) {
            // cppcheck-suppress useStlAlgorithm
            out.push_back(static_cast<std::uint8_t>(pixel));
        }
        break;
    case Kind::Height:
        require(in.width < kWidthModulus && in.pad_rows < 10);
        put(out, 0, kWidth, in.width);
        put(out, 0, kBlocks, in.blocks);
        put(out, 0, kPadRows, in.pad_rows);
        break;
    case Kind::Every:
        break;
    }
    return out;
}

} // namespace inputfmt::params

#endif // CCSDS122X0B2_FUZZ_FORMAT_PARAMS_HPP
