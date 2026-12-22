// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_iwt, described once for the harness (parse) and for the case generator
// (serialize). Little endian; parsing never fails (bytes past the end read as zero).
//
//   0      mode        0xFF: every small signal and every length (see fuzz_iwt.cpp);
//                      any other value: one sequence
//   one sequence
//   1-2    length      N, 1 + value (1 to 65536)
//   3      depth       m = n + U, the bit depth of the samples, 1 + value % 31
//   4      flags       bit 0: the samples are signed (else unsigned); bit 1: 64-bit samples
//                      (else 32-bit, and m is at most 29); bit 2: extremes (each sample is the
//                      smallest or the largest value of its range, chosen by the low bit of its
//                      bytes); else the samples are spread over the range; bit 3: the output text
//                      has the single-level result only (the harness checks both anyway)
//   5...   data        any number of bytes; sample i takes the four bytes that start at byte
//                      4 i of the data, counted around (no data: all samples are the smallest
//                      value of the range)
#ifndef CCSDS122X1B1_FUZZ_FORMAT_IWT_HPP
#define CCSDS122X1B1_FUZZ_FORMAT_IWT_HPP

#include "../../common/fuzz/format_field.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::iwt {

inline constexpr std::uint8_t kEverySignalMode = 0xFF;
inline constexpr std::size_t kHeaderBytes = 5;
inline constexpr unsigned kMaxDepth32 = 29;

inline constexpr Field kMode{.offset = 0, .size = 1};
inline constexpr Field kLength{.offset = 1, .size = 2};
inline constexpr Field kDepth{.offset = 3, .size = 1};
inline constexpr Field kFlags{.offset = 4, .size = 1};

struct Input {
    bool every_signal = false;
    std::size_t length = 1; ///< N, 1 to 65536
    unsigned depth = 1;     ///< m, 1 to 31 (1 to 29 for 32-bit samples)
    bool is_signed = false;
    bool wide_samples = false; ///< 64-bit samples
    bool extremes = false;
    bool single_only = false; ///< the output text omits the five-level result
    std::vector<std::uint8_t> data;
};

/// @param[in] data any input.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.every_signal = get(data, 0, kMode) == kEverySignalMode;
    if (in.every_signal) {
        return in;
    }
    in.length = static_cast<std::size_t>(get(data, 0, kLength)) + 1U;
    in.depth = 1U + static_cast<unsigned>(get(data, 0, kDepth) % 31U);
    const std::uint64_t flags = get(data, 0, kFlags);
    in.is_signed = (flags & 1U) != 0U;
    in.wide_samples = (flags & 2U) != 0U;
    in.extremes = (flags & 4U) != 0U;
    in.single_only = (flags & 8U) != 0U;
    if (!in.wide_samples) {
        in.depth = std::min(in.depth, kMaxDepth32);
    }
    const Region tail = tail_region(data.size(), kHeaderBytes);
    in.data.assign(data.begin() + static_cast<std::ptrdiff_t>(tail.start),
                   data.begin() + static_cast<std::ptrdiff_t>(tail.start + tail.size));
    return in;
}

/// @param[in] in the input.
/// @return the smallest value of a sample.
[[nodiscard]] inline std::int64_t smallest(const Input &in) {
    return in.is_signed ? -testing122x1::pow2_i64((in.depth - 1U)) : 0;
}

/// @param[in] in the input.
/// @return the largest value of a sample.
[[nodiscard]] inline std::int64_t largest(const Input &in) {
    return in.is_signed ? testing122x1::pow2_i64((in.depth - 1U)) - 1
                        : testing122x1::pow2_i64(in.depth) - 1;
}

/// @param[in] in the input.
/// @return the N samples that it stands for.
[[nodiscard]] inline std::vector<std::int64_t> samples(const Input &in) {
    std::vector<std::int64_t> out;
    const std::int64_t low = smallest(in);
    const std::int64_t span = largest(in) - low + 1;
    for (std::size_t i = 0; i < in.length; ++i) {
        std::uint64_t raw = 0;
        for (std::size_t j = 0; j < 4 && !in.data.empty(); ++j) {
            raw |= static_cast<std::uint64_t>(in.data[((4U * i) + j) % in.data.size()]) << (8U * j);
        }
        if (in.data.empty()) {
            out.push_back(low);
        } else if (in.extremes) {
            out.push_back((raw & 1U) != 0U ? largest(in) : low);
        } else {
            out.push_back(low + static_cast<std::int64_t>(raw % static_cast<std::uint64_t>(span)));
        }
    }
    return out;
}

/// @param[in] in the input; the data is whatever should reach the samples.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out;
    if (in.every_signal) {
        put(out, 0, kMode, kEverySignalMode);
        return out;
    }
    require(in.length >= 1 && in.length <= 65536 && in.depth >= 1 && in.depth <= 31);
    put(out, 0, kMode, 0);
    put(out, 0, kLength, in.length - 1U);
    put(out, 0, kDepth, in.depth - 1U);
    put(out, 0, kFlags,
        (in.is_signed ? 1U : 0U) | (in.wide_samples ? 2U : 0U) | (in.extremes ? 4U : 0U) |
            (in.single_only ? 8U : 0U));
    out.insert(out.end(), in.data.begin(), in.data.end());
    return out;
}

/// The data that makes the samples of a short sequence what they should be, for the normal style.
///
/// @param[in] in the input, with its depth, signedness and length set.
/// @param[in] values the wanted samples, in the range of the input; at least one.
/// @return the data bytes: four per sample.
[[nodiscard]] inline std::vector<std::uint8_t> data_for(const Input &in,
                                                        const std::vector<std::int64_t> &values) {
    require(!values.empty() && !in.extremes);
    std::vector<std::uint8_t> bytes;
    for (const std::int64_t value : values) {
        require(value >= smallest(in) && value <= largest(in));
        const auto raw = static_cast<std::uint64_t>(value - smallest(in));
        for (std::size_t j = 0; j < 4; ++j) {
            bytes.push_back(static_cast<std::uint8_t>(raw >> (8U * j)));
        }
    }
    return bytes;
}

} // namespace inputfmt::iwt

#endif // CCSDS122X1B1_FUZZ_FORMAT_IWT_HPP
