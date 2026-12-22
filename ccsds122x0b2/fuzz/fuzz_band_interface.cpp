// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the band interface that CCSDS 122.1 needs from the band coder: a band is
// a stand-alone image coded in individually addressable segments, whole or row by row, with a
// policy for each segment, and each segment decodes alone and says where it ends. Input format:
// format_band_interface.hpp; output: output_band_interface.hpp.
//
// @req 4.1, 4.2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_band_interface.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::band_interface_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
