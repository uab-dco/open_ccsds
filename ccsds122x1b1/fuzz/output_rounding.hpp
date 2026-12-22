// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output of fuzz_rounding for an input, computed with the core (`rounding_output`) and with
// definitions written from the text of 1.7.1.3 over the bignum (`rounding_reference_output`).
// See output_wide.hpp. Test code, not library code.
//
// The definitions of the reference are the ones of the text, not the algorithms of the core:
//   floor(a / b)         the largest integer not above the quotient (BigInt::floor_div)
//   floor(a / b + 1/2)   floor((2 a + b) / (2 b)), which holds for either sign of b
//   [a / 2^s]            equation 7 as written: ceil(x - 1/2) for x > 0, floor(x + 1/2) otherwise
//   floor(sqrt(x) + 1/2) the largest r with r = 0 or (2 r - 1)^2 <= 4 x, by bisection
#ifndef CCSDS122X1B1_FUZZ_OUTPUT_ROUNDING_HPP
#define CCSDS122X1B1_FUZZ_OUTPUT_ROUNDING_HPP

#include <ccsds122x1b1/core/rounding.hpp>

#include "bigint.hpp"
#include "format_wide.hpp"
#include "output_wide.hpp"

#include <cstdint>
#include <limits>
#include <span>
#include <string>

