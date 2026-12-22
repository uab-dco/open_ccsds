// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CUBE_CODING_HPP
#define CCSDS122X1B1_CUBE_CODING_HPP

// Library (C++23). Everything the cube encoder and decoder take besides the samples and the bytes:
// the parameters of the standard (CubeParams), the choices that go to the 2D coder (BandCoding),
// the transform's own parameters, the memory of the caller (CubeMemory) and the sizes of that
// memory as a function of the parameters (cube_sizes).
//
// The whole cube is held in memory. Nothing here allocates: the caller makes the
// arrays that cube_sizes() asks for.

#include <ccsds122x0b2/ccsds122.hpp>
#include <ccsds122x1b1/band_coder.hpp>
#include <ccsds122x1b1/core/aat.hpp>
#include <ccsds122x1b1/core/collection_plan.hpp>
#include <ccsds122x1b1/core/cube_params.hpp>
#include <ccsds122x1b1/core/iwt_1d.hpp>
#include <ccsds122x1b1/core/pot_plan.hpp>
#include <ccsds122x1b1/core/pot_region.hpp>
#include <ccsds122x1b1/cube_error.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace ccsds122x1 {

/// Which collections carry the optional Setup Metadata part (5.4.1.3; no clause says which).
enum class SetupMetadataPolicy : std::uint8_t {
    Never,     ///< none: a decoder is told the parameters by other means
    FirstOnly, ///< the first collection only
    Always,    ///< every collection (each is then decodable alone)
};

/// The Q and V of the AAT (4.6.3.2), supplied by the caller. The regions 2^share in a row use the
/// same pair: region r uses group r >> share.
struct AatElements {
    std::span<const std::int32_t> q; ///< groups x NTZ x NZ elements, the matrices row by row
    std::span<const std::int32_t> v; ///< groups x NZ elements
    unsigned share = 0;              ///< 0 to 31
};

/// Everything the cube encoder takes besides the samples. The decoder reads the transform's own
/// parameters (Omega, flip mode, Psi, Q and V) from the headers and ignores them here; it takes
/// the CubeParams, the band coding, and the setup policy only to know what the encoder did.
struct CubeCoding {
    CubeParams cube;                       ///< the parameters of the standard
    BandCoding band;                       ///< what goes to every 2D coder
    unsigned omega = kMinOmega;            ///< POT: the arithmetic precision, 9 to 16
    FlipMode flip_mode = FlipMode::Bypass; ///< POT: bypass or stable
    unsigned psi = 0;                      ///< AAT: the scaling factor, 0 to 31
    AatElements aat;                       ///< AAT: Q and V
    SetupMetadataPolicy setup = SetupMetadataPolicy::Always;
    std::uint8_t user_data = 0; ///< the User-Defined Data field of every Mandatory Metadata
};

/// Where a collection is in the compressed image.
struct CollectionInfo {
    std::size_t offset = 0;       ///< of its first byte
    std::size_t header_bytes = 0; ///< the header, padding included
    std::size_t bytes = 0;        ///< the whole collection
    unsigned omega = 0;           ///< decoder, POT: the Omega that its header says
};

/// The memory of the POT: the plan and the side information of every region of the image.
struct PotMemory {
    std::span<PotOperation> operations;    ///< NZ - 1 (at least 1)
    std::span<std::uint32_t> slots;        ///< NZ
    std::span<std::uint32_t> plan_scratch; ///< 2 NZ
    std::span<std::uint32_t> detail_index; ///< NZ
    std::span<std::int64_t> means;         ///< regions x NZ
    std::span<std::int32_t> b;             ///< regions x (NZ - 1)
    std::span<std::int32_t> c;             ///< regions x (NZ - 1)
    std::span<std::uint8_t> flip;          ///< regions x (NZ - 1)
    std::span<std::uint8_t> last_flips;    ///< NZ - 1 (at least 1): the third piece of a header
};

