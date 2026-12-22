// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Deliberately simple implementations of the two bit streams of core/stream_interface.hpp, one
// bit at a time. They define that interface in code and serve the harnesses. Test code, not
// library code: the STL is used freely.
//
// Local copy of the forward classes of ccsds123x0b2/fuzz/simple_bit_stream.hpp.
// Changes besides the namespace: the source counts the bits it
// consumed (bit_count) and can be told that the stream ends inside a byte, and the sink gives its
// bits as text.
#ifndef CCSDS124X0B1_FUZZ_SIMPLE_BIT_STREAM_HPP
#define CCSDS124X0B1_FUZZ_SIMPLE_BIT_STREAM_HPP

#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing124 {

/// Bit sink that keeps every bit.
class SimpleBitSink {
  public:
    /// @param[in] value an unsigned integer below 2^count.
    /// @param[in] count 0 to 32.
    void write_bits(std::uint32_t value, unsigned count) {
        require(count <= 32U);
        require((std::uint64_t{value} >> count) == 0U);
        for (unsigned left = count; left != 0U; --left) {
            // The remainder changes nothing here; it bounds the shift for the static analyzer.
            bits_.push_back(((value >> ((left - 1U) % 32U)) & 1U) != 0U);
        }
    }

    /// @return the number of bits written.
    [[nodiscard]] std::uint64_t bit_count() const { return bits_.size(); }

    /// @return the bits, in the order written.
    [[nodiscard]] const std::vector<bool> &bits() const { return bits_; }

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

    /// @return the bits as the characters '0' and '1', in the order written.
    [[nodiscard]] std::string text() const {
        std::string out(bits_.size(), '0');
        std::ranges::transform(bits_, out.begin(), [](bool bit) { return bit ? '1' : '0'; });
        return out;
    }

  private:
    std::vector<bool> bits_;
};

/// @param[in] bytes a stream.
/// @param[in] position a bit number, possibly outside the stream.
/// @return bit `position` of the stream, 0 outside it.
[[nodiscard]] inline std::uint32_t stream_bit(std::span<const std::uint8_t> bytes,
                                              std::uint64_t position) {
    if (position >= std::uint64_t{bytes.size()} * 8U) {
        return 0U;
    }
    return (static_cast<std::uint32_t>(bytes[position / 8U]) >> (7U - position % 8U)) & 1U;
}

/// Bit source over bytes owned by the caller.
class SimpleBitSource {
  public:
    /// @param[in] bytes the stream; it must outlive the source.
    explicit SimpleBitSource(std::span<const std::uint8_t> bytes)
        : bytes_(bytes), length_(std::uint64_t{bytes.size()} * 8U) {}

    /// A stream that may end inside a byte.
    ///
    /// @param[in] bytes the bytes that hold the stream; they must outlive the source.
    /// @param[in] length the number of bits of the stream, at most 8 * bytes.size().
    SimpleBitSource(std::span<const std::uint8_t> bytes, std::uint64_t length)
        : bytes_(bytes), length_(length) {
        require(length <= std::uint64_t{bytes.size()} * 8U);
    }

    /// @param[in] count 0 to 32.
    /// @return the next count bits, the first one most significant, zeros past the end.
    [[nodiscard]] std::uint32_t peek_bits(unsigned count) const {
        require(count <= 32U);
        std::uint64_t value = 0;
        for (unsigned i = 0; i < count; ++i) {
            const std::uint64_t at = position_ + i;
            value = (value << 1U) | (at < length_ ? stream_bit(bytes_, at) : 0U);
        }
        return static_cast<std::uint32_t>(value);
    }

    /// @param[in] count 0 to 32.
    void skip_bits(unsigned count) {
        require(count <= 32U);
        position_ += count;
    }

    /// @return whether more bits were consumed than the stream holds.
    [[nodiscard]] bool overrun() const { return position_ > length_; }

    /// @return the number of bits consumed.
    [[nodiscard]] std::uint64_t bit_count() const { return position_; }

    /// @return the number of bits of the stream.
    [[nodiscard]] std::uint64_t length() const { return length_; }

  private:
    std::span<const std::uint8_t> bytes_;
    std::uint64_t length_;
    std::uint64_t position_ = 0;
};

} // namespace testing124

#endif // CCSDS124X0B1_FUZZ_SIMPLE_BIT_STREAM_HPP
