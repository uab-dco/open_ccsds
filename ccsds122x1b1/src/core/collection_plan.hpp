// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_COLLECTION_PLAN_HPP
#define CCSDS122X1B1_CORE_COLLECTION_PLAN_HPP

// Hardware-ready core (C++17). How the coded segments and the regions of an image are divided among
// its collections (5.2.2, 5.3.3, 5.4.4.2): which segments and regions belong to a collection, how
// many, how many blocks a segment has, and where each coded segment sits inside the collection.
// Everything is a function of the validated parameters (cube_params.hpp) and of the index of the
// collection; the formulas are equations 74, 91 and 94 to 97.

#include <ccsds122x1b1/core/contracts.hpp>
#include <ccsds122x1b1/core/cube_params.hpp>
#include <ccsds122x1b1/core/status.hpp>

#include <cassert>
#include <cstdint>

namespace ccsds122x1 {

/// Largest value of K and of K' that this implementation accepts: the Number of Regions field has
/// 16 bits and the standard does not say what a larger value means.
inline constexpr std::uint64_t kMaxRegionsPerCollection = 65535U;

namespace internal {

/// Asserts a collection index.
///
/// @param[in] params valid parameters.
/// @param[in] collection the index.
inline void assert_collection_index([[maybe_unused]] const CubeParams &params,
                                    [[maybe_unused]] std::uint64_t collection) noexcept {
    assert(collection < collection_count(params));
}

} // namespace internal

/// @req 5.4.2 First Collection, 5.4.2 Last Collection
/// @param[in] params valid parameters.
/// @param[in] collection the index c, 0 to the number of collections - 1.
/// @return whether it is the last collection of the image.
[[nodiscard]] inline bool is_last_collection(const CubeParams &params,
                                             std::uint64_t collection) noexcept {
    internal::assert_collection_index(params, collection);
    return collection + 1U == collection_count(params);
}

/// @req 5.2.2.2, 5.3.3
/// @param[in] params valid parameters.
/// @param[in] collection the index c.
/// @return the number of coded segments of each band in the collection: R, or R' (equation 91) for
///         the last one. It is the value of the field Segments per Band of 5.4.2.
[[nodiscard]] inline std::uint64_t collection_segment_count(const CubeParams &params,
                                                            std::uint64_t collection) noexcept {
    return is_last_collection(params, collection) ? last_collection_segments(params)
                                                  : params.segments_per_collection;
}

/// @req 5.3.3
/// @param[in] params valid parameters.
/// @param[in] collection the index c.
/// @return the absolute index of the first segment of each band in the collection, c R.
[[nodiscard]] inline std::uint64_t collection_first_segment(const CubeParams &params,
                                                            std::uint64_t collection) noexcept {
    internal::assert_collection_index(params, collection);
    return collection * params.segments_per_collection;
}

/// @param[in] params valid parameters.
/// @param[in] segment the absolute index of a segment of a band, below segments_per_band().
/// @return the index of the collection that holds it, floor(s / R).
[[nodiscard]] inline std::uint64_t collection_of_segment(const CubeParams &params,
                                                         std::uint64_t segment) noexcept {
    assert(segment < segments_per_band(params));
    return segment / params.segments_per_collection;
}

/// @req 5.3.2 a) Equation 94.
/// @param[in] params valid parameters.
/// @param[in] segment the absolute index of a segment of a band.
/// @return its number of blocks: S', or the last segment's (equation 94).
[[nodiscard]] inline std::uint64_t segment_block_count(const CubeParams &params,
                                                       std::uint64_t segment) noexcept {
    assert(segment < segments_per_band(params));
    return segment + 1U == segments_per_band(params) ? last_segment_blocks(params)
                                                     : params.blocks_per_segment;
}

/// @req 5.3.3 The collection holds all the segments of band 0, then all those of band 1, and so on.
/// @param[in] params valid parameters.
/// @param[in] collection the index c.
/// @param[in] band the band of T-down, 0 to NTZ - 1.
/// @param[in] index the segment inside the collection, 0 to the segment count - 1.
/// @return the place of that coded segment among the coded segments of the collection (the first
///         one is 0): band times the segment count, plus the index.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the arguments of the text
[[nodiscard]] inline std::uint64_t segment_place(const CubeParams &params, std::uint64_t collection,
                                                 std::uint64_t band, std::uint64_t index) noexcept {
    assert(band < params.transformed_bands);
    const std::uint64_t count = collection_segment_count(params, collection);
    assert(index < count);
    return (band * count) + index;
}

/// @param[in] params valid parameters whose transform has regions.
/// @param[in] collection the index c.
/// @return the index of the first region of the collection, c K.
[[nodiscard]] inline std::uint64_t collection_first_region(const CubeParams &params,
                                                           std::uint64_t collection) noexcept {
    internal::assert_collection_index(params, collection);
    return collection * regions_per_collection(params);
}

/// @req 5.4.4.2.2 Equations 95 and 96.
/// @param[in] params valid parameters whose transform has regions.
/// @param[in] collection the index c.
/// @return K, or K' for the last collection: the value of the field Number of Regions.
[[nodiscard]] inline std::uint64_t collection_region_count(const CubeParams &params,
                                                           std::uint64_t collection) noexcept {
    return is_last_collection(params, collection) ? last_collection_regions(params)
                                                  : regions_per_collection(params);
}

/// @req 4.5.6.2, 4.6.4.2 Equation 74.
/// @param[in] params valid parameters whose transform has regions.
/// @param[in] region the index r, below the number of regions.
/// @return the first row of the region, r F.
[[nodiscard]] inline std::uint64_t region_first_row(const CubeParams &params,
                                                    std::uint64_t region) noexcept {
    assert(region < region_count(params));
    return region * params.region_height;
}

/// @req 4.5.6.2, 4.6.4.2 Equation 74.
/// @param[in] params valid parameters whose transform has regions.
/// @param[in] region the index r.
/// @return the height of the region, f_r = min(F, NY - r F).
[[nodiscard]] inline std::uint64_t region_row_count(const CubeParams &params,
                                                    std::uint64_t region) noexcept {
    const std::uint64_t first = region_first_row(params, region);
    const std::uint64_t left = params.height - first;
    return left < params.region_height ? left : params.region_height;
}

/// What this implementation accepts of K and K' (the field has 16 bits).
///
/// @req 5.4.4.3.2, 5.4.4.4.2
/// @param[in] params valid parameters.
/// @return Ok when the transform has no regions or K and K' are at most 65535, else
///         InvalidParameter.
[[nodiscard]] inline Status validate_region_counts(const CubeParams &params) noexcept {
    if (!uses_regions(params.transform)) {
        return Status::Ok;
    }
    // K' is at most K (equation 96), so the limit on K covers both.
    return regions_per_collection(params) <= kMaxRegionsPerCollection ? Status::Ok
                                                                      : Status::InvalidParameter;
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_COLLECTION_PLAN_HPP
