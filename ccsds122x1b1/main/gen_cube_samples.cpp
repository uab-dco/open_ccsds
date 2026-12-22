// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the comparison of the production core with the independent reference model:
// the hand-made cases of fuzz_core_vs_reference and fuzz_header_vs_reference, built with their
// input format (fuzz/format_cube.hpp). The same inputs go to both harnesses. A case has no
// expected output of its own: the independent reference model is the oracle that the harness
// compares the core with (the hand-worked values of the model itself are the cases of
// fuzz_reference_selftest). A case only says what it exercises.
//
// Usage: ccsds122x1b1_gen_cube_samples <sample dir> <inventory file>
// for the repository: ccsds122x1b1/sample ccsds122x1b1/doc/vectors-cube.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_cube.hpp"
#include "gen_expected.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The cases are tables: rows of plain numbers and text, each one next to what it exercises.
// NOLINTBEGIN(readability-function-size)
namespace {

namespace cube = inputfmt::cube;
using cube::CubeInput;

constexpr std::uint32_t kIdentity = 0;
constexpr std::uint32_t kIwt = 1;
constexpr std::uint32_t kPot = 2;
constexpr std::uint32_t kAat = 3;

/// A small image of three bands with the identity.
CubeInput base() {
    CubeInput in;
    in.width = 17;
    in.lines = 17;
    in.bands = 3;
    in.outputs = 3;
    in.depth = 8;
    in.blocks = 16;
    in.word = 1;
    in.user = 0xA5;
    in.setup = 2;
    in.seed = 1;
    return in;
}

/// @param[in,out] cases the cases.
/// @param[in] folder the folder of the cases.
/// @param[in] description what the case exercises.
/// @param[in] in the input.
void add_both(gen122x1::Cases &cases, const std::string &folder, const std::string &description,
              const CubeInput &in) {
    const std::vector<std::uint8_t> bytes = cube::serialize(in);
    cases.add("fuzz_core_vs_reference", folder, description, bytes);
    cases.add("fuzz_header_vs_reference", folder, description, bytes);
}

/// @param[in] gains one gain, -2 to 2, per (region, band).
/// @return them as the tail of a generated input.
std::vector<std::uint8_t> gains(const std::vector<int> &values) {
    std::vector<std::uint8_t> tail(values.size());
    std::ranges::transform(values, tail.begin(),
                           [](int value) { return static_cast<std::uint8_t>(value + 2); });
    return tail;
}

void add_identity(gen122x1::Cases &cases) {
    CubeInput in = base();
    in.bands = 1;
    in.outputs = 1;
    in.depth = 1;
    add_both(cases, "identity", "one band of 1-bit unsigned samples, no shifts", in);
    in = base();
    in.depth = 16;
    in.flags = cube::kSigned;
    in.upshift = 15;
    in.downshift = 10;
    in.word = 8;
    add_both(cases, "identity", "16-bit signed, U = 15, D = 10 (31 bits after the upshift), W = 8",
             in);
    in = base();
    in.upshift = 5;
    in.flags = cube::kExtremeSamples;
    add_both(cases, "identity", "8-bit extreme samples, U = 5, D = 0", in);
    in = base();
    in.upshift = 6;
    add_both(cases, "identity", "U - D = 6: refused by both", in);
    in = base();
    in.upshift = 12;
    in.downshift = 15;
    in.depth = 12;
    add_both(cases, "identity", "U = 12, D = 15: the downshift of equation 13 on ties", in);
}

void add_iwt(gen122x1::Cases &cases) {
    for (const std::uint64_t bands : {1U, 2U, 3U, 4U, 5U, 6U, 8U, 9U, 16U, 17U, 31U, 32U, 33U}) {
        CubeInput in = base();
        in.transform = kIwt;
        in.bands = bands;
        in.outputs = bands;
        in.seed = static_cast<std::uint32_t>(bands);
        in.upshift = static_cast<unsigned>(bands % 3U);
        in.downshift = static_cast<unsigned>(bands % 2U);
        add_both(cases, "iwt", "IWT of " + gen::num(bands) + " bands", in);
    }
    CubeInput in = base();
    in.transform = kIwt;
    in.bands = 224;
    in.outputs = 224;
    in.flags = cube::kManyBands;
    in.depth = 12;
    in.upshift = 4;
    in.downshift = 2;
    add_both(cases, "iwt", "IWT of 224 bands, U = 4, D = 2 (a lossy inverse)", in);
    in.bands = 40;
    in.outputs = 40;
    in.flags = cube::kSigned | cube::kExtremeSamples;
    in.depth = 16;
    in.upshift = 15;
    in.downshift = 10;
    add_both(cases, "iwt", "IWT, 16-bit signed extremes, U = 15 (33 bits in the transform)", in);
}

void add_pot(gen122x1::Cases &cases) {
    for (const std::uint64_t bands : {1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U, 17U, 40U}) {
        CubeInput in = base();
        in.transform = kPot;
        in.bands = bands;
        in.outputs = bands;
        in.seed = static_cast<std::uint32_t>(10U + bands);
        in.region_height = 4;
        in.omega = 9U + static_cast<unsigned>(bands % 8U);
        in.flags = (bands % 2U == 0U) ? cube::kStable : 0U;
        in.tail = gains({2, -2, 1, 0, -1, 2, -2, 1});
        add_both(cases, "pot", "POT of " + gen::num(bands) + " bands, omega " + gen::num(in.omega),
                 in);
    }
    for (const unsigned f : {1U, 2U, 8U, 16U, 32U}) {
        CubeInput in = base();
        in.transform = kPot;
        in.bands = 5;
        in.outputs = 5;
        in.lines = 100;
        in.blocks = 18;
        in.region_height = f;
        in.flags = cube::kStable;
        in.tail = gains({2, -2, 2, -1, 1, -2, 2, -2, 0, 1});
        add_both(cases, "pot",
                 "POT of 5 bands, region height " + gen::num(f) + ", stable, 100 lines", in);
    }
    for (const std::uint32_t transform : {kPot, kAat}) {
        // S' = 24 and 3 blocks per line: a collection has 64 lines, so F = 32 holds equation 93 and
        // a collection has two regions (the last one has fewer lines).
        CubeInput g = base();
        g.transform = transform;
        g.bands = 4;
        g.outputs = 3;
        g.lines = 100;
        g.blocks = 24;
        g.region_height = 32;
        g.psi = 4;
        g.flags = cube::kStable;
        g.seed = 31;
        g.tail = gains({2, -2, 2, -2, 2, -1, 1, -2});
        add_both(cases, transform == kPot ? "pot" : "aat",
                 "F = 32 with 64 lines per collection: two collections, two regions in the first",
                 g);
    }
    CubeInput in = base();
    in.transform = kPot;
    in.bands = 6;
    in.outputs = 6;
    in.lines = 100;
    in.blocks = 18;
    in.region_height = 1;
    in.omega = 16;
    in.flags = cube::kStable;
    in.tail = gains({2, -2, 2, -2, 2, -2, -2, 2, -2, 2, -2, 2});
    add_both(cases, "pot",
             "stable mode, three collections, the sign of C alternates region after region", in);
    in.flags = cube::kStable | cube::kConstantBands;
    add_both(cases, "pot", "every band a constant: zero variance and covariance (C at its clips)",
             in);
    in.flags = cube::kStable | cube::kExtremeSamples;
    in.depth = 16;
    in.upshift = 15;
    in.downshift = 10;
    in.bands = 4;
    in.outputs = 4;
    add_both(cases, "pot", "16-bit unsigned extremes, U = 15 (31 bits, the 64-bit path)", in);
    in.flags = cube::kSigned | cube::kIndependent;
    in.upshift = 0;
    in.downshift = 0;
    in.depth = 10;
    add_both(cases, "pot", "independent bands, signed 10-bit samples", in);
    in = base();
    in.transform = kPot;
    in.bands = 224;
    in.outputs = 224;
    in.flags = cube::kManyBands | cube::kStable;
    in.omega = 12;
    in.depth = 12;
    in.upshift = 2;
    in.downshift = 0;
    in.region_height = 1;
    in.tail = gains({1, 0, -1, 2, -2});
    add_both(cases, "pot", "POT of 224 bands, stable, U = 2", in);
}

void add_aat(gen122x1::Cases &cases) {
    // The note of 4.6.3.3 against the equation as drawn: X + V = (5, -2, 6), Q rows
    // (1, 2, 3) and (4, 5, 6), Psi = 2. Every term rounded alone gives, for row 0, 1 - 1 + 4 = 4
    // (5/4 = 1.25, -2/4 = -0.5 a tie toward zero, 18/4 = 4.5 a tie toward zero) and, for row 1,
    // 5 - 2 + 9 = 12 (20/4 = 5, -10/4 = -2.5 a tie, 36/4 = 9); the sum rounded once gives
    // 19/4 = 4.75 -> 5 and 46/4 = 11.5 -> 11. The core uses the first one, as drawn.
    CubeInput in = base();
    in.transform = kAat;
    in.literal = true;
    in.flags = cube::kSigned;
    in.depth = 4;
    in.outputs = 2;
    in.psi = 2;
    in.region_height = 32;
    constexpr std::size_t kPlane = std::size_t{17} * 17U;
    in.samples.assign(kPlane * 3U, 0);
    const std::int64_t pixel[3] = {5, -2, 6};
    for (std::size_t z = 0; z < 3; ++z) {
        for (std::size_t i = 0; i < kPlane; ++i) {
            in.samples[(z * kPlane) + i] = pixel[z];
        }
    }
    in.groups.push_back(cube::Elements{.v = {0, 0, 0}, .q = {1, 2, 3, 4, 5, 6}});
    add_both(cases, "aat",
             "the rounding of equation 86 on every term, Q = (1 2 3 / 4 5 6)", in);
    in.groups[0].v = {-5, 2, 1};
    in.psi = 1;
    add_both(cases, "aat", "an offset V that cancels the samples, ties of [x / 2]", in);
    for (const unsigned psi : {0U, 1U, 16U, 31U, 32U}) {
        CubeInput g = base();
        g.transform = kAat;
        g.bands = 4;
        g.outputs = 3;
        g.region_height = 4;
        g.psi = psi;
        g.seed = 100U + psi;
        g.depth = 10;
        g.upshift = 3;
        g.downshift = 1;
        g.flags = (psi % 2U == 0U) ? cube::kExtremeElements : 0U;
        add_both(cases, "aat",
                 "Psi = " + gen::num(psi) +
                     (psi == 32U ? " (the field holds 31: refused by both)" : ""),
                 g);
    }
    for (const unsigned share : {0U, 1U, 3U, 8U}) {
        CubeInput g = base();
        g.transform = kAat;
        g.bands = 3;
        g.outputs = 2;
        g.lines = 100;
        g.blocks = 18;
        g.region_height = 1;
        g.share = share;
        g.seed = 200U + share;
        g.psi = 5;
        g.setup = 1;
        add_both(cases, "aat",
                 "regions in groups of " + gen::num(1U << share) +
                     " share Q and V (Repeat when all of a collection do), three collections",
                 g);
    }
    CubeInput g = base();
    g.transform = kAat;
    g.bands = 6;
    g.outputs = 1;
    g.psi = 8;
    g.full32 = true;
    g.region_height = 2;
    add_both(cases, "aat",
             "both bit depths written as 32 (zero in the field), read by the core", g);
    g.bands = 40;
    g.outputs = 40;
    g.flags = cube::kManyBands;
    g.psi = 20;
    g.upshift = 0;
    g.region_height = 8;
    add_both(cases, "aat", "a square matrix of 40 bands", g);
}

void add_padding(gen122x1::Cases &cases) {
    for (unsigned word = 1; word <= 8; ++word) {
        for (unsigned setup = 0; setup < 3; ++setup) {
            CubeInput in = base();
            in.word = word;
            in.setup = setup;
            in.transform = word % 4U;
            in.bands = 3;
            in.outputs = 2;
            in.psi = 3;
            in.region_height = 2;
            in.depth = 5U + word;
            in.seed = word * 3U + setup;
            add_both(
                cases, "padding",
                "W = " + gen::num(word) + ", Setup Metadata " +
                    (setup == 0U ? "never" : (setup == 1U ? "in the first collection" : "always")) +
                    ", transform " + gen::num(in.transform),
                in);
        }
    }
}

/// A case of the layout-only mode.
struct LayoutCase {
    const char *description;
    std::uint64_t width;
    std::uint64_t lines;
    std::uint64_t blocks;
    std::uint64_t factor;
    std::uint32_t transform;
    unsigned height;
    unsigned flags;
};

void add_layout(gen122x1::Cases &cases) {
    const std::vector<LayoutCase> list = {
        {.description = "17 x 17, S' = 16, R = 3, the identity: one collection",
         .width = 17,
         .lines = 17,
         .blocks = 16,
         .factor = 0,
         .transform = kIdentity,
         .height = 1,
         .flags = 0},
        {.description = "680 wide, a million lines, S' = 85, R = 1: many collections, the IWT",
         .width = 680,
         .lines = 999999,
         .blocks = 85,
         .factor = 0,
         .transform = kIwt,
         .height = 1,
         .flags = 0},
        {.description = "the largest width 65536, S' = 2^20, R = 64: K = 65536 (refused by both)",
         .width = 65536,
         .lines = 17,
         .blocks = 1048576,
         .factor = 63,
         .transform = kPot,
         .height = 1,
         .flags = 0},
        {.description = "the largest width, S' = 2^20, R = 1, F = 1: K = 1024, K' of the last "
                        "collection",
         .width = 65536,
         .lines = 100000,
         .blocks = 1048576,
         .factor = 0,
         .transform = kPot,
         .height = 1,
         .flags = 0},
        {.description = "F = 32 and a collection of 40 lines: equation 93 refuses",
         .width = 40,
         .lines = 500,
         .blocks = 25,
         .factor = 0,
         .transform = kPot,
         .height = 32,
         .flags = cube::kRawFactor},
        {.description = "F = 16, equation 93 holds",
         .width = 24,
         .lines = 500,
         .blocks = 18,
         .factor = 1,
         .transform = kAat,
         .height = 16,
         .flags = 0},
        {.description = "the AAT with a million lines, F = 8: many regions and collections",
         .width = 1000,
         .lines = 1000000,
         .blocks = 125,
         .factor = 0,
         .transform = kAat,
         .height = 8,
         .flags = 0},
    };
    for (const LayoutCase &c : list) {
        CubeInput in = base();
        in.layout_only = true;
        in.width = c.width;
        in.lines = c.lines;
        in.blocks = c.blocks;
        in.factor = c.factor;
        in.transform = c.transform;
        in.region_height = c.height;
        in.flags = c.flags;
        in.word = 3;
        cases.add("fuzz_header_vs_reference", "layout", c.description, cube::serialize(in));
    }
}

/// A tampered header of the first collection.
void add_tamper(gen122x1::Cases &cases) {
    const auto tamper = [&](const std::string &description, CubeInput in, std::uint64_t bit,
                            bool cut) {
        in.tamper = !cut;
        in.cut = cut;
        in.tamper_position = bit;
        in.tamper_collection = 0;
        cases.add("fuzz_header_vs_reference", "tamper", description, cube::serialize(in));
    };
    CubeInput id = base();
    id.setup = 2;
    tamper("identity: a reserved bit of the Mandatory Metadata inverted", id, 27, false);
    tamper("identity: a reserved bit of the Setup Metadata inverted", id, 58, false);
    tamper("identity: the First Collection flag inverted", id, 24, false);
    tamper("identity: the top bit of U inverted (U - D above 5)", id, 48, false);
    tamper(
        "identity: a bit of the padding of W = 8 inverted",
        [&] {
            CubeInput c = id;
            c.word = 8;
            return c;
        }(),
        100, false);
    tamper("identity: the Setup Metadata Flag inverted", id, 26, false);
    tamper("identity: the transform code inverted (not compared)", id, 70, false);
    tamper("identity: cut after 3 bytes", id, 3, true);
    tamper("identity: cut after 0 bytes", id, 0, true);
    CubeInput pot = base();
    pot.transform = kPot;
    pot.bands = 4;
    pot.outputs = 4;
    pot.flags = cube::kStable;
    pot.region_height = 32;
    pot.tail = gains({2, -2, 1, 0});
    tamper("POT: the reserved bit of the first piece inverted", pot, 95, false);
    tamper("POT: a bit of Number of Regions inverted", pot, 80, false);
    tamper("POT: the flip mode bit inverted", pot, 94, false);
    tamper("POT: the Region Height code 5 made 7", pot, 89, false);
    tamper("POT: a bit of the means inverted", pot, 110, false);
    tamper("POT: a bit of the third piece inverted", pot, 270, false);
    tamper("POT: cut in the middle of the means", pot, 16, true);
    CubeInput aat = base();
    aat.transform = kAat;
    aat.bands = 3;
    aat.outputs = 2;
    aat.region_height = 4;
    aat.psi = 7;
    tamper("AAT: the Repeat bit inverted", aat, 72 + 16 + 3 + 5 + 16, false);
    tamper("AAT: the least significant bit of Input Z Size inverted", aat, 72 + 16 + 3 + 5 + 15,
           false);
    tamper("AAT: a bit of the Scaling Factor inverted", aat, 72 + 16 + 3 + 2, false);
    tamper("AAT: a reserved bit of table 5-7 inverted", aat, 72 + 48 + 1, false);
    tamper("AAT: cut in the middle of the matrix", aat, 20, true);
}

} // namespace
// NOLINTEND(readability-function-size)

int main(int argc, char **argv) {
    gen122x1::Cases cases;
    add_identity(cases);
    add_iwt(cases);
    add_pot(cases);
    add_aat(cases);
    add_padding(cases);
    add_layout(cases);
    add_tamper(cases);
    const gen122x1::Module module{
        .title = "Hand-made cases of the comparison of the core with the reference model",
        .program = "ccsds122x1b1_gen_cube_samples",
        .harnesses = {"fuzz_core_vs_reference", "fuzz_header_vs_reference"}};
    return gen122x1::run_generator_with_expected(module, cases, argc, argv);
}
