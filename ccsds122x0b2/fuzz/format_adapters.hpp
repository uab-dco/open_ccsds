// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_adapters, described once for the harness (parse) and for the case generator
// (serialize). The case is a raw image file (src/raw_image.hpp) and how to read it:
//
//   0      width    17 + value mod 24
//   1      height   17 + value mod 24
//   2      depth    1 + value mod 28 (bits per pixel; 28 is the largest of the float DWT)
//   3      flags    bit 0 signed pixels, 1 big endian, 2 the file is cut by one byte (refused),
//                   3 one sample is out of range (refused)
//   4      bytes    sample size: 1 for value mod 4 = 0, 2 for 1, 4 for 2, 3 for 3 (not a size)
//   5-12   seed     u64
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_ADAPTERS_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_ADAPTERS_HPP

#include "../../common/fuzz/format_field.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <vector>

namespace inputfmt::adapters {

inline constexpr Field kWidth{.offset = 0, .size = 1};
inline constexpr Field kHeight{.offset = 1, .size = 1};
inline constexpr Field kDepth{.offset = 2, .size = 1};
inline constexpr Field kFlags{.offset = 3, .size = 1};
inline constexpr Field kBytes{.offset = 4, .size = 1};
inline constexpr Field kSeed{.offset = 5, .size = 8};

struct Input {
    unsigned width = 17;  ///< 17 to 40
    unsigned height = 17; ///< 17 to 40
    unsigned depth = 8;   ///< 1 to 28
    bool is_signed = false;
    bool big_endian = false;
    bool cut = false;
    bool bad_sample = false;
    unsigned size_code = 0; ///< 0 to 3: 1, 2, 4 bytes, and 3 (not a size)
    std::uint64_t seed = 0;
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.width = 17U + static_cast<unsigned>(get(data, 0, kWidth) % 24U);
    in.height = 17U + static_cast<unsigned>(get(data, 0, kHeight) % 24U);
    in.depth = 1U + static_cast<unsigned>(get(data, 0, kDepth) % 28U);
    const auto flags = static_cast<unsigned>(get(data, 0, kFlags));
    in.is_signed = (flags & 1U) != 0U;
    in.big_endian = (flags & 2U) != 0U;
    in.cut = (flags & 4U) != 0U;
    in.bad_sample = (flags & 8U) != 0U;
    in.size_code = static_cast<unsigned>(get(data, 0, kBytes) % 4U);
    in.seed = get(data, 0, kSeed);
    return in;
}

/// @param[in] in a case.
/// @return the bytes of the input file; parse(serialize(in)) is in.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    if (in.width < 17 || in.width > 40 || in.height < 17 || in.height > 40 || in.depth < 1 ||
        in.depth > 28 || in.size_code > 3) {
        std::abort();
    }
    std::vector<std::uint8_t> out;
    put(out, 0, kWidth, in.width - 17U);
    put(out, 0, kHeight, in.height - 17U);
    put(out, 0, kDepth, in.depth - 1U);
    put(out, 0, kFlags,
        (in.is_signed ? 1U : 0U) | (in.big_endian ? 2U : 0U) | (in.cut ? 4U : 0U) |
            (in.bad_sample ? 8U : 0U));
    put(out, 0, kBytes, in.size_code);
    put(out, 0, kSeed, in.seed);
    return out;
}

} // namespace inputfmt::adapters

#endif // CCSDS122X0B2_FUZZ_FORMAT_ADAPTERS_HPP
