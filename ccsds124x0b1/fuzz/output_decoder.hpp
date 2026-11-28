// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The runs and the text outputs of the harnesses of the decoder. Each harness runs its input
// with the function here and checks properties on what happened; main/check_expected.cpp compares
// the text of the same run with the files under sample/out/. Vectors are written bit F-1 first.
// Test code, not library code.
//
//   fuzz_roundtrip  "init refused" for a refused F; else one line per cycle: "refused", or the
//                   vector that the decoder gave, or "-" without one.
//   fuzz_loss       "init refused"; else one line per output vector: "lost", or the status
//                   ("ok", "truncated", "invalid", "memory") and, after "ok", "M=<mask or ->"
//                   and "I=<vector or ->".
//   fuzz_decode     one line per output vector: the status, and after "ok" also
//                   "V=<V_t> bits=<bits consumed> M=<mask or -> I=<vector or ->".
#ifndef CCSDS124X0B1_FUZZ_OUTPUT_DECODER_HPP
#define CCSDS124X0B1_FUZZ_OUTPUT_DECODER_HPP

#include <ccsds124x0b1/core/decoder.hpp>

#include "decoder_run.hpp"
#include "format_decode.hpp"
#include "format_encoder.hpp"
#include "format_loss.hpp"
#include "output_encoder.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing124 {

/// One output vector of a run of the compressor, and the cycle that made it.
struct Sent {
    std::size_t cycle = 0;            ///< index in the cycles of the input, refused ones counted
    std::string bits;                 ///< o_t
    inputfmt::vector_spec::Bits mask; ///< M_t of the compressor
};

/// Runs the compressor on an input of fuzz_encoder.
///
/// @param[in] in the parsed input; its F must be allowed.
/// @return one entry for each cycle that was not refused.
[[nodiscard]] inline std::vector<Sent> compress_run(const inputfmt::encoder::Input &in) {
    EncoderRun encoder(in.length);
    require(encoder.init(in.initial_mask) == ccsds124::Status::Ok);
    std::vector<Sent> sent;
    for (std::size_t n = 0; n < in.cycles.size(); ++n) {
        std::string bits = encoder.step(in.cycles[n]);
        require((bits != "refused") == in.cycles[n].allowed);
        if (in.cycles[n].allowed) {
            sent.push_back(Sent{.cycle = n, .bits = std::move(bits), .mask = encoder.mask()});
        }
    }
    return sent;
}

/// @param[in] data an input of fuzz_roundtrip, which has the format of fuzz_encoder.
/// @return the output of the harness: a decoder that is given F gets every output vector.
[[nodiscard]] inline std::string roundtrip_output(std::span<const std::uint8_t> data) {
    const inputfmt::encoder::Input in = inputfmt::encoder::parse(data);
    if (!in.length_allowed()) {
        return "init refused\n";
    }
    const std::vector<Sent> sent = compress_run(in);
    DecoderRun decoder(in.length, in.length);
    std::string out;
    std::size_t next = 0;
    for (std::size_t n = 0; n < in.cycles.size(); ++n) {
        if (!in.cycles[n].allowed) {
            out += "refused\n";
            continue;
        }
        out += decoder.decode(sent[next].bits, lost_count(0)).vector + "\n";
        ++next;
    }
    return out;
}

/// One output vector on its way through fuzz_loss.
struct Arrival {
    inputfmt::loss::Fate fate = inputfmt::loss::Fate::Received;
    Decoded decoded; ///< what the decoder gave; untouched for a lost one
};

/// A run of fuzz_loss.
struct LossRun {
    inputfmt::encoder::Input in;   ///< the run of the compressor
    std::vector<Sent> sent;        ///< its output vectors
    std::vector<Arrival> arrivals; ///< one for each of them
};

/// @param[in] data an input of fuzz_loss.
/// @return the run; without sent vectors when F is refused.
[[nodiscard]] inline LossRun loss_run(std::span<const std::uint8_t> data) {
    namespace format = inputfmt::loss;
    const format::Input loss = format::parse(data);
    LossRun run;
    run.in = inputfmt::encoder::parse(loss.run);
    if (!run.in.length_allowed()) {
        return run;
    }
    run.sent = compress_run(run.in);
    DecoderRun decoder(loss.learn_length ? 0U : run.in.length, run.in.length);
    std::uint32_t lost = 0; // since the last output vector that the decoder was given
    for (std::size_t k = 0; k < run.sent.size(); ++k) {
        Arrival arrival;
        arrival.fate = loss.fate(k);
        if (arrival.fate == format::Fate::Lost) {
            ++lost;
        } else {
            ccsds124::LossCount count = lost_count(lost);
            if (arrival.fate == format::Fate::CountUnknown) {
                count = ccsds124::LossCount{.known = false, .lost = 0U};
            }
            std::string bits = run.sent[k].bits;
            if (arrival.fate == format::Fate::Damaged) {
                bits.pop_back();
            }
            arrival.decoded = decoder.decode(bits, count);
            lost = 0;
        }
        run.arrivals.push_back(std::move(arrival));
    }
    return run;
}

/// @param[in] run a run of fuzz_loss.
/// @return its text output.
[[nodiscard]] inline std::string loss_text(const LossRun &run) {
    if (!run.in.length_allowed()) {
        return "init refused\n";
    }
    std::string out;
    for (const Arrival &arrival : run.arrivals) {
        if (arrival.fate == inputfmt::loss::Fate::Lost) {
            out += "lost\n";
            continue;
        }
        const Decoded &d = arrival.decoded;
        out += decode_status_name(d.status);
        if (d.status == ccsds124::Status::Ok) {
            out += " M=" + d.mask + " I=" + d.vector;
        }
        out += "\n";
    }
    return out;
}

/// @param[in] data an input of fuzz_loss.
/// @return the output of the harness.
[[nodiscard]] inline std::string loss_output(std::span<const std::uint8_t> data) {
    return loss_text(loss_run(data));
}

/// @param[in] decoded what one call gave.
/// @return its line in the output of fuzz_decode, without the newline.
[[nodiscard]] inline std::string decode_line(const Decoded &decoded) {
    std::string line = decode_status_name(decoded.status);
    if (decoded.status == ccsds124::Status::Ok) {
        line += " V=" + std::to_string(decoded.result.effective_robustness) +
                " bits=" + std::to_string(decoded.result.bits_consumed) + " M=" + decoded.mask +
                " I=" + decoded.vector;
    }
    return line;
}

/// @param[in] record a record of fuzz_decode.
/// @return the loss count that goes with it.
[[nodiscard]] inline ccsds124::LossCount record_loss(const inputfmt::decode::Record &record) {
    return ccsds124::LossCount{.known = !record.count_unknown, .lost = record.lost};
}

/// @param[in] data an input of fuzz_decode.
/// @return the output of the harness.
[[nodiscard]] inline std::string decode_output(std::span<const std::uint8_t> data) {
    const inputfmt::decode::Input in = inputfmt::decode::parse(data);
    DecoderRun decoder(in.length, in.largest);
    std::string out;
    for (const inputfmt::decode::Record &record : in.records) {
        out += decode_line(decoder.decode(record.bits, record_loss(record))) + "\n";
    }
    return out;
}

} // namespace testing124

#endif // CCSDS124X0B1_FUZZ_OUTPUT_DECODER_HPP
