// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the blocks: the hand-made cases of fuzz_blocks, built with its input format.
// The expected outputs are written out here from tables 4-1 and 4-2 (the coordinates of the 63 AC
// coefficients for the DC coefficients at (0, 0) and at (1, 2) of LL3, typed as printed) and from
// the definition of a segment (S blocks, the last one the rest); none of it is computed by the
// code under test.
//
// Usage: ccsds122x0b2_gen_blocks_samples <sample dir> <inventory file>
// for the repository: ccsds122x0b2/sample ccsds122x0b2/doc/vectors-blocks.md
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_blocks.hpp"
#include "gen_expected.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace {

namespace blocks = inputfmt::blocks;

const std::string kHarness = "fuzz_blocks";

struct Coordinate {
    int row;
    int column;
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): row and column are conventional
    constexpr Coordinate(int r, int c) : row(r), column(c) {}
};

std::string line(int index, const std::string &subband, Coordinate c) {
    return std::to_string(index) + ": " + subband + " " + std::to_string(c.row) + " " +
           std::to_string(c.column) + "\n";
}

/// The block whose DC coefficient is at (0, 0), table 4-1 with r = c = 0.
std::string layout_at_origin() {
    // Children of a family: (2r, 2c), (2r, 2c+1), (2r+1, 2c), (2r+1, 2c+1).
    const std::vector<Coordinate> children = {{0, 0}, {0, 1}, {1, 0}, {1, 1}};
    // Grandchildren groups Hi0 to Hi3, four coefficients each.
    const std::vector<std::vector<Coordinate>> groups = {
        {{0, 0}, {0, 1}, {1, 0}, {1, 1}},  // (4r, 4c), (4r, 4c+1), (4r+1, 4c), (4r+1, 4c+1)
        {{0, 2}, {0, 3}, {1, 2}, {1, 3}},  // (4r, 4c+2), (4r, 4c+3), (4r+1, 4c+2), (4r+1, 4c+3)
        {{2, 0}, {2, 1}, {3, 0}, {3, 1}},  // (4r+2, 4c), ...
        {{2, 2}, {2, 3}, {3, 2}, {3, 3}}}; // (4r+2, 4c+2), ...
    const std::vector<std::string> third = {"HL3", "LH3", "HH3"};
    const std::vector<std::string> second = {"HL2", "LH2", "HH2"};
    const std::vector<std::string> first = {"HL1", "LH1", "HH1"};
    std::string text = line(0, "LL3", {0, 0});
    int index = 1;
    for (const std::string &band : third) {
        text += line(index++, band, {0, 0});
    }
    for (const std::string &band : second) {
        for (const Coordinate c : children) {
            text += line(index++, band, c);
        }
    }
    for (const std::string &band : first) {
        for (const auto &group : groups) {
            for (const Coordinate c : group) {
                text += line(index++, band, c);
            }
        }
    }
    return text;
}

/// The block whose DC coefficient is at (1, 2): parent (1, 2); children (2, 4), (2, 5), (3, 4),
/// (3, 5); grandchildren (4, 8), (4, 9), (5, 8), (5, 9); (4, 10), (4, 11), (5, 10), (5, 11);
/// (6, 8), (6, 9), (7, 8), (7, 9); (6, 10), (6, 11), (7, 10), (7, 11).
std::string layout_at_1_2() {
    const std::vector<Coordinate> children = {{2, 4}, {2, 5}, {3, 4}, {3, 5}};
    const std::vector<std::vector<Coordinate>> groups = {{{4, 8}, {4, 9}, {5, 8}, {5, 9}},
                                                         {{4, 10}, {4, 11}, {5, 10}, {5, 11}},
                                                         {{6, 8}, {6, 9}, {7, 8}, {7, 9}},
                                                         {{6, 10}, {6, 11}, {7, 10}, {7, 11}}};
    const std::vector<std::string> third = {"HL3", "LH3", "HH3"};
    const std::vector<std::string> second = {"HL2", "LH2", "HH2"};
    const std::vector<std::string> first = {"HL1", "LH1", "HH1"};
    std::string text = line(0, "LL3", {1, 2});
    int index = 1;
    for (const std::string &band : third) {
        text += line(index++, band, {1, 2});
    }
    for (const std::string &band : second) {
        for (const Coordinate c : children) {
            text += line(index++, band, c);
        }
    }
    for (const std::string &band : first) {
        for (const auto &group : groups) {
            for (const Coordinate c : group) {
                text += line(index++, band, c);
            }
        }
    }
    return text;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): width, height and block are conventional
