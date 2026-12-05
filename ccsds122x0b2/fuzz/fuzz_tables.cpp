// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: tables 4-8 to 4-18 of CCSDS 122.0-B-2 (the quantization of the DC coefficients, the
// code option identifiers, the heuristic rule, the word symbols, the variable-length codes). Input
// format: format_tables.hpp. Every case is compared with the literal copy of the tables, a case of
// kind 0xFF also runs every consistency check (prefix-free codes, Kraft sums, permutations,
// derived columns, monotone heuristic) exhaustively. The output is defined in output_tables.hpp.
//
// @req 4.3.1.2, 4.3.2.7, 4.3.2.11, 4.5.3.2, 4.5.3.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_tables.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::tables_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
