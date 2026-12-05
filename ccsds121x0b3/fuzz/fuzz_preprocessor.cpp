// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the preprocessor (4): unit-delay predictor, bypass predictor, absent preprocessor, the
// mapper, the places of the reference samples, and the postprocessor that inverts it. Input
// format: format_preprocessor.hpp.
//
// Properties, against a model that follows the wording of 4.2 to 4.4 sample by sample:
//   - parameters that the standard does not allow are refused, others are accepted;
//   - a sample is a reference sample exactly when the preprocessor is the unit-delay predictor
//     and the sample is the first of the first block of an interval of r blocks of J samples
//     (4.2.6, 5.2.2, 4.3); never otherwise;
//   - the preprocessed sample is the sample for an absent preprocessor, the mapping of the error
//     against 0 for the bypass predictor, the mapping of the error against the previous sample
//     for the unit-delay predictor and 0 for its reference samples (4.2.5);
//   - the schedule says where each sample is in its block and interval;
//   - the postprocessor gives back every sample, from the reference sample or the preprocessed
//     sample.
//
// @req 4.1 to 4.4, 5.2.2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds121x0b3/core/predictor.hpp>
#include <devtool/fuzz.hpp>

#include "format_preprocessor.hpp"
#include "literal_primitives.hpp"
#include "output_preprocessor.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace {

using ccsds121::PreprocessorMode;
using testing121::require;

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const inputfmt::preprocessor::Input in = inputfmt::preprocessor::parse(input);
    const std::string output = testing121::preprocessor_output(input);
    const ccsds121::Params &p = in.params;
    if (!literal121::params_valid(p)) {
        require(ccsds121::validate_params(p) == ccsds121::Status::InvalidParameter);
        require(output == "invalid\n" && in.samples.empty());
        return 0;
    }
    require(ccsds121::validate_params(p) == ccsds121::Status::Ok);
    require(ccsds121::uses_reference_samples(p.preprocessor) ==
            (p.preprocessor == PreprocessorMode::UnitDelay));

    ccsds121::Preprocessor pre;
    ccsds121::Postprocessor post;
    pre.init(p);
    post.init(p);
    std::string expected;
    for (std::size_t i = 0; i < in.samples.size(); ++i) {
        const std::int64_t x = in.samples[i];
        const auto in_block = static_cast<std::uint32_t>(i % p.block_size);
        const auto block = static_cast<std::uint32_t>((i / p.block_size) % p.reference_interval);
        require(pre.schedule().sample_in_block() == in_block);
        require(pre.schedule().block_in_interval() == block);
        require(pre.schedule().is_interval_start() == (in_block == 0U && block == 0U));
        require(post.schedule().sample_in_block() == in_block);
        require(post.schedule().block_in_interval() == block);

        const bool reference =
            p.preprocessor == PreprocessorMode::UnitDelay && in_block == 0U && block == 0U;
        std::int64_t delta = 0;
        if (p.preprocessor == PreprocessorMode::Absent) {
            delta = x;
        } else if (p.preprocessor == PreprocessorMode::Bypass) {
            delta = literal121::map(0, x, p.resolution, p.sense);
        } else {
            const std::int64_t predicted = reference ? x : in.samples[i - 1U];
            delta = literal121::map(predicted, x, p.resolution, p.sense);
        }
        require(pre.next_is_reference() == reference && post.next_is_reference() == reference);
        const ccsds121::PreprocessedSample out = pre.process(x);
        require(out.is_reference == reference);
        require(std::int64_t{out.delta} == delta);
        require(!reference || out.delta == 0U);
        require(out.delta < (std::uint64_t{1} << p.resolution));
        const std::int64_t back = reference ? post.reference(x) : post.sample(out.delta);
        require(back == x);
        expected +=
            reference ? "ref " + std::to_string(x) + "\n" : "d " + std::to_string(delta) + "\n";
    }
    require(output == expected);
    return 0;
}
