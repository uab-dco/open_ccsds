// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the one-dimensional integer DWT of CCSDS 122.0-B-2 and its inverse (equations 5, 6, 10
// and 11). Input format: format_dwt_int.hpp; output: output_dwt_int.hpp.
//
// Properties:
//   - the forward transform of the core, with the boundary forms as written in the standard,
//     equals the general interior formula applied to the signal extended by the symmetry of
//     equation 4, and equals the lifting scheme of annex D of 120.1-G-3 (two references);
//   - the inverse of the forward transform returns the signal exactly;
//   - the inverse of arbitrary coefficients equals its reference, and the forward transform of the
//     result returns the coefficients (the transform is a bijection of the integers);
//   - every small signal (N = 3 to 5) reconstructs.
//
// @req 3.3.2, 3.4.2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_dwt_int.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::dwt_int_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
