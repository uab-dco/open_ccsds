// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The bignum of the reference models: integers of any size, exact. It is test code written for
// clarity, not speed: sign and magnitude, the magnitude in limbs of 32 bits, division one bit at a
// time. It shares nothing with core/wide_int.hpp (another representation, another algorithm for
// every operation), so that the harnesses can use it as an independent oracle.
#ifndef CCSDS122X1B1_FUZZ_BIGINT_HPP
#define CCSDS122X1B1_FUZZ_BIGINT_HPP

#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace testing122x1 {

/// An integer of any size.
class BigInt {
  public:
    BigInt() = default;

    /// @param[in] value a signed integer.
    /// @return the same value.
    [[nodiscard]] static BigInt from_int64(std::int64_t value) {
        BigInt out = from_uint64(value < 0 ? ~static_cast<std::uint64_t>(value) + 1U
                                           : static_cast<std::uint64_t>(value));
        out.negative_ = value < 0;
        return out;
    }

    /// @param[in] value an unsigned integer.
    /// @return the same value.
    [[nodiscard]] static BigInt from_uint64(std::uint64_t value) {
        BigInt out;
        out.limbs_.push_back(static_cast<std::uint32_t>(value & 0xFFFFFFFFU));
        out.limbs_.push_back(static_cast<std::uint32_t>(value >> 32U));
        out.trim();
        return out;
    }

    /// @param[in] exponent 0 or more.
    /// @return 2^exponent.
    [[nodiscard]] static BigInt pow2(unsigned exponent) {
        BigInt out;
        out.limbs_.assign(exponent / 32U + 1U, 0U);
        out.limbs_.back() = std::uint32_t{1} << (exponent % 32U);
        return out;
    }

    /// @param[in] bytes a two's complement integer, least significant byte first.
    /// @return its value.
    [[nodiscard]] static BigInt from_signed_bytes(std::span<const std::uint8_t> bytes) {
        BigInt out;
        for (std::size_t i = bytes.size(); i > 0; --i) {
            out = out * from_int64(256) + from_int64(bytes[i - 1]);
        }
        if (!bytes.empty() && bytes.back() >= 128U) {
            out = out - pow2(static_cast<unsigned>(bytes.size() * 8));
        }
        return out;
    }

    [[nodiscard]] bool is_zero() const { return limbs_.empty(); }
    [[nodiscard]] bool is_negative() const { return negative_; }

    /// @return -1, 0 or 1 for a < b, a = b, a > b.
    [[nodiscard]] static int compare(const BigInt &a, const BigInt &b) {
        if (a.negative_ != b.negative_) {
            return a.negative_ ? -1 : 1;
        }
        const int magnitude = compare_magnitude(a.limbs_, b.limbs_);
        return a.negative_ ? -magnitude : magnitude;
    }

    friend bool operator==(const BigInt &a, const BigInt &b) { return compare(a, b) == 0; }
    friend bool operator<(const BigInt &a, const BigInt &b) { return compare(a, b) < 0; }
    friend bool operator<=(const BigInt &a, const BigInt &b) { return compare(a, b) <= 0; }

    [[nodiscard]] BigInt operator-() const {
        BigInt out = *this;
        out.negative_ = !negative_ && !out.limbs_.empty();
        return out;
    }

    friend BigInt operator+(const BigInt &a, const BigInt &b) {
        BigInt out;
        if (a.negative_ == b.negative_) {
            out.limbs_ = add_magnitude(a.limbs_, b.limbs_);
            out.negative_ = a.negative_;
        } else if (compare_magnitude(a.limbs_, b.limbs_) >= 0) {
            out.limbs_ = subtract_magnitude(a.limbs_, b.limbs_);
            out.negative_ = a.negative_;
        } else {
            out.limbs_ = subtract_magnitude(b.limbs_, a.limbs_);
            out.negative_ = b.negative_;
        }
        out.trim();
        return out;
    }

    friend BigInt operator-(const BigInt &a, const BigInt &b) { return a + (-b); }

