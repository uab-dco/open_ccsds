// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_WEIGHTS_HPP
#define CCSDS122X0B2_CORE_WEIGHTS_HPP

// Hardware-ready core (C++17). Subband weights of the integer DWT (3.9) and BitShift (4.1).
// Weights are powers of two, so a weight is stored as its exponent e (the weight is 2^e) and the
// number of necessarily zero least significant bits of the subband, BitShift, is e.

#include <ccsds122x0b2/core/contracts.hpp>
#include <ccsds122x0b2/core/integer_math.hpp>
#include <ccsds122x0b2/core/limits.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace ccsds122 {

/// The ten subbands, in the order of the custom weight fields of Part 4 (4.2.5.2.10).
enum class Subband : std::uint8_t {
    HH1 = 0,
    HL1,
    LH1,
    HH2,
    HL2,
    LH2,
    HH3,
    HL3,
    LH3,
    LL3,
};

/// @param[in] subband a subband.
/// @return its index in a SubbandWeights, 0 to 9.
[[nodiscard]] constexpr std::size_t subband_index(Subband subband) noexcept {
    return static_cast<std::size_t>(subband);
}

/// Weight exponents of the ten subbands: the weight of a subband is 2^exponent.
struct SubbandWeights {
    std::array<std::uint8_t, kSubbandCount> exponent{}; ///< each 0 to kMaxWeightExponent
};

/// @req 3.9.3 table 3-4 The standard weights of the integer DWT: HH1 2^0; HL1, LH1 and HH2 2^1;
/// HL2, LH2 and HH3 2^2; HL3, LH3 and LL3 2^3.
///
/// @return the standard weights.
[[nodiscard]] constexpr SubbandWeights standard_weights() noexcept {
    SubbandWeights w;
    w.exponent = {0U, 1U, 1U, 1U, 2U, 2U, 2U, 3U, 3U, 3U};
    return w;
}

/// @req 3.9.2, 4.1 The weights of the float DWT: none, which is all exponents zero (BitShift is
/// zero for every subband).
///
/// @return all weights 2^0.
[[nodiscard]] constexpr SubbandWeights unit_weights() noexcept { return SubbandWeights{}; }

/// @req 4.1 BitShift: the number of least significant bits of a subband that are necessarily zero
/// because of its weight.
///
/// @param[in] weights the weights in use.
/// @param[in] subband the subband.
/// @return the exponent of its weight.
[[nodiscard]] constexpr unsigned bit_shift(const SubbandWeights &weights,
                                           Subband subband) noexcept {
    return weights.exponent[subband_index(subband)];
}

/// @req 3.9.2 Multiplies a coefficient by the weight of its subband.
///
/// @param[in] value the coefficient; the product must fit in 32 bits (assured by the limits of
/// table 3-1 for the standard weights).
/// @param[in] exponent the weight exponent, 0 to kMaxWeightExponent.
/// @return value * 2^exponent.
[[nodiscard]] constexpr std::int32_t apply_weight(std::int32_t value, unsigned exponent) noexcept {
    internal::assert_precondition(exponent <= kMaxWeightExponent);
    const std::int64_t product = std::int64_t{value} * power_of_two(exponent);
    internal::assert_fits_int32(product);
    return static_cast<std::int32_t>(product);
}

/// @req 3.9.2 Undoes apply_weight: divides a weighted coefficient by the weight of its subband.
///
/// @param[in] value a weighted coefficient (a multiple of 2^exponent when it comes from
/// apply_weight or from a decoded stream; any value is accepted and rounded down).
/// @param[in] exponent the weight exponent, 0 to kMaxWeightExponent.
/// @return floor(value / 2^exponent), which is exact for a multiple.
[[nodiscard]] constexpr std::int32_t remove_weight(std::int32_t value, unsigned exponent) noexcept {
    internal::assert_precondition(exponent <= kMaxWeightExponent);
    return static_cast<std::int32_t>(floor_div_pow2(value, exponent));
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_WEIGHTS_HPP
