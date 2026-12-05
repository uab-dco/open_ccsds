// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the 128-bit integer of core/wide_int.hpp. Input format: format_wide.hpp.
//
// Property: for every operation (add, subtract, negate, multiply, the exact 64 x 64 product,
// comparison, shift left, floor shift right, floor division, magnitude, conversion to int64_t) the
// result of the core equals the result of the bignum modulo 2^128, which is the semantics of the
// core (wide_int.hpp), for operands of every size, signs and boundary values (the extremes,
// powers of two and their neighbors). Division by zero is replaced by division by one.
//
// @req 1.7.1.3 (the floor), the width
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_wide.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    testing122x1::require(testing122x1::wide_output(input) ==
                          testing122x1::wide_reference_output(input));
    return 0;
}
