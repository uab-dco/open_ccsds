// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output of fuzz_params for an input: "invalid", or "valid" followed by the derived values,
// one per line (the last three only for the POT and the AAT). Computed with the core
// (`params_output`) and by simulation (`params_reference_output`): the reference cuts the blocks
// of a band into segments, the segments into collections and the rows into regions, counting what
// it gets, and never uses equations 91 and 94 to 97. It can only do that for sizes that fit a
// loop; for the others it stops after the first line. Test code, not library code.
#ifndef CCSDS122X1B1_FUZZ_OUTPUT_PARAMS_HPP
#define CCSDS122X1B1_FUZZ_OUTPUT_PARAMS_HPP

#include <ccsds122x1b1/core/cube_params.hpp>

#include "format_params.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing122x1 {

/// @param[in] in the fields as numbers.
/// @return the parameters for the core; a transform that is not one stays a value of the enum.
[[nodiscard]] inline ccsds122x1::CubeParams to_params(const inputfmt::params::Record &in) {
    ccsds122x1::CubeParams params;
    params.width = in.width;
    params.height = in.height;
    params.bands = in.bands;
    params.transformed_bands = in.transformed_bands;
    params.bit_depth = in.depth;
    params.is_signed = in.is_signed;
    params.upshift = in.upshift;
    params.downshift = in.downshift;
    params.transform =
        static_cast<ccsds122x1::SpectralTransform>(static_cast<std::uint8_t>(in.transform));
    params.blocks_per_segment = in.blocks_per_segment;
    params.segments_per_collection = in.segments_per_collection;
    params.word_size = in.word_size;
    params.region_height = in.region_height;
    return params;
}

/// @param[in] in the fields as numbers; the transform code is 0 to 255.
/// @return whether the standard allows them, each limit written as the text states it.
[[nodiscard]] inline bool reference_valid(const inputfmt::params::Record &in) {
    const std::uint64_t columns = (static_cast<std::uint64_t>(in.width) + 7U) / 8U;
    const bool regions = inputfmt::params::has_regions(in.transform);
    bool ok = in.transform <= 3U;
    ok = ok && in.width >= 17U && in.width <= 65536U;    // 1.7.2.3.1.3
    ok = ok && in.height >= 17U;                         // 1.7.2.3.1.3
    ok = ok && in.bands >= 1U && in.bands <= 65536U;     // 1.7.2.3.1.3
    ok = ok && in.depth >= 1U && in.depth <= 16U;        // 1.7.2.3.2.2
    ok = ok && in.upshift <= 15U && in.downshift <= 15U; // 3.2.1
    ok = ok && static_cast<std::int64_t>(in.upshift) - in.downshift <= 5;
    ok =
        ok && (in.transform == 3U ? (in.transformed_bands >= 1U && in.transformed_bands <= in.bands)
                                  : in.transformed_bands == in.bands); // 4.3.2, 4.4.2, 4.5.2, 4.6.2
    ok = ok && in.blocks_per_segment >= 16U && in.blocks_per_segment <= 1048576U; // 5.2.2.3 a
    ok = ok && in.segments_per_collection >= 1U && in.segments_per_collection <= 65536U; // b
    ok = ok && in.word_size >= 1U && in.word_size <= 8U;                                 // c
    if (ok && regions) {
        const std::uint32_t f = in.region_height;
        ok = f == 1U || f == 2U || f == 4U || f == 8U || f == 16U || f == 32U; // 4.5.6.2
    }
    ok = ok && (static_cast<std::uint64_t>(in.blocks_per_segment) * in.segments_per_collection) %
                       columns ==
                   0U; // equation 92
    if (ok && regions && (in.region_height == 16U || in.region_height == 32U)) {
        const std::uint64_t rows = 8U * static_cast<std::uint64_t>(in.segments_per_collection) *
                                   in.blocks_per_segment / columns;
        ok = rows % in.region_height == 0U; // equation 93
    }
    return ok;
}

/// @param[in] name a value name.
/// @param[in] value its value.
/// @return the output line.
[[nodiscard]] inline std::string params_line(const std::string &name, std::uint64_t value) {
    return name + " " + std::to_string(value) + "\n";
}

