// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: decode first. The decoder (not in the Blue Book; Green Book 5.4 and the refusals of
// core/block_decoder.hpp) is given any bits. Input format: format_decode.hpp.
//
// Properties:
//   - it never fails otherwise than with a refusal: samples are in the range of the samples, no
//     more than N, and a refusal stops the decoder; the answer is the same when asked again;
//   - when it succeeds, what it consumed is a stream of its own: decoding only those bits gives the
//     same samples, one bit less is refused as truncated;
//   - when it succeeds, the samples code (with the padding of 2.2) to the very bits that were
//     consumed: the decoder accepts only what the encoder writes;
//   - the independent reference model (fuzz/reference/) decodes the same bits to the same samples
//     and the same number of bits, or refuses them too;
//   - refused parameters are refused.
//
// @req 5.2, G120 5.4
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds121x0b3/core/block_decoder.hpp>
#include <devtool/fuzz.hpp>

#include "coder_run.hpp"
#include "format_decode.hpp"
#include "format_encoder.hpp"
#include "literal_encoder.hpp"
#include "literal_primitives.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace {

using ccsds121::Status;
using testing121::require;
using testing121::SimpleBitSink;

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const inputfmt::decode::Input in = inputfmt::decode::parse(input);
    const std::string output = testing121::decode_output(input);
    const ccsds121::Params &p = in.params;
    if (!literal121::params_valid(p)) {
        require(output == "invalid parameters\n");
        return 0;
    }
    const testing121::Decoded decoded =
        testing121::core_decode(p, in.samples, in.bytes, in.bit_count());
    // The independent reference model decodes the same bits to the same samples, or refuses them
    // as well.
    if (in.samples != 0U) {
        testing121::check_decoder_against_model(p, in.samples, in.bytes, in.bit_count());
    }
    require(decoded.samples.size() <= in.samples);
    const std::int64_t lowest = literal121::x_min(p.resolution, p.sense);
    const std::int64_t highest = literal121::x_max(p.resolution, p.sense);
    for (const std::int64_t x : decoded.samples) {
        require(x >= lowest && x <= highest);
    }
    const testing121::Decoded again =
        testing121::core_decode(p, in.samples, in.bytes, in.bit_count());
    require(again.status == decoded.status && again.samples == decoded.samples &&
            again.bits == decoded.bits);
    if (decoded.status != Status::Ok) {
        require(decoded.samples.size() < in.samples);
        return 0;
    }
    require(decoded.samples.size() == in.samples && decoded.bits <= in.bit_count());

    // What was consumed is a stream of its own, and every bit of it was needed.
    const testing121::Decoded prefix =
        testing121::core_decode(p, in.samples, in.bytes, static_cast<std::size_t>(decoded.bits));
    require(prefix.status == Status::Ok && prefix.samples == decoded.samples &&
            prefix.bits == decoded.bits);
    if (decoded.bits != 0U) {
        const testing121::Decoded shorter = testing121::core_decode(
            p, in.samples, in.bytes, static_cast<std::size_t>(decoded.bits) - 1U);
        require(shorter.status == Status::TruncatedData);
    }

    // The samples code again, to the bits consumed: what is accepted is what our encoder writes.
    const std::vector<std::int64_t> padded = literal121::pad(p, decoded.samples);
    SimpleBitSink sink;
    testing121::core_encode(p, padded, sink);
    std::string model;
    for (const literal121::Cds &cds : literal121::encode(p, padded)) {
        model += cds.bits;
    }
    require(sink.text() == model);
    require(sink.bit_count() == decoded.bits);
    require(sink.text() == testing121::bits_text(in.bytes, static_cast<std::size_t>(decoded.bits)));
    return 0;
}
