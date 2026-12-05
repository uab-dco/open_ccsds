// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_POT_FLIPS_HPP
#define CCSDS122X1B1_CORE_POT_FLIPS_HPP

// Hardware-ready core (C++17). The flip inputs of all the regions of one collection, from what its
// header carries.
//
// The header carries B and C of every region of the collection and, in stable mode, the flips of
// the last region only (table 5-5). Equation 81 gives the flip of a region from the flip and the
// training parameters of the previous region, and the step is its own inverse: when both B are -1
// and the sign of C changes the flip is toggled, otherwise it is kept. So the flips of the earlier
// regions follow from the last one, going backwards, and the collection can be inverted without the
// previous one. This is the interpretation used, at one named point: derive_collection_flips.

#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/pot_plan.hpp>
#include <ccsds122x1b1/core/pot_region.hpp>
#include <ccsds122x1b1/core/status.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>

namespace ccsds122x1 {

/// What is known about the region before the first region of a collection.
enum class FlipContinuity : std::uint8_t {
    /// The first region of the image: its flip is false (equation 81, r = 0).
    First,
    /// The previous collection was not seen: nothing is checked.
    Unknown,
    /// The previous collection was seen: the flip of the first region must follow equation 81 from
    /// it.
    Continues
};

/// The flip inputs of every region of a collection.
///
/// @req 4.5.7.5 Equation 81, 5.4.4.3.5 Table 5-5
/// @param[in] plan the multilevel structure.
/// @param[in] mode the flip mode of the header.
/// @param[in] regions the number of regions of the collection (K or K'), at least 1.
/// @param[in] b the training parameters B of every region, by operation: b[r * (NZ - 1) + k].
/// @param[in] c the training parameters C, laid out the same way.
/// @param[in] last_flips the (NZ - 1) flips of the last region, by operation (stable mode; ignored
///            in the bypass mode).
/// @param[in] continuity what is known about the region before the first one.
/// @param[in] previous the B, C and flips of the last region of the previous collection, by
///            operation, when `continuity` is Continues; else it may be null.
/// @param[out] flips regions x (NZ - 1) values, laid out like `b`: the flip of every region.
/// @return Ok, or InvalidCodedData when the flip of the first region does not agree with
///         `continuity`.
inline Status derive_collection_flips(const PotPlan &plan, FlipMode mode, std::uint32_t regions,
                                      ArrayView<const std::int32_t> b,
                                      ArrayView<const std::int32_t> c,
                                      ArrayView<const std::uint8_t> last_flips,
                                      FlipContinuity continuity, const PotSideInfo *previous,
                                      ArrayView<std::uint8_t> flips) noexcept {
    const std::size_t operations = plan.operations.size();
    assert(regions >= 1U && flips.size() >= static_cast<std::size_t>(regions) * operations);
    assert(b.size() >= static_cast<std::size_t>(regions) * operations && c.size() >= b.size());
    assert(continuity != FlipContinuity::Continues || previous != nullptr);
    for (std::size_t k = 0; k < operations; ++k) {
        bool flip = mode == FlipMode::Stable && last_flips[k] != 0U;
        for (std::uint32_t r = regions; r > 0U; --r) { // from the last region to the first
            const std::size_t at = (static_cast<std::size_t>(r - 1U) * operations) + k;
            flips[at] = flip ? 1U : 0U;
            if (r > 1U && mode == FlipMode::Stable) {
                // The flip of the region before is the same unless equation 81 toggled it.
                const bool toggled = next_flip(mode, true, b[at - operations], c[at - operations],
                                               false, b[at], c[at]);
                flip = toggled ? !flip : flip;
            }
        }
        if (continuity == FlipContinuity::First && flips[k] != 0U) {
            return Status::InvalidCodedData;
        }
        if (continuity == FlipContinuity::Continues) {
            const bool expected = next_flip(mode, true, previous->b[k], previous->c[k],
                                            previous->flip[k] != 0U, b[k], c[k]);
            if (expected != (flips[k] != 0U)) {
                return Status::InvalidCodedData;
            }
        }
    }
    return Status::Ok;
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_POT_FLIPS_HPP
