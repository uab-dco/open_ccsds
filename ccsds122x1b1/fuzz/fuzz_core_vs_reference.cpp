// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the production core of CCSDS 122.1-B-1 against its independent reference model
// (reference/, which shares no code with the core), on the same small cubes and parameters. Input
// format: format_cube.hpp; output and comparison: output_cube.hpp; the core side, which puts the
// pieces of src/core into the whole chain of 3.2 and section 4, is core_cube.hpp.
//
// Property, for every cube and every parameter set (the identity, the IWT, the POT with both flip
// modes and any region height F from 1 to 32, the AAT with caller-supplied Q and V; bit depths 1
// to 16, signed and unsigned samples, upshift U and downshift D including the pairs that the
// standard refuses, Omega 9 to 16):
//   - the core and the model agree on whether the parameters and the cube are accepted;
//   - when they are, they give the same upshifted image, the same transformed image T and the same
//     downshifted T-down, sample by sample;
//   - for the POT they give the same nominal means, the same B, C and flip input of every
//     operation of every region, and the flips follow from B and C with the function that the
//     decoder uses;
//   - for the identity, the IWT and the POT the inverse of the core, from the downshifted image and
//     the side information, equals the inverse of the model, and is the input when D is 0.
// The AAT has no inverse in the standard (4.6.3.4).
//
// @req 3.2, 4.3, 4.4, 4.5, 4.6
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_cube.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(
        testing122x1::cubecmp::core_vs_reference_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
