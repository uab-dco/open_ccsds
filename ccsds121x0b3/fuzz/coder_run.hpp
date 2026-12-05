// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Runs of the core coder and decoder for the harnesses of ccsds121x0b3, and the output functions
// of the three harnesses fuzz_encoder, fuzz_roundtrip and fuzz_decode. The outputs are text, so
// that expected outputs worked out by hand can be read and reviewed; the harnesses call them and
// check properties, and main/check_expected.cpp compares the same text with sample/out/. Test
// code, not library code.
//
//   fuzz_encoder    "invalid" for refused parameters; otherwise one line per coded data set:
//                   "<option> <bits>", the option named by the literal model and the bits those of
//                   the core. "mismatch" and the rest of the core's bits when the lengths of the
//                   literal model do not add up to the core's.
//   fuzz_roundtrip  "invalid", or "<N> samples <B> bits"
//   fuzz_decode     "invalid parameters", or one line per sample decoded and a last line
//                   "done <B> bits", "invalid" or "truncated"
#ifndef CCSDS121X0B3_FUZZ_CODER_RUN_HPP
#define CCSDS121X0B3_FUZZ_CODER_RUN_HPP

#include <ccsds121x0b3/core/block_decoder.hpp>
#include <ccsds121x0b3/core/block_encoder.hpp>

#include "format_decode.hpp"
#include "format_encoder.hpp"
#include "literal_encoder.hpp"
#include "output_support.hpp"
#include "reference/decoder.hpp"
#include "reference/encoder.hpp"
#include "simple_bit_stream.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing121 {

/// Codes a whole input with the core.
///
/// @param[in] params valid parameters.
/// @param[in] samples the input, a whole number of blocks.
/// @param[out] sink receives the coded data sets.
inline void core_encode(const ccsds121::Params &params, const std::vector<std::int64_t> &samples,
                        SimpleBitSink &sink) {
    ccsds121::BlockEncoder encoder;
    encoder.init(params);
    for (const std::int64_t x : samples) {
        encoder.push_sample(sink, x);
    }
    encoder.finish(sink);
}

/// What a run of the decoder gives.
struct Decoded {
    std::vector<std::int64_t> samples;
    ccsds121::Status status = ccsds121::Status::Ok;
    std::uint64_t bits = 0; ///< bits consumed, when the status is Ok
};

/// Decodes N samples with the core.
///
/// @param[in] params valid parameters.
/// @param[in] count N.
/// @param[in] bytes the stream.
/// @param[in] bits the number of bits of the stream.
/// @return the samples decoded before the first refusal, and how it ended.
[[nodiscard]] inline Decoded core_decode(const ccsds121::Params &params, std::uint64_t count,
                                         std::span<const std::uint8_t> bytes, std::size_t bits) {
    SimpleBitSource source(bytes, bits);
    ccsds121::BlockDecoder decoder;
    decoder.init(params, count);
    Decoded out;
    while (decoder.samples_left() != 0U) {
        std::int64_t x = 0;
        out.status = decoder.next_sample(source, x);
        if (out.status != ccsds121::Status::Ok) {
            return out;
        }
        out.samples.push_back(x);
    }
    out.bits = source.bit_count();
    return out;
}

/// @param[in] p valid parameters.
/// @return the same parameters for the independent reference model (fuzz/reference/).
[[nodiscard]] inline ref121::Params model_params(const ccsds121::Params &p) {
    ref121::Params m;
    m.n = p.resolution;
    m.j = p.block_size;
    m.r = p.reference_interval;
    m.is_signed = p.sense == ccsds121::Sense::Signed;
    m.restricted = p.restricted;
    m.pre = p.preprocessor == ccsds121::PreprocessorMode::Absent
                ? ref121::Preprocessor::Absent
                : (p.preprocessor == ccsds121::PreprocessorMode::Bypass
                       ? ref121::Preprocessor::Bypass
                       : ref121::Preprocessor::UnitDelay);
    return m;
}

