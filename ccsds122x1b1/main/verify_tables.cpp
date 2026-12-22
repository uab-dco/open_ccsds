// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Verification tool of ccsds122x1b1: compares the library with the reference tables that come from
// outside (not in the repository):
//   weights  pot_lookup_table.csv: t, p, sqrt(2) and the six weights of every Omega, B and C
//            against pairwise_intermediates() and pairwise_weights() (equations 41 to 49);
//   lut      annex-luts/luts/lut-Omega-<N>.tex: the same weights, the sign s and the sign of C,
//            laid out as the tables of the annex, against the same functions;
//   pot      output.csv: the range of the inputs and outputs of the pairwise operations, per level,
//            Omega and bit depth, against the operations of pairwise_op.hpp (the core has no range
//            function, so the ranges are derived by running the operations), and against table 5-2
//            of CCSDS 120.3-G-1;
//   iwt      output_dynamic_range_expansion.txt: the range of the five-level IWT per bit depth,
//            against iwt_forward_five() on extreme inputs (the core has no range function either),
//            and against table 5-1 of CCSDS 120.3-G-1.
//
// Usage: ccsds122x1b1_verify_tables DIRECTORY [weights] [lut] [pot] [iwt] [--partial]
// DIRECTORY holds the four files and the extracted annex-luts folder
// (ccsds122x1b1/sample/private/lut in the repository). Without part names, every part runs. A part
// whose file is absent is skipped (with the reason). --partial accepts tables that do not cover
// every Omega, B, C, level and bit depth (the synthetic test of the tool); without it an incomplete
// table is a failure.
//
// Exit status: 0 when something was compared and nothing failed, 1 when a comparison failed,
// 2 for a wrong command line, 77 when the directory is absent or nothing was compared (ctest then
// reports the test as skipped). Differences are never an early exit: every row is compared and the
// counts are given per column and per Omega.
//
// Tool code: the STL is used freely.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
// Tool code: plain loops read more clearly than the algorithms that cppcheck suggests.
// cppcheck-suppress-file useStlAlgorithm
#include "verify_tables_report.hpp"

#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/iwt_1d.hpp>
#include <ccsds122x1b1/core/pairwise_op.hpp>
#include <ccsds122x1b1/core/pairwise_weights.hpp>
#include <ccsds122x1b1/core/sample_types.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using ccsds122x1::PairKind;
using ccsds122x1::PairwiseOperation;
using verify122::Report;
using Int = std::int64_t;

constexpr int kExitSkipped = 77;
constexpr int kExitUsage = 2;
constexpr unsigned kOmegaMin = 9;
constexpr unsigned kOmegaMax = 16;
constexpr Int kMinBitDepth = 2;  // output.csv: bit depth of the signed input of the POT
constexpr Int kMaxBitDepth = 17; // idem, n + U + 1 for n + U = 1 to 16
constexpr Int kLevels = 16;      // levels of the POT for NZ up to 2^16
constexpr std::size_t kCsvColumnCount = 12;
constexpr std::size_t kRangeColumnCount = 12;
constexpr std::size_t kLutGroupCount = 4;
constexpr std::size_t kLutFieldsPerGroup = 6;
/// A box with at most this many values per side is searched exhaustively, else at its extremes
/// and near zero (the ranges found are then a subset of the reachable ones).
constexpr Int kExhaustiveSide = 20;
constexpr std::size_t kIwtLength = 256;

// ---------------------------------------------------------------------------------------------
// Text helpers

/// @param[in] text a number with optional spaces around it.
/// @return its value, or nothing when it is not a whole number.
std::optional<Int> parse_int(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) {
        text.remove_suffix(1);
    }
    Int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || error != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

/// @param[in] line a line.
/// @param[in] separator the character between fields.
/// @return the fields, which may be empty.
std::vector<std::string_view> split(std::string_view line, char separator) {
    std::vector<std::string_view> fields;
    while (true) {
        const std::size_t at = line.find(separator);
        fields.push_back(line.substr(0, at));
        if (at == std::string_view::npos) {
            return fields;
        }
        line.remove_prefix(at + 1);
    }
}

/// @param[in] text any text.
/// @return the text without spaces, tabs and carriage returns at both ends.
std::string_view trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) {
        text.remove_suffix(1);
    }
    return text;
}

/// @param[in] path a text file.
/// @return its lines, or nothing when it cannot be read.
std::optional<std::vector<std::string>> read_lines(const fs::path &path) {
    std::ifstream in(path);
    if (!in) {
        return std::nullopt;
    }
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line)) {
        lines.push_back(line);
    }
    return lines;
}

/// @param[in] omega an Omega.
/// @return the group name used in the counts.
std::string omega_group(Int omega) { return "omega " + std::to_string(omega); }

/// The options of the command line.
struct Options {
    bool partial = false;
};

/// @param[in] omega a valid Omega.
/// @return the number of values of C, 2^(Omega-1).
std::size_t c_count(unsigned omega) { return std::size_t{1} << (omega - 1U); }

/// @param[in] ours our value.
/// @param[in] theirs the value in the file.
/// @return " (ours X, file Y)".
std::string versus(Int ours, Int theirs) {
    return "ours " + std::to_string(ours) + ", file " + std::to_string(theirs);
}

// ---------------------------------------------------------------------------------------------
// Part weights: pot_lookup_table.csv

constexpr std::array<const char *, kCsvColumnCount> kCsvColumns = {"omega",
                                                                   "B",
                                                                   "C",
                                                                   "t",
                                                                   "p",
                                                                   "hat_sqrt2",
                                                                   "w1_balanced",
                                                                   "w2_balanced",
                                                                   "w3_balanced",
                                                                   "w1_unbalanced",
                                                                   "w2_unbalanced",
                                                                   "w3_unbalanced"};

/// @return the header line that the file must have.
std::string csv_header() {
    std::string text;
    for (const char *name : kCsvColumns) {
        text += text.empty() ? "" : ",";
        text += name;
    }
    return text;
}

