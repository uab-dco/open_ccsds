// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the pairwise operation: the hand-made cases of fuzz_pot_weights, fuzz_pairwise
// and fuzz_pot_train, built with their input formats (fuzz/format_pairwise.hpp). Every expected
// output is written out here as text, derived from equations 34, 36 to 54 of 4.5 with exact
// integer arithmetic by an independent calculator (a short Python script that follows the
// equations, kept out of the repository); the small training cases and the corner cases of the
// weights (the ends of the range of C, C = 0) were also worked by hand. None of it is computed by
// the code under test.
//
// Usage: ccsds122x1b1_gen_pairwise_samples <sample dir> <inventory file>
// for the repository: ccsds122x1b1/sample ccsds122x1b1/doc/vectors-pairwise.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_pairwise.hpp"
#include "gen_expected.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The cases are tables: rows of plain numbers and text, each one next to its explanation.
// NOLINTBEGIN(modernize-use-designated-initializers)
namespace {

namespace pw = inputfmt::pairwise;
using Ints = std::vector<std::int64_t>;

pw::Params params(unsigned omega, int b, int c, bool flip, bool unbalanced) {
    return pw::Params{.omega = omega, .b = b, .c = c, .flip = flip, .unbalanced = unbalanced};
}

// ---------------------------------------------------------------------------------------------
// fuzz_pot_weights
// ---------------------------------------------------------------------------------------------

struct WeightsRow {
    pw::Params p;
    const char *text; ///< the rest of the line, from " t="
};

void add_weights(gen122x1::Cases &cases) {
    // C = 2^(omega-2) - 1: t = 0, so p = 2^omega and w1, w3 = 2^(omega-3) sqrt2~ / p. For omega =
    // 9: sqrt2~ = floor(sqrt(2^23) + 1/2) = 2896, p = 1024, w1 = w3 = floor(64 x 2896 / 1024 + 1/2)
    // = 181, w2 = floor(-2896 x 1024 / 8192 + 1/2) = floor(-361.5) = -362. C = -2^(omega-2): t = B
    // 2^(omega-1) and p = 0. C = 0 gives t = 181 = floor(sqrt(2^15) + 1/2), p = 724.
    const std::vector<WeightsRow> rows{
        {params(9, 1, 127, false, false), " t=0 p=1024 sqrt2=2896 s=1 w1=181 w2=-362 w3=181"},
        {params(9, 1, 127, false, true), " t=0 p=1024 sqrt2=2896 s=1 w1=181 w2=-362 w3=181"},
        {params(9, -1, -128, true, false), " t=-256 p=0 sqrt2=2896 s=1 w1=362 w2=-181 w3=362"},
        {params(9, -1, -128, false, true), " t=-256 p=0 sqrt2=2896 s=-1 w1=512 w2=-128 w3=512"},
        {params(9, 1, 0, false, false), " t=181 p=724 sqrt2=2896 s=1 w1=0 w2=-256 w3=128"},
        {params(9, -1, -1, false, true), " t=-184 p=712 sqrt2=2896 s=-1 w1=362 w2=-92 w3=12"},
        {params(9, 1, 50, false, false), " t=72 p=983 sqrt2=2896 s=1 w1=114 w2=-348 w3=151"},
        {params(9, -1, -50, true, true), " t=-246 p=283 sqrt2=2896 s=1 w1=429 w2=-123 w3=325"},
        {params(12, 1, 0, true, false), " t=1448 p=5793 sqrt2=23170 s=-1 w1=0 w2=-2048 w3=1024"},
        {params(12, -1, -700, false, false),
         " t=-2017 p=1420 sqrt2=23170 s=-1 w1=2580 w2=-1426 w3=2220"},
        {params(16, 1, 16383, false, false),
         " t=0 p=131072 sqrt2=370728 s=1 w1=23171 w2=-46341 w3=23171"},
        {params(16, -1, -16384, true, true),
         " t=-32768 p=0 sqrt2=370728 s=1 w1=65536 w2=-16384 w3=65536"},
        {params(16, 1, 0, false, true),
         " t=23170 p=92684 sqrt2=370728 s=1 w1=-13572 w2=-32769 w3=21183"},
        {params(16, 1, -1, false, false),
         " t=23173 p=92672 sqrt2=370728 s=1 w1=-32768 w2=16386 w3=-7"}};
    for (const WeightsRow &row : rows) {
        pw::WeightsInput in;
        in.params = row.p;
        const std::string head = "omega=" + gen::num(row.p.omega) +
                                 " b=" + std::to_string(row.p.b) + " c=" + std::to_string(row.p.c) +
                                 " flip=" + (row.p.flip ? "1" : "0") +
                                 (row.p.unbalanced ? " unbalanced" : " balanced");
        cases.add_worked("fuzz_pot_weights", "worked", head, pw::serialize_weights(in),
                         head + row.text + "\n");
    }
    // Both ends and their neighbors, every precision, both signs of B, both kinds, both flips.
    for (unsigned omega = 9; omega <= 16; ++omega) {
        for (const int c : {pw::smallest_c(omega), pw::smallest_c(omega) + 1, -1, 0, 1,
                            pw::largest_c(omega) - 1, pw::largest_c(omega)}) {
            for (const int b : {1, -1}) {
                pw::WeightsInput in;
                in.params = params(omega, b, c, (omega % 2U) == 0U, (c % 2) != 0);
                cases.add("fuzz_pot_weights", "boundary",
                          "omega = " + gen::num(omega) + ", B = " + std::to_string(b) +
                              ", C = " + std::to_string(c),
                          pw::serialize_weights(in));
            }
        }
    }
    pw::WeightsInput every;
    every.every = true;
    cases.add_worked("fuzz_pot_weights", "exhaustive",
                     "every C for omega 9 to 13, every fifth for 14 to 16, both B, kinds and flips",
                     pw::serialize_weights(every), "exhaustive\n");
}

// ---------------------------------------------------------------------------------------------
// fuzz_pairwise
// ---------------------------------------------------------------------------------------------

struct PairRow {
    std::int64_t x;
    std::int64_t y;
    std::int64_t principal;
    std::int64_t detail;
};

void add_pairwise_case(gen122x1::Cases &cases, const std::string &description, const pw::Params &p,
                       const std::string &weights, const std::vector<PairRow> &rows) {
    pw::PairwiseInput in;
    in.params = p;
    in.depth = 20;
    std::string text = "omega=" + gen::num(p.omega) + " b=" + std::to_string(p.b) +
                       " c=" + std::to_string(p.c) + " flip=" + (p.flip ? "1" : "0") +
                       (p.unbalanced ? " unbalanced" : " balanced") + "\n" + weights + "\n";
    for (const PairRow &row : rows) {
        in.x.push_back(row.x);
        in.y.push_back(row.y);
        text += std::to_string(row.x) + " " + std::to_string(row.y) + " -> " +
                std::to_string(row.principal) + " " + std::to_string(row.detail) + "\n";
    }
    cases.add_worked("fuzz_pairwise", "worked", description, pw::serialize_pairwise(in), text);
}

void add_pairwise(gen122x1::Cases &cases) {
    // With C = 0 and B = 1 (omega = 9) w1 = 0, w2 = -256, w3 = 128: k1 = y, k2 = x + floor((-256 y
    // + 128) / 256) = x - y, k3 = k1 + floor((128 k2 + 128) / 256). C >= 0: chi = k3, phi = -k2.
    // (10, -3): k2 = 13, k3 = -3 + floor(1792 / 256) = 4, so chi = 4 and phi = -13.
    add_pairwise_case(cases, "omega 9, C = 0: a rotation by 45 degrees",
                      params(9, 1, 0, false, false), "weights s=1 w1=0 w2=-256 w3=128",
                      {{10, -3, 4, -13}, {-100, 57, -21, 157}, {0, 0, 0, 0}, {255, 255, 255, 0}});
    add_pairwise_case(cases, "omega 9, C = -1, B = -1, flip, unbalanced",
                      params(9, -1, -1, true, true), "weights s=1 w1=362 w2=-92 w3=12",
                      {{10, -3, 6, 11}, {-100, 57, -70, -87}, {0, 0, 0, 0}});
    add_pairwise_case(cases, "omega 12, C = -1000", params(12, 1, -1000, false, false),
                      "weights s=1 w1=-2662 w2=1437 w3=-2404",
                      {{1000, 2000, 1491, -1050}, {-5, 7, 4, 8}});
    add_pairwise_case(cases, "omega 16, C = 16383, unbalanced", params(16, 1, 16383, false, true),
                      "weights s=1 w1=23171 w2=-46341 w3=23171",
                      {{30000, -20000, 21214, -28283}, {1, 1, 1, 2}});
    // Extremes of every depth and corner parameters.
    for (const unsigned depth : {1U, 8U, 16U, 27U, 28U, 31U, 34U, 35U}) {
        for (const int style : {0, 1, 2, 3}) {
            pw::PairwiseInput in;
            const unsigned omega = 9U + (static_cast<unsigned>(style) * 2U);
            in.params = params(omega, (style % 2) == 0 ? 1 : -1,
                               style == 0 ? 0
                                          : (style == 1 ? pw::smallest_c(omega)
                                                        : (style == 2 ? pw::largest_c(omega) : -3)),
                               style >= 2, style == 1 || style == 3);
            in.depth = depth;
            in.extremes = true;
            const std::int64_t top = testing122x1::pow2_i64(depth) - 1;
            in.x = {top, -top - 1, top, -top - 1, 0, 1};
            in.y = {top, top, -top - 1, -top - 1, top, -1};
            cases.add("fuzz_pairwise", "extremes",
                      "extremes of depth " + gen::num(depth) + ", corner parameters " +
                          gen::num(static_cast<unsigned>(style)),
                      pw::serialize_pairwise(in));
        }
    }
    // Spread samples: a fixed pseudo-random stream.
    std::uint64_t state = 99;
    for (unsigned omega = 9; omega <= 16; ++omega) {
        pw::PairwiseInput in;
        in.params = params(omega, (omega % 2U) == 0U ? 1 : -1, pw::smallest_c(omega) / 3,
                           (omega % 3U) == 0U, (omega % 2U) == 1U);
        in.depth = 24;
        for (int i = 0; i < 40; ++i) {
            state = (state * 6364136223846793005ULL) + 1442695040888963407ULL;
            in.x.push_back(pw::signed_low_bits(state >> 20U, 25));
            state = (state * 6364136223846793005ULL) + 1442695040888963407ULL;
            in.y.push_back(pw::signed_low_bits(state >> 20U, 25));
        }
        cases.add("fuzz_pairwise", "spread", "40 pairs of 24 bits, omega " + gen::num(omega),
                  pw::serialize_pairwise(in));
    }
}

// ---------------------------------------------------------------------------------------------
// fuzz_pot_train
// ---------------------------------------------------------------------------------------------

struct TrainRow {
    Ints x;
    Ints y;
    unsigned omega;
    bool unbalanced;
    const char *moments; ///< "variance_x .. variance_y .. covariance .." lines
    const char *b_and_c; ///< "b=.. c=.."
    const char *why;
};

// NOLINTBEGIN(readability-function-size): a table of cases, one row each
std::vector<TrainRow> training_rows() {
    return std::vector<TrainRow>{
        {{1, 2, 3},
         {2, 4, 6},
         9,
         false,
         "variance_x 6\nvariance_y 24\ncovariance 12\n",
         "b=1 c=-24",
         "y = 2x: floor(2^4 (6 - 24) / 12) = -24"},
        {{1, 2, 3},
         {2, 4, 6},
         9,
         true,
         "variance_x 6\nvariance_y 24\ncovariance 12\n",
         "b=1 c=-24",
         "y = 2x, unbalanced: floor(2^5 (12 - 24) / floor(181 x 12 / 128 = 16)) = -24"},
        {{1, -1},
         {1, 1},
         9,
         false,
         "variance_x 4\nvariance_y 0\ncovariance 0\n",
         "b=-1 c=127",
         "covariance zero, variance_x >= variance_y: the largest C"},
        {{1, 1},
         {1, -1},
         9,
         false,
         "variance_x 0\nvariance_y 4\ncovariance 0\n",
         "b=-1 c=-128",
         "covariance zero, variance_x < variance_y: the smallest C"},
        {{1, -1, 0, 0},
         {1, 1, -1, -1},
         9,
         false,
         "variance_x 8\nvariance_y 16\ncovariance 0\n",
         "b=-1 c=-128",
         "covariance zero, 8 < 16, balanced"},
        {{1, -1, 0, 0},
         {1, 1, -1, -1},
         9,
         true,
         "variance_x 8\nvariance_y 16\ncovariance 0\n",
         "b=-1 c=127",
         "covariance zero, 2 x 8 = 16 exactly: the equality goes to the largest C"},
        {{1, -1, 0, 0},
         {0, 0, 1, -1},
         16,
         false,
         "variance_x 8\nvariance_y 8\ncovariance 0\n",
         "b=-1 c=16383",
         "covariance zero, equal variances: the largest C"},
        {{0, 0, 0, 10},
         {0, 0, 0, 1},
         9,
         false,
         "variance_x 300\nvariance_y 3\ncovariance 30\n",
         "b=1 c=127",
         "floor(16 x 297 / 30) = 158, clipped to 127"},
        {{0, 0, 0, 1},
         {0, 0, 0, 10},
         9,
         false,
         "variance_x 3\nvariance_y 300\ncovariance 30\n",
         "b=1 c=-128",
         "floor(16 x (-297) / 30) = -159, clipped to -128"},
        {{0, 0, 0, 10},
         {0, 0, 0, 1},
         9,
         true,
         "variance_x 300\nvariance_y 3\ncovariance 30\n",
         "b=1 c=127",
         "floor(32 x 597 / floor(181 x 30 / 128 = 42)) = 454, clipped to 127"},
        {{1, 2, 3, 4, 5},
         {2, 1, 4, 3, 6},
         12,
         false,
         "variance_x 50\nvariance_y 74\ncovariance 50\n",
         "b=1 c=-62",
         "floor(2^7 (50 - 74) / 50) = floor(-61.44) = -62"},
        {{1, 2, 3, 4, 5},
         {2, 1, 4, 3, 6},
         12,
         true,
         "variance_x 50\nvariance_y 74\ncovariance 50\n",
         "b=1 c=95",
         "floor(2^8 (100 - 74) / floor(181 x 50 / 128 = 70)) = floor(95.08) = 95"},
        {{3, -5, 7, 1},
         {-2, 6, -9, -1},
         16,
         false,
         "variance_x 300\nvariance_y 452\ncovariance -364\n",
         "b=-1 c=-856",
         "negative covariance: B = -1, floor(2^11 (300 - 452) / 364) = floor(-855.12) = -856"},
        {{3, -5, 7, 1},
         {-2, 6, -9, -1},
         16,
         true,
         "variance_x 300\nvariance_y 452\ncovariance -364\n",
         "b=-1 c=1179",
         "floor(2^12 (600 - 452) / floor(181 x 364 / 128 = 514)) = floor(1179.3) = 1179"},
        {{5},
         {7},
         10,
         false,
         "variance_x 0\nvariance_y 0\ncovariance 0\n",
         "b=-1 c=255",
         "one sample: everything is zero, variance_x >= variance_y"}};
}
// NOLINTEND(readability-function-size)

void add_training(gen122x1::Cases &cases) {
    const std::vector<TrainRow> rows = training_rows();
    for (const TrainRow &row : rows) {
        pw::TrainInput in;
        in.omega = row.omega;
        in.unbalanced = row.unbalanced;
        in.depth = 8;
        in.x = row.x;
        in.y = row.y;
        const std::string text =
            "omega=" + gen::num(row.omega) + (row.unbalanced ? " unbalanced" : " balanced") +
            " N=" + gen::num(row.x.size()) + "\n" + row.moments + row.b_and_c + "\n";
        cases.add_worked("fuzz_pot_train", "training", row.why, pw::serialize_train(in), text);
    }
}

void add_mean(gen122x1::Cases &cases) {
    // The nominal mean: floor, also for negative sums.
    struct MeanRow {
        Ints x;
        const char *text;
        const char *why;
    };
    for (const MeanRow &row :
         {MeanRow{{-3, -2, -2}, "mean -3\nsubtracted [0 1 1]\n", "sum -7, floor(-7 / 3) = -3"},
          MeanRow{{5, 6}, "mean 5\nsubtracted [0 1]\n", "sum 11, floor(5.5) = 5"},
          MeanRow{{-1, -2}, "mean -2\nsubtracted [1 0]\n", "sum -3, floor(-1.5) = -2"},
          MeanRow{{7}, "mean 7\nsubtracted [0]\n", "one sample"},
          MeanRow{{0, 0, 0, 1}, "mean 0\nsubtracted [0 0 0 1]\n", "sum 1, floor(0.25) = 0"}}) {
        pw::TrainInput in;
        in.mode = pw::TrainMode::Mean;
        in.depth = 8;
        in.x = row.x;
        cases.add_worked("fuzz_pot_train", "mean", row.why, pw::serialize_train(in), row.text);
    }
}

void add_training_generated(gen122x1::Cases &cases) {
    // Long and extreme sequences, a fixed pseudo-random stream.
    std::uint64_t state = 7;
    for (const unsigned depth : {4U, 16U, 28U, 35U}) {
        for (const unsigned omega : {9U, 12U, 16U}) {
            pw::TrainInput in;
            in.omega = omega;
            in.unbalanced = (depth % 2U) == 0U;
            in.depth = depth;
            for (int i = 0; i < 64; ++i) {
                state = (state * 6364136223846793005ULL) + 1442695040888963407ULL;
                const std::int64_t first = pw::signed_low_bits(state >> 16U, depth + 1U);
                state = (state * 6364136223846793005ULL) + 1442695040888963407ULL;
                in.x.push_back(first);
                in.y.push_back(pw::signed_low_bits(state >> 16U, depth + 1U));
            }
            cases.add("fuzz_pot_train", "spread",
                      "64 samples of " + gen::num(depth) + " bits, omega " + gen::num(omega),
                      pw::serialize_train(in));
        }
    }
    pw::TrainInput every;
    every.mode = pw::TrainMode::Every;
    cases.add_worked(
        "fuzz_pot_train", "exhaustive",
        "every pair of sequences of length 1, 2 (values -2 to 2) and 3 (values -1 to 1)",
        pw::serialize_train(every), "exhaustive\n");
}

} // namespace
// NOLINTEND(modernize-use-designated-initializers)

int main(int argc, char **argv) {
    gen122x1::Cases cases;
    add_weights(cases);
    add_pairwise(cases);
    add_training(cases);
    add_mean(cases);
    add_training_generated(cases);
    const gen122x1::Module module{
        .title = "Hand-made vectors of the pairwise operation",
        .program = "ccsds122x1b1_gen_pairwise_samples",
        .harnesses = {"fuzz_pot_weights", "fuzz_pairwise", "fuzz_pot_train"}};
    return gen122x1::run_generator_with_expected(module, cases, argc, argv);
}
