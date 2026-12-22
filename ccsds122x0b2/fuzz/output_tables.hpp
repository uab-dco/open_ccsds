// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_tables defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): it checks the tables 4-8 to 4-18 of the core
// against the literal copies in literal_tables.hpp and their consistency (prefix-free codes, Kraft
// sums, permutations, derived columns), and returns the answer to the question of the input as
// text. Input format: format_tables.hpp.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_TABLES_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_TABLES_HPP

#include <ccsds122x0b2/core/bpe_tables.hpp>
#include <ccsds122x0b2/core/dc_tables.hpp>

#include "format_tables.hpp"
#include "literal_tables.hpp"
#include "test_support.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace testing122 {

/// @param[in] word a word of the core.
/// @return its bits as the characters '0' and '1'.
inline std::string bits_text(ccsds122::CodeWord word) {
    std::string text;
    for (unsigned i = 0; i < word.length; ++i) {
        text.push_back(((word.bits >> (word.length - 1U - i)) & 1U) != 0U ? '1' : '0');
    }
    return text;
}

/// @param[in] text the characters '0' and '1'.
/// @return their value.
inline unsigned bits_value(std::string_view text) {
    unsigned value = 0;
    for (const char c : text) {
        // cppcheck-suppress useStlAlgorithm
        value = value * 2 + (c == '1' ? 1U : 0U);
    }
    return value;
}

/// Table 4-8 as printed, with signed arithmetic.
///
/// @param[in] dc BitDepthDC.
/// @param[in] ac BitDepthAC.
/// @return q'.
inline int literal_q_prime(int dc, int ac) {
    if (dc <= 3) {
        return 0;
    }
    const int difference = dc - (1 + ac / 2);
    const bool row2 = difference <= 1;
    const bool row3 = difference > 10;
    require(!(row2 && row3)); // the rows are disjoint
    if (row2) {
        return dc - 3;
    }
    if (row3) {
        return dc - 10;
    }
    return 1 + ac / 2;
}

/// Table 4-10 as printed, by the descending search.
///
/// @param[in] j J.
/// @param[in] n N.
/// @param[in] delta the sum of the mapped values.
/// @return the option: k, or kUncoded.
inline unsigned literal_heuristic(unsigned j, unsigned n, unsigned long long delta) {
    const unsigned long long two_n = 1ULL << n;
    if (64ULL * delta >= 23ULL * j * two_n) {
        return inputfmt::tables::kUncoded;
    }
    if (207ULL * j > 128ULL * delta) {
        return 0;
    }
    if (j * (1ULL << (n + 5)) <= 128ULL * delta + 49ULL * j) {
        return n - 2;
    }
    for (unsigned k = n - 2; k > 0; --k) {
        if (j * (1ULL << (k + 7)) <= 128ULL * delta + 49ULL * j) {
            return k;
        }
    }
    return 0;
}

/// Checks that a set of codes is prefix-free and complete, or at least prefix-free.
///
/// @param[in] codes the code words (as text).
/// @param[in] complete whether the Kraft sum must be exactly 1.
inline void check_prefix_code(const std::vector<std::string> &codes, bool complete) {
    unsigned kraft = 0; // in units of 2^-8
    for (std::size_t a = 0; a < codes.size(); ++a) {
        require(!codes[a].empty() && codes[a].size() <= 8);
        kraft += 1U << (8U - codes[a].size());
        for (std::size_t b = 0; b < codes.size(); ++b) {
            require(a == b || codes[b].compare(0, codes[a].size(), codes[a]) != 0);
        }
    }
    require(complete ? kraft == 256U : kraft <= 256U);
}

/// Table 4-8 and its rows, exhaustively.
inline void check_quantization() {
    for (unsigned dc = 1; dc <= 32; ++dc) {
        for (unsigned ac = 0; ac <= 31; ++ac) {
            require(static_cast<int>(ccsds122::dc_quantization_prime(dc, ac)) ==
                    literal_q_prime(static_cast<int>(dc), static_cast<int>(ac)));
        }
    }
}

