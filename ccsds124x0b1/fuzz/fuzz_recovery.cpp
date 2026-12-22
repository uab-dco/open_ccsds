// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: decompression with backward decoding when output vectors are lost, come late, are cut
// short, or are corrupted. Input format: format_recovery.hpp. The loss counts given to the
// decoder are true, except where the fate table makes them unknown, or where they are above
// 2^32 - 1, which only long gaps reach. The oracle for what is delivered is the input of the
// compressor.
//
// What can be obtained is stated here apart from the code of the decoder, and without any of its
// means: no buffer, nothing is ever forgotten, and everything is worked out afresh from all that
// has arrived. V_t and X_t come from equations 14 and 16 of the reference model
// (reference_model.hpp) applied to the masks of the compressor. An output vector is usable when
// it arrived whole. Long gaps change neither V_t nor X_t of the others (format_recovery.hpp),
// and "between", "o_(t+1)" and "before" below count their output vectors too. At the time of an
// arrival, over all output vectors up to it:
//   F is known when it was given, or a usable one has r = 1;
//   the mask of a usable o_t is known, F being known, when
//     f_t = 1; or V_t > 0 and X_t has a '1' at every position; or
//     no more than V_t output vectors lie between o_t and the last usable one before it whose
//     mask is known, with no unknown loss count in between; or
//     o_(t+1) is usable, its mask is known, its loss count was not unknown, and V_(t+1) = 0 or
//     X_(t+1) = 0 (backwards);
//   until nothing more follows;
//   then the vector of a usable o_t is known when r_t = 1, or its mask is known and no more than
//     V_t output vectors lie between o_t and the last usable one before it whose vector is
//     known, with no unknown loss count in between.
//
// Properties, with no corrupted unit:
//   - safety: every vector delivered, with its output vector or later, is the input vector of the
//     compressor at that time, and its output vector arrived; every mask equals the compressor's;
//   - no input vector is delivered twice.
// Also when no unit was made longer:
//   - a unit that arrives whole is not refused;
//   - with room for every output vector, what has been delivered after each arrival is exactly
//     what the statement above says is known then; with less room, a part of it;
//   - whatever a forward decoder without the history (PlainDecoder of core/decoder.hpp) delivers
//     is delivered too, and with room for no output vector the two give the same for every output
//     vector that arrives whole;
//   - the forward decompressor (Decoder), which also holds output vectors against earlier ones,
//     refuses none of them, and gives what the one without the history gives.
// When every unit is a whole number of octets, the library (ccsds124.hpp, RecoveringDecompressor)
// gives, from the octets, what the core gives from the bits.
//
// With a corrupted unit, which no check can be sure to see: the properties above hold for
// everything delivered before it arrives; after that only that nothing is delivered twice and
// that no memory is misused (the sanitizers).
//
// @req 3.3 5.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds124x0b1/ccsds124.hpp>
#include <ccsds124x0b1/core/decoder.hpp>
#include <devtool/fuzz.hpp>

#include "decoder_run.hpp"
#include "format_recovery.hpp"
#include "output_recovery.hpp"
#include "reference_model.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace {

using ccsds124::Status;
using inputfmt::recovery::Fate;
using testing124::RecoveryArrival;
using testing124::RecoveryRun;
using testing124::require;

/// What the statement above needs to know about one output vector.
struct Facts {
    bool usable = false;       ///< it arrived whole
    bool break_before = false; ///< its loss count was unknown
    std::uint64_t time = 0;    ///< t, long gaps counted
    bool send_mask = false;    ///< f_t
    bool uncompressed = false; ///< r_t
    std::size_t level = 0;     ///< V_t
    bool all_changed = false;  ///< X_t has a '1' at every position
    bool none_changed = false; ///< X_t = 0
};

