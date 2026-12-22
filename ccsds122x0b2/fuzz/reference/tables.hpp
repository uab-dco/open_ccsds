// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.0-B-2: the tables of the standard, retyped by hand from the text
// (tables 3-2, 3-3, 3-4, 4-9, 4-12 to 4-18). Nothing here is derived or generated.
#ifndef CCSDS122X0B2_FUZZ_REFMODEL_TABLES_HPP
#define CCSDS122X0B2_FUZZ_REFMODEL_TABLES_HPP

#include "bits.hpp"

#include <array>
#include <string_view>

namespace testing122::reference {

// ---- Tables 3-2 and 3-3: filter coefficients (value of index i, for i = 0 to 4 or 3) ----------
// Both filters of each table are symmetric: coefficient(-i) = coefficient(i).

/// Table 3-2, lowpass analysis filter h_i, i = 0 to 4.
inline constexpr std::array<long double, 5> kAnalysisLow = {
    0.852698679009L, 0.377402855613L, -0.110624404418L, -0.023849465020L, 0.037828455507L};
/// Table 3-2, highpass analysis filter g_i, i = 0 to 3.
inline constexpr std::array<long double, 4> kAnalysisHigh = {-0.788485616406L, 0.418092273222L,
                                                             0.040689417609L, -0.064538882629L};
/// Table 3-3, lowpass synthesis filter q_i, i = 0 to 3.
inline constexpr std::array<long double, 4> kSynthesisLow = {0.788485616406L, 0.418092273222L,
                                                             -0.040689417609L, -0.064538882629L};
/// Table 3-3, highpass synthesis filter p_i, i = 0 to 4.
inline constexpr std::array<long double, 5> kSynthesisHigh = {
    -0.852698679009L, 0.377402855613L, 0.110624404418L, -0.023849465020L, -0.037828455507L};

// ---- Table 3-4 and 4.2.5.2.10: subband weights ------------------------------------------------

/// Index of a subband in the order of the custom weight fields of Segment Header Part 4
/// (4.2.5.2.10): HH1, HL1, LH1, HH2, HL2, LH2, HH3, HL3, LH3, LL3.
enum Subband : int {
    kHH1 = 0,
    kHL1 = 1,
    kLH1 = 2,
    kHH2 = 3,
    kHL2 = 4,
    kLH2 = 5,
    kHH3 = 6,
    kHL3 = 7,
    kLH3 = 8,
    kLL3 = 9
};
inline constexpr int kSubbands = 10;

/// Table 3-4: exponent e of the standard weight 2^e of each subband, in the order of Subband.
/// HH1 2^0; HL1, LH1 2^1; HH2 2^1; HL2, LH2 2^2; HH3 2^2; HL3, LH3 2^3; LL3 2^3.
inline constexpr std::array<int, 10> kStandardWeightExponent = {0, 1, 1, 1, 2, 2, 2, 3, 3, 3};

// ---- Table 4-2: subband of origin of the AC coefficients, by family -----------------------------

/// Subband of the parent of family i (HL3, LH3, HH3).
inline constexpr std::array<int, 3> kParentSubband = {kHL3, kLH3, kHH3};
/// Subband of the children of family i (HL2, LH2, HH2).
inline constexpr std::array<int, 3> kChildSubband = {kHL2, kLH2, kHH2};
/// Subband of the grandchildren of family i (HL1, LH1, HH1).
inline constexpr std::array<int, 3> kGrandSubband = {kHL1, kLH1, kHH1};

// ---- Table 4-9: code option identifiers --------------------------------------------------------

/// Table 4-9, column N = 2: identifier of k = 0, then of the uncoded option.
inline constexpr std::array<std::string_view, 1> kIdN2 = {"0"};
inline constexpr std::string_view kIdN2Uncoded = "1";
/// Column 2 < N <= 4: k = 0, 1, 2.
inline constexpr std::array<std::string_view, 3> kIdN4 = {"00", "01", "10"};
inline constexpr std::string_view kIdN4Uncoded = "11";
/// Column 4 < N <= 8: k = 0 to 6.
inline constexpr std::array<std::string_view, 7> kIdN8 = {"000", "001", "010", "011",
                                                          "100", "101", "110"};
inline constexpr std::string_view kIdN8Uncoded = "111";
/// Column 8 < N <= 10: k = 0 to 8.
inline constexpr std::array<std::string_view, 9> kIdN10 = {"0000", "0001", "0010", "0011", "0100",
                                                           "0101", "0110", "0111", "1000"};
inline constexpr std::string_view kIdN10Uncoded = "1111";

/// Table 4-9.
///
/// @param[in] n the number of bits N of the values, 2 to 10.
/// @param[in] k the code parameter, or -1 for the uncoded option; at most 0, 2, 6, 8 for the four
///            columns.
/// @return the code option identifier.
inline Bits code_option_id(int n, int k) {
    if (n < 2 || n > 10 || k < -1) {
        fail("code_option_id: N or k out of range");
    }
    const Size i = k < 0 ? 0U : static_cast<Size>(k);
    if (n == 2) {
        return k < 0 ? Bits(kIdN2Uncoded) : (i < kIdN2.size() ? Bits(kIdN2[i]) : Bits());
    }
    if (n <= 4) {
        return k < 0 ? Bits(kIdN4Uncoded) : (i < kIdN4.size() ? Bits(kIdN4[i]) : Bits());
    }
    if (n <= 8) {
        return k < 0 ? Bits(kIdN8Uncoded) : (i < kIdN8.size() ? Bits(kIdN8[i]) : Bits());
    }
    return k < 0 ? Bits(kIdN10Uncoded) : (i < kIdN10.size() ? Bits(kIdN10[i]) : Bits());
}

// ---- Tables 4-12, 4-13, 4-14: word to symbol, indexed by the word read as a binary number ----

/// Table 4-12, words 00, 01, 10, 11.
inline constexpr std::array<int, 4> kSymbol2 = {0, 2, 1, 3};
/// Table 4-13, first symbol column (types[P], types[Ci], types[Hij], tranG, tranHi), words 000
/// to 111.
inline constexpr std::array<int, 8> kSymbol3 = {1, 4, 0, 5, 2, 6, 3, 7};
/// Table 4-13, second symbol column (tranD); the word 000 is impossible (-1).
inline constexpr std::array<int, 8> kSymbol3TranD = {-1, 3, 0, 4, 1, 5, 2, 6};
/// Table 4-14, first symbol column (types[Ci]), words 0000 to 1111.
inline constexpr std::array<int, 16> kSymbol4Children = {10, 1, 3, 6,  2, 5,  9,  12,
                                                         0,  8, 7, 13, 4, 14, 11, 15};
/// Table 4-14, second symbol column (types[Hij], tranHi); the word 0000 is impossible (-1).
inline constexpr std::array<int, 16> kSymbol4Groups = {-1, 1, 3, 6,  2, 5,  9,  11,
                                                       0,  8, 7, 12, 4, 13, 10, 14};

// ---- Tables 4-15, 4-16, 4-17: variable length codes, by input symbol ---------------------------
// Option 0, 1 and 2 are typed; the last option of each table (uncoded) is the symbol written as
// a binary integer of the word length (checked against the tables by the self-test).

/// Table 4-15, code option 0, symbols 0 to 3.
inline constexpr std::array<std::string_view, 4> kCode2Option0 = {"1", "01", "001", "000"};
/// Table 4-15, code option 1 (uncoded), symbols 0 to 3.
inline constexpr std::array<std::string_view, 4> kCode2Uncoded = {"00", "01", "10", "11"};

/// Table 4-16, code option 0, symbols 0 to 7.
inline constexpr std::array<std::string_view, 8> kCode3Option0 = {
    "1", "01", "001", "00000", "00001", "00010", "000110", "000111"};
/// Table 4-16, code option 1, symbols 0 to 7.
inline constexpr std::array<std::string_view, 8> kCode3Option1 = {"10",   "11",   "010",  "011",
                                                                  "0010", "0011", "0000", "0001"};
/// Table 4-16, code option 3 (uncoded), symbols 0 to 7.
inline constexpr std::array<std::string_view, 8> kCode3Uncoded = {"000", "001", "010", "011",
                                                                  "100", "101", "110", "111"};

/// Table 4-17, code option 0, symbols 0 to 15.
inline constexpr std::array<std::string_view, 16> kCode4Option0 = {
    "1",        "01",       "001",      "0001",     "0000000",  "0000001",  "0000010",  "0000011",
    "00001000", "00001001", "00001010", "00001011", "00001100", "00001101", "00001110", "00001111"};
/// Table 4-17, code option 1, symbols 0 to 15.
inline constexpr std::array<std::string_view, 16> kCode4Option1 = {
    "10",     "11",     "010",    "011",    "0010",    "0011",    "000000",  "000001",
    "000010", "000011", "000100", "000101", "0001100", "0001101", "0001110", "0001111"};
/// Table 4-17, code option 2, symbols 0 to 15.
inline constexpr std::array<std::string_view, 16> kCode4Option2 = {
    "100",   "101",   "110",   "111",   "0100",  "0101",  "0110",  "0111",
    "00100", "00101", "00110", "00111", "00000", "00001", "00010", "00011"};
/// Table 4-17, code option 3 (uncoded), symbols 0 to 15.
inline constexpr std::array<std::string_view, 16> kCode4Uncoded = {
    "0000", "0001", "0010", "0011", "0100", "0101", "0110", "0111",
    "1000", "1001", "1010", "1011", "1100", "1101", "1110", "1111"};

/// Number of code options of the words of a length (table 4-18): 2, 3 and 4 options.
///
/// @param[in] length word length, 2, 3 or 4.
/// @return the number of code options, the last one being the uncoded option.
inline int option_count(int length) { return length == 2 ? 2 : (length == 3 ? 3 : 4); }

/// The codeword of a symbol under a code option (tables 4-15, 4-16, 4-17).
///
/// @param[in] length word length, 2, 3 or 4.
/// @param[in] option 0 to option_count(length) - 1; the last one is the uncoded option.
/// @param[in] symbol the symbol, 0 to 2^length - 1.
/// @return the codeword.
inline Bits codeword(int length, int option, int symbol) {
    if (symbol < 0 || option < 0 || option >= option_count(length)) {
        fail("codeword: option or symbol out of range");
    }
    const Size s = static_cast<Size>(symbol);
    if (length == 2 && s < 4) {
        return Bits(option == 0 ? kCode2Option0[s] : kCode2Uncoded[s]);
    }
    if (length == 3 && s < 8) {
        return Bits(option == 0 ? kCode3Option0[s]
                                : (option == 1 ? kCode3Option1[s] : kCode3Uncoded[s]));
    }
    if (length == 4 && s < 16) {
        return Bits(option == 0   ? kCode4Option0[s]
                    : option == 1 ? kCode4Option1[s]
                    : option == 2 ? kCode4Option2[s]
                                  : kCode4Uncoded[s]);
    }
    fail("codeword: symbol out of range");
}

/// Table 4-18: the identifier bits of a code option of words of a length.
///
/// @param[in] length word length, 2, 3 or 4.
/// @param[in] option 0 to option_count(length) - 1; the last one is the uncoded option.
/// @return the ID bits: 0 or 1 (two-bit words); 00, 01 or 11 (three-bit); 00, 01, 10 or 11
///         (four-bit).
inline Bits word_option_id(int length, int option) {
    if (option < 0 || option >= option_count(length)) {
        fail("word_option_id: option out of range");
    }
    if (length == 2) {
        return option == 0 ? "0" : "1";
    }
    if (length == 3) {
        return option == 0 ? "00" : (option == 1 ? "01" : "11");
    }
    return option == 0 ? "00" : (option == 1 ? "01" : (option == 2 ? "10" : "11"));
}

} // namespace testing122::reference

#endif // CCSDS122X0B2_FUZZ_REFMODEL_TABLES_HPP
