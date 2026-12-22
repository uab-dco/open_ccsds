// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the headers and the layout of the collections of the production core of CCSDS
// 122.1-B-1 against its independent reference model (reference/, which shares no code with the
// core). Input format: format_cube.hpp; output and comparison: output_cube.hpp; the core side is
// core_cube.hpp.
//
// Property, for every cube and parameter set of fuzz_core_vs_reference, with the Setup Metadata in
// no, the first or every collection, W = 1 to 8, any S', R, NX, NY that the standard allows:
//   - the header of every collection, bit by bit (Mandatory Metadata, Setup Metadata, the side
//     information of the POT or the AAT, the padding of 5.4.5), is the one that the model writes;
//   - the model reads the headers of the core, and the core reads the headers of the model (also
//     with 32 bits written for the bit depths of the AAT), and both read the same
//     fields, means, B and C, flips of the last region, Q and V;
//   - the image that the core decodes through the headers (the flips of every region derived with
//     equation 81) is the one that the model decodes, and the input when D is 0;
//   - the layout-only mode, on sizes that no cube could hold (NX up to 65536, NY up to a million,
//     S' up to 2^20, R up to 2^16): the number of segments, collections, regions, R', K, K' and
//     the verdict on the parameters agree, and so do the headers of four collections (the first
//     two and the last two) that need no side information (the identity and the IWT). K above
//     65535 is refused by both.
//
// @req 5.2.2, 5.3, 5.4
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_cube.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(testing122x1::cubecmp::header_vs_reference_output(
        std::span<const std::uint8_t>(data, size)));
    return 0;
}