std::vector<Facts> facts_of(const RecoveryRun &run) {
    std::vector<Facts> facts;
    ccsds124ref::History mask;
    ccsds124ref::History change;
    for (std::size_t t = 0; t < run.sent.size(); ++t) {
        const inputfmt::encoder::Params &params = run.compressor.cycles[run.sent[t].cycle].params;
        mask.push_back(run.sent[t].mask);
        change.push_back(ccsds124ref::change_vector(static_cast<int>(t), mask));
        const int robustness = static_cast<int>(params.robustness);
        const ccsds124ref::Vector x =
            ccsds124ref::x_vector(static_cast<int>(t), robustness, change);
        Facts one;
        one.usable =
            run.arrivals[t].fate == Fate::Received || run.arrivals[t].fate == Fate::CountUnknown;
        one.break_before = run.arrivals[t].fate != Fate::Lost && !run.arrivals[t].loss.known;
        one.time = run.arrivals[t].time;
        one.send_mask = params.send_mask;
        one.uncompressed = params.uncompressed;
        one.level = static_cast<std::size_t>(
            ccsds124ref::effective_robustness(static_cast<int>(t), robustness, change));
        one.all_changed = std::ranges::all_of(x, [](bool bit) { return bit; });
        one.none_changed = std::ranges::none_of(x, [](bool bit) { return bit; });
        facts.push_back(one);
    }
    return facts;
}

/// Marks, from the first output vector on, those that the forward conditions give.
///
/// @param[in] facts the facts.
/// @param[in] end the output vectors considered.
/// @param[in,out] known one flag for each of them.
/// @param[in] possible whether the condition on the last known one may be used for t.
/// @param[in] whole whether t is known with no earlier one.
/// @return whether a flag was set.
template <typename Possible, typename Whole>
bool forwards(const std::vector<Facts> &facts, std::size_t end, std::vector<bool> &known,
              const Possible &possible, const Whole &whole) {
    bool more = false;
    std::optional<std::size_t> last;
    for (std::size_t t = 0; t < end; ++t) {
        const Facts &one = facts[t];
        if (one.break_before) {
            last.reset();
        }
        if (!one.usable) {
            continue;
        }
        const bool recent = last.has_value() && one.time - facts[*last].time - 1 <= one.level;
        if (!known[t] && (whole(t) || (possible(t) && recent))) {
            known[t] = true;
            more = true;
        }
        if (known[t]) {
            last = t;
        }
    }
    return more;
}

/// @return one flag for each of the first `end` output vectors: its input vector is known.
std::vector<bool> known_vectors(const std::vector<Facts> &facts, std::size_t end,
                                bool length_given) {
    const bool length_known =
        length_given || std::any_of(facts.begin(), facts.begin() + static_cast<std::ptrdiff_t>(end),
                                    [](const Facts &f) { return f.usable && f.uncompressed; });
    std::vector<bool> mask(end, false);
    bool more = length_known;
    while (more) {
        more = forwards(
            facts, end, mask, [](std::size_t) { return true; },
            [&facts](std::size_t t) {
                return facts[t].send_mask || (facts[t].level > 0 && facts[t].all_changed);
            });
        for (std::size_t next = end; next > 1; --next) {
            const std::size_t t = next - 2;
            const Facts &later = facts[t + 1];
            const bool next_one = later.time == facts[t].time + 1;
            const bool passes = next_one && later.usable && mask[t + 1] && !later.break_before &&
                                (later.level == 0 || later.none_changed);
            if (!mask[t] && facts[t].usable && passes) {
                mask[t] = true;
                more = true;
            }
        }
    }
    std::vector<bool> vector(end, false);
    static_cast<void>(forwards(
        facts, end, vector, [&mask](std::size_t t) { return mask[t]; },
        [&facts](std::size_t t) { return facts[t].uncompressed; }));
    return vector;
}

