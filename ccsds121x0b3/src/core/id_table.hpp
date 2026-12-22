// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_ID_TABLE_HPP
#define CCSDS121X0B3_CORE_ID_TABLE_HPP

// Hardware-ready core (C++17). Table 5-1 of CCSDS 121.0-B-3, the code option identification key,
// as constant data, and the reading of an ID from a bit source.
//
// The table has five columns. Which one applies follows from the resolution n and the set of code
// options chosen (column_of). Rows are the options: zero-block, second extension, the
// split-sample options k = 0 (the FS option) to 29, and no-compression. The rows k = 16 to 28
// are elided in the table ("...") and follow its pattern.

#include <ccsds121x0b3/core/contracts.hpp>
#include <ccsds121x0b3/core/limits.hpp>
#include <ccsds121x0b3/core/status.hpp>
#include <ccsds121x0b3/core/stream_interface.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace ccsds121 {

/// @req 5.2.1 table 5-1 The five columns of the ID key.
enum class Column : std::uint8_t {
    Restricted12 = 0, ///< Restricted set, n = 1 or 2
    Restricted34 = 1, ///< Restricted set, n = 3 or 4
    UpTo8 = 2,        ///< n <= 8 (Basic set), 4 < n <= 8 (Restricted set)
    UpTo16 = 3,       ///< 8 < n <= 16
    UpTo32 = 4,       ///< 16 < n <= 32
};

/// Number of columns of table 5-1.
inline constexpr std::size_t kColumnCount = 5U;

/// @req 5.2.1.1 table 5-1 The column that applies.
///
/// The Basic set with n <= 4 uses the column "n <= 8".
///
/// @param[in] resolution n, 1 to 32.
/// @param[in] restricted whether the Restricted set was chosen.
/// @return the column.
[[nodiscard]] constexpr Column column_of(std::uint32_t resolution, bool restricted) noexcept {
    internal::assert_in_range(resolution, kMinResolution, kMaxResolution);
    if (restricted && resolution <= 2U) {
        return Column::Restricted12;
    }
    if (restricted && resolution <= 4U) {
        return Column::Restricted34;
    }
    if (resolution <= 8U) {
        return Column::UpTo8;
    }
    return resolution <= 16U ? Column::UpTo16 : Column::UpTo32;
}

/// @req 3 The kinds of code option.
enum class OptionKind : std::uint8_t {
    ZeroBlock = 0,
    SecondExtension = 1,
    Split = 2, ///< the split-sample options; k = 0 is the FS option
    NoCompression = 3,
};

/// A code option: its kind and, for a split-sample option, its k.
struct Option {
    OptionKind kind = OptionKind::ZeroBlock;
    std::uint8_t k = 0U; ///< 0 to 29 for OptionKind::Split, otherwise 0
};

/// @param[in] kind a kind of option.
/// @param[in] k the k of a split-sample option, otherwise 0.
/// @return the option.
[[nodiscard]] constexpr Option make_option(OptionKind kind, std::uint8_t k) noexcept {
    Option option;
    option.kind = kind;
    option.k = k;
    return option;
}

/// @param[in] k 0 to 255; the options of table 5-1 have k up to 29.
/// @return the split-sample option k (the FS option for k = 0).
[[nodiscard]] constexpr Option split_option(std::uint8_t k) noexcept {
    return make_option(OptionKind::Split, k);
}

/// @param[in] a an option.
/// @param[in] b an option.
/// @return whether they are the same option.
[[nodiscard]] constexpr bool operator==(const Option &a, const Option &b) noexcept {
    return a.kind == b.kind && a.k == b.k;
}

/// An ID: width bits whose value is the number; width 0 stands for "no applicable value".
struct IdCode {
    std::uint8_t width = 0U;
    std::uint8_t value = 0U;
};

