// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef COMMON_HW_BIT_PACKER_HPP
#define COMMON_HW_BIT_PACKER_HPP

// Hardware-ready part of common (C++17).

#include <common/hw/contracts.hpp>
#include <common/hw/word.hpp>

#include <cstdint>

namespace common::hw {

/// MSB-first bit packer: takes fields of 0 to 64 bits and emits 64-bit words to a sink.
///
/// Typical use (the sink is any class with put_word, see common/hw/word.hpp):
/// \code
/// common::hw::BitPacker packer;
/// packer.push(0x5, 3, sink);
/// packer.push(delta, width, sink);
/// const unsigned last_bits = packer.flush(sink); // end of stream
/// const std::uint64_t length_bits = packer.bit_count();
/// \endcode
///
/// Work per call is bounded and constant: push() and flush() have no loop and call put_word() at
/// most once. This holds because a field is at most one word wide and fewer than 64 bits are
/// pending between calls.
///
/// One object packs one stream. After flush() the stream is complete: assign a new object
/// (packer = BitPacker{}) before packing another one.
///
/// State: one 64-bit shift register, a 6-bit fill level in an unsigned and the 64-bit length.
class BitPacker {
  public:
    /// Maximum width of one push() call.
    static constexpr unsigned kMaxFieldBits = kWordBits;

    /// Appends a field of n bits, most significant bit first.
    ///
    /// Must not be called after flush() on the same stream (caller contract, not checked).
    ///
    /// @tparam Sink a class with void put_word(std::uint64_t).
    /// @param[in] value the field, in the low n bits. The upper bits must be zero (caller
    ///            contract, asserted).
    /// @param[in] n field width in bits, 0 to kMaxFieldBits (64; larger values are a caller
    ///            contract violation, asserted). With 0, value must be 0 and nothing happens.
    /// @param[in,out] sink receives one word when this field completes one.
    template <class Sink> void push(std::uint64_t value, unsigned n, Sink &sink) noexcept {
        internal::assert_field_width(n);
        internal::assert_value_fits(value, n);
        const unsigned room = kWordBits - fill_; // 1 to 64
        if (n < room) {
            // value << (room - n), in two steps: room - n is 64 when fill_ and n are both 0.
            acc_ |= (value << (room - n - 1U)) << 1U;
            fill_ += n;
        } else {
            const unsigned rest = n - room; // 0 to 63: bits that go to the next word
            sink.put_word(acc_ | (value >> rest));
            // value << (64 - rest), in two steps: gives 0 when rest is 0.
            acc_ = (value << (kWordBits - 1U - rest)) << 1U;
            fill_ = rest;
        }
        bit_count_ += n;
    }

    /// Ends the stream: emits the pending bits, if any, as a last word padded with zero bits.
    ///
    /// The stream is bit_count() bits long: all words emitted by push() hold 64 stream bits, and
    /// the word emitted here, if any, holds the returned number of them. Calling flush() again
    /// emits nothing and returns 0.
    ///
    /// @tparam Sink a class with void put_word(std::uint64_t).
    /// @param[in,out] sink receives the last word when bits are pending.
    /// @return the number of stream bits in the word emitted by this call, 1 to 63; 0 when no
    ///         word was emitted (the stream length was a multiple of 64).
    template <class Sink> unsigned flush(Sink &sink) noexcept {
        const unsigned pending = fill_;
        if (pending != 0U) {
            sink.put_word(acc_);
            acc_ = 0;
            fill_ = 0;
        }
        return pending;
    }

    /// Length of the stream so far. The padding added by flush() is not counted. A core that
    /// must pad the stream to a multiple of some size computes the padding from this value and
    /// pushes zeros before flush().
    ///
    /// @return the sum of the widths of all fields pushed.
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return bit_count_; }

  private:
    std::uint64_t acc_ = 0; ///< Pending bits, top aligned; the bits below them are zero.
    unsigned fill_ = 0;     ///< Number of pending bits, 0 to 63.
    std::uint64_t bit_count_ = 0;
};

static_assert(sizeof(BitPacker) <= 64, "BitPacker state must stay within one cache line");

} // namespace common::hw

#endif // COMMON_HW_BIT_PACKER_HPP
