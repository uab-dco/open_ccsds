// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the decoder: the cases of fuzz_roundtrip, fuzz_loss and fuzz_decode.
//
// The expected outputs were worked out by hand from the equations of the standard and the
// reasoning from its clauses, and are written
// below as text. The output vectors that the cases of fuzz_decode hold are typed here too, with
// blanks between fields: most are those of the hand-worked streams of gen_streams.hpp, the others
// are made up field by field. Nothing here is taken from what the code computes. If the decoder
// disagrees with one of them, the difference is to be settled against the text.
//
// Usage: ccsds124x0b1_gen_decoder_samples <sample dir> <inventory file>
// for the repository: ccsds124x0b1/sample ccsds124x0b1/doc/vectors-decoder.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_decode.hpp"
#include "../fuzz/format_encoder.hpp"
#include "../fuzz/format_loss.hpp"
#include "gen_expected.hpp"
#include "gen_streams.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace format = inputfmt::encoder;
using Records = inputfmt::decode::Builder;
using format::Builder;
using gen124::Bytes;
using gen124::exclusive_or;
using gen124::fill;
using gen124::flips;
using gen124::lines;
using gen124::params;
using gen124::same;
using inputfmt::loss::Fate;

const std::string kRoundtrip = "fuzz_roundtrip";
const std::string kLoss = "fuzz_loss";
const std::string kDecode = "fuzz_decode";

/// @param[in] length an F that is refused.
/// @return an input of fuzz_encoder with it.
Bytes refused_length(std::uint32_t length) { return Builder(length, flips({})).bytes(); }

// fuzz_roundtrip
// ------------------------------------------------------------------------------------------------

/// Every pair (f, r) with every R_t, a new mask on every third cycle, a change every cycle.
Bytes every_flags() {
    Builder stream(40, fill(0xFFFFFFFFU));
    unsigned time = 0;
    for (unsigned robustness = 0; robustness <= 7; ++robustness) {
        for (unsigned flags = 0; flags < 4; ++flags) {
            for (unsigned i = 0; i < 3; ++i) {
                const bool start = time <= robustness;
                stream.cycle(
                    params(robustness, i == 2 ? 1U : 0U, start ? 1U : flags >> 1U,
                           start ? 1U : flags & 1U),
                    flips({static_cast<std::uint16_t>((robustness * 5 + flags + i) % 40)}));
                ++time;
            }
        }
    }
    return stream.bytes();
}

/// The largest vector length, or output vectors that are much longer than their input.
Bytes long_stream(std::uint32_t length, std::uint32_t word) {
    Builder stream(length, fill(word));
    stream.cycle(params(0, 0, 1, 1), fill(word));
    stream.cycle(params(0, 0, 0, 0), exclusive_or(0xFFFFFFFFU));
    stream.cycle(params(7, 0, 1, 1), exclusive_or(0xAAAAAAAAU));
    stream.cycle(params(1, 1, 1, 0), exclusive_or(0xCCCCCCCCU));
    stream.cycle(params(2, 1, 0, 0), same());
    stream.cycle(params(0, 1, 1, 1), flips({static_cast<std::uint16_t>(length - 1), 0}));
    stream.cycle(params(0, 0, 0, 1), same());
    stream.cycle(params(0, 0, 0, 0), same());
    return stream.bytes();
}

void add_roundtrip(gen124::Cases &cases) {
    cases.add_worked(kRoundtrip, "worked", "H1: F = 8", gen124::stream_h1(),
                     lines({"10110011", "10110111", "10110111", "10110110", "10110110", "refused",
                            "refused", "refused", "10110110"}));
    for (const std::uint32_t length : {0U, 65536U}) {
        cases.add_worked(kRoundtrip, "worked", "F = " + gen::num(length) + " is refused",
                         refused_length(length), "init refused\n");
    }
    cases.add(kRoundtrip, "mixed", "every R_t with every (f_t, r_t)", every_flags());
    for (const std::uint32_t length : {1U, 2U, 31U, 32U, 33U, 63U, 64U, 65U, 127U, 300U, 1024U}) {
        for (const std::uint32_t seed : {1U, 2U}) {
            cases.add(kRoundtrip, "sparse",
                      "F = " + gen::num(length) + ", 120 cycles with rare changes, seed " +
                          gen::num(seed),
                      gen124::sparse_stream(length, 120, seed * 631 + length));
        }
    }
    cases.add(kRoundtrip, "extremes", "F = 65535, mask from zeros", long_stream(65535, 0));
    cases.add(kRoundtrip, "extremes", "F = 65535, mask from pairs of ones",
              long_stream(65535, 0x33333333U));
    cases.add(kRoundtrip, "extremes",
              "F = 65504 (2047 whole words), mask from every second position",
              long_stream(65504, 0x55555555U));
    cases.add(kRoundtrip, "extremes", "F = 2049, mask from every second position",
              long_stream(2049, 0x55555555U));
}

