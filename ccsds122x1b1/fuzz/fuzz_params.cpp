// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the parameters of an image (core/cube_params.hpp) and what is derived from them. Input
// format: format_params.hpp.
//
// Properties:
//   - validate_cube_params() accepts exactly what the limits of the standard allow, each written
//     as the text states it in output_params.hpp (reference_valid), for fields as they come (every
//     limit is crossed in both directions by the hand-made cases) and for fields reduced to
//     valid values;
//   - for valid parameters, every derived value (blocks, segments and their number in the last
//     segment, collections, segments of the last collection, rows of a collection, regions of a
//     collection, regions, regions of the last collection) equals what a simulation counts one by
//     one, for the sizes that can be simulated;
//   - the region of every row (equation 97) is the collection that covers that row, for the
//     first and last regions of the image;
//   - every field that validate_cube_params() checks is checked by its own function too, and
//     they agree with the whole.
//
// @req 1.7.2.3.1.3, 1.7.2.3.2.2, 3.2.1, 5.2.2.2, 5.2.2.3, 5.3.2 a, 5.4.4.2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/cube_params.hpp>
#include <devtool/fuzz.hpp>

#include "format_params.hpp"
#include "output_params.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

namespace {

using ccsds122x1::Status;
using testing122x1::require;

/// The pieces of the validation, each one alone.
///
/// @param[in] in the fields.
/// @param[in] params the same fields for the core.
/// @return whether the pieces, taken in order, accept the parameters.
bool pieces_accept(const inputfmt::params::Record &in, const ccsds122x1::CubeParams &params) {
    bool ok = in.transform <= 3U;
    ok = ok &&
         ccsds122x1::validate_image_size(params.width, params.height, params.bands) == Status::Ok;
    ok = ok && ccsds122x1::validate_bit_depth(params.bit_depth) == Status::Ok;
    ok = ok && ccsds122x1::validate_shifts(params.upshift, params.downshift) == Status::Ok;
    ok = ok && ccsds122x1::validate_transformed_bands(params.transform, params.bands,
                                                      params.transformed_bands) == Status::Ok;
    ok = ok && ccsds122x1::validate_segment_parameters(params.blocks_per_segment,
                                                       params.segments_per_collection,
                                                       params.word_size) == Status::Ok;
    if (ok && ccsds122x1::uses_regions(params.transform)) {
        ok = ccsds122x1::validate_region_height(params.region_height) == Status::Ok;
    }
    return ok && ccsds122x1::validate_collection_constraints(params) == Status::Ok;
}

/// Equation 97 against the rows.
///
/// @param[in] params valid parameters whose transform has regions.
void check_region_map(const ccsds122x1::CubeParams &params) {
    const std::uint64_t regions = ccsds122x1::region_count(params);
    const std::uint64_t rows = ccsds122x1::collection_rows(params);
    const std::uint64_t checked = std::min<std::uint64_t>(regions, 3000U);
    for (std::uint64_t i = 0; i < checked; ++i) {
        for (const std::uint64_t r : {i, regions - 1U - i}) {
            const std::uint64_t first_row = r * params.region_height;
            require(ccsds122x1::collection_of_region(params, r) == first_row / rows);
        }
    }
    require(ccsds122x1::collection_of_region(params, regions - 1U) ==
            ccsds122x1::collection_count(params) - 1U);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const inputfmt::params::Record in = inputfmt::params::parse(input);
    const ccsds122x1::CubeParams params = testing122x1::to_params(in);
    const bool valid = ccsds122x1::validate_cube_params(params) == Status::Ok;
    require(valid == testing122x1::reference_valid(in));
    require(valid == pieces_accept(in, params));
    bool complete = false;
    const std::string reference = testing122x1::params_reference_output(input, complete);
    const std::string output = testing122x1::params_output(input);
    if (complete) {
        require(output == reference);
    } else {
        require(output.starts_with(reference));
    }
    if (valid && ccsds122x1::uses_regions(params.transform) && complete) {
        check_region_map(params);
    }
    if (valid) {
        require(ccsds122x1::sample_in_range(0, params.bit_depth, params.is_signed));
    }
    return 0;
}
