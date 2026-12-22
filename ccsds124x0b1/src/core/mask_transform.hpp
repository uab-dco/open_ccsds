// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_MASK_TRANSFORM_HPP
#define CCSDS124X0B1_CORE_MASK_TRANSFORM_HPP

// Hardware-ready core (C++17). How equation 21 (5.3.3.2) prepares the mask before it is
// run-length coded, H = M XOR (M<<), and the inverse.
//
// M<< is M shifted one place toward the most significant bit, with 0 entering at bit 0 and bit
// F-1 dropped (equation 1). So H(0) = M(0) and H(i) = M(i) XOR M(i-1). The inverse is
// M(0) = H(0), M(i) = H(i) XOR M(i-1): each bit of M is the XOR of H from bit 0 up to it.

#include <ccsds124x0b1/core/bit_vector.hpp>
#include <ccsds124x0b1/core/contracts.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds124 {

/// @req 1.6.1 5.3.3.2 One word of M XOR (M<<).
///
/// @param[in] word a word of M.
/// @param[in] below the word of M just below it, or 0 for word 0.
/// @param[in] keep the bits of this word that belong to the vector (word_mask), which drops the
///            bit that the shift moves above bit F-1.
/// @return the same word of M XOR (M<<).
[[nodiscard]] constexpr std::uint32_t mask_transform_word(std::uint32_t word, std::uint32_t below,
                                                          std::uint32_t keep) noexcept {
    return (word ^ ((word << 1U) | (below >> (kVectorWordBits - 1U)))) & keep;
}

/// @req 5.3.3.2 One word of M, from the same word of H = M XOR (M<<).
///
/// @param[in] transformed a word of H.
/// @param[in] below the word of M (not of H) just below it, or 0 for word 0.
/// @param[in] keep the bits of this word that belong to the vector (word_mask).
/// @return the same word of M.
[[nodiscard]] constexpr std::uint32_t
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): same shape as mask_transform_word
inverse_mask_transform_word(std::uint32_t transformed, std::uint32_t below,
                            std::uint32_t keep) noexcept {
    std::uint32_t word = transformed;
    // XOR of all bits from bit 0 of the word up to each bit, in five steps.
    for (unsigned shift = 1U; shift < kVectorWordBits; shift <<= 1U) {
        word ^= word << shift;
    }
    // The XOR of all the lower words of H is the top bit of the word of M below.
    if ((below >> (kVectorWordBits - 1U)) != 0U) {
        word = ~word;
    }
    return word & keep;
}

/// @req 5.3.3.2 Recovers M from M XOR (M<<), in place.
///
/// @param[in,out] vector M XOR (M<<) on input, M on output; word_count(length) words.
/// @param[in] length F.
inline void invert_mask_transform(VectorView vector, std::uint32_t length) noexcept {
    internal::assert_precondition(vector.size() == word_count(length));
    std::uint32_t below = 0U;
    for (std::uint32_t w = 0U; w < vector.size(); ++w) {
        below = inverse_mask_transform_word(vector[w], below, word_mask(length, w));
        vector[w] = below;
    }
}

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_MASK_TRANSFORM_HPP
