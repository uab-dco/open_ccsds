// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_BIT_PACKER_HPP
#define CCSDS122X0B2_CORE_BIT_PACKER_HPP

// Hardware-ready core (C++17). A bit sink (bit_sink.hpp) that packs the bits into caller memory,
// first bit in the most significant bit of the first byte. Bits that do not fit are dropped and
// overflowed() says so; full() becomes true then, so that an encoder stops early.

#include <ccsds122x0b2/core/array_view.hpp>
#include <ccsds122x0b2/core/contracts.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds122 {

/// Packs bits into a byte array.
class BitPacker {
  public:
    /// @param[in] out the memory to fill; each byte is cleared when its first bit arrives.
    explicit BitPacker(ArrayView<std::uint8_t> out) noexcept : out_(out) {}

    /// @param[in] value an unsigned integer below 2^count.
    /// @param[in] count 0 to 32.
    void write_bits(std::uint32_t value, unsigned count) noexcept {
        internal::assert_in_range(count, 0U, 32U);
        for (unsigned i = 0U; i < count; ++i) {
            if (bits_ >= std::uint64_t{out_.size()} * 8U) {
                overflow_ = true;
                return;
            }
            const auto at = static_cast<std::size_t>(bits_ / 8U);
            if (bits_ % 8U == 0U) {
                out_[at] = 0U;
            }
            if (((value >> (count - 1U - i)) & 1U) != 0U) {
                out_[at] = static_cast<std::uint8_t>(out_[at] | (0x80U >> (bits_ % 8U)));
            }
            ++bits_;
        }
    }

    /// @return the number of bits stored.
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return bits_; }

    /// @return whether a bit was dropped: the sink takes no more.
    [[nodiscard]] bool full() const noexcept { return overflow_; }

    /// @return whether a bit was dropped.
    [[nodiscard]] bool overflowed() const noexcept { return overflow_; }

  private:
    ArrayView<std::uint8_t> out_;
    std::uint64_t bits_ = 0U;
    bool overflow_ = false;
};

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_BIT_PACKER_HPP
