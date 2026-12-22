// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the low-entropy codes of annex B. Input format: format_hybrid_tables.hpp.
//
// Part 1, once per code: the transcribed rows, expanded into strings by the reference model's own
// reading of the notation, have every property that follows from the text, checked here on the
// strings, apart from the checks that the library makes while it builds its tables:
//   - the input symbols are 0 to L_i (all of them used) and X, and X is only ever last;
//   - no input codeword is a prefix of another, none repeats (5.4.3.3.3.3.1 b);
//   - every proper prefix followed by any symbol is a proper prefix or a codeword
//     (5.4.3.3.5.3.4, 5.4.3.3.5.3.5), so there are (L_i + 1) times as many codewords as proper
//     prefixes, plus 1;
//   - the flush table lists exactly the proper prefixes, each once (5.4.3.3.3.3.1 c);
//   - no output codeword is a suffix of another and none repeats (5.4.3.3.1), and they fill the
//     code space (Kraft sum 1); the same for the flush words;
//   - the longest output codeword and flush word of all codes are the bounds that the library
//     states, and the thresholds of table 5-16 decrease with i.
// It also checks a regularity that the standard does not state but that all 32 tables have, and
// that no swap of two codewords of different order keeps: read backwards, the words of a table
// are those of the canonical code of their lengths, the entries of one length taken in order of
// the length of their input and then of their input symbols, X after the digits. It guards the
// transcription; nothing in the coder depends on it.
//
// Part 2: along a walk of input symbols, the steps and flush words of the library agree with a
// lookup of the strings in the tables.
//
// Part 3: walking the library's two decoding trees backwards through an arbitrary bit string
// finds, each time, the one word of the table that ends there, and what it stands for.
//
// Part 4: the table builder of the library, which the compiler runs to make the constant tables,
// gives the same tables when it runs here, and it refuses a copy of the two tables of a code
// with any single defect of the kinds of format_hybrid_tables.hpp.
//
// @req 5.4.3.3.3.3 Annex B
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds123x0b2/core/hybrid_decoder.hpp>
#include <ccsds123x0b2/core/hybrid_tables.hpp>
#include <devtool/fuzz.hpp>

#include "format_hybrid_tables.hpp"
#include "hybrid_reference.hpp"
#include "simple_bit_stream.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <utility>
#include <vector>

namespace {

using testing123::String;

using ccsds123::internal::kLowEntropyLayouts;
using ccsds123::internal::kLowEntropyTables;
using Entries = std::vector<std::pair<String, String>>;
using testing123::require;

/// @return the character of an input symbol index of code `code`.
char symbol_character(unsigned code, unsigned index) {
    return index > reference_hybrid::kLimit[code] ? 'X' : "0123456789ABC"[index];
}

/// @return a number that puts the input symbols in the order 0 to 9, A, B, C, X.
char symbol_rank(char symbol) { return symbol == 'X' ? 'Z' : symbol; }

/// No word of the table is a suffix of another, and together they fill the code space.
void check_suffix_code(const Entries &entries) {
    std::uint64_t kraft = 0;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const String &word = entries[i].second;
        require(!word.empty() && word.size() <= 32U);
        kraft += std::uint64_t{1} << (32U - word.size());
        for (std::size_t j = 0; j < entries.size(); ++j) {
            require(i == j || !entries[j].second.ends_with(word));
        }
    }
    require(kraft == std::uint64_t{1} << 32U);
}

/// The canonical-code regularity of the top of the file.
void check_canonical(Entries entries) {
    std::ranges::sort(entries, [](const auto &a, const auto &b) {
        if (a.second.size() != b.second.size()) {
            return a.second.size() < b.second.size();
        }
        if (a.first.size() != b.first.size()) {
            return a.first.size() < b.first.size();
        }
        return std::ranges::lexicographical_compare(a.first, b.first, {}, symbol_rank, symbol_rank);
    });
    std::uint64_t next = 0;
    std::size_t length = entries.front().second.size();
    for (const auto &[input, word] : entries) {
        next <<= word.size() - length;
        length = word.size();
        const String backwards(word.rbegin(), word.rend());
        require(backwards == reference_hybrid::binary(next, static_cast<unsigned>(length)));
        ++next;
    }
}

