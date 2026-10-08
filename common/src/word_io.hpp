// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef COMMON_WORD_IO_HPP
#define COMMON_WORD_IO_HPP

// Software part of common: the word sink and word source over byte buffers that connect the
// hardware-ready bit packer and unpacker (common/hw/) to memory. The byte stream is the packed
// stream with the first bit in the most significant bit of byte 0, that is, the stream that
// BitWriter writes and BitReader reads. Interfaces: common/hw/word.hpp.

#include <common/byte_order.hpp>
#include <common/hw/word.hpp>

#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

namespace common {

/// Word sink into a caller-owned byte buffer of fixed capacity, for hw::BitPacker.
///
/// Typical use:
/// \code
/// common::MemoryWordSink sink(storage);
/// common::hw::BitPacker packer;
/// packer.push(value, width, sink);
/// packer.flush(sink);
/// const std::uint64_t size = (packer.bit_count() + 7U) / 8U;
/// if (size > storage.size()) { /* the buffer was too small */ }
/// \endcode
///
/// Words arrive whole, so the sink cannot tell where the stream ends: whether it fit is decided
/// by its owner from the packer's bit_count(), as above. Bytes that do not fit are dropped; the
/// sink never writes outside the buffer. The bytes of the last word that lie beyond the end of
/// the stream are zero where they fit.
class MemoryWordSink {
  public:
    /// Creates a sink positioned at the first byte of the buffer.
    ///
    /// @param[out] bytes the destination. Not owned: it must stay valid while the sink is used.
    ///             May be empty.
    explicit MemoryWordSink(std::span<std::uint8_t> bytes) noexcept : bytes_(bytes) {}

    /// Stores the next word, most significant byte first, as far as it fits.
    ///
    /// @param[in] word the next 64 bits of the stream.
    void put_word(std::uint64_t word) noexcept {
        if (bytes_.size() - used_ >= kWordBytes) {
            internal::store_unsigned<std::endian::big, std::uint64_t>(bytes_.data() + used_, word);
            used_ += kWordBytes;
        } else {
            for (unsigned shift = hw::kWordBits - 8U; used_ < bytes_.size(); shift -= 8U) {
                bytes_[used_] = static_cast<std::uint8_t>(word >> shift);
                ++used_;
            }
        }
    }

  private:
    static constexpr std::size_t kWordBytes = hw::kWordBits / 8U;

    std::span<std::uint8_t> bytes_;
    std::size_t used_ = 0; ///< Bytes stored; never more than the buffer holds.
};

/// Word source over a caller-owned byte buffer, for hw::BitUnpacker. The stream is the whole
/// buffer: its length in bits is 8 times the number of bytes.
class MemoryWordSource {
  public:
    /// Creates a source positioned at the first byte of the buffer.
    ///
    /// @param[in] bytes the stream. Not copied: the memory must stay valid and unmodified while
    ///            the source is used. May be empty.
    explicit MemoryWordSource(std::span<const std::uint8_t> bytes) noexcept : bytes_(bytes) {}

    /// Loads the next word.
    ///
    /// @return the next eight bytes, the first in the most significant position, with bits ==
    ///         64; or, when fewer are left, those bytes top aligned, zeros below them, with bits
    ///         == 8 times their number (0 once the buffer is exhausted).
    hw::SourceWord get_word() noexcept {
        if (bytes_.size() - used_ >= kWordBytes) {
            const auto data =
                internal::load_unsigned<std::endian::big, std::uint64_t>(bytes_.data() + used_);
            used_ += kWordBytes;
            return hw::SourceWord{.data = data, .bits = hw::kWordBits};
        }
        std::uint64_t data = 0;
        unsigned bits = 0;
        for (; used_ < bytes_.size(); ++used_) {
            data |= static_cast<std::uint64_t>(bytes_[used_]) << (hw::kWordBits - 8U - bits);
            bits += 8U;
        }
        return hw::SourceWord{.data = data, .bits = bits};
    }

  private:
    static constexpr std::size_t kWordBytes = hw::kWordBits / 8U;

    std::span<const std::uint8_t> bytes_;
    std::size_t used_ = 0; ///< Bytes already returned.
};

static_assert(sizeof(MemoryWordSink) <= 64 && sizeof(MemoryWordSource) <= 64,
              "sink and source state must stay within one cache line");

} // namespace common

#endif // COMMON_WORD_IO_HPP
