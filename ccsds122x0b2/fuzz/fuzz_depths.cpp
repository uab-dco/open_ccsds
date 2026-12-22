// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the bit depths of a segment of CCSDS 122.0-B-2 (equations 12 to 14) and the coding of
// the AC bit depths of its blocks (4.4, equations 21 and 22): nothing when BitDepthAC is 0, one bit
// per block when it is 1, otherwise the gaggle coder with N = ceil(log2(1 + BitDepthAC)).
// Input format: format_depths.hpp; output: output_depths.hpp.
//
// Properties: the depths equal their definitions (the smallest d that holds the value); the bits
// decode to the sequence of BitDepthAC_Block values, with the options of the selection rules.
//
// @req 4.1, 4.4
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_depths.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::depths_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
