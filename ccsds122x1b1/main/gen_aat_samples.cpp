// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the affine operation: the hand-made cases of fuzz_aat, built with its input
// format (fuzz/format_aat.hpp). Every expected output is written out here as text, derived by hand
// from equation 86 with [x] of equation 7 (the ties go toward zero); the products of the large
// cases were obtained with an independent calculator (Python integers), never with the code under
// test.
//
// Usage: ccsds122x1b1_gen_aat_samples <sample dir> <inventory file>
// for the repository: ccsds122x1b1/sample ccsds122x1b1/doc/vectors-aat.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_aat.hpp"
#include "gen_expected.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

namespace aat = inputfmt::aat;
using Ints = std::vector<std::int64_t>;

/// A literal input of the plain mode.
///
/// @param[in] bands NZ.
/// @param[in] outputs NTZ.
/// @param[in] psi Psi.
/// @param[in] matrix Q, row by row.
/// @param[in] offsets V.
/// @param[in] vectors the samples of each vector.
/// @return the input.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the parameters of the standard
aat::Input plain(std::size_t bands, std::size_t outputs, unsigned psi, const Ints &matrix,
                 const Ints &offsets, const std::vector<Ints> &vectors) {
    aat::Input in;
    in.literal = true;
    in.is_signed = true;
    in.depth = 31;
    in.bands = bands;
    in.outputs = outputs;
    in.psi = psi;
    in.matrix = matrix;
    in.offsets = offsets;
    in.vectors = vectors;
    in.count = vectors.size();
    return in;
}

/// @param[in] in a plain input.
/// @return its first line.
std::string head(const aat::Input &in) {
    return "nz=" + gen::num(in.bands) + " ntz=" + gen::num(in.outputs) +
           " psi=" + gen::num(in.psi) + (in.derived ? " derived" : " plain") + "\n";
}

void add_plain(gen122x1::Cases &cases, const std::string &description, const aat::Input &in,
               const std::string &lines) {
    cases.add_worked("fuzz_aat", "worked", description, aat::serialize(in), head(in) + lines);
}

void add_worked(gen122x1::Cases &cases) {
    // Psi = 1: [3/2] = 1 (1.5 goes toward zero), [-3/2] = -1, [1/2] = 0, [-3 x 1/2] = [-1.5] = -1.
    add_plain(cases,
              "Psi = 1, a 2 x 2 matrix: y0 = [3/2] + [-3/2] = 1 - 1, y1 = [1/2] + [-3/2] = 0 - 1",
              plain(2, 2, 1, {3, 1, 1, 1}, {0, 0}, {{1, -3}}), "y [0 -1]\n");
    // The ties of [x / 2], and of [x / 4], [x / 8] with an offset.
    add_plain(cases, "NZ = 1, Psi = 1: [x / 2] for x = 1, -1, 3, -3, 5, -5, 0, 2",
              plain(1, 1, 1, {1}, {0}, {{1}, {-1}, {3}, {-3}, {5}, {-5}, {0}, {2}}),
              "y [0]\ny [0]\ny [1]\ny [-1]\ny [2]\ny [-2]\ny [0]\ny [1]\n");
    add_plain(cases, "NZ = 1, Psi = 2: [x / 4] for x = 1, 2, 3, 5, 6, -2, -6",
              plain(1, 1, 2, {1}, {0}, {{1}, {2}, {3}, {5}, {6}, {-2}, {-6}}),
              "y [0]\ny [0]\ny [1]\ny [1]\ny [1]\ny [0]\ny [-1]\n");
    add_plain(cases, "NZ = 1, Psi = 3, V = 3: [(x + 3) / 8] for x = 1, 2, -1: 4/8, 5/8, 2/8",
              plain(1, 1, 3, {1}, {3}, {{1}, {2}, {-1}}), "y [0]\ny [1]\ny [0]\n");
    add_plain(cases, "Psi = 0: y = 2 (5 + 1) - 3 (7 + 1) = -12",
              plain(2, 1, 0, {2, -3}, {1, 1}, {{5, 7}}), "y [-12]\n");
    // NTZ < NZ: y0 = [(3 x 11 - 5 x -6 + 7 x 9) / 4 terms one by one].
    // Terms of y0: [33/4] = 8, [-5 x -6 = 30 / 4 = 7.5] = 7, [63/4 = 15.75] = 16: 31.
    // Terms of y1: [11/4 = 2.75] = 3, [-6/4 = -1.5] = -1, [-9/4 = -2.25] = -2: 0.
    add_plain(cases, "NZ = 3, NTZ = 2, Psi = 2: every term is rounded alone",
              plain(3, 2, 2, {3, -5, 7, 1, 1, -1}, {1, -2, 3}, {{10, -4, 6}}), "y [31 0]\n");
    // Products of up to 2^63 and sums beyond 64 bits in the intermediate values.
    add_plain(cases, "Psi = 0, q = 2^31 - 1 and -2^31: the terms cancel to -65535",
              plain(2, 1, 0, {2147483647, -2147483648}, {0, 0}, {{65535, 65535}}), "y [-65535]\n");
    add_plain(cases, "Psi = 0, the same matrix with x = 65535, 0: 140735340806145",
              plain(2, 1, 0, {2147483647, -2147483648}, {0, 0}, {{65535, 0}}),
              "y [140735340806145]\n");
    add_plain(cases, "Psi = 31, q = 2^31 - 1 and -2^31, x = 2^31 - 1",
              plain(1, 1, 31, {2147483647}, {0}, {{2147483647}}), "y [2147483646]\n");
    add_plain(cases, "Psi = 31, q = -2^31, x = 2^31 - 1: -(2^31 - 1)",
              plain(1, 1, 31, {-2147483648LL}, {0}, {{2147483647}}), "y [-2147483647]\n");
    add_plain(cases, "the sum 13835058042397261827 does not fit int64_t: the case has no output",
              plain(2, 1, 0, {2147483647, 2147483647}, {2147483647, 0}, {{2147483647, 2147483647}}),
              "y does not fit\n");
    // A single output that depends on the offset of the second input only (the bound of G120.3
    // 5.2.4 uses the offset of the output index).
    add_plain(cases, "Q = (0, 1), V = (0, 1000), Psi = 0: y = x1 + 1000",
              plain(2, 1, 0, {0, 1}, {0, 1000}, {{0, 0}, {0, 1}}), "y [1000]\ny [1001]\n");
}

