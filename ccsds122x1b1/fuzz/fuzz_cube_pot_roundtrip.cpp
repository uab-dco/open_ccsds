// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the cube coder of the library (the spectral transform, the 2D coder of 122.0 on every
// band, the collections) for the POT (both flip modes, regions) and the AAT, against the
// independent reference model of the transform and the headers (reference/), and the way back
// through the decoder. Input format: format_cube.hpp, with byte 23 as the options of the 2D coder
// (see output_cube_coder.hpp); the output and the comparison are in output_cube_coder.hpp.
//
// Property, for every cube and parameter set (lossless 2D coding, U arbitrary, D from 0 to 15):
//   - the library and the model agree on whether the parameters and the cube are accepted;
//   - T-down, the input of the 2D coders, equals the model's, and the header of every collection
//     equals the model's bit by bit;
//   - the decoder reads the image of the encoder completely and exactly; the cube it gives back
//     equals the model's inverse (clipped to the n bits), and the input when D is 0;
//   - AAT: the decoder gives back T-down and the matrices, vectors and Psi that were supplied.
//
// @req 3.2, 4, 5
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
        testing122x1::cubecoder::roundtrip_output(std::span<const std::uint8_t>(data, size), 1U));
    return 0;
}