// fuzz_loss
// ------------------------------------------------------------------------------------------------

/// @return a fate table of `count` output vectors, received except those from `first` to `last`.
std::vector<Fate> burst(std::size_t count, std::size_t first, std::size_t last,
                        Fate fate = Fate::Lost) {
    std::vector<Fate> fates(count, Fate::Received);
    for (std::size_t i = first; i <= last; ++i) {
        fates[i] = fate;
    }
    return fates;
}

void add_loss_of_h1(gen124::Cases &cases) {
    // What a decoder that misses nothing gives for each of the six output vectors of H1.
    const std::string_view all[] = {"ok M=00000000 I=10110011", "ok M=00000100 I=10110111",
                                    "ok M=00000100 I=10110111", "ok M=00000001 I=10110110",
                                    "ok M=00000001 I=10110110", "ok M=00000001 I=10110110"};
    // The output vectors have V = 0, 1, 0, 1, 2, 1, and (f, r) = 11, 00, 00, 00, 10, 01.
    const std::string_view nothing = "ok M=- I=-";
    const std::string_view mask_only = "ok M=00000001 I=-";
    const auto text = [](std::initializer_list<std::string_view> entries) {
        std::string out;
        for (const std::string_view entry : entries) {
            out += std::string(entry) + "\n";
        }
        return out;
    };
    const auto add = [&cases](const std::string &name, const std::vector<Fate> &fates,
                              const std::string &expected, bool learn = false) {
        cases.add_worked(kLoss, "worked", name,
                         inputfmt::loss::build(learn, fates, gen124::stream_h1()), expected);
    };
    add("H1, nothing lost", {}, text({all[0], all[1], all[2], all[3], all[4], all[5]}));
    add("H1, o2 lost: within V_3 = 1", burst(6, 2, 2),
        text({all[0], all[1], "lost", all[3], all[4], all[5]}));
    add("H1, o1 and o2 lost: beyond V_3 = 1, then the mask alone, then the vector", burst(6, 1, 2),
        text({all[0], "lost", "lost", nothing, mask_only, all[5]}));
    add("H1, o1 to o3 lost: beyond V_4 = 2 for the vector", burst(6, 1, 3),
        text({all[0], "lost", "lost", "lost", mask_only, all[5]}));
    add("H1, o3 lost: within V_4 = 2", burst(6, 3, 3),
        text({all[0], all[1], all[2], "lost", all[4], all[5]}));
    add("H1, loss count unknown before o1", burst(6, 1, 1, Fate::CountUnknown),
        text({all[0], nothing, nothing, nothing, mask_only, all[5]}));
    add("H1, o1 without its last bit: it counts like a lost one", burst(6, 1, 1, Fate::Damaged),
        text({all[0], "truncated", nothing, nothing, mask_only, all[5]}));
    add("H1, o0 lost and F to be learned: only o5 can give F", burst(6, 0, 0),
        text({"lost", nothing, nothing, nothing, nothing, "ok M=- I=10110110"}), true);
}

void add_loss_of_h5(gen124::Cases &cases) {
    const std::string whole = "ok M=00 I=00\n";
    std::string expected = whole;
    for (unsigned i = 1; i <= 15; ++i) {
        expected += "lost\n";
    }
    cases.add_worked(kLoss, "worked", "H5 a, 15 lost: decoded with V = 15",
                     inputfmt::loss::build(false, burst(18, 1, 15), gen124::stream_h5a()),
                     expected + whole + whole);
    expected += "lost\n";
    cases.add_worked(kLoss, "worked", "H5 a, 16 lost: beyond every V",
                     inputfmt::loss::build(false, burst(18, 1, 16), gen124::stream_h5a()),
                     expected + "ok M=- I=-\n");
}

