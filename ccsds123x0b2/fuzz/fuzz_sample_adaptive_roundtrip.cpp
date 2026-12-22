// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: round trip of the sample-adaptive entropy coder over arbitrary valid parameters and
// symbol sequences. Input format: format_sample_adaptive.hpp.
//
// Properties:
//   - state memory of exactly the required size is accepted, whatever it holds, and one element
//     less is refused;
//   - every error limit value takes DA or DR bits, the first mapped index of a band D bits, any
//     other one 1 to Umax + D bits, and finishing writes nothing;
//   - the decoder returns every value, takes exactly the bits of the encoder and stops at the end
//     of the body;
//   - through compress_body and decompress_body the body is the same, the fill bits are zeros up
//     to the output word boundary, and a body cut short is reported as truncated;
//   - the codeword of every mapped index is the same in another sample order or interleaving
//     depth.
//
// @req 5.1 5.4.2 5.4.3.2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "sample_adaptive_checks.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const auto in = inputfmt::sample_adaptive::parse({data, size});
    const testing123::SampleAdaptiveCase test(in, testing123::sa_dimensions_of(in.header));
    testing123::sa_check_round_trip(test, testing123::mix(in.header.seed, 1U, size));
    return 0;
}
