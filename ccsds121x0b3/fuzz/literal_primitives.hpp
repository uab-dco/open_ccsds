// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The coding primitives of CCSDS 121.0-B-3 written out literally, as text and with plain
// arithmetic, for the harnesses to compare the core with. Everything here follows the wording of
// the Blue Book (and, where noted, of the Green Book) and shares no code with the core. It
// protects the optimized code against slips, not against a misreading of the standard.
// The independent reference model is in reference/. Test code, not
// library code.
#ifndef CCSDS121X0B3_FUZZ_LITERAL_PRIMITIVES_HPP
#define CCSDS121X0B3_FUZZ_LITERAL_PRIMITIVES_HPP

#include <ccsds121x0b3/core/params.hpp>

#include "literal_tables.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace literal121 {

using testing121::require;

/// @param[in] m a number of zeros.
/// @return the FS codeword of m (table 3-1) as text: m zeros and a one.
[[nodiscard]] inline std::string fs_text(std::uint64_t m) { return std::string(m, '0') + "1"; }

/// @param[in] p any parameters, as read from an input (raw values included).
/// @return whether the standard allows them: n 1 to 32 (3.1.6), J 8, 16, 32 or 64 (3.1.6), r 1 to
///         4096 (4.3), a defined sense and preprocessor, and the positive sense when there is no
///         preprocessor (6.3.3.5.2.2 e).
[[nodiscard]] inline bool params_valid(const ccsds121::Params &p) {
    const bool n_ok = p.resolution >= 1U && p.resolution <= 32U;
    const bool j_ok =
        p.block_size == 8U || p.block_size == 16U || p.block_size == 32U || p.block_size == 64U;
    const bool r_ok = p.reference_interval >= 1U && p.reference_interval <= 4096U;
    const auto sense = static_cast<unsigned>(p.sense);
    const auto mode = static_cast<unsigned>(p.preprocessor);
    const bool sense_ok = sense <= 1U;
    const bool mode_ok = mode <= 2U;
    const bool pair_ok = !(mode == 0U && sense == 1U);
    return n_ok && j_ok && r_ok && sense_ok && mode_ok && pair_ok;
}

/// @param[in] resolution n, 1 to 32.
/// @param[in] restricted whether the Restricted set is used.
/// @return the column of table 5-1, 0 to 4 (Restricted n = 1, 2; Restricted n = 3, 4; n <= 8;
///         8 < n <= 16; 16 < n <= 32). The Basic set with n <= 4 uses the column of n <= 8,
///         and the Restricted set with larger n uses the same columns as the Basic set.
[[nodiscard]] inline std::size_t column_index(std::uint32_t resolution, bool restricted) {
    if (restricted && resolution <= 2U) {
        return 0U;
    }
    if (restricted && resolution <= 4U) {
        return 1U;
    }
    if (resolution <= 8U) {
        return 2U;
    }
    return resolution <= 16U ? 3U : 4U;
}

/// Rows of table 5-1: 0 zero-block, 1 second extension, 2 + k for k = 0 to 29, 32 no-compression.
inline constexpr std::size_t kIdRows = 33;

/// @param[in] row 0 to 32.
/// @return the name of the row as the outputs and the printed rows use it.
[[nodiscard]] inline std::string row_name(std::size_t row) {
    require(row < kIdRows);
    if (row == 0U) {
        return "zero-block";
    }
    if (row == 1U) {
        return "second-extension";
    }
    return row == 32U ? "no-compression" : "k" + std::to_string(row - 2U);
}

/// @param[in] value a number below 2^width.
/// @param[in] width the number of bits, at most 6.
/// @return value as text of width characters.
[[nodiscard]] inline std::string binary_text(unsigned value, unsigned width) {
    std::string text;
    for (unsigned i = width; i != 0U; --i) {
        text.push_back(((value >> (i - 1U)) & 1U) != 0U ? '1' : '0');
    }
    return text;
}

/// @param[in] column 0 to 4.
/// @param[in] row 0 to 32.
/// @return the ID of table 5-1 as text; "" for "no applicable value". Rows printed in the table
///         come from literal_tables.hpp. The rows k = 16 to 28, which the table elides, are the
///         pattern of its neighbors: only the column n > 16, whose IDs are k + 1 in 5 bits.
[[nodiscard]] inline std::string id_text(std::size_t column, std::size_t row) {
    require(column < 5U && row < kIdRows);
    const std::string name = row_name(row);
    const auto printed = std::ranges::find_if(
        kPrintedIdRows, [&name](const IdRow &candidate) { return candidate.name == name; });
    if (printed != kPrintedIdRows.end()) {
        return std::string(printed->id[column]);
    }
    require(row >= 18U && row <= 30U); // k = 16 to 28
    return column == 4U ? binary_text(static_cast<unsigned>(row - 2U + 1U), 5U) : "";
}

