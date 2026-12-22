// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: decode first. An arbitrary byte string is decoded as a coded segment of CCSDS
// 122.0-B-2 (4.1 to 4.5); a stream that is refused is refused as a value; a stream that decodes
// is coded again with no loss, with the parameters of its header, and must decode to the same
// coefficients. Input format: format_decode.hpp; output: output_decode.hpp.
//
// @req 4.1 to 4.5
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_decode.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::decode_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
