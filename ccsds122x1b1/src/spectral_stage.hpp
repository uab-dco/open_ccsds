// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_SPECTRAL_STAGE_HPP
#define CCSDS122X1B1_SPECTRAL_STAGE_HPP

// Library (C++23). The chain of 3.2 and section 4 over a whole cube in memory: the upshift, one of
// the four spectral transforms (on every spectral vector, or on every region), the downshift into
// the pixel range of the 2D coder, and the way back (the informative undo of the downshift, the
// inverse transform, the undo of the upshift). The pieces are those of `core/`; this file only
// loops over the cube.
//
// Layout: band sequential, sample (x, y) of band z at z * NX * NY + y * NX + x. The samples of the
// transforms are `int64_t` throughout (the standard asks for no more than 35 bits in the POT and
// the library does not choose a narrower type per case).

#include <ccsds122x1b1/core/aat.hpp>
#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/collection_plan.hpp>
#include <ccsds122x1b1/core/identity_transform.hpp>
#include <ccsds122x1b1/core/iwt_1d.hpp>
#include <ccsds122x1b1/core/pot_plan.hpp>
#include <ccsds122x1b1/core/pot_region.hpp>
#include <ccsds122x1b1/core/shift_stage.hpp>
#include <ccsds122x1b1/cube_coding.hpp>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace ccsds122x1 {