/// Safety, and that nothing comes twice.
///
/// @return after each arrival, the output vectors whose input vector has been delivered.
std::vector<std::vector<bool>> check_deliveries(const RecoveryRun &run) {
    std::vector<std::vector<bool>> after;
    std::vector<bool> delivered(run.sent.size(), false);
    bool trusted = true; // no corrupted unit has arrived
    for (std::size_t t = 0; t < run.sent.size(); ++t) {
        const RecoveryArrival &arrival = run.arrivals[t];
        trusted = trusted && !arrival.corrupted;
        const auto deliver = [&](std::size_t at, const std::string &vector) {
            require(!delivered[at]);
            delivered[at] = true;
            if (trusted) {
                require(run.arrivals[at].fate != Fate::Lost);
                require(vector == inputfmt::vector_spec::to_text(
                                      run.compressor.cycles[run.sent[at].cycle].input));
            }
        };
        if (arrival.fate != Fate::Lost) {
            for (const testing124::Earlier &found : arrival.earlier) {
                require(found.back <= arrival.time);
                // The output vector of time t - back; one in a long gap did not arrive.
                const std::uint64_t time = arrival.time - found.back;
                std::size_t at = t;
                while (at != 0U && run.arrivals[at].time > time) {
                    --at;
                }
                require(run.arrivals[at].time == time);
                deliver(at, found.vector);
            }
            if (arrival.decoded.result.vector_delivered) {
                deliver(t, arrival.decoded.vector);
            }
            require(!trusted || !arrival.decoded.result.mask_synchronized ||
                    arrival.decoded.mask == inputfmt::vector_spec::to_text(run.sent[t].mask));
        }
        after.push_back(delivered);
    }
    return after;
}

/// Neither too little nor, with less room, anything that the statement does not give.
void check_recovery(const RecoveryRun &run, const std::vector<std::vector<bool>> &after) {
    const std::vector<Facts> facts = facts_of(run);
    const bool room = run.in.records >= run.sent.size();
    // The statement is worked out afresh after each arrival, which takes quadratic time.
    for (std::size_t t = 0; t < run.sent.size(); ++t) {
        const std::vector<bool> known = known_vectors(facts, t + 1, !run.in.learn_length);
        for (std::size_t at = 0; at <= t; ++at) {
            require(room ? after[t][at] == known[at] : !after[t][at] || known[at]);
        }
        const RecoveryArrival &arrival = run.arrivals[t];
        require(arrival.fate == Fate::Lost || arrival.fate == Fate::Damaged ||
                arrival.decoded.status == Status::Ok);
    }
}

/// Against decoders that only decode forwards: the one without the history, which the recovering
/// decoder is built on, and the decompressor with it, which on a stream of a compressor must do
/// the same.
void check_forward(const RecoveryRun &run, const std::vector<std::vector<bool>> &after) {
    const std::uint32_t length = run.compressor.length;
    testing124::PlainDecoderRun forward(run.in.learn_length ? 0U : length, length);
    testing124::DecoderRun strict(run.in.learn_length ? 0U : length, length);
    std::uint64_t lost = 0;
    for (std::size_t t = 0; t < run.sent.size(); ++t) {
        const RecoveryArrival &arrival = run.arrivals[t];
        lost += arrival.long_gap;
        if (arrival.fate == Fate::Lost) {
            ++lost;
            continue;
        }
        if (arrival.fate == Fate::Damaged) {
            // The recovering decoder was given it and must not have used it. For the forward
            // decoder here it is one that is missing.
            require(!arrival.decoded.result.vector_delivered);
            ++lost;
            continue;
        }
        const ccsds124::LossCount loss =
            arrival.loss.known ? testing124::told_count(lost) : arrival.loss;
        const testing124::Decoded plain = forward.decode(run.sent[t].bits, loss);
        const testing124::Decoded checked = strict.decode(run.sent[t].bits, loss);
        lost = 0;
        require(plain.status == Status::Ok);
        require(checked.status == Status::Ok);
        require(checked.mask == plain.mask && checked.vector == plain.vector);
        require(!plain.result.vector_delivered || after[t][t]);
        if (run.in.records == 0U) {
            require(arrival.decoded.result.vector_delivered == plain.result.vector_delivered);
            require(arrival.decoded.result.mask_synchronized == plain.result.mask_synchronized);
            require(arrival.earlier.empty());
        }
    }
}

