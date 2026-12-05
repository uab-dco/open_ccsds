// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the coding of a sequence of N-bit integers in gaggles (4.3.2) of CCSDS 122.0-B-2: the
// mapping of the differences (equations 18 and 19), the gaggles of 15, 16 and S mod 16 values, the
// code options of table 4-9 and their selection (heuristic of table 4-10, optimum with its ties).
// Input format: format_gaggle.hpp; output: output_gaggle.hpp.
//
// Properties:
//   - the bits decode, by the decoder of reference_gaggle.hpp, to the sequence, using all the bits;
//   - the mapped values are those of equation 19;
//   - the option of every gaggle is the one the heuristic rule gives, or the optimum with the ties
//     of 4.3.2.13 (recomputed in the harness);
//   - N = 1 sends the bits as they are.
//
// @req 4.3.2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_gaggle.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::gaggle_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