/// Compares one row of the table with our computation.
///
/// @param[in,out] report the results.
/// @param[in] line_number the line of the file, for the messages.
/// @param[in] row the twelve numbers of the row, with valid parameters.
void compare_csv_row(Report &report, std::size_t line_number,
                     const std::array<Int, kCsvColumnCount> &row) {
    const auto omega = static_cast<unsigned>(row[0]);
    const auto b = static_cast<std::int32_t>(row[1]);
    const auto c = static_cast<std::int32_t>(row[2]);
    const std::string where = "line " + std::to_string(line_number) + " (omega " +
                              std::to_string(omega) + ", B " + std::to_string(b) + ", C " +
                              std::to_string(c) + ")";
    const auto q = ccsds122x1::pairwise_intermediates(omega, b, c);
    const auto bal = ccsds122x1::pairwise_weights(omega, b, c, false, PairKind::Balanced);
    const auto unb = ccsds122x1::pairwise_weights(omega, b, c, false, PairKind::Unbalanced);
    const std::array<Int, kCsvColumnCount> ours = {row[0], row[1], row[2], q.t,    q.p,    q.sqrt2,
                                                   bal.w1, bal.w2, bal.w3, unb.w1, unb.w2, unb.w3};
    for (std::size_t k = 3; k < kCsvColumnCount; ++k) {
        const std::string check = std::string("csv column ") + kCsvColumns.at(k);
        if (ours.at(k) == row.at(k)) {
            report.pass(check);
        } else {
            report.fail(check, omega_group(omega), where + ": " + versus(ours.at(k), row.at(k)));
        }
    }
}

/// @param[in] row a parsed row.
/// @return whether Omega, B and C are inside the ranges of the standard.
bool csv_parameters_valid(const std::array<Int, kCsvColumnCount> &row) {
    if (row[0] < kOmegaMin || row[0] > kOmegaMax || (row[1] != 1 && row[1] != -1)) {
        return false;
    }
    const auto omega = static_cast<unsigned>(row[0]);
    return row[2] >= ccsds122x1::min_training_c(omega) &&
           row[2] <= ccsds122x1::max_training_c(omega);
}

/// @param[in,out] report the results.
/// @param[in] seen the (Omega, B, C) found, with their number of rows.
/// @param[in] options the options.
void check_csv_coverage(Report &report, const std::map<std::array<Int, 3>, std::size_t> &seen,
                        const Options &options) {
    std::map<Int, std::size_t> rows_by_omega;
    for (const auto &[key, count] : seen) {
        ++rows_by_omega[key[0]];
        if (count > 1) {
            report.fail("csv coverage", omega_group(key[0]),
                        "row repeated " + std::to_string(count) + " times: B " +
                            std::to_string(key[1]) + ", C " + std::to_string(key[2]));
        }
    }
    for (unsigned omega = kOmegaMin; omega <= kOmegaMax; ++omega) {
        const std::size_t expected = 2U * c_count(omega);
        const std::size_t found = rows_by_omega[omega];
        if (found == expected) {
            report.pass("csv coverage");
        } else if (options.partial) {
            report.skip("csv coverage", "partial table accepted: omega " + std::to_string(omega) +
                                            " has " + std::to_string(found) + " of " +
                                            std::to_string(expected) + " rows");
        } else {
            report.fail("csv coverage", omega_group(omega),
                        "rows found " + std::to_string(found) + ", expected " +
                            std::to_string(expected));
        }
    }
}

/// @param[in,out] report the results.
/// @param[in] directory the folder of the files.
/// @param[in] options the options.
void run_weights(Report &report, const fs::path &directory, const Options &options) {
    const fs::path file = directory / "pot_lookup_table.csv";
    const auto lines = read_lines(file);
    if (!lines) {
        report.skip("csv header", "file absent: pot_lookup_table.csv");
        return;
    }
    if (lines->empty() || trim(lines->front()) != csv_header()) {
        report.fail("csv header", "file", "the first line is not " + csv_header());
        return;
    }
    report.pass("csv header");
    std::map<std::array<Int, 3>, std::size_t> seen;
    for (std::size_t i = 1; i < lines->size(); ++i) {
        const std::vector<std::string_view> fields = split((*lines)[i], ',');
        std::array<Int, kCsvColumnCount> row{};
        bool good = fields.size() == kCsvColumnCount;
        for (std::size_t k = 0; good && k < kCsvColumnCount; ++k) {
            const auto value = parse_int(fields[k]);
            good = value.has_value();
            row.at(k) = value.value_or(0);
        }
        if (!good) {
            report.fail("csv row format", "file", "line " + std::to_string(i + 1));
        } else if (!csv_parameters_valid(row)) {
            report.fail("csv parameters", "file",
                        "line " + std::to_string(i + 1) + ": omega, B or C outside the standard");
        } else {
            ++seen[{row[0], row[1], row[2]}];
            compare_csv_row(report, i + 1, row);
        }
    }
    check_csv_coverage(report, seen, options);
}

// ---------------------------------------------------------------------------------------------
// Part lut: annex-luts/luts/lut-Omega-<N>.tex

/// What one group of six columns of a row of the annex tables says, and what we compute.
struct LutGroup {
    Int b = 1;
    PairKind kind = PairKind::Balanced;
};

/// The four groups of columns of a row, in order: balanced with B = 1, balanced with B = -1,
/// unbalanced with B = 1, unbalanced with B = -1 (inferred from the values).
constexpr std::array<LutGroup, kLutGroupCount> kLutGroups = {
    LutGroup{.b = 1, .kind = PairKind::Balanced}, LutGroup{.b = -1, .kind = PairKind::Balanced},
    LutGroup{.b = 1, .kind = PairKind::Unbalanced},
    LutGroup{.b = -1, .kind = PairKind::Unbalanced}};

/// @param[in] folder a folder that may hold the tables.
/// @param[in] omega the precision.
/// @return the path of the table of that Omega.
fs::path lut_file(const fs::path &folder, unsigned omega) {
    return folder / ("lut-Omega-" + std::to_string(omega) + ".tex");
}

