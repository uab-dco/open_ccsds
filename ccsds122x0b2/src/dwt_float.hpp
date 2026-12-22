// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_DWT_FLOAT_HPP
#define CCSDS122X0B2_DWT_FLOAT_HPP

// The 9/7 Float DWT (3.3.1, 3.4.1) and the inverse path of the integer one in real numbers, in
// the software layer (C++23): the arithmetic precision is "a matter of implementation" (3.3.1.1
// NOTE 1), so the transform cannot be bit exact and
// it is not in the hardware-ready core. Everything after the DWT works on the rounded integers,
// so the conformance path is the integer DWT. Computed in `double`; checked against a model in
// `long double` within a relative tolerance (fuzz_dwt_float).
//
// The one place where the text leaves a choice that changes the coded stream is the rounding of a
// coefficient that lies exactly half way between two integers: kFloatTieRule.

#include <ccsds122x0b2/core/image_params.hpp>
#include <ccsds122x0b2/core/limits.hpp>
#include <ccsds122x0b2/core/padding.hpp>
#include <ccsds122x0b2/core/status.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace ccsds122 {

/// How a coefficient exactly half way between two integers is rounded.
enum class TieRule : std::uint8_t {
    AwayFromZero,   ///< 2.5 to 3 and -2.5 to -3
    ToEven,         ///< 2.5 to 2 and 3.5 to 4
    TowardPositive, ///< 2.5 to 3 and -2.5 to -2
};

/// @req 3.1 THE named point of the tie rule: 3.1 says that the values are
/// "rounded to the respective nearest integers" and nothing about an exact half. This rule
/// takes away from zero: it does not depend on the sign (the sign of a coefficient is coded apart
/// from its magnitude, 4.5) and it is what "round half up" gives for magnitudes.
inline constexpr TieRule kFloatTieRule = TieRule::AwayFromZero;

namespace internal {

/// @req 3.3.1.1 table 3-2: h_0 to h_4 (low-pass analysis), symmetric: h_-i = h_i.
inline constexpr std::array<double, 5> kAnalysisLowTaps = {
    0.852698679009, 0.377402855613, -0.110624404418, -0.023849465020, 0.037828455507};
/// @req 3.3.1.1 table 3-2: g_0 to g_3 (high-pass analysis), symmetric.
inline constexpr std::array<double, 4> kAnalysisHighTaps = {-0.788485616406, 0.418092273222,
                                                            0.040689417609, -0.064538882629};
/// @req 3.4.1.1 table 3-3: q_0 to q_3 (low-pass synthesis), symmetric.
inline constexpr std::array<double, 4> kSynthesisLowTaps = {0.788485616406, 0.418092273222,
                                                            -0.040689417609, -0.064538882629};
/// @req 3.4.1.1 table 3-3: p_0 to p_4 (high-pass synthesis), symmetric.
inline constexpr std::array<double, 5> kSynthesisHighTaps = {
    -0.852698679009, 0.377402855613, 0.110624404418, -0.023849465020, -0.037828455507};

/// @param[in] taps a symmetric filter given for i = 0 to size - 1.
/// @param[in] index the index i, negative or positive.
/// @return the tap of index i.
template <std::size_t N>
[[nodiscard]] constexpr double tap(const std::array<double, N> &taps,
                                   std::ptrdiff_t index) noexcept {
    return taps[static_cast<std::size_t>(index < 0 ? -index : index)];
}

/// @req 3.3.1.2 eq. 4 The symmetric extension of a signal of `length` samples.
///
/// @param[in] index an index at most 4 outside the signal.
/// @param[in] length the number of samples, at least 6.
/// @return the index of the sample that stands there.
[[nodiscard]] constexpr std::size_t mirror(std::ptrdiff_t index, std::ptrdiff_t length) noexcept {
    if (index < 0) {
        index = -index;
    }
    if (index > length - 1) {
        index = 2 * (length - 1) - index;
    }
    return static_cast<std::size_t>(index);
}

/// @req 3.4.1.2 eq. 9 The extension of the low-pass coefficients C: C_-m = C_m, C_(N-1+m) =
/// C_(N-m).
///
/// @param[in] index an index of C, at most 2 outside 0 to N - 1.
/// @param[in] n N, at least 3.
/// @return the index of the coefficient that stands there.
[[nodiscard]] constexpr std::size_t low_index(std::ptrdiff_t index, std::ptrdiff_t n) noexcept {
    if (index < 0) {
        return static_cast<std::size_t>(-index);
    }
    return static_cast<std::size_t>(index > n - 1 ? 2 * n - 1 - index : index);
}

/// @req 3.4.1.2 eq. 9 The extension of the high-pass coefficients D: D_m = D_(-m-1) and
/// D_(N-1+m) = D_(N-1-m).
///
/// @param[in] index an index of D, at most 2 outside 0 to N - 1.
/// @param[in] n N, at least 3.
/// @return the index of the coefficient that stands there.
[[nodiscard]] constexpr std::size_t high_index(std::ptrdiff_t index, std::ptrdiff_t n) noexcept {
    if (index < 0) {
        return static_cast<std::size_t>(-index - 1);
    }
    return static_cast<std::size_t>(index > n - 1 ? 2 * (n - 1) - index : index);
}

} // namespace internal

