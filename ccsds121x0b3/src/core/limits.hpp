// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_LIMITS_HPP
#define CCSDS121X0B3_CORE_LIMITS_HPP

// Hardware-ready core (C++17). Ranges of the parameters of CCSDS 121.0-B-3, each with the clause
// that sets it, and the constants of the code tables.

#include <cstdint>

namespace ccsds121 {

/// @req 3.1.6 Smallest sample resolution n, in bits.
inline constexpr std::uint32_t kMinResolution = 1U;
/// @req 3.1.6 Largest sample resolution n, in bits.
inline constexpr std::uint32_t kMaxResolution = 32U;
/// @req 3.1.6 Block sizes J: 8, 16, 32 or 64 samples. The smallest and the largest.
inline constexpr std::uint32_t kMinBlockSize = 8U;
inline constexpr std::uint32_t kMaxBlockSize = 64U;
/// @req 4.3 Smallest reference sample interval r, in blocks.
inline constexpr std::uint32_t kMinReferenceInterval = 1U;
/// @req 4.3 Largest reference sample interval r, in blocks (262144 samples when J = 64).
inline constexpr std::uint32_t kMaxReferenceInterval = 4096U;

/// @req 3.5.2 Number of blocks of a segment of the zero-block option (the last one of an interval
/// or of the input may be smaller).
inline constexpr std::uint32_t kSegmentBlocks = 64U;
/// @req table 3-2 Number of zeros of the FS codeword of the ROS condition.
inline constexpr std::uint32_t kRosZeros = 4U;
/// @req 3.5.3 The ROS condition denotes a remainder of five or more all-zeros blocks: the
/// smallest remainder that it may denote.
inline constexpr std::uint32_t kRosMinBlocks = 5U;
/// @req table 3-2 Largest number of all-zeros blocks that a codeword of the table counts (63).
inline constexpr std::uint32_t kMaxZeroRunCount = 63U;

/// @req table 5-1 Largest number of split-sample options (k = 0 to 29) of any column of the ID
/// table.
inline constexpr unsigned kMaxSplitOptions = 30U;
/// @req table 5-1 Largest number of bits of an ID.
inline constexpr unsigned kMaxIdWidth = 6U;

} // namespace ccsds121

#endif // CCSDS121X0B3_CORE_LIMITS_HPP
