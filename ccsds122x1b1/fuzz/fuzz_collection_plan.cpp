// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: how the coded segments and the regions of an image are divided among its collections
// (core/collection_plan.hpp). Input format: format_params.hpp (the parameters of an image).
//
// Properties, for valid parameters:
//   - for every collection: the number of segments per band (R, or R' for the last collection,
//   equation
//     91), the first segment, the blocks of its segments (S', and the shorter last segment of
//     equation 94), the first region and the number of regions (K, or K', equations 95 and 96) and
//     the rows they cover equal what counting gives: the blocks of a band cut into segments, the
//     segments cut into collections of R, the rows of the image cut into regions of F rows, each
//     region in the collection that covers its first row (equation 97); and the Mandatory Metadata
//     of the collection has that R and the right First Collection and Last Collection flags;
//   - collection_of_segment, collection_of_region and segment_place agree with those numbers (the
//     segments of band b of a collection come after the b bands before: b R + i);
//   - parameters whose K does not fit the 16 bits of the field Number of Regions are refused;
//   - every part of the text of the output (core and reference) agrees.
//
// @req 5.2.2.2, 5.3.2 a, 5.3.3, 5.4.2, 5.4.4.2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/collection_header.hpp>
#include <ccsds122x1b1/core/collection_plan.hpp>
#include <devtool/fuzz.hpp>

#include "format_params.hpp"
#include "output_header.hpp"
#include "output_params.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

namespace {

using testing122x1::require;

/// The maps of segments and regions to collections, on the first and last items of each collection.
///
/// @param[in] params valid parameters.
void check_maps(const ccsds122x1::CubeParams &params) {
    using namespace ccsds122x1;
    const std::uint64_t count = collection_count(params);
    const std::uint64_t step = count > 400U ? count / 200U : 1U;
    for (std::uint64_t c = 0; c < count; c += step) {
        const std::uint64_t first = collection_first_segment(params, c);
        const std::uint64_t segments = collection_segment_count(params, c);
        require(collection_of_segment(params, first) == c &&
                collection_of_segment(params, first + segments - 1U) == c);
        require(segment_place(params, c, 0, 0) == 0U &&
                segment_place(params, c, 0, segments - 1U) == segments - 1U);
        require(segment_place(params, c, params.transformed_bands - 1U, segments - 1U) ==
                (params.transformed_bands * segments) - 1U);
        if (uses_regions(params.transform)) {
            const std::uint64_t region = collection_first_region(params, c);
            const std::uint64_t regions = collection_region_count(params, c);
            require(collection_of_region(params, region) == c &&
                    collection_of_region(params, region + regions - 1U) == c);
            require(region_first_row(params, region) == region * params.region_height);
            require(region_row_count(params, region + regions - 1U) >= 1U);
        }
    }
    const SetupMetadata setup = make_setup_metadata(params);
    require(validate_setup_metadata(setup) == Status::Ok &&
            setup.transformed_bands == params.transformed_bands &&
            setup.upshift == params.upshift && setup.downshift == params.downshift &&
            setup.is_signed == params.is_signed && setup.bit_depth == params.bit_depth &&
            setup.word_size == params.word_size && setup.transform == params.transform);
    require(is_last_collection(params, count - 1U) &&
            collection_of_segment(params, segments_per_band(params) - 1U) == count - 1U);
    std::uint64_t blocks = 0;
    if (segments_per_band(params) <= 100000U) {
        for (std::uint64_t s = 0; s < segments_per_band(params); ++s) {
            blocks += segment_block_count(params, s);
        }
        require(blocks == blocks_per_band(params));
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    require(testing122x1::plan_collections_output(input) ==
            testing122x1::plan_collections_reference_output(input));
    const ccsds122x1::CubeParams params = testing122x1::to_params(inputfmt::params::parse(input));
    if (ccsds122x1::validate_cube_params(params) == ccsds122x1::Status::Ok) {
        check_maps(params);
    }
    return 0;
}
