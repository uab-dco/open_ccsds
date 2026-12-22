// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_BPE_TABLES_HPP
#define CCSDS122X0B2_CORE_BPE_TABLES_HPP

// Hardware-ready core (C++17). Tables 4-11 to 4-18 of the standard: maximum lengths and impossible
// values of the words of the bit plane coder, the mapping of words to symbols, the variable-length
// codes of the symbols, and the identifiers of the code options (4.5.3.2, 4.5.3.3).
//
// Tables are written as printed, so that they can be compared with the standard by eye. The
// option numbers are those of the tables: option 1 is the uncoded option of the two-bit words and
// option 3 that of the three and four-bit words.

#include <ccsds122x0b2/core/code_word.hpp>
#include <ccsds122x0b2/core/contracts.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace ccsds122 {

/// The words that stages 1 to 3 may entropy code (4.5.3.1.9).
enum class WordKind : std::uint8_t {
    TypesP, ///< typesb[P]
    TypesC, ///< typesb[Ci]
    TypesH, ///< typesb[Hij]
    TranD,  ///< tranD
    TranG,  ///< tranG
    TranH,  ///< tranHi
};

/// Returned by symbol_of_word for the impossible value of a word.
inline constexpr std::uint8_t kNoSymbol = 0xFFU;

/// @req 4.5.3.2.1 table 4-11 Maximum length of a word that is entropy coded.
///
/// @param[in] kind the word.
/// @return 3 for typesb[P], tranD and tranG; 4 for typesb[Ci], typesb[Hij] and tranHi.
[[nodiscard]] constexpr unsigned max_word_length(WordKind kind) noexcept {
    // In the order typesP typesC typesH tranD tranG tranH.
    constexpr std::array<unsigned, 6> kMaxLengths = {3U, 4U, 4U, 3U, 3U, 4U};
    return kMaxLengths[static_cast<std::size_t>(kind)];
}

/// @req 4.5.3.2.1 table 4-11 Whether a word has an impossible value at its maximum length.
///
/// @param[in] kind the word.
/// @return true for typesb[Hij] (0000), tranD (000) and tranHi (0000); the value is zero.
[[nodiscard]] constexpr bool has_impossible_value(WordKind kind) noexcept {
    return kind == WordKind::TypesH || kind == WordKind::TranD || kind == WordKind::TranH;
}

namespace internal {

/// Table 4-12, indexed by the word.
inline constexpr std::array<std::uint8_t, 4> kSymbols2 = {0U, 2U, 1U, 3U};

/// Table 4-13, first symbol column (typesb[P], typesb[Ci], typesb[Hij], tranG, tranHi).
inline constexpr std::array<std::uint8_t, 8> kSymbols3 = {1U, 4U, 0U, 5U, 2U, 6U, 3U, 7U};
/// Table 4-13, second symbol column (tranD); the word 000 has the dash.
inline constexpr std::array<std::uint8_t, 8> kSymbols3TranD = {kNoSymbol, 3U, 0U, 4U,
                                                               1U,        5U, 2U, 6U};

/// Table 4-14, first symbol column (typesb[Ci]).
inline constexpr std::array<std::uint8_t, 16> kSymbols4 = {10U, 1U, 3U, 6U,  2U, 5U,  9U,  12U,
                                                           0U,  8U, 7U, 13U, 4U, 14U, 11U, 15U};
/// Table 4-14, second symbol column (typesb[Hij], tranHi); the word 0000 has the dash.
inline constexpr std::array<std::uint8_t, 16> kSymbols4Hij = {
    kNoSymbol, 1U, 3U, 6U, 2U, 5U, 9U, 11U, 0U, 8U, 7U, 12U, 4U, 13U, 10U, 14U};

} // namespace internal

