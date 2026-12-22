// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_IWT_1D_HPP
#define CCSDS122X1B1_CORE_IWT_1D_HPP

// Hardware-ready core (C++17). The one-dimensional integer wavelet transform of 4.4: the
// single-level decomposition (equations 18 to 23) and its inverse (equations 24 to 26), and the
// five-level decomposition (equation 27) and its inverse, for a sequence of N samples, N from 1 to
// 2^16 (the number of bands NZ).
//
// The sequence is transformed in place. The single-level result is the concatenation L, H of
// the two outputs (L first, so that the next level works on a prefix of the same array). The
// five-level result is L5, H5, H4, H3, H2, H1 (equation 27), the order of the transformed bands.
// The interleaved lifting runs in place; putting L and H in two runs needs floor(N / 2) samples of
// scratch memory from the caller.
//
// Every value of every level is held in a Sample (int32_t or int64_t) and is asserted to fit
// it. The transform of samples of n + U bits needs n + U + 2 bits (G120.3 table 5-1, informative),
// so int32_t is enough up to n + U = 29 and int64_t covers the whole range.

#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/contracts.hpp>
#include <ccsds122x1b1/core/limits.hpp>
#include <ccsds122x1b1/core/rounding.hpp>
#include <ccsds122x1b1/core/sample_types.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>