/// The properties of the input codewords and of the domain of the flush table.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the two tables of a code, in their order
void check_inputs(unsigned code, const Entries &codewords, const Entries &flush) {
    const unsigned limit = reference_hybrid::kLimit[code];
    testing123::StringSet alphabet;
    for (unsigned s = 0; s <= limit + 1U; ++s) {
        alphabet.insert(String(1, symbol_character(code, s)));
    }
    testing123::StringSet inputs;
    testing123::StringSet proper;
    testing123::StringSet used;
    for (const auto &entry : codewords) {
        const String &input = entry.first;
        require(!input.empty() && inputs.insert(input));
        for (std::size_t i = 0; i < input.size(); ++i) {
            require(alphabet.contains(String(1, input[i])));
            require(input[i] != 'X' || i + 1U == input.size());
            used.insert(String(1, input[i]));
            proper.insert(input.substr(0, i));
        }
    }
    require(used.size() == alphabet.size());
    for (const String &prefix : proper) {
        require(!inputs.contains(prefix)); // no codeword is a prefix of another
        for (const String &symbol : alphabet) {
            const String longer = prefix + symbol;
            require(inputs.contains(longer) != proper.contains(longer));
        }
    }
    require(inputs.size() == proper.size() * (limit + 1U) + 1U);

    testing123::StringSet flushed;
    for (const auto &entry : flush) {
        require(flushed.insert(entry.first));
    }
    require(flushed == proper);
    require(kLowEntropyLayouts[code].prefixes == proper.size());
    require(kLowEntropyLayouts[code].codewords() == inputs.size());
}

/// Part 1 for one code.
void check_code(unsigned code) {
    const Entries codewords =
        reference_hybrid::expand(ccsds123::internal::annex_b::kCodeTables[code]);
    const Entries flush = reference_hybrid::expand(ccsds123::internal::annex_b::kFlushTables[code]);
    check_inputs(code, codewords, flush);
    check_suffix_code(codewords);
    check_suffix_code(flush);
    check_canonical(codewords);
    check_canonical(flush);
}

/// @return the length of the longest word of a table.
std::size_t longest_word(const Entries &entries) {
    return std::ranges::max(entries, {}, [](const auto &entry) { return entry.second.size(); })
        .second.size();
}

/// The worked examples of the introduction of annex B, which say how the notation is read: 7'h1F
/// is 0011111, <7'h1F> is 1111100, and in table B-27 the input codeword 001 gives <7'h(3F+4)>,
/// that is, 1100001. Checked on the reference's reading and on the library's.
void check_examples_of_annex_b() {
    namespace annex_b = ccsds123::internal::annex_b;
    const auto read = [](const annex_b::Row &row) {
        return reference_hybrid::expand(annex_b::Table{.rows = &row, .size = 1U}).front().second;
    };
    require(read(annex_b::entry("", 7, 0x1F)) == "0011111");
    require(read(annex_b::reversed_run(0, 0, "", 7, 0x1F, 0)) == "1111100");
    const auto *example = reference_hybrid::tables().code[13].find("001");
    require(example != nullptr && example->second == "1100001");
    const auto &layout = kLowEntropyLayouts[13];
    unsigned prefix = 0;
    for (unsigned i = 0; i < 3U; ++i) {
        const unsigned symbol = i < 2U ? 0U : 1U;
        const auto &step =
            kLowEntropyTables.steps[layout.first_step + prefix * layout.symbols + symbol];
        require((step.output.length != 0U) == (i == 2U));
        require(i < 2U || (step.output.bits == 0b1100001U && step.output.length == 7U));
        prefix = step.next_prefix;
    }
    // after_zeros() and table_of() make the tables at compile time; here they run.
    annex_b::Row rows[1]; // assigned, so that the compiler does not work the row out itself
    rows[0] = annex_b::after_zeros(3, "X", 7, 0x1F);
    const auto words = reference_hybrid::expand(annex_b::table_of(rows));
    require(words.size() == 1U && words.front().first == "000X" &&
            words.front().second == "0011111");
}

/// The properties that concern all codes together.
bool check_all_codes() {
    std::size_t longest_output = 0;
    std::size_t longest_flush = 0;
    for (std::size_t code = 0; code < 16; ++code) {
        longest_output = std::max(
            longest_output,
            longest_word(reference_hybrid::expand(ccsds123::internal::annex_b::kCodeTables[code])));
        longest_flush =
            std::max(longest_flush, longest_word(reference_hybrid::expand(
                                        ccsds123::internal::annex_b::kFlushTables[code])));
        require(ccsds123::internal::kLowEntropyInputLimit[code] == reference_hybrid::kLimit[code]);
        require(ccsds123::internal::kLowEntropyThreshold[code] ==
                reference_hybrid::kThreshold[code]);
        require(code == 0 ||
                reference_hybrid::kThreshold[code] < reference_hybrid::kThreshold[code - 1U]);
    }
    require(longest_output == ccsds123::internal::kLongestOutputCodeword);
    require(longest_flush == ccsds123::internal::kLongestFlushWord);
    return true;
}

/// @return the input symbols of a prefix number of the library, as characters.
String prefix_text(unsigned code, unsigned prefix) {
    String text;
    while (prefix != 0U) {
        require(text.size() <= 256U);
        const auto &entry =
            kLowEntropyTables.prefixes[kLowEntropyLayouts[code].first_prefix + prefix];
        text.insert(text.begin(), symbol_character(code, entry.last_symbol));
        prefix = entry.shorter;
    }
    return text;
}

