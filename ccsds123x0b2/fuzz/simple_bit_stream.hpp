// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Deliberately simple implementations of the three bit streams of core/entropy_interface.hpp,
// one bit at a time. They define that interface in code, serve the harnesses of the entropy
// coders and of the header, and can serve as a reference for a real bit packer. Test code, not
// library code: the STL is used freely.
#ifndef CCSDS123X0B2_FUZZ_SIMPLE_BIT_STREAM_HPP
#define CCSDS123X0B2_FUZZ_SIMPLE_BIT_STREAM_HPP

#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace testing123 {

/// Bit sink that keeps every bit.
class SimpleBitSink {
  public:
    /// @param[in] value an unsigned integer below 2^count.
    /// @param[in] count 0 to 32.
    void write_bits(std::uint32_t value, unsigned count) {
        require(count <= 32U);
        require((std::uint64_t{value} >> count) == 0U);
        for (unsigned i = 0; i < count; ++i) {
            bits_.push_back(((value >> (count - 1U - i)) & 1U) != 0U);
        }
    }

    /// @return the number of bits written.
    [[nodiscard]] std::uint64_t bit_count() const { return bits_.size(); }

    /// @return the bits as bytes, the first bit most significant, the last byte padded with
    ///         zeros.
    [[nodiscard]] std::vector<std::uint8_t> bytes() const {
        std::vector<std::uint8_t> out((bits_.size() + 7U) / 8U, 0U);
        for (std::size_t i = 0; i < bits_.size(); ++i) {
            if (bits_[i]) {
                out[i / 8U] = static_cast<std::uint8_t>(out[i / 8U] | (0x80U >> (i % 8U)));
            }
        }
        return out;
    }

  private:
    std::vector<bool> bits_;
};

/// @param[in] bytes a stream.
/// @param[in] position a bit number, possibly outside the stream.
/// @return bit `position` of the stream, 0 outside it.
[[nodiscard]] inline std::uint32_t stream_bit(std::span<const std::uint8_t> bytes,
                                              std::int64_t position) {
    if (position < 0 || position >= static_cast<std::int64_t>(bytes.size()) * 8) {
        return 0U;
    }
    const auto at = static_cast<std::uint64_t>(position);
    return (static_cast<std::uint32_t>(bytes[at / 8U]) >> (7U - at % 8U)) & 1U;
}

/// Forward bit source over bytes owned by the caller.
class SimpleBitSource {
  public:
    /// @param[in] bytes the stream; it must outlive the source.
    explicit SimpleBitSource(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    /// @param[in] count 0 to 32.
    /// @return the next count bits, the first one most significant, zeros past the end.
    [[nodiscard]] std::uint32_t peek_bits(unsigned count) const {
        require(count <= 32U);
        std::uint64_t value = 0;
        for (unsigned i = 0; i < count; ++i) {
            value = (value << 1U) | stream_bit(bytes_, position_ + i);
        }
        return static_cast<std::uint32_t>(value);
    }

    /// @param[in] count 0 to 32.
    void skip_bits(unsigned count) {
        require(count <= 32U);
        position_ += count;
    }

    /// @return whether more bits were consumed than the stream holds.
    [[nodiscard]] bool overrun() const {
        return position_ > static_cast<std::int64_t>(bytes_.size()) * 8;
    }

    /// @return the number of bits consumed.
    [[nodiscard]] std::int64_t position() const { return position_; }

  private:
    std::span<const std::uint8_t> bytes_;
    std::int64_t position_ = 0;
};

/// Backward bit source over bytes owned by the caller, starting after the last byte.
class SimpleBackwardBitSource {
  public:
    /// @param[in] bytes the stream; it must outlive the source.
    explicit SimpleBackwardBitSource(std::span<const std::uint8_t> bytes)
        : bytes_(bytes), position_(static_cast<std::int64_t>(bytes.size()) * 8) {}

    /// @param[in] count 0 to 32.
    /// @return the count bits before the position, the one next to it least significant, zeros
    ///         before the start.
    [[nodiscard]] std::uint32_t peek_bits_backward(unsigned count) const {
        require(count <= 32U);
        std::uint64_t value = 0;
        for (unsigned i = 0; i < count; ++i) {
            value |= std::uint64_t{stream_bit(bytes_, position_ - 1 - i)} << i;
        }
        return static_cast<std::uint32_t>(value);
    }

    /// @param[in] count 0 to 32.
    void skip_bits_backward(unsigned count) {
        require(count <= 32U);
        position_ -= count;
    }

    /// @return whether the position moved back past the start of the stream.
    [[nodiscard]] bool overrun() const { return position_ < 0; }

    /// @return the number of bits before the position.
    [[nodiscard]] std::int64_t position() const { return position_; }

  private:
    std::span<const std::uint8_t> bytes_;
    std::int64_t position_;
};

} // namespace testing123

#endif // CCSDS123X0B2_FUZZ_SIMPLE_BIT_STREAM_HPP
