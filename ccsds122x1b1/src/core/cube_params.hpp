// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_CUBE_PARAMS_HPP
#define CCSDS122X1B1_CORE_CUBE_PARAMS_HPP

// Hardware-ready core (C++17). The parameters of one compressed image (the cube and the choices
// that control the arrangement of its collections), their validation against the limits of the
// standard, and the values derived from them (equations 91 and 94 to 97).
//
// Only what the standard fixes is checked. Limits that depend on the header formats (for
// example that K fits 16 bits) belong to the modules that write the headers.

#include <ccsds122x1b1/core/contracts.hpp>
#include <ccsds122x1b1/core/limits.hpp>
#include <ccsds122x1b1/core/sample_types.hpp>
#include <ccsds122x1b1/core/status.hpp>

#include <cassert>
#include <cstdint>

namespace ccsds122x1 {

/// @req 4.2.2 The four spectral transforms. The values are the codes of the field Spectral
/// Transform of the Setup Metadata (Table 5-2, 5.4.3).
enum class SpectralTransform : std::uint8_t { Identity = 0, Iwt = 1, Pot = 2, Aat = 3 };

/// The parameters of a compressed image. Plain data: validate_cube_params() says whether they are
/// allowed.
struct CubeParams {
    /// @req 1.7.2.3.1 NX, NY, NZ: samples along x, along y and bands of the input image.
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t bands = 0;
    /// @req 4.3.2 NTZ, the number of bands of the transformed image. Equal to the number of bands
    /// for every transform but the AAT, for which it is 1 to NZ (4.6.2).
    std::uint32_t transformed_bands = 0;
    /// @req 1.7.2.3.2 n, the bit depth of the input image, and whether its samples are signed.
    unsigned bit_depth = 0;
    bool is_signed = false;
    /// @req 3.2.1 U and D, the upshift and the downshift.
    unsigned upshift = 0;
    unsigned downshift = 0;
    /// @req 4.2.2 The spectral transform.
    SpectralTransform transform = SpectralTransform::Identity;
    /// @req 5.2.2.1 S', blocks per segment; R, segments per band in a collection; W, the output
    /// word size in bytes.
    std::uint32_t blocks_per_segment = 0;
    std::uint32_t segments_per_collection = 0;
    unsigned word_size = 0;
    /// @req 5.2.2.1 c) F, the region height. Only the POT and the AAT use it; for the other two
    /// transforms it is ignored.
    unsigned region_height = 0;
};

namespace internal {

/// @param[in] value the numerator, at most 2^63.
/// @param[in] divisor the divisor; must be at least 1.
/// @return ceil(value / divisor).
[[nodiscard]] constexpr std::uint64_t ceil_div(std::uint64_t value,
                                               std::uint64_t divisor) noexcept {
    assert_precondition(divisor >= 1U);
    // NOLINTNEXTLINE(clang-analyzer-core.DivideZero): the precondition, which the analyzer loses
    return (value / divisor) + ((value % divisor) != 0U ? 1U : 0U);
}

} // namespace internal

/// @param[in] transform a transform.
/// @return whether it uses the region height F (the POT and the AAT).
[[nodiscard]] constexpr bool uses_regions(SpectralTransform transform) noexcept {
    return transform == SpectralTransform::Pot || transform == SpectralTransform::Aat;
}

/// @req 1.7.2.3.1.3
/// @param[in] width NX.
/// @param[in] height NY.
/// @param[in] bands NZ.
/// @return Ok when NX is 17 to 2^16, NY at least 17 and NZ 1 to 2^16, else InvalidParameter.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the three dimensions of the standard
[[nodiscard]] constexpr Status validate_image_size(std::uint32_t width, std::uint32_t height,
                                                   std::uint32_t bands) noexcept {
    const bool ok = width >= kMinWidth && width <= kMaxWidth && height >= kMinHeight &&
                    bands >= kMinBands && bands <= kMaxBands;
    return ok ? Status::Ok : Status::InvalidParameter;
}

/// @req 1.7.2.3.2.2
/// @param[in] bit_depth n.
/// @return Ok when n is 1 to 16, else InvalidParameter.
[[nodiscard]] constexpr Status validate_bit_depth(unsigned bit_depth) noexcept {
    return (bit_depth >= kMinBitDepth && bit_depth <= kMaxBitDepth) ? Status::Ok
                                                                    : Status::InvalidParameter;
}

/// @req 3.2.1
/// @param[in] upshift U.
/// @param[in] downshift D.
/// @return Ok when U and D are 0 to 15 and U - D is at most 5, else InvalidParameter.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): U and D of the standard
[[nodiscard]] constexpr Status validate_shifts(unsigned upshift, unsigned downshift) noexcept {
    if (upshift > kMaxShift || downshift > kMaxShift) {
        return Status::InvalidParameter;
    }
    return (upshift <= downshift + kMaxUpshiftExcess) ? Status::Ok : Status::InvalidParameter;
}

/// @req 4.2.2
/// @param[in] transform_code the value of a SpectralTransform, as read from a header.
/// @return whether it is one of the four transforms.
[[nodiscard]] constexpr bool is_spectral_transform(std::uint8_t transform_code) noexcept {
    return transform_code <= static_cast<std::uint8_t>(SpectralTransform::Aat);
}

/// @req 4.3.2 NTZ = NZ (eq 15), 4.4.2 (eq 17), 4.5.2 (eq 30), 4.6.2 1 <= NTZ <= NZ.
/// @param[in] transform the transform.
/// @param[in] bands NZ, already validated.
/// @param[in] transformed_bands NTZ.
/// @return Ok when NTZ is allowed for the transform, else InvalidParameter.
[[nodiscard]] constexpr Status
validate_transformed_bands(SpectralTransform transform, std::uint32_t bands,
                           std::uint32_t transformed_bands) noexcept {
    if (transform == SpectralTransform::Aat) {
        return (transformed_bands >= 1U && transformed_bands <= bands) ? Status::Ok
                                                                       : Status::InvalidParameter;
    }
    return transformed_bands == bands ? Status::Ok : Status::InvalidParameter;
}

/// @req 5.2.2.3 a), b), c)
/// @param[in] blocks_per_segment S'.
/// @param[in] segments_per_collection R.
/// @param[in] word_size W.
/// @return Ok when S' is 16 to 2^20, R is 1 to 2^16 and W is 1 to 8, else InvalidParameter.
[[nodiscard]] constexpr Status validate_segment_parameters(std::uint32_t blocks_per_segment,
                                                           std::uint32_t segments_per_collection,
                                                           unsigned word_size) noexcept {
    const bool ok = blocks_per_segment >= kMinBlocksPerSegment &&
                    blocks_per_segment <= kMaxBlocksPerSegment &&
                    segments_per_collection >= kMinSegmentsPerCollection &&
                    segments_per_collection <= kMaxSegmentsPerCollection &&
                    word_size >= kMinWordSize && word_size <= kMaxWordSize;
    return ok ? Status::Ok : Status::InvalidParameter;
}

/// @req 4.5.6.2, 4.6.4.1
/// @param[in] region_height F.
/// @return Ok when F is 1, 2, 4, 8, 16 or 32, else InvalidParameter.
[[nodiscard]] constexpr Status validate_region_height(unsigned region_height) noexcept {
    const bool ok = region_height >= 1U && region_height <= kMaxRegionHeight &&
                    (region_height & (region_height - 1U)) == 0U;
    return ok ? Status::Ok : Status::InvalidParameter;
}

/// @param[in] width NX, already validated.
/// @return ceil(NX / 8): the number of columns of 8 x 8 blocks.
[[nodiscard]] constexpr std::uint64_t block_columns(std::uint32_t width) noexcept {
    return internal::ceil_div(width, kBlockSide);
}

/// @param[in] height NY, already validated.
/// @return ceil(NY / 8): the number of rows of 8 x 8 blocks.
[[nodiscard]] constexpr std::uint64_t block_rows(std::uint32_t height) noexcept {
    return internal::ceil_div(height, kBlockSide);
}

/// @req 5.2.2.3 d) Equation 92: a collection covers whole block rows.
/// @param[in] width NX, already validated.
/// @param[in] blocks_per_segment S', already validated.
/// @param[in] segments_per_collection R, already validated.
/// @return whether (S' R) mod ceil(NX / 8) = 0.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the parameters of equations 92 and 93
[[nodiscard]] constexpr bool
collection_has_whole_rows(std::uint32_t width, std::uint32_t blocks_per_segment,
                          std::uint32_t segments_per_collection) noexcept {
    const std::uint64_t blocks =
        static_cast<std::uint64_t>(blocks_per_segment) * segments_per_collection;
    return (blocks % block_columns(width)) == 0U;
}

/// @req 5.2.2.3 e) Equation 93: a region does not cross a collection boundary.
/// The constraint is required for F = 16 and F = 32
/// only, as the text says; for F up to 8 the rows of a collection (a multiple of 8) always hold
/// whole regions.
/// @param[in] width NX, already validated.
/// @param[in] blocks_per_segment S', already validated.
/// @param[in] segments_per_collection R, already validated, with equation 92 holding.
/// @param[in] region_height F, already validated.
/// @return whether F is 1 to 8, or (8 R S' / ceil(NX / 8)) mod F = 0.
[[nodiscard]] constexpr bool region_fits_collection(std::uint32_t width,
                                                    std::uint32_t blocks_per_segment,
                                                    std::uint32_t segments_per_collection,
                                                    unsigned region_height) noexcept {
    if (region_height < kMinConstrainedRegionHeight) {
        return true;
    }
    const std::uint64_t rows =
        (static_cast<std::uint64_t>(kBlockSide) * segments_per_collection * blocks_per_segment) /
        block_columns(width);
    return (rows % region_height) == 0U;
}
// NOLINTEND(bugprone-easily-swappable-parameters)

/// @req 5.2.2.3 d), e)
/// @param[in] params parameters whose other fields are valid.
/// @return Ok when equation 92 holds and, for the POT and the AAT, equation 93 holds too, else
///         InvalidParameter.
[[nodiscard]] constexpr Status validate_collection_constraints(const CubeParams &params) noexcept {
    if (!collection_has_whole_rows(params.width, params.blocks_per_segment,
                                   params.segments_per_collection)) {
        return Status::InvalidParameter;
    }
    if (uses_regions(params.transform) &&
        !region_fits_collection(params.width, params.blocks_per_segment,
                                params.segments_per_collection, params.region_height)) {
        return Status::InvalidParameter;
    }
    return Status::Ok;
}

/// Checks every limit and relation of the standard for the parameters of one image.
///
/// @param[in] params the parameters. The transform may hold any value of its type.
/// @return Ok when all are allowed, else InvalidParameter. The checks run in the order of
///         validate_image_size, validate_bit_depth, validate_shifts, validate_transformed_bands,
///         validate_segment_parameters, validate_region_height (POT and AAT only) and
///         validate_collection_constraints; the first that fails decides.
[[nodiscard]] constexpr Status validate_cube_params(const CubeParams &params) noexcept {
    if (!is_spectral_transform(static_cast<std::uint8_t>(params.transform))) {
        return Status::InvalidParameter;
    }
    Status status = validate_image_size(params.width, params.height, params.bands);
    if (status == Status::Ok) {
        status = validate_bit_depth(params.bit_depth);
    }
    if (status == Status::Ok) {
        status = validate_shifts(params.upshift, params.downshift);
    }
    if (status == Status::Ok) {
        status =
            validate_transformed_bands(params.transform, params.bands, params.transformed_bands);
    }
    if (status == Status::Ok) {
        status = validate_segment_parameters(params.blocks_per_segment,
                                             params.segments_per_collection, params.word_size);
    }
    if (status == Status::Ok && uses_regions(params.transform)) {
        status = validate_region_height(params.region_height);
    }
    if (status == Status::Ok) {
        status = validate_collection_constraints(params);
    }
    return status;
}

namespace internal {

/// Asserts that parameters are allowed.
///
/// @param[in] params the parameters; validate_cube_params() must return Ok for them.
constexpr void assert_valid_params([[maybe_unused]] const CubeParams &params) noexcept {
    assert_precondition(validate_cube_params(params) == Status::Ok);
}

/// Asserts that a bit depth is allowed.
///
/// @param[in] bit_depth n; must be 1 to 16.
constexpr void assert_bit_depth_in_range([[maybe_unused]] unsigned bit_depth) noexcept {
    assert(bit_depth >= kMinBitDepth && bit_depth <= kMaxBitDepth);
}

/// Asserts that a transform has regions.
///
/// @param[in] params the parameters; the transform must be the POT or the AAT.
constexpr void assert_has_regions([[maybe_unused]] const CubeParams &params) noexcept {
    assert_precondition(uses_regions(params.transform));
}

} // namespace internal

/// @param[in] params valid parameters.
/// @return ceil(NX / 8) ceil(NY / 8): the number of 8 x 8 blocks of one band (122.0 pads the
///         band to whole blocks).
[[nodiscard]] constexpr std::uint64_t blocks_per_band(const CubeParams &params) noexcept {
    internal::assert_valid_params(params);
    return block_columns(params.width) * block_rows(params.height);
}

/// @param[in] params valid parameters.
/// @return the number of coded segments of one band: ceil(blocks per band / S').
[[nodiscard]] constexpr std::uint64_t segments_per_band(const CubeParams &params) noexcept {
    return internal::ceil_div(blocks_per_band(params), params.blocks_per_segment);
}

/// @req 5.3.2 a) Equation 94.
/// @param[in] params valid parameters.
/// @return the number of blocks of the last segment of a band, ((ceil(NX/8) ceil(NY/8) - 1)
///         mod S') + 1, 1 to S'. Every other segment has S' blocks.
[[nodiscard]] constexpr std::uint64_t last_segment_blocks(const CubeParams &params) noexcept {
    return ((blocks_per_band(params) - 1U) % params.blocks_per_segment) + 1U;
}

/// @param[in] params valid parameters.
/// @return the number of collections: ceil(segments per band / R), at least 1.
[[nodiscard]] constexpr std::uint64_t collection_count(const CubeParams &params) noexcept {
    return internal::ceil_div(segments_per_band(params), params.segments_per_collection);
}

/// @req 5.2.2.2 Equation 91.
/// @param[in] params valid parameters.
/// @return R', the number of segments per band in the last collection: ((ceil(segments per
///         band) - 1) mod R) + 1, 1 to R. Every other collection has R.
[[nodiscard]] constexpr std::uint64_t last_collection_segments(const CubeParams &params) noexcept {
    return ((segments_per_band(params) - 1U) % params.segments_per_collection) + 1U;
}

/// @req 5.2.2.3 d) Note 1: the area of a collection is a rectangle that covers the whole width.
/// @param[in] params valid parameters.
/// @return the rows of the image that a collection covers, 8 R S' / ceil(NX / 8) (the last one
///         may cover fewer).
[[nodiscard]] constexpr std::uint64_t collection_rows(const CubeParams &params) noexcept {
    internal::assert_valid_params(params);
    return (static_cast<std::uint64_t>(kBlockSide) * params.segments_per_collection *
            params.blocks_per_segment) /
           block_columns(params.width);
}

/// @req 5.4.4.2.2 Equation 95.
/// @param[in] params valid parameters whose transform has regions.
/// @return K, the number of regions of a collection (all but the last): 8 R S' / (F ceil(NX/8)).
[[nodiscard]] constexpr std::uint64_t regions_per_collection(const CubeParams &params) noexcept {
    internal::assert_has_regions(params);
    return collection_rows(params) / params.region_height;
}

/// @req 4.5.6.2 Equation 74.
/// @param[in] params valid parameters whose transform has regions.
/// @return the number of regions of the image, ceil(NY / F).
[[nodiscard]] constexpr std::uint64_t region_count(const CubeParams &params) noexcept {
    internal::assert_has_regions(params);
    internal::assert_valid_params(params);
    return internal::ceil_div(params.height, params.region_height);
}

/// @req 5.4.4.2.2 Equation 96.
/// @param[in] params valid parameters whose transform has regions.
/// @return K', the number of regions of the last collection: ((ceil(NY / F) - 1) mod K) + 1.
[[nodiscard]] constexpr std::uint64_t last_collection_regions(const CubeParams &params) noexcept {
    return ((region_count(params) - 1U) % regions_per_collection(params)) + 1U;
}

/// @req 5.4.4.2.3 Equation 97.
/// @param[in] params valid parameters whose transform has regions.
/// @param[in] region r, the index of a region, below region_count().
/// @return i, the index of the collection that holds region r: floor(r / K).
[[nodiscard]] constexpr std::uint64_t collection_of_region(const CubeParams &params,
                                                           std::uint64_t region) noexcept {
    internal::assert_precondition(region < region_count(params));
    return region / regions_per_collection(params);
}

/// @req 1.7.2.3.2.3 Equations 9 and 10.
/// @param[in] value a sample value.
/// @param[in] bit_depth n, 1 to 16.
/// @param[in] is_signed whether the samples are signed.
/// @return whether the value is a sample of an image with that depth and signedness.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a value, a depth and a sign
[[nodiscard]] constexpr bool sample_in_range(std::int64_t value, unsigned bit_depth,
                                             bool is_signed) noexcept {
    internal::assert_bit_depth_in_range(bit_depth);
    const std::int64_t span = power_of_two(bit_depth);
    if (is_signed) {
        return value >= -(span / 2) && value < span / 2;
    }
    return value >= 0 && value < span;
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_CUBE_PARAMS_HPP
