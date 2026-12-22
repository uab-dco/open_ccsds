// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_HYBRID_TABLES_HPP
#define CCSDS123X0B2_CORE_HYBRID_TABLES_HPP

// Hardware-ready core (C++17). Internal, not part of the public interface: table 5-16 and the form
// of the 16 low-entropy codes that the hybrid coder uses. The codes are built at compile time from
// the rows of annex B (hybrid_annex_b.hpp) and become constant tables (ROM in hardware).
//
// An active prefix is a proper prefix of an input codeword (5.4.3.3.3.3), that is, an inner node
// of the tree of input codewords. It is numbered within its code, 0 being the null sequence, and
// the state of a code is that one number:
//   - encoder: step[prefix][symbol] gives either the next active prefix or the output codeword
//     that the symbol completes; flush_word[prefix] is the word of the flush table;
//   - decoder, which reads backwards: a binary tree gives, from the bits before the position, the
//     input codeword as (prefix before its last symbol, last symbol); a second tree does the same
//     for the flush words, giving an active prefix; prefix[p] = (shorter prefix, last symbol)
//     then hands out the remaining symbols one by one, last one first.
//
// While they are built, these properties of the tables are checked, and a table that lacks one of
// them does not compile (static_assert at the end):
//   - the input symbols of code i are 0 to L_i and X (table 5-16, 5.4.3.3.5.3.2);
//   - no input codeword is a prefix of another one, or equal to it (5.4.3.3.3.3.1 b);
//   - the input codewords are complete: every proper prefix followed by any symbol is a proper
//     prefix or a codeword, so that an active prefix can always be extended (5.4.3.3.5.3.4);
//   - X is only ever the last symbol of an input codeword (5.4.3.3.5.3.5, note);
//   - the flush table lists every proper prefix, the null one included, exactly once, and nothing
//     else (5.4.3.3.3.3.1 c);
//   - every value fits in the number of bits of its codeword;
//   - in each code no output codeword is a suffix of another one or equal to it, and every bit
//     string read backwards starts with exactly one of them (5.4.3.3.1). The same holds for the
//     flush words of each code.
// The text asks for the output codewords to be suffix-free; that they are also complete is an
// observation about the tables, which the backward decoder relies on: it then needs no case for
// bits that match no codeword.
//
// @req 5.4.3.3.3.3 Annex B

#include <ccsds123x0b2/core/hybrid_annex_b.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace ccsds123::internal {

/// Number of low-entropy codes. @req 5.4.3.3.3.3.1
inline constexpr unsigned kLowEntropyCodeCount = 16U;

/// L_i, the input symbol limit of each code. @req 5.4.3.3.3.3.1 Table 5-16
inline constexpr std::array<std::uint8_t, kLowEntropyCodeCount> kLowEntropyInputLimit = {
    12, 10, 8, 6, 6, 4, 4, 4, 2, 2, 2, 2, 2, 2, 2, 0};

/// T_i, the threshold of each code, in decreasing order. @req 5.4.3.3.3.3.1 Table 5-16
inline constexpr std::array<std::uint32_t, kLowEntropyCodeCount> kLowEntropyThreshold = {
    303336, 225404, 166979, 128672, 95597, 69670, 50678, 34898,
    23331,  14935,  9282,   5510,   3195,  1928,  1112,  408};

/// Length of the longest output codeword of annex B: the bound of the backward walk.
inline constexpr unsigned kLongestOutputCodeword = 21U;

/// Length of the longest flush word of annex B: the bound of the backward walk.
inline constexpr unsigned kLongestFlushWord = 10U;

/// A binary codeword. Its most significant bit is the first one of the compressed image.
struct Codeword {
    std::uint32_t bits = 0;
    std::uint8_t length = 0; ///< number of bits
};

