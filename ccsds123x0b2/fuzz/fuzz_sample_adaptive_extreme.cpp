// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: extreme sizes. One of NX, NY and NZ goes up to its maximum, 65536 (3.2.2), with the
// other two small; the values are mostly synthesized from the seed, so that the case files stay
// tiny. Input format: format_sample_adaptive_extreme.hpp.
//
// Properties: those of fuzz_sample_adaptive_roundtrip and fuzz_sample_adaptive_reference.
//
// @req 3.2.2 5.4.3.2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "format_sample_adaptive_extreme.hpp"
#include "sample_adaptive_checks.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    namespace fmt = inputfmt::sample_adaptive_extreme;
    const fmt::Input prefix = fmt::parse({data, size});
    const auto in = inputfmt::sample_adaptive::parse(prefix.rest);
    const testing123::SampleAdaptiveCase test(in, fmt::dimensions(prefix, in.header));
    testing123::sa_check_round_trip(test, testing123::mix(in.header.seed, 1U, size));
    testing123::sa_check_against_reference(test);
    return 0;
}
