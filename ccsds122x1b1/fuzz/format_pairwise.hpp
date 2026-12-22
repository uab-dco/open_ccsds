// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input formats of fuzz_pot_weights, fuzz_pairwise and fuzz_pot_train, described once for the
// harnesses (parse) and for the case generator (serialize). Little endian; parsing never fails
// (bytes past the end read as zero).
//
// The parameters of a pairwise operation are the same in the three formats (`Params`, 9 bytes):
//
//   0      omega       9 + value % 8
//   1      b           bit 0 set: -1, else 1
//   2      c_style     value % 7: 0 spread (c below), 1 the smallest C, 2 the largest, 3 the
//   smallest
//                      + 1, 4 the largest - 1, 5 zero, 6 minus one
//   3-6    c           spread over the range of C: smallest + value % (number of values)
//   7      flip        bit 0 set: true
//   8      kind        bit 0 set: unbalanced
//
// fuzz_pot_weights
//   0      mode        0xFF: every (Omega, B, C, kind) on a grid, else one operation
//   1-9    params
//
// fuzz_pairwise
//   0      mode        0: one operation on pairs of samples
//   1-9    params
//   10     depth       samples are below 2^depth in magnitude, 1 + value % 35
//   11     count       number of pairs, value % 65
//   12...  pairs       x then y, 8 bytes each, little endian; reduced to the depth by taking the
//   low
//                      depth + 1 bits as a signed integer; bit 1 of the flip byte makes every
//                      sample its smallest or largest value, chosen by its low bit
//
// fuzz_pot_train
//   0      mode        0xFF: every short pair of sequences; value % 2: 0 training, 1 nominal mean
//   training: 1 omega (9 + value % 8), 2 kind (bit 0 unbalanced), 3 depth (1 + value % 35),
//             4 count (1 + value % 64), 5 style (value % 3: spread; correlated, the second sequence
//             is a multiple of the first plus a little; equal sequences), then 8 bytes per sample
//             of the first sequence and 8 bytes per sample of the second
//   mean:     1 depth (1 + value % 40), 2 count (1 + value % 64), then 8 bytes per sample
#ifndef CCSDS122X1B1_FUZZ_FORMAT_PAIRWISE_HPP
#define CCSDS122X1B1_FUZZ_FORMAT_PAIRWISE_HPP

#include "../../common/fuzz/format_field.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::pairwise {

inline constexpr std::uint8_t kEveryMode = 0xFF;
inline constexpr std::size_t kParamsBytes = 9;
inline constexpr std::size_t kMaxPairs = 64;

inline constexpr Field kByte{.offset = 0, .size = 1};
inline constexpr Field kWord{.offset = 0, .size = 4};
inline constexpr Field kSample{.offset = 0, .size = 8};

/// The parameters of one pairwise operation.
struct Params {
    unsigned omega = 9;
    int b = 1;
    int c = 0;
    bool flip = false;
    bool unbalanced = false;
};

/// @param[in] omega 9 to 16.
/// @return -2^(omega-2).
[[nodiscard]] inline int smallest_c(unsigned omega) {
    return -static_cast<int>(testing122x1::pow2_i64(omega - 2U));
}

/// @param[in] omega 9 to 16.
/// @return 2^(omega-2) - 1.
[[nodiscard]] inline int largest_c(unsigned omega) {
    return static_cast<int>(testing122x1::pow2_i64(omega - 2U)) - 1;
}

/// @param[in] data any input.
/// @param[in] base the offset of the parameters.
/// @return the parameters.
[[nodiscard]] inline Params parse_params(std::span<const std::uint8_t> data, std::size_t base) {
    Params p;
    p.omega = 9U + static_cast<unsigned>(get(data, base, kByte) % 8U);
    p.b = (get(data, base + 1, kByte) & 1U) != 0U ? -1 : 1;
    const auto style = static_cast<unsigned>(get(data, base + 2, kByte) % 7U);
    const int low = smallest_c(p.omega);
    const int high = largest_c(p.omega);
    const std::uint64_t count =
        static_cast<std::uint64_t>(high) - static_cast<std::uint64_t>(low) + 1U;
    const auto spread =
        static_cast<int>(static_cast<std::int64_t>(low) +
                         static_cast<std::int64_t>(get(data, base + 3, kWord) % count));
    const int choices[7] = {spread, low, high, low + 1, high - 1, 0, -1};
    p.c = choices[style];
    p.flip = (get(data, base + 7, kByte) & 1U) != 0U;
    p.unbalanced = (get(data, base + 8, kByte) & 1U) != 0U;
    return p;
}