/// What appending an input symbol to an active prefix does. @req 5.4.3.3.5.3.4 5.4.3.3.5.3.5
struct LowEntropyStep {
    Codeword output;               ///< the completed output codeword; length 0 when none
    std::uint16_t next_prefix = 0; ///< the new active prefix; 0, the null one, after a codeword
};

/// A non-null proper prefix, seen from its end.
struct LowEntropyPrefix {
    std::uint16_t shorter = 0;    ///< the prefix without its last symbol
    std::uint8_t last_symbol = 0; ///< symbol index of its last symbol
};

/// A branch of a binary tree that is walked backwards through the compressed image.
struct LowEntropyBranch {
    /// At a leaf of an output tree: the prefix before the last symbol of the input codeword. At a
    /// leaf of a flush tree: the active prefix. Elsewhere: the next node.
    std::uint16_t target = 0;
    std::uint8_t symbol = 0; ///< at a leaf of an output tree: the last symbol of the codeword
    bool leaf = false;
};

/// Where the tables of one code start in the common arrays, and their shape.
struct LowEntropyLayout {
    std::uint32_t first_prefix = 0;        ///< in prefixes and flush_words
    std::uint32_t first_step = 0;          ///< in steps, `symbols` entries per prefix
    std::uint32_t first_output_branch = 0; ///< in output_trees, two branches per node
    std::uint32_t first_flush_branch = 0;  ///< in flush_trees, two branches per node
    std::uint16_t prefixes = 0;            ///< number of proper prefixes, the null one included
    std::uint8_t symbols = 0;              ///< size of the input alphabet, L_i + 2

    /// @return the number of input codewords, which in a complete tree follows from the others.
    [[nodiscard]] constexpr unsigned codewords() const noexcept {
        return prefixes * (symbols - 1U) + 1U;
    }
};

/// @param[in] table a table of annex B.
/// @return the number of entries that its rows stand for.
[[nodiscard]] constexpr std::uint32_t entry_count(const annex_b::Table &table) noexcept {
    std::uint32_t count = 0;
    for (std::size_t row = 0; row < table.size; ++row) {
        count +=
            static_cast<std::uint32_t>(table.rows[row].last_run - table.rows[row].first_run) + 1U;
    }
    return count;
}

/// The layouts of all codes and the sizes of the common arrays.
struct LowEntropyLayoutSet {
    std::array<LowEntropyLayout, kLowEntropyCodeCount> codes = {};
    /// Where a seventeenth code would start: each first_* member is the size of its array.
    LowEntropyLayout total;
};

/// @return the place and shape of the tables of every code. The number of proper prefixes of a
///         code is the number of entries of its flush table.
[[nodiscard]] constexpr LowEntropyLayoutSet make_low_entropy_layouts() noexcept {
    LowEntropyLayoutSet layouts;
    LowEntropyLayout next;
    for (unsigned code = 0; code < kLowEntropyCodeCount; ++code) {
        next.prefixes = static_cast<std::uint16_t>(entry_count(annex_b::kFlushTables[code]));
        next.symbols = static_cast<std::uint8_t>(kLowEntropyInputLimit[code] + 2U);
        layouts.codes[code] = next;
        next.first_prefix += next.prefixes;
        next.first_step += std::uint32_t{next.prefixes} * next.symbols;
        // A binary tree with n leaves has n - 1 inner nodes of two branches each.
        next.first_output_branch += 2U * (next.codewords() - 1U);
        next.first_flush_branch += 2U * (next.prefixes - 1U);
    }
    layouts.total = next;
    return layouts;
}

/// The layouts and the totals.
inline constexpr LowEntropyLayoutSet kLowEntropyLayoutSet = make_low_entropy_layouts();

/// Layout of every code, indexed by the code index i.
inline constexpr const std::array<LowEntropyLayout, kLowEntropyCodeCount> &kLowEntropyLayouts =
    kLowEntropyLayoutSet.codes;