/// @param[in] data an input of fuzz_params.
/// @return the output of the harness, computed by the core.
[[nodiscard]] inline std::string params_output(std::span<const std::uint8_t> data) {
    using namespace ccsds122x1;
    const inputfmt::params::Record in = inputfmt::params::parse(data);
    const CubeParams params = to_params(in);
    if (validate_cube_params(params) != Status::Ok) {
        return "invalid\n";
    }
    std::string out = "valid\n";
    out += params_line("blocks_per_band", blocks_per_band(params));
    out += params_line("segments_per_band", segments_per_band(params));
    out += params_line("last_segment_blocks", last_segment_blocks(params));
    out += params_line("collections", collection_count(params));
    out += params_line("last_collection_segments", last_collection_segments(params));
    out += params_line("collection_rows", collection_rows(params));
    if (uses_regions(params.transform)) {
        out += params_line("regions_per_collection", regions_per_collection(params));
        out += params_line("region_count", region_count(params));
        out += params_line("last_collection_regions", last_collection_regions(params));
    }
    return out;
}

/// Largest number of segments or regions that the reference counts one by one.
inline constexpr std::uint64_t kSimulationLimit = 4000000;

/// @param[in] in the fields as numbers, valid.
/// @return whether the reference can simulate them.
[[nodiscard]] inline bool simulable(const inputfmt::params::Record &in) {
    const std::uint64_t blocks = ((static_cast<std::uint64_t>(in.width) + 7U) / 8U) *
                                 ((static_cast<std::uint64_t>(in.height) + 7U) / 8U);
    return blocks / in.blocks_per_segment < kSimulationLimit && in.height < kSimulationLimit;
}

/// @param[in] data an input of fuzz_params.
/// @param[out] complete whether the output has all the lines, which it has when the parameters
///             are invalid or small enough to simulate.
/// @return the same output, computed by the reference.
[[nodiscard]] inline std::string params_reference_output(std::span<const std::uint8_t> data,
                                                         bool &complete) {
    const inputfmt::params::Record in = inputfmt::params::parse(data);
    complete = true;
    if (!reference_valid(in)) {
        return "invalid\n";
    }
    if (!simulable(in)) {
        complete = false;
        return "valid\n";
    }
    const std::uint64_t columns = (static_cast<std::uint64_t>(in.width) + 7U) / 8U;
    const std::uint64_t block_rows = (static_cast<std::uint64_t>(in.height) + 7U) / 8U;
    // The blocks of a band, cut into segments of S' blocks, the last one shorter.
    std::vector<std::uint64_t> segments;
    for (std::uint64_t left = columns * block_rows; left > 0;) {
        const std::uint64_t size = std::min<std::uint64_t>(left, in.blocks_per_segment);
        segments.push_back(size);
        left -= size;
    }
    // The segments, cut into collections of R segments, the last one shorter.
    std::uint64_t collections = 0;
    std::uint64_t last_collection_segments = 0;
    for (std::uint64_t at = 0; at < segments.size(); at += in.segments_per_collection) {
        ++collections;
        last_collection_segments =
            std::min<std::uint64_t>(segments.size() - at, in.segments_per_collection);
    }
    // A collection covers whole block rows: R S' blocks, that is R S' / columns block rows.
    const std::uint64_t rows_per_collection =
        8U *
        (static_cast<std::uint64_t>(in.segments_per_collection) * in.blocks_per_segment / columns);
    std::string out = "valid\n";
    out += params_line("blocks_per_band", columns * block_rows);
    out += params_line("segments_per_band", segments.size());
    out += params_line("last_segment_blocks", segments.back());
    out += params_line("collections", collections);
    out += params_line("last_collection_segments", last_collection_segments);
    out += params_line("collection_rows", rows_per_collection);
    if (inputfmt::params::has_regions(in.transform)) {
        // Region r covers the rows from r F; it belongs to the collection that covers its first
        // row. The regions of the first collection are K, the regions of the last one are K'.
        const std::uint64_t first_collection_regions = rows_per_collection / in.region_height;
        std::uint64_t regions = 0;
        std::uint64_t last_regions = 0;
        for (std::uint64_t row = 0; row < in.height; row += in.region_height) {
            const bool opens_collection = (row % rows_per_collection) == 0U;
            last_regions = opens_collection ? 1U : last_regions + 1U;
            ++regions;
        }
        out += params_line("regions_per_collection", first_collection_regions);
        out += params_line("region_count", regions);
        out += params_line("last_collection_regions", last_regions);
    }
    return out;
}

} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_OUTPUT_PARAMS_HPP
