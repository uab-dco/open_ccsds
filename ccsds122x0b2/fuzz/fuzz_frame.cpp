// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the library as a whole (src/ccsds122.hpp): a frame coded under a policy (lossless,
// quality limited, fixed rate, per segment limits, header parts that repeat or not) and decoded
// again, the informative reconstruction of the coefficients that are not whole (120.1-G-3 4.4),
// and streams that are cut. Input format: format_frame.hpp; output: output_frame.hpp.
//
// @req 3.2 to 3.9, 4.1 to 4.5
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_frame.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::frame_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
