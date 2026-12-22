// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_wide and fuzz_rounding define for an input: text, so that expected outputs
// worked out by hand can be read and reviewed. Each output exists twice: computed with the core
// (`wide_output`, `rounding_output`) and computed with the bignum of bigint.hpp and plain
// definitions (`wide_reference_output`, `rounding_reference_output`). The harnesses require the
// two to be equal; main/check_expected.cpp compares the first with the files under sample/out/.
// Test code, not library code.
//
//   fuzz_wide      one line: the operation, the operands where they are not the two operands of
//                  the input, and the result in decimal.
//   fuzz_rounding  one line: the operation, the operands and the result in decimal; for the
//                  exhaustive mode, one line saying so.
#ifndef CCSDS122X1B1_FUZZ_OUTPUT_WIDE_HPP
#define CCSDS122X1B1_FUZZ_OUTPUT_WIDE_HPP

#include <ccsds122x1b1/core/rounding.hpp>
#include <ccsds122x1b1/core/wide_int.hpp>

#include "bigint.hpp"
#include "format_wide.hpp"
#include "test_support.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace testing122x1 {

/// @param[in] value a Wide.
/// @return the 16 bytes of its two's complement form, least significant first.
[[nodiscard]] inline std::array<std::uint8_t, 16> wide_bytes(const ccsds122x1::Wide &value) {
    std::array<std::uint8_t, 16> bytes{};
    for (std::size_t i = 0; i < 8; ++i) {
        bytes[i] = static_cast<std::uint8_t>(value.low >> (8U * i));
        bytes[8 + i] = static_cast<std::uint8_t>(value.high >> (8U * i));
    }
    return bytes;
}

/// @param[in] value a Wide read as signed.
/// @return its value.
[[nodiscard]] inline BigInt signed_value(const ccsds122x1::Wide &value) {
    return BigInt::from_signed_bytes(wide_bytes(value));
}

/// @param[in] value a Wide read as unsigned.
/// @return its value.
[[nodiscard]] inline BigInt unsigned_value(const ccsds122x1::Wide &value) {
    return BigInt::from_uint64(value.high) * BigInt::pow2(64) + BigInt::from_uint64(value.low);
}

/// @param[in] value a value in the range of a signed 128-bit integer.
/// @return the Wide with that value.
[[nodiscard]] inline ccsds122x1::Wide to_wide(const BigInt &value) {
    require(value.fits_signed(128));
    return ccsds122x1::Wide{value.second_word(), value.low_word()};
}

/// @param[in] value any value.
/// @return the value reduced modulo 2^128 into the range of a signed 128-bit integer.
[[nodiscard]] inline BigInt wrapped(const BigInt &value) { return value.wrapped_signed(128); }

/// @param[in] value an operand value; the 64 low bits are taken as a signed integer.
/// @return that integer.
[[nodiscard]] inline std::int64_t low_int64(const BigInt &value) {
    return static_cast<std::int64_t>(value.low_word());
}

/// @param[in] name the operation.
/// @param[in] result the result in decimal.
/// @return the output line.
[[nodiscard]] inline std::string result_line(const std::string &name, const std::string &result) {
    return name + " " + result + "\n";
}

/// @param[in] value any value.
/// @return 1 or 0.
[[nodiscard]] inline std::string flag(bool value) { return value ? "1" : "0"; }

/// @param[in] in an input of fuzz_wide.
/// @return the divisor to use: b, or 1 when b is zero.
[[nodiscard]] inline BigInt wide_divisor(const inputfmt::wide::Input &in) {
    return in.b.is_zero() ? BigInt::from_int64(1) : in.b;
}