void add_loss_recovery_pairs(gen124::Cases &cases) {
    for (const unsigned m0 : {0U, 1U}) {
        const std::string mask = std::to_string(m0);
        const std::string whole = "ok M=" + mask + " I=0\n";
        cases.add_worked(kLoss, "recovery_pairs", "case 1, M0 = " + mask + ", nothing lost",
                         inputfmt::loss::build(false, {}, gen124::stream_unknown_mask(m0)),
                         whole + whole);
        cases.add_worked(
            kLoss, "recovery_pairs", "case 1, M0 = " + mask + ", o0 lost with V_1 = 1",
            inputfmt::loss::build(false, burst(2, 0, 0), gen124::stream_unknown_mask(m0)),
            "lost\nok M=- I=0\n");
    }
    cases.add_worked(kLoss, "recovery_pairs", "case 2, first stream, nothing lost",
                     inputfmt::loss::build(false, {}, gen124::stream_backwards(false)),
                     "ok M=00 I=10\nok M=01 I=11\nok M=10 I=01\nok M=11 I=00\n");
    cases.add_worked(kLoss, "recovery_pairs", "case 2, second stream, nothing lost",
                     inputfmt::loss::build(false, {}, gen124::stream_backwards(true)),
                     "ok M=00 I=01\nok M=10 I=11\nok M=01 I=10\nok M=11 I=00\n");
    for (const bool second : {false, true}) {
        cases.add_worked(
            kLoss, "recovery_pairs",
            std::string("case 2, ") + (second ? "second" : "first") + " stream, o0 and o1 lost",
            inputfmt::loss::build(false, burst(4, 0, 1), gen124::stream_backwards(second)),
            "lost\nlost\nok M=- I=-\nok M=11 I=00\n");
    }
    cases.add_worked(kLoss, "recovery_pairs", "case 2 after a synchronization, first, nothing lost",
                     inputfmt::loss::build(false, {}, gen124::stream_backwards_after_sync(false)),
                     "ok M=00 I=00\nok M=10 I=10\nok M=00 I=10\nok M=01 I=11\n"
                     "ok M=10 I=01\nok M=11 I=00\n");
    cases.add_worked(kLoss, "recovery_pairs",
                     "case 2 after a synchronization, second, nothing lost",
                     inputfmt::loss::build(false, {}, gen124::stream_backwards_after_sync(true)),
                     "ok M=00 I=00\nok M=01 I=01\nok M=00 I=01\nok M=10 I=11\n"
                     "ok M=01 I=10\nok M=11 I=00\n");
    for (const bool second : {false, true}) {
        cases.add_worked(kLoss, "recovery_pairs",
                         std::string("case 2 after a synchronization, ") +
                             (second ? "second" : "first") + " stream, o1 to o3 lost",
                         inputfmt::loss::build(false, burst(6, 1, 3),
                                               gen124::stream_backwards_after_sync(second)),
                         "ok M=00 I=00\nlost\nlost\nlost\nok M=- I=-\nok M=11 I=00\n");
    }
}

/// Runs of streams with rare changes through bursts of losses of many lengths.
void add_loss_patterns(gen124::Cases &cases) {
    for (const std::uint32_t length : {1U, 3U, 8U, 33U, 96U, 700U}) {
        for (const std::uint32_t seed : {1U, 2U, 3U}) {
            std::uint32_t state = seed * 7919 + length;
            const auto next = [&state] {
                state = state * 1664525U + 1013904223U; // a linear congruential generator
                return state >> 8U;
            };
            constexpr std::size_t kCycles = 160;
            std::vector<Fate> fates;
            while (fates.size() < kCycles) {
                // A few that arrive, then a burst of 1 to 18 that do not; now and then one with
                // an unknown count or without its last bit.
                const std::uint32_t arrive = 1 + next() % 6;
                for (std::uint32_t i = 0; i < arrive; ++i) {
                    const std::uint32_t kind = next() % 24;
                    fates.push_back(kind == 0   ? Fate::CountUnknown
                                    : kind == 1 ? Fate::Damaged
                                                : Fate::Received);
                }
                const std::uint32_t burst_length =
                    next() % 4 == 0 ? 1 + next() % 18 : 1 + next() % 3;
                for (std::uint32_t i = 0; i < burst_length; ++i) {
                    fates.push_back(Fate::Lost);
                }
            }
            cases.add(
                kLoss, "patterns",
                "F = " + gen::num(length) + ", bursts of losses, seed " + gen::num(seed),
                inputfmt::loss::build(seed == 3, fates,
                                      gen124::sparse_stream(length, kCycles, seed * 101 + length)));
        }
    }
}

// fuzz_decode
// ------------------------------------------------------------------------------------------------

// The first output vectors of streams H1 (F = 8) and of a stream with F = 2 and M_0 = I_0 = 00.
const std::string_view kH1First = "10 0000 0  110  1 11000110 10110011";
const std::string_view kH1Second = "1100000110 0001 0 1  1";
const std::string_view kTwoFirst = "10 0000 0  110  1 11000000 00";