/// @param[in] directory the folder of the files.
/// @return the folder that holds lut-Omega-<N>.tex, or an empty path.
fs::path find_lut_folder(const fs::path &directory) {
    for (const fs::path &candidate :
         {directory / "annex-luts" / "luts", directory / "luts", directory}) {
        if (fs::exists(lut_file(candidate, kOmegaMin))) {
            return candidate;
        }
    }
    for (const fs::path &candidate :
         {directory / "annex-luts" / "luts", directory / "luts", directory}) {
        if (fs::is_directory(candidate)) {
            return candidate;
        }
    }
    return {};
}

/// Compares the six columns of one group.
///
/// @param[in,out] report the results.
/// @param[in] omega the precision.
/// @param[in] fields the six fields: C, w1, w2, w3, y or n, + or -.
/// @param[in] group the kind of the group.
/// @param[in] where the place in the file, for the messages.
void compare_lut_group(Report &report, unsigned omega, std::span<const std::string_view> fields,
                       const LutGroup &group, const std::string &where) {
    const auto c = parse_int(fields[0]);
    const auto w1 = parse_int(fields[1]);
    const auto w2 = parse_int(fields[2]);
    const auto w3 = parse_int(fields[3]);
    const std::string flag(trim(fields[4]));
    const std::string sign(trim(fields[5]));
    if (!c || !w1 || !w2 || !w3 || *c < ccsds122x1::min_training_c(omega) ||
        *c > ccsds122x1::max_training_c(omega)) {
        report.fail("lut row format", omega_group(omega), where + ": a number is not valid");
        return;
    }
    const auto ours =
        ccsds122x1::pairwise_weights(omega, static_cast<std::int32_t>(group.b),
                                     static_cast<std::int32_t>(*c), false, group.kind);
    const std::array<std::pair<const char *, std::pair<Int, Int>>, 3> weights = {
        {{"lut w1", {ours.w1, *w1}}, {"lut w2", {ours.w2, *w2}}, {"lut w3", {ours.w3, *w3}}}};
    for (const auto &[name, values] : weights) {
        if (values.first == values.second) {
            report.pass(name);
        } else {
            report.fail(name, omega_group(omega),
                        where + " C " + std::to_string(*c) + ": " +
                            versus(values.first, values.second));
        }
    }
    const std::string want_flag = *c >= 0 ? "y" : "n";
    const std::string want_sign = ours.s == 1 ? "+" : "-";
    for (const auto &[name, want, got] : {std::tuple<const char *, std::string, std::string>{
                                              "lut flag (y = C >= 0)", want_flag, flag},
                                          {"lut sign s (no flip)", want_sign, sign}}) {
        if (want == got) {
            report.pass(name);
        } else {
            std::string why = where;
            why += " C " + std::to_string(*c);
            why += ": ours " + want;
            why += ", file " + got;
            report.fail(name, omega_group(omega), why);
        }
    }
}

/// Compares one row of an annex table (24 fields in four groups).
///
/// @param[in,out] report the results.
/// @param[in] omega the precision.
/// @param[in] line the text of the row.
/// @param[in] where the place in the file, for the messages.
/// @return the value of C of the row, when the row is well formed.
std::optional<Int> compare_lut_row(Report &report, unsigned omega, std::string_view line,
                                   const std::string &where) {
    line = trim(line);
    if (line.size() >= 2 && line.substr(line.size() - 2) == "\\\\") {
        line.remove_suffix(2);
    }
    const std::vector<std::string_view> fields = split(line, '&');
    if (fields.size() != kLutGroupCount * kLutFieldsPerGroup) {
        report.fail("lut row format", omega_group(omega),
                    where + ": " + std::to_string(fields.size()) + " fields, expected 24");
        return std::nullopt;
    }
    const auto c = parse_int(fields[0]);
    for (std::size_t g = 0; g < kLutGroupCount; ++g) {
        const std::span<const std::string_view> group(fields.data() + (g * kLutFieldsPerGroup),
                                                      kLutFieldsPerGroup);
        if (parse_int(group[0]) != c) {
            report.fail("lut row format", omega_group(omega),
                        where + ": the four groups do not start with the same C");
            return std::nullopt;
        }
        compare_lut_group(report, omega, group, kLutGroups.at(g), where);
    }
    return c;
}

/// @param[in,out] report the results.
/// @param[in] folder the folder of the tables.
/// @param[in] omega the precision.
/// @param[in] options the options.
void run_lut_file(Report &report, const fs::path &folder, unsigned omega, const Options &options) {
    const auto lines = read_lines(lut_file(folder, omega));
    if (!lines) {
        report.skip("lut file",
                    "file absent: lut-Omega-<N>.tex for omega " + std::to_string(omega));
        return;
    }
    report.pass("lut file");
    std::set<Int> seen;
    for (std::size_t i = 0; i < lines->size(); ++i) {
        if (trim((*lines)[i]).empty()) {
            continue;
        }
        const auto c =
            compare_lut_row(report, omega, (*lines)[i],
                            "omega " + std::to_string(omega) + " line " + std::to_string(i + 1));
        if (c && !seen.insert(*c).second) {
            report.fail("lut coverage", omega_group(omega),
                        "C " + std::to_string(*c) + " repeated");
        }
    }
    if (seen.size() == c_count(omega)) {
        report.pass("lut coverage");
    } else if (options.partial) {
        report.skip("lut coverage", "partial table accepted: omega " + std::to_string(omega) +
                                        " has " + std::to_string(seen.size()) + " of " +
                                        std::to_string(c_count(omega)) + " rows");
    } else {
        report.fail("lut coverage", omega_group(omega),
                    "rows found " + std::to_string(seen.size()) + ", expected " +
                        std::to_string(c_count(omega)));
    }
}

