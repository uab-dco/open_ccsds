// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: encoder to decoder round trip of the block-adaptive coder, over arbitrary parameters
// and sequences, alone and through the adapter to the entropy coder interfaces of the core.
// Input format: format_block_adaptive.hpp.
//
// Properties:
//   - the parameters are accepted exactly when they are in range;
//   - the coded data is no longer than every block uncompressed, L + n J bits per block;
//   - decoding it gives the sequence back, finishes without error and consumes exactly the bits
//     written;
//   - an encoder that is initialized again writes the same bits;
//   - without its last bytes, the coded data is not decoded without an error;
//   - the adapter accepts the parameters that 123.0-B-2 allows (the Restricted set only with
//     D <= 4), writes the same bits and decodes them to the same sequence.
//
// @req 5.4.3.4
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds123x0b2/core/block_adaptive_coder.hpp>
#include <devtool/fuzz.hpp>

#include "block_adaptive_checks.hpp"
#include "format_block_adaptive.hpp"

#include <algorithm>
#include <vector>

namespace {

using namespace testing_block_adaptive;

/// Runs the adapter over the same sequence and compares it with the coder.
void check_adapter(const ba::Params &params, bool coder_accepts,
                   const std::vector<std::uint32_t> &samples,
                   const std::vector<std::uint8_t> &expected) {
    ccsds123::ImageParams image;
    image.dynamic_range = params.resolution;
    ccsds123::EncodingParams encoding;
    encoding.coder = ccsds123::EntropyCoderType::BlockAdaptive;
    encoding.block_adaptive.block_size = params.block_size;
    encoding.block_adaptive.reference_sample_interval = params.reference_sample_interval;
    encoding.block_adaptive.restricted_code_options = params.restricted_code_options;
    const bool allowed =
        coder_accepts && (!params.restricted_code_options || params.resolution <= 4);

    ccsds123::BlockAdaptiveEncoder encoder;
    ccsds123::BlockAdaptiveDecoder decoder;
    const ccsds123::Status expected_status =
        allowed ? ccsds123::Status::Ok : ccsds123::Status::InvalidEncodingParameter;
    require(encoder.init(image, encoding) == expected_status);
    require(decoder.init(image, encoding, samples.size()) == expected_status);
    if (!allowed) {
        return;
    }
    testing123::SimpleBitSink sink;
    for (const std::uint32_t sample : samples) {
        encoder.encode(ccsds123::Symbol{.slot = {}, .value = sample}, sink);
    }
    encoder.finish(sink);
    require(sink.bytes() == expected);
    testing123::SimpleBitSource source(expected);
    for (const std::uint32_t sample : samples) {
        std::uint32_t value = 0;
        require(decoder.decode(ccsds123::Slot{}, source, value) == ccsds123::Status::Ok);
        require(value == sample);
    }
    require(decoder.finish(source) == ccsds123::Status::Ok);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const format_block_adaptive::Header header = format_block_adaptive::parse_header(input);
    const ba::Params &params = header.params;
    const unsigned n = params.resolution;
    const unsigned j = params.block_size;
    const unsigned r = params.reference_sample_interval;
    const bool in_range =
        n >= 2 && n <= 32 && (j == 8 || j == 16 || j == 32 || j == 64) && r >= 1 && r <= 4096;
    require((ba::validate_params(params) == ba::Status::Ok) == in_range);
    if (!in_range) {
        ba::Encoder encoder;
        ba::Decoder decoder;
        require(encoder.init(params) == ba::Status::InvalidParameter);
        require(decoder.init(params, 1) == ba::Status::InvalidParameter);
        testing123::SimpleBitSource source(input);
        std::uint32_t sample = 1;
        require(decoder.decode(source, sample) == ba::Status::InvalidParameter && sample == 0);
        require(decoder.finish(source) == ba::Status::InvalidParameter);
        check_adapter(params, false, {}, {});
        return 0;
    }

    // The samples are below 2^sample_bits, which equals n unless the parameters are raw.
    std::vector<std::uint32_t> samples =
        format_block_adaptive::parse_samples(input, header.sample_bits);
    reduce_samples(params.resolution, samples);

    const testing123::SimpleBitSink sink = encode(params, samples);
    const std::vector<std::uint8_t> bytes = sink.bytes();
    const std::uint64_t blocks = (samples.size() + j - 1) / j;
    require(sink.bit_count() <= blocks * ba::no_compression_length(params));

    const Decoded decoded = decode(params, samples.size(), bytes);
    require(decoded.status == ba::Status::Ok);
    require(decoded.samples == samples);
    require(static_cast<std::uint64_t>(decoded.consumed) == sink.bit_count());

    // Encoder reuse: an encoder abandoned in the middle of a sequence and initialized again.
    ba::Encoder encoder;
    require(encoder.init(params) == ba::Status::Ok);
    testing123::SimpleBitSink abandoned;
    for (std::size_t i = 0; i < samples.size() % (std::size_t{3} * j); ++i) {
        encoder.encode(samples[i], abandoned);
    }
    require(encoder.init(params) == ba::Status::Ok);
    testing123::SimpleBitSink again;
    for (const std::uint32_t sample : samples) {
        encoder.encode(sample, again);
    }
    encoder.finish(again);
    require(again.bytes() == bytes);

    // Truncation: remove 1 or more bytes, how many depending on the input.
    if (!bytes.empty()) {
        const std::size_t cut = 1 + (size % 7 == 0 ? size % bytes.size()
                                                   : size % std::min<std::size_t>(4, bytes.size()));
        const Decoded truncated =
            decode(params, samples.size(),
                   std::span(bytes).first(bytes.size() - std::min(cut, bytes.size())));
        require(truncated.status != ba::Status::Ok);
    }

    check_adapter(params, true, samples, bytes);
    return 0;
}
