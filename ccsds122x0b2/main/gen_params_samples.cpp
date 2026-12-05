// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the image parameters: the hand-made cases of fuzz_params, built with its input
// format. The expected outputs are worked out by hand here from 3.2 (limits of table 3-1, width
// 17 to 2^20, at least 17 rows), 3.2.5 (padding to a multiple of eight, appended columns copy the
// right-most column, appended rows the last row) and 4.1 (one block per 8 x 8 pixels); the padded
// images are written out by the clamping rule of 3.2.5, not by the code under test.
//
// Usage: ccsds122x0b2_gen_params_samples <sample dir> <inventory file>
// for the repository: ccsds122x0b2/sample ccsds122x0b2/doc/vectors-params.md
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_params.hpp"
#include "gen_expected.hpp"

#include <algorithm>
#include <cstdint>
#include <string>

namespace {

namespace params = inputfmt::params;
using Bytes = std::vector<std::uint8_t>;

const std::string kHarness = "fuzz_params";
constexpr std::uint32_t kTwoPow20 = 1048576U;

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the fields of a case in their order
Bytes geometry(std::uint32_t width, std::uint32_t height, std::uint32_t depth, bool is_signed,
               bool integer) {
    params::Input in;
    in.kind = params::Kind::Geometry;
    in.width = width;
    in.height = height;
    in.bit_depth = depth;
    in.signed_pixels = is_signed;
    in.integer_dwt = integer;
    return params::serialize(in);
}

void add_geometry_cases(gen122::Cases &cases) {
    const auto add = [&cases](std::uint32_t width, std::uint32_t height, std::uint32_t depth,
                              bool is_signed, bool integer, const std::string &why,
                              const std::string &result) {
        cases.add_worked(kHarness, "geometry",
                         gen::num(width) + " x " + gen::num(height) + ", " + gen::num(depth) +
                             " bits, " + (is_signed ? "signed, " : "unsigned, ") +
                             (integer ? "integer: " : "float: ") + why,
                         geometry(width, height, depth, is_signed, integer), result + "\n");
    };
    add(17, 17, 8, false, true, "smallest image, padded by 7 columns and 7 rows",
        "ok 24x24 pad 7 7 blocks 3x3 9");
    add(24, 24, 8, false, true, "no padding", "ok 24x24 pad 0 0 blocks 3x3 9");
    add(25, 17, 16, false, true, "25 pads to 32", "ok 32x24 pad 7 7 blocks 4x3 12");
    add(17, 32, 16, true, true, "32 rows need no padding", "ok 24x32 pad 7 0 blocks 3x4 12");
    add(kTwoPow20, 17, 25, true, true, "largest width",
        "ok 1048576x24 pad 0 7 blocks 131072x3 393216");
    add(1000, 1001, 12, false, false, "1000 is a multiple of 8, 1001 pads to 1008",
        "ok 1000x1008 pad 0 7 blocks 125x126 15750");
    add(17, 0xFFFFFFF8U, 8, false, true,
        "largest height of this implementation (not in the standard)",
        "ok 24x4294967288 pad 7 0 blocks 3x536870911 1610612733");
    add(17, 0xFFFFFFF9U, 8, false, true, "one row above the largest height", "invalid");
    add(16, 17, 8, false, true, "width below 17", "invalid");
    add(kTwoPow20 + 1U, 17, 8, false, true, "width above 2^20", "invalid");
    add(17, 16, 8, false, true, "fewer than 17 rows", "invalid");
    add(17, 0, 8, false, true, "no rows", "invalid");
    add(17, 17, 0, false, true, "bit depth 0", "invalid");
    // Table 3-1: integer 25 and 25; float 27 unsigned and 28 signed.
    add(17, 17, 25, false, true, "integer, 25 bits unsigned", "ok 24x24 pad 7 7 blocks 3x3 9");
    add(17, 17, 25, true, true, "integer, 25 bits signed", "ok 24x24 pad 7 7 blocks 3x3 9");
    add(17, 17, 26, false, true, "integer, 26 bits unsigned", "invalid");
    add(17, 17, 26, true, true, "integer, 26 bits signed", "invalid");
    add(17, 17, 27, false, false, "float, 27 bits unsigned", "ok 24x24 pad 7 7 blocks 3x3 9");
    add(17, 17, 28, false, false, "float, 28 bits unsigned", "invalid");
    add(17, 17, 28, true, false, "float, 28 bits signed", "ok 24x24 pad 7 7 blocks 3x3 9");
    add(17, 17, 29, true, false, "float, 29 bits signed", "invalid");
    add(17, 17, 1, false, true, "1 bit", "ok 24x24 pad 7 7 blocks 3x3 9");
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the fields of a case in their order
Bytes padding(std::uint32_t width, std::uint32_t height, std::uint32_t seed,
              const std::vector<std::int8_t> &pixels) {
    params::Input in;
    in.kind = params::Kind::Padding;
    in.width = width;
    in.height = height;
    in.seed = seed;
    in.pixels = pixels;
    return params::serialize(in);
}

/// The padded image by the rule of 3.2.5 (appended columns copy the right-most column, appended
/// rows copy the last row), with the pixel that fuzz_params defines for a case.
///
/// @param[in] width the width.
/// @param[in] height the height.
/// @param[in] seed the seed of the pattern seed + x + 100 y.
/// @param[in] pixels the pixels, row by row from the start, repeated; empty for the pattern.
/// @return the expected output.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the fields of a case in their order
std::string padded_text(std::uint32_t width, std::uint32_t height, std::uint32_t seed,
                        const std::vector<std::int8_t> &pixels) {
    const std::uint32_t padded_width = (width + 7) / 8 * 8;
    const std::uint32_t padded_height = (height + 7) / 8 * 8;
    std::string text = gen::num(width) + "x" + gen::num(height) + " -> " + gen::num(padded_width) +
                       "x" + gen::num(padded_height) + "\n";
    for (std::uint32_t y = 0; y < padded_height; ++y) {
        for (std::uint32_t x = 0; x < padded_width; ++x) {
            const std::uint32_t source_x = std::min(x, width - 1);
            const std::uint32_t source_y = std::min(y, height - 1);
            const long value =
                pixels.empty() ? static_cast<long>(seed % 100000U) + source_x + 100L * source_y
                               : pixels[(static_cast<std::size_t>(source_y) * width + source_x) %
                                        pixels.size()];
            text += (x == 0 ? "" : " ") + std::to_string(value);
        }
        text += "\n";
    }
    return text;
}

void add_padding_cases(gen122::Cases &cases) {
    const auto add = [&cases](std::uint32_t width, std::uint32_t height, std::uint32_t seed,
                              const std::vector<std::int8_t> &pixels, const std::string &why) {
        cases.add_worked(
            kHarness, "padding", gen::num(width) + " x " + gen::num(height) + ": " + why,
            padding(width, height, seed, pixels), padded_text(width, height, seed, pixels));
    };
    add(17, 17, 0, {}, "7 columns and 7 rows appended, pixel x + 100 y");
    add(24, 24, 5, {}, "no padding, pixel 5 + x + 100 y");
    add(18, 17, 0, {}, "6 columns appended");
    add(17, 23, 1000, {}, "1 row appended");
    add(20, 31, 0, {}, "4 columns and 1 row appended");
    add(64, 64, 3, {}, "largest of the case, no padding");
    add(17, 17, 0, {-1, 5, 7}, "negative pixels repeated from a 3-pixel list");
    add(19, 18, 0, {-128, 127, 0, 1}, "extreme byte values, 5 columns and 6 rows appended");
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the fields of a case in their order
Bytes height_input(std::uint32_t width, std::uint64_t blocks, std::uint32_t pad_rows) {
    params::Input in;
    in.kind = params::Kind::Height;
    in.width = width;
    in.blocks = blocks;
    in.pad_rows = pad_rows;
    return params::serialize(in);
}

void add_height_cases(gen122::Cases &cases) {
    const auto add = [&cases](std::uint32_t width, std::uint64_t blocks, std::uint32_t pad_rows,
                              const std::string &why, const std::string &result) {
        cases.add_worked(kHarness, "height",
                         "width " + gen::num(width) + ", " + gen::num(blocks) +
                             " blocks, PadRows " + gen::num(pad_rows) + ": " + why,
                         height_input(width, blocks, pad_rows), result + "\n");
    };
    // Width 17 pads to 24, so a block row holds 3 blocks and stands for 8 rows.
    add(17, 9, 7, "3 block rows are 24 rows, 7 of them padding", "height=17");
    add(17, 9, 0, "24 rows, no padding", "height=24");
    add(17, 10, 0, "blocks that do not fill a block row", "invalid");
    add(17, 6, 0, "16 rows are fewer than 17", "invalid");
    add(17, 6, 1, "15 rows", "invalid");
    add(17, 9, 8, "PadRows is 3 bits in the header: 8 is not a value", "invalid");
    add(17, 9, 9, "PadRows 9", "invalid");
    add(16, 9, 0, "width below 17", "invalid");
    add(kTwoPow20, 131072ULL * 3, 7, "the largest width, 3 block rows", "height=17");
    add(24, 15, 3, "width 24: 3 blocks per row, 5 block rows, 40 rows, 3 padding", "height=37");
    add(17, 3ULL * 536870911ULL, 0, "the largest height of this implementation",
        "height=4294967288");
    add(17, 3ULL * 536870912ULL, 0, "one block row more", "invalid");
    add(17, 0, 0, "no blocks", "invalid");
    add(17, 0, 3, "no blocks cannot hold 3 padding rows", "invalid");
    add(kTwoPow20 + 1U, 9, 0, "width above 2^20", "invalid");
}

} // namespace

// NOLINTNEXTLINE(readability-function-size): a list of hand-made cases
int main(int argc, char **argv) {
    gen122::Cases cases;
    add_geometry_cases(cases);
    add_padding_cases(cases);
    add_height_cases(cases);
    const params::Input every;
    cases.add_worked(kHarness, "exhaustive",
                     "limits, geometry, height, floor and weights over small ranges",
                     params::serialize(every), "all parameters consistent\n");
    const gen122::Module module{.title = "Hand-made vectors of the image parameters",
                                .program = "ccsds122x0b2_gen_params_samples",
                                .harnesses = {kHarness}};
    return gen122::run_generator_with_expected(module, cases, argc, argv);
}
