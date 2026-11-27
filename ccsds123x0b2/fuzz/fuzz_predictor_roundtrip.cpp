// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: round trip of the predictor through the whole pipeline. Input format:
// format_predictor.hpp. A coder that does not compress (raw_coder.hpp) stands in for the entropy
// coders.
//
// Properties:
//   - compressing an image of valid samples succeeds, for every order and fidelity setting,
//     including periodic error limit updating;
//   - the reconstruction respects the fidelity settings: exact when lossless and for the first
//     sample of each band, else |s' - s| within az, and within rz * max(|smin|, smax) / 2^D for
//     relative limits;
//   - the forward decompression and the two-pass backward one give the same image, writing every
//     sample once;
//   - a truncated body is reported as truncated and a short buffer is refused;
//   - init() refuses memories that are one element too small;
//   - every part of the pipeline hands on the first error of what it connects: an invalid
//     sample or error limit, a decoder error, a mapped index no sample has, a stream that ends
//     too early;
//   - samples outside the dynamic range and error limits that do not fit their bit depth are
//     refused without any effect (checked along the way by predictor_checks.hpp).
//
// @req 4 5.4.2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "predictor_checks.hpp"

#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const testing123::PredictorCase test(inputfmt::predictor::parse({data, size}));
    const std::vector<ccsds123::Sample> input = test.samples();
    const std::vector<std::uint8_t> body = testing123::check_round_trip(test, input);
    testing123::check_pipeline_errors(test, input, body);
    testing123::check_memory_sizes(test);
    // the checks of refused samples and limits are part of the instrumented compression
    static_cast<void>(testing123::compress_with_core<ccsds123::AllFeatures>(test, input));
    return 0;
}
