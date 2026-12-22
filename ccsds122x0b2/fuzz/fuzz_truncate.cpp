// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: truncated segments. A coded segment (the input of fuzz_segment) is cut at many bit
// positions and each prefix is decoded: the decoder must accept data that ends at any bit
// (4.1), keep what is complete, say how many bits of each coefficient are unknown, and never
// lose what a longer prefix would confirm. Input format: format_segment.hpp; output:
// output_truncate.hpp.
//
// @req 4.1 to 4.5
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_truncate.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::truncate_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
