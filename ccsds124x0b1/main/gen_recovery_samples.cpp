// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the decoder that also decodes backwards: the cases of fuzz_recovery.
//
// The expected outputs were worked out by hand from the equations of the standard and the rules
// of core/decoder.hpp and core/recovering_decoder.hpp, before the harness was first compiled,
// and are written below as text. Nothing here is taken from what the code computes. If the
// decoder disagrees with one of them, the difference is to be settled against the text.
//
// Usage: ccsds124x0b1_gen_recovery_samples <sample dir> <inventory file>
// for the repository: ccsds124x0b1/sample ccsds124x0b1/doc/vectors-recovery.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_encoder.hpp"
#include "../fuzz/format_recovery.hpp"
#include "gen_expected.hpp"
#include "gen_streams.hpp"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace format = inputfmt::recovery;
using format::Change;
using format::Fate;
using format::Setup;
using gen124::Bytes;
using gen124::fill;
using gen124::flips;
using gen124::params;
using gen124::same;
using inputfmt::encoder::Builder;

const std::string kRecovery = "fuzz_recovery";

/// @param[in] entries the lines of an expected output.
/// @return them, each ended by '\n'.
std::string text(std::initializer_list<std::string_view> entries) {
    std::string out;
    for (const std::string_view entry : entries) {
        out += std::string(entry) + "\n";
    }
    return out;
}

/// @return a fate table: `lost` are lost, the others received.
std::vector<Fate> fates(std::size_t count, std::initializer_list<std::size_t> lost) {
    std::vector<Fate> out(count, Fate::Received);
    for (const std::size_t at : lost) {
        out[at] = Fate::Lost;
    }
    return out;
}

/// F = 1, M_0 = '1', the mask stays '1', so V_t = t and X_t = 0. I = 0, 0, 1, 0; o_0 has both
/// flags, o_1 the uncompressed flag, o_2 none, o_3 the send mask flag.
Bytes travel_stream() {
    Builder stream(1, fill(1));
    stream.cycle(params(0, 0, 1, 1), same());
    stream.cycle(params(0, 0, 0, 1), same());
    stream.cycle(params(0, 0, 0, 0), flips({0}));
    stream.cycle(params(0, 0, 1, 0), flips({0}));
    return stream.bytes();
}

/// The same with one more output vector between: I = 0, 0, 1, 0, 1, and only o_4 sends the mask.
Bytes longer_travel_stream() {
    Builder stream(1, fill(1));
    stream.cycle(params(0, 0, 1, 1), same());
    stream.cycle(params(0, 0, 0, 1), same());
    stream.cycle(params(0, 0, 0, 0), flips({0}));
    stream.cycle(params(0, 0, 0, 0), flips({0}));
    stream.cycle(params(0, 0, 1, 0), flips({0}));
    return stream.bytes();
}

/// F = 1, M_0 = '0', R_t = 0. I = 0, 1, 1, 0, 0 and p = 0, 1, 1, 0, 0, so M = 0, 1, 0, 1, 1,
/// V = 0, 1, 0, 0, 0 and X = 0, 1, 1, 1, 0: the mask changes back and forth while V is 0.
Bytes turning_stream() {
    Builder stream(1, fill(0));
    stream.cycle(params(0, 0, 1, 1), same());
    stream.cycle(params(0, 1, 0, 0), flips({0}));
    stream.cycle(params(0, 1, 0, 1), same());
    stream.cycle(params(0, 0, 0, 0), flips({0}));
    stream.cycle(params(0, 0, 1, 0), same());
    return stream.bytes();
}

/// F = 2, M_0 = '00', nothing changes up to t = 2, then bit 0 changes. V = 0, 1, 2, 3.
Bytes late_length_stream() {
    Builder stream(2, fill(0));
    stream.cycle(params(0, 0, 1, 1), same());
    stream.cycle(params(0, 0, 1, 0), same());
    stream.cycle(params(0, 0, 0, 1), same());
    stream.cycle(params(0, 0, 0, 0), flips({0}));
    return stream.bytes();
}