namespace internal {

/// Rows of table 5-1: zero-block, second extension, k = 0 to 29, no-compression.
inline constexpr std::size_t kIdRowCount = 2U + kMaxSplitOptions + 1U;

inline constexpr IdCode kNone{};

/// Table 5-1, transcribed from the rendered page 5-2. Columns: Restricted n = 1, 2; Restricted
/// n = 3, 4; n <= 8; 8 < n <= 16; 16 < n <= 32 (the order of Column).
// NOLINTBEGIN(modernize-use-designated-initializers): cells of the table, width and then value
inline constexpr std::array<std::array<IdCode, kColumnCount>, kIdRowCount> kIdTable{{
    {{{2U, 0b00U}, {3U, 0b000U}, {4U, 0b0000U}, {5U, 0b00000U}, {6U, 0b000000U}}}, // ZeroBlock
    {{{2U, 0b01U},
      {3U, 0b001U},
      {4U, 0b0001U},
      {5U, 0b00001U},
      {6U, 0b000001U}}},                                                      // SecondExtension
    {{kNone, {2U, 0b01U}, {3U, 0b001U}, {4U, 0b0001U}, {5U, 0b00001U}}},      // k=0 (FS)
    {{kNone, {2U, 0b10U}, {3U, 0b010U}, {4U, 0b0010U}, {5U, 0b00010U}}},      // k=1
    {{kNone, kNone, {3U, 0b011U}, {4U, 0b0011U}, {5U, 0b00011U}}},            // k=2
    {{kNone, kNone, {3U, 0b100U}, {4U, 0b0100U}, {5U, 0b00100U}}},            // k=3
    {{kNone, kNone, {3U, 0b101U}, {4U, 0b0101U}, {5U, 0b00101U}}},            // k=4
    {{kNone, kNone, {3U, 0b110U}, {4U, 0b0110U}, {5U, 0b00110U}}},            // k=5
    {{kNone, kNone, kNone, {4U, 0b0111U}, {5U, 0b00111U}}},                   // k=6
    {{kNone, kNone, kNone, {4U, 0b1000U}, {5U, 0b01000U}}},                   // k=7
    {{kNone, kNone, kNone, {4U, 0b1001U}, {5U, 0b01001U}}},                   // k=8
    {{kNone, kNone, kNone, {4U, 0b1010U}, {5U, 0b01010U}}},                   // k=9
    {{kNone, kNone, kNone, {4U, 0b1011U}, {5U, 0b01011U}}},                   // k=10
    {{kNone, kNone, kNone, {4U, 0b1100U}, {5U, 0b01100U}}},                   // k=11
    {{kNone, kNone, kNone, {4U, 0b1101U}, {5U, 0b01101U}}},                   // k=12
    {{kNone, kNone, kNone, {4U, 0b1110U}, {5U, 0b01110U}}},                   // k=13
    {{kNone, kNone, kNone, kNone, {5U, 0b01111U}}},                           // k=14
    {{kNone, kNone, kNone, kNone, {5U, 0b10000U}}},                           // k=15
    {{kNone, kNone, kNone, kNone, {5U, 0b10001U}}},                           // k=16
    {{kNone, kNone, kNone, kNone, {5U, 0b10010U}}},                           // k=17
    {{kNone, kNone, kNone, kNone, {5U, 0b10011U}}},                           // k=18
    {{kNone, kNone, kNone, kNone, {5U, 0b10100U}}},                           // k=19
    {{kNone, kNone, kNone, kNone, {5U, 0b10101U}}},                           // k=20
    {{kNone, kNone, kNone, kNone, {5U, 0b10110U}}},                           // k=21
    {{kNone, kNone, kNone, kNone, {5U, 0b10111U}}},                           // k=22
    {{kNone, kNone, kNone, kNone, {5U, 0b11000U}}},                           // k=23
    {{kNone, kNone, kNone, kNone, {5U, 0b11001U}}},                           // k=24
    {{kNone, kNone, kNone, kNone, {5U, 0b11010U}}},                           // k=25
    {{kNone, kNone, kNone, kNone, {5U, 0b11011U}}},                           // k=26
    {{kNone, kNone, kNone, kNone, {5U, 0b11100U}}},                           // k=27
    {{kNone, kNone, kNone, kNone, {5U, 0b11101U}}},                           // k=28
    {{kNone, kNone, kNone, kNone, {5U, 0b11110U}}},                           // k=29
    {{{1U, 0b1U}, {2U, 0b11U}, {3U, 0b111U}, {4U, 0b1111U}, {5U, 0b11111U}}}, // NoCompression
}};
// NOLINTEND(modernize-use-designated-initializers)

/// @param[in] option an option; for a split-sample option, k below 30.
/// @return its row of the table.
constexpr std::size_t row_of(const Option &option) noexcept {
    // A chain of tests and not a switch: a switch has a branch for a value that no enumerator has,
    // which nothing can take.
    if (option.kind == OptionKind::ZeroBlock) {
        return 0U;
    }
    if (option.kind == OptionKind::SecondExtension) {
        return 1U;
    }
    if (option.kind == OptionKind::Split) {
        return 2U + option.k;
    }
    return kIdRowCount - 1U; // OptionKind::NoCompression
}

/// @param[in] row 0 to kIdRowCount - 1.
/// @return the option of that row.
constexpr Option option_of_row(std::size_t row) noexcept {
    assert_index_in_bounds(row, kIdRowCount);
    if (row == 0U) {
        return make_option(OptionKind::ZeroBlock, 0U);
    }
    if (row == 1U) {
        return make_option(OptionKind::SecondExtension, 0U);
    }
    if (row == kIdRowCount - 1U) {
        return make_option(OptionKind::NoCompression, 0U);
    }
    return split_option(static_cast<std::uint8_t>(row - 2U));
}

} // namespace internal

