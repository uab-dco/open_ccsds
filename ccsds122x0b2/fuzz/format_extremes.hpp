// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_extremes, described once for the harness (parse) and for the case generator
// (serialize). The case names one of the extreme sizes of the standard and a few seed bytes; the
// harness synthesizes the image (and everything else) from them, so a case file is 12 bytes:
//
//   0      kind     mod 8: 0 the widest image (2^20 columns, 17 rows, S = 16); 1 the same in one
//                   segment of the largest S (2^20 blocks); 2 the tallest image that is coded
//                   here (17 columns, 2^20 + 3 rows, S = 16); 3 the smallest image with the
//                   largest S; 4 the depths of the integer DWT (64 x 48); 5 the depths of the
//                   float DWT (40 x 40); 6 the largest SegByteLimit (40 x 40, filled to 2^27
//                   bytes); 7 the arithmetic of the sizes at the largest image (nothing coded)
//   1      depth    mod 3: 0 the smallest depth, 1 a middle one, 2 the largest of the kind (kind
//                   7: which height)
//   2      pattern  mod 4: 0 pseudo-random, 1 ramp, 2 extremes in a checkerboard, 3 constant
//                   (kind 7: bit 0 says the width, 2^20 or 17)
//   3      flags    bit 0 signed pixels, bits 4 to 6 the code word length - 1
//   4-11   seed     u64
//
// Bytes past the end of the input read as zero. The kinds 0, 1, 2 and 6 take seconds to minutes
// and memory in the hundreds of megabytes: they run only when the environment variable
// CCSDS122_EXTREME is set, and otherwise as kind 3.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_EXTREMES_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_EXTREMES_HPP

#include "../../common/fuzz/format_field.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::extremes {

inline constexpr Field kKind{.offset = 0, .size = 1};
inline constexpr Field kDepth{.offset = 1, .size = 1};
inline constexpr Field kPattern{.offset = 2, .size = 1};
inline constexpr Field kFlags{.offset = 3, .size = 1};
inline constexpr Field kSeed{.offset = 4, .size = 8};

struct Input {
    unsigned kind = 0;    ///< 0 to 7
    unsigned depth = 0;   ///< 0 to 2
    unsigned pattern = 0; ///< 0 to 3
    bool is_signed = false;
    unsigned word_bytes = 1; ///< 1 to 8
    std::uint64_t seed = 0;
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.kind = static_cast<unsigned>(get(data, 0, kKind) % 8U);
    in.depth = static_cast<unsigned>(get(data, 0, kDepth) % 3U);
    in.pattern = static_cast<unsigned>(get(data, 0, kPattern) % 4U);
    const auto flags = static_cast<unsigned>(get(data, 0, kFlags));
    in.is_signed = (flags & 1U) != 0U;
    in.word_bytes = 1U + ((flags >> 4U) % 8U);
    in.seed = get(data, 0, kSeed);
    return in;
}

/// @param[in] in a case.
/// @return the bytes of the input file; parse(serialize(in)) is in.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out;
    put(out, 0, kKind, in.kind);
    put(out, 0, kDepth, in.depth);
    put(out, 0, kPattern, in.pattern);
    put(out, 0, kFlags, (in.is_signed ? 1U : 0U) | ((in.word_bytes - 1U) << 4U));
    put(out, 0, kSeed, in.seed);
    return out;
}

} // namespace inputfmt::extremes

#endif // CCSDS122X0B2_FUZZ_FORMAT_EXTREMES_HPP
