// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_roundtrip, described once for the harness (parse) and for the case generator
// (serialize). The case is a small image and how it is cut into segments:
//
//   0      width    17 + value mod 56
//   1      height   17 + value mod 56
//   2      depth    1 + value mod 25 (bits per pixel)
//   3      flags    bit 0 signed pixels, 1 custom weights, 2 OptDCSelect, 3 OptACSelect, 4 the
//                   segments after the first omit the header parts that repeat
//   4      blocks   S = 16 + value mod 48 blocks per segment (the last has the rest)
//   5      word     1 + value mod 8 bytes per code word
//   6      pattern  mod 4: 0 pseudo-random, 1 ramp, 2 extremes in a checkerboard, 3 constant
//   7-16   custom   the exponents of the weights of HH1 ... LL3, each mod 4 (when flag 1)
//   17...  seed     bytes that seed the pixels (the first eight, little endian)
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_ROUNDTRIP_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_ROUNDTRIP_HPP

#include "../../common/fuzz/format_field.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::roundtrip {

inline constexpr Field kWidth{.offset = 0, .size = 1};
inline constexpr Field kHeight{.offset = 1, .size = 1};
inline constexpr Field kDepth{.offset = 2, .size = 1};
inline constexpr Field kFlags{.offset = 3, .size = 1};
inline constexpr Field kBlocks{.offset = 4, .size = 1};
inline constexpr Field kWord{.offset = 5, .size = 1};
inline constexpr Field kPattern{.offset = 6, .size = 1};
inline constexpr std::size_t kCustomOffset = 7;
inline constexpr std::size_t kSeedOffset = 17;

struct Input {
    unsigned width = 17;  ///< 17 to 72
    unsigned height = 17; ///< 17 to 72
    unsigned depth = 8;   ///< 1 to 25
    bool is_signed = false;
    bool custom_weights = false;
    bool opt_dc = false;
    bool opt_ac = false;
    bool omit_repeated_parts = false;
    unsigned blocks = 16;    ///< 16 to 63
    unsigned word_bytes = 1; ///< 1 to 8
    unsigned pattern = 0;    ///< 0 to 3
    std::array<unsigned, 10> custom{};
    std::uint64_t seed = 0;
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.width = 17U + static_cast<unsigned>(get(data, 0, kWidth) % 56U);
    in.height = 17U + static_cast<unsigned>(get(data, 0, kHeight) % 56U);
    in.depth = 1U + static_cast<unsigned>(get(data, 0, kDepth) % 25U);
    const auto flags = static_cast<unsigned>(get(data, 0, kFlags));
    in.is_signed = (flags & 1U) != 0U;
    in.custom_weights = (flags & 2U) != 0U;
    in.opt_dc = (flags & 4U) != 0U;
    in.opt_ac = (flags & 8U) != 0U;
    in.omit_repeated_parts = (flags & 16U) != 0U;
    in.blocks = 16U + static_cast<unsigned>(get(data, 0, kBlocks) % 48U);
    in.word_bytes = 1U + static_cast<unsigned>(get(data, 0, kWord) % 8U);
    in.pattern = static_cast<unsigned>(get(data, 0, kPattern) % 4U);
    for (std::size_t i = 0; i < in.custom.size(); ++i) {
        in.custom[i] =
            static_cast<unsigned>(get(data, 0, Field{.offset = kCustomOffset + i, .size = 1}) % 4U);
    }
    in.seed = get(data, kSeedOffset, Field{.offset = 0, .size = 8});
    return in;
}

/// @param[in] in a case.
/// @return the bytes of the input file; parse(serialize(in)) is in.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    if (in.width < 17 || in.width > 72 || in.height < 17 || in.height > 72 || in.depth < 1 ||
        in.depth > 25 || in.blocks < 16 || in.blocks > 63 || in.word_bytes < 1 ||
        in.word_bytes > 8 || in.pattern > 3) {
        std::abort();
    }
    std::vector<std::uint8_t> out;
    put(out, 0, kWidth, in.width - 17U);
    put(out, 0, kHeight, in.height - 17U);
    put(out, 0, kDepth, in.depth - 1U);
    put(out, 0, kFlags,
        (in.is_signed ? 1U : 0U) | (in.custom_weights ? 2U : 0U) | (in.opt_dc ? 4U : 0U) |
            (in.opt_ac ? 8U : 0U) | (in.omit_repeated_parts ? 16U : 0U));
    put(out, 0, kBlocks, in.blocks - 16U);
    put(out, 0, kWord, in.word_bytes - 1U);
    put(out, 0, kPattern, in.pattern);
    for (std::size_t i = 0; i < in.custom.size(); ++i) {
        put(out, 0, Field{.offset = kCustomOffset + i, .size = 1}, in.custom[i]);
    }
    put(out, kSeedOffset, Field{.offset = 0, .size = 8}, in.seed);
    return out;
}

} // namespace inputfmt::roundtrip

#endif // CCSDS122X0B2_FUZZ_FORMAT_ROUNDTRIP_HPP
