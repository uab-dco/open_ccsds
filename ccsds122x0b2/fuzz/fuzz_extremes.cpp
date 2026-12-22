// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the extreme sizes of the standard (widths to 2^20, the largest S, the largest
// SegByteLimit, the depths at the limits), synthesized from a few seed bytes. Input
// format: format_extremes.hpp; output: output_extremes.hpp.
//
// @req 3.2.1 table 3-1, 3.2.4, 4.1, 4.2.3.2.1
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_extremes.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::extremes_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