/// F = 1, M_0 = '0', I = 1, 1, 1: nothing changes, V = 0, 1, 2; o_2 sends the mask.
Bytes quiet_stream() {
    Builder stream(1, fill(0));
    stream.cycle(params(0, 0, 1, 1), flips({0}));
    stream.cycle(params(0, 0, 0, 0), same());
    stream.cycle(params(0, 0, 1, 0), same());
    return stream.bytes();
}

/// F = 1, M_0 = '0', I = 0, 1, 1: the one position changes at t = 1, so X_1 = 1 holds every
/// position with V_1 = 1.
///
/// @param[in] uncompressed r_1.
Bytes all_positions_stream(unsigned uncompressed) {
    Builder stream(1, fill(0));
    stream.cycle(params(0, 0, 1, 1), same());
    stream.cycle(params(0, 0, 0, uncompressed), flips({0}));
    stream.cycle(params(0, 0, 0, 0), same());
    return stream.bytes();
}

/// F = 1, zeros all along, 10 cycles with R_t = 0: V_t = t.
Bytes constant_stream() {
    Builder stream(1, fill(0));
    stream.cycle(params(0, 0, 1, 1), same());
    for (unsigned t = 1; t < 10; ++t) {
        stream.cycle(params(0, 0, 0, 0), same());
    }
    return stream.bytes();
}

void add(gen124::Cases &cases, const std::string &folder, const std::string &name,
         const Setup &setup, const Bytes &stream, const std::string &expected) {
    cases.add_worked(kRecovery, folder, name, format::build(setup, stream), expected);
}

/// Backward decoding with room, with little room and with none.
void add_travel(gen124::Cases &cases) {
    const std::string all = text({"lost", "ok M=- I=0", "ok M=- I=-", "ok M=1 I=0 1:1"});
    add(cases, "backwards", "the mask of o3 travels back and gives I_2", {.fates = fates(4, {0})},
        travel_stream(), all);
    add(cases, "backwards", "the same with units filled to octets",
        {.octets = true, .fates = fates(4, {0})}, travel_stream(), all);
    add(cases, "backwards", "the same with F to be learned from o1",
        {.learn_length = true, .fates = fates(4, {0})}, travel_stream(), all);
    add(cases, "backwards", "the same with F to be learned and units filled to octets",
        {.learn_length = true, .octets = true, .fates = fates(4, {0})}, travel_stream(), all);
    add(cases, "backwards", "the same with one record: the vector of o1 stays in the past",
        {.records = 1, .fates = fates(4, {0})}, travel_stream(), all);
    add(cases, "backwards", "the same with no record: forwards only",
        {.records = 0, .fates = fates(4, {0})}, travel_stream(),
        text({"lost", "ok M=- I=0", "ok M=- I=-", "ok M=1 I=0"}));
    add(cases, "backwards", "o2 lost as well: nothing to recover", {.fates = fates(4, {0, 2})},
        travel_stream(), text({"lost", "ok M=- I=0", "lost", "ok M=1 I=0"}));
    std::vector<Fate> unknown = fates(4, {0});
    unknown[3] = Fate::CountUnknown;
    add(cases, "backwards", "an unknown loss count before o3: nothing travels over it",
        {.fates = unknown}, travel_stream(),
        text({"lost", "ok M=- I=0", "ok M=- I=-", "ok M=1 I=-"}));

    add(cases, "backwards", "two vectors come back", {.fates = fates(5, {0})},
        longer_travel_stream(),
        text({"lost", "ok M=- I=0", "ok M=- I=-", "ok M=- I=-", "ok M=1 I=1 2:1 1:0"}));
    add(cases, "backwards", "two vectors come back with two records",
        {.records = 2, .fates = fates(5, {0})}, longer_travel_stream(),
        text({"lost", "ok M=- I=0", "ok M=- I=-", "ok M=- I=-", "ok M=1 I=1 2:1 1:0"}));
    add(cases, "backwards", "one record: the older one is given up",
        {.records = 1, .fates = fates(5, {0})}, longer_travel_stream(),
        text({"lost", "ok M=- I=0", "ok M=- I=-", "ok M=- I=-", "ok M=1 I=1 1:0"}));
    add(cases, "backwards", "the mask does not pass the lost o3", {.fates = fates(5, {0, 3})},
        longer_travel_stream(), text({"lost", "ok M=- I=0", "ok M=- I=-", "lost", "ok M=1 I=1"}));
}

