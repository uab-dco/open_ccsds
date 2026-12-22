// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: coding and decoding (the decoder is not in the Blue Book; Green Book 5.4). Input format:
// format_encoder.hpp. The input is padded to whole blocks (2.2) and the decoder is told the number
// of samples before the padding.
//
// Properties:
//   - decoding what the core coded gives back every sample, in every mode, sense, resolution and
//     interval, and consumes exactly the bits that were written;
//   - decoding the padded number of samples gives the padded samples and consumes the same bits;
//   - every strict beginning of the stream is refused as truncated (every bit is needed);
//   - the model of literal_encoder.hpp and the independent reference model (fuzz/reference/) code
//   the
//     input to the same stream, and the reference model decodes it to the padded input.
//
// @req 5.2, G120 5.4
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds121x0b3/core/block_decoder.hpp>
#include <ccsds121x0b3/core/block_encoder.hpp>
#include <devtool/fuzz.hpp>

#include "coder_run.hpp"
#include "format_encoder.hpp"
#include "literal_encoder.hpp"
#include "literal_primitives.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace {

using ccsds121::Status;
using testing121::require;
using testing121::SimpleBitSink;

/// @param[in] bits the number of bits of a stream.
/// @return the cuts to try: all of them for a short stream, otherwise a few.
std::vector<std::size_t> cuts_of(std::size_t bits) {
    std::vector<std::size_t> cuts;
    for (std::size_t cut = 0; cut < bits; ++cut) {
        if (bits <= 160U || cut < 40U || bits - cut < 40U || cut % 97U == 0U) {
            cuts.push_back(cut);
        }
    }
    return cuts;
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const inputfmt::encoder::Input in = inputfmt::encoder::parse(input);
    const std::string output = testing121::roundtrip_output(input);
    const ccsds121::Params &p = in.params;
    if (!literal121::params_valid(p)) {
        require(output == "invalid\n");
        return 0;
    }
    const std::vector<std::int64_t> padded = literal121::pad(p, in.samples);
    SimpleBitSink sink;
    testing121::core_encode(p, padded, sink);
    const std::vector<std::uint8_t> bytes = sink.bytes();
    require(output == std::to_string(in.samples.size()) + " samples " +
                          std::to_string(sink.bit_count()) + " bits\n");

    std::string model;
    for (const literal121::Cds &cds : literal121::encode(p, padded)) {
        model += cds.bits;
    }
    require(sink.text() == model);

    const testing121::Decoded back =
        testing121::core_decode(p, in.samples.size(), bytes, sink.bit_count());
    require(back.status == Status::Ok && back.samples == in.samples);
    require(back.bits == sink.bit_count());
    const testing121::Decoded whole =
        testing121::core_decode(p, padded.size(), bytes, sink.bit_count());
    require(whole.status == Status::Ok && whole.samples == padded &&
            whole.bits == sink.bit_count());

    if (!padded.empty()) {
        testing121::check_encoder_against_model(p, padded, sink.text());
        testing121::check_decoder_against_model(p, padded.size(), bytes, sink.bit_count());
        const ref121::Decoded reference =
            ref121::decode(testing121::model_params(p), sink.text(), padded.size());
        require(reference.error.empty() && reference.samples == padded &&
                reference.bits_used == sink.bit_count());
    }
    for (const std::size_t cut : cuts_of(sink.bit_count())) {
        const testing121::Decoded part = testing121::core_decode(p, in.samples.size(), bytes, cut);
        require(part.status == Status::TruncatedData);
    }
    return 0;
}