namespace internal {

/// What the forward stages share.
struct ForwardContext {
    const CubeCoding &coding;            ///< the coding
    std::span<const std::int32_t> input; ///< I, NZ bands
    const CubeMemory &mem;               ///< the memory
    BandRange range;                     ///< the samples that the 2D coder takes
    std::size_t plane = 0;               ///< NX x NY
};

/// @tparam T the element type.
/// @param[in] data the first element.
/// @param[in] size the number of elements.
/// @return a view of them.
template <typename T>
[[nodiscard]] inline ArrayView<T> view_of(T *data, std::size_t size) noexcept {
    return ArrayView<T>(data, size);
}

/// @param[in] mem the POT memory.
/// @param[in] p valid parameters.
/// @return the plan of NZ sequences, built in the memory (the detail index too).
[[nodiscard]] inline PotPlan make_pot_plan(const PotMemory &mem, const CubeParams &p) noexcept {
    const PotPlan plan =
        build_pot_plan(p.bands, view_of(mem.operations.data(), mem.operations.size()),
                       view_of(mem.slots.data(), mem.slots.size()),
                       view_of(mem.plan_scratch.data(), mem.plan_scratch.size()));
    build_detail_index(plan, view_of(mem.detail_index.data(), mem.detail_index.size()));
    return plan;
}

/// @param[in] mem the POT memory.
/// @param[in] p valid parameters.
/// @param[in] region the region r.
/// @return the side information of that region, in the memory.
[[nodiscard]] inline PotSideInfo pot_region_info(const PotMemory &mem, const CubeParams &p,
                                                 std::uint64_t region) noexcept {
    const std::size_t pairs = p.bands - 1U;
    const auto at = static_cast<std::size_t>(region);
    PotSideInfo info;
    info.means = view_of(mem.means.data() + (at * p.bands), std::size_t{p.bands});
    info.b = view_of(mem.b.data() + (at * pairs), pairs);
    info.c = view_of(mem.c.data() + (at * pairs), pairs);
    info.flip = view_of(mem.flip.data() + (at * pairs), pairs);
    return info;
}

/// @param[in] input the input image.
/// @param[in] p valid parameters.
/// @return Ok when it has NZ bands of samples of n bits; InvalidParameter otherwise.
[[nodiscard]] inline Status check_input(std::span<const std::int32_t> input,
                                        const CubeParams &p) noexcept {
    const std::size_t count = std::size_t{p.width} * p.height * p.bands;
    if (input.size() < count) {
        return Status::InvalidParameter;
    }
    const bool inside = std::all_of(
        input.begin(), input.begin() + static_cast<std::ptrdiff_t>(count),
        [&p](std::int32_t sample) { return sample_in_range(sample, p.bit_depth, p.is_signed); });
    return inside ? Status::Ok : Status::InvalidParameter;
}

/// Runs a transform of one spectral vector over every pixel.
///
/// @tparam Apply a callable (pixel index) -> bool, that reads the NZ upshifted samples from
/// work32 and leaves the NTZ transformed samples in work64; false when one does not fit.
/// @param[in] c the context.
/// @param[in] apply the transform.
/// @return nothing; SampleRange when a transformed sample does not fit the 2D coder.
template <typename Apply>
[[nodiscard]] inline std::expected<void, Error> forward_vectors(const ForwardContext &c,
                                                                Apply apply) noexcept {
    const CubeParams &p = c.coding.cube;
    for (std::size_t i = 0; i < c.plane; ++i) {
        for (std::size_t z = 0; z < p.bands; ++z) {
            c.mem.work32[z] = upshift_sample(c.input[(z * c.plane) + i], p.upshift);
        }
        if (!apply(i)) {
            return std::unexpected(Error::SampleRange);
        }
        for (std::size_t z = 0; z < p.transformed_bands; ++z) {
            if (!downshift_sample_in_range(c.mem.work64[z], p.downshift, c.range.low, c.range.high,
                                           c.mem.bands[(z * c.plane) + i])) {
                return std::unexpected(Error::SampleRange);
            }
        }
    }
    return {};
}

/// @param[in] c the context.
/// @return the identity transform (4.3) of every vector, then the downshift.
[[nodiscard]] inline std::expected<void, Error> forward_identity(const ForwardContext &c) noexcept {
    const std::size_t bands = c.coding.cube.bands;
    return forward_vectors(c, [&c, bands](std::size_t) {
        identity_transform<std::int64_t>(
            view_of(static_cast<const std::int32_t *>(c.mem.work32.data()), bands),
            view_of(c.mem.work64.data(), bands));
        return true;
    });
}

/// @param[in] c the context.
/// @return the five-level IWT (4.4) of every vector, then the downshift.
[[nodiscard]] inline std::expected<void, Error> forward_iwt(const ForwardContext &c) noexcept {
    const std::size_t bands = c.coding.cube.bands;
    return forward_vectors(c, [&c, bands](std::size_t) {
        std::copy_n(c.mem.work32.begin(), bands, c.mem.work64.begin());
        iwt_forward_five<std::int64_t>(
            view_of(c.mem.work64.data(), bands),
            view_of(c.mem.work64.data() + bands, iwt_scratch_size(bands)));
        return true;
    });
}

/// @param[in] c the context.
/// @return the affine operation (4.6.3) of every vector, then the downshift; SampleRange also when
/// a sum of equation 86 does not fit 64 bits.
[[nodiscard]] inline std::expected<void, Error> forward_aat(const ForwardContext &c) noexcept {
    const CubeParams &p = c.coding.cube;
    const AatElements &e = c.coding.aat;
    const std::size_t nz = p.bands;
    const std::size_t matrix = std::size_t{p.transformed_bands} * nz;
    return forward_vectors(c, [&](std::size_t pixel) {
        const std::size_t row = pixel / p.width;
        const std::size_t group = (row / p.region_height) >> e.share;
        const ArrayView<const std::int32_t> v(e.v.data() + (group * nz), nz);
        const ArrayView<const std::int32_t> x(c.mem.work32.data(), nz);
        for (std::size_t j = 0; j < p.transformed_bands; ++j) {
            const ArrayView<const std::int32_t> q(e.q.data() + (group * matrix) + (j * nz), nz);
            if (!aat_try_output_sample(q, v, x, c.coding.psi, c.mem.work64[j])) {
                return false;
            }
        }
        return true;
    });
}

/// @param[in] c the context.
/// @param[in] plan the plan of the POT.
/// @param[in] region the region r.
/// @param[in] data the NZ sequences of the region, in the slots.
/// @return the upshifted samples of the region in the slots of the plan's input sequences.
inline void load_region(const ForwardContext &c, std::uint64_t region,
                        ArrayView<std::int64_t> data) noexcept {
    const CubeParams &p = c.coding.cube;
    const auto length = static_cast<std::size_t>(region_row_count(p, region)) * p.width;
    const auto first = static_cast<std::size_t>(region_first_row(p, region)) * p.width;
    for (std::size_t z = 0; z < p.bands; ++z) {
        for (std::size_t k = 0; k < length; ++k) {
            data[(z * length) + k] = upshift_sample(c.input[(z * c.plane) + first + k], p.upshift);
        }
    }
}

/// Asserts that a component of the POT fits the 2D coder after the downshift. It always does: a
/// sample less its mean is below 2^(n+U) in magnitude; over the valid Omega, B and C a pairwise
/// operation takes the principal to at most 1.003 and the detail to at most 2.5 times the larger of
/// its inputs; only principals go on, through at most 16 levels. So an output stays below 3 x
/// 2^(n+U-D), at most 3 x 2^21, and the 25 bits or more of a signed band end at 2^24.
///
/// @param[in] fits what downshift_sample_in_range() said; must be true.
inline void assert_component_fits([[maybe_unused]] bool fits) noexcept { assert(fits); }

/// @param[in] c the context.
/// @param[in] plan the plan of the POT.
/// @param[in] region the region r.
/// @param[in] data the NZ output sequences of the region, in the slots.
inline void store_region(const ForwardContext &c, const PotPlan &plan, std::uint64_t region,
                         ArrayView<const std::int64_t> data) noexcept {
    const CubeParams &p = c.coding.cube;
    const auto length = static_cast<std::size_t>(region_row_count(p, region)) * p.width;
    const auto first = static_cast<std::size_t>(region_first_row(p, region)) * p.width;
    for (std::size_t z = 0; z < p.bands; ++z) {
        const std::size_t slot = plan.output_slots[z];
        for (std::size_t k = 0; k < length; ++k) {
            const bool fits = downshift_sample_in_range(data[(slot * length) + k], p.downshift,
                                                        c.range.low, c.range.high,
                                                        c.mem.bands[(z * c.plane) + first + k]);
            assert_component_fits(fits);
        }
    }
}

/// @param[in] c the context.
/// Applies the POT (4.5) to every region, then the downshift; the side information of every region
/// is left in the POT memory.
inline void forward_pot(const ForwardContext &c) noexcept {
    const CubeParams &p = c.coding.cube;
    const PotPlan plan = make_pot_plan(c.mem.pot, p);
    const bool stable = c.coding.flip_mode == FlipMode::Stable;
    for (std::uint64_t r = 0; r < region_count(p); ++r) {
        const auto length = static_cast<std::size_t>(region_row_count(p, r)) * p.width;
        const ArrayView<std::int64_t> data(c.mem.work64.data(), std::size_t{p.bands} * length);
        load_region(c, r, data);
        const PotSideInfo info = pot_region_info(c.mem.pot, p, r);
        PotSideInfo previous;
        if (stable && r > 0U) {
            previous = pot_region_info(c.mem.pot, p, r - 1U);
        }
        const Status status =
            pot_region_forward<std::int64_t>(plan, data, length, c.coding.omega, c.coding.flip_mode,
                                             (stable && r > 0U) ? &previous : nullptr, info);
        assert_precondition(status == Status::Ok); // a valid coding has a valid Omega
        store_region(c, plan, r, ArrayView<const std::int64_t>(data.data(), data.size()));
    }
}

} // namespace internal