/// @return the octets that hold the F bits of a vector given as text.
std::vector<std::uint8_t> octets_of_text(const std::string &text) {
    std::vector<std::uint8_t> octets((text.size() + 7U) / 8U, 0U);
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '1') {
            octets[i / 8U] = static_cast<std::uint8_t>(octets[i / 8U] | (0x80U >> (i % 8U)));
        }
    }
    return octets;
}

ccsds124::Error library_error(Status status) {
    if (status == Status::TruncatedData) {
        return ccsds124::Error::TruncatedData;
    }
    return status == Status::InsufficientMemory ? ccsds124::Error::InsufficientMemory
                                                : ccsds124::Error::InvalidCodedData;
}

/// Starts that the two recovering decoders must refuse, whatever the input: an F above 2^16 - 1,
/// too many records, and memory with one part that is one word too short, each part in turn.
///
/// @param[in] length F of the run, 1 to 65535.
void check_refused_starts(std::uint32_t length) {
    constexpr std::uint32_t kRecords = 1;
    static std::vector<ccsds124::KeptOutputVector> too_many(ccsds124::kMaxKeptOutputVectors + 1U);
    std::vector<ccsds124::KeptOutputVector> records(kRecords);
    testing124::Words block(ccsds124::recovering_memory_words(length, kRecords),
                            testing124::kGarbageWord);
    const ccsds124::RecoveringMemory whole = ccsds124::make_recovering_memory(
        testing124::view(block), length, {records.data(), records.size()});
    ccsds124::RecoveringDecoder core;
    require(core.init(65536U, whole) == Status::InvalidParameter);
    ccsds124::RecoveringMemory many = whole;
    many.records = {too_many.data(), too_many.size()};
    require(core.init(length, many) == Status::InvalidParameter);
    constexpr std::array kParts{&ccsds124::RecoveringMemory::mask,
                                &ccsds124::RecoveringMemory::prior,
                                &ccsds124::RecoveringMemory::bits};
    for (const auto part : kParts) {
        ccsds124::RecoveringMemory memory = whole;
        memory.*part = ccsds124::subview(memory.*part, 0U, (memory.*part).size() - 1U);
        require(core.init(length, memory) == Status::InsufficientMemory);
    }
    for (const bool past : {false, true}) {
        ccsds124::RecoveringMemory memory = whole;
        ccsds124::PlainDecoderMemory &decoder = past ? memory.past : memory.current;
        decoder.mask = ccsds124::subview(decoder.mask, 0U, decoder.mask.size() - 1U);
        require(core.init(length, memory) == Status::InsufficientMemory);
    }

    // With F unknown, the two decoders must accept the same lengths: here one of them has memory
    // for 32 and the other for 64.
    testing124::Words wide(ccsds124::recovering_memory_words(64U, kRecords),
                           testing124::kGarbageWord);
    ccsds124::RecoveringMemory uneven = ccsds124::make_recovering_memory(
        testing124::view(wide), 64U, {records.data(), records.size()});
    uneven.past.mask = ccsds124::subview(uneven.past.mask, 0U, 1U);
    require(core.init(0U, uneven) == Status::InsufficientMemory);

    std::vector<std::uint32_t> words(
        ccsds124::recovering_decompressor_memory_words(length, kRecords));
    ccsds124::RecoveringDecompressor library;
    const auto refused = [&library](std::span<std::uint32_t> memory,
                                    std::span<ccsds124::KeptOutputVector> kept, std::uint32_t f,
                                    ccsds124::Error error) {
        const auto result = library.init(memory, kept, f);
        require(!result.has_value() && result.error() == error);
    };
    refused(words, records, 65536U, ccsds124::Error::InvalidParameter);
    refused(words, too_many, length, ccsds124::Error::InvalidParameter);
    refused(std::span(words).first(words.size() - 1U), records, length,
            ccsds124::Error::InsufficientMemory);
    // With F unknown, memory too small for the smallest length.
    refused(
        std::span(words).first(ccsds124::recovering_decompressor_memory_words(1U, kRecords) - 1U),
        records, 0U, ccsds124::Error::InsufficientMemory);
    require(library.capacity() == 0U && library.vector_length() == 0U);
}