/// @param[in,out] report the results.
/// @param[in] directory the folder of the files.
/// @param[in] options the options.
void run_lut(Report &report, const fs::path &directory, const Options &options) {
    const fs::path folder = find_lut_folder(directory);
    if (folder.empty()) {
        report.skip("lut file", "folder absent: annex-luts/luts (extract annex-luts.tar.xz)");
        return;
    }
    for (unsigned omega = kOmegaMin; omega <= kOmegaMax; ++omega) {
        run_lut_file(report, folder, omega, options);
    }
}

// ---------------------------------------------------------------------------------------------
// Ranges

/// A closed interval of integers, both ends included.
struct Range {
    Int lo = 0;
    Int hi = 0;
    bool operator==(const Range &) const = default;
};

/// @param[in] lo the smallest value.
/// @param[in] hi the largest value.
/// @return the range lo to hi.
constexpr Range make_range(Int lo, Int hi) { return Range{.lo = lo, .hi = hi}; }

/// @param[in] lo the smallest value.
/// @param[in] hi the largest value.
/// @return the smallest b >= 1 such that -2^(b-1) <= lo and hi <= 2^(b-1) - 1.
Int signed_bits(Int lo, Int hi) {
    Int bits = 1;
    while (lo < -ccsds122x1::power_of_two(static_cast<unsigned>(bits - 1)) ||
           hi >= ccsds122x1::power_of_two(static_cast<unsigned>(bits - 1))) {
        ++bits;
    }
    return bits;
}

/// @param[in] a a range.
/// @param[in] b a range.
/// @return the smallest range that holds both.
Range hull(const Range &a, const Range &b) {
    return make_range(std::min(a.lo, b.lo), std::max(a.hi, b.hi));
}

/// How the range in the file relates to the one that we found.
enum class Fit : std::uint8_t { Equal, DataWider, DataNarrower, Mixed };

/// @param[in] data the range of the file.
/// @param[in] ours the range that we found (a subset of the reachable values).
/// @return how they relate.
Fit classify(const Range &data, const Range &ours) {
    if (data == ours) {
        return Fit::Equal;
    }
    if (data.lo <= ours.lo && data.hi >= ours.hi) {
        return Fit::DataWider;
    }
    if (data.lo >= ours.lo && data.hi <= ours.hi) {
        return Fit::DataNarrower;
    }
    return Fit::Mixed;
}

/// @param[in] range a range.
/// @return "[lo, hi]".
std::string show(const Range &range) {
    return "[" + std::to_string(range.lo) + ", " + std::to_string(range.hi) + "]";
}

/// Table 5-2 of CCSDS 120.3-G-1: the largest bit depth of T for the POT.
///
/// @param[in] n_plus_u n + U, 1 to 16.
/// @param[in] omega the precision.
/// @return the bit depth.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the two indices of the table
Int table_5_2(Int n_plus_u, unsigned omega) {
    switch (n_plus_u) {
    case 1:
        return 4;
    case 2:
        return omega == kOmegaMin ? 5 : 7;
    case 3:
        return 7;
    case 4:
        return omega == kOmegaMin ? 7 : 8;
    case 5:
        return 8;
    default:
        return n_plus_u + 3;
    }
}

/// Table 5-1 of CCSDS 120.3-G-1: the largest bit depth of T for the IWT.
///
/// @param[in] n_plus_u n + U, 1 to 24.
/// @return the bit depth, 10 up to n + U = 8, else n + U + 2.
Int table_5_1(Int n_plus_u) { return std::max<Int>(n_plus_u + 2, 10); }

// ---------------------------------------------------------------------------------------------
// Part pot: output.csv

/// The operations of one precision and kind, for every B and every C, without flip.
using OperationList = std::vector<PairwiseOperation>;

/// The operation lists, made once per precision and kind.
class OperationTables {
  public:
    /// @param[in] omega the precision.
    /// @param[in] kind balanced or unbalanced.
    /// @return every operation of B = -1 and 1 and every C, with flip false.
    const OperationList &get(unsigned omega, PairKind kind) {
        OperationList &list = tables_[{omega, kind == PairKind::Balanced ? 0U : 1U}];
        if (list.empty()) {
            for (const std::int32_t b : {-1, 1}) {
                for (Int c = ccsds122x1::min_training_c(omega);
                     c <= ccsds122x1::max_training_c(omega); ++c) {
                    list.push_back(ccsds122x1::make_pairwise_operation(
                        omega, b, static_cast<std::int32_t>(c), false, kind));
                }
            }
        }
        return list;
    }

  private:
    std::map<std::pair<unsigned, unsigned>, OperationList> tables_;
};

/// @param[in] box the range of both inputs.
/// @return the values of the inputs to try: all of them for a small box, else the extremes and
///         the values near zero.
std::vector<Int> input_values(const Range &box) {
    std::vector<Int> values;
    if (box.hi - box.lo + 1 <= kExhaustiveSide) {
        for (Int v = box.lo; v <= box.hi; ++v) {
            values.push_back(v);
        }
        return values;
    }
    std::set<Int> chosen;
    for (const Int v : {box.lo, box.lo + 1, Int{-1}, Int{0}, Int{1}, box.hi - 1, box.hi}) {
        if (v >= box.lo && v <= box.hi) {
            chosen.insert(v);
        }
    }
    values.assign(chosen.begin(), chosen.end());
    return values;
}

/// The outputs of an operation list over a box.
struct OutputRanges {
    Range principal;
    Range detail;
    bool exhaustive = false;
};

/// @param[in] operations the operations.
/// @param[in] box the range of both inputs.
/// @return the ranges of the principal and detail outputs of every operation on every pair of
///         inputs that is tried.
OutputRanges output_ranges(const OperationList &operations, const Range &box) {
    const std::vector<Int> values = input_values(box);
    OutputRanges out;
    out.exhaustive = box.hi - box.lo + 1 <= kExhaustiveSide;
    out.principal = make_range(box.hi, box.lo);
    out.detail = make_range(box.hi, box.lo);
    bool first = true;
    for (const PairwiseOperation &op : operations) {
        for (const Int x : values) {
            for (const Int y : values) {
                const auto result = ccsds122x1::pairwise_forward_sample(op, x, y);
                const Range p = make_range(result.principal, result.principal);
                const Range d = make_range(result.detail, result.detail);
                out.principal = first ? p : hull(out.principal, p);
                out.detail = first ? d : hull(out.detail, d);
                first = false;
            }
        }
    }
    return out;
}

