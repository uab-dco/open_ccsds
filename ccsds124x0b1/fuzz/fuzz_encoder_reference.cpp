// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the compressor against the independent reference model. Input format: that of
// fuzz_encoder (format_encoder.hpp), so the cases of that harness can be replayed here too.
//
// Property: for every input, the core and the reference model (reference_model.hpp, written from
// the standard, sharing no code with the core) give the same text: the same refusal of F,
// and cycle by cycle the same refusal or the same output vector, bit for bit. The two decide on
// their own which cycles to refuse. It cannot catch a misreading that both share.
//
// @req 3.2 3.3 4.2 5.2 5.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_reference.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing124::reference_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
