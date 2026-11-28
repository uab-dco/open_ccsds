// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of fuzz_encoder_reference, the comparison of the compressor with the reference
// model.
//
// The expected output vectors of the streams H1 to H8 were worked out by hand from the
// standard, independently of the core. They are typed here
// with a blank where two fields meet. If a
// compressor disagrees with one of them, the difference is to be settled against the text.
//
// Usage: ccsds124x0b1_gen_reference_samples <sample dir> <inventory file>
// for the repository: ccsds124x0b1/sample ccsds124x0b1/doc/vectors-reference.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_encoder.hpp"
#include "../fuzz/format_vector.hpp"
#include "gen_expected.hpp"
#include "gen_streams.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace format = inputfmt::encoder;
using format::Builder;
using gen124::exclusive_or;
using gen124::fill;
using gen124::flips;
using gen124::lines;
using gen124::params;
using gen124::same;
using gen124::vec;

const std::string kHarness = "fuzz_encoder_reference";

/// @param[in] value 0 to 15.
/// @return BIT_4(value) as text.
std::string bit4(unsigned value) {
    std::string bits;
    for (unsigned i = 4; i != 0; --i) {
        bits += ((value >> (i - 1)) & 1U) != 0 ? '1' : '0';
    }
    return bits;
}

/// H1: F = 8, the four parameters changing, and three refused cycles that leave no trace.
void add_h1(gen124::Cases &cases) {
    cases.add_worked(
        kHarness, "model", "H1: F = 8, changing parameters and refused cycles", gen124::stream_h1(),
        lines({"10 0000 0  110  1 11000110 10110011", "1100000110 0001 0 1  1", "10 0000 1  1",
               "01100000010 0001 1 10 1 1  01", "01100000010 0010 1 10 1 0  10010  0 01", "refused",
               "refused", "refused", "10 0001 0  0  1 11000110 10110110"}));
}

/// H2 and H3: the same stream with p_0 = 1 and p_0 = 0.
void add_h2_h3(gen124::Cases &cases) {
    const auto build = [](unsigned p0) {
        Builder stream(4, vec("0001"));
        stream.cycle(params(1, p0, 1, 1), vec("0000"));
        stream.cycle(params(1, 1, 1, 1), vec("0000"));
        stream.cycle(params(1, 0, 0, 0), vec("0000"));
        return stream.bytes();
    };
    cases.add_worked(kHarness, "model", "H2: p_0 = 1 counts in c_t", build(1),
                     lines({"10 0001 0  10010  1 11000010 0000",
                            "010 0001 1 1 1 0  110  1 11000010 0000", "010 0010 1 1 1 1  0"}));
    cases.add_worked(kHarness, "model", "H3: H2 with p_0 = 0", build(0),
                     lines({"10 0001 0  10010  1 11000010 0000",
                            "010 0001 1 1 0 0  110  1 11000010 0000", "010 0010 1 1 0 1"}));
}

/// H4 and H5: F = 1, and V_t up to 15 with and without a mask change at t = 1.
void add_h4_h5(gen124::Cases &cases) {
    Builder one(1, vec("0"));
    one.cycle(params(0, 0, 1, 1), vec("1"));
    one.cycle(params(0, 0, 0, 0), vec("0"));
    cases.add_worked(kHarness, "model", "H4: F = 1", one.bytes(),
                     lines({"10 0000 0  110  1 0 1", "010 0001 0 1  0"}));

    std::string expected = lines({"1000000 110 1 11000000 00"});
    for (unsigned t = 1; t <= 17; ++t) {
        expected += lines({"10 " + bit4(t < 15 ? t : 15) + " 1"});
    }
    cases.add_worked(kHarness, "model", "H5 a: V = min(t, 15) up to t = 17", gen124::stream_h5a(),
                     expected);

    Builder late(2, vec("00"));
    late.cycle(params(0, 0, 1, 1), vec("00"));
    expected = lines({"1000000 110 1 11000000 00", "010 0001 0 1  1"});
    late.cycle(params(0, 0, 0, 0), vec("01"));
    for (unsigned t = 2; t <= 17; ++t) {
        late.cycle(params(0, 0, 0, 0), same());
        expected += lines({"10 " + bit4(t - 2 < 15 ? t - 2 : 15) + " 1  1"});
    }
    cases.add_worked(kHarness, "model", "H5 b: V = min(t - 2, 15) after one change at t = 1",
                     late.bytes(), expected);
}