/// The independent reference model codes the padded input to the same bits as the core, coded
/// data set by coded data set.
///
/// @param[in] p valid parameters.
/// @param[in] padded the input, a whole number of blocks, at least one.
/// @param[in] core_bits the bits that the core wrote, as text.
inline void check_encoder_against_model(const ccsds121::Params &p,
                                        const std::vector<std::int64_t> &padded,
                                        const std::string &core_bits) {
    const ref121::Encoded model = ref121::encode(model_params(p), padded);
    require(model.error.empty());
    require(model.bits == core_bits);
    const std::vector<literal121::Cds> literal = literal121::encode(p, padded);
    require(model.cds.size() == literal.size());
    for (std::size_t i = 0; i < literal.size(); ++i) {
        require(model.cds[i].bits == literal[i].bits);
    }
}

/// The independent reference model decodes the same bits as the core, to the same samples, using
/// the same bits, or both refuse.
///
/// @param[in] p valid parameters.
/// @param[in] sample_count N, the number of samples to decode, at least one.
/// @param[in] bytes the stream.
/// @param[in] bits the number of bits of the stream.
inline void check_decoder_against_model(const ccsds121::Params &p, std::size_t sample_count,
                                        std::span<const std::uint8_t> bytes, std::size_t bits) {
    const Decoded core = core_decode(p, sample_count, bytes, bits);
    const ref121::Decoded model =
        ref121::decode(model_params(p), bits_text(bytes, bits), sample_count);
    require((core.status == ccsds121::Status::Ok) == model.error.empty());
    if (core.status == ccsds121::Status::Ok) {
        require(core.samples == model.samples && core.bits == model.bits_used);
    }
}

/// @param[in] data an input of fuzz_encoder.
/// @return the output of the harness.
[[nodiscard]] inline std::string encoder_output(std::span<const std::uint8_t> data) {
    const inputfmt::encoder::Input in = inputfmt::encoder::parse(data);
    if (ccsds121::validate_params(in.params) != ccsds121::Status::Ok) {
        return "invalid\n";
    }
    const std::vector<std::int64_t> padded = literal121::pad(in.params, in.samples);
    SimpleBitSink sink;
    core_encode(in.params, padded, sink);
    const std::string stream = sink.text();
    std::string out;
    std::size_t at = 0;
    for (const literal121::Cds &cds : literal121::encode(in.params, padded)) {
        out += cds.option + " " + stream.substr(at, cds.bits.size()) + "\n";
        at += cds.bits.size();
    }
    if (at != stream.size()) {
        out += "mismatch " + stream.substr(at < stream.size() ? at : stream.size()) + "\n";
    }
    return out;
}

/// @param[in] data an input of fuzz_roundtrip.
/// @return the output of the harness.
[[nodiscard]] inline std::string roundtrip_output(std::span<const std::uint8_t> data) {
    const inputfmt::encoder::Input in = inputfmt::encoder::parse(data);
    if (ccsds121::validate_params(in.params) != ccsds121::Status::Ok) {
        return "invalid\n";
    }
    SimpleBitSink sink;
    core_encode(in.params, literal121::pad(in.params, in.samples), sink);
    return std::to_string(in.samples.size()) + " samples " + std::to_string(sink.bit_count()) +
           " bits\n";
}

/// @param[in] data an input of fuzz_decode.
/// @return the output of the harness.
[[nodiscard]] inline std::string decode_output(std::span<const std::uint8_t> data) {
    const inputfmt::decode::Input in = inputfmt::decode::parse(data);
    if (ccsds121::validate_params(in.params) != ccsds121::Status::Ok) {
        return "invalid parameters\n";
    }
    const Decoded decoded = core_decode(in.params, in.samples, in.bytes, in.bit_count());
    std::string out;
    for (const std::int64_t x : decoded.samples) {
        out += std::to_string(x) + "\n";
    }
    if (decoded.status == ccsds121::Status::Ok) {
        return out + "done " + std::to_string(decoded.bits) + " bits\n";
    }
    return out + refusal_name(decoded.status) + "\n";
}

} // namespace testing121

#endif // CCSDS121X0B3_FUZZ_CODER_RUN_HPP