/// The arrays of the encoder or the decoder. Each must have at least the number of elements that
/// cube_sizes() says; an array that the transform does not use may be empty.
struct CubeMemory {
    std::span<std::int32_t> bands;  ///< encoder: T-down, NTZ x NY x NX
    std::span<std::int32_t> work32; ///< encoder: NZ
    std::span<std::int64_t> work64; ///< a vector or a region of the transform
    PotMemory pot;                  ///< POT
    std::span<std::int32_t> aat_v;  ///< encoder, AAT: the V of a collection, region by region
    std::span<std::int32_t> aat_q;  ///< encoder, AAT: the Q of a collection
    std::span<ccsds122::SegmentInfo> table; ///< encoder: NTZ x segments per band
    std::span<CollectionInfo> collections;  ///< the collections of the image
    std::span<std::size_t> band_offsets;    ///< encoder: where each band starts in `stage`
    std::span<std::uint8_t> stage;          ///< encoder: the coded bands, before the collections
    std::span<BandState> band_states;       ///< decoder: NTZ
    /// The 2D coder: `coefficients` and `real` hold one frame in the encoder and NTZ frames in the
    /// decoder (band after band).
    ccsds122::FrameWorkspace band;
};

/// The number of elements of each array of a CubeMemory.
struct CubeSizes {
    std::size_t bands = 0;
    std::size_t work32 = 0;
    std::size_t work64 = 0;
    std::size_t pot_operations = 0;
    std::size_t pot_bands = 0; ///< NZ: slots, detail_index, last_flips
    std::size_t pot_means = 0;
    std::size_t pot_pairs = 0; ///< b, c and flip
    std::size_t aat_v = 0;
    std::size_t aat_q = 0;
    std::size_t table = 0;
    std::size_t collections = 0;
    std::size_t band_offsets = 0;
    std::size_t band_states = 0;
    std::size_t coefficients = 0;  ///< all the frames
    std::size_t real = 0;          ///< all the frames, float DWT only
    ccsds122::WorkspaceSizes band; ///< of one band of the 2D coder
};

/// The side information that the decoder gives back for the AAT (4.6.3.4: its inverse is
/// user-defined, so it is not applied).
struct AatOutput {
    std::span<std::int32_t> q;   ///< regions x NTZ x NZ: the matrices, row by row
    std::span<std::int32_t> v;   ///< regions x NZ
    std::span<std::uint8_t> psi; ///< one per region
};

/// The number of elements of each array of an AatOutput.
struct AatOutputSizes {
    std::size_t q = 0;
    std::size_t v = 0;
    std::size_t psi = 0;
};

namespace internal {

/// @param[in] coding the coding.
/// @return Ok when the transform's own parameters are valid.
[[nodiscard]] inline Status validate_transform_parameters(const CubeCoding &coding) noexcept {
    const CubeParams &p = coding.cube;
    if (p.transform == SpectralTransform::Pot && !is_valid_omega(coding.omega)) {
        return Status::InvalidParameter;
    }
    if (p.transform != SpectralTransform::Aat) {
        return Status::Ok;
    }
    if (validate_aat_psi(coding.psi) != Status::Ok || coding.aat.share > 31U) {
        return Status::InvalidParameter;
    }
    const std::uint64_t groups =
        (region_count(p) + (std::uint64_t{1} << coding.aat.share) - 1U) >> coding.aat.share;
    const std::uint64_t matrix = std::uint64_t{p.transformed_bands} * p.bands;
    const bool fits =
        coding.aat.q.size() >= groups * matrix && coding.aat.v.size() >= groups * p.bands;
    return fits ? Status::Ok : Status::InvalidParameter;
}

} // namespace internal