/// The levels of one (bit depth, Omega) block of output.csv.
struct PotBlock {
    Int bit_depth = 0;
    Int omega = 0;
    std::map<Int, std::array<Int, kRangeColumnCount>> levels;
};

/// @param[in] lines the lines of output.csv.
/// @param[in,out] report the results (format failures).
/// @return the blocks of the file, in order of appearance.
std::vector<PotBlock> parse_pot_blocks(const std::vector<std::string> &lines, Report &report) {
    std::vector<PotBlock> blocks;
    Int bit_depth = 0;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string_view line = trim(lines[i]);
        if (line.empty() || line.starts_with("\"Level\"")) {
            continue;
        }
        const std::size_t comma = line.find(',');
        if (line.starts_with("\"Bitdepth=\"") && comma != std::string_view::npos) {
            bit_depth = parse_int(line.substr(comma + 1)).value_or(0);
        } else if (line.starts_with("\"For Omega=\"") && comma != std::string_view::npos) {
            blocks.push_back(PotBlock{.bit_depth = bit_depth,
                                      .omega = parse_int(line.substr(comma + 1)).value_or(0),
                                      .levels = {}});
        } else {
            const std::vector<std::string_view> fields = split(line, ',');
            std::array<Int, kRangeColumnCount> row{};
            bool good = !blocks.empty() && fields.size() == kRangeColumnCount + 1U;
            for (std::size_t k = 1; good && k < fields.size(); ++k) {
                const auto value = parse_int(fields[k]);
                good = value.has_value();
                row.at(k - 1U) = value.value_or(0);
            }
            const auto level = good ? parse_int(fields[0]) : std::nullopt;
            if (level) {
                blocks.back().levels[*level] = row;
            } else {
                report.fail("output.csv row format", "file", "line " + std::to_string(i + 1));
            }
        }
    }
    return blocks;
}

/// The columns of a level row: the ranges of the inputs, then of the outputs of each kind.
struct LevelRanges {
    Range input;          ///< both inputs of the operations of the level
    Range previous_input; ///< columns 3 and 4 of the file: the input range of the level before
    Range balanced_principal;
    Range balanced_detail;
    Range unbalanced_principal;
    Range unbalanced_detail;
};

/// @param[in] row the twelve numbers of a level.
/// @return the same, as ranges.
LevelRanges level_ranges(const std::array<Int, kRangeColumnCount> &row) {
    return LevelRanges{.input = make_range(row[0], row[1]),
                       .previous_input = make_range(row[2], row[3]),
                       .balanced_principal = make_range(row[4], row[5]),
                       .balanced_detail = make_range(row[6], row[7]),
                       .unbalanced_principal = make_range(row[8], row[9]),
                       .unbalanced_detail = make_range(row[10], row[11])};
}

/// Compares one range of the file with ours.
///
/// @param[in,out] report the results.
/// @param[in] name the check, without the leading "pot range ".
/// @param[in] where the place, for the messages.
/// @param[in] omega the precision.
/// @param[in] data the range in the file.
/// @param[in] ours the range that we found.
/// @param[in] exhaustive whether ours is every reachable value (else a subset).
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the name and the place are texts
void compare_range(Report &report, const std::string &name, const std::string &where, Int omega,
                   const Range &data, const Range &ours, bool exhaustive) {
    const std::string check = "pot range " + name;
    const Fit fit = classify(data, ours);
    const std::string how = exhaustive ? " (exhaustive search)" : " (sampled search)";
    if (fit == Fit::Equal) {
        report.pass(check);
        report.note(check + ": file equals ours" + how);
    } else if (fit == Fit::DataWider) {
        report.pass(check);
        report.note(check + ": file wider than ours" + how);
    } else {
        report.fail(check, omega_group(omega),
                    where + ": the file excludes values that are reachable: file " + show(data) +
                        ", ours " + show(ours));
    }
}

/// @param[in,out] report the results.
/// @param[in,out] tables the operation lists.
/// @param[in] block the block.
/// @param[in] level the level.
/// @param[in] ranges the numbers of the file for that level.
/// @return our ranges of the four outputs, for the bit depth check.
std::array<Range, 4> compare_level_outputs(Report &report, OperationTables &tables,
                                           const PotBlock &block, Int level,
                                           const LevelRanges &ranges) {
    const auto omega = static_cast<unsigned>(block.omega);
    const std::string where = "bit depth " + std::to_string(block.bit_depth) + ", omega " +
                              std::to_string(block.omega) + ", level " + std::to_string(level);
    const OutputRanges bal = output_ranges(tables.get(omega, PairKind::Balanced), ranges.input);
    const OutputRanges unb = output_ranges(tables.get(omega, PairKind::Unbalanced), ranges.input);
    compare_range(report, "balanced principal", where, block.omega, ranges.balanced_principal,
                  bal.principal, bal.exhaustive);
    compare_range(report, "balanced detail", where, block.omega, ranges.balanced_detail, bal.detail,
                  bal.exhaustive);
    compare_range(report, "unbalanced principal", where, block.omega, ranges.unbalanced_principal,
                  unb.principal, unb.exhaustive);
    compare_range(report, "unbalanced detail", where, block.omega, ranges.unbalanced_detail,
                  unb.detail, unb.exhaustive);
    return {bal.principal, bal.detail, unb.principal, unb.detail};
}

