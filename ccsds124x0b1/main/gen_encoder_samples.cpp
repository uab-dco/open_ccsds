// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the compressor: the hand-made cases of fuzz_encoder, built with its input
// format.
//
// The expected output vectors of the worked streams were derived by hand from equations 6 to 22
// before the compressor was first run, and are written below as text, one string per output
// vector, with a blank between fields: RLE(X_t), BIT_4(V_t), e_t, k_t, c_t, d_t, then the fields
// of q_t and of u_t. The vectors in the comments are written as the standard writes them, bit F-1
// first. If the compressor disagrees with one of them, the difference is to be settled against
// the text; the string is never to be replaced by what the compressor gives.
//
// Usage: ccsds124x0b1_gen_encoder_samples <sample dir> <inventory file>
// for the repository: ccsds124x0b1/sample ccsds124x0b1/doc/vectors-encoder.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_encoder.hpp"
#include "../fuzz/format_vector.hpp"
#include "gen_expected.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace format = inputfmt::encoder;
namespace spec = inputfmt::vector_spec;
using Bytes = std::vector<std::uint8_t>;
using format::Builder;
using format::Params;

const std::string kHarness = "fuzz_encoder";

/// @param[in] outputs one output vector (or "refused") per entry, blanks between fields.
/// @return the expected output of the harness: the blanks removed, one line per entry.
std::string lines(std::initializer_list<std::string_view> outputs) {
    std::string out;
    for (const std::string_view output : outputs) {
        std::ranges::copy_if(output, std::back_inserter(out), [](char c) { return c != ' '; });
        out += "\n";
    }
    return out;
}

/// @param[in] bits a vector as the standard writes it, bit F-1 first.
/// @return the record that gives it.
Bytes vec(std::string_view bits) {
    Bytes record;
    spec::append_raw(record, spec::from_text(bits));
    return record;
}

Bytes fill(std::uint32_t word) {
    Bytes record;
    spec::append_fill(record, word);
    return record;
}

Bytes exclusive_or(std::uint32_t word) {
    Bytes record;
    spec::append_xor(record, word);
    return record;
}

Bytes flips(const std::vector<std::uint16_t> &positions) {
    Bytes record;
    spec::append_flips(record, positions);
    return record;
}

/// The input as it was.
Bytes same() { return flips({}); }

/// @return R_t, p_t, f_t, r_t.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of 3.3.2
Params params(unsigned robustness, unsigned p, unsigned f, unsigned r) {
    return Params{
        .robustness = robustness, .new_mask = p != 0, .send_mask = f != 0, .uncompressed = r != 0};
}

/// A stream of 5-bit vectors through most branches of equations 14 and 18 to 22.
void add_stream_of_five(gen124::Cases &cases) {
    Builder stream(5, vec("00000"));
    // t = 0: V = R = 1 although V > t. X = 0, so e, k, c are empty. Mask and vector are sent.
    stream.cycle(params(1, 0, 1, 1), vec("10110"));
    // t = 1: M = 00101, D = 00101, X = <D1> = 10100, y = 00, so e = '0'.
    stream.cycle(params(1, 0, 1, 1), vec("10011"));
    // t = 2: M = 10101, D = 10000. D0 is zero, so C = 1 and V = 2. X = <D1 OR D2> = 10101.
    stream.cycle(params(1, 0, 0, 0), vec("00010"));
    // t = 3, p = 1: M = B2 = 10101, D = 0. D1 is not zero, so V = 1. X = <D2 OR D3> = 00001.
    stream.cycle(params(1, 1, 0, 0), vec("00010"));
    // t = 4, p = 1: M = 01000, D = 11101, V = 1, X = 10111, y = 1011 (not a palindrome), p3 and
    // p4 make c = '1', and u takes I at <X> OR M = 11101.
    stream.cycle(params(1, 1, 0, 0), vec("01010"));
    // t = 5: no change. D3 is zero and D2 is not, so V = 2. X is still 10111. f = 1, r = 0.
    stream.cycle(params(1, 0, 1, 0), vec("01010"));
    // t = 6, R = 0: M = 01001, D = 00001, V = 1, X = <D6> = 10000, e = '0'. f = 0, r = 1.
    stream.cycle(params(0, 0, 0, 1), vec("01011"));
    // t = 7: no change, D6 is not zero, so V = 0 and X = 0. d = 1, u = BE(I, 01001).
    stream.cycle(params(0, 0, 0, 0), vec("01011"));
    cases.add_worked(kHarness, "worked", "F = 5, eight cycles: V, e, k, c = '1', q and u variants",
                     stream.bytes(),
                     lines({"10 0001 0  1 10  1 11000011 10110",
                            "0 11000000 10 0001 0 0  1 0000 10  1 11000011 10011",
                            "0 11000000 11000000 10 0010 0 1  000", "11000011 10 0001 0 1  000",
                            "0 11000000 0 0 10 0001 1 1011 1 1  0010",
                            "0 11000000 0 0 10 0010 1 1011 1 0  1 11000010 0 10  0 0010",
                            "0 10 0001 0 0  0  1 11000011 01011", "10 0000 1  11"}));
}