/// The 16 low-entropy codes in the form that the coder uses.
struct LowEntropyTables {
    std::array<LowEntropyStep, kLowEntropyLayoutSet.total.first_step> steps = {};
    std::array<LowEntropyPrefix, kLowEntropyLayoutSet.total.first_prefix> prefixes = {};
    std::array<Codeword, kLowEntropyLayoutSet.total.first_prefix> flush_words = {};
    std::array<LowEntropyBranch, kLowEntropyLayoutSet.total.first_output_branch> output_trees = {};
    std::array<LowEntropyBranch, kLowEntropyLayoutSet.total.first_flush_branch> flush_trees = {};
    bool well_formed = false; ///< whether every property listed at the top of the file holds
};

namespace table_builder {

/// Not a symbol of the alphabet.
inline constexpr unsigned kNoSymbol = 255U;

/// @param[in] character a symbol as annex B writes it.
/// @param[in] limit L_i of the code.
/// @return the symbol index: the value of a digit up to L_i, L_i + 1 for X, else kNoSymbol.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a character and a number
[[nodiscard]] constexpr unsigned symbol_index(char character, unsigned limit) noexcept {
    if (character == 'X') {
        return limit + 1U;
    }
    unsigned value = kNoSymbol;
    if (character >= '0' && character <= '9') {
        value = static_cast<unsigned>(character - '0');
    } else if (character >= 'A' && character <= 'C') {
        value = static_cast<unsigned>(character - 'A') + 10U;
    }
    return value <= limit ? value : kNoSymbol;
}

/// @param[in] row a row of annex B.
/// @param[in] run r, from the first to the last value of the row.
/// @return the codeword of the entry; of length 0 when the value does not fit its bits.
[[nodiscard]] constexpr Codeword codeword_of(const annex_b::Row &row, unsigned run) noexcept {
    const std::uint32_t value = row.hex + std::uint32_t{row.step} * run;
    Codeword word;
    if (row.bits > kLongestOutputCodeword || (value >> row.bits) != 0U) {
        return word;
    }
    word.length = row.bits;
    if (!row.reversed) {
        word.bits = value;
        return word;
    }
    for (unsigned bit = 0; bit < row.bits; ++bit) {
        word.bits = (word.bits << 1U) | ((value >> bit) & 1U);
    }
    return word;
}

/// Builds the input tree of one code, from the code table, and then assigns the flush table to it.
class InputTreeBuilder {
  public:
    /// The longest run of zeros that is a proper prefix: that of table B-31 before the last
    /// symbol of its longest input codewords.
    static constexpr unsigned kLongestZeroPrefix = 255U;

    /// @param[in,out] tables the tables under construction, with nothing of the code yet.
    /// @param[in] code the code index i.
    constexpr InputTreeBuilder(LowEntropyTables &tables, unsigned code) noexcept
        : tables_(tables), layout_(kLowEntropyLayouts[code]), limit_(kLowEntropyInputLimit[code]) {}

    /// @param[in] codes the code table of the code.
    /// @param[in] flush its flush table.
    /// @return whether the two tables have the properties at the top of the file; the steps,
    ///         prefixes and flush words of the code are then complete.
    [[nodiscard]] constexpr bool build(const annex_b::Table &codes,
                                       const annex_b::Table &flush) noexcept {
        add_table(codes, true);
        check_complete();
        add_table(flush, false);
        check_every_prefix_flushed();
        return ok_;
    }

  private:
    /// @param[in] table the code table or the flush table of the code.
    /// @param[in] is_code_table which of the two.
    constexpr void add_table(const annex_b::Table &table, bool is_code_table) noexcept {
        for (std::size_t row = 0; row < table.size; ++row) {
            const annex_b::Row &entry = table.rows[row];
            for (unsigned run = entry.first_run; run <= entry.last_run && ok_; ++run) {
                if (is_code_table) {
                    add_input_codeword(entry, run);
                } else {
                    add_flush_word(entry, run);
                }
            }
        }
    }

