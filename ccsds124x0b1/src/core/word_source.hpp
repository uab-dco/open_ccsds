// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_WORD_SOURCE_HPP
#define CCSDS124X0B1_CORE_WORD_SOURCE_HPP

// Hardware-ready core (C++17). A string of bits kept in words: what the recovering decoder does
// with the output vectors that it has to read again. The bits are packed in the order of
// transmission, the first one in the most significant bit of the first word. This is a bit source
// of core/stream_interface.hpp. It has nothing to do with the layout of the vectors of
// core/bit_vector.hpp.

#include <ccsds124x0b1/core/bit_vector.hpp>
#include <ccsds124x0b1/core/contracts.hpp>
#include <ccsds124x0b1/core/stream_interface.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds124 {

/// @param[in] bits a number of bits.
/// @return the words that keep them.
[[nodiscard]] constexpr std::size_t kept_words(std::uint64_t bits) noexcept {
    return static_cast<std::size_t>((bits + kVectorWordBits - 1U) / kVectorWordBits);
}

/// Keeps the next bits of a source in words, with zeros after the last one.
///
/// @param[in,out] source the stream; `bits` bits are taken from it. Where it ends before that,
///                zeros are kept.
/// @param[in] bits the number of bits.
/// @param[out] words at least kept_words(bits) words; the others are not written.
template <typename Source>
void keep_bits(Source &source, std::uint64_t bits, VectorView words) noexcept {
    static_assert(is_bit_source<Source>::value, "keep_bits needs a bit source");
    std::uint64_t left = bits;
    for (std::size_t w = 0; w < kept_words(bits); ++w) {
        const unsigned count = left < kVectorWordBits ? static_cast<unsigned>(left)
                                                      : static_cast<unsigned>(kVectorWordBits);
        const std::uint32_t value = source.peek_bits(count);
        source.skip_bits(count);
        words[w] = value << (kVectorWordBits - count); // count is at least 1 here
        left -= count;
    }
}

/// A bit source over bits that keep_bits() put into words.
class WordSource {
  public:
    /// @param[in] words at least kept_words(bits) words; they must stay valid and unchanged.
    /// @param[in] bits the length of the stream.
    WordSource(ConstVectorView words, std::uint64_t bits) noexcept : words_(words), bits_(bits) {
        internal::assert_precondition(kept_words(bits) <= words.size());
    }

    /// @param[in] count 0 to 32.
    /// @return the next count bits, the first one most significant; zeros past the end.
    [[nodiscard]] std::uint32_t peek_bits(unsigned count) const noexcept {
        if (count == 0U || position_ >= bits_) {
            return 0U;
        }
        const auto first = static_cast<std::size_t>(position_ / kVectorWordBits);
        const auto offset = static_cast<unsigned>(position_ % kVectorWordBits);
        const std::uint64_t window =
            (std::uint64_t{word(first)} << kVectorWordBits) | std::uint64_t{word(first + 1U)};
        // The window starts at bit `offset` of the first word; what lies past the end of the
        // stream is zero, because keep_bits() fills with zeros.
        const std::uint64_t aligned = window << offset;
        return static_cast<std::uint32_t>(aligned >> (2U * kVectorWordBits - count));
    }

    /// @param[in] count 0 to 32.
    void skip_bits(unsigned count) noexcept { position_ += count; }

    /// @return whether more bits were consumed than the stream holds.
    [[nodiscard]] bool overrun() const noexcept { return position_ > bits_; }

    /// @return the number of bits consumed.
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return position_; }

  private:
    /// @param[in] index a word number.
    /// @return the word, or zero past the words of the stream.
    [[nodiscard]] std::uint32_t word(std::size_t index) const noexcept {
        return index < kept_words(bits_) ? words_[index] : 0U;
    }

    ConstVectorView words_;
    std::uint64_t bits_;
    std::uint64_t position_ = 0U;
};

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_WORD_SOURCE_HPP