/// The library against what the core gave, for a run whose units are whole octets.
void check_library(const RecoveryRun &run) {
    const bool octets = std::ranges::all_of(
        run.arrivals, [](const RecoveryArrival &a) { return a.unit.size() % 8U == 0U; });
    if (!octets || run.sent.empty()) {
        return;
    }
    const std::uint32_t length = run.compressor.length;
    std::vector<std::uint32_t> memory(
        ccsds124::recovering_decompressor_memory_words(length, run.in.records),
        testing124::kGarbageWord);
    std::vector<ccsds124::KeptOutputVector> records(run.in.records);
    ccsds124::RecoveringDecompressor decompressor;
    require(decompressor.init(memory, records, run.in.learn_length ? 0U : length).has_value());
    // Memory sized for F holds, for a decompressor that has to learn it, what its words hold.
    require(decompressor.capacity() >= length);
    require(decompressor.capacity() == length ||
            decompressor.capacity() == ccsds124::internal::held_length(length));
    for (const RecoveryArrival &arrival : run.arrivals) {
        if (arrival.fate == Fate::Lost) {
            continue;
        }
        const std::vector<std::uint8_t> unit = testing124::pack_bits(arrival.unit);
        std::vector<std::uint8_t> vector(decompressor.output_bytes(), 0xEEU);
        std::size_t next = 0;
        const auto earlier = [&](std::uint32_t back, std::span<const std::uint8_t> found) {
            require(next < arrival.earlier.size());
            require(back == arrival.earlier[next].back);
            require(std::ranges::equal(found, octets_of_text(arrival.earlier[next].vector)));
            ++next;
        };
        // An output that is too small is refused before anything changes: what follows shows it.
        const auto small = decompressor.decompress(
            unit, arrival.loss, std::span(vector).first(vector.size() - 1U), earlier);
        require(!small.has_value() && small.error() == ccsds124::Error::OutputOverflow);
        require(next == 0U);
        const auto result = decompressor.decompress(unit, arrival.loss, vector, earlier);
        require(next == arrival.earlier.size());
        if (arrival.decoded.status != Status::Ok) {
            require(!result.has_value() && result.error() == library_error(arrival.decoded.status));
            continue;
        }
        require(result.has_value());
        require((*result).vector_delivered == arrival.decoded.result.vector_delivered);
        require((*result).mask_synchronized == arrival.decoded.result.mask_synchronized);
        if ((*result).vector_delivered) {
            const std::vector<std::uint8_t> expected = octets_of_text(arrival.decoded.vector);
            require(std::equal(expected.begin(), expected.end(), vector.begin()));
        }
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const RecoveryRun run = testing124::recovery_run(input);
    static_cast<void>(testing124::recovery_text(run));
    require(run.arrivals.size() == run.sent.size());
    if (!run.compressor.length_allowed()) {
        return 0; // there is no stream
    }
    check_refused_starts(run.compressor.length);
    const std::vector<std::vector<bool>> after = check_deliveries(run);
    check_library(run);
    const bool as_sent = std::ranges::none_of(
        run.arrivals, [](const RecoveryArrival &a) { return a.corrupted || a.longer; });
    if (as_sent) {
        check_recovery(run, after);
        check_forward(run, after);
    }
    return 0;
}
