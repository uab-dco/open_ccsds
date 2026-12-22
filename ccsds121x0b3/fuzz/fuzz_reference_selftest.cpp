// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the independent reference model of CCSDS 121.0-B-3 (fuzz/reference/)
// against itself and against hand-worked cases. Input and output formats: reference/selftest.hpp.
//
// Properties: the model's decoder returns the samples that its encoder was given, from exactly
// the bits written, and the length formulas agree with the bits written. On the first call, the
// checks of the model itself run too (table 5-1 is prefix-free and complete, the mapper is a
// bijection, round trips over generated data sets). The expected outputs under
// sample/out/fuzz_reference_selftest/ are worked out by hand from the standard.
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "reference/selftest.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing121::reference_selftest_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
