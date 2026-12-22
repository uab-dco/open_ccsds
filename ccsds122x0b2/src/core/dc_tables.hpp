// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_DC_TABLES_HPP
#define CCSDS122X0B2_CORE_DC_TABLES_HPP

// Hardware-ready core (C++17). Tables 4-8, 4-9 and 4-10 of the standard: the quantization of the
// DC coefficients, the identifiers of the code options of a gaggle, and the heuristic rule that
// selects one. They serve the coding of the quantized DC coefficients (4.3) and of the AC bit
// depths (4.4).

#include <ccsds122x0b2/core/code_word.hpp>
#include <ccsds122x0b2/core/contracts.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace ccsds122 {

/// Smallest N for which gaggles are coded (N = 1 sends the bits as they are, 4.3.2.2).
inline constexpr unsigned kMinCodedBits = 2U;
/// @req 4.3.2.1 note Largest N: table 4-8 limits the number of bits of a quantized DC to 10.
inline constexpr unsigned kMaxCodedBits = 10U;
/// The option "uncoded" of a gaggle, in place of a parameter k (which is 0 to 8).
inline constexpr unsigned kUncodedOption = 15U;

/// @req 4.3.1.2 table 4-8 The quantization parameter q' of the DC coefficients of a segment.
///
/// @param[in] bit_depth_dc BitDepthDC, 1 to 32.
/// @param[in] bit_depth_ac BitDepthAC, 0 to 31.
/// @return q': 0 when BitDepthDC <= 3; BitDepthDC - 3 when BitDepthDC - (1 + floor(BitDepthAC/2))
/// <= 1; BitDepthDC - 10 when that difference is above 10; otherwise 1 + floor(BitDepthAC/2). The
/// rows are mutually exclusive.
[[nodiscard]] constexpr unsigned dc_quantization_prime(unsigned bit_depth_dc,
                                                       unsigned bit_depth_ac) noexcept {
    internal::assert_in_range(bit_depth_dc, 1U, 32U);
    internal::assert_in_range(bit_depth_ac, 0U, 31U);
    if (bit_depth_dc <= 3U) {
        return 0U;
    }
    const unsigned half = 1U + bit_depth_ac / 2U;
    if (bit_depth_dc <= half + 1U) { // BitDepthDC - half <= 1, also when the difference is negative
        return bit_depth_dc - 3U;
    }
    if (bit_depth_dc > half + 10U) {
        return bit_depth_dc - 10U;
    }
    return half;
}

/// @req 4.3.2.7 table 4-9 The number of bits of the identifier of a code option.
///
/// @param[in] n the number of bits N of the values, kMinCodedBits to kMaxCodedBits.
/// @return 1 for N = 2, 2 for N = 3 and 4, 3 for N = 5 to 8, 4 for N = 9 and 10.
[[nodiscard]] constexpr unsigned option_id_length(unsigned n) noexcept {
    internal::assert_in_range(n, kMinCodedBits, kMaxCodedBits);
    if (n == 2U) {
        return 1U;
    }
    if (n <= 4U) {
        return 2U;
    }
    return n <= 8U ? 3U : 4U;
}

/// @req 4.3.2.7 table 4-9 Whether a code parameter k exists for N.
///
/// @param[in] n the number of bits N of the values, kMinCodedBits to kMaxCodedBits.
/// @param[in] k a code parameter, 0 to 15.
/// @return true when table 4-9 has a code option k in the column of N (k = 0 for N = 2; 0 to 2 for
/// N = 3 and 4; 0 to 6 for N = 5 to 8; 0 to 8 for N = 9 and 10).
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): N and k are conventional
[[nodiscard]] constexpr bool is_valid_code_parameter(unsigned n, unsigned k) noexcept {
    const unsigned length = option_id_length(n);
    return k <= (length == 1U ? 0U : (length == 2U ? 2U : (length == 3U ? 6U : 8U)));
}

