// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_gaggle, described once for the harness (parse) and for the case generator
// (serialize). Mode 0xFF runs the exhaustive checks (the other bytes are ignored); else:
//
//   0      mode    0xFF: exhaustive; anything else: one sequence
//   1      n       N - 1, mod 10: N from 1 to 10
//   2      flags   bit 0: optimum selection (else heuristic); bit 1: signed values
//                  (-2^(N-1) to 2^(N-1) - 1; else 0 to 2^N - 1)
//   3-4    count   S - 1, u16, mod 100: S from 1 to 100
//   5...   values  2 bytes each, little endian, as many as S (missing bytes read as zero), each
//                  reduced to the range of the values by modulo
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_GAGGLE_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_GAGGLE_HPP

#include "../../common/fuzz/format_field.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::gaggle {

inline constexpr std::uint8_t kEveryMode = 0xFF;
inline constexpr unsigned kMaxCount = 100;

inline constexpr Field kMode{.offset = 0, .size = 1};
inline constexpr Field kN{.offset = 1, .size = 1};
inline constexpr Field kFlags{.offset = 2, .size = 1};
inline constexpr Field kCount{.offset = 3, .size = 2};
inline constexpr std::size_t kValuesOffset = 5;
inline constexpr Field kValue{.offset = 0, .size = 2};

struct Input {
    bool every = false;
    unsigned n = 2; ///< 1 to 10
    bool optimum = false;
    bool is_signed = false;
    std::vector<std::int32_t> values; ///< S values, 1 to 100, within the range of N and the sign
};

/// @param[in] in a case.
/// @return the smallest value.
[[nodiscard]] inline std::int32_t smallest(const Input &in) {
    return in.is_signed ? -(1 << (in.n - 1)) : 0;
}

/// @param[in] in a case.
/// @return the largest value.
[[nodiscard]] inline std::int32_t largest(const Input &in) {
    return in.is_signed ? (1 << (in.n - 1)) - 1 : (1 << in.n) - 1;
}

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
    in.n = 1U + static_cast<unsigned>(get(data, 0, kN) % 10U);
    const auto flags = static_cast<unsigned>(get(data, 0, kFlags));
    in.optimum = (flags & 1U) != 0U;
    in.is_signed = (flags & 2U) != 0U;
    const std::size_t count = 1U + static_cast<std::size_t>(get(data, 0, kCount) % kMaxCount);
    const std::int32_t low = smallest(in);
    const auto range = static_cast<std::uint32_t>(largest(in) - low + 1);
    for (std::size_t i = 0; i < count; ++i) {
        const auto raw = static_cast<std::uint32_t>(get(data, kValuesOffset + 2U * i, kValue));
        in.values.push_back(low + static_cast<std::int32_t>(raw % range));
    }
    return in;
}

/// @param[in] in a case with every value in its range.
/// @return the bytes of the input file; parse(serialize(in)) is in.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out;
    if (in.every) {
        put(out, 0, kMode, kEveryMode);
        return out;
    }
    require(in.n >= 1 && in.n <= 10 && !in.values.empty() && in.values.size() <= kMaxCount);
    put(out, 0, kMode, 0);
    put(out, 0, kN, in.n - 1U);
    put(out, 0, kFlags, (in.optimum ? 1U : 0U) | (in.is_signed ? 2U : 0U));
    put(out, 0, kCount, in.values.size() - 1U);
    const std::int32_t low = smallest(in);
    for (std::size_t i = 0; i < in.values.size(); ++i) {
        require(in.values[i] >= low && in.values[i] <= largest(in));
        put(out, kValuesOffset + 2U * i, kValue, static_cast<std::uint64_t>(in.values[i] - low));
    }
    return out;
}

} // namespace inputfmt::gaggle

#endif // CCSDS122X0B2_FUZZ_FORMAT_GAGGLE_HPP
