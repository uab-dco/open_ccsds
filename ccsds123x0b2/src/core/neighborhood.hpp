// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_NEIGHBORHOOD_HPP
#define CCSDS123X0B2_CORE_NEIGHBORHOOD_HPP

// Hardware-ready core (C++17). The interface between the calculations and the neighboring values
// (figures 4-1 to 4-3): the sample representatives around sample (z, y, x) are fetched here, once,
// into a small record. The calculations see only the record, not where the values are stored.

#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/predictor_memory.hpp>
#include <ccsds123x0b2/core/symbol.hpp>

#include <cstdint>

namespace ccsds123 {

/// Where a sample lies with respect to the edges of the image.
struct Edges {
    bool first_row = true;    ///< y = 0
    bool first_column = true; ///< x = 0
    bool last_column = true;  ///< x = NX - 1
    bool first_band = true;   ///< z = 0
};

/// The sample representatives that the local sum and the directional local differences of
/// sample (z, y, x) use (4.4, 4.5.2). A value that does not exist is zero and is not used.
struct Neighborhood {
    Edges edges;
    Sample west = 0;       ///< s''z,y,x-1; exists when x > 0
    Sample north_west = 0; ///< s''z,y-1,x-1; exists when y > 0 and x > 0
    Sample north = 0;      ///< s''z,y-1,x; exists when y > 0
    Sample north_east = 0; ///< s''z,y-1,x+1; exists when y > 0 and x < NX - 1
    /// s''z-1,y,x-1; fetched when y = 0, x > 0 and z > 0, the only case that uses it (narrow
    /// local sums, equations (21) and (23)).
    Sample previous_band_west = 0;
};

/// @param[in] at coordinates of a sample.
/// @param[in] nx the image width.
/// @return the edges that the sample touches.
[[nodiscard]] inline Edges edges_of(const Position &at, std::uint32_t nx) noexcept {
    Edges edges;
    edges.first_row = at.y == 0U;
    edges.first_column = at.x == 0U;
    edges.last_column = at.x + 1U == nx;
    edges.first_band = at.z == 0U;
    return edges;
}

/// Fetches the neighborhood of a sample.
///
/// @param[in] memory the predictor memories, holding the representatives of every sample that
///            comes before `at` in the processing order of the layout.
/// @param[in] layout the layout of those memories.
/// @param[in] at coordinates of the sample.
/// @return the neighbors.
[[nodiscard]] inline Neighborhood read_neighborhood(const PredictorMemory &memory,
                                                    const PredictorMemoryLayout &layout,
                                                    const Position &at) noexcept {
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): z, y, x as in the standard
    const auto read = [&memory, &layout](std::uint32_t z, std::uint32_t y, std::uint32_t x) {
        Position there;
        there.z = z;
        there.y = y;
        there.x = x;
        return memory.representatives[window_index(layout.representatives, layout.nx, there)];
    };
    Neighborhood around;
    around.edges = edges_of(at, layout.nx);
    const Edges &edges = around.edges;
    if (!edges.first_column) {
        around.west = read(at.z, at.y, at.x - 1U);
    }
    if (!edges.first_row) {
        around.north = read(at.z, at.y - 1U, at.x);
        if (!edges.first_column) {
            around.north_west = read(at.z, at.y - 1U, at.x - 1U);
        }
        if (!edges.last_column) {
            around.north_east = read(at.z, at.y - 1U, at.x + 1U);
        }
    } else if (!edges.first_column && !edges.first_band) {
        around.previous_band_west = read(at.z - 1U, at.y, at.x - 1U);
    }
    return around;
}

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_NEIGHBORHOOD_HPP
