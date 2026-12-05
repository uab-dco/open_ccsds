// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the one-dimensional integer wavelet transform (core/iwt_1d.hpp). Input format:
// format_iwt.hpp.
//
// Properties, for a sequence of any length N from 1 to 65536 of samples of any depth m = n + U
// from 1 to 31 (signed or unsigned, 32-bit or 64-bit samples, spread values or extremes):
//   - the single-level and the five-level results of the core equal the reference of
//     reference_iwt.hpp (equations 18 to 23 and 27, written literally over vectors that keep L
//     and H apart) and the output texts agree;
//   - the inverses (single and five levels) return the sequence exactly (run_core checks it);
//   - the reference inverse of the core's result returns the sequence too;
//   - for N >= 2 the single-expression form of G120.3 5.3 equals the result;
//   - the length of the output is N and the result of five levels is L5 H5 H4 H3 H2 H1;
//   - range property (G120.3 table 5-1, informative): for m from 1 to 24, every sample of the
//     five-level result fits max(m + 2, 10) bits as a signed integer.
// Exhaustive mode (first byte 0xFF): the same, over every sequence of length 1 to 7 with values
// in -1 to 2, every sequence of length 8 to 12 with the values -2 and 3, every length from 1 to 70
// and from 250 to 262 with pseudo-random values, and the lengths 1000, 4095 and 4096.
//
// @req 4.4.3, 4.4.4, 4.4.5, G120.3 5.2.2, 5.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "bigint.hpp"
#include "format_iwt.hpp"
#include "output_iwt.hpp"
#include "reference_iwt.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace {

using testing122x1::require;
using testing122x1::Sequence;

/// All the properties of one sequence.
///
/// @param[in] x the sequence.
/// @param[in] depth m = n + U that bounds the samples, 1 to 31.
/// @param[in] wide whether to use 64-bit samples (32-bit ones need m of at most 29).
void check_sequence(const Sequence &x, unsigned depth, bool wide) {
    const testing122x1::CoreIwt core =
        wide ? testing122x1::run_core<std::int64_t>(x) : testing122x1::run_core<std::int32_t>(x);
    const testing122x1::Split split = testing122x1::reference_split(x);
    Sequence single = split.low;
    single.insert(single.end(), split.high.begin(), split.high.end());
    require(core.single == single);
    require(core.single.size() == x.size() && core.five.size() == x.size());
    require(core.five == testing122x1::reference_five(x));
    require(testing122x1::reference_merge(split) == x);
    require(testing122x1::reference_five_inverse(core.five) == x);
    if (x.size() >= 2) {
        const testing122x1::Split expression = testing122x1::reference_single_expression(x);
        require(expression.low == split.low && expression.high == split.high);
    }
    if (depth <= 24) {
        const unsigned bits = depth <= 8 ? 10U : depth + 2U;
        const std::int64_t limit = testing122x1::pow2_i64((bits - 1U));
        for (const std::int64_t value : core.five) {
            require(value >= -limit && value < limit);
        }
    }
}

/// Every small signal, and many lengths.
void check_exhaustive() {
    for (std::size_t length = 1; length <= 12; ++length) {
        const bool many = length <= 7;
        const std::int64_t base = many ? -1 : -2;
        const std::int64_t step = many ? 1 : 5; // values base, base + step, ...
        const std::size_t values = many ? 4 : 2;
        std::vector<std::size_t> digits(length, 0);
        for (;;) { // counts in base `values`, least significant sample first
            Sequence x(length);
            for (std::size_t i = 0; i < length; ++i) {
                x[i] = base + (static_cast<std::int64_t>(digits[i]) * step);
            }
            check_sequence(x, 3, false);
            std::size_t digit = 0;
            while (digit < length && digits[digit] == values - 1) {
                digits[digit] = 0;
                ++digit;
            }
            if (digit == length) {
                break;
            }
            ++digits[digit];
        }
    }
    std::uint64_t state = 12345;
    const auto next = [&state]() {
        state = (state * 6364136223846793005ULL) + 1442695040888963407ULL;
        return static_cast<std::int64_t>(state >> 40U) % 65536 - 32768;
    };
    std::vector<std::size_t> lengths;
    for (std::size_t length = 1; length <= 70; ++length) {
        lengths.push_back(length);
    }
    for (std::size_t length = 250; length <= 262; ++length) {
        lengths.push_back(length);
    }
    lengths.push_back(1000);
    for (const std::size_t length : lengths) {
        Sequence x(length);
        std::ranges::generate(x, next);
        check_sequence(x, 16, false);
        check_sequence(x, 16, true);
    }
    for (const std::size_t length : {std::size_t{4095}, std::size_t{4096}}) {
        Sequence x(length);
        std::ranges::generate(x, next);
        check_sequence(x, 16, true);
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    require(testing122x1::iwt_output(input) == testing122x1::iwt_reference_output(input));
    const inputfmt::iwt::Input in = inputfmt::iwt::parse(input);
    if (in.every_signal) {
        check_exhaustive();
    } else {
        check_sequence(inputfmt::iwt::samples(in), in.depth, in.wide_samples);
    }
    return 0;
}