/// Where the mask changes while V_t = 0, so that the one that travels back is not the one that
/// arrived; and F that travels backwards.
void add_turns(gen124::Cases &cases) {
    // o_2: r = 1 gives I_2 although V_2 = 0 and X_2 holds the only position.
    add(cases, "backwards", "the mask turns while V = 0: the masks of o3 and o2 come back",
        {.fates = fates(5, {0, 1})}, turning_stream(),
        text({"lost", "lost", "ok M=- I=1", "ok M=- I=-", "ok M=1 I=0 1:0"}));
    add(cases, "backwards", "F travels backwards: the mask sent by o1 serves o2 and o3",
        {.learn_length = true, .fates = fates(4, {0})}, late_length_stream(),
        text({"lost", "ok M=- I=-", "ok M=00 I=00", "ok M=01 I=01"}));
    add(cases, "backwards", "the same with no record: o1 is not read again",
        {.learn_length = true, .records = 0, .fates = fates(4, {0})}, late_length_stream(),
        text({"lost", "ok M=- I=-", "ok M=- I=00", "ok M=- I=-"}));
}

/// F = 2, zeros all along; o_1 sends the mask, o_3 has both flags. R_t = 0: V_t = t.
Bytes loss_before_length_stream() {
    Builder stream(2, fill(0));
    stream.cycle(params(0, 0, 1, 1), same());
    stream.cycle(params(0, 0, 1, 0), same());
    stream.cycle(params(0, 0, 0, 0), same());
    stream.cycle(params(0, 0, 1, 1), same());
    return stream.bytes();
}

/// What must not be delivered, and what the resynchronization cases give.
void add_late_starts(gen124::Cases &cases) {
    add(cases, "resync", "a loss while F is unknown, then F and the mask with o3",
        {.learn_length = true, .fates = fates(4, {0, 2})}, loss_before_length_stream(),
        text({"lost", "ok M=- I=-", "lost", "ok M=00 I=00"}));
    add(cases, "resync", "F = 0 is refused: there is no stream", {}, Builder(0, flips({})).bytes(),
        "init refused\n");
    // V_1 = 1, but nothing was ever received: neither mask nor vector may be taken from memory.
    add(cases, "resync", "o0 lost with V_1 = 1: nothing is delivered from an empty state",
        {.fates = fates(3, {0})}, quiet_stream(), text({"lost", "ok M=- I=-", "ok M=0 I=-"}));
    add(cases, "resync", "X holds every position with V = 1: the mask needs no earlier one",
        {.fates = fates(3, {0})}, all_positions_stream(1),
        text({"lost", "ok M=1 I=1", "ok M=1 I=1"}));
    add(cases, "resync", "the same without the vector: the mask alone", {.fates = fates(3, {0})},
        all_positions_stream(0), text({"lost", "ok M=1 I=-", "ok M=1 I=-"}));
    add(cases, "resync", "V_8 = 8 after seven losses", {.fates = fates(10, {1, 2, 3, 4, 5, 6, 7})},
        constant_stream(),
        text({"ok M=0 I=0", "lost", "lost", "lost", "lost", "lost", "lost", "lost", "ok M=0 I=0",
              "ok M=0 I=0"}));
    Builder early(1, fill(0));
    early.cycle(params(1, 0, 1, 1), same());
    early.cycle(params(1, 0, 1, 1), same());
    add(cases, "resync", "R_0 = 1: V_0 = 1 is above t", {}, early.bytes(),
        text({"ok M=0 I=0", "ok M=0 I=0"}));
}

/// F = 1, M_0 = '0', I_t = '1' for all t, R_t = 0: the mask never changes, V_t = min(t, 15) and
/// X_t = 0. o_0 has both flags, o_18 the uncompressed flag, o_20 the send mask flag. Nothing
/// changes in the 16 output vectors before o_17 and o_18, so a long gap can lie before either.
Bytes gap_stream() {
    Builder stream(1, fill(0));
    stream.cycle(params(0, 0, 1, 1), flips({0}));
    for (unsigned t = 1; t < 21; ++t) {
        stream.cycle(params(0, 0, t == 20 ? 1U : 0U, t == 18 ? 1U : 0U), same());
    }
    return stream.bytes();
}

