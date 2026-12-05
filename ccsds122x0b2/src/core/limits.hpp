// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_LIMITS_HPP
#define CCSDS122X0B2_CORE_LIMITS_HPP

// Hardware-ready core (C++17). Ranges of the inputs and parameters of CCSDS 122.0-B-2, each with
// the clause that sets it. Values that the standard does not set, and that this implementation
// adds, say so.

#include <cstdint>

namespace ccsds122 {

/// @req 3.2.4 Smallest image width, in pixels.
inline constexpr std::uint32_t kMinImageWidth = 17U;
/// @req 3.2.4 Largest image width, in pixels: 2^20.
inline constexpr std::uint32_t kMaxImageWidth = 1U << 20U;
/// @req 3.2.4 Smallest number of rows of an image.
inline constexpr std::uint32_t kMinImageHeight = 17U;
/// Not in the standard (3.2.4 sets no maximum number of rows): this implementation counts rows in
/// 32 bits, so the largest height is the largest multiple of 8 that a 32-bit counter holds, which
/// keeps the padded height in 32 bits too.
inline constexpr std::uint32_t kMaxImageHeight = 0xFFFFFFF8U;
/// Not in the standard: the smallest pixel bit depth. The header field cannot hold 0 (4.2.5.2.5).
inline constexpr std::uint32_t kMinPixelBitDepth = 1U;
/// @req 3.2.1 table 3-1 Largest pixel bit depth of the integer DWT, signed or unsigned.
inline constexpr std::uint32_t kMaxPixelBitDepthInteger = 25U;
/// @req 3.2.1 table 3-1 Largest pixel bit depth of the float DWT, unsigned pixels.
inline constexpr std::uint32_t kMaxPixelBitDepthFloatUnsigned = 27U;
/// @req 3.2.1 table 3-1 Largest pixel bit depth of the float DWT, signed pixels.
inline constexpr std::uint32_t kMaxPixelBitDepthFloatSigned = 28U;

/// @req 3.2.5 Image dimensions are padded to a multiple of this number of pixels.
inline constexpr std::uint32_t kPaddingMultiple = 8U;
/// @req 3.7 Number of levels of the 2-D DWT.
inline constexpr unsigned kDwtLevels = 3U;
/// @req 3.7 Number of subbands after three levels: 3n + 1.
inline constexpr unsigned kSubbandCount = 10U;
/// @req 4.1 Number of coefficients of a block: one DC and 63 AC.
inline constexpr unsigned kBlockCoefficients = 64U;
/// @req 4.1 Number of AC coefficients of a block.
inline constexpr unsigned kBlockAcCoefficients = 63U;

/// @req 4.1 Smallest number of blocks S of a segment that is not the last of its image.
inline constexpr std::uint32_t kMinSegmentBlocks = 16U;
/// @req 4.1 Largest number of blocks S of a segment: 2^20.
inline constexpr std::uint32_t kMaxSegmentBlocks = 1U << 20U;
/// @req 4.1 Smallest number of blocks of the last segment of an image.
inline constexpr std::uint32_t kMinLastSegmentBlocks = 1U;
/// @req 4.1 Number of blocks of a gaggle (the last gaggle of a segment may be shorter).
inline constexpr std::uint32_t kGaggleBlocks = 16U;

/// @req 4.2.2.2.4 Largest BitDepthDC; the field holds BitDepthDC mod 32, so 32 is sent as 0
/// (4.2.2.2.4).
inline constexpr std::uint32_t kMaxBitDepthDc = 32U;
/// @req 4.2.2.2.5 Largest BitDepthAC (a five-bit field).
inline constexpr std::uint32_t kMaxBitDepthAc = 31U;
/// @req 4.2.3.2.1 Largest SegByteLimit: 2^27, sent as 0.
inline constexpr std::uint32_t kMaxSegByteLimit = 1U << 27U;
/// @req 4.2.5.2.8 Largest code word length, in bytes.
inline constexpr unsigned kMaxCodeWordBytes = 8U;
/// @req 4.2.5.2.10 Largest exponent of a subband weight: weights are 2^0 to 2^3.
inline constexpr unsigned kMaxWeightExponent = 3U;

/// @req 4.2.2.2 Bytes of Part 1A.
inline constexpr unsigned kPart1aBytes = 3U;
/// @req 4.2.2.3 Bytes of Part 1B.
inline constexpr unsigned kPart1bBytes = 1U;
/// @req 4.2.3 Bytes of Part 2.
inline constexpr unsigned kPart2Bytes = 5U;
/// @req 4.2.4 Bytes of Part 3.
inline constexpr unsigned kPart3Bytes = 3U;
/// @req 4.2.5 Bytes of Part 4.
inline constexpr unsigned kPart4Bytes = 8U;
/// @req 4.2.1 Bytes of a header with every part present.
inline constexpr unsigned kMaxHeaderBytes = 20U;

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_LIMITS_HPP
