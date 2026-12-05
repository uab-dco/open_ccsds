// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_BIT_IO_HPP
#define CCSDS122X1B1_CORE_BIT_IO_HPP

// Hardware-ready core (C++17). A writer and a reader of fields of 0 to 64 bits, most significant
// bit first (1.7.3: bit 0 is the first transmitted bit and the most significant), over bytes in
// caller memory. Headers are small and are measured in bytes, so these two classes keep an exact
// bit count (the 64-bit word packer of common/hw/ pads to a word).
//
// Both classes are sticky: a write past the end of the memory writes nothing and sets a flag; a
// read past the end returns zeros and sets a flag. The caller looks at the flag once, after the
// part that it writes or reads, as the bit reader of the repository does.

#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/contracts.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>

namespace ccsds122x1 {

/// Largest number of bits of one field.
inline constexpr unsigned kMaxFieldBits = 64U;

namespace internal {

/// Asserts a field width.
///
/// @param[in] bits the width; must be at most 64.
constexpr void assert_field_bits([[maybe_unused]] unsigned bits) noexcept {
    assert(bits <= kMaxFieldBits);
}

/// Asserts that a value fits a field.
///
/// @param[in] value the value.
/// @param[in] bits the width of the field, 0 to 63 (a 64-bit field takes every value).
constexpr void assert_value_fits([[maybe_unused]] std::uint64_t value,
                                 [[maybe_unused]] unsigned bits) noexcept {
    assert(bits >= kMaxFieldBits || (value >> bits) == 0U);
}

} // namespace internal

/// Writes fields into zero-initialized or not (the writer sets every byte it touches) memory.
class BitWriter {
  public:
    /// @param[out] memory where the bits go; its bytes need no initial value.
    explicit BitWriter(ArrayView<std::uint8_t> memory) noexcept : memory_(memory) {}

    /// Appends a field.
    ///
    /// @param[in] value the field, in the low `bits` bits; the higher bits must be zero.
    /// @param[in] bits the width, 0 to 64.
    void write(std::uint64_t value, unsigned bits) noexcept {
        internal::assert_field_bits(bits);
        internal::assert_value_fits(value, bits);
        if (position_ + bits > static_cast<std::uint64_t>(memory_.size()) * 8U) {
            overflowed_ = true;
            position_ += bits;
            return;
        }
        for (unsigned left = bits; left > 0U;) {
            const auto used = static_cast<unsigned>(position_ % 8U);
            const unsigned room = 8U - used;
            const unsigned take = left < room ? left : room;
            const auto chunk =
                static_cast<std::uint8_t>((value >> (left - take)) & ((1U << take) - 1U));
            const auto shifted = static_cast<std::uint8_t>(chunk << (room - take));
            const auto at = static_cast<std::size_t>(position_ / 8U);
            memory_[at] = used == 0U ? shifted : static_cast<std::uint8_t>(memory_[at] | shifted);
            position_ += take;
            left -= take;
        }
    }

    /// @return the number of bits written so far, also those that did not fit.
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return position_; }

    /// @return whether a field did not fit the memory.
    [[nodiscard]] bool overflowed() const noexcept { return overflowed_; }

  private:
    ArrayView<std::uint8_t> memory_;
    std::uint64_t position_ = 0;
    bool overflowed_ = false;
};

/// Reads fields from bytes.
class BitReader {
  public:
    /// @param[in] memory the bits to read.
    explicit BitReader(ArrayView<const std::uint8_t> memory) noexcept : memory_(memory) {}

    /// Takes the next field.
    ///
    /// @param[in] bits the width, 0 to 64.
    /// @return the field; zeros for the bits past the end.
    std::uint64_t read(unsigned bits) noexcept {
        internal::assert_field_bits(bits);
        std::uint64_t value = 0;
        for (unsigned left = bits; left > 0U;) {
            const auto used = static_cast<unsigned>(position_ % 8U);
            const unsigned room = 8U - used;
            const unsigned take = left < room ? left : room;
            const auto at = static_cast<std::size_t>(position_ / 8U);
            const unsigned byte = at < memory_.size() ? memory_[at] : 0U;
            if (at >= memory_.size()) {
                overrun_ = true;
            }
            value = (value << take) | ((byte >> (room - take)) & ((1U << take) - 1U));
            position_ += take;
            left -= take;
        }
        return value;
    }

    /// @return the number of bits taken so far (also past the end).
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return position_; }

    /// @return whether a field reached past the end.
    [[nodiscard]] bool overrun() const noexcept { return overrun_; }

  private:
    ArrayView<const std::uint8_t> memory_;
    std::uint64_t position_ = 0;
    bool overrun_ = false;
};

/// @param[in] value an unsigned field.
/// @param[in] bits the width, 1 to 63.
/// @return the value read as a two's complement integer of that width.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a value and its width
[[nodiscard]] constexpr std::int64_t sign_extend(std::uint64_t value, unsigned bits) noexcept {
    const std::uint64_t sign = std::uint64_t{1} << (bits - 1U);
    return static_cast<std::int64_t>(value ^ sign) - static_cast<std::int64_t>(sign);
}

/// @param[in] value a signed integer.
/// @param[in] bits the width, 1 to 63.
/// @return the low `bits` bits of its two's complement form.
[[nodiscard]] constexpr std::uint64_t to_field(std::int64_t value, unsigned bits) noexcept {
    return static_cast<std::uint64_t>(value) & ((std::uint64_t{1} << bits) - 1U);
}

/// @param[in] value a signed integer.
/// @param[in] bits the width, 1 to 63.
/// @return whether the value fits a two's complement field of that width.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a value and its width
[[nodiscard]] constexpr bool fits_signed_field(std::int64_t value, unsigned bits) noexcept {
    const auto limit = static_cast<std::int64_t>(std::uint64_t{1} << (bits - 1U));
    return value >= -limit && value < limit;
}

/// @param[in] value an integer that fits a field of 63 bits.
/// @return the smallest width, 1 or more, of a two's complement field that holds it.
[[nodiscard]] constexpr unsigned signed_width(std::int64_t value) noexcept {
    assert(fits_signed_field(value, 63U));
    unsigned bits = 1U;
    while (!fits_signed_field(value, bits)) {
        ++bits;
    }
    return bits;
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_BIT_IO_HPP
