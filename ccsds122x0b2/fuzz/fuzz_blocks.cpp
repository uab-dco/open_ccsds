// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the structure of a block of 64 coefficients (tables 4-1 and 4-2), the raster order of
// the blocks, the segment buffer, and the gathering and scattering of segments of CCSDS
// 122.0-B-2. Input format: format_blocks.hpp; output: output_blocks.hpp.
//
// Properties:
//   - every coefficient of a block comes from the subband and the coordinates that tables 4-1 and
//     4-2 name, typed out in the harness (not taken from the core);
//   - the 64 positions of every block of every image are distinct and the blocks together cover
//     each position of the transformed array exactly once;
//   - an image cut in segments of any size, gathered and scattered, is rebuilt exactly, whatever
//     the size of the last segment; a segment past the last block is refused.
//
// @req 4.1
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_blocks.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::blocks_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
