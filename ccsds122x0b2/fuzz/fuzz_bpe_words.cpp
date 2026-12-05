// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the words of the bit plane coder of CCSDS 122.0-B-2 for one block (4.5.2, 4.5.3.1,
// 4.5.4): the types of the coefficients, tmax of the sets, tranB, tranD, tranG and tranHi, the
// words of stages 1 to 3 and the bits of stage 4. Input format: format_bpe_words.hpp; output:
// output_bpe_words.hpp.
//
// Properties: for every plane of the block the words equal those of the literal model of
// literal_bpe.hpp, which recomputes from the coefficients every condition that refers to a more
// significant plane, and the history that the core carries (tranB was 1; tmax(Di) was 1 and was
// above 0) equals that recomputation; no impossible word of table 4-11 is produced.
//
// @req 4.5.2, 4.5.3.1, 4.5.4
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_bpe_words.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::bpe_words_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
