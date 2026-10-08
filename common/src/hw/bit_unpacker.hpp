// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef COMMON_HW_BIT_UNPACKER_HPP
#define COMMON_HW_BIT_UNPACKER_HPP

// Hardware-ready part of common (C++17).

#include <common/hw/contracts.hpp>
#include <common/hw/word.hpp>

#include <cstdint>

namespace common::hw {

/// MSB-first bit unpacker: reads 64-bit words from a source and serves windows of up to 64 bits.
///
/// Typical use (the source is any class with get_word, see common/hw/word.hpp):
/// \code
/// common::hw::BitUnpacker unpacker;
/// const std::uint64_t window = unpacker.peek(48, source); // look at the next code
/// unpacker.consume(length, source);                       // take its actual length
/// if (unpacker.overrun()) { /* the stream was shorter than the decoding needed */ }
/// \endcode
///
/// End of stream. Reading is never an error at the call site: bits past the end of the stream
/// read as zero. Consuming any of them sets overrun(), which is sticky, so a decoder may test it
/// once, after decoding. Peeking past the end does not set it, and consuming exactly up to the
/// last bit is not an overrun.
///
/// Work per call is bounded and constant: peek() and consume() have no loop and call get_word()
/// at most once. The buffer is topped up at the start of a call, whenever it holds fewer than 64
/// bits, so after any call to peek() it holds at least 64: a consume() that follows it does not
/// touch the source, and neither does a second peek(). The source is first read by the first
/// call, never by the constructor, and is not read again after a word with bits < 64.
///
/// One object unpacks one stream. Assign a new object before unpacking another one.
///
/// State: a 128-bit shift register in two 64-bit halves, a 7-bit level in an unsigned, two flags
/// and the 64-bit position.
class BitUnpacker {
  public:
    /// Maximum width of one peek() or consume() call.
    static constexpr unsigned kMaxFieldBits = kWordBits;

    /// Returns the next n bits without consuming them.
    ///
    /// @tparam Source a class with common::hw::SourceWord get_word().
    /// @param[in] n window width in bits, 0 to kMaxFieldBits (64; larger values are a caller
    ///            contract violation, asserted).
    /// @param[in,out] source read once when the buffer holds fewer than 64 bits and the end of
    ///                the stream has not been seen.
    /// @return the next n bits in the low n bits of the result, the first one as the most
    ///         significant; bits past the end of the stream are zero. The upper bits are zero.
    template <class Source> [[nodiscard]] std::uint64_t peek(unsigned n, Source &source) noexcept {
        internal::assert_field_width(n);
        refill(source);
        if (n == 0U) {
            return 0U; // the shift below would be by 64
        }
        return high_ >> (kWordBits - n);
    }

    /// Advances by n bits.
    ///
    /// @tparam Source a class with common::hw::SourceWord get_word().
    /// @param[in] n number of bits to consume, 0 to kMaxFieldBits (64; larger values are a
    ///            caller contract violation, asserted). Consuming bits past the end of the
    ///            stream sets overrun().
    /// @param[in,out] source read once when the buffer holds fewer than 64 bits and the end of
    ///                the stream has not been seen.
    template <class Source> void consume(unsigned n, Source &source) noexcept {
        internal::assert_field_width(n);
        refill(source);
        if (n == kWordBits) {
            high_ = low_;
            low_ = 0;
        } else if (n != 0U) {
            high_ = (high_ << n) | (low_ >> (kWordBits - n));
            low_ <<= n;
        }
        // refill() left at least 64 bits unless the stream has ended, so n can exceed the level
        // only past the end. The register is all zeros below the buffered bits, so after the end
        // it keeps supplying zeros and only the level has to stop at zero.
        if (n > fill_) {
            overrun_ = true;
            fill_ = 0;
        } else {
            fill_ -= n;
        }
        position_ += n;
    }

    /// Position in bits from the start of the stream. Counts bits consumed past the end too.
    ///
    /// @return the sum of the widths of all consume() calls.
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return position_; }

    /// Tests whether more bits were consumed than the stream holds. Sticky.
    ///
    /// @return true once a consume() has gone past the last bit of the stream.
    [[nodiscard]] bool overrun() const noexcept { return overrun_; }

  private:
    /// When fewer than 64 bits are buffered and the stream has not ended, appends one word.
    ///
    /// @tparam Source a class with common::hw::SourceWord get_word().
    /// @param[in,out] source where the word comes from.
    template <class Source> void refill(Source &source) noexcept {
        if (fill_ < kWordBits && !ended_) {
            const SourceWord word = source.get_word();
            internal::assert_source_word(word);
            // Insert below the fill_ (0 to 63) bits already there; low_ is all zero here.
            high_ |= word.data >> fill_;
            // word.data << (64 - fill_), in two steps: gives 0 when fill_ is 0.
            low_ = (word.data << (kWordBits - 1U - fill_)) << 1U;
            fill_ += word.bits;
            ended_ = word.bits < kWordBits;
        }
    }

    std::uint64_t high_ = 0; ///< The next 64 bits, the first one in bit 63.
    std::uint64_t low_ = 0;  ///< The bits after those; zero below the buffered ones.
    unsigned fill_ = 0;      ///< Buffered stream bits, 0 to 127.
    bool ended_ = false;     ///< The last word of the stream has been read.
    bool overrun_ = false;
    std::uint64_t position_ = 0;
};

static_assert(sizeof(BitUnpacker) <= 64, "BitUnpacker state must stay within one cache line");

} // namespace common::hw

#endif // COMMON_HW_BIT_UNPACKER_HPP