/// @param[in] data an input of fuzz_wide.
/// @return the output of the harness, computed by the core.
[[nodiscard]] inline std::string wide_output(std::span<const std::uint8_t> data) {
    using namespace ccsds122x1;
    using inputfmt::wide::WideOp;
    const inputfmt::wide::Input in = inputfmt::wide::parse(data);
    const Wide a = to_wide(in.a);
    const Wide b = to_wide(in.b);
    switch (static_cast<WideOp>(in.op % static_cast<unsigned>(WideOp::Count))) {
    case WideOp::Add:
        return result_line("add", signed_value(wide_add(a, b)).to_string());
    case WideOp::Subtract:
        return result_line("subtract", signed_value(wide_sub(a, b)).to_string());
    case WideOp::Negate:
        return result_line("negate", signed_value(wide_negate(a)).to_string());
    case WideOp::Multiply:
        return result_line("multiply", signed_value(wide_mul(a, b)).to_string());
    case WideOp::MultiplyInt64:
        return result_line(
            "multiply_int64 " + std::to_string(low_int64(in.a)) + " " +
                std::to_string(low_int64(in.b)),
            signed_value(wide_mul_int64(low_int64(in.a), low_int64(in.b))).to_string());
    case WideOp::Compare:
        return result_line("compare", "less=" + flag(wide_less(a, b)) +
                                          " equal=" + flag(wide_equal(a, b)) +
                                          " greater=" + flag(wide_less(b, a)));
    case WideOp::ShiftLeft:
        return result_line("shift_left " + std::to_string(in.count),
                           signed_value(wide_shift_left(a, in.count)).to_string());
    case WideOp::FloorShiftRight:
        return result_line("floor_shift_right " + std::to_string(in.count),
                           signed_value(wide_floor_shift_right(a, in.count)).to_string());
    case WideOp::FloorDivide:
        return result_line("floor_divide " + wide_divisor(in).to_string(),
                           signed_value(wide_floor_div(a, to_wide(wide_divisor(in)))).to_string());
    case WideOp::Magnitude:
        return result_line("magnitude", unsigned_value(wide_magnitude(a)).to_string());
    case WideOp::ToInt64:
    case WideOp::Count:
        break;
    }
    return result_line("to_int64", wide_fits_int64(a) ? std::to_string(wide_to_int64(a)) : "none");
}

/// @param[in] data an input of fuzz_wide.
/// @return the same output, computed with the bignum and the definitions.
[[nodiscard]] inline std::string wide_reference_output(std::span<const std::uint8_t> data) {
    using inputfmt::wide::WideOp;
    const inputfmt::wide::Input in = inputfmt::wide::parse(data);
    const BigInt &a = in.a;
    const BigInt &b = in.b;
    switch (static_cast<WideOp>(in.op % static_cast<unsigned>(WideOp::Count))) {
    case WideOp::Add:
        return result_line("add", wrapped(a + b).to_string());
    case WideOp::Subtract:
        return result_line("subtract", wrapped(a - b).to_string());
    case WideOp::Negate:
        return result_line("negate", wrapped(-a).to_string());
    case WideOp::Multiply:
        return result_line("multiply", wrapped(a * b).to_string());
    case WideOp::MultiplyInt64:
        return result_line(
            "multiply_int64 " + std::to_string(low_int64(a)) + " " + std::to_string(low_int64(b)),
            (BigInt::from_int64(low_int64(a)) * BigInt::from_int64(low_int64(b))).to_string());
    case WideOp::Compare:
        return result_line("compare", "less=" + flag(a < b) + " equal=" + flag(a == b) +
                                          " greater=" + flag(b < a));
    case WideOp::ShiftLeft:
        return result_line("shift_left " + std::to_string(in.count),
                           wrapped(a.shifted_left(in.count)).to_string());
    case WideOp::FloorShiftRight:
        return result_line("floor_shift_right " + std::to_string(in.count),
                           BigInt::floor_div(a, BigInt::pow2(in.count)).to_string());
    case WideOp::FloorDivide:
        return result_line("floor_divide " + wide_divisor(in).to_string(),
                           wrapped(BigInt::floor_div(a, wide_divisor(in))).to_string());
    case WideOp::Magnitude:
        return result_line("magnitude", (a.is_negative() ? -a : a).to_string());
    case WideOp::ToInt64:
    case WideOp::Count:
        break;
    }
    std::int64_t small = 0;
    return result_line("to_int64", a.to_int64(small) ? std::to_string(small) : "none");
}

} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_OUTPUT_WIDE_HPP