/// @req 3.2.2, 3.2.3, 4.3 to 4.6 The upshift, the spectral transform and the downshift of a whole
/// cube: I to T-down.
///
/// @param[in] coding a valid coding (validate_coding is Ok).
/// @param[in] input NX x NY x NZ samples of n bits, band after band.
/// @param[in] mem the memory (cube_sizes); `bands` receives T-down, and for the POT the pot arrays
/// receive the side information of every region.
/// @return nothing; InvalidParameter for a sample outside n bits or an input that is too short;
/// SampleRange when a sample of T-down does not fit the pixel depth of the 2D coder.
[[nodiscard]] inline std::expected<void, Error>
spectral_forward(const CubeCoding &coding, std::span<const std::int32_t> input,
                 const CubeMemory &mem) noexcept {
    const CubeParams &p = coding.cube;
    if (internal::check_input(input, p) != Status::Ok) {
        return std::unexpected(Error::InvalidParameter);
    }
    const internal::ForwardContext c{.coding = coding,
                                     .input = input,
                                     .mem = mem,
                                     .range = band_range(p, coding.band),
                                     .plane = std::size_t{p.width} * p.height};
    switch (p.transform) {
    case SpectralTransform::Identity:
        return internal::forward_identity(c);
    case SpectralTransform::Iwt:
        return internal::forward_iwt(c);
    case SpectralTransform::Pot:
        internal::forward_pot(c); // its components always fit
        return {};
    default: // SpectralTransform::Aat
        break;
    }
    return internal::forward_aat(c);
}

