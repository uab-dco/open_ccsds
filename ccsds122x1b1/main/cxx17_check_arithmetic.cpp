// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shows that the hardware-ready core compiles as strict C++17: this program includes the arithmetic
// headers and instantiates what they hold. It is compiled with -std=c++17 -Wpedantic and warnings
// as errors (see ../CMakeLists.txt), and run as a test. A few facts that need no data are checked
// at compile time.
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/rounding.hpp>
#include <ccsds122x1b1/core/wide_int.hpp>

#include <cstdint>

static_assert(__cplusplus == 201703L, "the core check is compiled as strict C++17");

namespace {

using ccsds122x1::Wide;

constexpr Wide kTwo64 = ccsds122x1::wide_shift_left(ccsds122x1::wide_from_int64(1), 64U);
static_assert(kTwo64.high == 1U && kTwo64.low == 0U);
static_assert(ccsds122x1::wide_equal(ccsds122x1::wide_mul_int64(INT64_MIN, INT64_MIN),
                                     ccsds122x1::wide_shift_left(ccsds122x1::wide_from_int64(1),
                                                                 126U)));
static_assert(ccsds122x1::wide_equal(ccsds122x1::wide_floor_div(ccsds122x1::wide_from_int64(-7),
                                                                ccsds122x1::wide_from_int64(2)),
                                     ccsds122x1::wide_from_int64(-4)));

static_assert(ccsds122x1::floor_div(-7, 2) == -4 && ccsds122x1::floor_div(7, -2) == -4);
static_assert(ccsds122x1::round_half_up_div(1, 2) == 1 &&
              ccsds122x1::round_half_up_div(-1, 2) == 0);
static_assert(ccsds122x1::isqrt_half_up(6) == 2 && ccsds122x1::isqrt_half_up(7) == 3);
static_assert(ccsds122x1::round_tie_zero_shift(5, 1) == 2 &&
              ccsds122x1::round_tie_zero_shift(-5, 1) == -2);
static_assert(ccsds122x1::floor_shift_right(-5, 1) == -3);

} // namespace

int main() {
    const Wide seven = ccsds122x1::wide_from_int64(7);
    const bool wide_ok =
        ccsds122x1::isqrt_half_up(seven) == 3U &&
        ccsds122x1::wide_to_int64(
            ccsds122x1::round_half_up_div(seven, ccsds122x1::wide_from_int64(2))) == 4 &&
        ccsds122x1::wide_to_int64(ccsds122x1::round_tie_zero_shift(seven, 1U)) == 3 &&
        ccsds122x1::wide_to_int64(ccsds122x1::floor_shift_right(seven, 1U)) == 3 &&
        ccsds122x1::wide_to_int64(ccsds122x1::floor_div(seven, seven)) == 1;
    return wide_ok ? 0 : 1;
}