/// c_t = '0', R_t that grows after the start, and p_0.
void add_streams_of_three(gen124::Cases &cases) {
    Builder stream(3, vec("111"));
    stream.cycle(params(0, 0, 1, 1), vec("101"));
    // t = 1, p = 1 with B0 = 0: M = 000, D = 111, V = 1, k = 111, only p1 in the window, so
    // c = '0'. d = 1 and the mask is empty: u is empty.
    stream.cycle(params(0, 1, 0, 0), vec("101"));
    // t = 2, R = 2: t <= R again, so f = r = 1 and V = R = 2. M = 001, X = <D1 OR D2> = 111,
    // y = 110 from the highest position down.
    stream.cycle(params(2, 0, 1, 1), vec("100"));
    // t = 3, p = 1: M = B2 = 001, D = 0, V = 1, X = <D2 OR D3> = 100, y = 0.
    stream.cycle(params(1, 1, 0, 0), vec("100"));
    // t = 4, R = 3: D0 is zero, so C = 1 and V = 4. X = <D1..D4> = 111, y = 110, p1 and p3 make
    // c = '1'. u = BE(100, 111) = 001: from the lowest position up.
    stream.cycle(params(3, 0, 0, 0), vec("100"));
    cases.add_worked(kHarness, "worked", "F = 3: c = '0', R growing again, V up to t",
                     stream.bytes(),
                     lines({"10 0000 0  1 0 10  1 11000001 101", "0 0 0 10 0001 1 111 0 1",
                            "0 0 0 10 0010 1 110 0 0  1 0 0 10  1 11000001 100", "0 10 0001 0 1  0",
                            "0 0 0 10 0100 1 110 1 1  001"}));

    // The same two first cycles with p_0 = 1: it changes nothing in M0 and B0, and it counts in
    // c_1 (equation 20).
    Builder with_p0(3, vec("111"));
    with_p0.cycle(params(0, 1, 1, 1), vec("100"));
    with_p0.cycle(params(0, 1, 0, 0), vec("100"));
    cases.add_worked(kHarness, "worked", "F = 3: p_0 counts in c_1", with_p0.bytes(),
                     lines({"10 0000 0  1 0 10  1 11000001 100", "0 0 0 10 0001 1 111 1 1  001"}));
}

/// The two ends of the window of c_t, and one p just outside it.
void add_window_streams(gen124::Cases &cases) {
    // Common: t = 0 with M0 = 00; t = 1 bit 0 changes (M = B = 01, e = '0'); t = 2, p = 1:
    // M = B1 = 01, no change, and D1 is not zero, so V = 0.
    const auto start = [] {
        Builder stream(2, vec("00"));
        stream.cycle(params(0, 0, 1, 1), vec("00"));
        stream.cycle(params(0, 0, 0, 0), vec("01"));
        stream.cycle(params(0, 1, 0, 0), vec("01"));
        return stream;
    };
    const std::string_view first = "10 0000 0  1 10  1 11000000 00";
    const std::string_view second = "0 10 0001 0 1  1";
    const std::string_view third = "10 0000 1  1";

    Builder inside = start();
    inside.cycle(params(0, 0, 0, 0), vec("01")); // V = 1, X = 0
    // t = 4, p = 1: M = B3 = 00, D = 01, V = 2: the window 2 to 4 holds p2 and p4, one at each
    // end, so c = '1'.
    inside.cycle(params(0, 1, 0, 0), vec("01"));
    cases.add_worked(kHarness, "worked", "F = 2: two p at the two ends of the window of c",
                     inside.bytes(),
                     lines({first, second, third, "10 0001 1  1", "0 10 0010 1 1 1 1  1"}));

    Builder outside = start();
    // t = 3: bit 1 changes: M = 11, B = 10, D = 10, V = 1, X = <D3> = 01, y = 0.
    outside.cycle(params(0, 0, 0, 0), vec("11"));
    outside.cycle(params(0, 0, 0, 0), vec("11")); // V = 0
    // t = 5, p = 1: M = B4 = 10, D = 01, V = 1: the window 4 to 5 leaves p2 out, so c = '0'.
    outside.cycle(params(0, 1, 0, 0), vec("11"));
    cases.add_worked(kHarness, "worked", "F = 2: a p just outside the window of c", outside.bytes(),
                     lines({first, second, third, "11000000 10 0001 0 1  11", "10 0000 1  11",
                            "0 10 0001 1 1 0 1  1"}));
}

