// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the multilevel structure and of the POT of a region: the hand-made cases of
// fuzz_pot_plan and fuzz_pot_region, built with their input formats (fuzz/format_pot_region.hpp).
// The plans for 1 to 6 and 8 bands were derived by hand from equations 62 to 73 (figures 4-9 and
// 4-10 are the cases of 8 and 5 bands; for 5 bands the outputs are P3, D3, D2, D1(0), D1(1)) and
// checked against table F-2. The regions are small enough to follow by hand through equations 33,
// 36 to 54 and 81; their expected outputs come from an independent calculator (a Python script that
// follows the equations with exact integers, kept out of the repository) and, for the first cases,
// were checked by hand. None of it is computed by the code under test.
//
// Usage: ccsds122x1b1_gen_pot_samples <sample dir> <inventory file>
// for the repository: ccsds122x1b1/sample ccsds122x1b1/doc/vectors-pot.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_pot_region.hpp"
#include "gen_expected.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

namespace pot = inputfmt::pot;
using Regions = std::vector<std::vector<std::vector<std::int64_t>>>;

/// @param[in,out] cases the cases.
/// @param[in] bands NZ.
/// @param[in] text the output of fuzz_pot_plan.
void add_plan_case(gen122x1::Cases &cases, std::uint32_t bands, const std::string &text) {
    pot::PlanInput in;
    in.bands = bands;
    cases.add_worked("fuzz_pot_plan", "worked", "NZ = " + gen::num(bands), pot::serialize_plan(in),
                     text);
}

/// @param[in,out] cases the cases.
/// @param[in] description one line.
/// @param[in] bands NZ.
/// @param[in] omega 9 to 16.
/// @param[in] stable the flip mode.
/// @param[in] regions regions[r][z][i].
/// @param[in] text the output of fuzz_pot_region.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the parameters of the standard
void add_region_case(gen122x1::Cases &cases, const std::string &description, std::uint32_t bands,
                     unsigned omega, bool stable, const Regions &regions, const std::string &text) {
    pot::RegionInput in;
    in.bands = bands;
    in.length = regions[0][0].size();
    in.omega = omega;
    in.stable = stable;
    in.regions = static_cast<unsigned>(regions.size());
    in.depth = 8;
    in.literal = true;
    in.given = regions;
    cases.add_worked("fuzz_pot_region", "worked", description, pot::serialize_region(in), text);
}
// NOLINTEND(bugprone-easily-swappable-parameters)

void add_plans(gen122x1::Cases &cases) {
    add_plan_case(cases, 1, R"(bands=1 levels=0 operations=0
outputs 0
)");
    add_plan_case(cases, 2, R"(bands=2 levels=1 operations=1
op l=1 i=0 primary=0 secondary=1 balanced detail=1
outputs 0 1
)");
    add_plan_case(cases, 3, R"(bands=3 levels=2 operations=2
op l=1 i=0 primary=0 secondary=1 balanced detail=2
op l=2 i=0 primary=0 secondary=2 unbalanced detail=1
outputs 0 2 1
)");
    add_plan_case(cases, 4, R"(bands=4 levels=2 operations=3
op l=1 i=0 primary=0 secondary=1 balanced detail=2
op l=1 i=1 primary=2 secondary=3 balanced detail=3
op l=2 i=0 primary=0 secondary=2 balanced detail=1
outputs 0 2 1 3
)");
    add_plan_case(cases, 5, R"(bands=5 levels=3 operations=4
op l=1 i=0 primary=0 secondary=1 balanced detail=3
op l=1 i=1 primary=2 secondary=3 balanced detail=4
op l=2 i=0 primary=2 secondary=4 unbalanced detail=2
op l=3 i=0 primary=2 secondary=0 unbalanced detail=1
outputs 2 0 4 1 3
)");
    add_plan_case(cases, 6, R"(bands=6 levels=3 operations=5
op l=1 i=0 primary=0 secondary=1 balanced detail=3
op l=1 i=1 primary=2 secondary=3 balanced detail=4
op l=1 i=2 primary=4 secondary=5 balanced detail=5
op l=2 i=0 primary=2 secondary=4 balanced detail=2
op l=3 i=0 primary=2 secondary=0 unbalanced detail=1
outputs 2 0 4 1 3 5
)");
    add_plan_case(cases, 8, R"(bands=8 levels=3 operations=7
op l=1 i=0 primary=0 secondary=1 balanced detail=4
op l=1 i=1 primary=2 secondary=3 balanced detail=5
op l=1 i=2 primary=4 secondary=5 balanced detail=6
op l=1 i=3 primary=6 secondary=7 balanced detail=7
op l=2 i=0 primary=0 secondary=2 balanced detail=2
op l=2 i=1 primary=4 secondary=6 balanced detail=3
op l=3 i=0 primary=0 secondary=4 balanced detail=1
outputs 0 4 2 6 1 3 5 7
)");
    std::vector<std::uint32_t> every{};
    for (std::uint32_t bands = 1; bands <= 40; ++bands) {
        every.push_back(bands);
    }
    for (const std::uint32_t bands :
         {63U, 64U, 65U, 66U, 127U, 128U, 129U, 255U, 256U, 257U, 1000U, 4096U, 65535U, 65536U}) {
        every.push_back(bands);
    }
    for (const std::uint32_t bands : every) {
        pot::PlanInput in;
        in.bands = bands;
        cases.add("fuzz_pot_plan", "sizes", "NZ = " + gen::num(bands), pot::serialize_plan(in));
    }
    pot::PlanInput all;
    all.every = true;
    cases.add_worked("fuzz_pot_plan", "exhaustive", "every NZ from 1 to 300 and some larger",
                     pot::serialize_plan(all), "exhaustive\n");
}

