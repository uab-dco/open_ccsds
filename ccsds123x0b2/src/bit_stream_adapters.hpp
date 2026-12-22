// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_BIT_STREAM_ADAPTERS_HPP
#define CCSDS123X0B2_BIT_STREAM_ADAPTERS_HPP

// Software library (C++23). The three bit streams of core/entropy_interface.hpp over memory, made
// from the hardware-ready bit packer and unpacker of common/. In all three the first bit of the
// stream is the most significant bit of byte 0 (CCSDS 123.0-B-2, 1.6.3).
//
// The unpacker of common/ reads forwards only. The backward stream, which the hybrid decoder needs
// (5.4.3.3.1), feeds it the bits of the buffer in reverse order: the words are taken from the end
// of the buffer and their bits are mirrored, and every field that is read is mirrored back. In
// hardware a mirrored word is only a different wiring; in software it is a few shifts and masks.

#include <common/hw/bit_packer.hpp>
#include <common/hw/bit_unpacker.hpp>
#include <common/hw/word.hpp>
#include <common/word_io.hpp>

#include <cstddef>
#include <cstdint>
#include <span>

namespace ccsds123 {

namespace internal {

/// Mirrors the 64 bits of a word: bit i of the result is bit 63 - i of the argument. It swaps
/// neighboring bits, then pairs, then groups of 4, 8, 16 and 32.
///
/// @param[in] value any word.
/// @return the word with its bits in reverse order.
[[nodiscard]] constexpr std::uint64_t reverse_bits(std::uint64_t value) noexcept {
    value = ((value >> 1U) & 0x5555555555555555ULL) | ((value & 0x5555555555555555ULL) << 1U);
    value = ((value >> 2U) & 0x3333333333333333ULL) | ((value & 0x3333333333333333ULL) << 2U);
    value = ((value >> 4U) & 0x0F0F0F0F0F0F0F0FULL) | ((value & 0x0F0F0F0F0F0F0F0FULL) << 4U);
    value = ((value >> 8U) & 0x00FF00FF00FF00FFULL) | ((value & 0x00FF00FF00FF00FFULL) << 8U);
    value = ((value >> 16U) & 0x0000FFFF0000FFFFULL) | ((value & 0x0000FFFF0000FFFFULL) << 16U);
    return (value >> 32U) | (value << 32U);
}

/// Word source for the unpacker that delivers the bits of a byte buffer from the last one to the
/// first one (the contract of common/hw/word.hpp, applied to the mirrored stream).
class ReversedWordSource {
  public:
    /// @param[in] bytes the stream; it is not copied and must stay valid and unchanged.
    explicit ReversedWordSource(std::span<const std::uint8_t> bytes) noexcept
        : bytes_(bytes), left_(bytes.size()) {}

    /// @return the next word of the mirrored stream: the 8 bytes before those already returned,
    ///         mirrored, or the fewer bytes that are left, top aligned.
    common::hw::SourceWord get_word() noexcept {
        const std::size_t count = left_ < kWordBytes ? left_ : kWordBytes;
        left_ -= count;
        // The bytes as one big-endian number, right aligned. Mirrored, it is top aligned and
        // starts with the last bit of these bytes.
        std::uint64_t value = 0;
        for (std::size_t i = 0; i < count; ++i) {
            value = (value << 8U) | bytes_[left_ + i];
        }
        return common::hw::SourceWord{.data = reverse_bits(value),
                                      .bits = static_cast<unsigned>(8U * count)};
    }

  private:
    static constexpr std::size_t kWordBytes = common::hw::kWordBits / 8U;

    std::span<const std::uint8_t> bytes_;
    std::size_t left_; ///< bytes not yet returned
};

} // namespace internal

/// Bit sink over a caller-owned byte buffer. Bits that do not fit are dropped and the sink
/// remembers it (overflowed()).
class PackerSink {
  public:
    /// @param[out] bytes the destination; not owned, it must stay valid while the sink is used.
    ///             May be empty, to count bits.
    explicit PackerSink(std::span<std::uint8_t> bytes) noexcept
        : words_(bytes), capacity_bits_(std::uint64_t{bytes.size()} * 8U) {}