    /// @param[in] prefix a prefix.
    /// @param[in] symbol a symbol index.
    /// @return the step of the two.
    [[nodiscard]] constexpr LowEntropyStep &step(unsigned prefix, unsigned symbol) noexcept {
        return tables_.steps[layout_.first_step + prefix * layout_.symbols + symbol];
    }

    /// Follows a symbol from a prefix to a longer proper prefix, which is made if it does not
    /// exist yet. For the flush table, which comes when the tree is complete, none is ever made:
    /// every symbol after a prefix then leads to a prefix or ends a codeword.
    ///
    /// @param[in] prefix a prefix.
    /// @param[in] symbol a symbol index.
    /// @return the longer prefix; 0 after an error.
    [[nodiscard]] constexpr unsigned follow(unsigned prefix, unsigned symbol) noexcept {
        if (symbol >= layout_.symbols || symbol == limit_ + 1U) {
            ok_ = false; // not in the alphabet, or X before the last symbol
            return 0U;
        }
        LowEntropyStep &next = step(prefix, symbol);
        if (next.output.length != 0U) {
            ok_ = false; // a codeword is a prefix of another one
            return 0U;
        }
        if (next.next_prefix == 0U) {
            if (used_ >= layout_.prefixes) {
                ok_ = false; // more proper prefixes than there are flush entries
                return 0U;
            }
            next.next_prefix = static_cast<std::uint16_t>(used_);
            LowEntropyPrefix &longer = tables_.prefixes[layout_.first_prefix + used_];
            longer.shorter = static_cast<std::uint16_t>(prefix);
            longer.last_symbol = static_cast<std::uint8_t>(symbol);
            ++used_;
        }
        return next.next_prefix;
    }

    /// @param[in] length a number of zeros, at most kLongestZeroPrefix.
    /// @return the prefix 0^{length}. The prefixes of zeros are remembered, so that the long runs
    ///         of the last codes cost little to compile.
    [[nodiscard]] constexpr unsigned zeros(unsigned length) noexcept {
        // No early exit: after an error follow() stays in bounds and ok_ stays false.
        while (known_zeros_ < length) {
            const unsigned longer = follow(zeros_[known_zeros_], 0U);
            ++known_zeros_;
            zeros_[known_zeros_] = static_cast<std::uint16_t>(longer);
        }
        return ok_ ? zeros_[length] : 0U;
    }

    /// Adds one input codeword and its output codeword.
    ///
    /// @param[in] row a row of the code table.
    /// @param[in] run the value of r.
    constexpr void add_input_codeword(const annex_b::Row &row, unsigned run) noexcept {
        const Codeword output = codeword_of(row, run);
        const char *symbols = row.symbols;
        unsigned leading = run;
        if (*symbols == '\0') { // the codeword is 0^{run}: its last symbol is the last zero
            symbols = "0";
            leading = run - 1U; // an empty codeword wraps around and is refused below
        }
        if (output.length == 0U || leading > kLongestZeroPrefix) {
            ok_ = false;
            return;
        }
        unsigned prefix = zeros(leading);
        while (symbols[1] != '\0' && ok_) {
            prefix = follow(prefix, symbol_index(symbols[0], limit_));
            ++symbols;
        }
        const unsigned last = symbol_index(symbols[0], limit_);
        if (!ok_ || last >= layout_.symbols) {
            ok_ = false;
            return;
        }
        LowEntropyStep &end = step(prefix, last);
        if (end.output.length != 0U || end.next_prefix != 0U) {
            ok_ = false; // a repeated codeword, or a codeword that is a prefix of another one
            return;
        }
        end.output = output;
    }