// NOLINTBEGIN(readability-function-size): tables of cases with their expected texts
void add_regions_small(gen122x1::Cases &cases) {
    add_region_case(cases, "NZ = 1: only the mean is subtracted (floor(33 / 4) = 8)", 1, 9, false,
                    {{{5, 7, 9, 12}}},
                    R"(region 0
means [8]
b []
c []
flip []
R(0) [-3 -1 1 4]
)");
    add_region_case(cases, "NZ = 1, negative values: floor(-7 / 3) = -3", 1, 9, false,
                    {{{-3, -2, -2}}},
                    R"(region 0
means [-3]
b []
c []
flip []
R(0) [0 1 1]
)");
    add_region_case(cases, "NZ = 2, one region of six samples", 2, 9, false,
                    {{{10, 12, 9, 11, 14, 8}, {4, 6, 3, 5, 8, 2}}},
                    R"(region 0
means [10 4]
b [1]
c [0]
flip [0]
R(0) [0 2 -1 1 4 -2]
R(1) [0 0 0 0 0 0]
)");
    add_region_case(cases, "NZ = 2, anticorrelated bands", 2, 10, false,
                    {{{10, 20, 30, 41}, {-5, -10, -15, -20}}},
                    R"(region 0
means [25 -13]
b [-1]
c [50]
flip [0]
R(0) [-12 -4 4 12]
R(1) [1 1 0 1]
)");
    add_region_case(cases, "NZ = 3: the second level is unbalanced", 3, 9, false,
                    {{{10, 12, 9, 11, 14, 8}, {4, 6, 3, 5, 8, 2}, {-7, 3, 0, 5, -2, 1}}},
                    R"(region 0
means [10 4 0]
b [1 1]
c [0 -128]
flip [0 0]
R(0) [-3 2 0 3 -1 1]
R(1) [-1 -5 2 -3 -8 3]
R(2) [0 0 0 0 0 0]
)");
    add_region_case(
        cases, "NZ = 4, four bands of five samples", 4, 11, false,
        {{{10, 12, 9, 11, 14}, {4, 6, 3, 5, 8}, {-7, 3, 0, 5, -2}, {20, 21, 19, 24, 18}}},
        R"(region 0
means [11 5 -1 20]
b [1 1 1]
c [0 153 -512]
flip [0 0 0]
R(0) [-3 2 0 4 -1]
R(1) [1 -1 3 -1 -4]
R(2) [0 0 0 0 0]
R(3) [3 0 -2 2 -2]
)");
    add_region_case(
        cases, "NZ = 5 (figure 4-10): two unbalanced operations", 5, 12, false,
        {{{10, 12, 9, 11}, {4, 6, 3, 5}, {-7, 3, 0, 5}, {20, 21, 19, 24}, {1, -1, 2, -2}}},
        R"(region 0
means [10 4 0 21 0]
b [1 1 -1 1]
c [0 400 969 1023]
flip [0 0 0 0]
R(0) [-3 2 0 2]
R(1) [0 2 -1 1]
R(2) [1 -1 3 -1]
R(3) [0 0 0 0]
R(4) [2 -2 -3 2]
)");
}