/// @req table 5-1 The ID of an option in a column.
///
/// @param[in] column a column.
/// @param[in] option an option; a split-sample option with k of 30 or more has no ID.
/// @return the ID, or one of width 0 when the column has none for the option (for example k = 3 in
///         the column of n = 3, 4).
[[nodiscard]] constexpr IdCode id_code(Column column, const Option &option) noexcept {
    if (option.kind == OptionKind::Split && option.k >= kMaxSplitOptions) {
        return IdCode{};
    }
    return internal::kIdTable[internal::row_of(option)][static_cast<std::size_t>(column)];
}

/// @req table 5-1 The options that a column offers.
///
/// @param[in] column a column.
/// @return the number of split-sample options, FS included: they are k = 0 up to one less than the
///         count (0 for n = 1, 2 Restricted; 2; 6; 14; 30).
[[nodiscard]] constexpr unsigned split_option_count(Column column) noexcept {
    unsigned count = 0U;
    // The split-sample options of a column are consecutive from k = 0.
    for (unsigned k = 0U; k < kMaxSplitOptions; ++k) {
        if (id_code(column, split_option(static_cast<std::uint8_t>(k))).width != 0U) {
            count += 1U;
        }
    }
    return count;
}

/// @req table 5-1 Reads the ID at the start of a coded data set.
///
/// The IDs of a column form a prefix code that uses every bit string (the lengths satisfy
/// Kraft's sum with equality), so any six bits identify one option; that is checked by
/// fuzz_ids.
///
/// @tparam Source a bit source (stream_interface.hpp).
/// @param[in,out] source the stream; advanced by the width of the ID when the result is Ok.
/// @param[in] column the column of table 5-1.
/// @param[out] option the option identified; written only when the result is Ok.
/// @return Status::Ok, or Status::TruncatedData when the stream ends inside the ID (the source
///         has consumed what there was; the caller stops).
template <typename Source>
[[nodiscard]] Status read_id(Source &source, Column column, Option &option) noexcept {
    static_assert(is_bit_source<Source>::value, "Source must be a bit source");
    const std::uint32_t bits = source.peek_bits(kMaxIdWidth);
    std::size_t matched = 0U;
    bool found = false;
    for (std::size_t row = 0U; row < internal::kIdRowCount; ++row) {
        const IdCode code = internal::kIdTable[row][static_cast<std::size_t>(column)];
        if (code.width != 0U && (bits >> (kMaxIdWidth - code.width)) == code.value) {
            matched = row;
            found = true;
        }
    }
    internal::assert_precondition(found); // the code is complete: a defect of the table otherwise
    source.skip_bits(internal::kIdTable[matched][static_cast<std::size_t>(column)].width);
    if (source.overrun()) {
        return Status::TruncatedData;
    }
    option = internal::option_of_row(matched);
    return Status::Ok;
}

} // namespace ccsds121

#endif // CCSDS121X0B3_CORE_ID_TABLE_HPP
