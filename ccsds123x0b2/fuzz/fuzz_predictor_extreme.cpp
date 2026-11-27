// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: extreme sizes. One of NX, NY and NZ goes up to its maximum, 65536 (3.2.2), with the
// other two small; the samples are mostly synthesized from the seed, so that the case files stay
// tiny. Input format: format_predictor_extreme.hpp.
//
// Properties: those of fuzz_predictor_roundtrip, fuzz_predictor_reference (full build) and
// fuzz_predictor_decode.
//
// @req 3.2.2 4
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "format_predictor_extreme.hpp"
#include "predictor_checks.hpp"

#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const auto in = inputfmt::predictor_extreme::parse({data, size});
    const testing123::PredictorCase test(in.rest, inputfmt::predictor_extreme::dimensions(in));
    const std::vector<ccsds123::Sample> input = test.samples();
    static_cast<void>(testing123::check_round_trip(test, input));
    static_cast<void>(testing123::check_against_reference(test, input));
    testing123::check_decompression(test);
    return 0;
}
