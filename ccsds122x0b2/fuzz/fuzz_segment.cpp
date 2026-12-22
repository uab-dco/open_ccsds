// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: a whole coded segment of CCSDS 122.0-B-2 (4.1 to 4.5): the header, the DC coefficients,
// the AC bit depths and the bit planes, with the quality limit (DCStop, BitPlaneStop, StageStop,
// 4.2.3.2.2 to 4.2.3.2.4), the byte limit SegByteLimit, the fill bits (UseFill) and the word
// length (4.2.3.2.5). Input format: format_segment.hpp; output: output_segment.hpp.
//
// Properties: the segment equals, bit for bit, the one that the independent reference model
// (reference/segment.hpp) gives; parameters that the model refuses are refused; the length is the
// limit when the segment is cut or filled and a whole number of words otherwise; the header reads
// back with the bit depths of the segment.
//
// @req 4.1 to 4.5
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_segment.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::segment_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