/// Loss counts near the largest one while F is unknown, so that what is kept stays across them.
/// The decoder is given o_16 to o_20. o_18 brings F and I_18. o_20 brings the mask, which
/// travels back over o_19 (X_20 = 0) to o_18 and stops where output vectors are missing. The
/// only earlier vector that can be obtained is I_19, 1 before o_20: o_18 gives the vector that
/// o_19 starts from. How far the older kept ones lie before o_20 does not change that.
void add_gaps(gen124::Cases &cases) {
    const std::vector<Fate> start(16, Fate::Lost);
    const std::string expected = text(
        {"lost", "lost", "lost",       "lost",       "lost",       "lost",       "lost",
         "lost", "lost", "lost",       "lost",       "lost",       "lost",       "lost",
         "lost", "lost", "ok M=- I=-", "ok M=- I=-", "ok M=- I=1", "ok M=- I=-", "ok M=0 I=1 1:1"});
    // o_16 lies 2^32 + 2 before o_20, and o_17, told as 2^32 - 2 missing, 3 before it.
    add(cases, "gaps",
        "2^32 - 2 lost before o17, F unknown: I_19 comes back 1 behind",
        {.learn_length = true,
         .fates = start,
         .gaps = {format::Gap{.index = 17, .count = 0xFFFFFFFEU}}},
        gap_stream(), expected);
    // The largest count that can be told, just before the output vector that brings F: o_16 and
    // o_17 lie more than 2^32 - 1 before every later one, where nothing may be delivered.
    add(cases, "gaps",
        "2^32 - 1 lost before the o18 that brings F: nothing comes from before them",
        {.learn_length = true,
         .fates = start,
         .gaps = {format::Gap{.index = 18, .count = 0xFFFFFFFFU}}},
        gap_stream(), expected);
}

/// Units that are not what was sent. In the first four the data that arrives is untouched; in
/// the last one a bit is inverted, which no check can see.
void add_units(gen124::Cases &cases) {
    // Op 1: bits added at the end; 3: the first of them '1'. Op 0: a bit inverted.
    add(cases, "units", "o3 with seven zeros after it is filled, not wrong",
        {.fates = fates(4, {0}), .changes = {Change{.index = 3, .op = 1, .amount = 6}}},
        travel_stream(), text({"lost", "ok M=- I=0", "ok M=- I=-", "ok M=1 I=0 1:1"}));
    add(cases, "units", "o3 with eight zeros after it is refused",
        {.fates = fates(4, {0}), .changes = {Change{.index = 3, .op = 1, .amount = 7}}},
        travel_stream(), text({"lost", "ok M=- I=0", "ok M=- I=-", "invalid"}));
    add(cases, "units", "o3 with a '1' after it is refused",
        {.fates = fates(4, {0}), .changes = {Change{.index = 3, .op = 3, .amount = 0}}},
        travel_stream(), text({"lost", "ok M=- I=0", "ok M=- I=-", "invalid"}));
    add(cases, "units", "o2 with a '1' after it: seen only with its mask, then not used",
        {.fates = fates(4, {0}), .changes = {Change{.index = 2, .op = 3, .amount = 0}}},
        travel_stream(), text({"lost", "ok M=- I=0", "ok M=- I=-", "ok M=1 I=0"}));
    std::vector<Fate> cut = fates(4, {0});
    cut[2] = Fate::Damaged;
    add(cases, "units", "o2 without its last bit: seen only with its mask, then not used",
        {.fates = cut}, travel_stream(), text({"lost", "ok M=- I=0", "ok M=- I=-", "ok M=1 I=0"}));
    // o_2 is 10 0010 1 1: its last bit is the bit of I_2.
    add(cases, "units", "a bit of u2 inverted: a wrong I_2 comes back and nothing shows it",
        {.fates = fates(4, {0}), .changes = {Change{.index = 2, .op = 0, .amount = 7}}},
        travel_stream(), text({"lost", "ok M=- I=0", "ok M=- I=-", "ok M=1 I=0 1:0"}));
}