/// @req 3.3.1.2 eq. 3, 4 One level of the 1-D 9/7 Float DWT of a line of 2N samples, in place: the
/// low-pass values C_0 to C_(N-1) go to the first half and the high-pass values D_0 to D_(N-1) to
/// the second.
///
/// @param[in,out] line 2N samples, N at least 3; receives C and D.
/// @param[in,out] work at least 2N elements, unspecified on return.
inline void dwt_float_forward_line(std::span<double> line, std::span<double> work) noexcept {
    const auto length = static_cast<std::ptrdiff_t>(line.size());
    const std::ptrdiff_t n = length / 2;
    for (std::size_t i = 0; i < line.size(); ++i) {
        work[i] = line[i];
    }
    for (std::ptrdiff_t j = 0; j < n; ++j) {
        double c = 0.0;
        for (std::ptrdiff_t k = -4; k <= 4; ++k) {
            c += internal::tap(internal::kAnalysisLowTaps, k) *
                 work[internal::mirror(2 * j + k, length)];
        }
        double d = 0.0;
        for (std::ptrdiff_t k = -3; k <= 3; ++k) {
            d += internal::tap(internal::kAnalysisHighTaps, k) *
                 work[internal::mirror(2 * j + 1 + k, length)];
        }
        line[static_cast<std::size_t>(j)] = c;
        line[static_cast<std::size_t>(n + j)] = d;
    }
}

/// @req 3.4.1.2 eq. 8, 9 The inverse of dwt_float_forward_line, in place.
///
/// @param[in,out] line C_0 to C_(N-1) then D_0 to D_(N-1), N at least 3; receives the 2N samples.
/// @param[in,out] work at least 2N elements, unspecified on return.
inline void dwt_float_inverse_line(std::span<double> line, std::span<double> work) noexcept {
    const std::ptrdiff_t n = static_cast<std::ptrdiff_t>(line.size()) / 2;
    for (std::size_t i = 0; i < line.size(); ++i) {
        work[i] = line[i];
    }
    const auto c = [&work, n](std::ptrdiff_t m) noexcept {
        return work[internal::low_index(m, n)];
    };
    const auto d = [&work, n](std::ptrdiff_t m) noexcept {
        return work[static_cast<std::size_t>(n) + internal::high_index(m, n)];
    };
    for (std::ptrdiff_t j = 0; j < n; ++j) {
        double even = 0.0;
        for (std::ptrdiff_t k = -1; k <= 1; ++k) {
            even += internal::tap(internal::kSynthesisLowTaps, 2 * k) * c(j + k);
        }
        for (std::ptrdiff_t k = -2; k <= 1; ++k) {
            even += internal::tap(internal::kSynthesisHighTaps, 2 * k + 1) * d(j + k);
        }
        double odd = 0.0;
        for (std::ptrdiff_t k = -1; k <= 2; ++k) {
            odd += internal::tap(internal::kSynthesisLowTaps, 2 * k - 1) * c(j + k);
        }
        for (std::ptrdiff_t k = -2; k <= 2; ++k) {
            odd += internal::tap(internal::kSynthesisHighTaps, 2 * k) * d(j + k);
        }
        line[static_cast<std::size_t>(2 * j)] = even;
        line[static_cast<std::size_t>(2 * j + 1)] = odd;
    }
}