/// @req 5.2.2.3, 5.3.2 Checks the parameters of a coding: the limits of the standard, K at most
/// 65535, the 2D coder's own limits for the band image, and (encoder) the transform's
/// parameters and the sizes of Q and V.
///
/// @param[in] coding the coding.
/// @param[in] decoder whether the coding is for the decoder (the transform's parameters are then
/// not checked: the headers carry them).
/// @return Ok, or InvalidParameter.
[[nodiscard]] inline Status validate_coding(const CubeCoding &coding, bool decoder) noexcept {
    Status status = validate_cube_params(coding.cube);
    if (status == Status::Ok) {
        status = validate_region_counts(coding.cube);
    }
    if (status == Status::Ok) {
        status = validate_band_frame(band_frame(coding.cube, coding.band));
    }
    if (status == Status::Ok && !decoder) {
        status = internal::validate_transform_parameters(coding);
    }
    return status;
}

namespace internal {

/// @param[in] p valid parameters.
/// @return the elements of work64 that a vector or a region needs.
[[nodiscard]] inline std::size_t work64_size(const CubeParams &p) noexcept {
    switch (p.transform) {
    case SpectralTransform::Identity:
        return p.bands;
    case SpectralTransform::Iwt:
        return std::size_t{p.bands} + iwt_scratch_size(p.bands);
    case SpectralTransform::Pot: // the rows of the tallest region
        return static_cast<std::size_t>(std::min<std::uint64_t>(p.region_height, p.height) *
                                        p.width * p.bands);
    default: // SpectralTransform::Aat
        break;
    }
    return p.transformed_bands;
}

/// @param[in] p valid parameters.
/// @param[in,out] sizes receives the sizes of the POT.
inline void pot_sizes(const CubeParams &p, CubeSizes &sizes) noexcept {
    const auto regions = static_cast<std::size_t>(region_count(p));
    sizes.pot_operations = std::max<std::size_t>(p.bands - 1U, 1U);
    sizes.pot_bands = p.bands;
    sizes.pot_means = regions * p.bands;
    sizes.pot_pairs = regions * std::max<std::size_t>(p.bands - 1U, 1U);
}

/// @param[in] p valid parameters.
/// @param[in,out] sizes receives the sizes of the encoder's staging of Q and V.
inline void aat_sizes(const CubeParams &p, CubeSizes &sizes) noexcept {
    const auto regions = static_cast<std::size_t>(region_count(p));
    const std::size_t stored = std::min<std::size_t>(regions_per_collection(p), regions);
    sizes.aat_v = stored * p.bands;
    sizes.aat_q = stored * p.transformed_bands * p.bands;
}

} // namespace internal

/// @param[in] coding a valid coding (validate_coding is Ok).
/// @param[in] decoder whether the arrays are for the decoder (else for the encoder).
/// @return the number of elements of each array.
[[nodiscard]] inline CubeSizes cube_sizes(const CubeCoding &coding, bool decoder) noexcept {
    const CubeParams &p = coding.cube;
    const ccsds122::FrameParams frame = band_frame(p, coding.band);
    CubeSizes sizes;
    sizes.band = ccsds122::workspace_sizes(frame.image, frame.segment_blocks);
    const std::size_t frames = decoder ? p.transformed_bands : 1U;
    sizes.coefficients = frames * sizes.band.coefficients;
    sizes.real = frames * sizes.band.real;
    sizes.work64 = internal::work64_size(p);
    sizes.collections = static_cast<std::size_t>(collection_count(p));
    if (decoder) {
        sizes.band_states = p.transformed_bands;
    } else {
        sizes.bands = std::size_t{p.width} * p.height * p.transformed_bands;
        sizes.work32 = p.bands;
        sizes.table = static_cast<std::size_t>(segments_per_band(p)) * p.transformed_bands;
        sizes.band_offsets = p.transformed_bands;
    }
    if (p.transform == SpectralTransform::Pot) {
        internal::pot_sizes(p, sizes);
    }
    if (p.transform == SpectralTransform::Aat && !decoder) {
        internal::aat_sizes(p, sizes);
    }
    return sizes;
}

