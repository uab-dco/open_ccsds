// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_dwt_int defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): the 1-D integer DWT and its inverse of the core
// (boundary forms as written in equations 5, 6, 10 and 11) against the two reference models
// (general form on the extended signal; lifting scheme), perfect reconstruction in both
// directions, and exhaustive small signals. Input format: format_dwt_int.hpp.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_DWT_INT_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_DWT_INT_HPP

#include <ccsds122x0b2/core/dwt_int_1d.hpp>

#include "format_dwt_int.hpp"
#include "reference_dwt.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

/// The forward transform of the core.
///
/// @param[in] x 2N samples.
/// @return C and D as 64-bit vectors.
inline reference122::Coefficients core_forward(const std::vector<std::int32_t> &x) {
    const std::size_t n = x.size() / 2;
    std::vector<std::int32_t> low(n);
    std::vector<std::int32_t> high(n);
    ccsds122::dwt_int_forward_1d(
        ccsds122::StridedView<const std::int32_t>({x.data(), x.size()}, 0, x.size(), 1),
        ccsds122::StridedView<std::int32_t>({low.data(), n}, 0, n, 1),
        ccsds122::StridedView<std::int32_t>({high.data(), n}, 0, n, 1));
    return {.low = {low.begin(), low.end()}, .high = {high.begin(), high.end()}};
}

/// The inverse transform of the core.
///
/// @param[in] low C, N values.
/// @param[in] high D, N values.
/// @return the 2N samples.
inline std::vector<std::int32_t> core_inverse(const std::vector<std::int32_t> &low,
                                              const std::vector<std::int32_t> &high) {
    const std::size_t n = low.size();
    std::vector<std::int32_t> x(2 * n);
    ccsds122::dwt_int_inverse_1d(
        ccsds122::StridedView<const std::int32_t>({low.data(), n}, 0, n, 1),
        ccsds122::StridedView<const std::int32_t>({high.data(), n}, 0, n, 1),
        ccsds122::StridedView<std::int32_t>({x.data(), x.size()}, 0, x.size(), 1));
    return x;
}

/// @param[in] values any values.
/// @return the same as 32-bit values (they fit by the range of the formats).
inline std::vector<std::int32_t> narrow(const reference122::Vec &values) {
    std::vector<std::int32_t> out;
    for (const std::int64_t v : values) {
        require(v >= INT32_MIN && v <= INT32_MAX);
        out.push_back(static_cast<std::int32_t>(v));
    }
    return out;
}

/// Checks the forward transform of a signal in every way, and its inverse.
///
/// @param[in] x 2N samples, N at least 3, small enough for the coefficients to fit in 32 bits.
/// @return C and D of the core.
inline reference122::Coefficients check_forward(const std::vector<std::int32_t> &x) {
    const reference122::Vec wide(x.begin(), x.end());
    const reference122::Coefficients got = core_forward(x);
    const reference122::Coefficients mirrored = reference122::forward_mirrored(wide);
    const reference122::Coefficients lifted = reference122::forward_lifting(wide);
    require(got.low == mirrored.low && got.high == mirrored.high);
    require(got.low == lifted.low && got.high == lifted.high);
    // Perfect reconstruction, by the core and by the reference.
    require(core_inverse(narrow(got.low), narrow(got.high)) == x);
    require(reference122::inverse_mirrored(got) == wide);
    return got;
}

/// Checks the inverse transform of any coefficients in every way, and the forward transform of
/// its result.
///
/// @param[in] low C, N values.
/// @param[in] high D, N values.
/// @return the signal of the core.
inline std::vector<std::int32_t> check_inverse(const std::vector<std::int32_t> &low,
                                               const std::vector<std::int32_t> &high) {
    const reference122::Coefficients c{.low = {low.begin(), low.end()},
                                       .high = {high.begin(), high.end()}};
    const std::vector<std::int32_t> got = core_inverse(low, high);
    require(reference122::Vec(got.begin(), got.end()) == reference122::inverse_mirrored(c));
    // The forward transform is a bijection, so it maps the result back.
    const reference122::Coefficients back = core_forward(got);
    require(back.low == c.low && back.high == c.high);
    return got;
}

/// @param[in] values any values.
/// @return "a b c".
inline std::string list_text(const std::vector<std::int64_t> &values) {
    std::string text;
    for (std::size_t i = 0; i < values.size(); ++i) {
        text += (i == 0 ? "" : " ") + std::to_string(values[i]);
    }
    return text;
}

/// Every signal of a small length over a small range of values, forward and inverse.
///
/// @param[in] n N.
/// @param[in] low_value the smallest value.
/// @param[in] high_value the largest value.
inline void check_all_signals(unsigned n, std::int32_t low_value, std::int32_t high_value) {
    std::vector<std::int32_t> x(2U * n, low_value);
    for (;;) {
        static_cast<void>(check_forward(x));
        std::size_t position = 0;
        while (position < x.size() && x[position] == high_value) {
            x[position] = low_value;
            ++position;
        }
        if (position == x.size()) {
            break;
        }
        ++x[position];
    }
}

/// Every pair of coefficient sequences over a small range, through the inverse.
///
/// @param[in] n N.
/// @param[in] low_value the smallest value.
/// @param[in] high_value the largest value.
inline void check_all_coefficients(unsigned n, std::int32_t low_value, std::int32_t high_value) {
    std::vector<std::int32_t> all(2U * n, low_value);
    for (;;) {
        const std::vector<std::int32_t> low(all.begin(), all.begin() + n);
        const std::vector<std::int32_t> high(all.begin() + n, all.end());
        static_cast<void>(check_inverse(low, high));
        std::size_t position = 0;
        while (position < all.size() && all[position] == high_value) {
            all[position] = low_value;
            ++position;
        }
        if (position == all.size()) {
            break;
        }
        ++all[position];
    }
}

/// @param[in] input the bytes of a case of fuzz_dwt_int.
/// @return the output of the case.
inline std::string dwt_int_output(std::span<const std::uint8_t> input) {
    namespace format = inputfmt::dwt_int;
    const format::Input in = format::parse(input);
    if (in.every) {
        check_all_signals(3, -3, 3);
        check_all_signals(4, -1, 1);
        check_all_signals(5, -1, 1);
        check_all_coefficients(3, -2, 2);
        check_all_coefficients(4, -1, 1);
        return "all small signals reconstruct\n";
    }
    if (!in.inverse) {
        const reference122::Coefficients c = check_forward(in.values);
        return "C: " + list_text(c.low) + "\nD: " + list_text(c.high) + "\n";
    }
    const std::vector<std::int32_t> low(in.values.begin(), in.values.begin() + in.n);
    const std::vector<std::int32_t> high(in.values.begin() + in.n, in.values.end());
    const std::vector<std::int32_t> x = check_inverse(low, high);
    return "x: " + list_text(reference122::Vec(x.begin(), x.end())) + "\n";
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_DWT_INT_HPP
