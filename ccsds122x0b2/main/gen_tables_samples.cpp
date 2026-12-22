// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the tables of the standard: the hand-made cases of fuzz_tables, built with its
// input format. Every expected output is written out here as text, read off the printed tables
// 4-8 to 4-18 or worked out by hand from the rules of tables 4-8 and 4-10; none of it is computed
// by the code under test.
//
// Usage: ccsds122x0b2_gen_tables_samples <sample dir> <inventory file>
// for the repository: ccsds122x0b2/sample ccsds122x0b2/doc/vectors-tables.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_tables.hpp"
#include "gen_expected.hpp"

#include <cstdint>
#include <string>

namespace {

namespace tables = inputfmt::tables;
using Bytes = std::vector<std::uint8_t>;

const std::string kHarness = "fuzz_tables";

Bytes quantization(unsigned dc, unsigned ac) {
    tables::Input in;
    in.kind = tables::Kind::Quantization;
    in.bit_depth_dc = dc;
    in.bit_depth_ac = ac;
    return tables::serialize(in);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the fields of a case in their order
Bytes option_id(unsigned n, unsigned option) {
    tables::Input in;
    in.kind = tables::Kind::OptionId;
    in.n = n;
    in.option = option;
    return tables::serialize(in);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the fields of a case in their order
Bytes heuristic(unsigned j, unsigned n, unsigned delta) {
    tables::Input in;
    in.kind = tables::Kind::Heuristic;
    in.j = j;
    in.n = n;
    in.delta = delta;
    return tables::serialize(in);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the fields of a case in their order
Bytes symbol(unsigned word_kind, unsigned length, unsigned word) {
    tables::Input in;
    in.kind = tables::Kind::Symbol;
    in.word_kind = word_kind;
    in.length = length;
    in.word = word;
    return tables::serialize(in);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the fields of a case in their order
Bytes code(unsigned length, unsigned option, unsigned symbol_value) {
    tables::Input in;
    in.kind = tables::Kind::Code;
    in.length = length;
    in.option = option;
    in.symbol = symbol_value;
    return tables::serialize(in);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the fields of a case in their order
Bytes identifier(unsigned length, unsigned option) {
    tables::Input in;
    in.kind = tables::Kind::Identifier;
    in.length = length;
    in.option = option;
    return tables::serialize(in);
}

/// Table 4-8: q' = 0 for BitDepthDC <= 3; BitDepthDC - 3 if BitDepthDC - (1 + floor(AC / 2)) <= 1;
/// BitDepthDC - 10 if that difference is above 10; otherwise 1 + floor(AC / 2).
void add_quantization_cases(gen122::Cases &cases) {
    const auto add = [&cases](unsigned dc, unsigned ac, unsigned q, const std::string &why) {
        cases.add_worked(kHarness, "table_4_8",
                         "BitDepthDC " + gen::num(dc) + ", BitDepthAC " + gen::num(ac) + ": " + why,
                         quantization(dc, ac), "q'=" + gen::num(q) + "\n");
    };
    add(1, 0, 0, "BitDepthDC at most 3");
    add(3, 31, 0, "BitDepthDC 3, whatever BitDepthAC");
    add(4, 0, 1, "difference 3, last row: 1 + 0");
    add(4, 10, 1, "negative difference, second row: 4 - 3");
    add(12, 10, 6, "first segment of Example 1 of 120.1-G-3, last row: 1 + 5");
    add(8, 12, 5, "difference 1, second row: 8 - 3");
    add(9, 12, 7, "difference 2, last row: 1 + 6");
    add(13, 4, 3, "difference 10, last row: 1 + 2");
    add(14, 4, 4, "difference 11, third row: 14 - 10");
    add(32, 0, 22, "largest BitDepthDC, third row: 32 - 10");
    add(16, 31, 13, "BitDepthAC 31, difference 0, second row: 16 - 3");
    add(32, 31, 22, "difference 16, third row: 32 - 10");
}

/// Table 4-9.
void add_option_id_cases(gen122::Cases &cases) {
    const auto add = [&cases](unsigned n, unsigned option, const std::string &bits) {
        const std::string name =
            option == tables::kUncoded ? std::string("uncoded") : "k = " + gen::num(option);
        cases.add_worked(kHarness, "table_4_9", "N = " + gen::num(n) + ", " + name,
                         option_id(n, option), bits + "\n");
    };
    add(2, 0, "0");
    add(2, tables::kUncoded, "1");
    add(3, 2, "10");
    add(4, 0, "00");
    add(4, 1, "01");
    add(4, tables::kUncoded, "11");
    add(5, 6, "110");
    add(8, 0, "000");
    add(8, 3, "011");
    add(8, tables::kUncoded, "111");
    add(9, 7, "0111");
    add(10, 8, "1000");
    add(10, tables::kUncoded, "1111");
}

/// Table 4-10, worked from the inequalities with J = 16, N = 4 (uncoded when 64 delta >= 5888,
/// that is delta >= 92; k = 0 while 128 delta < 3312, that is delta <= 25; k = N - 2 = 2 when
/// 8192 <= 128 delta + 784, that is delta >= 58), with J = 15, N = 2 and with J = 1, N = 10.
void add_heuristic_cases(gen122::Cases &cases) {
    const auto add = [&cases](unsigned j, unsigned n, unsigned delta, const std::string &result) {
        cases.add_worked(kHarness, "table_4_10",
                         "J = " + gen::num(j) + ", N = " + gen::num(n) + ", sum " + gen::num(delta),
                         heuristic(j, n, delta), result + "\n");
    };
    add(16, 4, 0, "k=0");
    add(16, 4, 25, "k=0");
    add(16, 4, 26, "k=1");
    add(16, 4, 57, "k=1");
    add(16, 4, 58, "k=2");
    add(16, 4, 91, "k=2");
    add(16, 4, 92, "uncoded");
    add(16, 4, 240, "uncoded");
    // N = 2: N - 2 = 0, so only k = 0 or uncoded; 64 delta >= 23 * 15 * 4 = 1380, delta >= 22.
    add(15, 2, 0, "k=0");
    add(15, 2, 21, "k=0");
    add(15, 2, 22, "uncoded");
    // N = 10, J = 1: uncoded from 64 delta >= 23552, delta >= 368; k = 8 when 32768 <= 128 delta +
    // 49, delta >= 256; k = 7 below that while 16384 <= 128 delta + 49, delta >= 128; k = 0 while
    // 207 > 128 delta, delta <= 1.
    add(1, 10, 0, "k=0");
    add(1, 10, 1, "k=0");
    add(1, 10, 2, "k=1"); // 207 > 256 fails; 2^(k+7) <= 305 holds for k = 0, 1
    add(1, 10, 255, "k=7");
    add(1, 10, 256, "k=8");
    add(1, 10, 367, "k=8");
    add(1, 10, 368, "uncoded");
}

/// Tables 4-12 to 4-14, read off the printed tables.
void add_symbol_cases(gen122::Cases &cases) {
    const auto add = [&cases](unsigned kind, const char *kind_name, unsigned length, unsigned word,
                              const std::string &result) {
        cases.add_worked(kHarness, "tables_4_12_to_4_14",
                         std::string(kind_name) + ", " + gen::num(length) + "-bit word " +
                             gen::num(word),
                         symbol(kind, length, word), result + "\n");
    };
    add(0, "typesP", 2, 0, "0"); // 00 -> 0
    add(0, "typesP", 2, 1, "2"); // 01 -> 2
    add(0, "typesP", 2, 2, "1"); // 10 -> 1
    add(0, "typesP", 2, 3, "3"); // 11 -> 3
    add(0, "typesP", 3, 0, "1"); // 000 -> 1
    add(0, "typesP", 3, 2, "0"); // 010 -> 0
    add(0, "typesP", 3, 7, "7"); // 111 -> 7
    add(3, "tranD", 3, 0, "impossible");
    add(3, "tranD", 3, 1, "3"); // 001 -> 3
    add(3, "tranD", 3, 2, "0"); // 010 -> 0
    add(3, "tranD", 3, 7, "6"); // 111 -> 6
    add(4, "tranG", 3, 1, "4"); // 001 -> 4
    add(1, "typesC", 4, 0, "10");
    add(1, "typesC", 4, 7, "12");
    add(1, "typesC", 4, 15, "15");
    add(2, "typesH", 4, 0, "impossible");
    add(2, "typesH", 4, 7, "11");
    add(2, "typesH", 4, 11, "12");
    add(5, "tranH", 4, 15, "14");
    add(5, "tranH", 4, 14, "10");
}

/// Tables 4-15 to 4-18, read off the printed tables.
void add_code_cases(gen122::Cases &cases) {
    const auto add = [&cases](unsigned length, unsigned option, unsigned sym,
                              const std::string &bits) {
        cases.add_worked(kHarness, "tables_4_15_to_4_17",
                         gen::num(length) + "-bit words, code option " + gen::num(option) +
                             ", symbol " + gen::num(sym),
                         code(length, option, sym), bits + "\n");
    };
    add(2, 0, 0, "1");
    add(2, 0, 3, "000");
    add(2, 1, 2, "10");
    add(3, 0, 3, "00000");
    add(3, 0, 6, "000110");
    add(3, 0, 7, "000111");
    add(3, 1, 4, "0010");
    add(3, 1, 6, "0000");
    add(3, 3, 5, "101");
    add(4, 0, 4, "0000000");
    add(4, 0, 15, "00001111");
    add(4, 1, 6, "000000");
    add(4, 1, 12, "0001100");
    add(4, 2, 4, "0100");
    add(4, 2, 12, "00000");
    add(4, 3, 9, "1001");
    const auto add_id = [&cases](unsigned length, unsigned option, const std::string &bits) {
        cases.add_worked(kHarness, "table_4_18",
                         gen::num(length) + "-bit words, identifier of code option " +
                             gen::num(option),
                         identifier(length, option), bits + "\n");
    };
    add_id(2, 0, "0");
    add_id(2, 1, "1");
    add_id(3, 0, "00");
    add_id(3, 1, "01");
    add_id(3, 3, "11");
    add_id(4, 0, "00");
    add_id(4, 2, "10");
    add_id(4, 3, "11");
}

} // namespace

// NOLINTNEXTLINE(readability-function-size): a list of hand-made cases
int main(int argc, char **argv) {
    gen122::Cases cases;
    add_quantization_cases(cases);
    add_option_id_cases(cases);
    add_heuristic_cases(cases);
    add_symbol_cases(cases);
    add_code_cases(cases);
    const tables::Input every;
    cases.add_worked(
        kHarness, "exhaustive",
        "every consistency check of tables 4-8 to 4-18 (checked against the printed tables)",
        tables::serialize(every), "all tables consistent\n");
    const gen122::Module module{.title = "Hand-made vectors of the tables 4-8 to 4-18",
                                .program = "ccsds122x0b2_gen_tables_samples",
                                .harnesses = {kHarness}};
    return gen122::run_generator_with_expected(module, cases, argc, argv);
}