std::vector<std::uint8_t> layout_input(std::uint32_t width, std::uint32_t height,
                                       std::uint32_t block) {
    blocks::Input in;
    in.kind = blocks::Kind::Layout;
    in.width = width;
    in.height = height;
    in.block = block;
    return blocks::serialize(in);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the fields of the input in their order
std::vector<std::uint8_t> segments_input(std::uint32_t width, std::uint32_t height, std::uint32_t s,
                                         std::uint32_t seed) {
    blocks::Input in;
    in.kind = blocks::Kind::Segments;
    in.width = width;
    in.height = height;
    in.segment_blocks = s;
    in.seed = seed;
    return blocks::serialize(in);
}

} // namespace

// NOLINTNEXTLINE(readability-function-size): a list of hand-made cases
int main(int argc, char **argv) {
    gen122::Cases cases;
    // 24 x 24 has 3 x 3 blocks of 8 x 8; block number = 3 r + c.
    cases.add_worked(kHarness, "layout",
                     "24 x 24, the block with its DC at (0, 0): all 64 coefficients",
                     layout_input(24, 24, 0), layout_at_origin());
    cases.add_worked(kHarness, "layout", "24 x 24, the block with its DC at (1, 2) (block 5)",
                     layout_input(24, 24, 5), layout_at_1_2());
    // 64 x 64: blocks 8 x 8, the block with its DC at (0, 0) is block 0 and the one at (1, 2) is
    // block 8 + 2 = 10.
    cases.add_worked(kHarness, "layout", "64 x 64, the block with its DC at (1, 2) (block 10)",
                     layout_input(64, 64, 10), layout_at_1_2());
    cases.add(kHarness, "layout", "24 x 24, the last block (8)", layout_input(24, 24, 8));
    cases.add(kHarness, "layout",
              "64 x 24, the block at the right edge of the second row (block 15)",
              layout_input(64, 24, 15));
    cases.add(kHarness, "layout", "24 x 64, the last block (23)", layout_input(24, 64, 23));

    struct Segmentation {
        std::uint32_t width;
        std::uint32_t height;
        std::uint32_t s;
        const char *result;
        // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the fields in their order
        constexpr Segmentation(std::uint32_t w, std::uint32_t h, std::uint32_t blocks,
                               const char *text)
            : width(w), height(h), s(blocks), result(text) {}
    };
    for (const Segmentation &c : {
             Segmentation{24, 24, 1, "blocks 9 segments 9 last 1"},
             Segmentation{24, 24, 2, "blocks 9 segments 5 last 1"},
             Segmentation{24, 24, 4, "blocks 9 segments 3 last 1"},
             Segmentation{24, 24, 9, "blocks 9 segments 1 last 9"},
             Segmentation{24, 24, 16, "blocks 9 segments 1 last 9"},
             Segmentation{32, 24, 5, "blocks 12 segments 3 last 2"},
             Segmentation{64, 64, 17, "blocks 64 segments 4 last 13"},
             Segmentation{64, 64, 64, "blocks 64 segments 1 last 64"},
             Segmentation{64, 64, 80, "blocks 64 segments 1 last 64"},
             Segmentation{40, 48, 7, "blocks 30 segments 5 last 2"},
         }) {
        cases.add_worked(kHarness, "segments",
                         gen::num(c.width) + " x " + gen::num(c.height) + " in segments of " +
                             gen::num(c.s) + " blocks",
                         segments_input(c.width, c.height, c.s, 1234),
                         std::string(c.result) + "\n");
    }
    cases.add(kHarness, "segments", "56 x 56 in segments of 3 blocks, other content",
              segments_input(56, 56, 3, 99));
    blocks::Input every;
    every.every = true;
    cases.add_worked(kHarness, "exhaustive", "every size, every segmentation",
                     blocks::serialize(every), "all blocks consistent\n");
    const gen122::Module module{.title = "Hand-made vectors of the blocks",
                                .program = "ccsds122x0b2_gen_blocks_samples",
                                .harnesses = {kHarness}};
    return gen122::run_generator_with_expected(module, cases, argc, argv);
}
