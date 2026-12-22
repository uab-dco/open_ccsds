// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The run and the text output of fuzz_recovery. The harness checks properties on what happened;
// main/check_expected.cpp compares the text with the files under sample/out/. Vectors are written
// bit F-1 first. Test code, not library code.
//
//   "init refused" for a refused F; else one line per output vector: "lost", or the status
//   ("ok", "truncated", "invalid", "memory") and, after "ok", "M=<mask or ->" and
//   "I=<vector or ->", and then one "<back>:<vector>" for each earlier input vector that was
//   delivered while this one was decoded, in the order of delivery.
#ifndef CCSDS124X0B1_FUZZ_OUTPUT_RECOVERY_HPP
#define CCSDS124X0B1_FUZZ_OUTPUT_RECOVERY_HPP

#include <ccsds124x0b1/core/recovering_decoder.hpp>

#include "core_vectors.hpp"
#include "decoder_run.hpp"
#include "format_recovery.hpp"
#include "output_decoder.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace testing124 {

/// An earlier input vector, as it was delivered.
struct Earlier {
    std::uint32_t back = 0;
    std::string vector;
};

/// A recovering decoder with its memory, exactly as large as needed and full of garbage.
class RecoveringRun {
  public:
    /// @param[in] length F given to the decoder, or 0 for it to learn F.
    /// @param[in] largest the vector length that the memory is sized for, at least `length`.
    /// @param[in] records the output vectors that can be kept.
    RecoveringRun(std::uint32_t length, std::uint32_t largest, std::uint32_t records)
        : block_(ccsds124::recovering_memory_words(largest, records), kGarbageWord),
          records_(records, ccsds124::KeptOutputVector{.unit_bits = kGarbageWord,
                                                       .lost_before = kGarbageWord,
                                                       .delivered = true}) {
        require(length <= largest);
        const ccsds124::RecoveringMemory memory = ccsds124::make_recovering_memory(
            view(block_), largest, {records_.data(), records_.size()});
        require(decoder_.init(length, memory) == ccsds124::Status::Ok);
    }

    RecoveringRun(const RecoveringRun &) = delete;
    RecoveringRun &operator=(const RecoveringRun &) = delete;
    RecoveringRun(RecoveringRun &&) = delete;
    RecoveringRun &operator=(RecoveringRun &&) = delete;
    ~RecoveringRun() = default;

    /// Decodes one unit.
    ///
    /// @param[in] unit its bits as text.
    /// @param[in] loss the output vectors missing before it.
    /// @param[out] earlier the earlier input vectors that were delivered.
    /// @return what the decoder gave for the unit; the properties that every call must have are
    ///         checked.
    [[nodiscard]] Decoded decode(std::string_view unit, const ccsds124::LossCount &loss,
                                 std::vector<Earlier> &earlier) {
        const std::vector<std::uint8_t> bytes = pack_bits(unit);
        const SimpleBitSource source(bytes, unit.size());
        const std::uint32_t known_before = decoder_.vector_length();
        earlier.clear();
        Decoded out;
        out.status = decoder_.decode(
            source, static_cast<std::uint32_t>(unit.size()), loss, out.result,
            [this, &earlier](const ccsds124::RecoveredVector &found) {
                require(found.back >= 1U);
                require(earlier.empty() || found.back < earlier.back().back); // oldest first
                earlier.push_back(
                    Earlier{.back = found.back,
                            .vector = vector_text(found.vector, decoder_.vector_length())});
            });
        require(source.bit_count() == 0U); // the unit is only copied
        require(out.result.effective_robustness <= ccsds124::kMaxEffectiveRobustness);
        require(known_before == 0U || decoder_.vector_length() == known_before);
        require(decoder_.kept() <= records_.size());
        if (out.status != ccsds124::Status::Ok) {
            require(!out.result.mask_synchronized && !out.result.vector_delivered);
        }
        if (out.result.mask_synchronized) {
            require(decoder_.kept() == 0U); // nothing is kept once the mask is known
            out.mask = vector_text(decoder_.mask(), decoder_.vector_length());
        }
        if (out.result.vector_delivered) {
            out.vector = vector_text(decoder_.vector(), decoder_.vector_length());
        }
        return out;
    }

  private:
    Words block_;
    std::vector<ccsds124::KeptOutputVector> records_;
    ccsds124::RecoveringDecoder decoder_;
};

/// One output vector on its way through fuzz_recovery.
struct RecoveryArrival {
    inputfmt::recovery::Fate fate = inputfmt::recovery::Fate::Received;
    bool corrupted = false;       ///< a bit of its unit was inverted
    bool longer = false;          ///< bits were added to its unit
    std::uint64_t time = 0;       ///< t: its index and the long gaps up to it
    std::uint64_t long_gap = 0;   ///< output vectors just before it that no index counts
    std::string unit;             ///< what the decoder was given; empty for a lost one
    ccsds124::LossCount loss;     ///< what the decoder was told
    Decoded decoded;              ///< what the decoder gave; untouched for a lost one
    std::vector<Earlier> earlier; ///< the earlier input vectors that came with it
};

