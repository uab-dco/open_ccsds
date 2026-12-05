// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the three-level 2-D integer DWT of CCSDS 122.0-B-2, the layout of its ten subbands and
// the subband weights. Input format: format_dwt2d.hpp; output: output_dwt2d.hpp.
//
// Properties:
//   - the transform of the core equals a reference built from the 1-D reference model, rows
//     first and then columns at each of three levels, on the LL quarter;
//   - the subbands lie where figure 3-2 puts them and tile the image;
//   - scaling by the weights multiplies each subband by its weight (the coefficients of the
//     largest depths fit in 32 bits, 3.2.1), and unscaling and the inverse transform return the
//     image exactly, also with custom weights;
//   - buffers that are too small are refused.
//
// @req 3.5, 3.6, 3.7, 3.8, 3.9
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_dwt2d.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::dwt2d_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