/// Units filled to octets with one octet too many, which the library sees as well.
void add_long_octets(gen124::Cases &cases) {
    add(cases, "units", "o3 filled to octets and one octet of zeros more is refused",
        {.octets = true,
         .fates = fates(4, {0}),
         .changes = {Change{.index = 3, .op = 1, .amount = 7}}},
        travel_stream(), text({"lost", "ok M=- I=0", "ok M=- I=-", "invalid"}));
}

/// @return fates with bursts of losses of many lengths, now and then an unknown count or a unit
///         without its last bit.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a count and a seed
std::vector<Fate> bursts(std::size_t count, std::uint32_t seed) {
    std::uint32_t state = seed;
    const auto next = [&state] {
        state = state * 1664525U + 1013904223U; // a linear congruential generator
        return state >> 8U;
    };
    std::vector<Fate> out;
    while (out.size() < count) {
        const std::uint32_t arrive = 1 + next() % 8;
        for (std::uint32_t i = 0; i < arrive; ++i) {
            const std::uint32_t kind = next() % 32;
            out.push_back(kind == 0   ? Fate::CountUnknown
                          : kind == 1 ? Fate::Damaged
                                      : Fate::Received);
        }
        const std::uint32_t gap = next() % 4 == 0 ? 1 + next() % 18 : 1 + next() % 3;
        for (std::uint32_t i = 0; i < gap; ++i) {
            out.push_back(Fate::Lost);
        }
    }
    out.resize(count);
    return out;
}

/// Runs of streams with rare changes through losses, with F given and learned, with room for all
/// output vectors, for a few and for none.
void add_patterns(gen124::Cases &cases) {
    constexpr std::size_t kCycles = 160;
    for (const std::uint32_t length : {1U, 2U, 8U, 33U, 96U, 700U}) {
        for (const std::uint32_t seed : {1U, 2U, 3U, 4U, 5U, 6U}) {
            constexpr std::uint32_t kRecords[] = {255, 255, 255, 3, 1, 0};
            const Setup setup{.learn_length = seed % 2 == 0,
                              .octets = seed % 3 == 0,
                              .records = kRecords[seed - 1],
                              .fates = bursts(kCycles, seed * 7919 + length)};
            cases.add(
                kRecovery, "patterns",
                "F = " + gen::num(length) + ", bursts of losses, seed " + gen::num(seed),
                format::build(setup, gen124::sparse_stream(length, kCycles, seed * 101 + length)));
        }
    }
    // A late start: the first twenty output vectors are lost.
    for (const std::uint32_t seed : {1U, 2U, 3U, 4U}) {
        const std::vector<Fate> late(20 + seed, Fate::Lost);
        cases.add(kRecovery, "patterns", "a start after " + gen::num(late.size()) + " losses",
                  format::build({.learn_length = true, .fates = late},
                                gen124::sparse_stream(24, kCycles, seed * 977)));
    }
    // Corrupted units among losses.
    for (const std::uint32_t seed : {1U, 2U, 3U, 4U, 5U, 6U}) {
        std::vector<Change> changes;
        changes.reserve(12);
        for (unsigned i = 0; i < 12; ++i) {
            changes.push_back(Change{.index = (seed * 13 + i * 11) % static_cast<unsigned>(kCycles),
                                     .op = 4 * (i % 3) + (i % 5 == 4 ? 3U : 0U),
                                     .amount = (seed * 37 + i * 53) % 256});
        }
        cases.add(
            kRecovery, "corrupted", "inverted bits among losses, seed " + gen::num(seed),
            format::build({.learn_length = seed % 2 == 0,
                           .fates = bursts(kCycles, seed * 131),
                           .changes = changes},
                          gen124::sparse_stream(seed % 2 == 0 ? 40U : 3U, kCycles, seed * 311)));
    }
}

} // namespace

int main(int argc, char **argv) {
    gen124::Cases cases;
    add_travel(cases);
    add_turns(cases);
    add_late_starts(cases);
    add_gaps(cases);
    add_units(cases);
    add_long_octets(cases);
    add_patterns(cases);
    const gen124::Module module{.title = "Hand-made vectors of the recovering decoder",
                                .program = "ccsds124x0b1_gen_recovery_samples",
                                .harnesses = {kRecovery}};
    return gen124::run_generator_with_expected(module, cases, argc, argv);
}
