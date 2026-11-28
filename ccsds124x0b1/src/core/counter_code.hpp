// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_COUNTER_CODE_HPP
#define CCSDS124X0B1_CORE_COUNTER_CODE_HPP

// Hardware-ready core (C++17). The counter encoding function COUNT(A) of 5.2.2, in both
// directions.
//
// Table 5-1, with L = floor(log2(A - 2)) + 1, the number of bits of A - 2:
//   A = 1          '0'
//   2 to 33        '110' then BIT_5(A - 2)
//   34 and above   '111' then BIT_E(A - 2), E = 2 L - 6 (equation 9)
// BIT_E(A - 2) is L - 6 zeros followed by the L bits of A - 2, whose first bit is '1'. So after
// '111' the number of zeros, z, gives L = z + 6. A - 2 is at most 65533, so L is 6 to 16, z is 0
// to 10, and a codeword has 1, 8 or 9 to 29 bits.
//
// No codeword starts with '10'. RLE (5.2.3) ends with '10' where another codeword could start, so
// the reader recognizes those two bits too.

#include <ccsds124x0b1/core/bit_ops.hpp>
#include <ccsds124x0b1/core/contracts.hpp>
#include <ccsds124x0b1/core/limits.hpp>
#include <ccsds124x0b1/core/status.hpp>
#include <ccsds124x0b1/core/stream_interface.hpp>

#include <cstdint>

namespace ccsds124 {

/// A codeword of up to 32 bits.
struct CountCodeword {
    std::uint32_t bits = 0U; ///< the codeword, its first transmitted bit most significant
    unsigned length = 0U;    ///< number of bits
};

/// What read_count() gives for the two bits '10', which are not a codeword of COUNT.
inline constexpr std::uint32_t kRunTerminator = 0U;

namespace internal {

inline constexpr std::uint32_t kLargestShortCount = 33U; ///< table 5-1, second row
inline constexpr unsigned kShortCountValueBits = 5U;     ///< BIT_5
inline constexpr unsigned kPrefixBits = 3U;              ///< '110' and '111'
inline constexpr std::uint32_t kShortCountPrefix = 0x6U; ///< '110'
inline constexpr std::uint32_t kLongCountPrefix = 0x7U;  ///< '111'
inline constexpr unsigned kSmallestLongWidth = 6U;       ///< L of A = 34
inline constexpr unsigned kMostLongZeros = 10U;          ///< z of the largest A

/// @req 5.2.2 Reads the rest of a codeword that starts with '111'.
///
/// @param[in,out] source the stream, just after '111'.
/// @param[out] value A; meaningful only with Status::Ok.
/// @return Status::Ok, Status::TruncatedData, or Status::InvalidCodedData for more than 10 zeros
///         or a value above 65535.
template <typename Source>
[[nodiscard]] Status read_long_count(Source &source, std::uint32_t &value) noexcept {
    constexpr unsigned kWindow = kMostLongZeros + 1U;
    const std::uint32_t window = source.peek_bits(kWindow);
    if (window == 0U) {
        source.skip_bits(kWindow);
        // Bits past the end read as zero: a stream that ends here is truncated, not invalid.
        return source.overrun() ? Status::TruncatedData : Status::InvalidCodedData;
    }
    const unsigned zeros = kWindow - bit_width(window);
    source.skip_bits(zeros);
    const unsigned width = zeros + kSmallestLongWidth;
    const std::uint32_t reduced = source.peek_bits(width);
    source.skip_bits(width);
    // Bits past the end read as zero, so for a stream that ends inside the field `reduced` is the
    // smallest value that more bits could give. If that is too large, no more bits help: this is
    // looked at first.
    if (reduced > kMaxCountValue - 2U) {
        return Status::InvalidCodedData;
    }
    if (source.overrun()) {
        return Status::TruncatedData;
    }
    value = reduced + 2U;
    return Status::Ok;
}

} // namespace internal

/// @req 5.2.2 The codeword of COUNT(A), table 5-1 and equation 9.
///
/// @param[in] value A, 1 to kMaxCountValue.
/// @return the codeword, 1 to 29 bits.
[[nodiscard]] constexpr CountCodeword count_codeword(std::uint32_t value) noexcept {
    internal::assert_precondition(value >= 1U);
    internal::assert_precondition(value <= kMaxCountValue);
    CountCodeword codeword;
    if (value == 1U) {
        codeword.bits = 0U;
        codeword.length = 1U;
    } else if (value <= internal::kLargestShortCount) {
        codeword.bits =
            (internal::kShortCountPrefix << internal::kShortCountValueBits) | (value - 2U);
        codeword.length = internal::kPrefixBits + internal::kShortCountValueBits;
    } else {
        const unsigned width = bit_width(value - 2U); // floor(log2(A - 2)) + 1
        const unsigned field_bits = 2U * width - 6U;  // E, equation 9
        codeword.bits = (internal::kLongCountPrefix << field_bits) | (value - 2U);
        codeword.length = internal::kPrefixBits + field_bits;
    }
    return codeword;
}

/// @req 5.2.2 Writes COUNT(A).
///
/// @param[in] value A, 1 to kMaxCountValue.
/// @param[in,out] sink the stream (core/stream_interface.hpp).
template <typename Sink> void write_count(std::uint32_t value, Sink &sink) noexcept {
    static_assert(is_bit_sink<Sink>::value, "write_count needs a bit sink");
    const CountCodeword codeword = count_codeword(value);
    sink.write_bits(codeword.bits, codeword.length);
}

/// @req 5.2.2 5.2.3 Reads one codeword of COUNT, or the '10' that ends RLE.
///
/// Every string of bits starts with '0', '10', '110' or '111', so the first three bits choose.
///
/// @param[in,out] source the stream (core/stream_interface.hpp).
/// @param[out] value A, 1 to kMaxCountValue, or kRunTerminator after '10'; meaningful only with
///             Status::Ok.
/// @return Status::Ok; Status::TruncatedData when the stream ends inside the codeword; or
///         Status::InvalidCodedData for bits that code no A up to kMaxCountValue.
template <typename Source>
[[nodiscard]] Status read_count(Source &source, std::uint32_t &value) noexcept {
    static_assert(is_bit_source<Source>::value, "read_count needs a bit source");
    value = kRunTerminator;
    const std::uint32_t head = source.peek_bits(internal::kPrefixBits);
    if (head < 0x4U) { // '0'
        source.skip_bits(1U);
        value = 1U;
    } else if (head < internal::kShortCountPrefix) { // '10'
        source.skip_bits(2U);
    } else if (head == internal::kShortCountPrefix) {
        source.skip_bits(internal::kPrefixBits);
        value = source.peek_bits(internal::kShortCountValueBits) + 2U;
        source.skip_bits(internal::kShortCountValueBits);
    } else {
        source.skip_bits(internal::kPrefixBits);
        return internal::read_long_count(source, value);
    }
    return source.overrun() ? Status::TruncatedData : Status::Ok;
}

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_COUNTER_CODE_HPP