/// Checks that the input ranges of a level follow from those of the level before (a property of
/// the file alone).
///
/// @param[in,out] report the results.
/// @param[in] block the block.
/// @param[in] level the level.
/// @param[in] now the numbers of the level.
/// @param[in] before the numbers of the level before, or null for level 1.
void check_level_inputs(Report &report, const PotBlock &block, Int level, const LevelRanges &now,
                        const LevelRanges *before) {
    const std::string where = "bit depth " + std::to_string(block.bit_depth) + ", omega " +
                              std::to_string(block.omega) + ", level " + std::to_string(level);
    const Int half = ccsds122x1::power_of_two(static_cast<unsigned>(block.bit_depth - 1));
    Range expected_input = make_range(-half, half - 1);
    Range expected_previous = expected_input;
    if (before != nullptr) {
        expected_input = hull(before->input, before->balanced_principal);
        expected_previous = before->input;
    }
    const std::string check = level == 1 ? "pot input of level 1 is the signed depth"
                                         : "pot input of a level follows the level before";
    if (now.input == expected_input) {
        report.pass(check);
    } else {
        report.fail(check, omega_group(block.omega),
                    where + ": file " + show(now.input) + ", expected " + show(expected_input));
    }
    // Columns 3 and 4 are the input range of the level before in all but 22 of the 2048 rows, where
    // they are a little wider (the hull with its negation); anything narrower is a failure.
    const std::string previous_check =
        "pot columns 3 and 4 hold the input range of the level before";
    const Fit fit = classify(now.previous_input, expected_previous);
    if (fit == Fit::Equal || fit == Fit::DataWider) {
        report.pass(previous_check);
        if (fit == Fit::DataWider) {
            report.note(previous_check + ": the file is wider");
        }
    } else {
        report.fail(previous_check, omega_group(block.omega),
                    where + ": file " + show(now.previous_input) + ", expected " +
                        show(expected_previous));
    }
}

/// Compares the bit depths of one block with table 5-2 of CCSDS 120.3-G-1.
///
/// @param[in,out] report the results.
/// @param[in] block the block.
/// @param[in] data_bits the largest bit depth of the ranges of the file.
/// @param[in] ours_bits the largest bit depth of our ranges, with the outputs also negated (flip).
void check_table_5_2(Report &report, const PotBlock &block, Int data_bits, Int ours_bits) {
    const Int table = table_5_2(block.bit_depth - 1, static_cast<unsigned>(block.omega));
    const std::string where = "bit depth " + std::to_string(block.bit_depth) + " (n + U " +
                              std::to_string(block.bit_depth - 1) + "), omega " +
                              std::to_string(block.omega);
    if (ours_bits <= table) {
        report.pass("pot table 5-2: ours fit");
    } else {
        report.fail("pot table 5-2: ours fit", omega_group(block.omega),
                    where + ": ours need " + std::to_string(ours_bits) + " bits, table " +
                        std::to_string(table));
    }
    if (block.levels.size() != static_cast<std::size_t>(kLevels)) {
        report.skip("pot table 5-2: file equals", "block without the 16 levels");
    } else if (data_bits == table) {
        report.pass("pot table 5-2: file equals");
    } else {
        report.fail("pot table 5-2: file equals", omega_group(block.omega),
                    where + ": file needs " + std::to_string(data_bits) + " bits, table " +
                        std::to_string(table));
    }
}

/// @param[in,out] report the results.
/// @param[in,out] tables the operation lists.
/// @param[in] block the block.
void check_pot_block(Report &report, OperationTables &tables, const PotBlock &block) {
    Int data_bits = 0;
    Int ours_bits = 0;
    std::optional<LevelRanges> before;
    for (const auto &[level, row] : block.levels) {
        const LevelRanges now = level_ranges(row);
        check_level_inputs(report, block, level, now, before ? &*before : nullptr);
        const std::array<Range, 4> ours = compare_level_outputs(report, tables, block, level, now);
        for (const Range &r : {now.balanced_principal, now.balanced_detail,
                               now.unbalanced_principal, now.unbalanced_detail}) {
            data_bits = std::max(data_bits, signed_bits(r.lo, r.hi));
        }
        for (const Range &r : ours) {
            // The flip changes the sign of both outputs, so the range with it is the hull of the
            // range and its negation.
            ours_bits =
                std::max(ours_bits, signed_bits(std::min(r.lo, -r.hi), std::max(r.hi, -r.lo)));
        }
        before = now;
    }
    check_table_5_2(report, block, data_bits, ours_bits);
}

/// @param[in,out] report the results.
/// @param[in] blocks the blocks of the file.
/// @param[in] options the options.
void check_pot_coverage(Report &report, const std::vector<PotBlock> &blocks,
                        const Options &options) {
    std::set<std::pair<Int, Int>> seen;
    for (const PotBlock &block : blocks) {
        if (!seen.emplace(block.bit_depth, block.omega).second) {
            report.fail("pot coverage", omega_group(block.omega),
                        "block repeated: bit depth " + std::to_string(block.bit_depth));
        }
        if (block.levels.size() == static_cast<std::size_t>(kLevels) || options.partial) {
            report.pass("pot coverage");
        } else {
            report.fail("pot coverage", omega_group(block.omega),
                        "bit depth " + std::to_string(block.bit_depth) + " has " +
                            std::to_string(block.levels.size()) + " levels, expected 16");
        }
    }
    for (Int depth = kMinBitDepth; depth <= kMaxBitDepth; ++depth) {
        for (Int omega = kOmegaMin; omega <= kOmegaMax; ++omega) {
            if (seen.contains({depth, omega})) {
                continue;
            }
            const std::string text = "block absent: bit depth " + std::to_string(depth) +
                                     ", omega " + std::to_string(omega);
            if (options.partial) {
                report.skip("pot coverage", "partial table accepted: some blocks absent");
            } else {
                report.fail("pot coverage", omega_group(omega), text);
            }
        }
    }
}

/// @param[in,out] report the results.
/// @param[in] directory the folder of the files.
/// @param[in] options the options.
void run_pot(Report &report, const fs::path &directory, const Options &options) {
    const auto lines = read_lines(directory / "output.csv");
    if (!lines) {
        report.skip("pot coverage", "file absent: output.csv");
        return;
    }
    const std::vector<PotBlock> blocks = parse_pot_blocks(*lines, report);
    OperationTables tables;
    for (const PotBlock &block : blocks) {
        if (block.omega < kOmegaMin || block.omega > kOmegaMax || block.bit_depth < 1 ||
            block.bit_depth > kMaxBitDepth) {
            report.fail("output.csv row format", "file",
                        "block with bit depth " + std::to_string(block.bit_depth) + " and omega " +
                            std::to_string(block.omega));
        } else {
            check_pot_block(report, tables, block);
        }
    }
    check_pot_coverage(report, blocks, options);
}

