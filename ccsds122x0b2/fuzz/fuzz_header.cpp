// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the segment header of CCSDS 122.0-B-2 (Parts 1A, 1B, 2, 3 and 4). Input format:
// format_header.hpp; output: output_header.hpp.
//
// Properties:
//   - a header given by its fields is written as the literal writer of literal_header.hpp writes
//     it (bit by bit, from tables 4-4 to 4-7), or is refused exactly when a field is out of its
//     range or the parts disagree;
//   - the bytes read back to the same fields, by the core and by the literal reader; every strict
//     prefix is "truncated"; a set reserved bit is "invalid"; bytes after the header are not read;
//   - for any bytes the core and the literal reader agree on "ok", "truncated" or "invalid" and on
//     the fields, and writing what was read gives back the bytes (the header is unique);
//   - a buffer that is too small is refused.
//
// @req 4.2.1, 4.2.2, 4.2.3, 4.2.4, 4.2.5
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_header.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122::header_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