/// @param[in] coding a valid coding for the decoder.
/// @return the number of elements of the arrays of AatOutput (regions x NTZ x NZ, regions x NZ,
/// regions), or zeros when the transform is not the AAT.
[[nodiscard]] inline AatOutputSizes aat_output_sizes(const CubeCoding &coding) noexcept {
    const CubeParams &p = coding.cube;
    AatOutputSizes sizes;
    if (p.transform != SpectralTransform::Aat) {
        return sizes;
    }
    const auto regions = static_cast<std::size_t>(region_count(p));
    sizes.q = regions * p.transformed_bands * p.bands;
    sizes.v = regions * p.bands;
    sizes.psi = regions;
    return sizes;
}

namespace internal {

/// @param[in] memory an array of the caller.
/// @param[in] size the number of elements that is needed.
/// @return whether it has them.
template <typename T>
[[nodiscard]] constexpr bool has_room(std::span<T> memory, std::size_t size) noexcept {
    return memory.size() >= size;
}

/// @param[in] mem the memory.
/// @param[in] sizes the sizes of a coding.
/// @return whether the arrays of the 2D coder are large enough for the decoder or the encoder.
[[nodiscard]] inline bool band_memory_fits(const CubeMemory &mem, const CubeSizes &sizes,
                                           bool decoder) noexcept {
    const ccsds122::FrameWorkspace &w = mem.band;
    const bool shared = has_room(w.coefficients, sizes.coefficients) &&
                        has_room(w.scratch, sizes.band.scratch) &&
                        has_room(w.segment, sizes.band.segment) && has_room(w.real, sizes.real) &&
                        has_room(w.real_work, sizes.band.real_work);
    const bool own =
        decoder ? (has_room(w.blocks, sizes.band.blocks) && has_room(w.unknown, sizes.band.segment))
                : has_room(w.history, sizes.band.blocks);
    return shared && own;
}

/// @param[in] mem the memory.
/// @param[in] sizes the sizes of a coding.
/// @return whether the arrays of the POT are large enough.
[[nodiscard]] inline bool pot_memory_fits(const CubeMemory &mem, const CubeSizes &sizes) noexcept {
    const PotMemory &m = mem.pot;
    return has_room(m.operations, sizes.pot_operations) && has_room(m.slots, sizes.pot_bands) &&
           has_room(m.plan_scratch, 2U * sizes.pot_bands) &&
           has_room(m.detail_index, sizes.pot_bands) && has_room(m.means, sizes.pot_means) &&
           has_room(m.b, sizes.pot_pairs) && has_room(m.c, sizes.pot_pairs) &&
           has_room(m.flip, sizes.pot_pairs) && has_room(m.last_flips, sizes.pot_operations);
}

} // namespace internal

/// @param[in] mem the memory of the caller.
/// @param[in] sizes cube_sizes() of the coding.
/// @param[in] decoder whether it is the decoder's.
/// @return whether every array has the elements that the coding needs.
[[nodiscard]] inline bool memory_fits(const CubeMemory &mem, const CubeSizes &sizes,
                                      bool decoder) noexcept {
    const bool common = internal::has_room(mem.work64, sizes.work64) &&
                        internal::has_room(mem.collections, sizes.collections) &&
                        internal::band_memory_fits(mem, sizes, decoder) &&
                        internal::pot_memory_fits(mem, sizes);
    const bool own = decoder ? internal::has_room(mem.band_states, sizes.band_states)
                             : (internal::has_room(mem.bands, sizes.bands) &&
                                internal::has_room(mem.work32, sizes.work32) &&
                                internal::has_room(mem.table, sizes.table) &&
                                internal::has_room(mem.band_offsets, sizes.band_offsets) &&
                                internal::has_room(mem.aat_v, sizes.aat_v) &&
                                internal::has_room(mem.aat_q, sizes.aat_q));
    return common && own;
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CUBE_CODING_HPP
