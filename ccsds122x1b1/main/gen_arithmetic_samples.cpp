// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the arithmetic: the hand-made cases of fuzz_wide and fuzz_rounding, built with
// their input format (fuzz/format_wide.hpp). Every expected output is written out here as text,
// derived by hand from the definitions of 1.7.1.3 (floor, [x] of equation 7, the half-up
// quotient and square root of annex G) and from the properties of two's complement arithmetic
// modulo 2^128. The decimal values of the large numbers were obtained with an independent
// calculator (Python integers), never with the code under test.
//
// Usage: ccsds122x1b1_gen_arithmetic_samples <sample dir> <inventory file>
// for the repository: ccsds122x1b1/sample ccsds122x1b1/doc/vectors-arithmetic.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_wide.hpp"
#include "gen_expected.hpp"

#include <cstdint>
#include <string>
#include <vector>

// The cases are tables: rows of plain numbers and text, each one next to its hand-worked
// explanation. Naming the fields of every row would bury them.
// NOLINTBEGIN(modernize-use-designated-initializers)
namespace {

namespace wide = inputfmt::wide;
using testing122x1::BigInt;
using Bytes = std::vector<std::uint8_t>;

/// @param[in] exponent 0 to 127.
/// @return 2^exponent (exponent below 127) or -2^127.
BigInt pow2(unsigned exponent) { return BigInt::pow2(exponent); }

/// -2^127 in decimal.
const std::string smallest = "-170141183460469231731687303715884105728";

BigInt min128() { return -pow2(127); }
BigInt max128() { return pow2(127) - BigInt::from_int64(1); }
BigInt num(std::int64_t value) { return BigInt::from_int64(value); }

Bytes wide_input(wide::WideOp op, const BigInt &a, const BigInt &b, unsigned count) {
    return wide::serialize(static_cast<std::uint8_t>(op), a, b, count);
}

Bytes rounding_input(wide::RoundingKind kind, const BigInt &a, const BigInt &b, unsigned count) {
    return wide::serialize(static_cast<std::uint8_t>(kind), a, b, count);
}

/// The operations of fuzz_wide, worked by hand.
void add_wide_sums_and_products(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_wide";
    using wide::WideOp;
    const BigInt zero = num(0);
    cases.add_worked(harness, "worked", "2^64 + 2^64 = 2^65",
                     wide_input(WideOp::Add, pow2(64), pow2(64), 0), "add 36893488147419103232\n");
    cases.add_worked(harness, "worked", "carry from the low word: (2^64 - 1) + 1 = 2^64",
                     wide_input(WideOp::Add, pow2(64) - num(1), num(1), 0),
                     "add 18446744073709551616\n");
    cases.add_worked(harness, "worked", "the largest value plus one wraps to the smallest",
                     wide_input(WideOp::Add, max128(), num(1), 0), "add " + smallest + "\n");
    cases.add_worked(harness, "worked", "borrow from the high word: 2^64 - 1 = 2^64 - 1",
                     wide_input(WideOp::Subtract, pow2(64), num(1), 0),
                     "subtract 18446744073709551615\n");
    cases.add_worked(harness, "worked", "0 - smallest wraps to the smallest",
                     wide_input(WideOp::Subtract, zero, min128(), 0),
                     "subtract " + smallest + "\n");
    cases.add_worked(harness, "worked", "-(5) = -5", wide_input(WideOp::Negate, num(5), zero, 0),
                     "negate -5\n");
    cases.add_worked(harness, "worked", "-(smallest) wraps to the smallest",
                     wide_input(WideOp::Negate, min128(), zero, 0), "negate " + smallest + "\n");
    cases.add_worked(harness, "worked", "2^64 * 2^63 = 2^127 wraps to the smallest",
                     wide_input(WideOp::Multiply, pow2(64), pow2(63), 0),
                     "multiply " + smallest + "\n");
    cases.add_worked(harness, "worked", "-3 * 2^100",
                     wide_input(WideOp::Multiply, num(-3), pow2(100), 0),
                     "multiply -3802951800684688204490109616128\n");
    cases.add_worked(harness, "worked", "(2^32 + 1) * (2^32 - 1) = 2^64 - 1",
                     wide_input(WideOp::Multiply, pow2(32) + num(1), pow2(32) - num(1), 0),
                     "multiply 18446744073709551615\n");
    cases.add_worked(harness, "worked", "exact product (-2^63) * (-2^63) = 2^126",
                     wide_input(WideOp::MultiplyInt64, num(INT64_MIN), num(INT64_MIN), 0),
                     "multiply_int64 -9223372036854775808 -9223372036854775808 "
                     "85070591730234615865843651857942052864\n");
    cases.add_worked(harness, "worked", "exact product (2^63 - 1) * 2",
                     wide_input(WideOp::MultiplyInt64, num(INT64_MAX), num(2), 0),
                     "multiply_int64 9223372036854775807 2 18446744073709551614\n");
}

void add_wide_comparisons_and_shifts(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_wide";
    using wide::WideOp;
    const BigInt zero = num(0);
    cases.add_worked(harness, "worked", "-1 < 2^64",
                     wide_input(WideOp::Compare, num(-1), pow2(64), 0),
                     "compare less=1 equal=0 greater=0\n");
    cases.add_worked(harness, "worked", "2^64 against 2^64 - 1 (the high word decides)",
                     wide_input(WideOp::Compare, pow2(64), pow2(64) - num(1), 0),
                     "compare less=0 equal=0 greater=1\n");
    cases.add_worked(harness, "worked", "equal values",
                     wide_input(WideOp::Compare, pow2(100), pow2(100), 0),
                     "compare less=0 equal=1 greater=0\n");
    cases.add_worked(harness, "worked", "smallest < largest",
                     wide_input(WideOp::Compare, min128(), max128(), 0),
                     "compare less=1 equal=0 greater=0\n");
    cases.add_worked(harness, "worked", "1 << 127 wraps to the smallest",
                     wide_input(WideOp::ShiftLeft, num(1), zero, 127),
                     "shift_left 127 " + smallest + "\n");
    cases.add_worked(harness, "worked", "3 << 100",
                     wide_input(WideOp::ShiftLeft, num(3), zero, 100),
                     "shift_left 100 3802951800684688204490109616128\n");
    cases.add_worked(harness, "worked", "1 << 64 crosses the word boundary",
                     wide_input(WideOp::ShiftLeft, num(1), zero, 64),
                     "shift_left 64 18446744073709551616\n");
    cases.add_worked(harness, "worked", "-1 >> 127 = -1 (floor)",
                     wide_input(WideOp::FloorShiftRight, num(-1), zero, 127),
                     "floor_shift_right 127 -1\n");
    cases.add_worked(harness, "worked", "-5 >> 1 = -3 (floor of -2.5)",
                     wide_input(WideOp::FloorShiftRight, num(-5), zero, 1),
                     "floor_shift_right 1 -3\n");
    cases.add_worked(harness, "worked", "2^100 >> 99 = 2",
                     wide_input(WideOp::FloorShiftRight, pow2(100), zero, 99),
                     "floor_shift_right 99 2\n");
    cases.add_worked(harness, "worked", "-2^64 >> 64 = -1 (a whole word)",
                     wide_input(WideOp::FloorShiftRight, -pow2(64), zero, 64),
                     "floor_shift_right 64 -1\n");
}

void add_wide_divisions_and_conversions(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_wide";
    using wide::WideOp;
    const BigInt zero = num(0);
    cases.add_worked(harness, "worked", "floor(-7 / 2) = -4",
                     wide_input(WideOp::FloorDivide, num(-7), num(2), 0), "floor_divide 2 -4\n");
    cases.add_worked(harness, "worked", "floor(7 / -2) = -4",
                     wide_input(WideOp::FloorDivide, num(7), num(-2), 0), "floor_divide -2 -4\n");
    cases.add_worked(harness, "worked", "floor(-6 / 3) = -2 (exact)",
                     wide_input(WideOp::FloorDivide, num(-6), num(3), 0), "floor_divide 3 -2\n");
    cases.add_worked(harness, "worked", "floor(2^100 / 3)",
                     wide_input(WideOp::FloorDivide, pow2(100), num(3), 0),
                     "floor_divide 3 422550200076076467165567735125\n");
    cases.add_worked(harness, "worked", "floor(-2^100 / 3)",
                     wide_input(WideOp::FloorDivide, -pow2(100), num(3), 0),
                     "floor_divide 3 -422550200076076467165567735126\n");
    cases.add_worked(harness, "worked", "smallest / -1 wraps to the smallest",
                     wide_input(WideOp::FloorDivide, min128(), num(-1), 0),
                     "floor_divide -1 " + smallest + "\n");
    cases.add_worked(harness, "worked", "a divisor of zero is replaced by one",
                     wide_input(WideOp::FloorDivide, num(9), zero, 0), "floor_divide 1 9\n");
    cases.add_worked(harness, "worked", "128-bit divisor: 2^120 / 2^64 = 2^56",
                     wide_input(WideOp::FloorDivide, pow2(120), pow2(64), 0),
                     "floor_divide 18446744073709551616 72057594037927936\n");
    cases.add_worked(harness, "worked", "magnitude of the smallest is 2^127",
                     wide_input(WideOp::Magnitude, min128(), zero, 0),
                     "magnitude 170141183460469231731687303715884105728\n");
    cases.add_worked(harness, "worked", "magnitude of -5",
                     wide_input(WideOp::Magnitude, num(-5), zero, 0), "magnitude 5\n");
    cases.add_worked(harness, "worked", "2^63 does not fit int64",
                     wide_input(WideOp::ToInt64, pow2(63), zero, 0), "to_int64 none\n");
    cases.add_worked(harness, "worked", "-2^63 fits int64",
                     wide_input(WideOp::ToInt64, -pow2(63), zero, 0),
                     "to_int64 -9223372036854775808\n");
    cases.add_worked(harness, "worked", "-2^63 - 1 does not fit int64",
                     wide_input(WideOp::ToInt64, -pow2(63) - num(1), zero, 0), "to_int64 none\n");
}

/// Boundary values of every operation, with no expected output.
void add_wide_boundaries(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_wide";
    using wide::WideOp;
    const std::vector<BigInt> values{num(0),   num(-1),           pow2(63) - num(1), -pow2(63),
                                     pow2(64), pow2(64) - num(1), max128(),          min128()};
    const std::vector<unsigned> counts{0, 1, 63, 64, 65, 127};
    for (const WideOp op : {WideOp::Add, WideOp::Subtract, WideOp::Multiply, WideOp::MultiplyInt64,
                            WideOp::Compare, WideOp::FloorDivide}) {
        for (const BigInt &a : values) {
            for (const BigInt &b : values) {
                cases.add(harness, "boundary", "every pair of boundary values, one operation",
                          wide_input(op, a, b, 0));
            }
        }
    }
    for (const WideOp op : {WideOp::ShiftLeft, WideOp::FloorShiftRight}) {
        for (const BigInt &a : values) {
            for (const unsigned count : counts) {
                cases.add(harness, "boundary", "boundary values shifted by 0, 1, 63, 64, 65, 127",
                          wide_input(op, a, num(0), count));
            }
        }
    }
    for (const WideOp op : {WideOp::Negate, WideOp::Magnitude, WideOp::ToInt64}) {
        for (const BigInt &a : values) {
            cases.add(harness, "boundary", "boundary values, one operand",
                      wide_input(op, a, num(0), 0));
        }
    }
}

/// The operations of fuzz_rounding, worked by hand.
void add_rounding_quotients(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_rounding";
    using wide::RoundingKind;
    struct Pair {
        std::int64_t a;
        std::int64_t b;
        const char *half_up; ///< floor(a / b + 1/2), by hand
        const char *floor;   ///< floor(a / b), by hand
    };
    // The ties are the cases that matter: a / b = k + 1/2 goes up, for either sign of b.
    for (const Pair &p : {Pair{1, 2, "1", "0"}, Pair{-1, 2, "0", "-1"}, Pair{3, 2, "2", "1"},
                          Pair{-3, 2, "-1", "-2"}, Pair{5, 2, "3", "2"}, Pair{-5, 2, "-2", "-3"},
                          Pair{1, -2, "0", "-1"}, Pair{-1, -2, "1", "0"}, Pair{7, 3, "2", "2"},
                          Pair{8, 3, "3", "2"}, Pair{-8, 3, "-3", "-3"}, Pair{-7, -2, "4", "3"},
                          Pair{6, -3, "-2", "-2"}}) {
        const std::string operands = std::to_string(p.a) + " " + std::to_string(p.b);
        const std::string description =
            "a = " + std::to_string(p.a) + ", b = " + std::to_string(p.b);
        cases.add_worked(harness, "half_up_quotient", "int64, " + description,
                         rounding_input(RoundingKind::HalfUpDiv64, num(p.a), num(p.b), 0),
                         "round_half_up_div " + operands + " -> " + p.half_up + "\n");
        cases.add_worked(harness, "half_up_quotient", "Wide, " + description,
                         rounding_input(RoundingKind::HalfUpDivWide, num(p.a), num(p.b), 0),
                         "round_half_up_div " + operands + " -> " + p.half_up + "\n");
        cases.add_worked(harness, "floor_quotient", "int64, " + description,
                         rounding_input(RoundingKind::FloorDiv64, num(p.a), num(p.b), 0),
                         "floor_div " + operands + " -> " + p.floor + "\n");
        cases.add_worked(harness, "floor_quotient", "Wide, " + description,
                         rounding_input(RoundingKind::FloorDivWide, num(p.a), num(p.b), 0),
                         "floor_div " + operands + " -> " + p.floor + "\n");
    }
    cases.add_worked(
        harness, "half_up_quotient", "Wide, 2^100 + 2^99 over 2^101 is 3/4: rounds to 1",
        rounding_input(RoundingKind::HalfUpDivWide, pow2(100) + pow2(99), pow2(101), 0),
        "round_half_up_div 1901475900342344102245054808064 2535301200456458802993406410752 -> 1\n");
    cases.add_worked(harness, "half_up_quotient", "Wide, -2^100 over 2^101 is -1/2: rounds up to 0",
                     rounding_input(RoundingKind::HalfUpDivWide, -pow2(100), pow2(101), 0),
                     "round_half_up_div -1267650600228229401496703205376 "
                     "2535301200456458802993406410752 -> 0\n");
}

void add_rounding_shifts(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_rounding";
    using wide::RoundingKind;
    const BigInt zero = num(0);
    // Floor shift: floor(a / 2^s).
    struct Shift {
        std::int64_t a;
        unsigned count;
        const char *result;
    };
    for (const Shift &t :
         {Shift{-5, 1, "-3"}, Shift{-5, 2, "-2"}, Shift{-4, 1, "-2"}, Shift{-4, 2, "-1"},
          Shift{-1, 1, "-1"}, Shift{-1, 2, "-1"}, Shift{0, 1, "0"}, Shift{0, 2, "0"},
          Shift{5, 1, "2"}, Shift{5, 2, "1"}}) {
        const std::string text = "floor_shift_right " + std::to_string(t.a) + " " +
                                 std::to_string(t.count) + " -> " + t.result + "\n";
        const std::string description =
            "a = " + std::to_string(t.a) + ", s = " + std::to_string(t.count);
        cases.add_worked(harness, "floor_shift", "int64, " + description,
                         rounding_input(RoundingKind::FloorShift64, num(t.a), zero, t.count), text);
        cases.add_worked(harness, "floor_shift", "Wide, " + description,
                         rounding_input(RoundingKind::FloorShiftWide, num(t.a), zero, t.count),
                         text);
    }
    // [x] of equation 7: the ties of D = 1, 2 and 3 (3.2.3), both signs.
    struct Tie {
        std::int64_t a;
        unsigned count;
        const char *result;
    };
    for (const Tie &t :
         {Tie{1, 1, "0"},   Tie{-1, 1, "0"}, Tie{3, 1, "1"},  Tie{-3, 1, "-1"},  Tie{5, 1, "2"},
          Tie{-5, 1, "-2"}, Tie{2, 2, "0"},  Tie{-2, 2, "0"}, Tie{3, 2, "1"},    Tie{5, 2, "1"},
          Tie{-5, 2, "-1"}, Tie{6, 2, "1"},  Tie{7, 2, "2"},  Tie{10, 2, "2"},   Tie{-10, 2, "-2"},
          Tie{4, 3, "0"},   Tie{5, 3, "1"},  Tie{12, 3, "1"}, Tie{-12, 3, "-1"}, Tie{20, 3, "2"},
          Tie{28, 3, "3"},  Tie{-4, 3, "0"}, Tie{0, 5, "0"}}) {
        const std::string text = "round_tie_zero_shift " + std::to_string(t.a) + " " +
                                 std::to_string(t.count) + " -> " + t.result + "\n";
        const std::string description =
            "a = " + std::to_string(t.a) + ", s = " + std::to_string(t.count);
        cases.add_worked(harness, "tie_toward_zero", "int64, " + description,
                         rounding_input(RoundingKind::TieZeroShift64, num(t.a), zero, t.count),
                         text);
        cases.add_worked(harness, "tie_toward_zero", "Wide, " + description,
                         rounding_input(RoundingKind::TieZeroShiftWide, num(t.a), zero, t.count),
                         text);
    }
    cases.add_worked(harness, "tie_toward_zero",
                     "Wide, 2^100 + 2^98 over 2^99 is 2.5: toward zero is 2",
                     rounding_input(RoundingKind::TieZeroShiftWide, pow2(100) + pow2(98), zero, 99),
                     "round_tie_zero_shift 1584563250285286751870879006720 99 -> 2\n");
    cases.add_worked(
        harness, "tie_toward_zero", "Wide, -(2^100 + 2^98) over 2^99 is -2.5: toward zero is -2",
        rounding_input(RoundingKind::TieZeroShiftWide, -(pow2(100) + pow2(98)), zero, 99),
        "round_tie_zero_shift -1584563250285286751870879006720 99 -> -2\n");
    cases.add_worked(harness, "tie_toward_zero", "Wide, the smallest value over 2^127 is -1",
                     rounding_input(RoundingKind::TieZeroShiftWide, min128(), zero, 127),
                     "round_tie_zero_shift -170141183460469231731687303715884105728 127 -> -1\n");
    cases.add_worked(harness, "tie_toward_zero",
                     "Wide, the largest value over 2 is 2^126 - 1/2: toward zero is 2^126 - 1",
                     rounding_input(RoundingKind::TieZeroShiftWide, max128(), zero, 1),
                     "round_tie_zero_shift 170141183460469231731687303715884105727 1 -> "
                     "85070591730234615865843651857942052863\n");
}

void add_rounding_roots(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_rounding";
    using wide::RoundingKind;
    const BigInt zero = num(0);
    // Square roots: floor(sqrt(x) + 1/2). x = r^2 + r is the last x that rounds down.
    struct Root {
        std::int64_t x;
        const char *result;
    };
    for (const Root &r : {Root{0, "0"}, Root{1, "1"}, Root{2, "1"}, Root{3, "2"}, Root{6, "2"},
                          Root{7, "3"}, Root{12, "3"}, Root{13, "4"}, Root{20, "4"}, Root{21, "5"},
                          Root{4611686018427387904, "2147483648"}, Root{INT64_MAX, "3037000500"}}) {
        const std::string text = "isqrt_half_up " + std::to_string(r.x) + " -> " + r.result + "\n";
        cases.add_worked(harness, "square_root", "int64, x = " + std::to_string(r.x),
                         rounding_input(RoundingKind::IsqrtHalfUp64, num(r.x), zero, 0), text);
        cases.add_worked(harness, "square_root", "Wide, x = " + std::to_string(r.x),
                         rounding_input(RoundingKind::IsqrtHalfUpWide, num(r.x), zero, 0), text);
    }
    cases.add_worked(
        harness, "square_root", "Wide, x = 2^126",
        rounding_input(RoundingKind::IsqrtHalfUpWide, pow2(126), zero, 0),
        "isqrt_half_up 85070591730234615865843651857942052864 -> 9223372036854775808\n");
    cases.add_worked(
        harness, "square_root", "Wide, x = 2^127 - 1",
        rounding_input(RoundingKind::IsqrtHalfUpWide, max128(), zero, 0),
        "isqrt_half_up 170141183460469231731687303715884105727 -> 13043817825332782212\n");
    cases.add_worked(
        harness, "square_root", "Wide, a negative operand is replaced by -a - 1: -1 gives 0",
        rounding_input(RoundingKind::IsqrtHalfUpWide, num(-1), zero, 0), "isqrt_half_up 0 -> 0\n");
}

/// Boundary values of every kind, and the exhaustive case.
void add_rounding_boundaries(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_rounding";
    using wide::RoundingKind;
    const std::vector<BigInt> values{num(0),    num(-1),  pow2(62) - num(1), pow2(63) - num(1),
                                     -pow2(63), pow2(64), max128(),          min128()};
    const std::vector<BigInt> divisors{num(1),    num(-1),  num(2),     num(-3),  pow2(63) - num(1),
                                       -pow2(63), pow2(64), -pow2(100), max128(), min128()};
    for (const RoundingKind kind : {RoundingKind::FloorDiv64, RoundingKind::FloorDivWide,
                                    RoundingKind::HalfUpDiv64, RoundingKind::HalfUpDivWide}) {
        for (const BigInt &a : values) {
            for (const BigInt &b : divisors) {
                cases.add(harness, "boundary", "boundary numerators and divisors, one kind",
                          rounding_input(kind, a, b, 0));
            }
        }
    }
    for (const RoundingKind kind : {RoundingKind::FloorShift64, RoundingKind::FloorShiftWide,
                                    RoundingKind::TieZeroShift64, RoundingKind::TieZeroShiftWide}) {
        for (const BigInt &a : values) {
            for (const unsigned count : {0U, 1U, 31U, 62U, 63U, 64U, 127U}) {
                cases.add(harness, "boundary", "boundary values shifted, one kind",
                          rounding_input(kind, a, num(0), count));
            }
        }
    }
    for (const RoundingKind kind : {RoundingKind::IsqrtHalfUp64, RoundingKind::IsqrtHalfUpWide}) {
        for (const BigInt &a : values) {
            cases.add(harness, "boundary", "boundary radicands, one kind",
                      rounding_input(kind, a, num(0), 0));
        }
    }
    // Radicands next to the points where the result changes: r^2 + r and r^2 + r + 1 for large r.
    for (const std::int64_t r :
         {testing122x1::pow2_i64(30), testing122x1::pow2_i64(31) - 1, std::int64_t{3037000499}}) {
        const BigInt root = num(r);
        for (const BigInt &x : {root * root + root, root * root + root + num(1)}) {
            cases.add(harness, "boundary", "radicand at a rounding step of the square root",
                      rounding_input(RoundingKind::IsqrtHalfUpWide, x, num(0), 0));
        }
    }
    Bytes exhaustive;
    exhaustive.push_back(wide::kExhaustiveMode);
    cases.add_worked(harness, "exhaustive",
                     "every small numerator, divisor and count, and the neighbors of perfect "
                     "squares up to 3037000499^2",
                     exhaustive, "exhaustive\n");
}

// NOLINTEND(modernize-use-designated-initializers)

} // namespace

int main(int argc, char **argv) {
    gen122x1::Cases cases;
    add_wide_sums_and_products(cases);
    add_wide_comparisons_and_shifts(cases);
    add_wide_divisions_and_conversions(cases);
    add_wide_boundaries(cases);
    add_rounding_quotients(cases);
    add_rounding_shifts(cases);
    add_rounding_roots(cases);
    add_rounding_boundaries(cases);
    const gen122x1::Module module{.title = "Hand-made vectors of the arithmetic",
                                  .program = "ccsds122x1b1_gen_arithmetic_samples",
                                  .harnesses = {"fuzz_wide", "fuzz_rounding"}};
    return gen122x1::run_generator_with_expected(module, cases, argc, argv);
}
