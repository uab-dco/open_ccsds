// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_GAGGLE_CODER_HPP
#define CCSDS122X0B2_CORE_GAGGLE_CODER_HPP

// Hardware-ready core (C++17). The differential coding of a sequence of N-bit integers in gaggles
// (4.3.2), used for the quantized DC coefficients (4.3) and for the AC bit depths of the blocks
// (4.4): the first value of the sequence is sent as it is (the reference sample), the others as
// differences mapped to non-negative integers (equation 19), cut into gaggles of 16, each coded
// with one of the code options of table 4-9.

#include <ccsds122x0b2/core/bit_sink.hpp>
#include <ccsds122x0b2/core/contracts.hpp>
#include <ccsds122x0b2/core/dc_tables.hpp>
#include <ccsds122x0b2/core/limits.hpp>

#include <array>
#include <cstdint>

namespace ccsds122 {

/// @req 4.3.2.4 eq. 18, 19 Maps the difference between a value and the one before it to a
/// non-negative integer: 2 d if 0 <= d <= theta; 2 |d| - 1 if -theta <= d < 0; theta + |d|
/// otherwise, with theta = min(previous - xmin, xmax - previous).
///
/// @param[in] previous the value before, within [xmin, xmax].
/// @param[in] value the value, within [xmin, xmax].
/// @param[in] xmin the smallest value of the sequence.
/// @param[in] xmax the largest value of the sequence.
/// @return the mapped value, 0 to xmax - xmin.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the order of equation 19
[[nodiscard]] constexpr std::uint32_t map_difference(std::int32_t previous, std::int32_t value,
                                                     std::int32_t xmin,
                                                     std::int32_t xmax) noexcept {
    internal::assert_signed_in_range(previous, xmin, xmax);
    internal::assert_signed_in_range(value, xmin, xmax);
    const std::int64_t difference = std::int64_t{value} - previous;
    const std::int64_t below = std::int64_t{previous} - xmin;
    const std::int64_t above = std::int64_t{xmax} - previous;
    const std::int64_t theta = below < above ? below : above;
    const std::int64_t magnitude = difference < 0 ? -difference : difference;
    if (difference >= 0 && difference <= theta) {
        return static_cast<std::uint32_t>(2 * difference);
    }
    if (difference < 0 && magnitude <= theta) {
        return static_cast<std::uint32_t>(2 * magnitude - 1);
    }
    return static_cast<std::uint32_t>(theta + magnitude);
}
// NOLINTEND(bugprone-easily-swappable-parameters)

/// The sequence to code.
struct DifferenceParams {
    unsigned n = 2U;       ///< N, the number of bits of a value: kMinCodedBits to kMaxCodedBits
    std::int32_t xmin = 0; ///< smallest value: -2^(N-1) for DC, 0 for bit depths
    std::int32_t xmax = 0; ///< largest value: 2^(N-1) - 1 for DC, 2^N - 1 for bit depths
    bool optimum = false;  ///< optimum (true) or heuristic selection of the code option
};

/// @req 4.3.2.5 The number of mapped values of the gaggle number `gaggle` of a sequence of S
/// values. The first gaggle has 15 values (the first value is the reference sample), the others
/// 16, the last the rest (S mod 16 for S >= 16); a sequence shorter than 16 has one gaggle with
/// S - 1 values.
///
/// @param[in] count S, at least 1.
/// @param[in] first_value the number of the first value of the gaggle among the mapped values,
/// 1 for the first gaggle.
/// @param[in] is_first whether it is the first gaggle.
/// @return J, 0 only for S = 1.
[[nodiscard]] constexpr std::uint32_t gaggle_values(std::uint32_t count, std::uint32_t first_value,
                                                    bool is_first) noexcept {
    internal::assert_precondition(count >= 1U);
    internal::assert_precondition(first_value <= count);
    const std::uint32_t full = is_first ? 15U : kGaggleBlocks;
    const std::uint32_t left = count - first_value;
    return left < full ? left : full;
}

/// @req 4.3.2.11, 4.3.2.13 The code option of a gaggle of J mapped values under one of the two
/// selection methods: heuristic (table 4-10), or optimum (the fewest bits, ties to the uncoded
/// option and then to the smallest k). With J = 0 both give the uncoded option. The encoder
/// uses the method that it is told; the decoder checks that the option it reads is the one that the
/// method gives.
///
/// @param[in] mapped the mapped values of the gaggle, each below 2^N; the first J are used.
/// @param[in] j J, 0 to 16.
/// @param[in] n N, kMinCodedBits to kMaxCodedBits.
/// @param[in] optimum optimum (true) or heuristic selection.
/// @return the code parameter k or kUncodedOption.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): J and N, as in the standard
[[nodiscard]] constexpr unsigned
select_code_option(const std::array<std::uint32_t, kGaggleBlocks> &mapped, std::uint32_t j,
                   unsigned n, bool optimum) noexcept {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    internal::assert_in_range(j, 0U, kGaggleBlocks);
    internal::assert_in_range(n, kMinCodedBits, kMaxCodedBits);
    if (j == 0U) {
        return kUncodedOption;
    }
    if (!optimum) {
        std::uint64_t sum = 0U;
        for (std::uint32_t t = 0U; t < j; ++t) {
            sum += mapped[t];
        }
        return heuristic_code_option(j, n, sum);
    }
    unsigned option = kUncodedOption;
    std::uint64_t best = std::uint64_t{j} * n; // the uncoded option
    for (unsigned k = 0U; k <= 8U; ++k) {
        if (is_valid_code_parameter(n, k)) {
            std::uint64_t bits = std::uint64_t{j} * (k + 1U);
            for (std::uint32_t t = 0U; t < j; ++t) {
                bits += mapped[t] >> k;
            }
            if (bits < best) { // a tie keeps the uncoded option, then the smaller k
                best = bits;
                option = k;
            }
        }
    }
    return option;
}

namespace internal {

/// Writes z zeros and a one.
///
/// @param[in] zeros z.
/// @param[in,out] sink the sink.
template <class Sink> void write_unary(std::uint32_t zeros, Sink &sink) noexcept {
    for (std::uint32_t i = 0U; i < zeros; ++i) {
        sink.write_bits(0U, 1U);
    }
    sink.write_bits(1U, 1U);
}

} // namespace internal

/// @req 4.3.2 Codes a sequence of S values of N bits, N at least 2 (N = 1 is
/// encode_single_bits). The value of block m is `value(m)`.
///
/// Layout (figures 4-8 and 4-9): per gaggle the identifier of the code option; in the first gaggle
/// then the N-bit reference sample; then, for the uncoded option, the J values of N bits, or, for
/// the option k, the J first parts (floor(delta / 2^k) zeros and a one) followed by the J second
/// parts (the k least significant bits of delta). With S = 1 the first gaggle has no value and its
/// option is uncoded, which both selection rules give.
///
/// Selection (4.3.2.11): heuristic by table 4-10; optimum by the number of bits, ties to the
/// uncoded option and then to the smallest k (4.3.2.13).
///
/// @tparam Sink a bit sink.
/// @tparam Values a type with `std::int32_t operator()(std::uint32_t) const`, called with 0 to S
/// - 1.
/// @param[in] count S, at least 1.
/// @param[in] params N, xmin, xmax and the selection rule; every value within [xmin, xmax].
/// @param[in] value the values.
/// @param[in,out] sink receives the bits.
template <class Sink, class Values>
void encode_differences(std::uint32_t count, const DifferenceParams &params, const Values &value,
                        Sink &sink) noexcept {
    static_assert(is_bit_sink<Sink>::value, "Sink is not a bit sink");
    internal::assert_in_range(params.n, kMinCodedBits, kMaxCodedBits);
    internal::assert_precondition(count >= 1U);
    const std::uint32_t mask = (std::uint32_t{1} << params.n) - 1U;
    std::uint32_t first_value = 1U;
    bool is_first = true;
    do {
        const std::uint32_t j = gaggle_values(count, first_value, is_first);
        // The mapped values of the gaggle: delta_m for m = first_value to first_value + j - 1.
        std::array<std::uint32_t, kGaggleBlocks> mapped{};
        for (std::uint32_t t = 0U; t < j; ++t) {
            mapped[t] = map_difference(value(first_value + t - 1U), value(first_value + t),
                                       params.xmin, params.xmax);
        }
        const unsigned option = select_code_option(mapped, j, params.n, params.optimum);
        const CodeWord id = code_option_id(params.n, option);
        sink.write_bits(id.bits, id.length);
        if (is_first) {
            sink.write_bits(static_cast<std::uint32_t>(value(0U)) & mask, params.n);
        }
        if (option == kUncodedOption) {
            for (std::uint32_t t = 0U; t < j; ++t) {
                sink.write_bits(mapped[t], params.n);
            }
        } else {
            for (std::uint32_t t = 0U; t < j; ++t) {
                internal::write_unary(mapped[t] >> option, sink);
            }
            for (std::uint32_t t = 0U; t < j && option > 0U; ++t) {
                sink.write_bits(mapped[t] & ((std::uint32_t{1} << option) - 1U), option);
            }
        }
        first_value += j;
        is_first = false;
    } while (first_value < count);
}

/// @req 4.3.2.2 Codes a sequence whose values are one bit each (N = 1): the bits, concatenated.
///
/// @tparam Sink a bit sink.
/// @tparam Values as in encode_differences.
/// @param[in] count S, at least 1.
/// @param[in] value the values; the least significant bit of each is sent (a quantized DC
/// coefficient of one bit is 0 or -1, a bit depth is 0 or 1).
/// @param[in,out] sink receives the bits.
template <class Sink, class Values>
void encode_single_bits(std::uint32_t count, const Values &value, Sink &sink) noexcept {
    static_assert(is_bit_sink<Sink>::value, "Sink is not a bit sink");
    for (std::uint32_t m = 0U; m < count; ++m) {
        sink.write_bits(static_cast<std::uint32_t>(value(m)) & 1U, 1U);
    }
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_GAGGLE_CODER_HPP