namespace ccsds122x1 {

/// @param[in] length N, the number of samples of a sequence, 1 to 2^16.
/// @return the number of samples of scratch memory that every function of this file needs.
[[nodiscard]] constexpr std::size_t iwt_scratch_size(std::size_t length) noexcept {
    return length / 2U;
}

namespace internal {

/// Asserts the length of a sequence.
///
/// @param[in] length N; must be 1 to 2^16.
constexpr void assert_iwt_length([[maybe_unused]] std::size_t length) noexcept {
    assert(length >= 1U && length <= kMaxBands);
}

/// Stores an intermediate result.
///
/// @tparam Sample the sample type.
/// @param[in] value the value; must fit Sample.
/// @return the value as a Sample.
template <typename Sample> [[nodiscard]] constexpr Sample as_sample(std::int64_t value) noexcept {
    assert_fits_sample<Sample>(value);
    return static_cast<Sample>(value);
}

/// @param[in] value a value.
/// @return floor(value / 2).
[[nodiscard]] constexpr std::int64_t half_floor(std::int64_t value) noexcept {
    return floor_shift_right(value, 1U);
}

/// Equation 22 for the first coefficient that has two even neighbors.
///
/// @param[in] odd x(2k+1).
/// @param[in] before x(2k).
/// @param[in] after x(2k+2).
/// @return h(k).
[[nodiscard]] constexpr std::int64_t high_pass(std::int64_t odd, std::int64_t before,
                                               std::int64_t after) noexcept {
    return odd - half_floor(before + after);
}

/// Equation 23 for an interior coefficient.
///
/// @param[in] even x(2k).
/// @param[in] high_before h(k-1).
/// @param[in] high_at h(k).
/// @return l(k).
[[nodiscard]] constexpr std::int64_t low_pass(std::int64_t even, std::int64_t high_before,
                                              std::int64_t high_at) noexcept {
    return even + floor_shift_right(high_before + high_at + 2, 2U);
}

/// Equation 23 for the coefficients with only one high-pass neighbor (k = 0, or k = p - 1 with
/// N odd).
///
/// @param[in] even x(2k).
/// @param[in] high the one neighbor, h(0) or h(p-2).
/// @return l(k).
[[nodiscard]] constexpr std::int64_t low_pass_edge(std::int64_t even, std::int64_t high) noexcept {
    return even + half_floor(high + 1);
}

/// @param[in] index k of l(k) of a sequence with p low-pass coefficients.
/// @param[in] low_count p.
/// @param[in] length N.
/// @return whether l(k) is one of the two edge cases of equation 23 (and equation 25).
[[nodiscard]] constexpr bool is_low_edge(std::size_t index, std::size_t low_count,
                                         std::size_t length) noexcept {
    return index == 0U || (index + 1U == low_count && (length % 2U) == 1U);
}

/// @param[in] index k of l(k).
/// @return the index of the one high-pass neighbor of an edge l(k): 0 for k = 0, else k - 1.
[[nodiscard]] constexpr std::size_t low_edge_neighbor(std::size_t index) noexcept {
    return index == 0U ? 0U : index - 1U;
}

} // namespace internal

/// The single-level decomposition of one sequence, in place.
///
/// @req 4.4.3.1 Equations 18 to 23.
/// @tparam Sample int32_t or int64_t.
/// @param[in,out] data X on entry (N = data.size() samples, 1 to 2^16); L then H on return
///                (p = ceil(N / 2) then q = floor(N / 2) samples). Nothing changes for N = 1
///                (equation 21).
/// @param[out] scratch at least iwt_scratch_size(N) samples; the content is lost.
template <typename Sample>
inline void iwt_forward_single(ArrayView<Sample> data, ArrayView<Sample> scratch) noexcept {
    static_assert(is_transform_sample<Sample>);
    const std::size_t length = data.size();
    internal::assert_iwt_length(length);
    internal::assert_capacity(scratch.size(), iwt_scratch_size(length));
    if (length == 1U) {
        return;
    }
    const std::size_t high_count = length / 2U;
    const std::size_t low_count = length - high_count;
    // Equation 22: h(k) replaces x(2k+1). The even samples are still the input.
    for (std::size_t k = 0; k < high_count; ++k) {
        const std::int64_t odd = data[(2U * k) + 1U];
        const std::int64_t before = data[2U * k];
        const bool last_of_even = (k + 1U == high_count) && (length % 2U) == 0U;
        const std::int64_t high =
            last_of_even ? odd - before : internal::high_pass(odd, before, data[(2U * k) + 2U]);
        data[(2U * k) + 1U] = internal::as_sample<Sample>(high);
    }
    // Equation 23: l(k) replaces x(2k). The odd positions hold h.
    for (std::size_t k = 0; k < low_count; ++k) {
        const std::int64_t even = data[2U * k];
        const bool edge = internal::is_low_edge(k, low_count, length);
        const std::int64_t low =
            edge ? internal::low_pass_edge(even, data[(2U * internal::low_edge_neighbor(k)) + 1U])
                 : internal::low_pass(even, data[(2U * (k - 1U)) + 1U], data[(2U * k) + 1U]);
        data[2U * k] = internal::as_sample<Sample>(low);
    }
    // From the interleaved order l0 h0 l1 h1 ... to L then H.
    for (std::size_t k = 0; k < high_count; ++k) {
        scratch[k] = data[(2U * k) + 1U];
    }
    for (std::size_t k = 0; k < low_count; ++k) {
        data[k] = data[2U * k];
    }
    for (std::size_t k = 0; k < high_count; ++k) {
        data[low_count + k] = scratch[k];
    }
}

/// The inverse of the single-level decomposition of one sequence, in place.
///
/// @req 4.4.3.2 Equations 24 to 26.
/// @tparam Sample int32_t or int64_t.
/// @param[in,out] data L then H on entry (N = data.size() samples, 1 to 2^16, p = ceil(N / 2)
///                then q = floor(N / 2)); X on return.
/// @param[out] scratch at least iwt_scratch_size(N) samples; the content is lost.
template <typename Sample>
inline void iwt_inverse_single(ArrayView<Sample> data, ArrayView<Sample> scratch) noexcept {
    static_assert(is_transform_sample<Sample>);
    const std::size_t length = data.size();
    internal::assert_iwt_length(length);
    internal::assert_capacity(scratch.size(), iwt_scratch_size(length));
    if (length == 1U) { // equation 24
        return;
    }
    const std::size_t high_count = length / 2U;
    const std::size_t low_count = length - high_count;
    // From L then H to the interleaved order l0 h0 l1 h1 ...
    for (std::size_t k = 0; k < high_count; ++k) {
        scratch[k] = data[low_count + k];
    }
    for (std::size_t k = low_count; k > 0U; --k) {
        data[2U * (k - 1U)] = data[k - 1U];
    }
    for (std::size_t k = 0; k < high_count; ++k) {
        data[(2U * k) + 1U] = scratch[k];
    }
    // Equation 25: x(2k) replaces l(k). The odd positions hold h.
    for (std::size_t k = 0; k < low_count; ++k) {
        const std::int64_t low = data[2U * k];
        const bool edge = internal::is_low_edge(k, low_count, length);
        const std::int64_t neighbor = data[(2U * internal::low_edge_neighbor(k)) + 1U];
        const std::int64_t before =
            edge ? 0 : static_cast<std::int64_t>(data[(2U * (k - 1U)) + 1U]);
        const std::int64_t at = edge ? 0 : static_cast<std::int64_t>(data[(2U * k) + 1U]);
        const std::int64_t even = edge ? low - internal::half_floor(neighbor + 1)
                                       : low - floor_shift_right(before + at + 2, 2U);
        data[2U * k] = internal::as_sample<Sample>(even);
    }
    // Equation 26: x(2k+1) replaces h(k). The even positions hold x.
    for (std::size_t k = 0; k < high_count; ++k) {
        const std::int64_t high = data[(2U * k) + 1U];
        const bool last_of_even = (k + 1U == high_count) && (length % 2U) == 0U;
        const std::int64_t before = data[2U * k];
        const std::int64_t odd = last_of_even
                                     ? high + before
                                     : high + internal::half_floor(before + data[(2U * k) + 2U]);
        data[(2U * k) + 1U] = internal::as_sample<Sample>(odd);
    }
}

/// The five-level decomposition of one sequence, in place.
///
/// @req 4.4.4.1 Equation 27.
/// @tparam Sample int32_t or int64_t.
/// @param[in,out] data X on entry (N samples, 1 to 2^16); L5, H5, H4, H3, H2, H1 on return. Levels
///                that meet a sequence of length 1 change nothing (equation 21).
/// @param[out] scratch at least iwt_scratch_size(N) samples; the content is lost.
template <typename Sample>
inline void iwt_forward_five(ArrayView<Sample> data, ArrayView<Sample> scratch) noexcept {
    static_assert(is_transform_sample<Sample>);
    internal::assert_iwt_length(data.size());
    std::size_t length = data.size();
    for (unsigned level = 1U; level <= kIwtLevels; ++level) {
        iwt_forward_single(ArrayView<Sample>(data.data(), length), scratch);
        length = (length + 1U) / 2U; // p, the length of L
    }
}

/// The inverse of the five-level decomposition of one sequence, in place.
///
/// @req 4.4.4.2 The single-level decompositions are inverted in the reverse order.
/// @tparam Sample int32_t or int64_t.
/// @param[in,out] data L5, H5, H4, H3, H2, H1 on entry (N samples, 1 to 2^16); X on return.
/// @param[out] scratch at least iwt_scratch_size(N) samples; the content is lost.
template <typename Sample>
inline void iwt_inverse_five(ArrayView<Sample> data, ArrayView<Sample> scratch) noexcept {
    static_assert(is_transform_sample<Sample>);
    internal::assert_iwt_length(data.size());
    std::array<std::size_t, kIwtLevels> lengths{};
    std::size_t length = data.size();
    for (unsigned level = 0U; level < kIwtLevels; ++level) {
        lengths[level] = length; // the input of level + 1
        length = (length + 1U) / 2U;
    }
    for (unsigned level = kIwtLevels; level > 0U; --level) {
        iwt_inverse_single(ArrayView<Sample>(data.data(), lengths[level - 1U]), scratch);
    }
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_IWT_1D_HPP
