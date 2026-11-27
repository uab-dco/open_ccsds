// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the sample-adaptive entropy encoder against the reference model
// (sample_adaptive_reference.hpp). Input format: format_sample_adaptive.hpp.
//
// Properties:
//   - at every t of every band, the accumulator, the counter and the code parameter computed by
//     the calculations of the core equal those of the model, the first code parameter is k'z, and
//     the accumulator stays at most (2^D - 1) times the counter;
//   - the body that the encoder writes for the whole entropy coder input sequence is bit for bit
//     the one of the model.
//
// @req 5.4.2 5.4.3.2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "sample_adaptive_checks.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const auto in = inputfmt::sample_adaptive::parse({data, size});
    const testing123::SampleAdaptiveCase test(in, testing123::sa_dimensions_of(in.header));
    testing123::sa_check_against_reference(test);
    return 0;
}
