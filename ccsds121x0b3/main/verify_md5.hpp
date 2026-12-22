// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// MD5 (RFC 1321), for the checksums of the Test5 set of the verification run
// (main/verify_samples.cpp). Written from the algorithm; the test verify_samples_selftest checks
// it against the CMake implementation of MD5 on files. Tool code: the STL is used freely.
#ifndef CCSDS121X0B3_MAIN_VERIFY_MD5_HPP
#define CCSDS121X0B3_MAIN_VERIFY_MD5_HPP

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace verify121 {

namespace internal {

/// @return the 64 constants of MD5: floor(2^32 * abs(sin(i + 1))).
[[nodiscard]] inline std::array<std::uint32_t, 64> md5_constants() {
    std::array<std::uint32_t, 64> k{};
    for (std::size_t i = 0; i < k.size(); ++i) {
        k[i] = static_cast<std::uint32_t>(
            std::floor(4294967296.0 * std::fabs(std::sin(static_cast<double>(i + 1U)))));
    }
    return k;
}

/// The state of an MD5 computation.
class Md5 {
  public:
    /// @param[in] bytes more data.
    void update(std::span<const std::uint8_t> bytes) {
        for (const std::uint8_t byte : bytes) {
            block_[used_] = byte;
            ++used_;
            if (used_ == block_.size()) {
                process();
                used_ = 0;
            }
        }
        length_ += bytes.size();
    }

    /// @return the digest as 32 lowercase hexadecimal digits. The object is not usable after it.
    [[nodiscard]] std::string finish() {
        const std::uint64_t bits = length_ * 8U;
        const std::array<std::uint8_t, 1> one{0x80U};
        update(one);
        const std::array<std::uint8_t, 1> zero{0U};
        while (used_ != 56U) {
            update(zero);
        }
        std::array<std::uint8_t, 8> size{};
        for (std::size_t i = 0; i < size.size(); ++i) {
            size[i] = static_cast<std::uint8_t>(bits >> (8U * i));
        }
        update(size);
        static constexpr std::string_view kDigits = "0123456789abcdef";
        std::string text;
        for (const std::uint32_t word : state_) {
            for (unsigned i = 0; i < 4U; ++i) {
                const auto byte = static_cast<std::uint8_t>(word >> (8U * i));
                text += kDigits[byte >> 4U];
                text += kDigits[byte & 0xFU];
            }
        }
        return text;
    }

  private:
    void process() {
        static constexpr std::array<unsigned, 64> kShift{
            7,  12, 17, 22, 7,  12, 17, 22, 7,  12, 17, 22, 7,  12, 17, 22, 5,  9,  14, 20, 5,  9,
            14, 20, 5,  9,  14, 20, 5,  9,  14, 20, 4,  11, 16, 23, 4,  11, 16, 23, 4,  11, 16, 23,
            4,  11, 16, 23, 6,  10, 15, 21, 6,  10, 15, 21, 6,  10, 15, 21, 6,  10, 15, 21};
        static const std::array<std::uint32_t, 64> kConstant = md5_constants();
        std::array<std::uint32_t, 16> m{};
        for (std::size_t i = 0; i < m.size(); ++i) {
            m[i] = std::uint32_t{block_[4U * i]} | (std::uint32_t{block_[4U * i + 1U]} << 8U) |
                   (std::uint32_t{block_[4U * i + 2U]} << 16U) |
                   (std::uint32_t{block_[4U * i + 3U]} << 24U);
        }
        std::uint32_t a = state_[0];
        std::uint32_t b = state_[1];
        std::uint32_t c = state_[2];
        std::uint32_t d = state_[3];
        for (unsigned i = 0; i < 64U; ++i) {
            std::uint32_t f = 0;
            unsigned g = 0;
            if (i < 16U) {
                f = (b & c) | (~b & d);
                g = i;
            } else if (i < 32U) {
                f = (d & b) | (~d & c);
                g = (5U * i + 1U) % 16U;
            } else if (i < 48U) {
                f = b ^ c ^ d;
                g = (3U * i + 5U) % 16U;
            } else {
                f = c ^ (b | ~d);
                g = (7U * i) % 16U;
            }
            const std::uint32_t next = d;
            d = c;
            c = b;
            b += std::rotl(a + f + kConstant[i] + m[g], static_cast<int>(kShift[i]));
            a = next;
        }
        state_[0] += a;
        state_[1] += b;
        state_[2] += c;
        state_[3] += d;
    }

    std::array<std::uint32_t, 4> state_{0x67452301U, 0xefcdab89U, 0x98badcfeU, 0x10325476U};
    std::array<std::uint8_t, 64> block_{};
    std::size_t used_ = 0;
    std::uint64_t length_ = 0;
};

} // namespace internal

/// @param[in] bytes any data.
/// @return its MD5 digest as 32 lowercase hexadecimal digits.
[[nodiscard]] inline std::string md5_hex(std::span<const std::uint8_t> bytes) {
    internal::Md5 state;
    state.update(bytes);
    return state.finish();
}

} // namespace verify121

#endif // CCSDS121X0B3_MAIN_VERIFY_MD5_HPP
