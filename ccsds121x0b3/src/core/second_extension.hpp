// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_SECOND_EXTENSION_HPP
#define CCSDS121X0B3_CORE_SECOND_EXTENSION_HPP

// Hardware-ready core (C++17). The transformation of the second-extension option (3.4.1) and its
// inverse. The inverse is not in the Blue Book: it is the decoding logic of the Green Book
// (CCSDS 120.0-G-4, 5.4, steps 1 to 4 and table 5-1), computed here without a table.

#include <ccsds121x0b3/core/contracts.hpp>
#include <ccsds121x0b3/core/limits.hpp>
#include <ccsds121x0b3/core/status.hpp>

#include <cstdint>

namespace ccsds121 {

/// The value that gamma_of_pair returns when the true value is at least 2^63 (the sum of the two
/// samples is 2^32 or more, which needs n = 32).
inline constexpr std::uint64_t kGammaSaturated = ~std::uint64_t{0};

/// Largest codeword value that the inverse transformation accepts, and that the reader of the
/// codeword is given as its limit: 2^63 + 2^31 - 1. Larger values need a stream of more than 2^63
/// zeros; this implementation does not decode them.
inline constexpr std::uint64_t kMaxGammaInverse =
    (std::uint64_t{1} << 63U) + (std::uint64_t{1} << 31U) - 1U;

/// @req 3.4.1 gamma = (d1 + d2) (d1 + d2 + 1) / 2 + d2 for a pair of consecutive preprocessed
/// samples (d1, d2) = (delta_(2j-1), delta_(2j)). For the first pair of a block with a reference
/// sample d1 is 0 (the caller passes 0).
///
/// @param[in] first d1, 0 to 2^32 - 1.
/// @param[in] second d2, 0 to 2^32 - 1.
/// @return gamma, exactly when d1 + d2 is below 2^32; otherwise kGammaSaturated (the true value is
///         then at least 2^63, far more than a no-compression block costs, so only "too large"
///         matters).
[[nodiscard]] constexpr std::uint64_t gamma_of_pair(std::uint32_t first,
                                                    std::uint32_t second) noexcept {
    const std::uint64_t sum = std::uint64_t{first} + std::uint64_t{second};
    if (sum >= (std::uint64_t{1} << 32U)) {
        return kGammaSaturated;
    }
    return sum * (sum + 1U) / 2U + second; // sum < 2^32: the product is below 2^64
}

/// The pair that a gamma stands for, with the row of the Green Book table that holds it.
struct GammaDecoding {
    std::uint32_t first = 0U;  ///< delta_(2j-1)
    std::uint32_t second = 0U; ///< delta_(2j)
    std::uint64_t beta = 0U;   ///< d1 + d2: the row of the table
    std::uint64_t ms = 0U;     ///< beta (beta + 1) / 2: the first gamma of the row
};

/// @req 3.4.1 Inverse of gamma_of_pair (Green Book 5.4): beta is the largest integer whose
/// triangular number ms = beta (beta + 1) / 2 does not exceed gamma (table 5-1 of the Green Book
/// gives beta and ms for gamma up to 44, and the rule for all rows); then d2 = gamma - ms and
/// d1 = beta - d2.
///
/// @param[in] gamma the codeword value, at most kMaxGammaInverse.
/// @return the pair, whose members are at most beta (and possibly more than the largest n-bit
///         value: the caller checks them against n), with beta and ms.
[[nodiscard]] constexpr GammaDecoding pair_of_gamma(std::uint64_t gamma) noexcept {
    internal::assert_at_most(gamma, kMaxGammaInverse);
    // Binary search for the largest beta in 0 to 2^32 - 1 with beta (beta + 1) / 2 <= gamma: the
    // search interval halves 32 times. beta (beta + 1) is below 2^64.
    std::uint64_t low = 0U;
    std::uint64_t high = (std::uint64_t{1} << 32U) - 1U;
    for (unsigned step = 0U; step < 32U; ++step) {
        const std::uint64_t middle = low + (high - low + 1U) / 2U;
        if (middle * (middle + 1U) / 2U <= gamma) {
            low = middle;
        } else {
            high = middle - 1U;
        }
    }
    GammaDecoding out;
    out.beta = low;
    out.ms = low * (low + 1U) / 2U;
    const std::uint64_t second = gamma - out.ms;
    out.second = static_cast<std::uint32_t>(second);
    out.first = static_cast<std::uint32_t>(out.beta - second);
    return out;
}

} // namespace ccsds121

#endif // CCSDS121X0B3_CORE_SECOND_EXTENSION_HPP