namespace internal {

/// Applies a 1-D transform to every row of the top-left region of an array.
///
/// @tparam Line the 1-D transform.
/// @param[in,out] data the array by rows.
/// @param[in] pitch the distance between rows.
/// @param[in] width the columns of the region.
/// @param[in] height the rows of the region.
/// @param[in,out] work at least max(width, height) elements for the transform and as many for the
/// line.
/// @param[in] transform the 1-D transform.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the geometry of a region, as everywhere
template <class Line>
void transform_rows(std::span<double> data, std::size_t pitch, std::size_t width,
                    std::size_t height, std::span<double> work, Line transform) noexcept {
    for (std::size_t row = 0; row < height; ++row) {
        transform(data.subspan(row * pitch, width), work);
    }
}

/// Applies a 1-D transform to every column of the top-left region of an array.
///
/// @tparam Line the 1-D transform.
/// @param[in,out] data the array by rows.
/// @param[in] pitch the distance between rows.
/// @param[in] width the columns of the region.
/// @param[in] height the rows of the region.
/// @param[in,out] work two lines of max(width, height) elements: the column and the transform's.
/// @param[in] transform the 1-D transform.
template <class Line>
void transform_columns(std::span<double> data, std::size_t pitch, std::size_t width,
                       std::size_t height, std::span<double> work, Line transform) noexcept {
    const std::size_t half = work.size() / 2;
    const std::span<double> column = work.subspan(0, height);
    const std::span<double> scratch = work.subspan(half, half);
    for (std::size_t x = 0; x < width; ++x) {
        for (std::size_t y = 0; y < height; ++y) {
            column[y] = data[y * pitch + x];
        }
        transform(column, scratch);
        for (std::size_t y = 0; y < height; ++y) {
            data[y * pitch + x] = column[y];
        }
    }
}
// NOLINTEND(bugprone-easily-swappable-parameters)

} // namespace internal

/// @param[in] geometry the geometry of a valid image.
/// @return the elements of work memory the 2-D float DWT needs: two lines.
[[nodiscard]] constexpr std::size_t dwt_float_work_size(const ImageGeometry &geometry) noexcept {
    return 2U * dwt_scratch_size(geometry);
}

/// @req 3.5, 3.7 The three-level 2-D Float DWT of a padded image, in place: rows then columns at
/// each level on the LL part of the previous one.
///
/// @param[in] geometry the geometry of a valid image.
/// @param[in,out] data padded_width * padded_height values by rows; receives the real coefficients.
/// @param[in,out] work dwt_float_work_size(geometry) elements, unspecified on return.
/// @return Ok; InsufficientMemory when data or work is too small.
[[nodiscard]] inline Status dwt_float_forward(const ImageGeometry &geometry, std::span<double> data,
                                              std::span<double> work) noexcept {
    if (data.size() < padded_pixel_count(geometry) || work.size() < dwt_float_work_size(geometry)) {
        return Status::InsufficientMemory;
    }
    const std::size_t half = work.size() / 2;
    for (unsigned level = 0; level < kDwtLevels; ++level) {
        const std::size_t width = geometry.padded_width >> level;
        const std::size_t height = geometry.padded_height >> level;
        internal::transform_rows(data, geometry.padded_width, width, height, work.subspan(half),
                                 dwt_float_forward_line);
        internal::transform_columns(data, geometry.padded_width, width, height, work,
                                    dwt_float_forward_line);
    }
    return Status::Ok;
}

