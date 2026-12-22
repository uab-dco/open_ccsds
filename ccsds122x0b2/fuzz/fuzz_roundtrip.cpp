// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: lossless round trip. A small image is coded with the integer DWT in segments with no
// stop and no limit, decoded again segment after segment (each starting where the one before
// ends) and reconstructed with the inverse DWT: the image must come back exactly (3.4.2, 3.8),
// whatever the depth, the signs, the weights, the word length and the header parts that are
// omitted. Input format: format_roundtrip.hpp; output: output_roundtrip.hpp.
//
// @req 3.2 to 3.9, 4.1 to 4.5
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_roundtrip.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::roundtrip_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