/// V_t grows to 15 and stays; the smallest F; a code that crosses a word.
void add_other_worked_streams(gen124::Cases &cases) {
    // Nothing ever changes: V = min(t, 15), D0 included, and X = 0.
    Builder still(2, vec("00"));
    still.cycle(params(0, 0, 1, 1), vec("00"));
    std::string expected = lines({"10 0000 0  1 10  1 11000000 00"});
    const char *const level[] = {"0001", "0010", "0011", "0100", "0101", "0110",
                                 "0111", "1000", "1001", "1010", "1011", "1100",
                                 "1101", "1110", "1111", "1111", "1111"};
    for (const char *const bits : level) {
        still.cycle(params(0, 0, 0, 0), same());
        expected += lines({"10 " + std::string(bits) + " 1"});
    }
    cases.add_worked(kHarness, "worked", "F = 2, no change: V = min(t, 15) for t up to 17",
                     still.bytes(), expected);

    Builder one(1, vec("0"));
    one.cycle(params(0, 0, 1, 1), vec("1"));
    one.cycle(params(0, 0, 0, 0), vec("0")); // M = 1, D = 1, V = 1, X = 1, y = 0
    cases.add_worked(kHarness, "worked", "F = 1", one.bytes(),
                     lines({"10 0000 0  1 10  1 0 1", "0 10 0001 0 1  0"}));

    // F = 34. I0 has ones at 33 and 0; at t = 1 bits 32 and 31 become 1, on the two sides of a
    // word boundary. COUNT(34) is the first long codeword.
    Builder wide(34, flips({}));
    wide.cycle(params(0, 0, 1, 1), flips({33, 0}));
    wide.cycle(params(0, 0, 1, 0), flips({32, 31}));
    cases.add_worked(kHarness, "worked", "F = 34: RLE, q and u across a word boundary",
                     wide.bytes(),
                     lines({"10 0000 0  1 10  1 111100000 1" + std::string(32, '0') + "1",
                            "11011110 0 10 0001 0 0  1 11011110 11000000 10  0 11"}));
}

/// Refused lengths and refused cycles.
void add_refusals(gen124::Cases &cases) {
    for (const std::uint32_t length : {0U, 65536U}) {
        cases.add_worked(kHarness, "refusals", "F = " + gen::num(length),
                         Builder(length, flips({})).bytes(), "init refused\n");
    }
    cases.add(kHarness, "refusals", "F = 131071", Builder(131071, flips({})).bytes());

    Builder stream(2, vec("00"));
    stream.refused_cycle(params(8, 0, 1, 1), vec("11"))
        .refused_cycle(params(0, 0, 0, 1), vec("11"))
        .refused_cycle(params(0, 0, 1, 0), vec("11"))
        .refused_cycle(params(15, 1, 1, 1), vec("11"))
        .cycle(params(0, 0, 1, 1), vec("00"))
        .refused_cycle(params(1, 1, 0, 1), vec("11")) // t = 1 <= R = 1 needs f = 1
        .cycle(params(0, 0, 0, 0), same());
    cases.add_worked(kHarness, "refusals", "R above 7, and f or r at 0 while t <= R",
                     stream.bytes(),
                     lines({"refused", "refused", "refused", "refused",
                            "10 0000 0  1 10  1 11000000 00", "refused", "10 0001 1"}));
}

/// Streams of any F with changing parameters, held to the properties of the harness only.
///
/// @param[in] length F.
/// @param[in] cycles the number of cycles.
/// @param[in] seed any number; it picks the parameters and the changes.
/// @return the input.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a size, a count and a seed
Bytes mixed_stream(std::uint32_t length, unsigned cycles, std::uint32_t seed) {
    Builder stream(length, seed % 3 == 0 ? fill(0) : fill(0x33333333U * (seed % 5)));
    std::uint32_t state = seed;
    const auto next = [&state] {
        state = state * 1664525U + 1013904223U; // a linear congruential generator
        return state >> 8U;
    };
    for (unsigned t = 0; t < cycles; ++t) {
        const std::uint32_t pick = next();
        // R changes now and then; p is rare enough for windows with none, one and two.
        const unsigned robustness = (pick & 3U) == 0 ? (pick >> 2U) % 8U : seed % 4U;
        const bool start = t <= robustness;
        const Params p = params(robustness, (pick >> 5U) % 4U == 0 ? 1U : 0U,
                                start || (pick >> 7U) % 5U == 0 ? 1U : 0U,
                                start || (pick >> 10U) % 7U == 0 ? 1U : 0U);
        Bytes record = same();
        const std::uint32_t kind = (pick >> 13U) % 8U;
        if (kind >= 3 && kind < 6) {
            // One to three bits among the first 40 positions, so that positions recur.
            std::vector<std::uint16_t> positions;
            positions.reserve(kind - 2);
            for (std::uint32_t i = 0; i < kind - 2; ++i) {
                positions.push_back(static_cast<std::uint16_t>(next() % std::min(length, 40U)));
            }
            record = flips(positions);
        } else if (kind >= 6) {
            // Two calls in one expression would have no fixed order.
            const std::uint32_t high = next();
            const std::uint32_t low = next();
            record = kind == 6 ? exclusive_or(high & low) : fill((high << 16U) ^ low);
        }
        stream.cycle(p, record);
    }
    return stream.bytes();
}