    /// Checks that every proper prefix goes on with every symbol. As many prefixes as the layout
    /// has room for are looked at, so one that was never made fails too.
    constexpr void check_complete() noexcept {
        for (unsigned prefix = 0; prefix < layout_.prefixes && ok_; ++prefix) {
            for (unsigned symbol = 0; symbol < layout_.symbols; ++symbol) {
                const LowEntropyStep &next = step(prefix, symbol);
                ok_ = ok_ && (next.output.length != 0U || next.next_prefix != 0U);
            }
        }
    }

    /// Checks that every proper prefix got a flush word.
    constexpr void check_every_prefix_flushed() noexcept {
        for (unsigned prefix = 0; prefix < layout_.prefixes && ok_; ++prefix) {
            ok_ = tables_.flush_words[layout_.first_prefix + prefix].length != 0U;
        }
    }

    /// Assigns one flush word to its active prefix.
    ///
    /// @param[in] row a row of the flush table.
    /// @param[in] run the value of r.
    constexpr void add_flush_word(const annex_b::Row &row, unsigned run) noexcept {
        const Codeword word = codeword_of(row, run);
        if (word.length == 0U || word.length > kLongestFlushWord || run > known_zeros_) {
            ok_ = false;
            return;
        }
        unsigned prefix = zeros(run);
        for (const char *symbols = row.symbols; *symbols != '\0' && ok_; ++symbols) {
            prefix = follow(prefix, symbol_index(*symbols, limit_));
        }
        Codeword &slot = tables_.flush_words[layout_.first_prefix + prefix];
        if (!ok_ || slot.length != 0U) {
            ok_ = false; // an active prefix listed twice
            return;
        }
        slot = word;
    }