/// Table 4-9 against the literal table, and the helper functions of the core.
inline void check_option_ids() {
    for (unsigned n = 2; n <= 10; ++n) {
        const std::size_t column = n == 2 ? 0 : (n <= 4 ? 1 : (n <= 8 ? 2 : 3));
        std::vector<std::string> ids;
        for (unsigned k = 0; k < 9; ++k) {
            const bool exists = literal122::kTable49[k][column] != "-";
            require(ccsds122::is_valid_code_parameter(n, k) == exists);
            if (exists) {
                require(bits_text(ccsds122::code_option_id(n, k)) ==
                        literal122::kTable49[k][column]);
                ids.emplace_back(literal122::kTable49[k][column]);
            }
        }
        require(bits_text(ccsds122::code_option_id(n, ccsds122::kUncodedOption)) ==
                literal122::kTable49[9][column]);
        ids.emplace_back(literal122::kTable49[9][column]);
        require(ccsds122::option_id_length(n) == ids.back().size());
        for (std::size_t a = 0; a < ids.size(); ++a) {
            require(ids[a].size() == ids.back().size());
            for (std::size_t b = a + 1; b < ids.size(); ++b) {
                require(ids[a] != ids[b]);
            }
        }
        // The identifier of k is k in binary, and the uncoded one is all ones.
        for (std::size_t i = 0; i + 1 < ids.size(); ++i) {
            require(bits_value(ids[i]) == i);
        }
        require(bits_value(ids.back()) == (1U << ids.back().size()) - 1U);
    }
}

/// Table 4-10 against the literal rule, for every J, N and sum.
inline void check_heuristic() {
    for (unsigned j = 1; j <= 16; ++j) {
        for (unsigned n = 2; n <= 10; ++n) {
            unsigned previous = 0;
            for (unsigned delta = 0; delta <= j * ((1U << n) - 1U); ++delta) {
                const unsigned option = ccsds122::heuristic_code_option(j, n, delta);
                require(option == literal_heuristic(j, n, delta));
                require(option == ccsds122::kUncodedOption || option <= n - 2);
                // A larger sum never selects a smaller parameter, and uncoded is the largest.
                const unsigned rank = option == ccsds122::kUncodedOption ? 100U : option;
                require(rank >= previous);
                previous = rank;
            }
        }
    }
}

/// Tables 4-11 to 4-14: lengths, impossible values, symbols, permutations and derived columns.
inline void check_symbols() {
    constexpr std::array<ccsds122::WordKind, 6> kKinds = {
        ccsds122::WordKind::TypesP, ccsds122::WordKind::TypesC, ccsds122::WordKind::TypesH,
        ccsds122::WordKind::TranD,  ccsds122::WordKind::TranG,  ccsds122::WordKind::TranH};
    for (std::size_t i = 0; i < kKinds.size(); ++i) {
        const literal122::Row411 &row = literal122::kTable411[i];
        require(ccsds122::max_word_length(kKinds[i]) == static_cast<unsigned>(row.max_length));
        require(ccsds122::has_impossible_value(kKinds[i]) == (row.impossible != "-"));
        for (unsigned length = 2; length <= static_cast<unsigned>(row.max_length); ++length) {
            std::vector<bool> seen(1U << length, false);
            for (unsigned word = 0; word < (1U << length); ++word) {
                int expected = -2;
                if (length == 2) {
                    expected = literal122::kTable412[word];
                } else if (length == 3) {
                    expected = literal122::kTable413[word][i == 3 ? 1 : 0];
                } else {
                    expected = literal122::kTable414[word][(i == 2 || i == 5) ? 1 : 0];
                }
                const unsigned symbol = ccsds122::symbol_of_word(kKinds[i], length, word);
                if (expected < 0) { // the dash: the impossible value, at the maximum length
                    require(symbol == ccsds122::kNoSymbol &&
                            length == static_cast<unsigned>(row.max_length));
                    require(word == 0 && row.impossible != "-" && row.impossible.size() == length);
                    continue;
                }
                require(symbol == static_cast<unsigned>(expected));
                require(symbol < (1U << length) && !seen[symbol]);
                seen[symbol] = true;
            }
            // Permutation of 0 .. 2^length - 1, or of 0 .. 2^length - 2 without the impossible
            // word.
            const bool has_dash = ccsds122::has_impossible_value(kKinds[i]) &&
                                  length == static_cast<unsigned>(row.max_length);
            for (unsigned s = 0; s < (1U << length); ++s) {
                require(seen[s] == (!has_dash || s + 1 < (1U << length)));
            }
        }
    }
    // The tranD, typesH and tranH columns are the main column with the impossible word removed
    // and the symbols above its symbol shifted down.
    for (unsigned word = 1; word < 8; ++word) {
        const int main = literal122::kTable413[word][0];
        const int removed = literal122::kTable413[0][0];
        require(literal122::kTable413[word][1] == (main > removed ? main - 1 : main));
    }
    for (unsigned word = 1; word < 16; ++word) {
        const int main = literal122::kTable414[word][0];
        const int removed = literal122::kTable414[0][0];
        require(literal122::kTable414[word][1] == (main > removed ? main - 1 : main));
    }
}

