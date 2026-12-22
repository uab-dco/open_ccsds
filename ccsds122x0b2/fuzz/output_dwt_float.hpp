// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// The output that fuzz_dwt_float defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): the 9/7 Float DWT of the library (double,
// src/dwt_float.hpp) against the model in long double of reference/dwt.hpp. The float transform
// cannot be bit exact, so every comparison is a tolerance: a relative 1e-9 of the largest
// magnitude of the data, far above the rounding of double (1e-14) and far below the effect of
// one least significant bit. Input format: format_dwt_float.hpp.
//
// Properties: one line, a whole frame (padding, three levels) and the inverse equal the model
// within the tolerance and invert each other within it; the rounding of coefficients equals the
// model away from values half way (where the double and the long double may differ by
// the rounding of their sums) and, on values exactly half way, every tie rule equals the model's
// rule of the same name; the tie rule in use is the one that the model takes; values
// that are not finite or do not fit in 32 bits are refused.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_DWT_FLOAT_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_DWT_FLOAT_HPP

#include <ccsds122x0b2/dwt_float.hpp>

#include "format_dwt_float.hpp"
#include "reference/dwt.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

namespace dwt_float_detail {

/// @param[in] in a case.
/// @param[in] count the number of samples.
/// @param[in] scale the largest magnitude.
/// @return samples of the pattern, integers within +-scale.
inline std::vector<std::int32_t> samples(const inputfmt::dwt_float::Input &in, std::size_t count,
                                         std::int64_t scale) {
    Seeded seeded(in.seed);
    std::vector<std::int32_t> out(count);
    for (std::size_t i = 0; i < count; ++i) {
        std::int64_t v = 0;
        switch (in.pattern) {
        case 0:
            v = static_cast<std::int64_t>(seeded.next() %
                                          static_cast<std::uint64_t>(2 * scale + 1)) -
                scale;
            break;
        case 1:
            v = static_cast<std::int64_t>(i * 37U % static_cast<std::size_t>(2 * scale + 1)) -
                scale;
            break;
        case 2:
            v = (i % 2 == 0) ? scale : -scale;
            break;
        default:
            v = scale / 3;
            break;
        }
        out[i] = static_cast<std::int32_t>(v);
    }
    return out;
}

/// @param[in] a a value.
/// @param[in] b another.
/// @param[in] scale the largest magnitude of the data.
/// @return whether they agree within 1e-9 of the scale.
inline bool close(double a, long double b, double scale) {
    return std::fabs(static_cast<long double>(a) - b) <=
           1e-9L * (static_cast<long double>(scale) + 1.0L);
}

inline void check_line(const inputfmt::dwt_float::Input &in) {
    const std::size_t n = 3U + in.a % 30U;
    const std::int64_t scale = std::int64_t{1} << (1U + in.b % 26U);
    const std::vector<std::int32_t> x = samples(in, 2 * n, scale);
    std::vector<reference::Real> model(x.begin(), x.end());
    const std::vector<reference::Real> forward = reference::float_forward_1d(model);
    std::vector<double> line(x.begin(), x.end());
    std::vector<double> work(line.size());
    ccsds122::dwt_float_forward_line(line, work);
    for (std::size_t i = 0; i < line.size(); ++i) {
        require(close(line[i], forward[i], static_cast<double>(scale)));
    }
    const std::vector<reference::Real> back = reference::float_inverse_1d(forward);
    ccsds122::dwt_float_inverse_line(line, work);
    for (std::size_t i = 0; i < line.size(); ++i) {
        require(close(line[i], back[i], static_cast<double>(scale)));
        require(close(line[i], static_cast<reference::Real>(x[i]), static_cast<double>(scale)));
    }
}

inline void check_frame(const inputfmt::dwt_float::Input &in) {
    ccsds122::ImageParams params;
    params.width = 17U + in.a % 40U;
    params.height = 17U + in.b % 40U;
    params.bit_depth = 12;
    params.integer_dwt = false;
    const ccsds122::ImageGeometry g = ccsds122::image_geometry(params);
    const std::vector<std::int32_t> pixels =
        samples(in, std::size_t{params.width} * params.height, 2047);
    std::vector<double> real(ccsds122::padded_pixel_count(g));
    std::vector<double> work(ccsds122::dwt_float_work_size(g));
    require(ccsds122::pad_image_float(params, pixels, real) == ccsds122::Status::Ok);
    const std::vector<double> padded = real;
    require(ccsds122::dwt_float_forward(g, real, work) == ccsds122::Status::Ok);
    // The model: the integer padding, then the three levels with the 1-D transform of the model.
    reference::Grid<reference::Int> image(params.height, params.width);
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        image.v[i] = pixels[i];
    }
    const reference::Grid<reference::Int> model_padded = reference::pad_image(image);
    reference::Grid<reference::Real> model(model_padded.rows, model_padded.cols);
    for (std::size_t i = 0; i < model.v.size(); ++i) {
        model.v[i] = static_cast<reference::Real>(model_padded.v[i]);
        require(padded[i] == static_cast<double>(model_padded.v[i]));
    }
    reference::forward_3_levels(model, reference::float_forward_1d);
    for (std::size_t i = 0; i < real.size(); ++i) {
        require(close(real[i], model.v[i], 2047.0));
    }
    // Rounding: equal to the model, except where the value is nearly half way.
    std::vector<std::int32_t> rounded(real.size());
    require(ccsds122::round_coefficients(real, rounded) == ccsds122::Status::Ok);
    for (std::size_t i = 0; i < real.size(); ++i) {
        const double fraction = std::fabs(real[i] - std::floor(real[i]) - 0.5);
        if (fraction > 1e-6) {
            require(rounded[i] ==
                    reference::round_to_integer(model.v[i], reference::TieRule::AwayFromZero));
        }
    }
    require(ccsds122::dwt_float_inverse(g, real, work) == ccsds122::Status::Ok);
    for (std::size_t i = 0; i < real.size(); ++i) {
        require(close(real[i], static_cast<reference::Real>(padded[i]), 2047.0));
    }
}

