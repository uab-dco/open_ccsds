// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_dwt2d, described once for the harness (parse) and for the case generator
// (serialize). Mode 0xFF runs the exhaustive checks (the other bytes are ignored); else:
//
//   0      mode     0xFF: exhaustive; else mode % 6 is the pattern of the image:
//                   0 samples: the numbers of the tail, row by row from the first, repeated
//                   1 constant: c
//                   2 linear: a x + b y + c, with x the column and y the row
//                   3 checkerboard of the smallest and largest value of the depth
//                   4 rows alternately the smallest and the largest value
//                   5 columns alternately the smallest and the largest value
//   1      width    (W - 24) / 8, mod 6: W from 24 to 64
//   2      height   (H - 24) / 8, mod 6
//   3      depth    R - 1, mod 25: R from 1 to 25
//   4      signed   bit 0: signed pixels
//   5...   tail     samples, 4 bytes each, little endian, for the pattern 0, reduced to R bits
//                   (modulo, then shifted to the signed range for signed pixels); for the patterns
//                   1 and 2 the signed bytes c (pattern 1), or a, b and c (pattern 2); every value
//                   is clamped to the range of the depth
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_DWT2D_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_DWT2D_HPP

#include "../../common/fuzz/format_field.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::dwt2d {

inline constexpr std::uint8_t kEveryMode = 0xFF;

enum class Pattern : std::uint8_t { Samples, Constant, Linear, Checkerboard, Rows, Columns };

inline constexpr Field kMode{.offset = 0, .size = 1};
inline constexpr Field kWidth{.offset = 1, .size = 1};
inline constexpr Field kHeight{.offset = 2, .size = 1};
inline constexpr Field kDepth{.offset = 3, .size = 1};
inline constexpr Field kSigned{.offset = 4, .size = 1};
inline constexpr std::size_t kTailOffset = 5;
inline constexpr Field kSample{.offset = 0, .size = 4};
inline constexpr Field kByte{.offset = 0, .size = 1};

struct Input {
    bool every = false;
    Pattern pattern = Pattern::Constant;
    std::uint32_t width = 24;  ///< 24 to 64, a multiple of 8
    std::uint32_t height = 24; ///< 24 to 64, a multiple of 8
    unsigned depth = 8;        ///< 1 to 25
    bool signed_pixels = false;
    std::vector<std::uint32_t> samples; ///< Samples: raw numbers (any number, possibly none)
    std::int8_t a = 0;                  ///< Linear
    std::int8_t b = 0;                  ///< Linear
    std::int8_t c = 0;                  ///< Constant, Linear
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
    in.pattern = static_cast<Pattern>(mode % 6U);
    in.width = 24U + 8U * static_cast<std::uint32_t>(get(data, 0, kWidth) % 6U);
    in.height = 24U + 8U * static_cast<std::uint32_t>(get(data, 0, kHeight) % 6U);
    in.depth = 1U + static_cast<unsigned>(get(data, 0, kDepth) % 25U);
    in.signed_pixels = (get(data, 0, kSigned) & 1U) != 0U;
    if (in.pattern == Pattern::Samples) {
        const Region tail = tail_region(data.size(), kTailOffset);
        for (std::size_t i = 0; i < tail.size / 4U; ++i) {
            in.samples.push_back(
                static_cast<std::uint32_t>(get(data, kTailOffset + 4U * i, kSample)));
        }
    } else if (in.pattern == Pattern::Constant) {
        in.c = static_cast<std::int8_t>(get(data, kTailOffset, kByte));
    } else if (in.pattern == Pattern::Linear) {
        in.a = static_cast<std::int8_t>(get(data, kTailOffset, kByte));
        in.b = static_cast<std::int8_t>(get(data, kTailOffset + 1U, kByte));
        in.c = static_cast<std::int8_t>(get(data, kTailOffset + 2U, kByte));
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
            in.height <= 64 && in.height % 8 == 0 && in.depth >= 1 && in.depth <= 25);
    put(out, 0, kMode, static_cast<std::uint64_t>(in.pattern));
    put(out, 0, kWidth, (in.width - 24U) / 8U);
    put(out, 0, kHeight, (in.height - 24U) / 8U);
    put(out, 0, kDepth, in.depth - 1U);
    put(out, 0, kSigned, in.signed_pixels ? 1U : 0U);
    out.resize(kTailOffset, 0);
    if (in.pattern == Pattern::Samples) {
        for (std::size_t i = 0; i < in.samples.size(); ++i) {
            put(out, kTailOffset + 4U * i, kSample, in.samples[i]);
        }
    } else if (in.pattern == Pattern::Constant) {
        put(out, kTailOffset, kByte, static_cast<std::uint8_t>(in.c));
    } else if (in.pattern == Pattern::Linear) {
        put(out, kTailOffset, kByte, static_cast<std::uint8_t>(in.a));
        put(out, kTailOffset + 1U, kByte, static_cast<std::uint8_t>(in.b));
        put(out, kTailOffset + 2U, kByte, static_cast<std::uint8_t>(in.c));
    }
    return out;
}

} // namespace inputfmt::dwt2d

#endif // CCSDS122X0B2_FUZZ_FORMAT_DWT2D_HPP