// ---------------------------------------------------------------------------------------------
// Part iwt: output_dynamic_range_expansion.txt

/// One record of the file.
struct IwtRecord {
    Int input_bitdepth = 0;
    Range input;
    Range output;
    Int output_bitdepth = 0;
    Int range_expansion = 0;
};

/// @param[in] lines the lines of the file.
/// @param[in,out] report the results (format failures).
/// @return the records, in order of appearance.
std::vector<IwtRecord> parse_iwt_records(const std::vector<std::string> &lines, Report &report) {
    std::vector<IwtRecord> records;
    IwtRecord current;
    std::set<std::string> seen;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string_view line = trim(lines[i]);
        const std::size_t at = line.find(":=");
        if (at == std::string_view::npos) {
            continue;
        }
        const std::string name(trim(line.substr(0, at)));
        const auto value = parse_int(line.substr(at + 2));
        if (!value) {
            report.fail("iwt file format", "file", "line " + std::to_string(i + 1));
            continue;
        }
        seen.insert(name);
        if (name == "input_bitdepth") {
            current.input_bitdepth = *value;
        } else if (name == "input_min") {
            current.input.lo = *value;
        } else if (name == "input_max") {
            current.input.hi = *value;
        } else if (name == "output_min") {
            current.output.lo = *value;
        } else if (name == "output_max") {
            current.output.hi = *value;
        } else if (name == "output_bitdepth") {
            current.output_bitdepth = *value;
        } else if (name == "range_expansion") {
            records.push_back(current);
            if (seen.size() != 7U) {
                report.fail("iwt file format", "file",
                            "record before line " + std::to_string(i + 1) +
                                " does not have the seven fields");
            }
            seen.clear();
            records.back().range_expansion = *value;
        }
    }
    return records;
}

/// What the five-level IWT can reach, found by search.
struct IwtReach {
    Range outputs;
};

/// @param[in,out] values the sequence, replaced by its transform.
/// @param[in,out] scratch memory for the transform.
/// @param[in,out] reach the range of all outputs seen so far.
/// @param[in] target the output whose value is being maximized.
/// @return the value of the target output.
Int transform_and_note(std::vector<Int> &values, std::vector<Int> &scratch, IwtReach &reach,
                       std::size_t target) {
    ccsds122x1::iwt_forward_five(ccsds122x1::ArrayView<Int>(values.data(), values.size()),
                                 ccsds122x1::ArrayView<Int>(scratch.data(), scratch.size()));
    for (const Int v : values) {
        reach.outputs = hull(reach.outputs, make_range(v, v));
    }
    return values[target];
}

/// Coordinate ascent: starting with every input at the minimum, each input in turn is set to the
/// other extreme when that increases (sign 1) or decreases (sign -1) the target output; two passes.
///
/// @param[in] box the range of the inputs.
/// @param[in] target the index of the output (in L5, H5, ..., H1 order).
/// @param[in] sign 1 to maximize, -1 to minimize.
/// @param[in,out] reach the range of all outputs seen.
void ascend(const Range &box, std::size_t target, Int sign, IwtReach &reach) {
    std::vector<Int> x(kIwtLength, box.lo);
    std::vector<Int> work(kIwtLength);
    std::vector<Int> scratch(kIwtLength / 2U);
    const auto evaluate = [&](const std::vector<Int> &input) {
        work = input;
        return sign * transform_and_note(work, scratch, reach, target);
    };
    Int best = evaluate(x);
    for (int pass = 0; pass < 2; ++pass) {
        for (std::size_t i = 0; i < x.size(); ++i) {
            const Int old = x[i];
            x[i] = old == box.lo ? box.hi : box.lo;
            const Int value = evaluate(x);
            if (value > best) {
                best = value;
            } else {
                x[i] = old;
            }
        }
    }
}

/// @param[in] box the range of the inputs.
/// @return the range of the outputs of the five-level IWT reached by the search, which looks at
///         the middle outputs of every subband of a sequence of 256 samples.
Range iwt_reach(const Range &box) {
    IwtReach reach;
    reach.outputs = make_range(box.hi, box.lo);
    // L5 has 8 samples, then H5 8, H4 16, H3 32, H2 64 and H1 128 of the 256.
    const std::array<std::size_t, 6> starts = {0, 8, 16, 32, 64, 128};
    const std::array<std::size_t, 6> sizes = {8, 8, 16, 32, 64, 128};
    for (std::size_t band = 0; band < starts.size(); ++band) {
        for (const std::size_t offset : {sizes.at(band) / 2U, (sizes.at(band) / 2U) - 1U}) {
            ascend(box, starts.at(band) + offset, 1, reach);
            ascend(box, starts.at(band) + offset, -1, reach);
        }
    }
    return reach.outputs;
}

