// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Generator of the cases of the test verify_tables_selftest: a few synthetic rows laid out as the
// four external reference files, so that main/verify_tables.cpp can be tested
// without them. Every number comes from the independent reference model of fuzz/
// (equations 40 to 58 of the pairwise operation over annex G or the bignum, and the IWT of
// equations 18 to 26), never from the core under test.
//
//   ccsds122x1b1_gen_verify_tables_samples <sample dir>
//
// writes <sample dir>/in/verify_tables_selftest/ok/ (the files that the tool must pass, with one
// range that is wider than the reachable one on purpose) and .../bad/<defect>/ (the same files
// with one deliberate defect that the tool must report, see main/verify_tables_selftest.cmake).
// Only that folder is erased and rebuilt. The output is deterministic. Tool code: the STL is used
// freely.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
// Tool code: plain loops read more clearly than the algorithms that cppcheck suggests.
// cppcheck-suppress-file useStlAlgorithm
#include "../fuzz/reference_iwt.hpp"
#include "../fuzz/reference_pairwise.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using testing122x1::BigArithmetic;
using testing122x1::RefWeights;
using Int = std::int64_t;

/// The deliberate defect of a case.
enum class Defect : std::uint8_t { None, CsvWeight, LutWeight, LutSign, PotNarrow, IwtNarrow };

/// A file that could not be written ends the run.
bool g_failed = false;

/// @param[in] path a file to create (its folder is created).
/// @param[in] text its content.
void write_text(const fs::path &path, const std::string &text) {
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    std::ofstream out(path, std::ios::binary);
    out << text;
    if (!out) {
        g_failed = true;
        static_cast<void>(std::fprintf(stderr, "cannot write %s\n", path.string().c_str()));
    }
}

/// @param[in] omega the precision.
/// @param[in] b B.
/// @param[in] c C.
/// @param[in] unbalanced the kind.
/// @return the weights without flip, by the reference.
RefWeights weights_of(unsigned omega, int b, int c, bool unbalanced) {
    return testing122x1::reference_weights<BigArithmetic>(omega, b, c, false, unbalanced);
}

// ---------------------------------------------------------------------------------------------
// pot_lookup_table.csv

/// @param[in] defect the defect of the case.
/// @return the text of the table for a few values of C of Omega 9 and 16.
std::string csv_text(Defect defect) {
    std::string text = "omega,B,C,t,p,hat_sqrt2,w1_balanced,w2_balanced,w3_balanced,w1_unbalanced,"
                       "w2_unbalanced,w3_unbalanced\n";
    const std::vector<std::pair<unsigned, std::vector<int>>> rows = {
        {9, {-128, -127, -1, 0, 1, 127}}, {16, {-16384, -1, 0, 16383}}};
    for (const auto &[omega, cs] : rows) {
        for (const int b : {-1, 1}) {
            for (const int c : cs) {
                const RefWeights bal = weights_of(omega, b, c, false);
                RefWeights unb = weights_of(omega, b, c, true);
                if (defect == Defect::CsvWeight && omega == 16 && b == 1 && c == -1) {
                    unb.w3 += 1;
                }
                text += std::to_string(omega) + "," + std::to_string(b) + "," + std::to_string(c) +
                        "," + std::to_string(bal.t) + "," + std::to_string(bal.p) + "," +
                        std::to_string(bal.sqrt2) + "," + std::to_string(bal.w1) + "," +
                        std::to_string(bal.w2) + "," + std::to_string(bal.w3) + "," +
                        std::to_string(unb.w1) + "," + std::to_string(unb.w2) + "," +
                        std::to_string(unb.w3) + "\n";
            }
        }
    }
    return text;
}

// ---------------------------------------------------------------------------------------------
// lut-Omega-9.tex

/// @param[in] defect the defect of the case.
/// @return the text of the annex table of Omega 9 for a few values of C: four groups of
///         C & w1 & w2 & w3 & y or n & + or -, balanced B = 1, balanced B = -1, unbalanced B = 1,
///         unbalanced B = -1.
std::string lut_text(Defect defect) {
    std::string text;
    for (const int c : {-128, -127, -1, 0, 127}) {
        for (std::size_t g = 0; g < 4; ++g) {
            RefWeights w = weights_of(9, g % 2 == 0 ? 1 : -1, c, g >= 2);
            if (defect == Defect::LutWeight && c == -1 && g == 1) {
                w.w2 += 1;
            }
            if (defect == Defect::LutSign && c == -127 && g == 3) {
                w.s = -w.s;
            }
            text += std::string(g == 0 ? "" : " & ") + std::to_string(c) + " & " +
                    std::to_string(w.w1) + " & " + std::to_string(w.w2) + " & " +
                    std::to_string(w.w3) + " & " + (c >= 0 ? "y" : "n") + " & " +
                    (w.s == 1 ? "+" : "-");
        }
        text += "\\\\\n";
    }
    return text;
}

