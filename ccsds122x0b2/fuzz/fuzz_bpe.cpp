// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the bit plane coder of a segment of CCSDS 122.0-B-2 (4.5): stage 0, the entropy coded
// words of stages 1 to 3 with the code options of tables 4-15 to 4-18 chosen for each word length
// in each gaggle, and stage 4, with the stopping points of 4.2.3 and a limit on the number of bits.
// Input format: format_bpe.hpp; output: output_bpe.hpp.
//
// Properties: the bits equal those of the literal model of literal_bpe.hpp (all words of the
// segment built first, options by counting the bits of every option, identifiers at the first
// appearance of a length found by scanning the stream); a limit on the sink gives a prefix of the
// unlimited stream; memory for the history that is too small is refused.
//
// @req 4.5
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_bpe.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::bpe_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
