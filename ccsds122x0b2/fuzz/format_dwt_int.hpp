// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_dwt_int, described once for the harness (parse) and for the case generator
// (serialize). Mode 0xFF runs the exhaustive checks over small signals (the other bytes are
// ignored); else mode % 2 is the direction:
//
//   0      mode     0xFF: exhaustive; else bit 0: 0 forward (a signal of 2N samples is given),
//                   1 inverse (N low-pass and N high-pass coefficients are given)
//   1      n        N - 3, mod 38: N from 3 to 40
//   2      shift    mod 13: every value is the signed 16-bit number that follows, shifted left by
//   it 3...   values   forward: x[0] to x[2N-1]; inverse: C[0] to C[N-1] and then D[0] to D[N-1];
//                   signed 16 bits each, little endian
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_DWT_INT_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_DWT_INT_HPP

#include "../../common/fuzz/format_field.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::dwt_int {

inline constexpr std::uint8_t kEveryMode = 0xFF;
inline constexpr unsigned kMinN = 3;
inline constexpr unsigned kMaxN = 40;
inline constexpr unsigned kMaxShift = 12;

inline constexpr Field kMode{.offset = 0, .size = 1};
inline constexpr Field kN{.offset = 1, .size = 1};
inline constexpr Field kShift{.offset = 2, .size = 1};
inline constexpr std::size_t kValuesOffset = 3;
inline constexpr Field kValue{.offset = 0, .size = 2};

struct Input {
    bool every = false;
    bool inverse = false;
    unsigned n = kMinN;               ///< 3 to 40
    unsigned shift = 0;               ///< 0 to 12
    std::vector<std::int32_t> values; ///< 2N values, already shifted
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
    in.inverse = (mode & 1U) != 0U;
    in.n = kMinN + static_cast<unsigned>(get(data, 0, kN) % (kMaxN - kMinN + 1U));
    in.shift = static_cast<unsigned>(get(data, 0, kShift) % (kMaxShift + 1U));
    for (std::size_t i = 0; i < 2U * in.n; ++i) {
        const auto raw = static_cast<std::uint16_t>(get(data, kValuesOffset + 2U * i, kValue));
        in.values.push_back(static_cast<std::int32_t>(static_cast<std::int16_t>(raw)) *
                            (1 << in.shift));
    }
    return in;
}

/// @param[in] in an input; every value a multiple of 2^shift whose quotient fits in 16 bits.
/// @return the bytes of the input file; parse(serialize(in)) is in.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out;
    if (in.every) {
        put(out, 0, kMode, kEveryMode);
        return out;
    }
    require(in.n >= kMinN && in.n <= kMaxN && in.shift <= kMaxShift &&
            in.values.size() == 2U * in.n);
    put(out, 0, kMode, in.inverse ? 1U : 0U);
    put(out, 0, kN, in.n - kMinN);
    put(out, 0, kShift, in.shift);
    for (std::size_t i = 0; i < in.values.size(); ++i) {
        const std::int32_t scaled = in.values[i] / (1 << in.shift);
        require(scaled * (1 << in.shift) == in.values[i] && scaled >= -32768 && scaled <= 32767);
        put(out, kValuesOffset + 2U * i, kValue, static_cast<std::uint16_t>(scaled));
    }
    return out;
}

} // namespace inputfmt::dwt_int

#endif // CCSDS122X0B2_FUZZ_FORMAT_DWT_INT_HPP
