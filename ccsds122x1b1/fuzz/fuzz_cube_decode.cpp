// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness (decode-first): the cube decoder of the library on arbitrary bytes. Input: the 40 bytes
// of the parameters of format_cube.hpp (byte 23 as in output_cube_coder.hpp, with bit 4 the float
// DWT), then the bytes to decode; the sizes of the cube come from the parameters only, so no
// header can make one execution large.
//
// Property:
//   - no crash, whatever the bytes; two decodings of the same bytes are the same;
//   - the only errors are InvalidCodedData and TruncatedData (a header or a segment that no
//     compressor of the parameters writes, or bytes that end before the first header does);
//   - cut streams are decoded (the errors above are the only ones);
//   - when the bytes decode completely (identity, IWT, POT with D = 0, integer DWT), the cube
//     coded again decodes to itself exactly.
//
// @req 5
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_cube_coder.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(
        testing122x1::cubecoder::decode_first_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
