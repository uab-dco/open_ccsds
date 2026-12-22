// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_SYMBOL_HPP
#define CCSDS123X0B2_CORE_SYMBOL_HPP

// Hardware-ready core (C++17). The elements of the entropy coder input sequence (5.4.1): what
// travels between the predictor and the entropy coder, in both directions.

#include <cstdint>

namespace ccsds123 {

/// Coordinates of a sample (3.2): band z, frame y, position x in the frame line.
struct Position {
    std::uint32_t z = 0;
    std::uint32_t y = 0;
    std::uint32_t x = 0;
};

/// What an element of the entropy coder input sequence is. @req 5.4.1
enum class SlotKind : std::uint8_t {
    MappedIndex,        ///< a mapped quantizer index delta_z(t)
    AbsoluteErrorLimit, ///< A* or a_z, only with periodic error limit updating
    RelativeErrorLimit, ///< R* or r_z, only with periodic error limit updating
};

/// A place of the entropy coder input sequence: everything about an element except its value.
struct Slot {
    SlotKind kind = SlotKind::MappedIndex;
    /// For a mapped index, the sample. For an error limit: at.z is the band of a_z or r_z (0 for
    /// the band-independent A* or R*), at.y is the first frame of the update period the value
    /// belongs to (period number at.y / 2^u), and at.x is 0.
    Position at;
};

/// An element of the entropy coder input sequence.
struct Symbol {
    Slot slot;
    std::uint32_t value = 0; ///< below 2^D for a mapped index, below 2^DA or 2^DR for a limit
};

/// @param[in] slot a place of the sequence.
/// @return whether it holds the first mapped index of its band, delta_z(0), which every entropy
///         coder with per-band statistics treats apart (5.4.3.2.4.2, 5.4.3.3.5.1.3).
[[nodiscard]] inline bool is_first_index_of_band(const Slot &slot) noexcept {
    return slot.kind == SlotKind::MappedIndex && slot.at.y == 0U && slot.at.x == 0U;
}

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_SYMBOL_HPP