void add_decode_streams(gen124::Cases &cases) {
    cases.add_worked(kDecode, "streams", "the six output vectors of H1",
                     Records(8)
                         .record(kH1First)
                         .record(kH1Second)
                         .record("10 0000 1  1")
                         .record("01100000010 0001 1 10 1 1  01")
                         .record("01100000010 0010 1 10 1 0  10010  0 01")
                         .record("10 0001 0  0  1 11000110 10110110")
                         .bytes(),
                     "ok V=0 bits=27 M=00000000 I=10110011\n"
                     "ok V=1 bits=17 M=00000100 I=10110111\n"
                     "ok V=0 bits=8 M=00000100 I=10110111\n"
                     "ok V=1 bits=22 M=00000001 I=10110110\n"
                     "ok V=2 bits=28 M=00000001 I=10110110\n"
                     "ok V=1 bits=25 M=00000001 I=10110110\n");
    cases.add_worked(kDecode, "streams", "bits after an output vector are not read",
                     Records(8).record(std::string(kH1First) + " 111111111").bytes(),
                     "ok V=0 bits=27 M=00000000 I=10110011\n");
    // o_2 says V = 0 and X = {0}: the mask '01' of o_1 is '00', and nothing is left to send.
    cases.add_worked(
        kDecode, "streams", "V = 0 with changes: the mask is inverted at X",
        Records(2).record(kTwoFirst).record("010 0001 0  1 1").record("010 0000 1").bytes(),
        "ok V=0 bits=21 M=00 I=00\nok V=1 bits=10 M=01 I=01\nok V=0 bits=8 M=00 I=01\n");
    cases.add_worked(
        kDecode, "streams", "F learned after an output vector without it",
        Records(0, 0).record("10 0000 0  1 10  0", 2).record(kH1First, 2).record(kH1Second).bytes(),
        "ok V=0 bits=11 M=- I=-\n"
        "ok V=0 bits=27 M=00000000 I=10110011\n"
        "ok V=1 bits=17 M=00000100 I=10110111\n");
    cases.add_worked(kDecode, "streams", "loss counts at and beyond V, and unknown",
                     Records(2)
                         .record(kTwoFirst)
                         .record("10 0100 1", 3)
                         .record("10 0011 1", 12)
                         .record("010 1111 0  1 1", 1)
                         .record("10 1111 1", 0, true)
                         .record("10 1111 1")
                         .bytes(),
                     "ok V=0 bits=21 M=00 I=00\n"
                     "ok V=4 bits=7 M=00 I=00\n"
                     "ok V=3 bits=7 M=- I=-\n"
                     "ok V=15 bits=10 M=01 I=01\n"
                     "ok V=15 bits=7 M=- I=-\n"
                     "ok V=15 bits=7 M=- I=-\n");
    cases.add_worked(kDecode, "streams", "refused and unusable output vectors count for the ages",
                     Records(2)
                         .record(kTwoFirst)
                         .record("10 0000 0  0  0")
                         .record("10 0000 1")
                         .record("10 0001 1")
                         .record("010 0100 0  1 1")
                         .bytes(),
                     "ok V=0 bits=21 M=00 I=00\n"
                     "invalid\n"
                     "ok V=0 bits=7 M=- I=-\n"
                     "ok V=1 bits=7 M=- I=-\n"
                     "ok V=4 bits=10 M=01 I=01\n");
    // No compressor sends a mask that differs outside X from the one before it. With a state
    // that is recent enough this is seen and the output vector is refused (N-10); with one that
    // is too old it cannot be seen, and the mask is taken.
    cases.add_worked(kDecode, "streams", "N-10: a sent mask that contradicts the state",
                     Records(2).record(kTwoFirst).record("10 0000 0  1 010  0 10").bytes(),
                     "ok V=0 bits=21 M=00 I=00\ninvalid\n");
    cases.add_worked(kDecode, "streams", "the same mask after a loss beyond V is taken",
                     Records(2).record(kTwoFirst).record("10 0000 0  1 010  0 10", 1).bytes(),
                     "ok V=0 bits=21 M=00 I=00\nok V=0 bits=14 M=11 I=-\n");
}

/// Adds a case of one refused output vector, followed by a good first one that must decode. The
/// number of output vectors lost before that one is unknown, as it is not one of time 1.
void add_refusal(gen124::Cases &cases, const std::string &name, std::uint32_t length,
                 std::string_view bits, const std::string &status) {
    cases.add_worked(
        kDecode, "refusals", name,
        Records(length).record(bits).record(length == 8 ? kH1First : kTwoFirst, 0, true).bytes(),
        status + "\n" +
            (length == 8 ? "ok V=0 bits=27 M=00000000 I=10110011\n"
                         : "ok V=0 bits=21 M=00 I=00\n"));
}