inline void check_ties() {
    using Ours = ccsds122::TieRule;
    using Model = reference::TieRule;
    static_assert(ccsds122::kFloatTieRule == Ours::AwayFromZero);
    const std::vector<std::pair<Ours, Model>> rules = {
        {Ours::AwayFromZero, Model::AwayFromZero},
        {Ours::ToEven, Model::ToEven},
        {Ours::TowardPositive, Model::TowardPositive}};
    for (const auto &[ours, model] : rules) {
        for (int k = -9; k <= 9; ++k) {
            for (const double offset : {0.0, 0.5, 0.25, 0.75, 0.4999999, 0.5000001}) {
                const double v = k + offset;
                require(static_cast<reference::Int>(ccsds122::round_to_nearest(v, ours)) ==
                        reference::round_to_integer(static_cast<reference::Real>(v), model));
            }
        }
    }
}

inline void check_refusals() {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();
    std::vector<std::int32_t> out(2);
    for (const double bad : {nan, infinity, -infinity, 2147483648.0, -2147483649.0, 4e18}) {
        const std::vector<double> in = {1.0, bad};
        require(ccsds122::round_coefficients(in, out) == ccsds122::Status::InvalidParameter);
    }
    const std::vector<double> edge = {2147483647.0, -2147483648.0};
    require(ccsds122::round_coefficients(edge, out) == ccsds122::Status::Ok &&
            out[0] == INT32_MAX && out[1] == INT32_MIN);
    std::vector<std::int32_t> small(1);
    require(ccsds122::round_coefficients(edge, small) == ccsds122::Status::InsufficientMemory);
    // Arrays that are too small for the frame.
    ccsds122::ImageParams params;
    params.width = 17;
    params.height = 17;
    params.bit_depth = 8;
    params.integer_dwt = false;
    const ccsds122::ImageGeometry g = ccsds122::image_geometry(params);
    std::vector<double> data(ccsds122::padded_pixel_count(g));
    std::vector<double> work(ccsds122::dwt_float_work_size(g));
    const std::span<double> short_data(data.data(), data.size() - 1);
    const std::span<double> short_work(work.data(), work.size() - 1);
    require(ccsds122::dwt_float_forward(g, short_data, work) ==
            ccsds122::Status::InsufficientMemory);
    require(ccsds122::dwt_float_forward(g, data, short_work) ==
            ccsds122::Status::InsufficientMemory);
    require(ccsds122::dwt_float_inverse(g, short_data, work) ==
            ccsds122::Status::InsufficientMemory);
    require(ccsds122::dwt_float_inverse(g, data, short_work) ==
            ccsds122::Status::InsufficientMemory);
    const std::vector<std::int32_t> pixels(17 * 17, 5);
    require(ccsds122::pad_image_float(params, std::span<const std::int32_t>(pixels).first(288),
                                      data) == ccsds122::Status::InsufficientMemory);
    require(ccsds122::pad_image_float(params, pixels, short_data) ==
            ccsds122::Status::InsufficientMemory);
}

} // namespace dwt_float_detail

/// @param[in] input the bytes of a case of fuzz_dwt_float.
/// @return the output of the case.
inline std::string dwt_float_output(std::span<const std::uint8_t> input) {
    const inputfmt::dwt_float::Input in = inputfmt::dwt_float::parse(input);
    switch (in.kind) {
    case 0:
        dwt_float_detail::check_line(in);
        break;
    case 1:
        dwt_float_detail::check_frame(in);
        break;
    case 2:
        dwt_float_detail::check_ties();
        break;
    default:
        dwt_float_detail::check_refusals();
        break;
    }
    return "within tolerance\n";
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_DWT_FLOAT_HPP
