// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: what the cube coder says when it is given what it must refuse or cannot finish.
// Input: the 40 bytes of the parameters of format_cube.hpp (byte 23 as in output_cube_coder.hpp,
// with the float DWT of bit 4),
// one byte that selects the case, and nothing else; the cube is generated from the parameters.
//
// Property, per case: a staging area, an output, an array of the memory (each in turn, by one
// element) or an image that is too small gives the error that says so; parameters outside the standard and samples outside n bits are
// InvalidParameter; an AAT whose sum or output cannot be held is SampleRange; a stream cut inside a
// header or after one, a reserved bit set and every bit of the first segment header inverted
// give a partial result, InvalidCodedData or TruncatedData and nothing else; the inverse POT of
// the core refuses what no compressor produces.
//
// @req 5.3.2, 5.4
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
        testing122x1::cubecoder::refusals_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