/// Table 3-2: the codewords of the numbers of all-zeros blocks 1 to 8, as printed.
inline constexpr std::array<std::string_view, 8> kZeroRunPrinted{
    "1", "01", "001", "0001", "000001", "0000001", "00000001", "000000001"};

/// @param[in] count the blocks of a run, 1 to 63.
/// @return its codeword of table 3-2 as text (63 zeros and a one for 63).
[[nodiscard]] inline std::string zero_table_text(unsigned count) {
    require(count >= 1U && count <= 63U);
    // Counts 1 to 8 are printed; 9 to 62 are elided and follow the pattern "count zeros".
    return count <= 8U ? std::string(kZeroRunPrinted[count - 1U]) : fs_text(count);
}

/// @param[in] count the blocks of a run inside a segment, 1 to 64.
/// @param[in] left the blocks from the first one of the run to the end of the segment.
/// @return the codeword of the run as text: ROS "00001" when the run is the rest of the segment
///         and has five blocks or more (3.5.3), otherwise the codeword of table 3-2.
[[nodiscard]] inline std::string zero_run_text(unsigned count, unsigned left) {
    require(count >= 1U && count <= left && left <= 64U);
    return (count == left && count >= 5U) ? std::string("00001") : zero_table_text(count);
}

/// @param[in] resolution n.
/// @param[in] sense data sense.
/// @return x_min as 4.4 says.
[[nodiscard]] inline std::int64_t x_min(unsigned resolution, ccsds121::Sense sense) {
    const std::int64_t half = std::int64_t{1} << (resolution - 1U);
    return sense == ccsds121::Sense::Signed ? -half : 0;
}

/// @param[in] resolution n.
/// @param[in] sense data sense.
/// @return x_max as 4.4 says.
[[nodiscard]] inline std::int64_t x_max(unsigned resolution, ccsds121::Sense sense) {
    const std::int64_t half = std::int64_t{1} << (resolution - 1U);
    return sense == ccsds121::Sense::Signed ? half - 1 : 2 * half - 1;
}

/// @param[in] predicted xhat.
/// @param[in] resolution n.
/// @param[in] sense data sense.
/// @return theta = min(xhat - x_min, x_max - xhat).
[[nodiscard]] inline std::int64_t literal_theta(std::int64_t predicted, unsigned resolution,
                                                ccsds121::Sense sense) {
    const std::int64_t a = predicted - x_min(resolution, sense);
    const std::int64_t b = x_max(resolution, sense) - predicted;
    return a < b ? a : b;
}

/// The mapper of 4.4, in the three cases of the equation, in the order of the text.
///
/// @param[in] predicted xhat.
/// @param[in] x the sample.
/// @param[in] resolution n.
/// @param[in] sense data sense.
/// @return delta.
[[nodiscard]] inline std::int64_t map(std::int64_t predicted, std::int64_t x, unsigned resolution,
                                      ccsds121::Sense sense) {
    const std::int64_t d = x - predicted;
    const std::int64_t t = literal_theta(predicted, resolution, sense);
    const std::int64_t magnitude = d < 0 ? -d : d;
    if (d >= 0 && d <= t) {
        return 2 * d;
    }
    if (d < 0 && d >= -t) {
        return 2 * magnitude - 1;
    }
    return t + magnitude;
}

/// Rows of the decoding logic of the second-extension option (Green Book 5.4, table 5-1).
struct GammaRow {
    std::uint64_t first; ///< smallest gamma of the row
    std::uint64_t last;  ///< largest gamma of the row
    std::uint64_t beta;
    std::uint64_t ms;
};

/// The rows of the Green Book table, as printed.
inline constexpr std::array<GammaRow, 9> kGammaRowsPrinted{{{0, 0, 0, 0},
                                                            {1, 2, 1, 1},
                                                            {3, 5, 2, 3},
                                                            {6, 9, 3, 6},
                                                            {10, 14, 4, 10},
                                                            {15, 20, 5, 15},
                                                            {21, 27, 6, 21},
                                                            {28, 35, 7, 28},
                                                            {36, 44, 8, 36}}};

/// The rows of the table up to a largest gamma, extended by the rule of the Green Book: row i
/// has beta_i = beta_(i-1) + 1 and ms_i = ms_(i-1) + beta_i, and starts one after the end of the
/// previous row, which has beta_(i-1) + 1 values.
///
/// @param[in] largest the last gamma that the rows must cover.
/// @return the rows, from gamma 0 to at least largest.
[[nodiscard]] inline std::vector<GammaRow> gamma_rows(std::uint64_t largest) {
    std::vector<GammaRow> rows;
    GammaRow row{0, 0, 0, 0};
    rows.push_back(row);
    while (row.last < largest) {
        const std::uint64_t beta = row.beta + 1U;
        row = GammaRow{row.last + 1U, row.last + 1U + beta, beta, row.ms + beta};
        rows.push_back(row);
    }
    return rows;
}

} // namespace literal121

#endif // CCSDS121X0B3_FUZZ_LITERAL_PRIMITIVES_HPP