void add_regions_worked(gen122x1::Cases &cases) {
    add_region_case(cases, "NZ = 6", 6, 9, false,
                    {{{10, 12, 9, 11},
                      {4, 6, 3, 5},
                      {-7, 3, 0, 5},
                      {20, 21, 19, 24},
                      {1, -1, 2, -2},
                      {8, 8, 9, 7}}},
                    R"(region 0
means [10 4 0 21 0 8]
b [1 1 1 -1 1]
c [0 50 32 59 127]
flip [0 0 0 0 0]
R(0) [-3 2 0 2]
R(1) [0 2 -1 1]
R(2) [0 -1 1 0]
R(3) [0 0 0 0]
R(4) [2 -2 -3 2]
R(5) [-1 1 1 -1]
)");
    add_region_case(cases, "NZ = 8 (figure 4-9): three balanced levels", 8, 9, false,
                    {{{10, 12, 9},
                      {4, 6, 3},
                      {-7, 3, 0},
                      {20, 21, 19},
                      {1, -1, 2},
                      {8, 8, 9},
                      {30, 25, 28},
                      {0, 5, -5}}},
                    R"(region 0
means [10 4 -2 20 0 8 27 0]
b [1 1 1 -1 1 -1 1]
c [0 127 48 -40 -51 -56 -9]
flip [0 0 0 0 0 0 0]
R(0) [-1 3 -2]
R(1) [1 -1 -2]
R(2) [-1 -1 2]
R(3) [-1 0 0]
R(4) [0 0 0]
R(5) [-1 2 -2]
R(6) [-1 1 1]
R(7) [-4 0 1]
)");
    add_region_case(cases,
                    "stable mode, NZ = 2, four regions with B = -1 and the sign of C changing each "
                    "time: flips 0, 1, 0, 1",
                    2, 9, true,
                    {{{10, 20, 30, 41}, {-5, -10, -15, -20}},
                     {{3, 6, 9, 12}, {-12, -24, -36, -48}},
                     {{10, 20, 30, 41}, {-5, -10, -15, -20}},
                     {{3, 6, 9, 12}, {-12, -24, -36, -48}}},
                    R"(region 0
means [25 -13]
b [-1]
c [25]
flip [0]
R(0) [-12 -4 4 12]
R(1) [1 1 0 1]
region 1
means [7 -30]
b [-1]
c [-60]
flip [1]
R(0) [-13 -4 5 13]
R(1) [1 1 1 0]
region 2
means [25 -13]
b [-1]
c [25]
flip [0]
R(0) [-12 -4 4 12]
R(1) [1 1 0 1]
region 3
means [7 -30]
b [-1]
c [-60]
flip [1]
R(0) [-13 -4 5 13]
R(1) [1 1 1 0]
)");
    add_region_case(cases, "the same four regions in bypass mode: every flip is 0", 2, 9, false,
                    {{{10, 20, 30, 41}, {-5, -10, -15, -20}},
                     {{3, 6, 9, 12}, {-12, -24, -36, -48}},
                     {{10, 20, 30, 41}, {-5, -10, -15, -20}},
                     {{3, 6, 9, 12}, {-12, -24, -36, -48}}},
                    R"(region 0
means [25 -13]
b [-1]
c [25]
flip [0]
R(0) [-12 -4 4 12]
R(1) [1 1 0 1]
region 1
means [7 -30]
b [-1]
c [-60]
flip [0]
R(0) [13 4 -5 -13]
R(1) [-1 -1 -1 0]
region 2
means [25 -13]
b [-1]
c [25]
flip [0]
R(0) [-12 -4 4 12]
R(1) [1 1 0 1]
region 3
means [7 -30]
b [-1]
c [-60]
flip [0]
R(0) [13 4 -5 -13]
R(1) [-1 -1 -1 0]
)");
    add_region_case(cases, "stable mode, B = 1 in the second region: the flip stays", 2, 9, true,
                    {{{10, 20, 30, 41}, {-5, -10, -15, -20}},
                     {{3, 6, 9, 12}, {-12, -24, -36, -48}},
                     {{10, 20, 30, 41}, {5, 10, 15, 20}},
                     {{10, 20, 30, 41}, {-5, -10, -15, -20}}},
                    R"(region 0
means [25 -13]
b [-1]
c [25]
flip [0]
R(0) [-12 -4 4 12]
R(1) [1 1 0 1]
region 1
means [7 -30]
b [-1]
c [-60]
flip [1]
R(0) [-13 -4 5 13]
R(1) [1 1 1 0]
region 2
means [25 12]
b [1]
c [25]
flip [1]
R(0) [12 4 -4 -12]
R(1) [0 0 -1 -1]
region 3
means [25 -13]
b [-1]
c [25]
flip [1]
R(0) [12 4 -4 -12]
R(1) [-1 -1 0 -1]
)");
    add_region_case(cases, "stable mode, NZ = 3, three regions", 3, 9, true,
                    {{{10, 20, 30, 41}, {-5, -10, -15, -20}, {2, -3, 4, -1}},
                     {{3, 6, 9, 12}, {-12, -24, -36, -48}, {1, 2, -1, 0}},
                     {{10, 20, 30, 41}, {-5, -10, -15, -20}, {3, -3, 3, -3}}},
                    R"(region 0
means [25 -13 0]
b [-1 -1]
c [25 127]
flip [0 0]
R(0) [-9 -3 3 8]
R(1) [4 -4 6 -2]
R(2) [1 1 0 1]
region 1
means [7 -30 0]
b [-1 -1]
c [-60 127]
flip [1 0]
R(0) [-9 -3 4 9]
R(1) [2 3 -1 0]
R(2) [1 1 1 0]
region 2
means [25 -13 0]
b [-1 -1]
c [25 127]
flip [0 0]
R(0) [-9 -3 3 9]
R(1) [5 -4 4 -5]
R(2) [1 1 0 1]
)");
}
// NOLINTEND(readability-function-size)

