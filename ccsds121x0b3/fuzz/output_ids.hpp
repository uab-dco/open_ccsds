// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_ids defines for an input: text, so that expected outputs worked out by
// hand can be read and reviewed. The harness calls this function and checks properties;
// main/check_expected.cpp compares the same text with the files under sample/out/. Bit strings
// are written as '0' and '1' in transmission order. Test code, not library code.
//
//   parameters   "invalid" when the parameters are refused. Otherwise "column <name>" and one line
//                "<option> <ID>" for each option that the column offers, in the order of the
//                table. Column names: restricted-1-2, restricted-3-4, up-to-8, up-to-16,
//                up-to-32.
//   every        "every n and set"
//   stream       one line with the option of each ID read, up to the line "truncated"
#ifndef CCSDS121X0B3_FUZZ_OUTPUT_IDS_HPP
#define CCSDS121X0B3_FUZZ_OUTPUT_IDS_HPP

#include <ccsds121x0b3/core/id_table.hpp>
#include <ccsds121x0b3/core/params.hpp>

#include "format_ids.hpp"
#include "output_support.hpp"
#include "simple_bit_stream.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace testing121 {

/// @param[in] column a column of table 5-1.
/// @return its name in the outputs.
[[nodiscard]] inline std::string column_name(ccsds121::Column column) {
    constexpr std::array<const char *, ccsds121::kColumnCount> names{
        "restricted-1-2", "restricted-3-4", "up-to-8", "up-to-16", "up-to-32"};
    return names[static_cast<std::size_t>(column)];
}

/// @param[in] value an ID.
/// @return it as '0' and '1' characters.
[[nodiscard]] inline std::string id_bits(const ccsds121::IdCode &value) {
    std::string text;
    for (unsigned i = value.width; i != 0U; --i) {
        text.push_back(((value.value >> (i - 1U)) & 1U) != 0U ? '1' : '0');
    }
    return text;
}

/// The options of a column in the order of the table, those that have an ID.
///
/// @param[in] column a column of table 5-1.
/// @return the lines "<option> <ID>".
[[nodiscard]] inline std::string column_listing(ccsds121::Column column) {
    std::string out;
    for (std::size_t row = 0; row < ccsds121::internal::kIdRowCount; ++row) {
        const ccsds121::Option option = ccsds121::internal::option_of_row(row);
        const ccsds121::IdCode code = ccsds121::id_code(column, option);
        if (code.width != 0U) {
            out += option_name(option) + " " + id_bits(code) + "\n";
        }
    }
    return out;
}

/// @param[in] data an input of fuzz_ids.
/// @return the output of the harness.
[[nodiscard]] inline std::string ids_output(std::span<const std::uint8_t> data) {
    namespace format = inputfmt::ids;
    const format::Input in = format::parse(data);
    if (in.mode == format::Mode::Every) {
        return "every n and set\n";
    }
    if (in.mode == format::Mode::Params) {
        if (ccsds121::validate_params(in.params) != ccsds121::Status::Ok) {
            return "invalid\n";
        }
        const ccsds121::Column column =
            ccsds121::column_of(in.params.resolution, in.params.restricted);
        return "column " + column_name(column) + "\n" + column_listing(column);
    }
    const ccsds121::Column column = ccsds121::column_of(in.resolution, in.restricted);
    SimpleBitSource source(in.stream.bytes, in.stream.bit_count());
    std::string out;
    for (;;) { // every successful read consumes at least one bit of a finite stream
        ccsds121::Option option;
        const ccsds121::Status status = ccsds121::read_id(source, column, option);
        if (status != ccsds121::Status::Ok) {
            return out + refusal_name(status) + "\n";
        }
        out += option_name(option) + "\n";
    }
}

} // namespace testing121

#endif // CCSDS121X0B3_FUZZ_OUTPUT_IDS_HPP
