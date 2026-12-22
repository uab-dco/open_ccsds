// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_LIMITS_HPP
#define CCSDS122X1B1_CORE_LIMITS_HPP

// Hardware-ready core (C++17). Ranges of the inputs and parameters of CCSDS 122.1-B-1, each with
// the clause that sets it. "Clause" numbers are those of the Blue Book (September 2017, EC1).

#include <cstdint>

namespace ccsds122x1 {

/// @req 1.7.2.3.1.3 Smallest image width NX, in samples (Table A-1 item 3).
inline constexpr std::uint32_t kMinWidth = 17U;
/// @req 1.7.2.3.1.3 Largest image width NX: 2^16.
inline constexpr std::uint32_t kMaxWidth = 65536U;
/// @req 1.7.2.3.1.3 Smallest image height NY.
inline constexpr std::uint32_t kMinHeight = 17U;
/// Largest image height NY that this implementation accepts: the largest value of its 32-bit
/// field. The standard sets no maximum (1.7.2.3.1.3 note).
inline constexpr std::uint32_t kMaxHeight = 0xFFFFFFFFU;
/// @req 1.7.2.3.1.3 Smallest number of bands NZ.
inline constexpr std::uint32_t kMinBands = 1U;
/// @req 1.7.2.3.1.3 Largest number of bands NZ: 2^16.
inline constexpr std::uint32_t kMaxBands = 65536U;
/// @req 1.7.2.3.2.2 Smallest bit depth n of an input image.
inline constexpr unsigned kMinBitDepth = 1U;
/// @req 1.7.2.3.2.2 Largest bit depth n of an input image.
inline constexpr unsigned kMaxBitDepth = 16U;

/// @req 3.2.1 Largest upshift U and largest downshift D; the smallest of each is 0.
inline constexpr unsigned kMaxShift = 15U;
/// @req 3.2.1 Largest difference U - D.
inline constexpr unsigned kMaxUpshiftExcess = 5U;

/// @req 5.2.2.3 a) Smallest number of 8 x 8 blocks per segment S'.
inline constexpr std::uint32_t kMinBlocksPerSegment = 16U;
/// @req 5.2.2.3 a) Largest number of blocks per segment S': 2^20.
inline constexpr std::uint32_t kMaxBlocksPerSegment = 1048576U;
/// @req 5.2.2.3 b) Smallest number of segments per band in a collection R.
inline constexpr std::uint32_t kMinSegmentsPerCollection = 1U;
/// @req 5.2.2.3 b) Largest number of segments per band in a collection R: 2^16.
inline constexpr std::uint32_t kMaxSegmentsPerCollection = 65536U;
/// @req 5.2.2.3 c) Smallest output word size W, in bytes.
inline constexpr unsigned kMinWordSize = 1U;
/// @req 5.2.2.3 c) Largest output word size W, in bytes.
inline constexpr unsigned kMaxWordSize = 8U;

/// @req 4.5.6.2 Largest region height F; the values allowed are the powers of two up to it.
inline constexpr unsigned kMaxRegionHeight = 32U;
/// @req 5.2.2.3 e) Smallest region height that needs the constraint of equation 93.
inline constexpr unsigned kMinConstrainedRegionHeight = 16U;
/// @req 4.5.4.2 Smallest arithmetic precision Omega of the POT.
inline constexpr unsigned kMinOmega = 9U;
/// @req 4.5.4.2 Largest arithmetic precision Omega of the POT.
inline constexpr unsigned kMaxOmega = 16U;
/// Largest scaling factor Psi of the AAT. 4.6.3.2.1 says 32, Table A-5 and the 5-bit field say
/// 31: the smaller value is used.
inline constexpr unsigned kMaxPsi = 31U;

/// @req 4.4.4.1 Number of levels of the IWT.
inline constexpr unsigned kIwtLevels = 5U;
/// @req 5.2.2.1 Side of the blocks that 122.0 codes, in samples.
inline constexpr std::uint32_t kBlockSide = 8U;

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_LIMITS_HPP