namespace internal {

/// Table 4-9, one column per row group of N and one row per code parameter k = 0 to 8, then the
/// uncoded option; a null word stands for the dash of the table.
inline constexpr std::array<std::array<CodeWord, 10>, 4> kOptionIds = {{
    // N = 2
    {{code_word("0"), CodeWord{}, CodeWord{}, CodeWord{}, CodeWord{}, CodeWord{}, CodeWord{},
      CodeWord{}, CodeWord{}, code_word("1")}},
    // 2 < N <= 4
    {{code_word("00"), code_word("01"), code_word("10"), CodeWord{}, CodeWord{}, CodeWord{},
      CodeWord{}, CodeWord{}, CodeWord{}, code_word("11")}},
    // 4 < N <= 8
    {{code_word("000"), code_word("001"), code_word("010"), code_word("011"), code_word("100"),
      code_word("101"), code_word("110"), CodeWord{}, CodeWord{}, code_word("111")}},
    // 8 < N <= 10
    {{code_word("0000"), code_word("0001"), code_word("0010"), code_word("0011"), code_word("0100"),
      code_word("0101"), code_word("0110"), code_word("0111"), code_word("1000"),
      code_word("1111")}},
}};

} // namespace internal

/// @req 4.3.2.7 table 4-9 The identifier of a code option.
///
/// @param[in] n the number of bits N of the values, kMinCodedBits to kMaxCodedBits.
/// @param[in] option a code parameter k for which is_valid_code_parameter(n, k) holds, or
/// kUncodedOption.
/// @return the identifier.
[[nodiscard]] constexpr CodeWord code_option_id(unsigned n, unsigned option) noexcept {
    internal::assert_one_of(option == kUncodedOption, is_valid_code_parameter(n, option));
    const unsigned column = option_id_length(n) - 1U;
    return internal::kOptionIds[column][option == kUncodedOption ? 9U : option];
}

/// @req 4.3.2.11 b) table 4-10, eq. 20 The heuristic selection of the code option of a gaggle.
///
/// @param[in] j the number of mapped values in the gaggle, 1 to 16 (15 in the first gaggle of a
/// segment, 16, or S mod 16 in the last).
/// @param[in] n the number of bits N of the values, kMinCodedBits to kMaxCodedBits.
/// @param[in] delta_sum the sum of the mapped values of the gaggle (the delta of equation 20),
/// at most j * (2^n - 1).
/// @return kUncodedOption when 64 delta >= 23 J 2^N; else 0 when 207 J > 128 delta; else N - 2
/// when J 2^(N+5) <= 128 delta + 49 J; otherwise the largest k <= N - 2 with
/// J 2^(k+7) <= 128 delta + 49 J.
[[nodiscard]] constexpr unsigned heuristic_code_option(unsigned j, unsigned n,
                                                       std::uint64_t delta_sum) noexcept {
    internal::assert_in_range(j, 1U, 16U);
    internal::assert_in_range(n, kMinCodedBits, kMaxCodedBits);
    internal::assert_precondition(delta_sum <= std::uint64_t{j} * ((std::uint64_t{1} << n) - 1U));
    const std::uint64_t count = j;
    const std::uint64_t range = std::uint64_t{1} << n;
    if (std::uint64_t{64} * delta_sum >= std::uint64_t{23} * count * range) {
        return kUncodedOption;
    }
    if (std::uint64_t{207} * count > std::uint64_t{128} * delta_sum) {
        return 0U;
    }
    const std::uint64_t bound = std::uint64_t{128} * delta_sum + std::uint64_t{49} * count;
    if (count * (range << 5U) <= bound) {
        return n - 2U;
    }
    // The largest k with J 2^(k+7) <= bound, that is 2^k <= floor(floor(bound / J) / 128). The
    // earlier rows leave 207 J <= 128 delta, so bound >= 256 J and k = 0 always qualifies; and
    // k = N - 2 does not qualify (the row before), so k is below N - 2.
    std::uint64_t quotient = bound / count / 128U;
    unsigned k = 0U;
    while (quotient > 1U) {
        quotient /= 2U;
        ++k;
    }
    return k;
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_DC_TABLES_HPP
