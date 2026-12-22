// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the 1-D integer DWT: the hand-made cases of fuzz_dwt_int, built with its input
// format. Every expected output is worked out by hand here from equations 5, 6, 10 and 11 (the
// worked line of each case is in the comment above it); none of it is computed by the code under
// test.
//
// Usage: ccsds122x0b2_gen_dwt_int_samples <sample dir> <inventory file>
// for the repository: ccsds122x0b2/sample ccsds122x0b2/doc/vectors-dwt-int.md
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_dwt_int.hpp"
#include "gen_expected.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace {

namespace dwt = inputfmt::dwt_int;
using Values = std::vector<std::int32_t>;

const std::string kHarness = "fuzz_dwt_int";

std::vector<std::uint8_t> input(bool inverse, unsigned shift, const Values &values) {
    dwt::Input in;
    in.inverse = inverse;
    in.n = static_cast<unsigned>(values.size() / 2);
    in.shift = shift;
    in.values = values;
    return dwt::serialize(in);
}

std::string text(const char *label, const Values &values) {
    std::string out = label;
    for (const std::int32_t value : values) {
        out += " " + std::to_string(value);
    }
    return out;
}

void add_forward(gen122::Cases &cases, const std::string &folder, const std::string &what,
                 const Values &x, const Values &low, const Values &high, unsigned shift = 0) {
    cases.add_worked(kHarness, folder, "forward, N = " + gen::num(x.size() / 2) + ": " + what,
                     input(false, shift, x), text("C:", low) + "\n" + text("D:", high) + "\n");
}

// NOLINTBEGIN(bugprone-easily-swappable-parameters): C, D and x in the order of the case
void add_inverse(gen122::Cases &cases, const std::string &folder, const std::string &what,
                 const Values &low, const Values &high, const Values &x, unsigned shift = 0) {
    Values all = low;
    all.insert(all.end(), high.begin(), high.end());
    cases.add_worked(kHarness, folder, "inverse, N = " + gen::num(low.size()) + ": " + what,
                     input(true, shift, all), text("x:", x) + "\n");
}
// NOLINTEND(bugprone-easily-swappable-parameters)

} // namespace