/// @param[in,out] out the input being built.
/// @param[in] base the offset of the parameters.
/// @param[in] p the parameters; C is written as the spread value (style 0).
inline void append_params(std::vector<std::uint8_t> &out, std::size_t base, const Params &p) {
    require(p.omega >= 9 && p.omega <= 16 && (p.b == 1 || p.b == -1) &&
            p.c >= smallest_c(p.omega) && p.c <= largest_c(p.omega));
    put(out, base, kByte, p.omega - 9U);
    put(out, base + 1, kByte, p.b == -1 ? 1U : 0U);
    put(out, base + 2, kByte, 0);
    put(out, base + 3, kWord, static_cast<std::uint64_t>(p.c - smallest_c(p.omega)));
    put(out, base + 7, kByte, p.flip ? 1U : 0U);
    put(out, base + 8, kByte, p.unbalanced ? 1U : 0U);
}

/// @param[in] raw an unsigned value.
/// @param[in] bits 1 to 62.
/// @return the low `bits` bits of the value read as a two's complement integer.
[[nodiscard]] inline std::int64_t signed_low_bits(std::uint64_t raw, unsigned bits) {
    const std::uint64_t mask = (std::uint64_t{1} << bits) - 1U;
    const std::uint64_t low = raw & mask;
    const std::uint64_t sign = std::uint64_t{1} << (bits - 1U);
    return static_cast<std::int64_t>(low) -
           ((low & sign) != 0U ? static_cast<std::int64_t>(mask) + 1 : 0);
}

// ---------------------------------------------------------------------------------------------

struct WeightsInput {
    bool every = false;
    Params params;
};

/// @param[in] data any input.
/// @return the input of fuzz_pot_weights.
[[nodiscard]] inline WeightsInput parse_weights(std::span<const std::uint8_t> data) {
    WeightsInput in;
    in.every = get(data, 0, kByte) == kEveryMode;
    if (!in.every) {
        in.params = parse_params(data, 1);
    }
    return in;
}

/// @param[in] in the input.
/// @return the bytes of the file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_weights(const WeightsInput &in) {
    std::vector<std::uint8_t> out;
    put(out, 0, kByte, in.every ? kEveryMode : 0U);
    if (!in.every) {
        append_params(out, 1, in.params);
    }
    return out;
}

// ---------------------------------------------------------------------------------------------

struct PairwiseInput {
    Params params;
    unsigned depth = 1;
    bool extremes = false;
    std::vector<std::int64_t> x;
    std::vector<std::int64_t> y;
};

/// @param[in] data any input.
/// @return the input of fuzz_pairwise.
[[nodiscard]] inline PairwiseInput parse_pairwise(std::span<const std::uint8_t> data) {
    PairwiseInput in;
    in.params = parse_params(data, 1);
    in.extremes = (get(data, 8, kByte) & 2U) != 0U;
    in.depth = 1U + static_cast<unsigned>(get(data, 10, kByte) % 35U);
    const std::size_t count = get(data, 11, kByte) % (kMaxPairs + 1U);
    const auto sample = [&](std::size_t at) {
        const std::uint64_t raw = get(data, at, kSample);
        if (in.extremes) {
            const std::int64_t limit = testing122x1::pow2_i64(in.depth);
            return (raw & 1U) != 0U ? limit - 1 : -limit;
        }
        return signed_low_bits(raw, in.depth + 1U);
    };
    for (std::size_t i = 0; i < count; ++i) {
        in.x.push_back(sample(12 + (16 * i)));
        in.y.push_back(sample(12 + (16 * i) + 8));
    }
    return in;
}

/// @param[in] in the input; the samples must be in the range of the depth.
/// @return the bytes of the file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_pairwise(const PairwiseInput &in) {
    require(in.x.size() == in.y.size() && in.x.size() <= kMaxPairs && in.depth >= 1 &&
            in.depth <= 35);
    std::vector<std::uint8_t> out;
    put(out, 0, kByte, 0);
    append_params(out, 1, in.params);
    put(out, 8, kByte, (in.params.flip ? 1U : 0U) | (in.extremes ? 2U : 0U));
    put(out, 10, kByte, in.depth - 1U);
    put(out, 11, kByte, in.x.size());
    for (std::size_t i = 0; i < in.x.size(); ++i) {
        put(out, 12 + (16 * i), kSample, static_cast<std::uint64_t>(in.x[i]));
        put(out, 12 + (16 * i) + 8, kSample, static_cast<std::uint64_t>(in.y[i]));
    }
    return out;
}

// ---------------------------------------------------------------------------------------------

