// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the 2-D integer DWT: the hand-made cases of fuzz_dwt2d, built with its input
// format. Every expected output is worked out by hand here from equations 5 and 6 applied to the
// rows and then to the columns at three levels, and from the weights of table 3-4; none of it is
// computed by the code under test. The line of each case is "SUBBAND smallest largest sum" of the
// weighted coefficients.
//
// Usage: ccsds122x0b2_gen_dwt2d_samples <sample dir> <inventory file>
// for the repository: ccsds122x0b2/sample ccsds122x0b2/doc/vectors-dwt2d.md
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_dwt2d.hpp"
#include "gen_expected.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace {

namespace dwt2d = inputfmt::dwt2d;

const std::string kHarness = "fuzz_dwt2d";

struct Band {
    const char *name;
    long smallest;
    long largest;
    long sum;
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the fields in their order
    constexpr Band(const char *n, long low, long high, long total)
        : name(n), smallest(low), largest(high), sum(total) {}
};

std::string text(const std::vector<Band> &bands) {
    std::string out;
    for (const Band &b : bands) {
        out += std::string(b.name) + " " + std::to_string(b.smallest) + " " +
               std::to_string(b.largest) + " " + std::to_string(b.sum) + "\n";
    }
    return out;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the fields of the input in their order
dwt2d::Input base(dwt2d::Pattern pattern, std::uint32_t width, std::uint32_t height, unsigned depth,
                  bool is_signed) {
    dwt2d::Input in;
    in.pattern = pattern;
    in.width = width;
    in.height = height;
    in.depth = depth;
    in.signed_pixels = is_signed;
    return in;
}

/// A constant image: every row and column transforms to C = c and D = 0, so only LL3 is not
/// zero, at every level equal to c, and the weight of LL3 is 2^3.
void add_constant(gen122::Cases &cases, std::uint32_t width, std::uint32_t height, int c,
                  bool is_signed) {
    dwt2d::Input in = base(dwt2d::Pattern::Constant, width, height, 8, is_signed);
    in.c = static_cast<std::int8_t>(c);
    const long count = static_cast<long>(width / 8) * static_cast<long>(height / 8);
    const long ll3 = 8L * c;
    cases.add_worked(kHarness, "worked",
                     gen::num(width) + " x " + gen::num(height) + ", constant " +
                         std::to_string(c) + ": only LL3 is not zero, 8 c",
                     dwt2d::serialize(in),
                     text({{"HH1", 0, 0, 0},
                           {"HL1", 0, 0, 0},
                           {"LH1", 0, 0, 0},
                           {"HH2", 0, 0, 0},
                           {"HL2", 0, 0, 0},
                           {"LH2", 0, 0, 0},
                           {"HH3", 0, 0, 0},
                           {"HL3", 0, 0, 0},
                           {"LH3", 0, 0, 0},
                           {"LL3", ll3, ll3, ll3 * count}}));
}

} // namespace