    /// Appends a field, most significant bit first.
    ///
    /// @param[in] value an unsigned integer below 2^count.
    /// @param[in] count 0 to 32.
    void write_bits(std::uint32_t value, unsigned count) noexcept {
        packer_.push(value, count, words_);
    }

    /// @return the number of bits written, including those that did not fit.
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return packer_.bit_count(); }

    /// Stores the bits that are still pending; call once, after the last write_bits(). The unused
    /// bits of the last byte are zero.
    void finish() noexcept { static_cast<void>(packer_.flush(words_)); }

    /// @return whether the stream is longer than the buffer.
    [[nodiscard]] bool overflowed() const noexcept { return bit_count() > capacity_bits_; }

  private:
    common::hw::BitPacker packer_;
    common::MemoryWordSink words_;
    std::uint64_t capacity_bits_;
};

/// Forward bit source over a byte buffer.
class UnpackerSource {
  public:
    /// @param[in] bytes the stream; it is not copied and must stay valid and unchanged.
    explicit UnpackerSource(std::span<const std::uint8_t> bytes) noexcept : words_(bytes) {}

    /// @param[in] count 0 to 32.
    /// @return the next count bits, the first one most significant; zeros past the end.
    [[nodiscard]] std::uint32_t peek_bits(unsigned count) const noexcept {
        return static_cast<std::uint32_t>(unpacker_.peek(count, words_));
    }

    /// @param[in] count 0 to 32.
    void skip_bits(unsigned count) noexcept { unpacker_.consume(count, words_); }

    /// @return whether more bits were consumed than the stream holds (sticky).
    [[nodiscard]] bool overrun() const noexcept { return unpacker_.overrun(); }

    /// @return the number of bits consumed.
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return unpacker_.bit_count(); }

  private:
    // Peeking fills the buffer of the unpacker, which changes no bit that a caller can observe.
    mutable common::hw::BitUnpacker unpacker_;
    mutable common::MemoryWordSource words_;
};

/// Backward bit source over a byte buffer. The position starts after the last bit.
class UnpackerBackwardSource {
  public:
    /// @param[in] bytes the stream; it is not copied and must stay valid and unchanged.
    explicit UnpackerBackwardSource(std::span<const std::uint8_t> bytes) noexcept
        : words_(bytes), total_bits_(std::uint64_t{bytes.size()} * 8U) {}

    /// @param[in] count 0 to 32.
    /// @return the count bits before the position, in stream order: the bit next to the position
    ///         is the least significant one. Bits before the start of the stream are zeros.
    [[nodiscard]] std::uint32_t peek_bits_backward(unsigned count) const noexcept {
        const std::uint64_t mirrored = unpacker_.peek(count, words_);
        // The count bits are right aligned; mirroring the word moves them, in stream order, to
        // its top. A shift by 64 is not defined, hence the case of no bits.
        return count == 0U ? 0U
                           : static_cast<std::uint32_t>(internal::reverse_bits(mirrored) >>
                                                        (common::hw::kWordBits - count));
    }

    /// @param[in] count 0 to 32.
    void skip_bits_backward(unsigned count) noexcept { unpacker_.consume(count, words_); }

    /// @return whether the position moved back past the start of the stream (sticky).
    [[nodiscard]] bool overrun() const noexcept { return unpacker_.overrun(); }

    /// @return the number of bits before the position; 0 after an overrun.
    [[nodiscard]] std::uint64_t bits_before_position() const noexcept {
        const std::uint64_t consumed = unpacker_.bit_count();
        return consumed < total_bits_ ? total_bits_ - consumed : 0U;
    }

  private:
    mutable common::hw::BitUnpacker unpacker_;
    mutable internal::ReversedWordSource words_;
    std::uint64_t total_bits_;
};

} // namespace ccsds123

#endif // CCSDS123X0B2_BIT_STREAM_ADAPTERS_HPP
