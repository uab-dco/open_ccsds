// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the initial coding of the DC coefficients of a segment of CCSDS 122.0-B-2 (4.3): the
// bit depth of equation 12, the quantization of table 4-8 and equations 15 to 17, the quantized
// coefficients (N = 1 as bits, else the gaggle coder with the range of a two's complement number of
// N bits) and the additional bit planes of 4.3.3. Input format: format_dc.hpp; output:
// output_dc.hpp.
//
// Properties: BitDepthDC equals its definition; q', q and N follow the table and the equations;
// the bits decode to floor(c / 2^q) for every coefficient, and the planes after them hold bit b of
// every coefficient from q - 1 down to max{BitDepthAC, BitShift(LL3)}; nothing is left over.
//
// @req 4.1, 4.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_dc.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::dc_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
