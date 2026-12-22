// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_BIT_READER_HPP
#define CCSDS122X0B2_CORE_BIT_READER_HPP

// Hardware-ready core (C++17). The bit source that the segment decoder reads from: bytes, first
// bit most significant, with a limit in bits. Reads past the limit give zeros and are counted, so
// that a decoder can read a whole unit and then ask once whether the data ran out (a sticky
// overrun: tightly scoped, inside this object, queried at points chosen by
// the decoder, never global). The position goes on counting past the limit, and overrun() is
// derived from it.

#include <ccsds122x0b2/core/array_view.hpp>
#include <ccsds122x0b2/core/contracts.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds122 {

/// Reads bits from a byte string up to a limit.
class BitReader {
  public:
    /// @param[in] bytes the data; must outlive the reader.
    /// @param[in] start_bit the position of the first bit to read, which may be past the limit.
    /// @param[in] limit_bits the number of bits of the data that exist, counted from bit 0 of
    /// `bytes`; a value above 8 * bytes.size() is lowered to it.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the position and the limit
    BitReader(ArrayView<const std::uint8_t> bytes, std::uint64_t start_bit,
              std::uint64_t limit_bits) noexcept
        : bytes_(bytes),
          limit_(limit_bits < std::uint64_t{bytes.size()} * 8U ? limit_bits
                                                               : std::uint64_t{bytes.size()} * 8U),
          position_(start_bit) {}

    /// Reads the next bits. Bits past the limit read as zero and set overrun().
    ///
    /// @param[in] count 0 to 32.
    /// @return the count-bit unsigned integer, first bit most significant.
    [[nodiscard]] std::uint32_t read_bits(unsigned count) noexcept {
        internal::assert_in_range(count, 0U, 32U);
        std::uint64_t value = 0U;
        for (unsigned i = 0U; i < count; ++i) {
            const std::uint64_t bit = position_ + i;
            std::uint64_t one = 0U;
            if (bit < limit_) {
                one =
                    (std::uint64_t{bytes_[static_cast<std::size_t>(bit / 8U)]} >> (7U - bit % 8U)) &
                    1U;
            }
            value = (value << 1U) | one;
        }
        position_ += count;
        return static_cast<std::uint32_t>(value);
    }

    /// @return whether a read went past the limit (a read of 0 bits at the limit does not).
    [[nodiscard]] bool overrun() const noexcept { return position_ > limit_; }

    /// @return the position of the next bit, at most the limit.
    [[nodiscard]] std::uint64_t position() const noexcept {
        return position_ < limit_ ? position_ : limit_;
    }

    /// @return the number of bits that exist.
    [[nodiscard]] std::uint64_t limit() const noexcept { return limit_; }

  private:
    ArrayView<const std::uint8_t> bytes_;
    std::uint64_t limit_;
    std::uint64_t position_;
};

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_BIT_READER_HPP
