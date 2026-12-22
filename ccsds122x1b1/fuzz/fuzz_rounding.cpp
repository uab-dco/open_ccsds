// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the rounding operations of core/rounding.hpp on int64_t and on Wide. Input format:
// format_wide.hpp.
//
// Properties:
//   - for every kind (floor shift, floor division, half-up quotient, half-up integer square
//     root, [x] of equation 7) the result of the core equals the result of the definition of
//     1.7.1.3 over the bignum, for operands of every size and sign, including the extremes;
//   - the int64_t operations equal the helpers of annex G (annex_g.hpp) where those can hold the
//     operands;
//   - exhaustive mode (first byte 0xFF): over all small numerators, divisors and shift counts,
//     and around perfect squares (every one up to 1000^2, then some up to 3037000499^2), the
//     int64_t and Wide operations equal each other, the helpers of annex G (where they can hold
//     the operands) and the definitions.
//
// @req 1.7.1.3, 4.5.4.4, annex G
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/rounding.hpp>
#include <devtool/fuzz.hpp>

#include "annex_g.hpp"
#include "bigint.hpp"
#include "format_wide.hpp"
#include "output_rounding.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

namespace {

using ccsds122x1::Wide;
using ccsds122x1::wide_from_int64;
using testing122x1::BigInt;
using testing122x1::require;

/// @param[in] value any value.
/// @return the Wide with that value.
Wide wide(std::int64_t value) { return wide_from_int64(value); }

/// @param[in] value the result of a Wide operation.
/// @return its value, which fits int64_t in the exhaustive cases.
std::int64_t narrow(const Wide &value) {
    require(ccsds122x1::wide_fits_int64(value));
    return ccsds122x1::wide_to_int64(value);
}

/// Division and half-up quotient of one pair.
///
/// @param[in] a the numerator.
/// @param[in] b the divisor, not zero.
void check_quotients(std::int64_t a, std::int64_t b) {
    const std::int64_t floor = ccsds122x1::floor_div(a, b);
    require(floor == annex_g::iDivFloor1(a, b));
    require(floor == narrow(ccsds122x1::floor_div(wide(a), wide(b))));
    const std::int64_t half = ccsds122x1::round_half_up_div(a, b);
    require(half == annex_g::iDivHalfFloor1(a, b));
    require(half == narrow(ccsds122x1::round_half_up_div(wide(a), wide(b))));
    require(BigInt::from_int64(half) ==
            testing122x1::reference_half_up_div(BigInt::from_int64(a), BigInt::from_int64(b)));
}

/// Shifts of one numerator.
///
/// @param[in] a the numerator.
void check_shifts(std::int64_t a) {
    for (unsigned count = 0; count <= 12; ++count) {
        const std::int64_t floor = ccsds122x1::floor_shift_right(a, count);
        require(floor == annex_g::iDivPowTwoFloor(a, static_cast<int>(count)));
        require(floor == narrow(ccsds122x1::floor_shift_right(wide(a), count)));
        const std::int64_t nearest = ccsds122x1::round_tie_zero_shift(a, count);
        require(nearest == narrow(ccsds122x1::round_tie_zero_shift(wide(a), count)));
        require(BigInt::from_int64(nearest) ==
                testing122x1::reference_tie_zero_shift(BigInt::from_int64(a), count));
    }
}

/// The square root of one value.
///
/// @param[in] x not negative.
/// @param[in] with_reference whether to compare with the bisection of the definition (slow).
void check_root(std::int64_t x, bool with_reference) {
    const std::int64_t root = ccsds122x1::isqrt_half_up(x);
    require(static_cast<std::uint64_t>(root) == ccsds122x1::isqrt_half_up(wide(x)));
    if (x < annex_g::kOperandLimit) {
        require(static_cast<std::uint64_t>(root) ==
                annex_g::iSqrtHalfFloor1(static_cast<std::uint64_t>(x)));
    }
    if (with_reference) {
        require(BigInt::from_int64(root) ==
                testing122x1::reference_isqrt_half_up(BigInt::from_int64(x)));
    }
}

/// Every small case, and the neighbors of the perfect squares.
void check_exhaustive() {
    for (std::int64_t a = -300; a <= 300; ++a) {
        check_shifts(a);
        for (std::int64_t b = -20; b <= 20; ++b) {
            if (b != 0) {
                check_quotients(a, b);
            }
        }
    }
    for (std::int64_t x = 0; x <= 2000; ++x) {
        check_root(x, true);
    }
    const auto around = [](std::int64_t r, bool with_reference) {
        for (const std::int64_t x : {r * r, (r * r) + r, (r * r) + r + 1}) {
            check_root(x, with_reference);
        }
    };
    for (std::int64_t r = 0; r <= 1000; ++r) {
        around(r, true);
    }
    for (std::int64_t r = 1001; r <= 70000; r += 17) {
        around(r, false);
    }
    for (const std::int64_t r :
         {testing122x1::pow2_i64(20), testing122x1::pow2_i64(30) - 1, testing122x1::pow2_i64(30),
          testing122x1::pow2_i64(31) - 1, std::int64_t{3037000499}}) {
        around(r, true);
    }
}

/// The helpers of annex G on the operands of one input, for the int64_t kinds that they cover.
///
/// @param[in] in the input.
void check_annex_g(const inputfmt::wide::Input &in) {
    using inputfmt::wide::RoundingKind;
    const auto kind = static_cast<RoundingKind>(in.op % static_cast<unsigned>(RoundingKind::Count));
    const testing122x1::RoundingOperands v = testing122x1::rounding_operands(in, kind);
    std::int64_t a = 0;
    std::int64_t b = 0;
    if (!v.a.to_int64(a) || !v.b.to_int64(b)) {
        return; // a kind on Wide
    }
    const bool small = a > -annex_g::kOperandLimit && a < annex_g::kOperandLimit;
    if (kind == RoundingKind::FloorShift64) {
        require(ccsds122x1::floor_shift_right(a, v.count) ==
                annex_g::iDivPowTwoFloor(a, static_cast<int>(v.count)));
    } else if (kind == RoundingKind::FloorDiv64) {
        require(ccsds122x1::floor_div(a, b) == annex_g::iDivFloor1(a, b));
    } else if (kind == RoundingKind::HalfUpDiv64 && small) {
        require(ccsds122x1::round_half_up_div(a, b) == annex_g::iDivHalfFloor1(a, b));
    } else if (kind == RoundingKind::IsqrtHalfUp64 && small) {
        require(static_cast<std::uint64_t>(ccsds122x1::isqrt_half_up(a)) ==
                annex_g::iSqrtHalfFloor1(static_cast<std::uint64_t>(a)));
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    require(testing122x1::rounding_output(input) == testing122x1::rounding_reference_output(input));
    if (!input.empty() && input[0] == inputfmt::wide::kExhaustiveMode) {
        check_exhaustive();
    } else {
        check_annex_g(inputfmt::wide::parse(input));
    }
    return 0;
}