void add_property_streams(gen124::Cases &cases) {
    for (const std::uint32_t length : {1U, 2U, 31U, 32U, 33U, 63U, 64U, 65U, 127U, 300U}) {
        for (const std::uint32_t seed : {1U, 2U, 3U}) {
            cases.add(kHarness, "mixed",
                      "F = " + gen::num(length) + ", 60 cycles of changing parameters, seed " +
                          gen::num(seed),
                      mixed_stream(length, 60, seed * 1000 + length));
        }
    }
    cases.add(kHarness, "mixed", "F = 720, 400 cycles", mixed_stream(720, 400, 7));

    // Every pair (f, r) with every R_t from 0 to 7, a new mask on every third cycle and a
    // change of the input every cycle.
    Builder pairs(40, fill(0xFFFFFFFFU));
    unsigned time = 0;
    for (unsigned robustness = 0; robustness <= 7; ++robustness) {
        for (unsigned flags = 0; flags < 4; ++flags) {
            for (unsigned i = 0; i < 3; ++i) {
                const bool start = time <= robustness; // only t = 0 here
                pairs.cycle(params(robustness, i == 2 ? 1U : 0U, start ? 1U : flags >> 1U,
                                   start ? 1U : flags & 1U),
                            flips({static_cast<std::uint16_t>((robustness * 5 + flags + i) % 40)}));
                ++time;
            }
        }
    }
    cases.add(kHarness, "mixed", "every R_t with every (f_t, r_t)", pairs.bytes());

    // R = 7: the ring of change vectors wraps several times, each slot with its own change.
    Builder ring(70, flips({}));
    for (unsigned t = 0; t < 40; ++t) {
        ring.cycle(params(7, t % 11 == 10 ? 1U : 0U, t <= 7 ? 1U : 0U, t <= 7 ? 1U : 0U),
                   flips({static_cast<std::uint16_t>(t % 70)}));
    }
    cases.add(kHarness, "mixed", "R = 7 with a new position changing every cycle", ring.bytes());
}

/// The largest vector length and output vectors that are longer than their input.
void add_extreme_streams(gen124::Cases &cases) {
    for (const std::uint32_t word : {0xFFFFFFFFU, 0x55555555U}) {
        Builder stream(65535, fill(word));
        stream.cycle(params(0, 0, 1, 1), fill(word));
        stream.cycle(params(1, 0, 1, 1), exclusive_or(0xFFFFFFFFU));
        stream.cycle(params(1, 1, 1, 0), exclusive_or(0xCCCCCCCCU));
        stream.cycle(params(2, 1, 0, 0), same());
        stream.cycle(params(0, 1, 1, 1), flips({65534, 0}));
        cases.add(kHarness, "extremes",
                  "F = 65535, mask from " +
                      std::string(word == 0xFFFFFFFFU ? "all ones" : "alternating"),
                  stream.bytes());
    }
    // Every second position changes: the case with the longest RLE(X_t) and k_t.
    Builder worst(2048, fill(0));
    worst.cycle(params(0, 0, 1, 1), fill(0));
    worst.cycle(params(0, 0, 1, 1), exclusive_or(0xAAAAAAAAU));
    worst.cycle(params(0, 1, 1, 1), same());
    worst.cycle(params(0, 1, 1, 1), same());
    cases.add(kHarness, "extremes", "F = 2048, every second position changes", worst.bytes());
}

} // namespace

int main(int argc, char **argv) {
    gen124::Cases cases;
    add_stream_of_five(cases);
    add_streams_of_three(cases);
    add_window_streams(cases);
    add_other_worked_streams(cases);
    add_refusals(cases);
    add_property_streams(cases);
    add_extreme_streams(cases);
    const gen124::Module module{.title = "Hand-made vectors of the compressor",
                                .program = "ccsds124x0b1_gen_encoder_samples",
                                .harnesses = {kHarness}};
    return gen124::run_generator_with_expected(module, cases, argc, argv);
}
