// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input formats of fuzz_pot_plan and fuzz_pot_region, described once for the harnesses (parse) and
// for the case generators (serialize). Little endian; parsing never fails (bytes past the end read
// as zero).
//
// fuzz_pot_plan
//   0      mode        0xFF: every NZ from 1 to 300 and some larger, else one structure
//   1-2    bands       NZ, 1 + value (1 to 65536)
//
// fuzz_pot_region
//   0      mode        1: the samples are given (see below); any other value: generated
//   1      bands       NZ, 1 + value % 40
//   2-3    length      samples of a sequence, f_r N_X: 1 + value % 300
//   4      omega       9 + value % 8
//   5      flags       bit 0: stable flip mode; bit 1: 64-bit samples (else 32-bit, depth at most
//   24);
//                      bit 2: unsigned samples (the range starts at zero); bit 3: no common signal
//                      (the bands are independent noise); bits 4 and 5: regions per collection - 1
//                      (only fuzz_side_pot uses it)
//   6      regions     1 + value % 4
//   7      depth       n + U, the bit depth of the samples: 1 + value % 31 (at most 24 for 32 bits)
//   8-11   seed        seeds the pseudo-random stream
//   12...  gains       one byte per (region, band), counted around: the band follows the common
//                      signal of its region with the gain (value % 5) - 2 halves (-1 to 1 times
//                      it); no bytes: gain 0
//   mode 1: 12... samples, 4 bytes each, signed, region after region, band after band, as many as
//                      regions x bands x length (bytes past the end read as zero); the depth is
//                      ignored, and the range property of the harness is not checked
//
// The samples of region r, band z, position i are the common signal of the region at i times
// the gain of the band, plus small noise, in the range of the depth. This gives bands that are
// correlated, anticorrelated and independent, with the sign of the covariance changing from one
// region to the next, which is what the flip modes need.
// Test code: plain loops read more clearly than the algorithms that cppcheck suggests.
// cppcheck-suppress-file useStlAlgorithm
#ifndef CCSDS122X1B1_FUZZ_FORMAT_POT_REGION_HPP
#define CCSDS122X1B1_FUZZ_FORMAT_POT_REGION_HPP

#include "../../common/fuzz/format_field.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::pot {

inline constexpr std::uint8_t kEveryMode = 0xFF;
inline constexpr std::size_t kHeaderBytes = 12;

inline constexpr Field kByte{.offset = 0, .size = 1};
inline constexpr Field kHalf{.offset = 0, .size = 2};
inline constexpr Field kWord{.offset = 0, .size = 4};

struct PlanInput {
    bool every = false;
    std::uint32_t bands = 1;
};

/// @param[in] data any input.
/// @return the input of fuzz_pot_plan.
[[nodiscard]] inline PlanInput parse_plan(std::span<const std::uint8_t> data) {
    PlanInput in;
    in.every = get(data, 0, kByte) == kEveryMode;
    in.bands = 1U + static_cast<std::uint32_t>(get(data, 1, kHalf));
    return in;
}

/// @param[in] in the input.
/// @return the bytes of the file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_plan(const PlanInput &in) {
    std::vector<std::uint8_t> out;
    put(out, 0, kByte, in.every ? kEveryMode : 0U);
    put(out, 1, kHalf, in.bands - 1U);
    return out;
}

struct RegionInput {
    std::uint32_t bands = 1;
    std::size_t length = 1;
    unsigned omega = 9;
    bool stable = false;
    bool wide = false;
    bool is_unsigned = false;
    bool independent = false;
    unsigned regions = 1;
    unsigned per_collection = 1; ///< regions of each collection but the last, 1 to 4
    unsigned depth = 1;
    std::uint32_t seed = 0;
    std::vector<int> gains;                                    ///< one per (region, band), -2 to 2
    bool literal = false;                                      ///< the samples are given
    std::vector<std::vector<std::vector<std::int64_t>>> given; ///< given[region][band][i]
};

/// @param[in] data any input.
/// @return the input of fuzz_pot_region.
[[nodiscard]] inline RegionInput parse_region(std::span<const std::uint8_t> data) {
    RegionInput in;
    in.bands = 1U + static_cast<std::uint32_t>(get(data, 1, kByte) % 40U);
    in.length = 1U + static_cast<std::size_t>(get(data, 2, kHalf) % 300U);
    in.omega = 9U + static_cast<unsigned>(get(data, 4, kByte) % 8U);
    const std::uint64_t flags = get(data, 5, kByte);
    in.stable = (flags & 1U) != 0U;
    in.wide = (flags & 2U) != 0U;
    in.is_unsigned = (flags & 4U) != 0U;
    in.independent = (flags & 8U) != 0U;
    in.per_collection = 1U + static_cast<unsigned>((flags >> 4U) & 3U);
    in.regions = 1U + static_cast<unsigned>(get(data, 6, kByte) % 4U);
    in.depth = 1U + static_cast<unsigned>(get(data, 7, kByte) % 31U);
    if (!in.wide) {
        in.depth = std::min(in.depth, 24U);
    }
    in.seed = static_cast<std::uint32_t>(get(data, 8, kWord));
    if (get(data, 0, kByte) == 1U) {
        in.literal = true;
        std::size_t at = kHeaderBytes;
        for (unsigned r = 0; r < in.regions; ++r) {
            std::vector<std::vector<std::int64_t>> bands;
            for (std::uint32_t z = 0; z < in.bands; ++z) {
                std::vector<std::int64_t> sequence;
                for (std::size_t i = 0; i < in.length; ++i) {
                    sequence.push_back(static_cast<std::int32_t>(get(data, at, kWord)));
                    at += 4;
                }
                bands.push_back(sequence);
            }
            in.given.push_back(bands);
        }
        return in;
    }
    const Region tail = tail_region(data.size(), kHeaderBytes);
    const std::size_t count = static_cast<std::size_t>(in.regions) * in.bands;
    for (std::size_t i = 0; i < count && tail.size > 0; ++i) {
        in.gains.push_back(static_cast<int>(get(data, kHeaderBytes + (i % tail.size), kByte) % 5U) -
                           2);
    }
    return in;
}