String codeword_text(const ccsds123::internal::Codeword &word) {
    return reference_hybrid::binary(word.bits, word.length);
}

/// Part 2.
void check_walk(unsigned code, const std::vector<std::uint8_t> &walk) {
    const auto &layout = kLowEntropyLayouts[code];
    const reference_hybrid::Tables &tables = reference_hybrid::tables();
    String active;
    unsigned prefix = 0;
    for (const std::uint8_t byte : walk) {
        const bool run = (byte & inputfmt::hybrid_tables::kRunFlag) != 0U;
        const unsigned times = run ? (byte & 127U) + 1U : 1U;
        const unsigned symbol = run ? 0U : byte % layout.symbols;
        for (unsigned i = 0; i < times; ++i) {
            const auto &step =
                kLowEntropyTables.steps[layout.first_step + prefix * layout.symbols + symbol];
            active += symbol_character(code, symbol);
            const auto *codeword = tables.code[code].find(active);
            if (codeword != nullptr) {
                require(step.next_prefix == 0U && codeword_text(step.output) == codeword->second);
                active.clear();
            } else {
                require(step.next_prefix != 0U && step.output.length == 0U);
            }
            prefix = step.next_prefix;
            require(prefix_text(code, prefix) == active);
            const auto *flushed = tables.flush[code].find(active);
            require(flushed != nullptr);
            require(codeword_text(kLowEntropyTables.flush_words[layout.first_prefix + prefix]) ==
                    flushed->second);
        }
    }
}

/// @return the entry of the table whose word the stream holds just before the position, by trying
///         them all; there must be exactly one.
const reference_hybrid::Map::Entry &find_suffix(const reference_hybrid::Map &table,
                                                const testing123::SimpleBackwardBitSource &source) {
    const reference_hybrid::Map::Entry *found = nullptr;
    for (const auto &entry : table) {
        const String &word = entry.second;
        const std::uint32_t bits = source.peek_bits_backward(static_cast<unsigned>(word.size()));
        if (reference_hybrid::binary(bits, static_cast<unsigned>(word.size())) == word) {
            require(found == nullptr);
            found = &entry;
        }
    }
    require(found != nullptr);
    return *found;
}

/// Part 3, for one of the two trees of a code.
void check_tree(unsigned code, bool flush_tree, const std::vector<std::uint8_t> &bytes) {
    const auto &layout = kLowEntropyLayouts[code];
    const reference_hybrid::Map &table =
        flush_tree ? reference_hybrid::tables().flush[code] : reference_hybrid::tables().code[code];
    testing123::SimpleBackwardBitSource source(bytes);
    // At most 600 words: more than any table holds.
    for (unsigned i = 0; i < 600U && source.position() > 0; ++i) {
        const auto &expected = find_suffix(table, source);
        const std::int64_t before = source.position();
        const ccsds123::internal::LowEntropyBranch leaf =
            flush_tree
                ? ccsds123::internal::walk_backward(kLowEntropyTables.flush_trees,
                                                    layout.first_flush_branch,
                                                    ccsds123::internal::kLongestFlushWord, source)
                : ccsds123::internal::walk_backward(
                      kLowEntropyTables.output_trees, layout.first_output_branch,
                      ccsds123::internal::kLongestOutputCodeword, source);
        require(leaf.leaf);
        require(before - source.position() == static_cast<std::int64_t>(expected.second.size()));
        String input = prefix_text(code, leaf.target);
        if (!flush_tree) {
            input += symbol_character(code, leaf.symbol);
        }
        require(input == expected.first);
    }
}

/// @return whether two sets of tables are the same.
bool same_tables(const ccsds123::internal::LowEntropyTables &a,
                 const ccsds123::internal::LowEntropyTables &b) {
    const auto same_word = [](const ccsds123::internal::Codeword &x,
                              const ccsds123::internal::Codeword &y) {
        return x.bits == y.bits && x.length == y.length;
    };
    const auto same_branch = [](const ccsds123::internal::LowEntropyBranch &x,
                                const ccsds123::internal::LowEntropyBranch &y) {
        return x.target == y.target && x.symbol == y.symbol && x.leaf == y.leaf;
    };
    return a.well_formed == b.well_formed &&
           std::ranges::equal(a.steps, b.steps,
                              [&same_word](const auto &x, const auto &y) {
                                  return same_word(x.output, y.output) &&
                                         x.next_prefix == y.next_prefix;
                              }) &&
           std::ranges::equal(a.prefixes, b.prefixes,
                              [](const auto &x, const auto &y) {
                                  return x.shorter == y.shorter && x.last_symbol == y.last_symbol;
                              }) &&
           std::ranges::equal(a.flush_words, b.flush_words, same_word) &&
           std::ranges::equal(a.output_trees, b.output_trees, same_branch) &&
           std::ranges::equal(a.flush_trees, b.flush_trees, same_branch);
}