/// Checks the numbers of one record that depend on the record alone.
///
/// @param[in,out] report the results.
/// @param[in] record the record.
/// @param[in] where the place, for the messages.
void check_iwt_record_alone(Report &report, const IwtRecord &record, const std::string &where) {
    const Int d = record.input_bitdepth;
    const auto half = ccsds122x1::power_of_two(static_cast<unsigned>(d - 1));
    const bool unsigned_range = record.input == make_range(0, (2 * half) - 1);
    const bool signed_range = record.input == make_range(-half, half - 1);
    if (unsigned_range || signed_range) {
        report.pass("iwt input range");
    } else {
        report.fail("iwt input range", "file",
                    where + ": " + show(record.input) +
                        " is neither the unsigned nor the signed range");
    }
    const Int bits = signed_bits(record.output.lo, record.output.hi);
    if (bits == record.output_bitdepth) {
        report.pass("iwt output bit depth");
    } else {
        report.fail("iwt output bit depth", "file",
                    where + ": the range needs " + std::to_string(bits) + " bits, file says " +
                        std::to_string(record.output_bitdepth));
    }
    if (record.range_expansion == record.output_bitdepth - d) {
        report.pass("iwt range expansion");
    } else {
        report.fail("iwt range expansion", "file",
                    where + ": file says " + std::to_string(record.range_expansion) +
                        ", expected " + std::to_string(record.output_bitdepth - d));
    }
    if (record.output_bitdepth <= table_5_1(d)) {
        report.pass("iwt table 5-1: file within");
        if (record.output_bitdepth < table_5_1(d)) {
            report.note("iwt table 5-1: the file needs fewer bits than the table (n + U below 8)");
        }
    } else {
        report.fail("iwt table 5-1: file within", "file",
                    where + ": file " + std::to_string(record.output_bitdepth) + " bits, table " +
                        std::to_string(table_5_1(d)));
    }
}

/// Compares the range of the file with the one that the search reaches through our IWT.
///
/// @param[in,out] report the results.
/// @param[in] record the record.
/// @param[in] where the place, for the messages.
void check_iwt_record_against_core(Report &report, const IwtRecord &record,
                                   const std::string &where) {
    const Range ours = iwt_reach(record.input);
    const Fit fit = classify(record.output, ours);
    if (fit == Fit::Equal || fit == Fit::DataWider) {
        report.pass("iwt range contains ours");
        report.note(std::string("iwt range: file ") +
                    (fit == Fit::Equal ? "equals ours" : "wider than ours") +
                    " (sampled search, sequences of 256)");
    } else {
        report.fail("iwt range contains ours", "file",
                    where + ": the file excludes values that the IWT reaches: file " +
                        show(record.output) + ", ours " + show(ours));
    }
    const Int bits = signed_bits(ours.lo, ours.hi);
    if (bits <= table_5_1(record.input_bitdepth)) {
        report.pass("iwt table 5-1: ours fit");
    } else {
        report.fail("iwt table 5-1: ours fit", "file",
                    where + ": ours need " + std::to_string(bits) + " bits, table " +
                        std::to_string(table_5_1(record.input_bitdepth)));
    }
}

/// @param[in,out] report the results.
/// @param[in] directory the folder of the files.
/// @param[in] options the options.
void run_iwt(Report &report, const fs::path &directory, const Options &options) {
    const auto lines = read_lines(directory / "output_dynamic_range_expansion.txt");
    if (!lines) {
        report.skip("iwt range contains ours", "file absent: output_dynamic_range_expansion.txt");
        return;
    }
    const std::vector<IwtRecord> records = parse_iwt_records(*lines, report);
    std::set<std::pair<Int, bool>> seen;
    for (const IwtRecord &record : records) {
        const std::string where = "input bit depth " + std::to_string(record.input_bitdepth) +
                                  ", input " + show(record.input);
        if (record.input_bitdepth < 1 || record.input_bitdepth > 16) {
            report.fail("iwt input range", "file", where + ": bit depth outside 1 to 16");
            continue;
        }
        seen.emplace(record.input_bitdepth, record.input.lo < 0);
        check_iwt_record_alone(report, record, where);
        check_iwt_record_against_core(report, record, where);
    }
    const std::size_t expected = 32;
    if (seen.size() == expected) {
        report.pass("iwt coverage");
    } else if (options.partial) {
        report.skip("iwt coverage", "partial table accepted: " + std::to_string(seen.size()) +
                                        " of 32 records (16 bit depths, unsigned and signed)");
    } else {
        report.fail("iwt coverage", "file",
                    "records found " + std::to_string(seen.size()) + ", expected 32");
    }
}

// ---------------------------------------------------------------------------------------------
// Command line

/// The parts that the command line asks for.
struct Selection {
    bool weights = false;
    bool lut = false;
    bool pot = false;
    bool iwt = false;
};

/// @param[in] argc the argument count.
/// @param[in] argv the arguments.
/// @param[out] selection the parts to run (all when none is named).
/// @param[out] options the options.
/// @return whether the command line is right.
bool parse_arguments(int argc, char **argv, Selection &selection, Options &options) {
    for (int i = 2; i < argc; ++i) {
        const std::string_view argument =
            argv[i]; // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
        if (argument == "weights") {
            selection.weights = true;
        } else if (argument == "lut") {
            selection.lut = true;
        } else if (argument == "pot") {
            selection.pot = true;
        } else if (argument == "iwt") {
            selection.iwt = true;
        } else if (argument == "--partial") {
            options.partial = true;
        } else {
            return false;
        }
    }
    if (!selection.weights && !selection.lut && !selection.pot && !selection.iwt) {
        selection = Selection{.weights = true, .lut = true, .pot = true, .iwt = true};
    }
    return true;
}

} // namespace

int main(int argc, char **argv) {
    Selection selection;
    Options options;
    if (argc < 2 || !parse_arguments(argc, argv, selection, options)) {
        static_cast<void>(std::fprintf(
            stderr, "usage: ccsds122x1b1_verify_tables DIRECTORY [weights] [lut] [pot] [iwt] "
                    "[--partial]\n"));
        return kExitUsage;
    }
    const fs::path directory = argv[1]; // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    if (!fs::is_directory(directory)) {
        static_cast<void>(std::printf("skipped: %s is absent (the data folder is not there)\n",
                                      directory.string().c_str()));
        return kExitSkipped;
    }
    Report report;
    if (selection.weights) {
        run_weights(report, directory, options);
    }
    if (selection.lut) {
        run_lut(report, directory, options);
    }
    if (selection.pot) {
        run_pot(report, directory, options);
    }
    if (selection.iwt) {
        run_iwt(report, directory, options);
    }
    report.print();
    if (report.failed() != 0) {
        return 1;
    }
    if (report.passed() == 0) {
        static_cast<void>(std::printf("skipped: nothing was compared\n"));
        return kExitSkipped;
    }
    return 0;
}