void add_decode_refusals(gen124::Cases &cases) {
    add_refusal(cases, "N-1: 11 zeros after '111'", 8, "111 00000000000 1", "invalid");
    add_refusal(cases, "N-1: a count of 65537", 8, "111 0000000000 1111111111111111", "invalid");
    add_refusal(cases, "N-1: a count of 65536", 8, "111 0000000000 1111111111111110", "invalid");
    add_refusal(cases, "N-2: a position of F in X", 8, "11000111 10 0000 1", "invalid");
    add_refusal(cases, "N-2: a position of F in the sent mask", 8, "10 0000 0  1 11000111 10  0",
                "invalid");
    add_refusal(cases, "N-3: COUNT(7) with F = 8", 8, "10 0000 0  110  1 11000101 1011001",
                "invalid");
    add_refusal(cases, "N-3: '10' where COUNT(F) must be", 8, "10 0000 0  110  1 10", "invalid");
    add_refusal(cases, "N-4: e = '1' and k all zeros", 8, "010 0001 1 0 0 1", "invalid");
    add_refusal(cases, "N-5: d = 0 with f = r = 0", 8, "10 0000 0  0  0", "invalid");
    add_refusal(cases, "N-7: e = '0' and a sent mask with 0 at X", 2, "010 0001 0 0  1 10  0",
                "invalid");
    add_refusal(cases, "N-7: y = '1' and a sent mask with 1 at X", 2,
                "010 0001 1 1 0 0  1 0010  0 1", "invalid");
    add_refusal(cases, "N-6: no bit at all", 8, "", "truncated");
    add_refusal(cases, "N-6: the end inside a count", 8, "111 0000", "truncated");
    add_refusal(cases, "N-6: the end inside BIT4(V)", 8, "10 00", "truncated");
    add_refusal(cases, "N-6: the end before d", 8, "10 0000", "truncated");
    add_refusal(cases, "N-6: the end before q", 8, "10 0000 0", "truncated");
    add_refusal(cases, "N-6: the end before r", 8, "10 0000 0  0", "truncated");
    add_refusal(cases, "N-6: the end inside k", 8, "010 0001 1", "truncated");
    add_refusal(cases, "N-6: H1 o0 without its last bit", 8, "10 0000 0  110  1 11000110 1011001",
                "truncated");
    // The mask that agrees: accepted, and the vector is not known.
    // These two are not output vectors of time 0, which the loss count before them says.
    cases.add_worked(kDecode, "refusals", "N-7: the sent mask that agrees is accepted",
                     Records(2).record("010 0001 0 0  1 0010  0 1", 1).bytes(),
                     "ok V=1 bits=16 M=01 I=-\n");
    cases.add_worked(kDecode, "refusals", "a position of F - 1 is accepted",
                     Records(8).record("11000110 10 0000 1", 2).bytes(),
                     "ok V=0 bits=15 M=- I=-\n");
    cases.add_worked(
        kDecode, "refusals", "F = 100 learned with memory for 64",
        Records(0, 0).record("10 0000 0  1 10  1 111 01100010").record(kH1First, 0, true).bytes(),
        "memory\nok V=0 bits=27 M=00000000 I=10110011\n");
    cases.add_worked(kDecode, "refusals", "N-2: X beyond the F that the same output vector says",
                     Records(0, 0)
                         .record("11000100 10 0000 0  1 10  1 11000000 00")
                         .record(kTwoFirst, 0, true)
                         .bytes(),
                     "invalid\nok V=0 bits=21 M=00 I=00\n");
    // The same for q_t alone: X = 0, a position of 8 in the sent mask (COUNT(9)), and F = 8 in
    // the same output vector.
    cases.add_worked(kDecode, "refusals",
                     "N-2: the sent mask beyond the F that the same output vector says",
                     Records(0, 0)
                         .record("10 0000 0  1 11000111 10  1 11000110 00000000")
                         .record(kH1First, 0, true)
                         .bytes(),
                     "invalid\nok V=0 bits=27 M=00000000 I=10110011\n");
}

/// N-8 and N-9: what no compressor writes at the time that the loss counts give.
void add_decode_times(gen124::Cases &cases) {
    // F = 1, zeros, R_t = 0: o_t is 10 V 1 and, with both flags, 10 V 0, q: 1 10, u: 1 0 0.
    const auto add = [&cases](const std::string &name, std::string_view bits, unsigned lost,
                              bool unknown, const std::string &line) {
        cases.add_worked(kDecode, "times", name, Records(1).record(bits, lost, unknown).bytes(),
                         line + "\n");
    };
    add("V = 8 at t = 8", "10 1000 1", 8, false, "ok V=8 bits=7 M=- I=-");
    add("N-8: V = 8 at t = 7", "10 1000 1", 7, false, "invalid");
    add("V = 8 with t unknown", "10 1000 1", 7, true, "ok V=8 bits=7 M=- I=-");
    add("V = 7 at t = 0", "10 0111 0  1 10  1 0 0", 0, false, "ok V=7 bits=13 M=0 I=0");
    add("N-8: V = 8 at t = 0", "10 1000 0  1 10  1 0 0", 0, false, "invalid");
    add("N-9: o_0 without the mask", "10 0000 0  0  1 0 0", 0, false, "invalid");
    add("N-9: o_0 without the vector", "10 0000 0  1 10  0", 0, false, "invalid");
    add("N-9: o_0 with a change", "010 0000 0  1 10  1 0 0", 0, false, "invalid");
    add("the same without the mask, t unknown", "10 0000 0  0  1 0 0", 0, true,
        "ok V=0 bits=11 M=- I=0");
    // An o_1 that says that the position changed, which it did not: no check can tell. The
    // mask is wrong from there on, and whole output vectors that disagree with it are refused
    // until it is too old.
    cases.add_worked(kDecode, "times",
                     "a changed o_1 that stays valid, and a next whole one that denies it",
                     Records(1)
                         .record("10 0000 0  1 10  1 0 0")
                         .record("010 0001 0  1 1")
                         .record("10 0010 0  1 10  1 0 0")
                         .record("10 1111 0  1 10  1 0 0", 15)
                         .bytes(),
                     "ok V=0 bits=13 M=0 I=0\n"
                     "ok V=1 bits=10 M=1 I=1\n"
                     "invalid\n"
                     "ok V=15 bits=13 M=0 I=0\n");
}