/// H6 to H8: V_t = 0 with changes, a count above 33, and refused lengths.
void add_h6_to_h8(gen124::Cases &cases) {
    Builder three(3, vec("000"));
    three.cycle(params(0, 0, 1, 1), vec("000"));
    three.cycle(params(0, 0, 0, 0), vec("001"));
    three.cycle(params(0, 0, 0, 0), vec("011"));
    three.cycle(params(0, 0, 1, 0), vec("011"));
    cases.add_worked(kHarness, "model", "H6: V = 0 with changes, and the last case of u_t",
                     three.bytes(),
                     lines({"10 0000 0  110  1 11000001 000", "010 0001 0 1  1",
                            "1100000010 0000 1  11", "10 0000 0  1 01100000010  0 11"}));

    Builder forty(40, flips({39}));
    forty.cycle(params(0, 0, 1, 1), flips({}));
    cases.add_worked(kHarness, "model", "H7: F = 40, a count above 33", forty.bytes(),
                     lines({"1000000  1 111100110 10  1 111100110 " + std::string(40, '0')}));

    for (const std::uint32_t length : {0U, 65536U}) {
        cases.add_worked(kHarness, "model", "H8: F = " + gen::num(length) + " is refused",
                         Builder(length, flips({})).bytes(), "init refused\n");
    }
}

/// The compressor side of two cases of recovery after a loss. The output vectors were worked
/// out by hand from equations 6 to 22; those that the cases are about are the same in both
/// streams of a pair.
void add_recovery_pairs(gen124::Cases &cases) {
    // Case 1: o_1 is the same; M_0, and so M_1, is not.
    cases.add_worked(kHarness, "recovery_pairs", "mask of o_1 not in o_1: M0 = 0",
                     gen124::stream_unknown_mask(0),
                     lines({"10 0000 0  110  1 0 0", "10 0001 0  0  1 0 0"}));
    cases.add_worked(kHarness, "recovery_pairs", "mask of o_1 not in o_1: M0 = 1",
                     gen124::stream_unknown_mask(1),
                     lines({"10 0000 0  1 010  1 0 0", "10 0001 0  0  1 0 0"}));
    // Case 2: o_2 and o_3 are the same; I_2 is '01' in the first and '10' in the second.
    const std::string_view third = "0010 0000 1  0";
    const std::string_view fourth = "0010 0001 0 0  1 010  1 11000000 00";
    cases.add_worked(kHarness, "recovery_pairs", "I_2 not in o_2 and o_3: first stream",
                     gen124::stream_backwards(false),
                     lines({"10 0000 0  110  1 11000000 10", "010 0001 0 1  1", third, fourth}));
    cases.add_worked(
        kHarness, "recovery_pairs", "I_2 not in o_2 and o_3: second stream",
        gen124::stream_backwards(true),
        lines({"10 0000 0  110  1 11000000 01", "1100000010 0001 0 1  1", third, fourth}));
    // Case 2 with a synchronization before the losses: o_4 and o_5 are the same as o_2 and
    // o_3 above, o_0 is the same in both streams, and I_4 is not.
    const std::string_view start = "10 0000 0  110  1 11000000 00";
    cases.add_worked(kHarness, "recovery_pairs", "I_4 not in o_0, o_4 and o_5: first stream",
                     gen124::stream_backwards_after_sync(false),
                     lines({start, "1100000010 0001 0 1  1", "1100000010 0000 1", "010 0000 1  1",
                            third, fourth}));
    cases.add_worked(
        kHarness, "recovery_pairs", "I_4 not in o_0, o_4 and o_5: second stream",
        gen124::stream_backwards_after_sync(true),
        lines({start, "010 0001 0 1  1", "010 0000 1", "1100000010 0000 1  1", third, fourth}));
}

/// Streams compared only: rare changes, so that V_t grows large and the windows of c_t are long,
/// and the largest vector length.
void add_compared_streams(gen124::Cases &cases) {
    for (const std::uint32_t length : {1U, 3U, 5U, 8U, 16U, 40U, 96U, 257U}) {
        for (const std::uint32_t seed : {1U, 2U, 3U}) {
            cases.add(kHarness, "sparse",
                      "F = " + gen::num(length) + ", 200 cycles with rare changes, seed " +
                          gen::num(seed),
                      gen124::sparse_stream(length, 200, seed * 977 + length));
        }
    }
    for (const std::uint32_t word : {0x00000000U, 0x33333333U}) {
        Builder stream(65535, fill(word));
        stream.cycle(params(0, 0, 1, 1), fill(0));
        stream.cycle(params(0, 0, 0, 0), exclusive_or(0xFFFFFFFFU)); // every position changes
        stream.cycle(params(7, 1, 1, 1), flips({0, 65534}));
        stream.cycle(params(0, 1, 1, 0), exclusive_or(0x55555555U));
        stream.cycle(params(0, 1, 0, 0), same());
        stream.cycle(params(0, 0, 0, 1), same());
        cases.add(kHarness, "extremes",
                  "F = 65535, mask from " + std::string(word == 0 ? "zeros" : "pairs of ones"),
                  stream.bytes());
    }
}

} // namespace

int main(int argc, char **argv) {
    gen124::Cases cases;
    add_h1(cases);
    add_h2_h3(cases);
    add_h4_h5(cases);
    add_h6_to_h8(cases);
    add_recovery_pairs(cases);
    add_compared_streams(cases);
    const gen124::Module module{.title = "Vectors of the comparison with the reference model",
                                .program = "ccsds124x0b1_gen_reference_samples",
                                .harnesses = {kHarness}};
    return gen124::run_generator_with_expected(module, cases, argc, argv);
}
