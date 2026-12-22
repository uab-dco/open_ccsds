// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// A deliberately simple bit sink, one bit at a time, that defines the interface of
// core/bit_sink.hpp in code and serves the harnesses. Test code, not library code: the STL is used
// freely. Same idea as ccsds124x0b1/fuzz/simple_bit_stream.hpp.
#ifndef CCSDS122X0B2_FUZZ_SIMPLE_BIT_SINK_HPP
#define CCSDS122X0B2_FUZZ_SIMPLE_BIT_SINK_HPP

#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace testing122 {

/// A sink that keeps every bit, with an optional limit after which it drops bits.
class SimpleBitSink {
  public:
    /// @param[in] limit the number of bits after which bits are dropped; 0 means no limit.
    explicit SimpleBitSink(std::uint64_t limit = 0) : limit_(limit) {}

    /// @param[in] value an unsigned integer below 2^count.
    /// @param[in] count 0 to 32.
    void write_bits(std::uint32_t value, unsigned count) {
        require(count <= 32U);
        require((std::uint64_t{value} >> count) == 0U);
        for (unsigned left = count; left != 0U; --left) {
            if (limit_ != 0 && bits_.size() >= limit_) {
                return;
            }
            bits_.push_back(((value >> ((left - 1U) % 32U)) & 1U) != 0U);
        }
    }

    /// @return the number of bits accepted.
    [[nodiscard]] std::uint64_t bit_count() const { return bits_.size(); }

    /// @return whether the sink takes no more bits.
    [[nodiscard]] bool full() const { return limit_ != 0 && bits_.size() >= limit_; }

    /// @return the bits as the characters '0' and '1'.
    [[nodiscard]] std::string text() const {
        std::string out(bits_.size(), '0');
        for (std::size_t i = 0; i < bits_.size(); ++i) {
            out[i] = bits_[i] ? '1' : '0';
        }
        return out;
    }

    /// @return the bits as bytes, the first bit most significant, the last byte padded with zeros.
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
    std::uint64_t limit_;
    std::vector<bool> bits_;
};

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_SIMPLE_BIT_SINK_HPP