namespace internal {

/// What the inverse stages share.
struct InverseContext {
    const CubeParams &params;      ///< the parameters
    std::span<std::int32_t> image; ///< T-down on entry (NTZ bands), I on return
    const CubeMemory &mem;         ///< the memory
    std::size_t plane = 0;         ///< NX x NY
    bool lossless = false;         ///< T-down is that of an encoder, so that every value of I-up
                                   ///< must be 2^U times a sample of n bits
    bool refused = false;          ///< a value was not
};

/// @req 3.2.2 eq. 11 Notes a value of the upshifted image that no input gives.
/// @param[in,out] c the context.
/// @param[in] value a value of I-up.
inline void check_input_value(InverseContext &c, std::int64_t value) noexcept {
    const std::int64_t weight = power_of_two(c.params.upshift);
    const std::int64_t half = power_of_two(c.params.bit_depth - 1U);
    const std::int64_t low = c.params.is_signed ? -half : 0;
    const std::int64_t high = c.params.is_signed ? half - 1 : (2 * half) - 1;
    c.refused =
        c.refused ||
        (c.lossless && (value % weight != 0 || value < low * weight || value > high * weight));
}

/// @req 3.2.2 note 2, 3.2.3 note 3 (informative) The sample of I from a value of the upshifted
/// image: [2^-U x], clipped to the n bits of the input, as the 2D decoder clips its pixels.
/// @param[in] p the parameters.
/// @param[in] value a value of I-up (any 64-bit value).
/// @return the sample.
[[nodiscard]] inline std::int32_t restore_sample(const CubeParams &p, std::int64_t value) noexcept {
    const std::int64_t saturated = std::clamp<std::int64_t>(
        value, std::numeric_limits<std::int32_t>::min(), std::numeric_limits<std::int32_t>::max());
    const std::int64_t shifted =
        inverse_upshift_sample(static_cast<std::int32_t>(saturated), p.upshift);
    const std::int64_t half = power_of_two(p.bit_depth - 1U);
    const std::int64_t low = p.is_signed ? -half : 0;
    const std::int64_t high = p.is_signed ? half - 1 : (2 * half) - 1;
    return static_cast<std::int32_t>(std::clamp(shifted, low, high));
}

/// @param[in] c the context.
/// @return the inverse of the identity transform: the undo of the downshift and of the upshift.
inline void inverse_identity(InverseContext &c) noexcept {
    const std::size_t count = c.plane * c.params.bands;
    for (std::size_t i = 0; i < count; ++i) {
        const std::int64_t value = inverse_downshift_sample(c.image[i], c.params.downshift);
        check_input_value(c, value);
        c.image[i] = restore_sample(c.params, value);
    }
}

/// @param[in] c the context.
/// @return the inverse IWT (4.4) of every vector.
inline void inverse_iwt(InverseContext &c) noexcept {
    const CubeParams &p = c.params;
    const std::size_t bands = p.bands;
    for (std::size_t i = 0; i < c.plane; ++i) {
        for (std::size_t z = 0; z < bands; ++z) {
            c.mem.work64[z] = inverse_downshift_sample(c.image[(z * c.plane) + i], p.downshift);
        }
        iwt_inverse_five<std::int64_t>(
            view_of(c.mem.work64.data(), bands),
            view_of(c.mem.work64.data() + bands, iwt_scratch_size(bands)));
        for (std::size_t z = 0; z < bands; ++z) {
            check_input_value(c, c.mem.work64[z]);
            c.image[(z * c.plane) + i] = restore_sample(p, c.mem.work64[z]);
        }
    }
}

/// @param[in] c the context.
/// @param[in] plan the plan of the POT.
/// @param[in] region the region r.
/// @param[in] omega the Omega of the collection of the region.
/// @return the inverse POT of one region; InvalidCodedData when its samples are not those of a
/// region that a compressor made.
[[nodiscard]] inline Status inverse_region(InverseContext &c, const PotPlan &plan,
                                           std::uint64_t region, unsigned omega) noexcept {
    const CubeParams &p = c.params;
    const auto length = static_cast<std::size_t>(region_row_count(p, region)) * p.width;
    const auto first = static_cast<std::size_t>(region_first_row(p, region)) * p.width;
    const ArrayView<std::int64_t> data(c.mem.work64.data(), std::size_t{p.bands} * length);
    for (std::size_t z = 0; z < p.bands; ++z) {
        const std::size_t slot = plan.output_slots[z];
        for (std::size_t k = 0; k < length; ++k) {
            data[(slot * length) + k] =
                inverse_downshift_sample(c.image[(z * c.plane) + first + k], p.downshift);
        }
    }
    const Status status = pot_region_inverse_checked<std::int64_t>(
        plan, data, length, omega, pot_region_info(c.mem.pot, p, region));
    if (status != Status::Ok) {
        return status;
    }
    for (std::size_t z = 0; z < p.bands; ++z) {
        for (std::size_t k = 0; k < length; ++k) {
            check_input_value(c, data[(z * length) + k]);
            c.image[(z * c.plane) + first + k] = restore_sample(p, data[(z * length) + k]);
        }
    }
    return Status::Ok;
}

/// @param[in] c the context.
/// @param[in] regions the regions of the collections that were read, from the first.
/// @param[in] collections the collections of the image (the Omega of each is in them).
/// @return the inverse POT of the regions that have side information; the rows of the others are
/// set to zero. InvalidCodedData when a region cannot be inverted.
[[nodiscard]] inline Status inverse_pot(InverseContext &c, std::uint64_t regions) noexcept {
    const CubeParams &p = c.params;
    const PotPlan plan = make_pot_plan(c.mem.pot, p);
    for (std::uint64_t r = 0; r < region_count(p); ++r) {
        if (r < regions) {
            const unsigned omega = c.mem.collections[collection_of_region(p, r)].omega;
            const Status status = inverse_region(c, plan, r, omega);
            if (status != Status::Ok) {
                return status;
            }
            continue;
        }
        const auto first = static_cast<std::size_t>(region_first_row(p, r)) * p.width;
        const auto length = static_cast<std::size_t>(region_row_count(p, r)) * p.width;
        for (std::size_t z = 0; z < p.bands; ++z) {
            std::fill_n(c.image.begin() + static_cast<std::ptrdiff_t>((z * c.plane) + first),
                        length, 0);
        }
    }
    return Status::Ok;
}

} // namespace internal

