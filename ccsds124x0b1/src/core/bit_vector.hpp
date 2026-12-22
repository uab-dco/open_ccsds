// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_BIT_VECTOR_HPP
#define CCSDS124X0B1_CORE_BIT_VECTOR_HPP

// Hardware-ready core (C++17). How the core holds a binary vector of F bits.
//
// An F-bit vector is W = word_count(F) words of 32 bits in memory of the caller. Bit i of the
// standard (1.6.1: bit F-1 is transmitted first, bit 0 last) is bit i % 32 of word i / 32. The
// bits of the last word above bit F-1 are zero: every function here and in the other core headers
// requires it of the vectors it reads (a caller contract) and keeps it in the vectors it writes.
//
// With this layout the reversals of the standard (<a>, 1.6.1) are never materialized: a function
// that codes <a> walks the words of a in the other direction.

#include <ccsds124x0b1/core/array_view.hpp>
#include <ccsds124x0b1/core/contracts.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>

namespace ccsds124 {

/// A vector, or several in a row, that is only read.
using ConstVectorView = ArrayView<const std::uint32_t>;
/// A vector, or several in a row, that may be written.
using VectorView = ArrayView<std::uint32_t>;

/// Number of bits in a word of a vector. Not from the standard.
inline constexpr std::uint32_t kVectorWordBits = 32U;

/// @param[in] length F, 1 to kMaxVectorLength.
/// @return W, the number of words of a vector of F bits.
[[nodiscard]] constexpr std::uint32_t word_count(std::uint32_t length) noexcept {
    return (length + kVectorWordBits - 1U) / kVectorWordBits;
}

/// @param[in] length F, 1 to kMaxVectorLength.
/// @return the number of bits of the vector that are in its last word, 1 to 32.
[[nodiscard]] constexpr unsigned top_word_bits(std::uint32_t length) noexcept {
    return static_cast<unsigned>(length - (word_count(length) - 1U) * kVectorWordBits);
}

/// @param[in] length F, 1 to kMaxVectorLength.
/// @param[in] index a word of the vector, 0 to word_count(length) - 1.
/// @return the bits of that word that belong to the vector: all ones, except in the last word.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): length and index are conventional
[[nodiscard]] constexpr std::uint32_t word_mask(std::uint32_t length,
                                                std::uint32_t index) noexcept {
    internal::assert_precondition(index < word_count(length));
    if (index + 1U < word_count(length)) {
        return ~std::uint32_t{0};
    }
    return ~std::uint32_t{0} >> (kVectorWordBits - top_word_bits(length));
}

/// @param[in] vector any view.
/// @return the same elements, only to be read.
[[nodiscard]] inline ConstVectorView read_only(VectorView vector) noexcept {
    return {vector.data(), vector.size()};
}

/// @param[in] view a view.
/// @param[in] offset first element of the part; offset + count must not exceed view.size().
/// @param[in] count number of elements of the part.
/// @return the part of the view.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): offset and count are conventional
[[nodiscard]] inline VectorView subview(VectorView view, std::size_t offset,
                                        std::size_t count) noexcept {
    internal::assert_precondition(offset <= view.size());
    internal::assert_precondition(count <= view.size() - offset);
    return {view.data() + offset, count};
}

namespace internal {

/// Asserts that a view holds a vector of F bits: the right number of words, and zeros above bit
/// F-1. Internal, a contract check like those of contracts.hpp.
///
/// @param[in] vector the view; must have word_count(length) words with no '1' above bit F-1.
/// @param[in] length F, 1 to kMaxVectorLength.
inline void assert_is_vector([[maybe_unused]] ConstVectorView vector,
                             [[maybe_unused]] std::uint32_t length) noexcept {
    assert(vector.size() == word_count(length) &&
           (vector[vector.size() - 1U] & ~word_mask(length, word_count(length) - 1U)) == 0U);
}

} // namespace internal

/// Sets all bits to zero.
///
/// @param[out] vector the vector.
inline void clear_vector(VectorView vector) noexcept {
    for (std::size_t w = 0; w < vector.size(); ++w) {
        vector[w] = 0U;
    }
}

/// Copies a vector.
///
/// @param[in] from the vector to copy.
/// @param[out] to as many words as `from`.
inline void copy_vector(ConstVectorView from, VectorView to) noexcept {
    internal::assert_precondition(from.size() == to.size());
    for (std::size_t w = 0; w < from.size(); ++w) {
        to[w] = from[w];
    }
}

/// Sets one bit to one.
///
/// @param[in,out] vector the vector.
/// @param[in] position the bit number of the standard; below 32 * vector.size().
inline void set_bit(VectorView vector, std::uint32_t position) noexcept {
    vector[position / kVectorWordBits] |= std::uint32_t{1} << (position % kVectorWordBits);
}

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_BIT_VECTOR_HPP