/// @req 3.6, 3.8 The inverse of dwt_float_forward: level 3 first, columns then rows.
///
/// @param[in] geometry the geometry of a valid image.
/// @param[in,out] data padded_width * padded_height real coefficients by rows; receives the
/// padded image.
/// @param[in,out] work dwt_float_work_size(geometry) elements, unspecified on return.
/// @return Ok; InsufficientMemory when data or work is too small.
[[nodiscard]] inline Status dwt_float_inverse(const ImageGeometry &geometry, std::span<double> data,
                                              std::span<double> work) noexcept {
    if (data.size() < padded_pixel_count(geometry) || work.size() < dwt_float_work_size(geometry)) {
        return Status::InsufficientMemory;
    }
    const std::size_t half = work.size() / 2;
    for (unsigned level = kDwtLevels; level > 0; --level) {
        const std::size_t width = geometry.padded_width >> (level - 1U);
        const std::size_t height = geometry.padded_height >> (level - 1U);
        internal::transform_columns(data, geometry.padded_width, width, height, work,
                                    dwt_float_inverse_line);
        internal::transform_rows(data, geometry.padded_width, width, height, work.subspan(half),
                                 dwt_float_inverse_line);
    }
    return Status::Ok;
}

/// @req 3.1, 3.2.5 Pads an image into real numbers for the Float DWT.
///
/// @param[in] params a valid image.
/// @param[in] pixels width * height samples by rows.
/// @param[out] padded padded_width * padded_height values by rows.
/// @return Ok; InsufficientMemory when an array is too small.
[[nodiscard]] inline Status pad_image_float(const ImageParams &params,
                                            std::span<const std::int32_t> pixels,
                                            std::span<double> padded) noexcept {
    const ImageGeometry g = image_geometry(params);
    if (pixels.size() < std::uint64_t{params.width} * params.height ||
        padded.size() < padded_pixel_count(g)) {
        return Status::InsufficientMemory;
    }
    for (std::uint32_t row = 0; row < g.padded_height; ++row) {
        for (std::uint32_t column = 0; column < g.padded_width; ++column) {
            padded[std::size_t{row} * g.padded_width + column] =
                pixels[std::size_t{padded_source_index(row, params.height)} * params.width +
                       padded_source_index(column, params.width)];
        }
    }
    return Status::Ok;
}

/// @req 3.1 Rounds a real coefficient to the nearest integer; a value exactly half way is
/// rounded by `rule` (kFloatTieRule is the one in use).
///
/// @param[in] value a finite value.
/// @param[in] rule the tie rule.
/// @return the integer.
[[nodiscard]] inline double round_to_nearest(double value, TieRule rule) noexcept {
    const double down = std::floor(value);
    const double fraction = value - down;
    if (fraction < 0.5) {
        return down;
    }
    if (fraction > 0.5) {
        return down + 1.0;
    }
    switch (rule) {
    case TieRule::AwayFromZero:
        return value < 0.0 ? down : down + 1.0;
    case TieRule::ToEven:
        return std::fmod(down, 2.0) == 0.0 ? down : down + 1.0;
    default: // TieRule::TowardPositive
        break;
    }
    return down + 1.0;
}

/// @req 3.1 Rounds the coefficients of the Float DWT to the integers that the bit-plane coder
/// takes.
///
/// @param[in] real the coefficients.
/// @param[out] rounded as many 32-bit integers.
/// @param[in] rule the tie rule, kFloatTieRule unless a test asks for another.
/// @return Ok; InvalidParameter when a value is not finite or does not fit in 32 bits (the limits
/// of table 3-1 assure that valid pixels give values that fit); InsufficientMemory when rounded is
/// shorter than real.
[[nodiscard]] inline Status round_coefficients(std::span<const double> real,
                                               std::span<std::int32_t> rounded,
                                               TieRule rule = kFloatTieRule) noexcept {
    if (rounded.size() < real.size()) {
        return Status::InsufficientMemory;
    }
    for (std::size_t i = 0; i < real.size(); ++i) {
        const double value = round_to_nearest(real[i], rule);
        if (std::isnan(value) || value < -2147483648.0 || value > 2147483647.0) {
            return Status::InvalidParameter;
        }
        rounded[i] = static_cast<std::int32_t>(value);
    }
    return Status::Ok;
}

} // namespace ccsds122

#endif // CCSDS122X0B2_DWT_FLOAT_HPP
