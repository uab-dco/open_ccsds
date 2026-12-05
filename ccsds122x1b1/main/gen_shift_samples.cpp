// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the shift stages: the hand-made cases of fuzz_shift, built with its input
// format (fuzz/format_shift.hpp). Every expected output is written out here as text, derived by
// hand from equations 11 and 13 and the definition of [x] (equation 7); none of it is computed
// by the code under test. The worked values are explained next to each case.
//
// Usage: ccsds122x1b1_gen_shift_samples <sample dir> <inventory file>
// for the repository: ccsds122x1b1/sample ccsds122x1b1/doc/vectors-shift.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_shift.hpp"
#include "../fuzz/test_support.hpp"
#include "gen_expected.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

namespace shift = inputfmt::shift;

struct Pair {
    std::int64_t input;
    std::int64_t transformed;
    std::int64_t up;   ///< 2^U times the input, by hand
    std::int64_t down; ///< [2^-D times the transformed sample], by hand
};

/// @param[in] input I.
/// @param[in] transformed T.
/// @param[in] up 2^U I, by hand.
/// @param[in] down [2^-D T], by hand.
/// @return the four numbers of one line.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the four numbers of a line
Pair pair(std::int64_t input, std::int64_t transformed, std::int64_t up, std::int64_t down) {
    return Pair{.input = input, .transformed = transformed, .up = up, .down = down};
}

/// @param[in] pairs the samples with their results.
/// @return the output text: "i=.. up=.. t=.. down=..", one line per sample.
std::string lines(const std::vector<Pair> &pairs) {
    std::string out;
    for (const Pair &p : pairs) {
        out += "i=" + std::to_string(p.input) + " up=" + std::to_string(p.up) +
               " t=" + std::to_string(p.transformed) + " down=" + std::to_string(p.down) + "\n";
    }
    return out;
}

// NOLINTBEGIN(bugprone-easily-swappable-parameters): U and D, then n, as the standard names them
void add_shift_case(gen122x1::Cases &cases, const std::string &description, unsigned upshift,
                    unsigned downshift, unsigned depth, bool is_signed,
                    const std::vector<Pair> &pairs) {
    shift::Input in;
    in.upshift = upshift;
    in.downshift = downshift;
    in.depth = depth;
    in.is_signed = is_signed;
    for (const Pair &p : pairs) {
        in.samples.push_back(shift::Sample{.input = p.input, .transformed = p.transformed});
    }
    const bool valid = upshift <= downshift + 5;
    const std::string header = "shifts " + gen::num(upshift) + " " + gen::num(downshift) + " " +
                               (valid ? "1" : "0") + "\n";
    cases.add_worked("fuzz_shift", "worked", description, shift::serialize(in),
                     header + lines(pairs));
}
// NOLINTEND(bugprone-easily-swappable-parameters)

