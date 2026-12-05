// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the parameters of the image and of the subband weights of CCSDS 122.0-B-2: limits of
// the width, height and bit depth (3.2), padding to a multiple of eight and its removal (3.2.5,
// 3.2.6), block count (4.1), height inferred by a decoder (3.2.3), weights (3.9) and the floor.
// Input format: format_params.hpp; output: output_params.hpp.
//
// @req 3.2.1, 3.2.3, 3.2.4, 3.2.5, 3.2.6, 3.9, 4.1
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_params.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::params_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
