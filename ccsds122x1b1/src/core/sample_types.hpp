// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_SAMPLE_TYPES_HPP
#define CCSDS122X1B1_CORE_SAMPLE_TYPES_HPP

// Hardware-ready core (C++17). The integer types that hold the samples of the transform stages.

#include <cassert>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace ccsds122x1 {

/// The types that hold a sample of the transformed image T: 32 bits when the transform output is
/// known to fit (n + U up to 29 for the IWT), 64 bits otherwise (n + U up to 31 gives T of 33
/// bits).
template <typename Sample>
inline constexpr bool is_transform_sample =
    std::is_same_v<Sample, std::int32_t> || std::is_same_v<Sample, std::int64_t>;

/// @param[in] exponent 0 to 62.
/// @return 2^exponent as a signed integer.
[[nodiscard]] constexpr std::int64_t power_of_two(unsigned exponent) noexcept {
    return static_cast<std::int64_t>(std::uint64_t{1} << exponent);
}

namespace internal {

/// Asserts that a value fits a sample type.
///
/// @tparam Sample int32_t or int64_t.
/// @param[in] value the value; must be in the range of Sample.
template <typename Sample>
constexpr void assert_fits_sample([[maybe_unused]] std::int64_t value) noexcept {
    static_assert(is_transform_sample<Sample>);
    assert(value >= static_cast<std::int64_t>(std::numeric_limits<Sample>::min()) &&
           value <= static_cast<std::int64_t>(std::numeric_limits<Sample>::max()));
}

} // namespace internal

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_SAMPLE_TYPES_HPP
