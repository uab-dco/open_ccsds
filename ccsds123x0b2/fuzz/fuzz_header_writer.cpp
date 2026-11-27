// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: differential test of the header writer against the simple reference model of
// header_reference.hpp, over arbitrary valid parameter sets. Input format: format_header.hpp.
//
// Properties:
//   - the parameters that the input stands for pass the validate functions;
//   - write_header and the reference write the same bytes, a whole number of them.
//
// @req 5.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "format_header.hpp"
#include "header_support.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    namespace support = testing123::header;
    using testing123::require;
    const inputfmt::header::ParameterSet set =
        inputfmt::header::parameters(inputfmt::header::parse({data, size}));
    require(support::valid(set.image, set.predictor, set.encoding, set.header));
    require(support::write(set.image, set.predictor, set.encoding, set.header) ==
            reference123::header::encode({.image = set.image,
                                          .predictor = set.predictor,
                                          .encoding = set.encoding,
                                          .header = set.header}));
    return 0;
}
