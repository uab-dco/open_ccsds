// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Table 5-1 of CCSDS 121.0-B-3 (code option identification key) as text, one string per cell
// ("" for the dash, "no applicable value"). Generated from the text layer of the Blue Book PDF
// by a throwaway script, so that it is independent of the table typed into the core from the
// rendered page. The text layer has the rows k = 0 to 15 and 29 only (the table shows an ellipsis
// for k = 16 to 28): those rows are checked against the rule that the table follows
// (literal121::expected_id in literal_primitives.hpp). Test code, not library code.
#ifndef CCSDS121X0B3_FUZZ_LITERAL_TABLES_HPP
#define CCSDS121X0B3_FUZZ_LITERAL_TABLES_HPP

#include <array>
#include <string_view>

namespace literal121 {

/// A row of table 5-1 as printed.
struct IdRow {
    std::string_view
        name; ///< "zero-block", "second-extension", "k0" (the FS option) ... "no-compression"
    /// Columns: Restricted n = 1, 2; Restricted n = 3, 4; n <= 8; 8 < n <= 16; 16 < n <= 32.
    std::array<std::string_view, 5> id;
};

inline constexpr std::array<IdRow, 20> kPrintedIdRows{{
    {"zero-block", {"00", "000", "0000", "00000", "000000"}},
    {"second-extension", {"01", "001", "0001", "00001", "000001"}},
    {"k0", {"", "01", "001", "0001", "00001"}},
    {"k1", {"", "10", "010", "0010", "00010"}},
    {"k2", {"", "", "011", "0011", "00011"}},
    {"k3", {"", "", "100", "0100", "00100"}},
    {"k4", {"", "", "101", "0101", "00101"}},
    {"k5", {"", "", "110", "0110", "00110"}},
    {"k6", {"", "", "", "0111", "00111"}},
    {"k7", {"", "", "", "1000", "01000"}},
    {"k8", {"", "", "", "1001", "01001"}},
    {"k9", {"", "", "", "1010", "01010"}},
    {"k10", {"", "", "", "1011", "01011"}},
    {"k11", {"", "", "", "1100", "01100"}},
    {"k12", {"", "", "", "1101", "01101"}},
    {"k13", {"", "", "", "1110", "01110"}},
    {"k14", {"", "", "", "", "01111"}},
    {"k15", {"", "", "", "", "10000"}},
    {"k29", {"", "", "", "", "11110"}},
    {"no-compression", {"1", "11", "111", "1111", "11111"}},
}};

} // namespace literal121

#endif // CCSDS121X0B3_FUZZ_LITERAL_TABLES_HPP