/// Tables 4-15 to 4-18 against the literal tables, and the properties of the codes.
inline void check_codes() {
    // The reader of the tables as they are printed: the null word, and the longest word.
    require(ccsds122::code_word("").length == 0 && ccsds122::code_word("").bits == 0);
    require(bits_text(ccsds122::code_word("00001000")) == "00001000");
    require(bits_text(ccsds122::code_word("11111111")) == "11111111");
    for (unsigned length = 2; length <= 4; ++length) {
        const std::vector<unsigned> options = inputfmt::tables::code_options(length);
        for (std::size_t o = 0; o < options.size(); ++o) {
            require(ccsds122::is_valid_code_option(length, options[o]));
            std::vector<std::string> codes;
            std::size_t previous_length = 0;
            for (unsigned symbol = 0; symbol < (1U << length); ++symbol) {
                std::string_view text;
                if (length == 2) {
                    text = literal122::kTable415[symbol][o];
                } else if (length == 3) {
                    text = literal122::kTable416[symbol][o];
                } else {
                    text = literal122::kTable417[symbol][o];
                }
                require(bits_text(ccsds122::symbol_code(length, options[o], symbol)) == text);
                codes.emplace_back(text);
                require(text.size() >= previous_length); // codewords in order of increasing length
                previous_length = text.size();
                if (options[o] == ccsds122::uncoded_option(length)) {
                    require(text.size() == length && bits_value(text) == symbol);
                }
            }
            check_prefix_code(codes, true);
        }
        for (unsigned option = 0; option < 6; ++option) { // 4 and 5 exist for no length
            bool listed = false;
            for (const unsigned o : options) {
                listed = listed || o == option;
            }
            require(ccsds122::is_valid_code_option(length, option) == listed);
        }
        require(ccsds122::code_option_count(length) == options.size());
        // Table 4-18: the identifier of an option is its number, in 1 or 2 bits.
        for (std::size_t o = 0; o < options.size(); ++o) {
            std::string_view text;
            if (length == 2) {
                text = literal122::kTable418Length2[o];
            } else if (length == 3) {
                text = literal122::kTable418Length3[o];
            } else {
                text = literal122::kTable418Length4[o];
            }
            require(bits_text(ccsds122::code_option_identifier(length, options[o])) == text);
            require(bits_value(text) == options[o] && text.size() == (length == 2 ? 1U : 2U));
        }
    }
}

/// @param[in] input the bytes of a case of fuzz_tables.
/// @return the answer to its question, one line.
inline std::string tables_output(std::span<const std::uint8_t> input) {
    namespace format = inputfmt::tables;
    const format::Input in = format::parse(input);
    std::string line;
    switch (in.kind) {
    case format::Kind::Quantization: {
        const unsigned q = ccsds122::dc_quantization_prime(in.bit_depth_dc, in.bit_depth_ac);
        require(static_cast<int>(q) == literal_q_prime(static_cast<int>(in.bit_depth_dc),
                                                       static_cast<int>(in.bit_depth_ac)));
        line = "q'=";
        line += std::to_string(q);
        break;
    }
    case format::Kind::OptionId: {
        const std::size_t column = in.n == 2 ? 0 : (in.n <= 4 ? 1 : (in.n <= 8 ? 2 : 3));
        line = bits_text(ccsds122::code_option_id(in.n, in.option));
        require(line ==
                literal122::kTable49[in.option == format::kUncoded ? 9 : in.option][column]);
        break;
    }
    case format::Kind::Heuristic: {
        const unsigned option = ccsds122::heuristic_code_option(in.j, in.n, in.delta);
        require(option == literal_heuristic(in.j, in.n, in.delta));
        if (option == ccsds122::kUncodedOption) {
            line = "uncoded";
        } else {
            line = "k=";
            line += std::to_string(option);
        }
        break;
    }
    case format::Kind::Symbol: {
        static constexpr std::array<ccsds122::WordKind, 6> kKinds = {
            ccsds122::WordKind::TypesP, ccsds122::WordKind::TypesC, ccsds122::WordKind::TypesH,
            ccsds122::WordKind::TranD,  ccsds122::WordKind::TranG,  ccsds122::WordKind::TranH};
        const unsigned symbol = ccsds122::symbol_of_word(kKinds[in.word_kind], in.length, in.word);
        line = symbol == ccsds122::kNoSymbol ? "impossible" : std::to_string(symbol);
        break;
    }
    case format::Kind::Code:
        line = bits_text(ccsds122::symbol_code(in.length, in.option, in.symbol));
        require(!line.empty());
        break;
    case format::Kind::Identifier:
        line = bits_text(ccsds122::code_option_identifier(in.length, in.option));
        break;
    case format::Kind::Every:
        check_quantization();
        check_option_ids();
        check_heuristic();
        check_symbols();
        check_codes();
        line = "all tables consistent";
        break;
    }
    line += "\n";
    return line;
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_TABLES_HPP
