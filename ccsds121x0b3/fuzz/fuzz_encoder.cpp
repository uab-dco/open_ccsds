// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the block coder (3.2 to 3.7, 4.2 to 4.4, 5.2). Input format: format_encoder.hpp. The
// input is padded to whole blocks with samples that preprocess to zero (2.2).
//
// Properties, against the literal coder of literal_encoder.hpp (every coded data set of every
// option built as text, the shortest chosen with the tie order of 3.7.4, zero-block runs found
// with explicit segment boundaries):
//   - the stream of the core is exactly the concatenation of the coded data sets of the model, for
//     every set of parameters, every reference sample interval and every input;
//   - the independent reference model (fuzz/reference/) codes the input to the same stream, coded
//   data
//     set by coded data set;
//   - the encoder is at a block boundary exactly when a whole number of blocks has been pushed;
//   - the core writes nothing for a block that joins a run of all-zeros blocks until the run ends;
//   - refused parameters are refused (and then the input has no samples).
//
// @req 3.2 to 3.7, 4.2 to 4.4, 5.2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds121x0b3/core/block_encoder.hpp>
#include <devtool/fuzz.hpp>

#include "coder_run.hpp"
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

using testing121::require;
using testing121::SimpleBitSink;

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const inputfmt::encoder::Input in = inputfmt::encoder::parse(input);
    const std::string output = testing121::encoder_output(input);
    const ccsds121::Params &p = in.params;
    if (!literal121::params_valid(p)) {
        require(ccsds121::validate_params(p) == ccsds121::Status::InvalidParameter);
        require(output == "invalid\n" && in.samples.empty());
        return 0;
    }
    const std::vector<std::int64_t> padded = literal121::pad(p, in.samples);
    std::string model;
    for (const literal121::Cds &cds : literal121::encode(p, padded)) {
        model += cds.bits;
    }

    ccsds121::BlockEncoder encoder;
    encoder.init(p);
    SimpleBitSink sink;
    for (std::size_t i = 0; i < padded.size(); ++i) {
        encoder.push_sample(sink, padded[i]);
        require(encoder.at_block_boundary() == ((i + 1U) % p.block_size == 0U));
    }
    encoder.finish(sink);
    require(sink.text() == model);
    if (!padded.empty()) {
        testing121::check_encoder_against_model(p, padded, sink.text());
    }
    require(output.find("mismatch") == std::string::npos);
    return 0;
}
