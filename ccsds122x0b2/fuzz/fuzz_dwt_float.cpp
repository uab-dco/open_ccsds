// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the 9/7 Float DWT of the library (3.3.1, 3.4.1, 3.5 to 3.8) against the model in long
// double of reference/dwt.hpp, within a tolerance (the transform cannot be bit exact), and the
// rounding of its coefficients with the tie rule that is chosen at one named point.
// Input format: format_dwt_float.hpp; output: output_dwt_float.hpp.
//
// @req 3.1, 3.3.1, 3.4.1, 3.5 to 3.8
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_dwt_float.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::dwt_float_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