    LowEntropyTables &tables_;
    LowEntropyLayout layout_;
    unsigned limit_;
    unsigned used_ = 1U; ///< prefixes made so far; prefix 0 is the null one
    bool ok_ = true;
    std::array<std::uint16_t, kLongestZeroPrefix + 1U> zeros_ = {}; ///< [n] is 0^{n}
    unsigned known_zeros_ = 0U;
};

/// A binary tree under construction inside one of the two arrays of branches. It holds the
/// codewords of one set with their bits in reverse order, so that it is walked from the end.
///
/// A tree of k nodes has 2 k branches. With n codewords in it without a conflict, k - 1 of them
/// lead to the nodes below the root and n more end at leaves, so k - 1 + n <= 2 k, that is,
/// k >= n - 1. The tree is given room for n - 1 nodes only: n codewords that go in therefore use
/// that many nodes and every branch, and every bit string read backwards then starts with exactly
/// one of them. No separate check of completeness is needed.
template <std::size_t Size> class SuffixTreeBuilder {
  public:
    /// @param[in,out] branches the array that holds the tree.
    /// @param[in] first the first branch of the tree.
    /// @param[in] leaves the number of codewords that will be added, at least 2.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): position and size
    constexpr SuffixTreeBuilder(std::array<LowEntropyBranch, Size> &branches, std::size_t first,
                                unsigned leaves) noexcept
        : branches_(branches), first_(first), nodes_(leaves - 1U) {}

    /// @param[in] word a codeword.
    /// @param[in] leaf what its leaf says; its flag is set here.
    /// @return false when the word is a suffix of one added before, ends with one, or the tree
    ///         would need more nodes than it has.
    [[nodiscard]] constexpr bool add(const Codeword &word, LowEntropyBranch leaf) noexcept {
        unsigned node = 0U;
        for (unsigned depth = 0; depth + 1U < word.length; ++depth) {
            LowEntropyBranch &branch =
                branches_[first_ + 2U * std::size_t{node} + ((word.bits >> depth) & 1U)];
            if (branch.leaf) {
                return false;
            }
            if (branch.target == 0U) { // node 0 is the root, never a target
                if (used_ >= nodes_) {
                    return false;
                }
                branch.target = static_cast<std::uint16_t>(used_);
                ++used_;
            }
            node = branch.target;
        }
        const unsigned last = word.length - 1U;
        LowEntropyBranch &end =
            branches_[first_ + 2U * std::size_t{node} + ((word.bits >> last) & 1U)];
        if (end.leaf || end.target != 0U) {
            return false;
        }
        leaf.leaf = true;
        end = leaf;
        return true;
    }

  private:
    std::array<LowEntropyBranch, Size> &branches_;
    std::size_t first_;
    std::size_t nodes_;
    unsigned used_ = 1U;
};

/// Builds the two decoding trees of one code from its steps and flush words.
///
/// @param[in,out] tables tables whose steps and flush words of the code are complete.
/// @param[in] code the code index i.
/// @return whether the output codewords, and the flush words, are suffix-free and complete.
[[nodiscard]] constexpr bool build_trees(LowEntropyTables &tables, unsigned code) noexcept {
    const LowEntropyLayout &layout = kLowEntropyLayouts[code];
    SuffixTreeBuilder<kLowEntropyLayoutSet.total.first_output_branch> outputs(
        tables.output_trees, layout.first_output_branch, layout.codewords());
    SuffixTreeBuilder<kLowEntropyLayoutSet.total.first_flush_branch> flushes(
        tables.flush_trees, layout.first_flush_branch, layout.prefixes);
    bool ok = true;
    for (unsigned prefix = 0; prefix < layout.prefixes && ok; ++prefix) {
        for (unsigned symbol = 0; symbol < layout.symbols && ok; ++symbol) {
            const Codeword &word =
                tables.steps[layout.first_step + prefix * layout.symbols + symbol].output;
            if (word.length != 0U) {
                LowEntropyBranch leaf;
                leaf.target = static_cast<std::uint16_t>(prefix);
                leaf.symbol = static_cast<std::uint8_t>(symbol);
                ok = outputs.add(word, leaf);
            }
        }
        LowEntropyBranch flush_leaf;
        flush_leaf.target = static_cast<std::uint16_t>(prefix);
        ok = ok && flushes.add(tables.flush_words[layout.first_prefix + prefix], flush_leaf);
    }
    // Exactly layout.codewords() and layout.prefixes words went in: both sets are complete.
    return ok;
}

/// Builds everything of one code from a pair of tables, and checks them. The tables are
/// arguments so that a test can show that tables with a defect are refused.
///
/// @param[in,out] tables the tables under construction, with nothing of the code yet.
/// @param[in] code the code index i, which gives L_i and the place and shape of the result.
/// @param[in] codes the code table of the code.
/// @param[in] flush its flush table.
/// @return whether they have every property at the top of the file.
[[nodiscard]] constexpr bool build_low_entropy_code(LowEntropyTables &tables, unsigned code,
                                                    const annex_b::Table &codes,
                                                    const annex_b::Table &flush) noexcept {
    InputTreeBuilder input(tables, code);
    return input.build(codes, flush) && build_trees(tables, code);
}

/// @return the tables of all 16 codes, with well_formed set when every property holds.
[[nodiscard]] constexpr LowEntropyTables build_low_entropy_tables() noexcept {
    LowEntropyTables tables;
    unsigned good = 0; // the codes are apart: each is built whatever the ones before it gave
    for (unsigned code = 0; code < kLowEntropyCodeCount; ++code) {
        good += static_cast<unsigned>(build_low_entropy_code(
            tables, code, annex_b::kCodeTables[code], annex_b::kFlushTables[code]));
    }
    tables.well_formed = good == kLowEntropyCodeCount;
    return tables;
}

} // namespace table_builder

/// The 16 low-entropy codes.
inline constexpr LowEntropyTables kLowEntropyTables = table_builder::build_low_entropy_tables();

static_assert(kLowEntropyTables.well_formed,
              "a table of annex B lacks one of the properties listed at the top of this file");

} // namespace ccsds123::internal

#endif // CCSDS123X0B2_CORE_HYBRID_TABLES_HPP