// ---------------------------------------------------------------------------------------------
// output.csv

/// @param[in] exponent 0 to 62.
/// @return 2^exponent.
constexpr Int pow2(unsigned exponent) { return static_cast<Int>(std::uint64_t{1} << exponent); }

/// A closed range.
struct Range {
    Int lo = 0;
    Int hi = 0;
};

/// @param[in] lo the smallest value.
/// @param[in] hi the largest value.
/// @return the range lo to hi.
constexpr Range make_range(Int lo, Int hi) { return Range{.lo = lo, .hi = hi}; }

/// @param[in] a a range.
/// @param[in] b a range.
/// @return the smallest range that holds both.
Range hull(const Range &a, const Range &b) {
    return make_range(std::min(a.lo, b.lo), std::max(a.hi, b.hi));
}

/// The ranges of the outputs of one kind of operation.
struct Outputs {
    Range principal = make_range(INT64_MAX, INT64_MIN);
    Range detail = make_range(INT64_MAX, INT64_MIN);
};

/// One operation of the reference: B, C and the weights without flip.
struct RefOperation {
    int b = 1;
    int c = 0;
    RefWeights weights;
};

/// @param[in] omega the precision.
/// @param[in] unbalanced the kind.
/// @return the operation of every B and every C, without flip, by the reference (made once: the
///         bignum arithmetic is slow).
const std::vector<RefOperation> &operations_of(unsigned omega, bool unbalanced) {
    static std::map<std::pair<unsigned, bool>, std::vector<RefOperation>> cache;
    std::vector<RefOperation> &list = cache[{omega, unbalanced}];
    if (list.empty()) {
        const int c_min = -static_cast<int>(pow2(omega - 2U));
        for (const int b : {-1, 1}) {
            for (int c = c_min; c < -c_min; ++c) {
                list.push_back(
                    RefOperation{.b = b, .c = c, .weights = weights_of(omega, b, c, unbalanced)});
            }
        }
    }
    return list;
}

/// @param[in] omega the precision.
/// @param[in] unbalanced the kind.
/// @param[in] box the range of both inputs.
/// @return every B, every C, without flip, every pair of inputs of the box, by the reference.
Outputs outputs_of(unsigned omega, bool unbalanced, const Range &box) {
    Outputs out;
    for (const RefOperation &op : operations_of(omega, unbalanced)) {
        for (Int x = box.lo; x <= box.hi; ++x) {
            for (Int y = box.lo; y <= box.hi; ++y) {
                const auto r =
                    testing122x1::reference_pairwise_forward(omega, op.c, op.weights, x, y);
                out.principal = hull(out.principal, make_range(r.first, r.first));
                out.detail = hull(out.detail, make_range(r.second, r.second));
            }
        }
    }
    return out;
}

/// @param[in] ranges the ranges of a row, in the order of the file.
/// @return ", lo, hi" for each.
std::string joined(const std::vector<Range> &ranges) {
    std::string text;
    for (const Range &r : ranges) {
        text += ", " + std::to_string(r.lo) + ", " + std::to_string(r.hi);
    }
    return text;
}

/// @param[in] defect the defect of the case.
/// @param[in] depth the bit depth of the signed input of the POT.
/// @param[in] omega the precision.
/// @return the block of output.csv for levels 1 to 4.
std::string pot_block(Defect defect, int depth, unsigned omega) {
    std::string text = "\n\"Bitdepth=\", " + std::to_string(depth) + "\n\n\"For Omega=\", " +
                       std::to_string(omega) + "\n\"Level\", \"Input range (min)\", \"(max)\"\n";
    const Int half = pow2(static_cast<unsigned>(depth - 1));
    Range box = make_range(-half, half - 1);
    Range previous = box;
    for (int level = 1; level <= 4; ++level) {
        const Outputs bal = outputs_of(omega, false, box);
        const Outputs unb = outputs_of(omega, true, box);
        Range balanced_detail = bal.detail;
        if (depth == 2 && omega == 9 && level == 2) {
            balanced_detail.lo -= 1; // wider than reachable: the tool must accept it
        }
        if (defect == Defect::PotNarrow && depth == 3 && omega == 10 && level == 2) {
            balanced_detail.hi -= 1; // excludes a reachable value: the tool must refuse it
        }
        text += std::to_string(level) +
                joined({box, previous, bal.principal, balanced_detail, unb.principal, unb.detail}) +
                "\n";
        previous = box;
        box = hull(box, bal.principal);
    }
    return text;
}

/// @param[in] defect the defect of the case.
/// @return the text of output.csv for two blocks.
std::string pot_text(Defect defect) { return pot_block(defect, 2, 9) + pot_block(defect, 3, 10); }

// ---------------------------------------------------------------------------------------------
// output_dynamic_range_expansion.txt