/// The mask and input vector of time 0 are '11' and '00' (F = 2), where kTwoFirst gives '00' and
/// '00'.
const std::string_view kTwoFrom11 = "10 0000 0  1 010  1 11000000 00";
/// What the decoder gives for kTwoFirst and for kTwoFrom11.
const std::string_view kZeroLine = "ok V=0 bits=21 M=00 I=00\n";
const std::string_view kOneLine = "ok V=0 bits=22 M=11 I=00\n";

/// Adds a case of what no compressor writes after the output vectors that came before.
void add_history(gen124::Cases &cases, const std::string &name,
                 const std::vector<std::uint8_t> &records, const std::string &expected) {
    cases.add_worked(kDecode, "history", name, records, expected);
}

/// N-11 and N-12: the values of V_t at the first times.
void add_decode_first_times(gen124::Cases &cases) {
    const std::string zero(kZeroLine);
    // N-11 and N-12: the values of V_t at the first times.
    add_history(cases, "N-11: V = 2 at t = 1 without the mask and vector",
                Records(2).record(kTwoFirst).record("10 0010 1").bytes(), zero + "invalid\n");
    add_history(cases, "V = 2 at t = 1 with both",
                Records(2).record(kTwoFirst).record("10 0010 0  1 10  1 11000000 00").bytes(),
                zero + "ok V=2 bits=21 M=00 I=00\n");
    add_history(cases, "N-12: V = 0 at t = 1",
                Records(2).record(kTwoFirst).record("10 0000 1").bytes(), zero + "invalid\n");
    add_history(cases, "N-12: V = 1 at t = 2",
                Records(2).record(kTwoFirst).record("10 0001 1", 1).bytes(), zero + "invalid\n");
}

/// N-13 to N-17: V_t and <X_t> against what the earlier output vectors said.
void add_decode_changes(gen124::Cases &cases) {
    const std::string zero(kZeroLine);
    // N-13: V_t and X_t = 0 against what is known to have changed or not.
    add_history(cases, "N-13: a change that V = 0 needs and V = 1 before denied",
                Records(2).record(kTwoFirst).record("10 0001 1").record("10 0000 1").bytes(),
                zero + "ok V=1 bits=7 M=00 I=00\ninvalid\n");
    add_history(cases, "N-13: X = 0 over a change that is known",
                Records(2).record(kTwoFirst).record("10 0000 1", 1).record("10 0011 1").bytes(),
                zero + "ok V=0 bits=7 M=- I=-\ninvalid\n");
    add_history(
        cases, "N-13: a change that is known 8 output vectors back",
        Records(2).record(kTwoFirst).record("10 0000 1", 2).record("010 1000 0  1 1", 6).bytes(),
        zero + "ok V=0 bits=7 M=- I=-\ninvalid\n");

    // N-14: <X_t> holds every change vector of its window that is known.
    add_history(cases, "N-14: X = {1} at t = 2 without the change at t = 1",
                Records(2)
                    .record(kTwoFirst)
                    .record("010 0001 0  1 1")
                    .record("11000000 10 0010 0  1 11")
                    .bytes(),
                zero + "ok V=1 bits=10 M=01 I=01\ninvalid\n");
    add_history(
        cases, "the same with both positions",
        Records(2).record(kTwoFirst).record("010 0001 0  1 1").record("0010 0010 0  1 11").bytes(),
        zero + "ok V=1 bits=10 M=01 I=01\nok V=2 bits=12 M=11 I=11\n");

    // N-15: <X_u> of the last header is in <X_t> when the window of t holds that of u.
    add_history(cases, "N-15: X = {1} over a window that held a change at 0",
                Records(2).record("010 0001 0  1 1", 3).record("11000000 10 0010 0  1 1").bytes(),
                "ok V=1 bits=9 M=- I=-\ninvalid\n");

    // N-16: <X_t> has no position that no change vector of its window has.
    add_history(cases, "N-16: a change that the sent mask denies",
                Records(2)
                    .record(kTwoFirst)
                    .record("10 0001 1")
                    .record("010 0010 1 1 0  0  1 10  0")
                    .bytes(),
                zero + "ok V=1 bits=7 M=00 I=00\ninvalid\n");

    // N-17: outside <X_t> the mask has the values that the last header gave.
    add_history(cases, "N-17: a mask '1' where the last header said '0'",
                Records(2).record("010 0001 1 1 0  1", 3).record("10 0001 0  1 0010  0 0").bytes(),
                "ok V=1 bits=11 M=- I=-\ninvalid\n");
}