/// The builder at run time makes what the compiler made.
bool check_builder() {
    const auto layouts = ccsds123::internal::make_low_entropy_layouts();
    for (std::size_t code = 0; code < layouts.codes.size(); ++code) {
        require(layouts.codes[code].first_step == kLowEntropyLayouts[code].first_step &&
                layouts.codes[code].prefixes == kLowEntropyLayouts[code].prefixes);
    }
    require(layouts.total.first_step == kLowEntropyTables.steps.size());
    const auto built = std::make_unique<ccsds123::internal::LowEntropyTables>(
        ccsds123::internal::table_builder::build_low_entropy_tables());
    require(built->well_formed && same_tables(*built, kLowEntropyTables));
    return true;
}

/// A copy of the rows of a table with one defect.
class DamagedTable {
  public:
    DamagedTable(const ccsds123::internal::annex_b::Table &table,
                 const inputfmt::hybrid_tables::Input &in, bool damaged)
        : rows_(table.rows, table.rows + table.size) {
        if (damaged) {
            apply(in);
        }
    }

    [[nodiscard]] ccsds123::internal::annex_b::Table table() const {
        return ccsds123::internal::annex_b::Table{.rows = rows_.data(), .size = rows_.size()};
    }

    /// @return whether the copy differs from the table.
    [[nodiscard]] bool changed() const { return changed_; }

  private:
    void apply(const inputfmt::hybrid_tables::Input &in) {
        using inputfmt::hybrid_tables::Damage;
        const std::size_t at = in.row % rows_.size();
        ccsds123::internal::annex_b::Row &row = rows_[at];
        changed_ = true;
        switch (static_cast<Damage>(in.damage % inputfmt::hybrid_tables::kDamageCount)) {
        case Damage::None:
            changed_ = false;
            break;
        case Damage::Value:
            row.hex ^= std::uint32_t{1} << (unsigned{in.position} % row.bits);
            break;
        case Damage::Length:
            row.bits = static_cast<std::uint8_t>(
                in.position % 2U == 0U || row.bits == 1U ? row.bits + 1U : row.bits - 1U);
            break;
        case Damage::Symbol:
            replace_symbol(row, in);
            break;
        case Damage::Delete:
            rows_.erase(rows_.begin() + static_cast<std::ptrdiff_t>(at));
            break;
        case Damage::Duplicate: {
            const ccsds123::internal::annex_b::Row copy = row;
            rows_.push_back(copy);
            break;
        }
        case Damage::FirstRun:
            ++row.first_run;
            break;
        case Damage::LastRun:
            ++row.last_run;
            break;
        }
    }

    void replace_symbol(ccsds123::internal::annex_b::Row &row,
                        const inputfmt::hybrid_tables::Input &in) {
        symbols_ = row.symbols;
        if (symbols_.empty()) {
            changed_ = false;
            return;
        }
        constexpr std::string_view characters = inputfmt::hybrid_tables::kDamageCharacters;
        char &symbol = symbols_[in.position % symbols_.size()];
        const std::size_t shift = 1U + in.choice % (characters.size() - 1U);
        symbol = characters[(characters.find(symbol) + shift) % characters.size()];
        row.symbols = symbols_.c_str();
    }

    std::vector<ccsds123::internal::annex_b::Row> rows_;
    String symbols_; ///< the symbols of the one row that has them replaced
    bool changed_ = false;
};

/// Part 4 for a damaged copy.
void check_damage(unsigned code, const inputfmt::hybrid_tables::Input &in) {
    const bool flush_damaged = in.table % 2U != 0U;
    const DamagedTable codes(ccsds123::internal::annex_b::kCodeTables[code], in, !flush_damaged);
    const DamagedTable flush(ccsds123::internal::annex_b::kFlushTables[code], in, flush_damaged);
    if (!codes.changed() && !flush.changed()) {
        return;
    }
    const auto tables = std::make_unique<ccsds123::internal::LowEntropyTables>();
    require(!ccsds123::internal::table_builder::build_low_entropy_code(*tables, code, codes.table(),
                                                                       flush.table()));
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static const bool all_codes = check_all_codes();
    static const bool builder = check_builder();
    static const bool examples = (check_examples_of_annex_b(), true);
    require(all_codes && builder && examples);
    const auto in = inputfmt::hybrid_tables::parse({data, size});
    const unsigned code = in.code % 16U;
    static std::array<bool, 16> checked = {};
    if (!checked[code]) {
        check_code(code);
        checked[code] = true;
    }
    check_walk(code, in.walk);
    check_tree(code, false, in.bits);
    check_tree(code, true, in.bits);
    check_damage(code, in);
    return 0;
}
