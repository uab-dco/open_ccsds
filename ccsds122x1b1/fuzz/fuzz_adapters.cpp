// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the library entry points compress_cube and decompress_cube (src/ccsds122x1.hpp) and the
// raw cubes they take (src/raw_cube.hpp) against the cube coder on the same inputs (encode_cube,
// decode_cube) and against a model of the raw layouts. Input format: format_adapters.hpp; the
// output and the properties are in output_adapters.hpp.
//
// @req 3.2, 4, 5
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_adapters.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(
        testing122x1::adapters::adapters_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