/// @req 4.5.3.2.3 tables 4-12, 4-13, 4-14 Maps a word to its symbol.
///
/// @param[in] kind the word.
/// @param[in] length the length of the word in bits, 2 to max_word_length(kind).
/// @param[in] word the word as a number, below 2^length, first bit most significant.
/// @return the symbol, or kNoSymbol for the impossible value of the word (only at the maximum
/// length of a word for which has_impossible_value holds).
[[nodiscard]] constexpr std::uint8_t symbol_of_word(WordKind kind, unsigned length,
                                                    unsigned word) noexcept {
    internal::assert_in_range(length, 2U, max_word_length(kind));
    internal::assert_precondition(word < (1U << length));
    if (length == 2U) {
        return internal::kSymbols2[word];
    }
    if (length == 3U) {
        return kind == WordKind::TranD ? internal::kSymbols3TranD[word] : internal::kSymbols3[word];
    }
    return (kind == WordKind::TypesH || kind == WordKind::TranH) ? internal::kSymbols4Hij[word]
                                                                 : internal::kSymbols4[word];
}

/// @req 4.5.3.3.2 Number of code options of the words of a length.
///
/// @param[in] length 2, 3 or 4.
/// @return 2, 3 or 4.
[[nodiscard]] constexpr unsigned code_option_count(unsigned length) noexcept {
    internal::assert_in_range(length, 2U, 4U);
    return length;
}

/// @req 4.5.3.3.2 tables 4-15 to 4-17 The option number of the uncoded option.
///
/// @param[in] length 2, 3 or 4.
/// @return 1 for two-bit words (table 4-15), 3 for the others.
[[nodiscard]] constexpr unsigned uncoded_option(unsigned length) noexcept {
    internal::assert_in_range(length, 2U, 4U);
    return length == 2U ? 1U : 3U;
}

/// @req 4.5.3.3.2 Whether an option number exists for words of a length.
///
/// @param[in] length 2, 3 or 4.
/// @param[in] option an option number, 0 to 3.
/// @return true for options 0 and 1 of two-bit words, 0, 1 and 3 of three-bit words, and 0 to 3
/// of four-bit words.
[[nodiscard]] constexpr bool is_valid_code_option(unsigned length, unsigned option) noexcept {
    internal::assert_in_range(length, 2U, 4U);
    return option < 4U && (length == 4U || option != 2U) && (length != 2U || option < 2U);
}

namespace internal {

/// Table 4-15, code option 0, indexed by symbol.
inline constexpr std::array<CodeWord, 4> kCodes2Option0 = {code_word("1"), code_word("01"),
                                                           code_word("001"), code_word("000")};
/// Table 4-15, code option 1 (uncoded).
inline constexpr std::array<CodeWord, 4> kCodes2Option1 = {code_word("00"), code_word("01"),
                                                           code_word("10"), code_word("11")};

/// Table 4-16, code option 0.
inline constexpr std::array<CodeWord, 8> kCodes3Option0 = {
    code_word("1"),     code_word("01"),    code_word("001"),    code_word("00000"),
    code_word("00001"), code_word("00010"), code_word("000110"), code_word("000111")};
/// Table 4-16, code option 1.
inline constexpr std::array<CodeWord, 8> kCodes3Option1 = {
    code_word("10"),   code_word("11"),   code_word("010"),  code_word("011"),
    code_word("0010"), code_word("0011"), code_word("0000"), code_word("0001")};
/// Table 4-16, code option 3 (uncoded).
inline constexpr std::array<CodeWord, 8> kCodes3Option3 = {
    code_word("000"), code_word("001"), code_word("010"), code_word("011"),
    code_word("100"), code_word("101"), code_word("110"), code_word("111")};

/// Table 4-17, code option 0.
inline constexpr std::array<CodeWord, 16> kCodes4Option0 = {
    code_word("1"),        code_word("01"),       code_word("001"),      code_word("0001"),
    code_word("0000000"),  code_word("0000001"),  code_word("0000010"),  code_word("0000011"),
    code_word("00001000"), code_word("00001001"), code_word("00001010"), code_word("00001011"),
    code_word("00001100"), code_word("00001101"), code_word("00001110"), code_word("00001111")};
/// Table 4-17, code option 1.
inline constexpr std::array<CodeWord, 16> kCodes4Option1 = {
    code_word("10"),      code_word("11"),      code_word("010"),     code_word("011"),
    code_word("0010"),    code_word("0011"),    code_word("000000"),  code_word("000001"),
    code_word("000010"),  code_word("000011"),  code_word("000100"),  code_word("000101"),
    code_word("0001100"), code_word("0001101"), code_word("0001110"), code_word("0001111")};
/// Table 4-17, code option 2.
inline constexpr std::array<CodeWord, 16> kCodes4Option2 = {
    code_word("100"),   code_word("101"),   code_word("110"),   code_word("111"),
    code_word("0100"),  code_word("0101"),  code_word("0110"),  code_word("0111"),
    code_word("00100"), code_word("00101"), code_word("00110"), code_word("00111"),
    code_word("00000"), code_word("00001"), code_word("00010"), code_word("00011")};
/// Table 4-17, code option 3 (uncoded).
inline constexpr std::array<CodeWord, 16> kCodes4Option3 = {
    code_word("0000"), code_word("0001"), code_word("0010"), code_word("0011"),
    code_word("0100"), code_word("0101"), code_word("0110"), code_word("0111"),
    code_word("1000"), code_word("1001"), code_word("1010"), code_word("1011"),
    code_word("1100"), code_word("1101"), code_word("1110"), code_word("1111")};

} // namespace internal