namespace testing122x1 {

/// @param[in] a any value.
/// @param[in] b not zero.
/// @return floor(a / b + 1/2), by the definition.
[[nodiscard]] inline BigInt reference_half_up_div(const BigInt &a, const BigInt &b) {
    return BigInt::floor_div(a.shifted_left(1) + b, b.shifted_left(1));
}

/// @param[in] a any value.
/// @param[in] count 0 or more.
/// @return [a / 2^count], by equation 7.
[[nodiscard]] inline BigInt reference_tie_zero_shift(const BigInt &a, unsigned count) {
    const BigInt twice = a.shifted_left(1);
    const BigInt unit = BigInt::pow2(count);
    const BigInt denominator = BigInt::pow2(count + 1U);
    if (BigInt() < a) {
        return BigInt::ceil_div(twice - unit, denominator);
    }
    return BigInt::floor_div(twice + unit, denominator);
}

/// @param[in] x not negative.
/// @return floor(sqrt(x) + 1/2), by bisection on the largest r that does not exceed it.
[[nodiscard]] inline BigInt reference_isqrt_half_up(const BigInt &x) {
    const BigInt four_x = x.shifted_left(2);
    BigInt low;                     // always acceptable
    BigInt high = BigInt::pow2(66); // never acceptable: (2 r - 1)^2 > 4 x for x < 2^128
    const BigInt one = BigInt::from_int64(1);
    while (BigInt::compare(high - low, one) > 0) { // at most 66 steps
        const BigInt middle = BigInt::floor_div(low + high, BigInt::from_int64(2));
        const BigInt root = middle.shifted_left(1) - one;
        if (root * root <= four_x) {
            low = middle;
        } else {
            high = middle;
        }
    }
    return low;
}

/// The operands of one line of fuzz_rounding, already made valid for the core.
struct RoundingOperands {
    BigInt a;           ///< the first operand
    BigInt b;           ///< the divisor, never zero
    unsigned count = 0; ///< the shift count, below 64 for int64_t
};

/// @param[in] in a parsed input.
/// @param[in] kind its kind.
/// @return the operands that the kind uses, with the substitutions that keep the preconditions of
///         the core: the divisor is 1 where it would be zero, or -1 with the smallest int64_t; a
///         square root takes the non-negative value ~a (-a - 1) for a negative a.
[[nodiscard]] inline RoundingOperands rounding_operands(const inputfmt::wide::Input &in,
                                                        inputfmt::wide::RoundingKind kind) {
    using inputfmt::wide::RoundingKind;
    const bool narrow = kind == RoundingKind::FloorShift64 || kind == RoundingKind::FloorDiv64 ||
                        kind == RoundingKind::HalfUpDiv64 || kind == RoundingKind::IsqrtHalfUp64 ||
                        kind == RoundingKind::TieZeroShift64;
    RoundingOperands out;
    out.a = narrow ? BigInt::from_int64(low_int64(in.a)) : in.a;
    out.b = narrow ? BigInt::from_int64(low_int64(in.b)) : in.b;
    out.count = narrow ? in.count % 64U : in.count;
    if (out.b.is_zero()) {
        out.b = BigInt::from_int64(1);
    }
    if (narrow && out.a == BigInt::from_int64(std::numeric_limits<std::int64_t>::min()) &&
        out.b == BigInt::from_int64(-1)) {
        out.b = BigInt::from_int64(1);
    }
    if (out.a.is_negative() &&
        (kind == RoundingKind::IsqrtHalfUp64 || kind == RoundingKind::IsqrtHalfUpWide)) {
        out.a = -out.a - BigInt::from_int64(1);
    }
    return out;
}

/// @param[in] name the operation.
/// @param[in] operands the operands as text.
/// @param[in] result the result.
/// @return the output line.
[[nodiscard]] inline std::string rounding_line(const std::string &name, const std::string &operands,
                                               const BigInt &result) {
    return name + " " + operands + " -> " + result.to_string() + "\n";
}

/// @param[in] data an input of fuzz_rounding.
/// @return the output of the harness, computed by the core.
[[nodiscard]] inline std::string rounding_output(std::span<const std::uint8_t> data) {
    using namespace ccsds122x1;
    using inputfmt::wide::RoundingKind;
    if (data.empty() || data[0] == inputfmt::wide::kExhaustiveMode) {
        return "exhaustive\n";
    }
    const inputfmt::wide::Input in = inputfmt::wide::parse(data);
    const auto kind = static_cast<RoundingKind>(in.op % static_cast<unsigned>(RoundingKind::Count));
    const RoundingOperands v = rounding_operands(in, kind);
    const std::string ab = v.a.to_string() + " " + v.b.to_string();
    const std::string as = v.a.to_string() + " " + std::to_string(v.count);
    std::int64_t a64 = 0;
    std::int64_t b64 = 0;
    static_cast<void>(v.a.to_int64(a64));
    static_cast<void>(v.b.to_int64(b64));
    switch (kind) {
    case RoundingKind::FloorShift64:
        return rounding_line("floor_shift_right", as,
                             BigInt::from_int64(floor_shift_right(a64, v.count)));
    case RoundingKind::FloorShiftWide:
        return rounding_line("floor_shift_right", as,
                             signed_value(floor_shift_right(to_wide(v.a), v.count)));
    case RoundingKind::FloorDiv64:
        return rounding_line("floor_div", ab, BigInt::from_int64(floor_div(a64, b64)));
    case RoundingKind::FloorDivWide:
        return rounding_line("floor_div", ab, signed_value(floor_div(to_wide(v.a), to_wide(v.b))));
    case RoundingKind::HalfUpDiv64:
        return rounding_line("round_half_up_div", ab,
                             BigInt::from_int64(round_half_up_div(a64, b64)));
    case RoundingKind::HalfUpDivWide:
        return rounding_line("round_half_up_div", ab,
                             signed_value(round_half_up_div(to_wide(v.a), to_wide(v.b))));
    case RoundingKind::IsqrtHalfUp64:
        return rounding_line("isqrt_half_up", v.a.to_string(),
                             BigInt::from_int64(isqrt_half_up(a64)));
    case RoundingKind::IsqrtHalfUpWide:
        return rounding_line("isqrt_half_up", v.a.to_string(),
                             BigInt::from_uint64(isqrt_half_up(to_wide(v.a))));
    case RoundingKind::TieZeroShift64:
        return rounding_line("round_tie_zero_shift", as,
                             BigInt::from_int64(round_tie_zero_shift(a64, v.count)));
    case RoundingKind::TieZeroShiftWide:
    case RoundingKind::Count:
        break;
    }
    return rounding_line("round_tie_zero_shift", as,
                         signed_value(round_tie_zero_shift(to_wide(v.a), v.count)));
}

/// @param[in] data an input of fuzz_rounding.
/// @return the same output, computed with the definitions.
[[nodiscard]] inline std::string rounding_reference_output(std::span<const std::uint8_t> data) {
    using inputfmt::wide::RoundingKind;
    if (data.empty() || data[0] == inputfmt::wide::kExhaustiveMode) {
        return "exhaustive\n";
    }
    const inputfmt::wide::Input in = inputfmt::wide::parse(data);
    const auto kind = static_cast<RoundingKind>(in.op % static_cast<unsigned>(RoundingKind::Count));
    const RoundingOperands v = rounding_operands(in, kind);
    const std::string ab = v.a.to_string() + " " + v.b.to_string();
    const std::string as = v.a.to_string() + " " + std::to_string(v.count);
    switch (kind) {
    case RoundingKind::FloorShift64:
    case RoundingKind::FloorShiftWide:
        return rounding_line("floor_shift_right", as,
                             BigInt::floor_div(v.a, BigInt::pow2(v.count)));
    case RoundingKind::FloorDiv64:
    case RoundingKind::FloorDivWide:
        return rounding_line("floor_div", ab, wrapped(BigInt::floor_div(v.a, v.b)));
    case RoundingKind::HalfUpDiv64:
    case RoundingKind::HalfUpDivWide:
        return rounding_line("round_half_up_div", ab, wrapped(reference_half_up_div(v.a, v.b)));
    case RoundingKind::IsqrtHalfUp64:
    case RoundingKind::IsqrtHalfUpWide:
        return rounding_line("isqrt_half_up", v.a.to_string(), reference_isqrt_half_up(v.a));
    case RoundingKind::TieZeroShift64:
    case RoundingKind::TieZeroShiftWide:
    case RoundingKind::Count:
        break;
    }
    return rounding_line("round_tie_zero_shift", as, reference_tie_zero_shift(v.a, v.count));
}

} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_OUTPUT_ROUNDING_HPP