/// @req 3.2, 4.3 to 4.5 The way back of spectral_forward() for the identity, the IWT and the POT:
/// the undo of the downshift (2^D times, approximate when D > 0, informative), the inverse
/// transform, and the undo of the upshift. The inverse of the AAT is user-defined (4.6.3.4) and is
/// not applied by the caller.
///
/// @param[in] params valid parameters, whose transform is not the AAT.
/// @param[in,out] image T-down (NTZ = NZ bands) on entry; I on return.
/// @param[in] mem the memory; the POT arrays hold the side information of the regions, and
/// `collections[c].omega` the Omega of each collection.
/// @param[in] regions the regions (from the first) whose side information was read: all of them
/// when every collection was; the rows of the others are set to zero.
/// @param[in] lossless whether T-down is exactly what an encoder had (every bit known, integer DWT,
/// D = 0): then a value of I-up that no input of n bits gives is refused.
/// @return Ok; InvalidCodedData when the POT cannot invert a region or, when `lossless`, a value
/// is one that no input gives.
[[nodiscard]] inline Status spectral_inverse(const CubeParams &params,
                                             std::span<std::int32_t> image, const CubeMemory &mem,
                                             std::uint64_t regions,
                                             bool lossless = false) noexcept {
    internal::InverseContext c{.params = params,
                               .image = image,
                               .mem = mem,
                               .plane = std::size_t{params.width} * params.height,
                               .lossless = lossless};
    Status status = Status::Ok;
    internal::assert_precondition(params.transform != SpectralTransform::Aat); // no inverse here
    switch (params.transform) {
    case SpectralTransform::Identity:
        internal::inverse_identity(c);
        break;
    case SpectralTransform::Iwt:
        internal::inverse_iwt(c);
        break;
    default: // SpectralTransform::Pot
        status = internal::inverse_pot(c, regions);
        break;
    }
    return status == Status::Ok && c.refused ? Status::InvalidCodedData : status;
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_SPECTRAL_STAGE_HPP