/// N-18 to N-21: the update of the mask, the flags p and the input vector.
void add_decode_updates(gen124::Cases &cases) {
    const std::string zero(kZeroLine);
    const std::string one(kOneLine);
    // N-18: the mask update (equation 7).
    add_history(cases, "N-18: a position that enters the mask without a change of the input",
                Records(2).record(kTwoFirst).record("010 0001 0  0  0  1 11000000 00").bytes(),
                zero + "invalid\n");
    add_history(cases, "from 11: N-18: a position that stays in a new mask without a change",
                Records(2).record(kTwoFrom11).record("010 0001 1 1 0  0  0  1 11000000 00").bytes(),
                one + "invalid\n");
    add_history(cases, "from 11: a position that stays in a new mask with a change",
                Records(2).record(kTwoFrom11).record("010 0001 1 1 0  0  0  1 11000000 10").bytes(),
                one + "ok V=1 bits=23 M=10 I=10\n");

    // N-19: c_t against the flags p: p_1 = 1 and p_2 = 1, so c_2 is '1'.
    add_history(cases, "from 11: N-19: c = '0' with two new masks in the window",
                Records(2)
                    .record(kTwoFrom11)
                    .record("010 0001 1 1 0  0  0  1 11000000 10")
                    .record("0010 0010 1 11 0  0  0  1 11000000 10")
                    .bytes(),
                one + "ok V=1 bits=23 M=10 I=10\ninvalid\n");
    add_history(cases, "from 11: the same with c = '1'",
                Records(2)
                    .record(kTwoFrom11)
                    .record("010 0001 1 1 0  0  0  1 11000000 10")
                    .record("0010 0010 1 11 1  0  0  1 11000000 10")
                    .bytes(),
                one + "ok V=1 bits=23 M=10 I=10\nok V=2 bits=25 M=00 I=10\n");

    // N-15, c: at t = 3 the window holds that of t = 2, which had two p.
    const auto after_two = [](std::string_view third) {
        return Records(2)
            .record(kTwoFrom11)
            .record("010 0001 1 1 0  0  0  1 11000000 10")
            .record("0010 0010 1 11 1  0  0  1 11000000 10")
            .record(third)
            .bytes();
    };
    const std::string two = one + "ok V=1 bits=23 M=10 I=10\nok V=2 bits=25 M=00 I=10\n";
    add_history(cases, "from 11: N-15: c = '0' over a window that had two new masks",
                after_two("0010 0011 1 11 0  1"), two + "invalid\n");
    add_history(cases, "from 11: the same with c = '1' again", after_two("0010 0011 1 11 1  1 01"),
                two + "ok V=3 bits=15 M=00 I=10\n");

    // N-20: the input vector differs from the one before only where the mask allows.
    add_history(cases, "N-20: a bit that changes outside the mask",
                Records(2).record(kTwoFirst).record("10 0001 0  0  1 11000000 01").bytes(),
                zero + "invalid\n");

    // N-21: a position that changed within the window and is out of the mask needs two p.
    add_history(
        cases, "N-21: c = '0' although the change at t = 1 is out of the mask",
        Records(2).record(kTwoFirst).record("010 0001 0  1 1").record("010 0010 1 1 0  1").bytes(),
        zero + "ok V=1 bits=10 M=01 I=01\ninvalid\n");
    add_history(cases, "the same with c = '1'",
                Records(2)
                    .record(kTwoFirst)
                    .record("010 0001 0  1 1")
                    .record("010 0010 1 1 1  1 1")
                    .bytes(),
                zero + "ok V=1 bits=10 M=01 I=01\nok V=2 bits=12 M=00 I=01\n");
}

/// N-19 and N-21 where nothing but the input vectors and the c of earlier output vectors show it.
void add_decode_windows(gen124::Cases &cases) {
    // N-21, outside <X_t>. The mask is never obtained before t: two whole vectors without one
    // (r = 1, f = 0) show that the input changed at position 0, so M has a '1' there then. At t
    // V = 3 covers that time and the sent mask '00' says '0' there: the mask changed at position
    // 0 within the window, and X = 0 denies it. The mask '01' is what a compressor can write.
    const auto after_change = [](std::string_view third) {
        return Records(2)
            .record("10 0001 0  0  1 11000000 00", 0, true)
            .record("10 0010 0  0  1 11000000 01")
            .record(third)
            .bytes();
    };
    const std::string seen = "ok V=1 bits=19 M=- I=00\nok V=2 bits=19 M=- I=01\n";
    add_history(cases, "N-21: a change of the input that a sent mask denies outside <X_t>",
                after_change("10 0011 0  1 10  0"), seen + "invalid\n");
    add_history(cases, "the same with a mask that has the position",
                after_change("10 0011 0  1 0010  0 1"), seen + "ok V=3 bits=14 M=01 I=01\n");

    // N-19 with the c of an earlier output vector. c = '1' with V = 1: p is 1 at both times of
    // that window. Two output vectors later V = 3 covers them, so c is '1'. Nothing else of
    // these output vectors is at odds: no mask and no vector is ever obtained.
    const auto two_later = [](std::string_view third) {
        return Records(2)
            .record("010 0001 1 1 1  1", 0, true)
            .record("10 0000  1")
            .record(third)
            .bytes();
    };
    const std::string nothing = "ok V=1 bits=11 M=- I=-\nok V=0 bits=7 M=- I=-\n";
    add_history(cases, "N-19: c = '0' over a window that an earlier c = '1' was about",
                two_later("010 0011 1 1 0  1"), nothing + "invalid\n");
    add_history(cases, "the same window with c = '1'", two_later("010 0011 1 1 1  1"),
                nothing + "ok V=3 bits=11 M=- I=-\n");
}