/// The slack that the text adds to each end of what the search finds: the bounds of the standard's
/// method (the floors replaced by errors below 1) are looser than the reachable values.
constexpr Int kIwtSlack = 14;

/// @param[in] box the range of the inputs.
/// @return the range of the outputs of the five-level IWT that coordinate ascent finds on a
///         sequence of 256 samples, by the reference IWT.
Range iwt_search(const Range &box) {
    Range reach = make_range(box.hi, box.lo);
    const std::array<std::size_t, 6> starts = {0, 8, 16, 32, 64, 128};
    const std::array<std::size_t, 6> sizes = {8, 8, 16, 32, 64, 128};
    for (std::size_t band = 0; band < starts.size(); ++band) {
        const std::size_t target = starts.at(band) + (sizes.at(band) / 2U);
        for (const Int sign : {1, -1}) {
            testing122x1::Sequence x(256, box.lo);
            Int best = sign * testing122x1::reference_five(x)[target];
            for (std::size_t i = 0; i < x.size(); ++i) {
                x[i] = box.hi;
                const testing122x1::Sequence y = testing122x1::reference_five(x);
                for (const Int v : y) {
                    reach = hull(reach, make_range(v, v));
                }
                if (sign * y[target] > best) {
                    best = sign * y[target];
                } else {
                    x[i] = box.lo;
                }
            }
        }
    }
    return reach;
}

/// @param[in] range a range.
/// @return the smallest signed bit depth that holds it.
int bits_of(const Range &range) {
    int bits = 1;
    while (range.lo < -pow2(static_cast<unsigned>(bits - 1)) ||
           range.hi >= pow2(static_cast<unsigned>(bits - 1))) {
        ++bits;
    }
    return bits;
}

/// @param[in] depth the input bit depth.
/// @param[in] box the range of the input.
/// @param[in] output the range of the output.
/// @return the record of the file.
std::string iwt_record(int depth, const Range &box, const Range &output) {
    const int bits = bits_of(output);
    return "\n                              input_bitdepth := " + std::to_string(depth) +
           "\n\n                                 input_min := " + std::to_string(box.lo) +
           "\n\n                                 input_max := " + std::to_string(box.hi) +
           "\n\n                                output_min := " + std::to_string(output.lo) +
           "\n\n                                output_max := " + std::to_string(output.hi) +
           "\n\n                              output_bitdepth := " + std::to_string(bits) +
           "\n\n                              range_expansion := " + std::to_string(bits - depth) +
           "\n";
}

/// @param[in] defect the defect of the case.
/// @return the text of the file for the bit depths 1 to 3, unsigned and signed.
std::string iwt_text(Defect defect) {
    std::string text;
    for (int depth = 1; depth <= 3; ++depth) {
        const Int full = pow2(static_cast<unsigned>(depth)) - 1;
        const Int half = pow2(static_cast<unsigned>(depth - 1));
        for (const Range box : {make_range(0, full), make_range(-half, half - 1)}) {
            const Range reach = iwt_search(box);
            Range output = make_range(reach.lo - kIwtSlack, reach.hi + kIwtSlack);
            if (defect == Defect::IwtNarrow && depth == 3 && box.lo < 0) {
                output.hi = 0;
            }
            text += "\n\"----------------------------------------------------\"\n";
            text += iwt_record(depth, box, output);
        }
    }
    return text;
}

// ---------------------------------------------------------------------------------------------

/// Writes the four files of one case.
///
/// @param[in] directory the folder of the case.
/// @param[in] defect the defect of the case.
void write_case(const fs::path &directory, Defect defect) {
    write_text(directory / "pot_lookup_table.csv", csv_text(defect));
    write_text(directory / "annex-luts" / "luts" / "lut-Omega-9.tex", lut_text(defect));
    write_text(directory / "output.csv", pot_text(defect));
    write_text(directory / "output_dynamic_range_expansion.txt", iwt_text(defect));
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 2) {
        static_cast<void>(std::fprintf(stderr, "usage: ccsds122x1b1_gen_verify_tables_samples "
                                               "<sample dir>\n"));
        return 1;
    }
    const fs::path root = fs::path(argv[1]) / "in" / "verify_tables_selftest"; // NOLINT
    std::error_code error;
    fs::remove_all(root, error);
    write_case(root / "ok", Defect::None);
    const std::array<std::pair<const char *, Defect>, 5> bad = {
        {{"csv_weight", Defect::CsvWeight},
         {"lut_weight", Defect::LutWeight},
         {"lut_sign", Defect::LutSign},
         {"pot_narrow", Defect::PotNarrow},
         {"iwt_narrow", Defect::IwtNarrow}}};
    for (const auto &[name, defect] : bad) {
        write_case(root / "bad" / name, defect);
    }
    if (g_failed) {
        return 1;
    }
    static_cast<void>(std::printf("wrote %s\n", root.string().c_str()));
    return 0;
}