enum class TrainMode : std::uint8_t { Training, Mean, Every };
enum class TrainStyle : std::uint8_t { Spread, Correlated, Equal };

struct TrainInput {
    TrainMode mode = TrainMode::Training;
    unsigned omega = 9;
    bool unbalanced = false;
    unsigned depth = 1;
    TrainStyle style = TrainStyle::Spread;
    std::vector<std::int64_t> x;
    std::vector<std::int64_t> y;
};

/// @param[in] data any input.
/// @return the input of fuzz_pot_train.
[[nodiscard]] inline TrainInput parse_train(std::span<const std::uint8_t> data) {
    TrainInput in;
    const std::uint64_t mode = get(data, 0, kByte);
    if (mode == kEveryMode) {
        in.mode = TrainMode::Every;
        return in;
    }
    if (mode % 2U == 1U) {
        in.mode = TrainMode::Mean;
        in.depth = 1U + static_cast<unsigned>(get(data, 1, kByte) % 40U);
        const std::size_t count = 1U + (get(data, 2, kByte) % 64U);
        for (std::size_t i = 0; i < count; ++i) {
            in.x.push_back(signed_low_bits(get(data, 3 + (8 * i), kSample), in.depth + 1U));
        }
        return in;
    }
    in.omega = 9U + static_cast<unsigned>(get(data, 1, kByte) % 8U);
    in.unbalanced = (get(data, 2, kByte) & 1U) != 0U;
    in.depth = 1U + static_cast<unsigned>(get(data, 3, kByte) % 35U);
    const std::size_t count = 1U + (get(data, 4, kByte) % 64U);
    in.style = static_cast<TrainStyle>(get(data, 5, kByte) % 3U);
    const std::int64_t limit = testing122x1::pow2_i64(in.depth);
    for (std::size_t i = 0; i < count; ++i) {
        const std::int64_t first = signed_low_bits(get(data, 6 + (16 * i), kSample), in.depth + 1U);
        const std::int64_t noise = signed_low_bits(get(data, 6 + (16 * i) + 8, kSample), 3);
        std::int64_t second = signed_low_bits(get(data, 6 + (16 * i) + 8, kSample), in.depth + 1U);
        if (in.style == TrainStyle::Correlated) {
            const std::int64_t scaled = (first / 2) + noise;
            second = scaled >= limit ? limit - 1 : (scaled < -limit ? -limit : scaled);
        } else if (in.style == TrainStyle::Equal) {
            second = first;
        }
        in.x.push_back(first);
        in.y.push_back(second);
    }
    return in;
}

/// @param[in] in the input; the samples must be in the range of the depth.
/// @return the bytes of the file (the correlated and equal styles are written as spread samples:
///         the second sequence is stored as it is, so that the file reads back to the same input
///         only for the style Spread).
[[nodiscard]] inline std::vector<std::uint8_t> serialize_train(const TrainInput &in) {
    std::vector<std::uint8_t> out;
    if (in.mode == TrainMode::Every) {
        put(out, 0, kByte, kEveryMode);
        return out;
    }
    if (in.mode == TrainMode::Mean) {
        require(!in.x.empty() && in.x.size() <= 64 && in.depth >= 1 && in.depth <= 40);
        put(out, 0, kByte, 1);
        put(out, 1, kByte, in.depth - 1U);
        put(out, 2, kByte, in.x.size() - 1U);
        for (std::size_t i = 0; i < in.x.size(); ++i) {
            put(out, 3 + (8 * i), kSample, static_cast<std::uint64_t>(in.x[i]));
        }
        return out;
    }
    require(in.x.size() == in.y.size() && !in.x.empty() && in.x.size() <= 64 && in.depth >= 1 &&
            in.depth <= 35 && in.omega >= 9 && in.omega <= 16 && in.style == TrainStyle::Spread);
    put(out, 0, kByte, 0);
    put(out, 1, kByte, in.omega - 9U);
    put(out, 2, kByte, in.unbalanced ? 1U : 0U);
    put(out, 3, kByte, in.depth - 1U);
    put(out, 4, kByte, in.x.size() - 1U);
    put(out, 5, kByte, 0);
    for (std::size_t i = 0; i < in.x.size(); ++i) {
        put(out, 6 + (16 * i), kSample, static_cast<std::uint64_t>(in.x[i]));
        put(out, 6 + (16 * i) + 8, kSample, static_cast<std::uint64_t>(in.y[i]));
    }
    return out;
}

} // namespace inputfmt::pairwise

#endif // CCSDS122X1B1_FUZZ_FORMAT_PAIRWISE_HPP