/// Bits that only a decoder that keeps output vectors treats apart. The expected outputs are
/// those of the forward decoder; the harness gives the same bits to the recovering one.
void add_decode_kept(gen124::Cases &cases) {
    // o_1 sends a mask '11' (F = 2), o_2 is whole with the mask '00' and changes nothing: no
    // compressor writes both. Forwards, F is unknown at o_1 and nothing shows it. A decoder
    // that reads o_1 again once o_2 has given F refuses o_2 (N-10).
    cases.add_worked(kDecode, "kept", "a mask sent before F that the next whole vector contradicts",
                     Records(0, 0)
                         .record("10 0001 0  1 010  0 00", 1)
                         .record("10 0010 0  1 10  1 11000000 00")
                         .bytes(),
                     "ok V=1 bits=12 M=- I=-\n"
                     "ok V=2 bits=21 M=00 I=00\n");
    // A position of 5 in o_1, which F = 2 from o_2 does not allow.
    cases.add_worked(kDecode, "kept", "a kept output vector that the F learned later refuses",
                     Records(0, 0)
                         .record("11000100 10 0000 1", 2)
                         .record("10 0000 0  1 10  1 11000000 00")
                         .bytes(),
                     "ok V=0 bits=15 M=- I=-\n"
                     "ok V=0 bits=21 M=00 I=00\n");
    // o_1 says at position 0 that M_1 has a '0' there (e = '1', k = '1') and that the position
    // changed; o_2 says that nothing changed at t - 1 and t.
    cases.add_worked(
        kDecode, "kept", "a change that the next output vector denies",
        Records(2).record("010 0001 1 1 0  1", 1).record("10 0001 0  1 0010  0 0").bytes(),
        "ok V=1 bits=11 M=- I=-\n"
        "invalid\n");
    // The same o_1, then o_2 with no change and no mask, then o_3 with the mask '01' and no
    // change: M_1 would be '01'. The history of the forward decoder keeps the values of the last
    // header only, so it accepts; a mask that travels back stops at o_1.
    cases.add_worked(kDecode, "kept", "mask values that the mask that travels back contradicts",
                     Records(2)
                         .record("010 0001 1 1 0  1", 1)
                         .record("10 0000 1")
                         .record("10 0001 0  1 0010  0 0")
                         .bytes(),
                     "ok V=1 bits=11 M=- I=-\n"
                     "ok V=0 bits=7 M=- I=-\n"
                     "ok V=1 bits=14 M=01 I=-\n");
    // With F = 1 the mask is not known, so nothing says where this one ends: it is accepted,
    // and it is longer than any output vector, too long to be kept.
    cases.add_worked(kDecode, "kept", "an output vector that is too long to be kept",
                     Records(1).record("10 0000 1" + std::string(400, '0'), 2).bytes(),
                     "ok V=0 bits=7 M=- I=-\n");
}

/// Inputs without an expected output: other memory sizes.
void add_decode_other(gen124::Cases &cases) {
    for (const unsigned memory : {1U, 2U, 3U}) {
        cases.add(kDecode, "memory", "F learned, memory size " + gen::num(memory),
                  Records(0, memory).record(kH1First).record(kH1Second).bytes());
    }
    cases.add(
        kDecode, "memory", "F = 65535 given, an output vector cut short",
        Records(65535).record("10 0000 0  110  1 111 00000000001111111111111101 1010").bytes());
}

} // namespace

int main(int argc, char **argv) {
    gen124::Cases cases;
    add_roundtrip(cases);
    add_loss_of_h1(cases);
    add_loss_of_h5(cases);
    add_loss_recovery_pairs(cases);
    add_loss_patterns(cases);
    add_decode_streams(cases);
    add_decode_refusals(cases);
    add_decode_first_times(cases);
    add_decode_changes(cases);
    add_decode_updates(cases);
    add_decode_windows(cases);
    add_decode_times(cases);
    add_decode_kept(cases);
    add_decode_other(cases);
    const gen124::Module module{.title = "Hand-made vectors of the decoder",
                                .program = "ccsds124x0b1_gen_decoder_samples",
                                .harnesses = {kRoundtrip, kLoss, kDecode}};
    return gen124::run_generator_with_expected(module, cases, argc, argv);
}
