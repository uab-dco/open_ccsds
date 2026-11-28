// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the extreme sizes: the cases of fuzz_extreme, built with its input format.
//
// The expected output of the first case is the number of bits of each output vector, worked out
// by hand from equations 6 to 22. Its second output vector is as long as
// max_packet_bits(65535), the bound
// of core/encoder.hpp.
//
// Usage: ccsds124x0b1_gen_extreme_samples <sample dir> <inventory file>
// for the repository: ccsds124x0b1/sample ccsds124x0b1/doc/vectors-extreme.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_extreme.hpp"
#include "gen_expected.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

namespace format = inputfmt::extreme;
using format::Cycle;

const std::string kExtreme = "fuzz_extreme";

/// How I_t comes from I_(t-1), see format_extreme.hpp.
constexpr std::uint8_t kSame = 0;
constexpr std::uint8_t kInvert = 1;
constexpr std::uint8_t kEverySecond = 2;
constexpr std::uint8_t kPairs = 3;
constexpr std::uint8_t kRepeated = 5;
constexpr std::uint8_t kDense = 6;
constexpr std::uint8_t kEnds = 7;

/// The longest output vector that the standard allows for F = 65535.
void add_longest(gen124::Cases &cases) {
    cases.add_worked(
        kExtreme, "worked", "F = 65535: an output vector of 622619 bits",
        format::build(65535, 0x66666666U, 0,
                      {Cycle{.control = format::control(1, 0, 1, 1), .change = kSame},
                       Cycle{.control = format::control(1, 1, 1, 1), .change = kPairs},
                       Cycle{.control = format::control(1, 1, 1, 1), .change = kSame}}),
        "327711\n622619\n278562\n");
}

/// @return cycles with every R_t and (p_t, f_t, r_t) in turn and the changes in turn.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): how many, then where the turns start
std::vector<Cycle> turns(unsigned count, unsigned start) {
    std::vector<Cycle> cycles;
    for (unsigned t = 0; t < count; ++t) {
        const unsigned k = t + start;
        cycles.push_back(
            Cycle{.control = format::control(k % 8U, (k / 3U) % 2U, (k / 2U) % 2U, (k / 5U) % 2U),
                  .change = static_cast<std::uint8_t>(k % 8U)});
    }
    return cycles;
}

void add_others(gen124::Cases &cases) {
    for (const std::uint32_t length : {65535U, 65534U, 65505U, 65504U, 65473U, 65280U}) {
        cases.add(kExtreme, "turns", "F = " + gen::num(length) + ", every change in turn",
                  format::build(length, 0x55555555U, length, turns(10, length % 8U)));
    }
    // R = 7 and a dense change in every cycle, then silence: V grows to 15.
    std::vector<Cycle> dense;
    dense.reserve(format::kMaxCycles);
    for (unsigned t = 0; t < 9; ++t) {
        dense.push_back(Cycle{.control = format::control(7, 0, 0, 0), .change = kDense});
    }
    for (unsigned t = 0; t < 15; ++t) {
        dense.push_back(
            Cycle{.control = format::control(t % 8U, t == 7 ? 1U : 0U, 0, 0), .change = kSame});
    }
    cases.add(kExtreme, "long", "F = 65535, dense changes and then none, 24 cycles",
              format::build(65535, 0, 1, dense));
    cases.add(kExtreme, "long", "F = 65535, mask of all ones, ends and everything inverted",
              format::build(65535, 0xFFFFFFFFU, 7,
                            {Cycle{.control = format::control(0, 0, 1, 1), .change = kInvert},
                             Cycle{.control = format::control(0, 1, 1, 0), .change = kEnds},
                             Cycle{.control = format::control(0, 1, 0, 0), .change = kEverySecond},
                             Cycle{.control = format::control(2, 0, 0, 0), .change = kRepeated},
                             Cycle{.control = format::control(2, 1, 0, 1), .change = kInvert},
                             Cycle{.control = format::control(0, 0, 0, 0), .change = kSame}}));
}

} // namespace

int main(int argc, char **argv) {
    gen124::Cases cases;
    add_longest(cases);
    add_others(cases);
    const gen124::Module module{.title = "Hand-made vectors of the extreme sizes",
                                .program = "ccsds124x0b1_gen_extreme_samples",
                                .harnesses = {kExtreme}};
    return gen124::run_generator_with_expected(module, cases, argc, argv);
}
