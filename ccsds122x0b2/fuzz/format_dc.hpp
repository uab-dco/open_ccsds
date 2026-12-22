// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_dc, described once for the harness (parse) and for the case generator
// (serialize). Mode 0xFF runs the exhaustive checks (the other bytes are ignored); else:
//
//   0      mode    0xFF: exhaustive; anything else: one segment
//   1      blocks  S - 1, mod 40: S from 1 to 40
//   2      depth   BitDepthAC of the segment, mod 32 (the AC coefficients themselves play no part
//                  in the coding of the DC coefficients)
//   3      shift   BitShift(LL3), mod 4
//   4      flags   bit 0: optimum selection (OptDCSelect)
//   5      scale   mod 32: each DC coefficient is the signed 32-bit number below, shifted right
//                  (arithmetically) by this many bits
//   6...   dc      4 bytes each, little endian, as many as S (missing bytes read as zero)
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_DC_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_DC_HPP

#include "../../common/fuzz/format_field.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::dc {

inline constexpr std::uint8_t kEveryMode = 0xFF;

inline constexpr Field kMode{.offset = 0, .size = 1};
inline constexpr Field kBlocks{.offset = 1, .size = 1};
inline constexpr Field kDepth{.offset = 2, .size = 1};
inline constexpr Field kShift{.offset = 3, .size = 1};
inline constexpr Field kFlags{.offset = 4, .size = 1};
inline constexpr Field kScale{.offset = 5, .size = 1};
inline constexpr std::size_t kValuesOffset = 6;
inline constexpr Field kValue{.offset = 0, .size = 4};

struct Input {
    bool every = false;
    unsigned bit_depth_ac = 0; ///< 0 to 31
    unsigned bit_shift = 0;    ///< 0 to 3
    bool optimum = false;
    unsigned scale = 0;           ///< 0 to 31
    std::vector<std::int32_t> dc; ///< S coefficients (1 to 40), already scaled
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
    const std::size_t blocks = 1U + static_cast<std::size_t>(get(data, 0, kBlocks) % 40U);
    in.bit_depth_ac = static_cast<unsigned>(get(data, 0, kDepth) % 32U);
    in.bit_shift = static_cast<unsigned>(get(data, 0, kShift) % 4U);
    in.optimum = (get(data, 0, kFlags) & 1U) != 0U;
    in.scale = static_cast<unsigned>(get(data, 0, kScale) % 32U);
    for (std::size_t i = 0; i < blocks; ++i) {
        const auto raw = static_cast<std::int32_t>(
            static_cast<std::uint32_t>(get(data, kValuesOffset + 4U * i, kValue)));
        in.dc.push_back(raw >> in.scale);
    }
    return in;
}

/// @param[in] in a case; every coefficient is a multiple of 2^scale or, for a negative one, close
/// enough that the shifted value is the number stored (the generator passes values whose shifted
/// form is what parse gives back).
/// @return the bytes of the input file; parse(serialize(in)) is in.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out;
    if (in.every) {
        put(out, 0, kMode, kEveryMode);
        return out;
    }
    require(!in.dc.empty() && in.dc.size() <= 40 && in.bit_depth_ac < 32 && in.bit_shift < 4 &&
            in.scale < 32);
    put(out, 0, kMode, 0);
    put(out, 0, kBlocks, in.dc.size() - 1U);
    put(out, 0, kDepth, in.bit_depth_ac);
    put(out, 0, kShift, in.bit_shift);
    put(out, 0, kFlags, in.optimum ? 1U : 0U);
    put(out, 0, kScale, in.scale);
    for (std::size_t i = 0; i < in.dc.size(); ++i) {
        // The stored number is the coefficient shifted left; the low bits are lost on parsing, so
        // the coefficient must be representable.
        const std::int64_t stored = std::int64_t{in.dc[i]} * (std::int64_t{1} << in.scale);
        require(stored >= INT32_MIN && stored <= INT32_MAX);
        put(out, kValuesOffset + 4U * i, kValue,
            static_cast<std::uint32_t>(static_cast<std::int32_t>(stored)));
    }
    return out;
}

} // namespace inputfmt::dc

#endif // CCSDS122X0B2_FUZZ_FORMAT_DC_HPP