/// @param[in] in the input; the gains are the bytes that follow the header, so that they read back.
/// @return the bytes of the file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_region(const RegionInput &in) {
    require(in.bands >= 1 && in.bands <= 40 && in.length >= 1 && in.length <= 300 &&
            in.omega >= 9 && in.omega <= 16 && in.regions >= 1 && in.regions <= 4 &&
            in.depth >= 1 && in.depth <= 31);
    std::vector<std::uint8_t> out;
    put(out, 0, kByte, in.literal ? 1U : 0U);
    put(out, 1, kByte, in.bands - 1U);
    put(out, 2, kHalf, in.length - 1U);
    put(out, 4, kByte, in.omega - 9U);
    put(out, 5, kByte,
        (in.stable ? 1U : 0U) | (in.wide ? 2U : 0U) | (in.is_unsigned ? 4U : 0U) |
            (in.independent ? 8U : 0U) | ((in.per_collection - 1U) << 4U));
    put(out, 6, kByte, in.regions - 1U);
    put(out, 7, kByte, in.depth - 1U);
    put(out, 8, kWord, in.seed);
    if (in.literal) {
        std::size_t at = kHeaderBytes;
        for (const auto &bands : in.given) {
            for (const auto &sequence : bands) {
                for (const std::int64_t value : sequence) {
                    put(out, at, kWord,
                        static_cast<std::uint64_t>(
                            static_cast<std::uint32_t>(static_cast<std::int32_t>(value))));
                    at += 4;
                }
            }
        }
        return out;
    }
    for (std::size_t i = 0; i < in.gains.size(); ++i) {
        require(in.gains[i] >= -2 && in.gains[i] <= 2);
        put(out, kHeaderBytes + i, kByte, static_cast<std::uint64_t>(in.gains[i] + 2));
    }
    return out;
}

/// The samples of the regions that an input stands for.
///
/// @param[in] in the input.
/// @return samples[region][band] = the sequence of that band in that region.
[[nodiscard]] inline std::vector<std::vector<std::vector<std::int64_t>>>
region_samples(const RegionInput &in) {
    if (in.literal) {
        return in.given;
    }
    std::vector<std::vector<std::vector<std::int64_t>>> out;
    const std::int64_t half = testing122x1::pow2_i64(in.depth - 1U);
    std::uint64_t state =
        (static_cast<std::uint64_t>(in.seed) * 2862933555777941757ULL) + 3037000493ULL;
    const auto next = [&state]() {
        state = (state * 6364136223846793005ULL) + 1442695040888963407ULL;
        return state >> 24U;
    };
    for (unsigned r = 0; r < in.regions; ++r) {
        std::vector<std::int64_t> common(in.length);
        for (std::int64_t &value : common) {
            value = static_cast<std::int64_t>(next() % static_cast<std::uint64_t>(2 * half)) - half;
        }
        std::vector<std::vector<std::int64_t>> bands;
        for (std::uint32_t z = 0; z < in.bands; ++z) {
            const std::size_t at = (static_cast<std::size_t>(r) * in.bands) + z;
            const int gain = (in.independent || at >= in.gains.size()) ? 0 : in.gains[at];
            std::vector<std::int64_t> sequence(in.length);
            for (std::size_t i = 0; i < in.length; ++i) {
                const std::int64_t noise =
                    static_cast<std::int64_t>(
                        next() % static_cast<std::uint64_t>(std::max<std::int64_t>(half / 4, 1))) -
                    (half / 8);
                std::int64_t value =
                    ((common[i] * gain) / 2) +
                    (gain == 0 ? static_cast<std::int64_t>(next() %
                                                           static_cast<std::uint64_t>(2 * half)) -
                                     half
                               : noise);
                value = std::clamp(value, -half, half - 1);
                sequence[i] = in.is_unsigned ? value + half : value;
            }
            bands.push_back(sequence);
        }
        out.push_back(bands);
    }
    return out;
}

} // namespace inputfmt::pot

#endif // CCSDS122X1B1_FUZZ_FORMAT_POT_REGION_HPP
