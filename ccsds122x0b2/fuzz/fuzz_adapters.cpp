// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the raw image files of the tools (src/raw_image.hpp): 1, 2 and 4 byte samples, both byte
// orders, unsigned and two's complement, and what is refused. Input format: format_adapters.hpp;
// output: output_adapters.hpp.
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
    static_cast<void>(testing122::adapters_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
