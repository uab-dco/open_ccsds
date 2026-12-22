// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_BIT_STREAM_ADAPTERS_HPP
#define CCSDS121X0B3_BIT_STREAM_ADAPTERS_HPP

// Software library (C++23). The two bit streams of core/stream_interface.hpp over memory, made
// from the hardware-ready bit packer and unpacker of common/. In both the first bit of the stream
// is the most significant bit of byte 0 (1.6.1: the first bit transmitted comes first).
//
// Local copy of the same file of ccsds124x0b1 (itself a copy of the two forward
// adapters of ccsds123x0b2), unchanged except for the namespace.

#include <common/hw/bit_packer.hpp>
#include <common/hw/bit_unpacker.hpp>
#include <common/word_io.hpp>

#include <cstddef>
#include <cstdint>
#include <span>

namespace ccsds121 {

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

} // namespace ccsds121

#endif // CCSDS121X0B3_BIT_STREAM_ADAPTERS_HPP