/// A run of fuzz_recovery.
struct RecoveryRun {
    inputfmt::recovery::Input in;          ///< the parsed input
    inputfmt::encoder::Input compressor;   ///< the run of the compressor
    std::vector<Sent> sent;                ///< its output vectors
    std::vector<RecoveryArrival> arrivals; ///< one for each of them
};

/// @param[in] sent the output vectors of a run.
/// @param[in] compressor the run of the compressor.
/// @param[in] k an output vector, from 0.
/// @return whether lost output vectors can lie just before it with every other one unchanged: in
///         the 16 output vectors before it, the mask did not change and p_t was 0.
[[nodiscard]] inline bool takes_long_gap(const std::vector<Sent> &sent,
                                         const inputfmt::encoder::Input &compressor,
                                         std::size_t k) {
    constexpr std::size_t kHistory = 16;
    if (k <= kHistory) {
        return false;
    }
    for (std::size_t j = k - kHistory; j < k; ++j) {
        if (sent[j].mask != sent[j - 1U].mask || compressor.cycles[sent[j].cycle].params.new_mask) {
            return false;
        }
    }
    return true;
}

/// @param[in] loss the output vectors missing before a unit.
/// @return that number as the decoder can be told it: unknown when it does not fit.
[[nodiscard]] inline ccsds124::LossCount told_count(std::uint64_t loss) {
    if (loss > 0xFFFFFFFFU) {
        return ccsds124::LossCount{.known = false, .lost = 0U};
    }
    return lost_count(static_cast<std::uint32_t>(loss));
}

/// @param[in] data an input of fuzz_recovery; it must outlive the result.
/// @return the run; without sent vectors when F is refused.
[[nodiscard]] inline RecoveryRun recovery_run(std::span<const std::uint8_t> data) {
    namespace format = inputfmt::recovery;
    RecoveryRun run;
    run.in = format::parse(data);
    run.compressor = inputfmt::encoder::parse(run.in.run);
    if (!run.compressor.length_allowed()) {
        return run;
    }
    run.sent = compress_run(run.compressor);
    const std::uint32_t length = run.compressor.length;
    RecoveringRun decoder(run.in.learn_length ? 0U : length, length, run.in.records);
    std::uint64_t lost = 0;    // since the last unit that the decoder was given
    std::uint64_t skipped = 0; // in long gaps, from the start of the stream
    for (std::size_t k = 0; k < run.sent.size(); ++k) {
        RecoveryArrival arrival;
        arrival.fate = run.in.fate(k);
        for (const format::Gap &gap : run.in.gaps) {
            if (gap.index == k && takes_long_gap(run.sent, run.compressor, k)) {
                arrival.long_gap += gap.count;
            }
        }
        skipped += arrival.long_gap;
        arrival.time = k + skipped;
        lost += arrival.long_gap;
        if (arrival.fate == format::Fate::Lost) {
            ++lost;
        } else {
            arrival.loss = told_count(lost);
            if (arrival.fate == format::Fate::CountUnknown) {
                arrival.loss = ccsds124::LossCount{.known = false, .lost = 0U};
            }
            arrival.unit = run.sent[k].bits;
            if (arrival.fate == format::Fate::Damaged) {
                arrival.unit.pop_back();
            }
            // Filling a unit that lost its last bit would put a '0' in its place, which is a
            // changed unit and not a short one.
            if (run.in.octets && arrival.fate != format::Fate::Damaged) {
                arrival.unit.append((8U - arrival.unit.size() % 8U) % 8U, '0');
            }
            for (const format::Change &change : run.in.changes) {
                if (change.index == k) {
                    // Bits added to a unit that lost its last bit stand where that bit was,
                    // so what the decoder gets is a changed unit.
                    arrival.corrupted = arrival.corrupted || change.inverts() ||
                                        arrival.fate == format::Fate::Damaged;
                    arrival.longer = arrival.longer || !change.inverts();
                    change.apply(arrival.unit);
                }
            }
            arrival.decoded = decoder.decode(arrival.unit, arrival.loss, arrival.earlier);
            lost = 0;
        }
        run.arrivals.push_back(std::move(arrival));
    }
    return run;
}

/// @param[in] run a run of fuzz_recovery.
/// @return its text output.
[[nodiscard]] inline std::string recovery_text(const RecoveryRun &run) {
    if (!run.compressor.length_allowed()) {
        return "init refused\n";
    }
    std::string out;
    for (const RecoveryArrival &arrival : run.arrivals) {
        if (arrival.fate == inputfmt::recovery::Fate::Lost) {
            out += "lost\n";
            continue;
        }
        const Decoded &d = arrival.decoded;
        out += decode_status_name(d.status);
        if (d.status == ccsds124::Status::Ok) {
            out += " M=" + d.mask + " I=" + d.vector;
        }
        for (const Earlier &found : arrival.earlier) {
            out += " " + std::to_string(found.back) + ":" + found.vector;
        }
        out += "\n";
    }
    return out;
}

/// @param[in] data an input of fuzz_recovery.
/// @return the output of the harness.
[[nodiscard]] inline std::string recovery_output(std::span<const std::uint8_t> data) {
    return recovery_text(recovery_run(data));
}

} // namespace testing124

#endif // CCSDS124X0B1_FUZZ_OUTPUT_RECOVERY_HPP