    friend BigInt operator*(const BigInt &a, const BigInt &b) {
        BigInt out;
        out.limbs_.assign(a.limbs_.size() + b.limbs_.size(), 0U);
        for (std::size_t i = 0; i < a.limbs_.size(); ++i) {
            std::uint64_t carry = 0;
            for (std::size_t j = 0; j < b.limbs_.size(); ++j) {
                const std::uint64_t cell = out.limbs_[i + j] +
                                           static_cast<std::uint64_t>(a.limbs_[i]) * b.limbs_[j] +
                                           carry;
                out.limbs_[i + j] = static_cast<std::uint32_t>(cell & 0xFFFFFFFFU);
                carry = cell >> 32U;
            }
            out.limbs_[i + b.limbs_.size()] += static_cast<std::uint32_t>(carry);
        }
        out.negative_ = a.negative_ != b.negative_;
        out.trim();
        return out;
    }

    /// @param[in] count 0 or more.
    /// @return this * 2^count.
    [[nodiscard]] BigInt shifted_left(unsigned count) const { return *this * pow2(count); }

    /// Division that rounds toward zero: limb by limb for a divisor of one limb, else bit by bit.
    ///
    /// @param[in] numerator any value.
    /// @param[in] divisor not zero.
    /// @param[out] quotient numerator / divisor, truncated toward zero.
    /// @param[out] remainder numerator - quotient * divisor, with the sign of the numerator.
    static void divide_truncated(const BigInt &numerator, const BigInt &divisor, BigInt &quotient,
                                 BigInt &remainder) {
        require(!divisor.is_zero());
        if (divisor.limbs_.size() == 1) { // short division, limb by limb
            BigInt result;
            result.limbs_.assign(numerator.limbs_.size(), 0U);
            std::uint64_t carry = 0;
            for (std::size_t i = numerator.limbs_.size(); i > 0; --i) {
                const std::uint64_t cell = (carry << 32U) | numerator.limbs_[i - 1U];
                result.limbs_[i - 1U] = static_cast<std::uint32_t>(cell / divisor.limbs_[0]);
                carry = cell % divisor.limbs_[0];
            }
            result.trim();
            result.negative_ = !result.limbs_.empty() && numerator.negative_ != divisor.negative_;
            BigInt rest = from_uint64(carry);
            rest.negative_ = !rest.limbs_.empty() && numerator.negative_;
            quotient = result;
            remainder = rest;
            return;
        }
        BigInt rest;
        BigInt result;
        BigInt magnitude_divisor = divisor;
        magnitude_divisor.negative_ = false;
        const std::size_t bits = numerator.limbs_.size() * 32U;
        result.limbs_.assign(numerator.limbs_.size(), 0U);
        for (std::size_t bit = bits; bit > 0; --bit) {
            const std::size_t at = bit - 1U;
            rest = rest + rest;
            if (((numerator.limbs_[at / 32U] >> (at % 32U)) & 1U) != 0U) {
                rest = rest + from_int64(1);
            }
            if (compare_magnitude(rest.limbs_, magnitude_divisor.limbs_) >= 0) {
                rest = rest - magnitude_divisor;
                result.limbs_[at / 32U] |= std::uint32_t{1} << (at % 32U);
            }
        }
        result.trim();
        result.negative_ = !result.limbs_.empty() && numerator.negative_ != divisor.negative_;
        rest.negative_ = !rest.limbs_.empty() && numerator.negative_;
        quotient = result;
        remainder = rest;
    }

    /// @param[in] numerator any value.
    /// @param[in] divisor not zero.
    /// @return the largest integer not above numerator / divisor.
    [[nodiscard]] static BigInt floor_div(const BigInt &numerator, const BigInt &divisor) {
        BigInt quotient;
        BigInt remainder;
        divide_truncated(numerator, divisor, quotient, remainder);
        if (!remainder.is_zero() && remainder.negative_ != divisor.negative_) {
            quotient = quotient - from_int64(1);
        }
        return quotient;
    }

    /// @param[in] numerator any value.
    /// @param[in] divisor not zero.
    /// @return the smallest integer not below numerator / divisor.
    [[nodiscard]] static BigInt ceil_div(const BigInt &numerator, const BigInt &divisor) {
        return -floor_div(-numerator, divisor);
    }

    /// @param[in] bits 1 or more.
    /// @return whether the value is in -2^(bits-1) to 2^(bits-1) - 1.
    [[nodiscard]] bool fits_signed(unsigned bits) const {
        return -pow2(bits - 1U) <= *this && *this < pow2(bits - 1U);
    }

    /// @param[in] bits 1 or more.
    /// @return the value reduced modulo 2^bits into -2^(bits-1) to 2^(bits-1) - 1.
    [[nodiscard]] BigInt wrapped_signed(unsigned bits) const {
        const BigInt modulus = pow2(bits);
        BigInt reduced = *this - floor_div(*this, modulus) * modulus;
        if (!(reduced < pow2(bits - 1U))) {
            reduced = reduced - modulus;
        }
        return reduced;
    }

