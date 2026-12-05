// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_CODE_WORD_HPP
#define CCSDS122X0B2_CORE_CODE_WORD_HPP

// Hardware-ready core (C++17). A binary code word of at most eight bits and a constexpr reader of
// the words as they are printed in the tables of the standard, so that a table in the source can
// be compared with the printed one by eye.

#include <ccsds122x0b2/core/contracts.hpp>

#include <cstdint>

namespace ccsds122 {

/// A string of at most eight bits.
struct CodeWord {
    std::uint8_t length = 0; ///< number of bits, 0 to 8
    std::uint8_t bits = 0;   ///< the value, first bit transmitted is the most significant
};

/// Reads a word written as the characters '0' and '1' (the empty text is the null word).
///
/// @param[in] text the bits, at most eight characters, each '0' or '1', then the end of the
/// string.
/// @return the word.
[[nodiscard]] constexpr CodeWord code_word(const char *text) noexcept {
    // cppcheck-suppress-begin arrayIndexOutOfBoundsCond ; the loop stops at the terminator or at 8
    CodeWord word;
    unsigned i = 0;
    while (i < 8U && text[i] != '\0') {
        internal::assert_binary_digit(text[i]);
        word.bits = static_cast<std::uint8_t>((static_cast<unsigned>(word.bits) << 1U) |
                                              (text[i] == '1' ? 1U : 0U));
        ++i;
        word.length = static_cast<std::uint8_t>(i);
    }
    // cppcheck-suppress-end arrayIndexOutOfBoundsCond
    return word;
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_CODE_WORD_HPP