// NOLINTNEXTLINE(readability-function-size): a list of hand-made cases
int main(int argc, char **argv) {
    gen122::Cases cases;
    // A constant c: D_j = c - floor(9/16 2c - 1/16 2c + 1/2) = c - floor(c + 1/2) = 0 and
    // C_j = c - floor(0 + 1/2) = c, also for negative c.
    add_forward(cases, "worked", "constant 7", {7, 7, 7, 7, 7, 7}, {7, 7, 7}, {0, 0, 0});
    add_forward(cases, "worked", "constant -3, floor of negative numbers", {-3, -3, -3, -3, -3, -3},
                {-3, -3, -3}, {0, 0, 0});
    // x0 = 16, the others 0. D0 = 0 - floor(9/16 16 + 1/2) = -9; D1 = 0 - floor(-1/16 16 + 1/2) =
    // -floor(-1/2) = 1; D2 = 0 - floor(1/2) = 0. C0 = 16 - floor(9/2 + 1/2) = 11;
    // C1 = 0 - floor(8/4 + 1/2) = -2; C2 = 0 - floor(-1/4 + 1/2) = 0.
    add_forward(cases, "worked", "impulse 16 on the first sample", {16, 0, 0, 0, 0, 0}, {11, -2, 0},
                {-9, 1, 0});
    // x1 = 16. D0 = 16 - floor(1/2) = 16; D1 = D2 = 0. C0 = 0 - floor(-8 + 1/2) = 8;
    // C1 = 0 - floor(-16/4 + 1/2) = 4; C2 = 0 - floor(1/2) = 0.
    add_forward(cases, "worked", "impulse 16 on the second sample", {0, 16, 0, 0, 0, 0}, {8, 4, 0},
                {16, 0, 0});
    // x = 0 1 2 3 4 5. D0 = 1 - floor(18/16 - 6/16 + 1/2) = 1 - floor(1.25) = 0;
    // D1 = 3 - floor(54/16 - 4/16 + 1/2) = 3 - floor(3.625) = 0;
    // D2 = 5 - floor(9/8 4 - 1/8 2 + 1/2) = 5 - floor(4.75) = 1.
    // C0 = 0 - floor(1/2) = 0; C1 = 2 - floor(1/2) = 2; C2 = 4 - floor(-1/4 + 1/2) = 4.
    add_forward(cases, "worked", "ramp up", {0, 1, 2, 3, 4, 5}, {0, 2, 4}, {0, 0, 1});
    // x = 0 -1 -2 -3 -4 -5. D0 = -1 - floor(-18/16 + 6/16 + 1/2) = -1 - floor(-0.25) = 0;
    // D1 = -3 - floor(-54/16 + 4/16 + 1/2) = -3 - floor(-2.625) = 0;
    // D2 = -5 - floor(-4.5 + 0.25 + 0.5) = -5 - floor(-3.75) = -1.
    // C0 = 0, C1 = -2, C2 = -4 - floor(1/4 + 1/2) = -4.
    add_forward(cases, "worked", "ramp down", {0, -1, -2, -3, -4, -5}, {0, -2, -4}, {0, 0, -1});
    // N = 4, x4 = 32. D0 = 0 - floor(-32/16 + 1/2) = 2; D1 = 0 - floor(9/16 32 + 1/2) = -18;
    // D2 = -floor(18 + 1/2) = -18 (the form for j = N - 2); D3 = -floor(0 - 32/8 + 1/2) = 4.
    // C0 = 0 - floor(-2/2 + 1/2) = 1; C1 = -floor(16/4 + 1/2) = -4; C2 = 32 - floor(36/4 + 1/2) =
    // 23; C3 = -floor(14/4 + 1/2) = -4.
    add_forward(cases, "worked", "impulse 32 inside a signal of 8 samples",
                {0, 0, 0, 0, 32, 0, 0, 0}, {1, -4, 23, -4}, {2, -18, -18, 4});
    // The same values scaled by 2^2 in the file (the file holds 8, as a 16-bit number).
    add_forward(cases, "worked", "shifted impulse: the signal of the previous case, file values 8",
                {0, 0, 0, 0, 32, 0, 0, 0}, {1, -4, 23, -4}, {2, -18, -18, 4}, 2);

    add_inverse(cases, "worked", "undoes the impulse 16 on the first sample", {11, -2, 0},
                {-9, 1, 0}, {16, 0, 0, 0, 0, 0});
    add_inverse(cases, "worked", "undoes the impulse 16 on the second sample", {8, 4, 0},
                {16, 0, 0}, {0, 16, 0, 0, 0, 0});
    add_inverse(cases, "worked", "undoes the ramp up", {0, 2, 4}, {0, 0, 1}, {0, 1, 2, 3, 4, 5});
    add_inverse(cases, "worked", "undoes the ramp down", {0, -2, -4}, {0, 0, -1},
                {0, -1, -2, -3, -4, -5});
    add_inverse(cases, "worked", "undoes the impulse 32", {1, -4, 23, -4}, {2, -18, -18, 4},
                {0, 0, 0, 0, 32, 0, 0, 0});
    // C = 0 and D = (1, 0, 0): x0 = 0 + floor(-1/2 + 1/2) = 0; x2 = 0 + floor(-1/4 + 1/2) = 0;
    // x4 = 0 + floor(0 + 1/2) = 0; x1 = 1 + floor(1/2) = 1; x3 = 0 + floor(1/2) = 0; x5 = 0.
    add_inverse(cases, "worked", "a single high-pass coefficient", {0, 0, 0}, {1, 0, 0},
                {0, 1, 0, 0, 0, 0});
    // C = 5 5 5, D = 0: even samples 5 + floor(1/2) = 5; odd ones 0 + floor(9/16 10 - 1/16 10 +
    // 1/2) = floor(5.5) = 5.
    add_inverse(cases, "worked", "a constant", {5, 5, 5}, {0, 0, 0}, {5, 5, 5, 5, 5, 5});

    // Cases that only have to satisfy the properties: the largest values of the format (the
    // 16-bit numbers 32767 and -32768 shifted by 12), the shortest and the longest signal.
    const std::int32_t high = 32767 * 4096;
    const std::int32_t low = -32768 * 4096;
    cases.add(kHarness, "boundary", "forward, N = 3, alternating extremes",
              input(false, 12, {high, low, high, low, high, low}));
    cases.add(kHarness, "boundary", "forward, N = 3, constant extreme",
              input(false, 12, {high, high, high, high, high, high}));
    cases.add(kHarness, "boundary", "forward, N = 3, constant negative extreme",
              input(false, 12, {low, low, low, low, low, low}));
    Values long_signal;
    for (int i = 0; i < 80; ++i) {
        long_signal.push_back((i * 37 % 101 - 50) * 100);
    }
    cases.add(kHarness, "boundary", "forward, N = 40, a signal of 80 samples",
              input(false, 0, long_signal));
    cases.add(kHarness, "boundary", "inverse, N = 40, the same 80 values as coefficients",
              input(true, 0, long_signal));
    cases.add(kHarness, "boundary", "inverse, N = 3, extreme coefficients",
              input(true, 12, {high, low, high, low, high, low}));
    dwt::Input every;
    every.every = true;
    cases.add_worked(kHarness, "exhaustive", "all small signals reconstruct", dwt::serialize(every),
                     "all small signals reconstruct\n");
    const gen122::Module module{.title = "Hand-made vectors of the 1-D integer DWT",
                                .program = "ccsds122x0b2_gen_dwt_int_samples",
                                .harnesses = {kHarness}};
    return gen122::run_generator_with_expected(module, cases, argc, argv);
}
