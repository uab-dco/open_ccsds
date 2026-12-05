// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The conversion of the blocks of the harnesses to the blocks of the independent reference model
// (reference/blocks.hpp). Test code, not library code.
#ifndef CCSDS122X0B2_FUZZ_REFERENCE_BRIDGE_HPP
#define CCSDS122X0B2_FUZZ_REFERENCE_BRIDGE_HPP

#include "reference/segment.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace testing122 {

/// @param[in] values the 64 coefficients of a block in the order of block_position.
/// @return the block of the reference model.
inline reference::Block reference_block(const std::array<std::int32_t, 64> &values) {
    reference::Block block;
    block.dc = values[0];
    for (std::size_t i = 0; i < 3; ++i) {
        block.parent[i] = values[1 + i];
        for (std::size_t m = 0; m < 4; ++m) {
            block.child[i][m] = values[4 + 4 * i + m];
            for (std::size_t j = 0; j < 4; ++j) {
                block.grand[i][j][m] = values[16 + 16 * i + 4 * j + m];
            }
        }
    }
    return block;
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_REFERENCE_BRIDGE_HPP