/// The derived mode: Q = [2^(D-U+Psi) Q'], V = [2^U V'], with Q' and V' over 2^8.
void add_derived(gen122x1::Cases &cases) {
    aat::Input in = plain(3, 1, 1, {128, 128, 128}, {0, 0, 0}, {{1, 1, 1}});
    in.derived = true;
    // q' = 128 / 256 = 1/2, D = U = 0, Psi = 1: q = [2 x 1/2] = 1. Each term [1/2] = 0, so y = 0
    // and the real value 3/2 is missed by 3/2, more than the figure 1.25 of G120.3 3.4.2.
    cases.add_worked("fuzz_aat", "derived",
                     "q' = 1/2 three times, Psi = 1: Q = (1, 1, 1), y = 0 for the real value 3/2",
                     aat::serialize(in), head(in) + "q [1 1 1]\nv [0 0 0]\ny [0]\ndown [0]\n");
    // U = 2, D = 1, Psi = 3: Q = [2^(1 - 2 + 3) x q'] = [4 q'], V = [4 v'].
    // q' = (3.5, -1.25) = (896, -320) / 256 -> Q = (14, -5); v' = (0.5, 2.125) = (128, 544) / 256
    // -> V = [2] = 2 and [8.5] = 8 (the half goes toward zero). x = (5, -2), upshifted (20, -8):
    // terms [14 x 22 / 8 = 38.5] = 38, [-5 x 0 / 8] = 0: y = 38, down = [38 / 2] = 19. Row 1: q' =
    // (0, 1) -> Q = (0, 4): [4 x 0 / 8] = 0: y1 = 0.
    aat::Input second = plain(2, 2, 3, {896, -320, 0, 256}, {128, 544}, {{5, -2}});
    second.derived = true;
    second.upshift = 2;
    second.downshift = 1;
    cases.add_worked(
        "fuzz_aat", "derived", "U = 2, D = 1, Psi = 3: the derivation of Q and V, a tie in V",
        aat::serialize(second), head(second) + "q [14 -5 0 4]\nv [2 8]\ny [38 0]\ndown [19 0]\n");
}

void add_generated(gen122x1::Cases &cases) {
    std::uint8_t state = 17;
    const auto stream = [&state](std::size_t bytes) {
        std::vector<std::uint8_t> out;
        for (std::size_t i = 0; i < bytes; ++i) {
            state = static_cast<std::uint8_t>((state * 73U) + 41U);
            out.push_back(state);
        }
        return out;
    };
    for (const std::uint8_t nz : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{3},
                                  std::uint8_t{7}, std::uint8_t{15}, std::uint8_t{31}}) {
        for (const std::uint8_t psi :
             {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{15}, std::uint8_t{31}}) {
            for (const std::uint8_t flags : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{3},
                                             std::uint8_t{5}, std::uint8_t{7}}) {
                std::vector<std::uint8_t> bytes{
                    static_cast<std::uint8_t>(flags % 2U == 0U ? 0U : 1U),
                    nz,
                    static_cast<std::uint8_t>(nz / 2U),
                    psi,
                    static_cast<std::uint8_t>(7U + nz),
                    flags,
                    3,
                    static_cast<std::uint8_t>(nz % 16U),
                    static_cast<std::uint8_t>(psi % 16U)};
                const std::vector<std::uint8_t> tail = stream(40 + (4U * nz * (1U + (nz / 4U))));
                bytes.insert(bytes.end(), tail.begin(), tail.end());
                cases.add("fuzz_aat", "generated",
                          "NZ = " + gen::num(nz + 1U) + ", Psi = " + gen::num(psi) +
                              ", flags = " + gen::num(flags),
                          bytes);
            }
        }
    }
}

} // namespace

int main(int argc, char **argv) {
    gen122x1::Cases cases;
    add_worked(cases);
    add_derived(cases);
    add_generated(cases);
    const gen122x1::Module module{.title = "Hand-made vectors of the affine operation",
                                  .program = "ccsds122x1b1_gen_aat_samples",
                                  .harnesses = {"fuzz_aat"}};
    return gen122x1::run_generator_with_expected(module, cases, argc, argv);
}