// NOLINTNEXTLINE(readability-function-size): a list of hand-made cases
int main(int argc, char **argv) {
    gen122::Cases cases;
    add_constant(cases, 24, 24, 5, false);
    add_constant(cases, 24, 24, -7, true);
    add_constant(cases, 32, 40, 3, false);
    add_constant(cases, 64, 24, 0, false);

    // Horizontal ramp x on 24 x 24. A row 0 1 ... 23 gives, by equations 5 and 6, D = 0 ... 0 1 and
    // C = 0 2 4 ... 22 (D[10] = 21 - floor(23.625 - 2.5 + 1/2) = 0 and D[11] = 23 - floor(24.75 -
    // 2.5 + 1/2) = 1; C[0] = 0 and C[j] = 2j). All rows are equal, so the columns are constant:
    // LL1 rows are 0 2 ... 22, HL1 rows 0 ... 0 1, and LH1 and HH1 are zero. At level 2, the row
    // 0 2 ... 22 gives D = 0 0 0 0 0 1 and C = 0 4 ... 20; at level 3, the row 0 4 8 12 16 20 gives
    // D = (1, -1, 3) (D[0] = 4 - floor(3.5), D[1] = 12 - floor(13), D[2] = 20 - floor(17.5)) and
    // C = 0 8 16. Weights: HL1 2, HL2 4, HL3 8, LL3 8.
    {
        dwt2d::Input in = base(dwt2d::Pattern::Linear, 24, 24, 8, false);
        in.a = 1;
        cases.add_worked(kHarness, "worked", "24 x 24, pixel x (horizontal ramp)",
                         dwt2d::serialize(in),
                         text({{"HH1", 0, 0, 0},
                               {"HL1", 0, 2, 24},
                               {"LH1", 0, 0, 0},
                               {"HH2", 0, 0, 0},
                               {"HL2", 0, 4, 24},
                               {"LH2", 0, 0, 0},
                               {"HH3", 0, 0, 0},
                               {"HL3", -8, 24, 72},
                               {"LH3", 0, 0, 0},
                               {"LL3", 0, 128, 576}}));
        // The same for the columns: a vertical ramp y is the same computation after the rows
        // (constant rows give C = y, D = 0), with LH in place of HL.
        dwt2d::Input vertical = base(dwt2d::Pattern::Linear, 24, 24, 8, false);
        vertical.b = 1;
        cases.add_worked(kHarness, "worked", "24 x 24, pixel y (vertical ramp)",
                         dwt2d::serialize(vertical),
                         text({{"HH1", 0, 0, 0},
                               {"HL1", 0, 0, 0},
                               {"LH1", 0, 2, 24},
                               {"HH2", 0, 0, 0},
                               {"HL2", 0, 0, 0},
                               {"LH2", 0, 4, 24},
                               {"HH3", 0, 0, 0},
                               {"HL3", 0, 0, 0},
                               {"LH3", -8, 24, 72},
                               {"LL3", 0, 128, 576}}));
    }

    // Cases that only have to satisfy the properties: the extremes of the largest depths (whose
    // coefficients must fit in 32 bits), one case per pattern and some sizes.
    for (const bool is_signed : {false, true}) {
        for (const dwt2d::Pattern pattern :
             {dwt2d::Pattern::Checkerboard, dwt2d::Pattern::Rows, dwt2d::Pattern::Columns}) {
            const std::string kind =
                pattern == dwt2d::Pattern::Checkerboard
                    ? "checkerboard"
                    : (pattern == dwt2d::Pattern::Rows ? "alternate rows" : "alternate columns");
            cases.add(kHarness, "extremes",
                      "24 x 24, 25 bits " + std::string(is_signed ? "signed" : "unsigned") + ", " +
                          kind + " of the smallest and largest value",
                      dwt2d::serialize(base(pattern, 24, 24, 25, is_signed)));
        }
    }
    cases.add(kHarness, "extremes", "64 x 64, 25 bits unsigned, checkerboard",
              dwt2d::serialize(base(dwt2d::Pattern::Checkerboard, 64, 64, 25, false)));
    cases.add(kHarness, "extremes", "24 x 64, 1 bit, checkerboard",
              dwt2d::serialize(base(dwt2d::Pattern::Checkerboard, 24, 64, 1, false)));
    {
        dwt2d::Input in = base(dwt2d::Pattern::Samples, 40, 32, 12, true);
        for (std::uint32_t i = 0; i < 97; ++i) {
            in.samples.push_back(i * 2654435761U);
        }
        cases.add(kHarness, "samples", "40 x 32, 12 bits signed, 97 pseudo-random samples repeated",
                  dwt2d::serialize(in));
        dwt2d::Input wide = base(dwt2d::Pattern::Samples, 48, 24, 25, false);
        for (std::uint32_t i = 0; i < 61; ++i) {
            wide.samples.push_back(i * 40503U + 12345U);
        }
        cases.add(kHarness, "samples", "48 x 24, 25 bits unsigned, 61 samples repeated",
                  dwt2d::serialize(wide));
        dwt2d::Input linear = base(dwt2d::Pattern::Linear, 56, 48, 8, true);
        linear.a = 3;
        linear.b = -5;
        linear.c = 17;
        cases.add(kHarness, "samples", "56 x 48, 8 bits signed, 3 x - 5 y + 17 clamped",
                  dwt2d::serialize(linear));
    }
    dwt2d::Input every;
    every.every = true;
    cases.add_worked(kHarness, "exhaustive", "every size, the extremes of depth 25, custom weights",
                     dwt2d::serialize(every), "all sizes reconstruct\n");
    const gen122::Module module{.title = "Hand-made vectors of the 2-D integer DWT",
                                .program = "ccsds122x0b2_gen_dwt2d_samples",
                                .harnesses = {kHarness}};
    return gen122::run_generator_with_expected(module, cases, argc, argv);
}
