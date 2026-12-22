// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the encoder of the block-adaptive coder against the simple model of
// block_adaptive_reference.hpp, written from the text of the standards. Input format:
// format_block_adaptive.hpp (invalid raw parameters are skipped).
//
// Property: both write the same bits.
//
// @req 5.4.3.4
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "block_adaptive_checks.hpp"
#include "block_adaptive_reference.hpp"
#include "format_block_adaptive.hpp"

#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    using namespace testing_block_adaptive;
    const std::span<const std::uint8_t> input(data, size);
    const format_block_adaptive::Header header = format_block_adaptive::parse_header(input);
    const ba::Params &params = header.params;
    if (ba::validate_params(params) != ba::Status::Ok) {
        return 0;
    }
    std::vector<std::uint32_t> samples =
        format_block_adaptive::parse_samples(input, header.sample_bits);
    reduce_samples(params.resolution, samples);
    const testing123::String expected = reference_block_adaptive::encode(
        samples, params.resolution, params.block_size, params.reference_sample_interval,
        params.restricted_code_options);
    const testing123::SimpleBitSink sink = encode(params, samples);
    require(sink.bit_count() == expected.size());
    const std::vector<std::uint8_t> bytes = sink.bytes();
    for (std::size_t i = 0; i < expected.size(); ++i) {
        require(testing123::stream_bit(bytes, static_cast<std::int64_t>(i)) ==
                (expected[i] == '1' ? 1U : 0U));
    }
    return 0;
}