/// @req 4.5.3.3.1 tables 4-15, 4-16, 4-17 The variable-length code of a symbol.
///
/// @param[in] length the length of the words, 2, 3 or 4.
/// @param[in] option a code option for which is_valid_code_option(length, option) holds.
/// @param[in] symbol the symbol, below 2^length.
/// @return the code word.
[[nodiscard]] constexpr CodeWord symbol_code(unsigned length, unsigned option,
                                             unsigned symbol) noexcept {
    internal::assert_in_range(length, 2U, 4U);
    internal::assert_precondition(is_valid_code_option(length, option));
    internal::assert_precondition(symbol < (1U << length));
    if (length == 2U) {
        return option == 0U ? internal::kCodes2Option0[symbol] : internal::kCodes2Option1[symbol];
    }
    if (length == 3U) {
        if (option == 0U) {
            return internal::kCodes3Option0[symbol];
        }
        return option == 1U ? internal::kCodes3Option1[symbol] : internal::kCodes3Option3[symbol];
    }
    switch (option) {
    case 0U:
        return internal::kCodes4Option0[symbol];
    case 1U:
        return internal::kCodes4Option1[symbol];
    case 2U:
        return internal::kCodes4Option2[symbol];
    default:
        break;
    }
    return internal::kCodes4Option3[symbol];
}

/// @req 4.5.3.3.4 table 4-18 The identifier of a code option, sent before the first code word of
/// a length within a gaggle.
///
/// @param[in] length the length of the words, 2, 3 or 4.
/// @param[in] option a code option for which is_valid_code_option(length, option) holds.
/// @return one bit for two-bit words (0 option 0, 1 uncoded); two bits for the others (00 option
/// 0, 01 option 1, 10 option 2, 11 uncoded).
[[nodiscard]] constexpr CodeWord code_option_identifier(unsigned length, unsigned option) noexcept {
    internal::assert_in_range(length, 2U, 4U);
    internal::assert_precondition(is_valid_code_option(length, option));
    if (length == 2U) {
        return option == 0U ? code_word("0") : code_word("1");
    }
    switch (option) {
    case 0U:
        return code_word("00");
    case 1U:
        return code_word("01");
    case 2U:
        return code_word("10");
    default:
        break;
    }
    return code_word("11");
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_BPE_TABLES_HPP
