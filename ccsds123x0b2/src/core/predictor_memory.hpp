// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_PREDICTOR_MEMORY_HPP
#define CCSDS123X0B2_CORE_PREDICTOR_MEMORY_HPP

// Hardware-ready core (C++17). All the state of the predictor that grows with the image, where it
// lives and how large it is. The caller owns the four arrays.
//
// Sample representatives and central local differences are kept in windows: each is an array of
// `bands` * `rows` * NX elements, and the element of (z, y, x) is at
//     (((z & band_mask) * rows) + (y & row_mask)) * NX + x.
// A mask is either all ones (the window holds every band or every frame, so nothing wraps) or
// one less than a power of two (a ring that reuses its slots). The processing order only selects
// the two windows; the calculations address the arrays by (z, y, x) whatever the order is.
//
//   BI order (any M). All bands finish frame y before any starts frame y + 1, and at one (y, x)
//   they are processed by increasing z.
//     representatives:     every band, the last 2 frames
//     central differences: a ring of at least P + 1 bands, 1 frame
//     weights:             one vector per band
//   BSQ order. A band is finished before the next one starts.
//     representatives:     a ring of 2 bands (the narrow local sums of the first frame read the
//                          previous band), every frame
//     central differences: a ring of at least P + 1 bands, every frame
//     weights:             one vector, initialized at the start of each band

#include <ccsds123x0b2/core/array_view.hpp>
#include <ccsds123x0b2/core/encoding_params.hpp>
#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/limits.hpp>
#include <ccsds123x0b2/core/symbol.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace ccsds123 {

/// The weight vector Wz(t) of one band (4.6.2). Weights of local differences that the band does
/// not use stay zero. Each weight is an (Omega + 3)-bit signed integer, at most 22 bits.
struct WeightVector {
    std::array<std::int32_t, kDirectionalDifferences> directional = {}; ///< N, W, NW
    /// Entry i - 1 is the weight of the central local difference of band z - i.
    std::array<std::int32_t, kMaxPredictionBands> central = {};
};

/// The error limit values in force (4.8.2): one entry per band for band-dependent limits; entry
/// 0 holds A* or R* for band-independent ones.
struct ErrorLimitPair {
    std::uint16_t absolute = 0;
    std::uint16_t relative = 0;
};

/// A window of one value per sample, see the comment at the top of this file.
struct WindowShape {
    std::uint32_t bands = 1;
    std::uint32_t rows = 1;
    std::uint32_t band_mask = 0;
    std::uint32_t row_mask = 0;
};

/// Mask of a window dimension that holds every value of its coordinate.
inline constexpr std::uint32_t kEveryValue = 0xFFFFFFFFU;

/// The shapes of the four memories.
struct PredictorMemoryLayout {
    std::uint32_t nx = 1;
    WindowShape representatives;         ///< sample representatives s''z(t), 4.9
    WindowShape central_differences;     ///< central local differences dz(t), 4.5.1
    std::uint32_t weight_count = 1;      ///< number of weight vectors
    std::uint32_t weight_mask = 0;       ///< weight vector of band z: z & weight_mask
    std::uint32_t error_limit_count = 1; ///< one per band
};

/// @param[in] shape a window.
/// @param[in] nx the image width.
/// @return the number of elements of the window.
[[nodiscard]] inline std::uint64_t window_size(const WindowShape &shape,
                                               std::uint32_t nx) noexcept {
    return std::uint64_t{shape.bands} * shape.rows * nx;
}

/// @param[in] shape a window.
/// @param[in] nx the image width.
/// @param[in] at coordinates of a sample that the window holds.
/// @return the element number of that sample.
[[nodiscard]] inline std::size_t window_index(const WindowShape &shape, std::uint32_t nx,
                                              const Position &at) noexcept {
    const std::size_t line =
        std::size_t{at.z & shape.band_mask} * shape.rows + std::size_t{at.y & shape.row_mask};
    return line * nx + at.x;
}

namespace internal {

/// @param[in] value 1 to 2^31.
/// @return the smallest power of two that is not below value.
[[nodiscard]] inline std::uint32_t next_power_of_two(std::uint32_t value) noexcept {
    std::uint32_t power = 1U;
    for (unsigned i = 0; i < 31U; ++i) {
        if (power < value) {
            power <<= 1U;
        }
    }
    return power;
}

/// A ring of `slots` slots over a coordinate that takes `extent` values.
///
/// @param[in] slots a power of two.
/// @param[in] extent the number of values of the coordinate.
/// @return the number of slots to store: no more than the coordinate has values.
[[nodiscard]] inline std::uint32_t ring_size(std::uint32_t slots, std::uint32_t extent) noexcept {
    return slots < extent ? slots : extent;
}

} // namespace internal

/// @param[in] image a valid image.
/// @param[in] prediction_bands P, 0 to 15.
/// @param[in] order the processing order.
/// @return the shapes of the memories that the predictor needs.
[[nodiscard]] inline PredictorMemoryLayout
make_predictor_memory_layout(const ImageParams &image, unsigned prediction_bands,
                             SampleOrder order) noexcept {
    const std::uint32_t ring = internal::next_power_of_two(prediction_bands + 1U);
    PredictorMemoryLayout layout;
    layout.nx = image.nx;
    layout.error_limit_count = image.nz;
    layout.central_differences.bands = internal::ring_size(ring, image.nz);
    layout.central_differences.band_mask = ring - 1U;
    if (order == SampleOrder::BandSequential) {
        layout.representatives.bands = internal::ring_size(2U, image.nz);
        layout.representatives.band_mask = 1U;
        layout.representatives.rows = image.ny;
        layout.representatives.row_mask = kEveryValue;
        layout.central_differences.rows = image.ny;
        layout.central_differences.row_mask = kEveryValue;
        layout.weight_count = 1U;
        layout.weight_mask = 0U;
    } else {
        layout.representatives.bands = image.nz;
        layout.representatives.band_mask = kEveryValue;
        layout.representatives.rows = internal::ring_size(2U, image.ny);
        layout.representatives.row_mask = 1U;
        layout.central_differences.rows = 1U;
        layout.central_differences.row_mask = 0U;
        layout.weight_count = image.nz;
        layout.weight_mask = kEveryValue;
    }
    return layout;
}

/// The memories of the predictor. Their contents need no initialization: the predictor writes
/// every element before it reads it.
struct PredictorMemory {
    ArrayView<Sample> representatives;      ///< window_size() of the representative window
    ArrayView<Sample> central_differences;  ///< window_size() of the difference window
    ArrayView<WeightVector> weights;        ///< weight_count entries
    ArrayView<ErrorLimitPair> error_limits; ///< error_limit_count entries
};

/// @param[in] memory memories provided by the caller.
/// @param[in] layout the shapes that are needed.
/// @return whether each memory is large enough.
[[nodiscard]] inline bool memory_suffices(const PredictorMemory &memory,
                                          const PredictorMemoryLayout &layout) noexcept {
    return memory.representatives.size() >= window_size(layout.representatives, layout.nx) &&
           memory.central_differences.size() >=
               window_size(layout.central_differences, layout.nx) &&
           memory.weights.size() >= layout.weight_count &&
           memory.error_limits.size() >= layout.error_limit_count;
}

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_PREDICTOR_MEMORY_HPP