void add_regions_generated(gen122x1::Cases &cases) {
    std::uint32_t seed = 1;
    for (const std::uint32_t bands : {1U, 2U, 3U, 5U, 8U, 13U, 17U, 40U}) {
        for (const unsigned omega : {9U, 12U, 16U}) {
            for (const bool stable : {false, true}) {
                pot::RegionInput in;
                in.bands = bands;
                in.length = 1U + ((bands * 37U) % 120U);
                in.omega = omega;
                in.stable = stable;
                in.regions = 1U + (seed % 4U);
                in.depth = 4U + ((seed * 5U) % 24U);
                in.wide = (seed % 3U) == 0U;
                in.is_unsigned = (seed % 2U) == 0U;
                in.independent = (seed % 11U) == 0U;
                in.seed = seed * 2654435761U;
                for (std::size_t i = 0; i < static_cast<std::size_t>(in.regions) * bands; ++i) {
                    in.gains.push_back(static_cast<int>((i * 7U + seed) % 5U) - 2);
                }
                ++seed;
                cases.add("fuzz_pot_region", "generated",
                          "NZ = " + gen::num(bands) + ", omega = " + gen::num(omega) +
                              (stable ? ", stable" : ", bypass") + ", " + gen::num(in.regions) +
                              " regions",
                          pot::serialize_region(in));
            }
        }
    }
    // Depth 31 with 64-bit samples, and depth 1, at the largest region size.
    for (const unsigned depth : {1U, 2U, 3U, 6U, 16U, 31U}) {
        pot::RegionInput in;
        in.bands = 9;
        in.length = 300;
        in.omega = 13;
        in.stable = true;
        in.regions = 3;
        in.depth = depth;
        in.wide = true;
        in.seed = depth * 77U;
        for (std::size_t i = 0; i < 27; ++i) {
            in.gains.push_back(static_cast<int>((i * 3U + depth) % 5U) - 2);
        }
        cases.add("fuzz_pot_region", "depths",
                  "NZ = 9, 300 samples, 64-bit samples of " + gen::num(depth) + " bits",
                  pot::serialize_region(in));
    }
}

} // namespace

int main(int argc, char **argv) {
    gen122x1::Cases cases;
    add_plans(cases);
    add_regions_small(cases);
    add_regions_worked(cases);
    add_regions_generated(cases);
    const gen122x1::Module module{.title =
                                      "Hand-made vectors of the multilevel structure and the POT",
                                  .program = "ccsds122x1b1_gen_pot_samples",
                                  .harnesses = {"fuzz_pot_plan", "fuzz_pot_region"}};
    return gen122x1::run_generator_with_expected(module, cases, argc, argv);
}