    /// @return the low 64 bits of the two's complement form, as a pattern.
    [[nodiscard]] std::uint64_t low_word() const {
        const BigInt pattern = *this - floor_div(*this, pow2(64)) * pow2(64);
        std::uint64_t word = 0;
        for (std::size_t i = pattern.limbs_.size(); i > 0; --i) {
            word = (word << 32U) | pattern.limbs_[i - 1U];
        }
        return word;
    }

    /// @return the value shifted right by 64 bits (floor), reduced to its low 64 bits as a pattern.
    [[nodiscard]] std::uint64_t second_word() const {
        return floor_div(*this, pow2(64)).low_word();
    }

    /// @return the decimal text.
    [[nodiscard]] std::string to_string() const {
        if (limbs_.empty()) {
            return "0";
        }
        std::vector<std::uint32_t> rest = limbs_;
        std::string digits;
        while (!rest.empty()) {
            std::uint64_t carry = 0;
            for (std::size_t i = rest.size(); i > 0; --i) {
                const std::uint64_t cell = (carry << 32U) | rest[i - 1U];
                rest[i - 1U] = static_cast<std::uint32_t>(cell / 1000000000U);
                carry = cell % 1000000000U;
            }
            while (!rest.empty() && rest.back() == 0U) {
                rest.pop_back();
            }
            for (int d = 0; d < 9; ++d) {
                digits.push_back(static_cast<char>('0' + (carry % 10U)));
                carry /= 10U;
            }
        }
        while (digits.size() > 1 && digits.back() == '0') {
            digits.pop_back();
        }
        if (negative_) {
            digits.push_back('-');
        }
        std::ranges::reverse(digits);
        return digits;
    }

    /// @param[out] value the value, when it fits.
    /// @return whether the value fits a signed 64-bit integer.
    [[nodiscard]] bool to_int64(std::int64_t &value) const {
        if (!fits_signed(64)) {
            return false;
        }
        value = static_cast<std::int64_t>(low_word());
        return true;
    }

  private:
    bool negative_ = false;
    std::vector<std::uint32_t> limbs_; ///< little endian, no leading zero limb; empty for zero

    void trim() {
        while (!limbs_.empty() && limbs_.back() == 0U) {
            limbs_.pop_back();
        }
        if (limbs_.empty()) {
            negative_ = false;
        }
    }

    static int compare_magnitude(const std::vector<std::uint32_t> &a,
                                 const std::vector<std::uint32_t> &b) {
        if (a.size() != b.size()) {
            return a.size() < b.size() ? -1 : 1;
        }
        for (std::size_t i = a.size(); i > 0; --i) {
            if (a[i - 1U] != b[i - 1U]) {
                return a[i - 1U] < b[i - 1U] ? -1 : 1;
            }
        }
        return 0;
    }

    static std::vector<std::uint32_t> add_magnitude(const std::vector<std::uint32_t> &a,
                                                    const std::vector<std::uint32_t> &b) {
        std::vector<std::uint32_t> out(std::max(a.size(), b.size()) + 1U, 0U);
        std::uint64_t carry = 0;
        for (std::size_t i = 0; i < out.size(); ++i) {
            const std::uint64_t cell =
                carry + (i < a.size() ? a[i] : 0U) + (i < b.size() ? b[i] : 0U);
            out[i] = static_cast<std::uint32_t>(cell & 0xFFFFFFFFU);
            carry = cell >> 32U;
        }
        return out;
    }

    /// @return a - b for |a| >= |b|.
    static std::vector<std::uint32_t> subtract_magnitude(const std::vector<std::uint32_t> &a,
                                                         const std::vector<std::uint32_t> &b) {
        std::vector<std::uint32_t> out = a;
        std::int64_t borrow = 0;
        for (std::size_t i = 0; i < out.size(); ++i) {
            std::int64_t cell = static_cast<std::int64_t>(out[i]) - borrow -
                                (i < b.size() ? static_cast<std::int64_t>(b[i]) : 0);
            borrow = cell < 0 ? 1 : 0;
            cell += borrow * 4294967296LL;
            out[i] = static_cast<std::uint32_t>(cell);
        }
        return out;
    }
};

} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_BIGINT_HPP
