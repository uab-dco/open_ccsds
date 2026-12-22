// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the parameters (3.1.6, 4.3, 5.2.1.1) and the option identification key of table 5-1.
// Input format: format_ids.hpp. The table is compared with the text of the Blue Book in
// literal_tables.hpp, which was made from the text layer of the PDF.
//
// Properties:
//   - validate_params accepts exactly what literal121::params_valid says (n, J, r, enumerations,
//     the sense of an absent preprocessor), refusals included;
//   - column_of gives the column of table 5-1 for every n and set; the IDs of a column are those
//     of the table (and of its pattern for the elided rows), an option has an ID exactly when
//     the table has one;
//   - the IDs of a column are prefix free and use every bit string (Kraft's sum is 1);
//   - read_id reads the ID of every option followed by any bits and consumes its width; every
//     strict beginning of an ID reads as truncated;
//   - in a stream of any bits, read_id finds the option that the literal table finds.
//
// @req 3.1.6, 4.3, 5.2.1, table 5-1
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds121x0b3/core/id_table.hpp>
#include <ccsds121x0b3/core/params.hpp>
#include <devtool/fuzz.hpp>

#include "format_ids.hpp"
#include "literal_primitives.hpp"
#include "output_ids.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace {

using ccsds121::Column;
using ccsds121::Option;
using ccsds121::Status;
using testing121::require;
using testing121::SimpleBitSource;

/// @param[in] row a row of table 5-1, 0 to 32.
/// @return the option of the row.
Option option_of(std::size_t row) { return ccsds121::internal::option_of_row(row); }

/// Packs a text of '0' and '1' into bytes, first character first, zero fill.
///
/// @param[in] text the bits.
/// @return the bytes.
std::vector<std::uint8_t> bytes_of(const std::string &text) {
    std::vector<std::uint8_t> bytes((text.size() + 7U) / 8U, 0U);
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '1') {
            bytes[i / 8U] = static_cast<std::uint8_t>(bytes[i / 8U] | (0x80U >> (i % 8U)));
        }
    }
    return bytes;
}

/// Checks everything about one column of table 5-1.
///
/// @param[in] column the column, 0 to 4.
void check_column(std::size_t column) {
    std::vector<std::string> ids;
    unsigned kraft = 0; // in units of 2^-6
    unsigned split = 0;
    for (std::size_t row = 0; row < literal121::kIdRows; ++row) {
        const std::string expected = literal121::id_text(column, row);
        const ccsds121::IdCode code =
            ccsds121::id_code(static_cast<Column>(column), option_of(row));
        require(testing121::id_bits(code) == expected);
        require((code.width != 0U) == !expected.empty());
        if (expected.empty()) {
            continue;
        }
        ids.push_back(expected);
        kraft += 1U << (6U - code.width);
        split += (row >= 2U && row <= 31U) ? 1U : 0U;
    }
    require(kraft == 64U);
    // The equality of options: different rows are different options.
    for (std::size_t a = 0; a < literal121::kIdRows; ++a) {
        for (std::size_t b = 0; b < literal121::kIdRows; ++b) {
            require((option_of(a) == option_of(b)) == (a == b));
        }
    }
    // No split-sample option has an ID beyond k = 29.
    for (const std::uint8_t k : {std::uint8_t{30}, std::uint8_t{31}, std::uint8_t{255}}) {
        require(ccsds121::id_code(static_cast<Column>(column), ccsds121::split_option(k)).width ==
                0U);
    }
    require(split == ccsds121::split_option_count(static_cast<Column>(column)));
    for (std::size_t a = 0; a < ids.size(); ++a) {
        for (std::size_t b = 0; b < ids.size(); ++b) {
            require(a == b || !ids[b].starts_with(ids[a])); // not a prefix
        }
    }
    // Reading: the ID of each option, followed by ones or by zeros, then every strict beginning.
    for (std::size_t row = 0; row < literal121::kIdRows; ++row) {
        const std::string id = literal121::id_text(column, row);
        if (id.empty()) {
            continue;
        }
        for (const char fill : {'0', '1'}) {
            const std::string text = id + std::string(7, fill);
            const std::vector<std::uint8_t> bytes = bytes_of(text);
            SimpleBitSource source(bytes, text.size());
            Option option;
            require(ccsds121::read_id(source, static_cast<Column>(column), option) == Status::Ok);
            require(option == option_of(row) && source.bit_count() == id.size());
        }
        for (std::size_t cut = 0; cut < id.size(); ++cut) {
            const std::vector<std::uint8_t> bytes = bytes_of(id.substr(0, cut));
            SimpleBitSource source(bytes, cut);
            Option option;
            require(ccsds121::read_id(source, static_cast<Column>(column), option) ==
                    Status::TruncatedData);
        }
    }
}

/// Reads a stream and checks every step against the literal table.
///
/// @param[in] column the column of the stream.
/// @param[in] stream any bits.
void check_stream(std::size_t column, const inputfmt::ids::Stream &stream) {
    const std::string text = testing121::bits_text(stream.bytes, stream.bit_count());
    SimpleBitSource source(stream.bytes, stream.bit_count());
    for (;;) { // every successful read consumes at least one bit of a finite stream
        const auto at = static_cast<std::size_t>(source.bit_count());
        const std::string rest = text.substr(at) + std::string(6, '0');
        std::size_t found = literal121::kIdRows;
        for (std::size_t row = 0; row < literal121::kIdRows; ++row) {
            const std::string id = literal121::id_text(column, row);
            if (!id.empty() && rest.starts_with(id)) {
                require(found == literal121::kIdRows);
                found = row;
            }
        }
        require(found != literal121::kIdRows);
        const std::size_t width = literal121::id_text(column, found).size();
        Option option;
        const Status status = ccsds121::read_id(source, static_cast<Column>(column), option);
        if (at + width > text.size()) {
            require(status == Status::TruncatedData);
            return;
        }
        require(status == Status::Ok && option == option_of(found));
        require(source.bit_count() == at + width);
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    namespace format = inputfmt::ids;
    const std::span<const std::uint8_t> input(data, size);
    const format::Input in = format::parse(input);
    const std::string output = testing121::ids_output(input);
    if (in.mode == format::Mode::Params) {
        const bool valid = literal121::params_valid(in.params);
        require(ccsds121::validate_params(in.params) ==
                (valid ? Status::Ok : Status::InvalidParameter));
        if (!valid) {
            require(output == "invalid\n");
            return 0;
        }
        const std::size_t column =
            literal121::column_index(in.params.resolution, in.params.restricted);
        require(ccsds121::column_of(in.params.resolution, in.params.restricted) ==
                static_cast<Column>(column));
        check_column(column);
    } else if (in.mode == format::Mode::Stream) {
        const std::size_t column = literal121::column_index(in.resolution, in.restricted);
        require(ccsds121::column_of(in.resolution, in.restricted) == static_cast<Column>(column));
        check_stream(column, in.stream);
    } else {
        for (std::size_t column = 0; column < ccsds121::kColumnCount; ++column) {
            check_column(column);
        }
        for (std::uint32_t n = ccsds121::kMinResolution; n <= ccsds121::kMaxResolution; ++n) {
            for (const bool restricted : {false, true}) {
                require(ccsds121::column_of(n, restricted) ==
                        static_cast<Column>(literal121::column_index(n, restricted)));
            }
        }
    }
    return 0;
}