void add_shift_worked(gen122x1::Cases &cases) {
    // D = 1: x / 2 for odd x is an exact half, and [x] sends it toward zero (equation 7).
    add_shift_case(cases, "D = 1: halves 1/2, 3/2, 5/2 and their negatives go toward zero", 0, 1, 8,
                   false,
                   {pair(0, 1, 0, 0), pair(1, -1, 1, 0), pair(2, 3, 2, 1), pair(3, -3, 3, -1),
                    pair(4, 5, 4, 2), pair(5, -5, 5, -2), pair(6, 0, 6, 0), pair(7, 2, 7, 1),
                    pair(8, -2, 8, -1)});
    // D = 2: 1/4 and 3/4 round to the nearest (0 and 1); 2/4 = 1/2 and 6/4 = 3/2, 10/4 = 5/2 are
    // the halves (0, 1, 2); 5/4 -> 1, 7/4 -> 2.
    add_shift_case(cases, "D = 2: quarters and halves, both signs", 0, 2, 8, false,
                   {pair(0, 1, 0, 0), pair(1, 2, 1, 0), pair(2, 3, 2, 1), pair(3, 5, 3, 1),
                    pair(4, 6, 4, 1), pair(5, 7, 5, 2), pair(6, 10, 6, 2), pair(7, -2, 7, 0),
                    pair(8, -6, 8, -1), pair(9, -10, 9, -2), pair(10, -3, 10, -1),
                    pair(11, -5, 11, -1)});
    // D = 3: 3/8 -> 0, 4/8 half -> 0, 5/8 -> 1, 12/8 half -> 1, 20/8 half -> 2, 28/8 half -> 3.
    add_shift_case(cases, "D = 3: eighths", 0, 3, 8, false,
                   {pair(0, 3, 0, 0), pair(1, 4, 1, 0), pair(2, 5, 2, 1), pair(3, 12, 3, 1),
                    pair(4, 20, 4, 2), pair(5, 28, 5, 3), pair(6, -4, 6, 0), pair(7, -12, 7, -1),
                    pair(8, -20, 8, -2)});
    // D = 15: 2^15 = 32768, a half is 16384. The largest value that the format allows for D = 15
    // is 2^44 - 1, which is 2^29 - 2^-15 divided: it rounds to 2^29.
    add_shift_case(
        cases, "D = 15, U = 10: the largest and smallest transformed samples", 10, 15, 16, true,
        {pair(32767, 17592186044415, 33553408, 536870912),
         pair(-32768, -17592186044416, -33554432, -536870912), pair(1, 16384, 1024, 0),
         pair(-1, 16385, -1024, 1), pair(0, -16384, 0, 0), pair(100, -16385, 102400, -1)});
    // U = 15, D = 10, the largest shifts that go together: 65535 x 2^15 = 2147450880 (n = 16,
    // unsigned), 32768 x 2^15 = 2^30.
    add_shift_case(cases, "U = 15 on 16-bit unsigned samples", 15, 10, 16, false,
                   {pair(0, 0, 0, 0), pair(1, 0, 32768, 0), pair(65535, 1023, 2147450880, 1),
                    pair(32768, 1024, 1073741824, 1)});
    // -32768 x 2^15 = -2^30, 32767 x 2^15 = 2^30 - 2^15 = 1073709056.
    add_shift_case(
        cases, "U = 15 on 16-bit signed samples", 15, 10, 16, true,
        {pair(-32768, -1, -1073741824, 0), pair(32767, 1, 1073709056, 0), pair(-1, 0, -32768, 0)});
    add_shift_case(
        cases, "U = 0, D = 0: both stages are the identity", 0, 0, 12, true,
        {pair(-2048, -2048, -2048, -2048), pair(2047, 2047, 2047, 2047), pair(0, 5, 0, 5)});
    add_shift_case(cases, "U = 15, D = 9 is not allowed (U - D = 6); the stages still compute", 15,
                   9, 1, false, {pair(1, 512, 32768, 1)});
    // Every pair: row D has a one for each U up to D + 5, 6 to 16 ones, 201 in all.
    std::string grid = "pairs\n";
    for (unsigned d = 0; d < 16; ++d) {
        const unsigned ones = std::min(16U, d + 6U);
        grid += "D=" + std::string(d < 10 ? "0" : "") + gen::num(d) + " " + std::string(ones, '1') +
                std::string(16 - ones, '0') + "\n";
    }
    shift::Input pairs;
    pairs.every_pair = true;
    cases.add_worked("fuzz_shift", "pairs", "the 256 pairs of Table A-2: 201 are allowed",
                     shift::serialize(pairs), grid + "valid 201\n");
}

void add_shift_generated(gen122x1::Cases &cases) {
    // Samples at the extremes of every depth, for both signs.
    for (const unsigned depth : {1U, 2U, 8U, 12U, 16U}) {
        for (const bool is_signed : {false, true}) {
            shift::Input in;
            in.upshift = 15;
            in.downshift = 10;
            in.depth = depth;
            in.is_signed = is_signed;
            const std::int64_t smallest = is_signed ? -testing122x1::pow2_i64((depth - 1)) : 0;
            const std::int64_t largest = is_signed ? testing122x1::pow2_i64((depth - 1)) - 1
                                                   : testing122x1::pow2_i64(depth) - 1;
            for (const std::int64_t value : {smallest, largest, std::int64_t{0}}) {
                in.samples.push_back(shift::Sample{.input = value, .transformed = value * 997});
            }
            cases.add("fuzz_shift", "extremes",
                      "extremes of n = " + gen::num(depth) +
                          (is_signed ? ", signed" : ", unsigned"),
                      shift::serialize(in));
        }
    }
    // Every downshift, around the halves.
    for (unsigned d = 0; d < 16; ++d) {
        shift::Input in;
        in.downshift = d;
        in.depth = 8;
        const std::int64_t half = d == 0 ? 0 : testing122x1::pow2_i64((d - 1));
        for (const std::int64_t base :
             {std::int64_t{0}, testing122x1::pow2_i64(d), -testing122x1::pow2_i64(d)}) {
            for (const std::int64_t offset : {-1, 0, 1}) {
                in.samples.push_back(
                    shift::Sample{.input = 0, .transformed = base + half + offset});
            }
        }
        cases.add("fuzz_shift", "halves", "around the halves for D = " + gen::num(d),
                  shift::serialize(in));
    }
}

} // namespace

int main(int argc, char **argv) {
    gen122x1::Cases cases;
    add_shift_worked(cases);
    add_shift_generated(cases);
    const gen122x1::Module module{.title = "Hand-made vectors of the shift stages",
                                  .program = "ccsds122x1b1_gen_shift_samples",
                                  .harnesses = {"fuzz_shift"}};
    return gen122x1::run_generator_with_expected(module, cases, argc, argv);
}
