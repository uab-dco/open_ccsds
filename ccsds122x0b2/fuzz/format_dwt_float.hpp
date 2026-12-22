// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_dwt_float, described once for the harness (parse) and for the case
// generator (serialize):
//
//   0      kind     mod 4: 0 one line, 1 a whole frame, 2 rounding of values half way, 3 refused
//                   values of the rounding
//   1      a        kind 0: half length N = 3 + a mod 30; kind 1: width 17 + a mod 40
//   2      b        kind 0: the magnitude of the samples is 2^(1 + b mod 26); kind 1: height
//                   17 + b mod 40
//   3      pattern  mod 4: 0 pseudo-random, 1 ramp, 2 extremes in a checkerboard, 3 constant
//   4-11   seed     u64
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_DWT_FLOAT_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_DWT_FLOAT_HPP

#include "../../common/fuzz/format_field.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <vector>

namespace inputfmt::dwt_float {

inline constexpr Field kKind{.offset = 0, .size = 1};
inline constexpr Field kA{.offset = 1, .size = 1};
inline constexpr Field kB{.offset = 2, .size = 1};
inline constexpr Field kPattern{.offset = 3, .size = 1};
inline constexpr Field kSeed{.offset = 4, .size = 8};

struct Input {
    unsigned kind = 0;    ///< 0 to 3
    unsigned a = 0;       ///< the raw byte
    unsigned b = 0;       ///< the raw byte
    unsigned pattern = 0; ///< 0 to 3
    std::uint64_t seed = 0;
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.kind = static_cast<unsigned>(get(data, 0, kKind) % 4U);
    in.a = static_cast<unsigned>(get(data, 0, kA));
    in.b = static_cast<unsigned>(get(data, 0, kB));
    in.pattern = static_cast<unsigned>(get(data, 0, kPattern) % 4U);
    in.seed = get(data, 0, kSeed);
    return in;
}

/// @param[in] in a case.
/// @return the bytes of the input file; parse(serialize(in)) is in.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    if (in.kind > 3 || in.a > 255 || in.b > 255 || in.pattern > 3) {
        std::abort();
    }
    std::vector<std::uint8_t> out;
    put(out, 0, kKind, in.kind);
    put(out, 0, kA, in.a);
    put(out, 0, kB, in.b);
    put(out, 0, kPattern, in.pattern);
    put(out, 0, kSeed, in.seed);
    return out;
}

} // namespace inputfmt::dwt_float

#endif // CCSDS122X0B2_FUZZ_FORMAT_DWT_FLOAT_HPP
