// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Tables 4-8 to 4-18 of CCSDS 122.0-B-2 written out literally as text, as printed, for the
// harnesses to compare with the tables of the core. They are typed from
// the page renderings of the standard, a second time and in another form, so they protect the
// core against slips of transcription, not against a misreading. Test code, not library code.
#ifndef CCSDS122X0B2_FUZZ_LITERAL_TABLES_HPP
#define CCSDS122X0B2_FUZZ_LITERAL_TABLES_HPP

#include <array>
#include <string_view>

namespace literal122 {

/// Table 4-9, one row per k = 0 to 8 and then the uncoded row; columns N = 2, 2 < N <= 4,
/// 4 < N <= 8, 8 < N <= 10; "-" is the dash.
inline constexpr std::array<std::array<std::string_view, 4>, 10> kTable49 = {{
    {"0", "00", "000", "0000"},
    {"-", "01", "001", "0001"},
    {"-", "10", "010", "0010"},
    {"-", "-", "011", "0011"},
    {"-", "-", "100", "0100"},
    {"-", "-", "101", "0101"},
    {"-", "-", "110", "0110"},
    {"-", "-", "-", "0111"},
    {"-", "-", "-", "1000"},
    {"1", "11", "111", "1111"},
}};

/// Table 4-11: word, maximum length, impossible value ("-" for none).
struct Row411 {
    std::string_view word;
    int max_length;
    std::string_view impossible;
};
inline constexpr std::array<Row411, 6> kTable411 = {{{"typesP", 3, "-"},
                                                     {"typesC", 4, "-"},
                                                     {"typesH", 4, "0000"},
                                                     {"tranD", 3, "000"},
                                                     {"tranG", 3, "-"},
                                                     {"tranH", 4, "0000"}}};

/// Table 4-12: symbol of each two-bit word 00, 01, 10, 11.
inline constexpr std::array<int, 4> kTable412 = {0, 2, 1, 3};

/// Table 4-13 rows 000 to 111: symbol of typesP, typesC, typesH, tranG, tranH; symbol of tranD
/// (-1 for the dash).
inline constexpr std::array<std::array<int, 2>, 8> kTable413 = {
    {{1, -1}, {4, 3}, {0, 0}, {5, 4}, {2, 1}, {6, 5}, {3, 2}, {7, 6}}};

/// Table 4-14 rows 0000 to 1111: symbol of typesC; symbol of typesH and tranH (-1 for the dash).
inline constexpr std::array<std::array<int, 2>, 16> kTable414 = {{{10, -1},
                                                                  {1, 1},
                                                                  {3, 3},
                                                                  {6, 6},
                                                                  {2, 2},
                                                                  {5, 5},
                                                                  {9, 9},
                                                                  {12, 11},
                                                                  {0, 0},
                                                                  {8, 8},
                                                                  {7, 7},
                                                                  {13, 12},
                                                                  {4, 4},
                                                                  {14, 13},
                                                                  {11, 10},
                                                                  {15, 14}}};

/// Table 4-15 rows symbol 0 to 3: code option 0, code option 1 (uncoded).
inline constexpr std::array<std::array<std::string_view, 2>, 4> kTable415 = {
    {{"1", "00"}, {"01", "01"}, {"001", "10"}, {"000", "11"}}};

/// Table 4-16 rows symbol 0 to 7: code options 0, 1, 3 (uncoded).
inline constexpr std::array<std::array<std::string_view, 3>, 8> kTable416 = {
    {{"1", "10", "000"},
     {"01", "11", "001"},
     {"001", "010", "010"},
     {"00000", "011", "011"},
     {"00001", "0010", "100"},
     {"00010", "0011", "101"},
     {"000110", "0000", "110"},
     {"000111", "0001", "111"}}};

/// Table 4-17 rows symbol 0 to 15: code options 0, 1, 2, 3 (uncoded).
inline constexpr std::array<std::array<std::string_view, 4>, 16> kTable417 = {
    {{"1", "10", "100", "0000"},
     {"01", "11", "101", "0001"},
     {"001", "010", "110", "0010"},
     {"0001", "011", "111", "0011"},
     {"0000000", "0010", "0100", "0100"},
     {"0000001", "0011", "0101", "0101"},
     {"0000010", "000000", "0110", "0110"},
     {"0000011", "000001", "0111", "0111"},
     {"00001000", "000010", "00100", "1000"},
     {"00001001", "000011", "00101", "1001"},
     {"00001010", "000100", "00110", "1010"},
     {"00001011", "000101", "00111", "1011"},
     {"00001100", "0001100", "00000", "1100"},
     {"00001101", "0001101", "00001", "1101"},
     {"00001110", "0001110", "00010", "1110"},
     {"00001111", "0001111", "00011", "1111"}}};

/// Table 4-18: identifiers of the code options of 2-bit words (option 0, uncoded), 3-bit words
/// (options 0, 1, uncoded) and 4-bit words (options 0, 1, 2, uncoded).
inline constexpr std::array<std::string_view, 2> kTable418Length2 = {"0", "1"};
inline constexpr std::array<std::string_view, 3> kTable418Length3 = {"00", "01", "11"};
inline constexpr std::array<std::string_view, 4> kTable418Length4 = {"00", "01", "10", "11"};

} // namespace literal122

#endif // CCSDS122X0B2_FUZZ_LITERAL_TABLES_HPP
