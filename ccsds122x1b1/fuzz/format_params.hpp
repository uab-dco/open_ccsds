// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_params, described once for the harness (parse) and for the case generator
// (serialize). Fixed record of 32 bytes, little endian; parsing never fails (bytes past the end
// read as zero).
//
//   0      mode        value % 2: 0 the fields as they are (so that every limit can be crossed);
//                      1 the fields reduced to values that satisfy every constraint of the
//                      standard (see coerce())
//   1-4    width       NX
//   5-8    height      NY
//   9-12   bands       NZ
//   13-16  tbands      NTZ
//   17     depth       n
//   18     signed      0 or not
//   19     upshift     U
//   20     downshift   D
//   21     transform   0 identity, 1 IWT, 2 POT, 3 AAT; other values are not a transform
//   22-25  sprime      S'
//   26-29  segments    R
//   30     word        W
//   31     region      F
#ifndef CCSDS122X1B1_FUZZ_FORMAT_PARAMS_HPP
#define CCSDS122X1B1_FUZZ_FORMAT_PARAMS_HPP

#include "../../common/fuzz/format_field.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <span>
#include <vector>

namespace inputfmt::params {

inline constexpr std::size_t kRecordSize = 32;

inline constexpr Field kMode{.offset = 0, .size = 1};
inline constexpr Field kWidth{.offset = 1, .size = 4};
inline constexpr Field kHeight{.offset = 5, .size = 4};
inline constexpr Field kBands{.offset = 9, .size = 4};
inline constexpr Field kTransformedBands{.offset = 13, .size = 4};
inline constexpr Field kDepth{.offset = 17, .size = 1};
inline constexpr Field kSigned{.offset = 18, .size = 1};
inline constexpr Field kUpshift{.offset = 19, .size = 1};
inline constexpr Field kDownshift{.offset = 20, .size = 1};
inline constexpr Field kTransform{.offset = 21, .size = 1};
inline constexpr Field kBlocksPerSegment{.offset = 22, .size = 4};
inline constexpr Field kSegmentsPerCollection{.offset = 26, .size = 4};
inline constexpr Field kWordSize{.offset = 30, .size = 1};
inline constexpr Field kRegionHeight{.offset = 31, .size = 1};

static_assert(tiles(std::array{kMode, kWidth, kHeight, kBands, kTransformedBands, kDepth, kSigned,
                               kUpshift, kDownshift, kTransform, kBlocksPerSegment,
                               kSegmentsPerCollection, kWordSize, kRegionHeight},
                    kRecordSize));

/// The parameters as numbers, whatever their values.
struct Record {
    bool structured = false;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t bands = 0;
    std::uint32_t transformed_bands = 0;
    std::uint32_t depth = 0;
    bool is_signed = false;
    std::uint32_t upshift = 0;
    std::uint32_t downshift = 0;
    std::uint32_t transform = 0;
    std::uint32_t blocks_per_segment = 0;
    std::uint32_t segments_per_collection = 0;
    std::uint32_t word_size = 0;
    std::uint32_t region_height = 0;
};

/// @param[in] transform a transform code.
/// @return whether it is the POT (2) or the AAT (3).
[[nodiscard]] inline bool has_regions(std::uint32_t transform) {
    return transform == 2U || transform == 3U;
}

/// Reduces the fields to values that satisfy every constraint: NX 17 to 2^16, NY 17 to 20016,
/// NZ 1 to 2^16, n 1 to 16, U 0 to 15, D from max(0, U - 5) to 15, S' 16 to 2^20, W 1 to 8,
/// F a power of two up to 32, NTZ = NZ (1 to NZ for the AAT), and R the smallest multiple that
/// satisfies equations 92 and, where F is 16 or 32 on a transform with regions, 93 (then
/// multiplied by a factor that keeps R at most 2^16).
///
/// @param[in] in the fields as read.
/// @return the reduced fields.
[[nodiscard]] inline Record coerce(const Record &in) {
    Record out = in;
    out.width = 17U + (in.width % (65536U - 16U));
    out.height = 17U + (in.height % 20000U);
    out.bands = 1U + (in.bands % 65536U);
    out.transform = in.transform % 4U;
    out.transformed_bands =
        out.transform == 3U ? 1U + (in.transformed_bands % out.bands) : out.bands;
    out.depth = 1U + (in.depth % 16U);
    out.upshift = in.upshift % 16U;
    out.downshift = std::max(in.downshift % 16U, out.upshift > 5U ? out.upshift - 5U : 0U);
    out.blocks_per_segment = 16U + (in.blocks_per_segment % (1048576U - 15U));
    out.word_size = 1U + (in.word_size % 8U);
    out.region_height = 1U << (in.region_height % 6U);
    const std::uint32_t columns = (out.width + 7U) / 8U;
    const std::uint32_t common = std::gcd(out.blocks_per_segment, columns);
    require(common != 0U);
    const std::uint32_t step = columns / common;
    const std::uint32_t factor =
        (has_regions(out.transform) && out.region_height >= 16U) ? out.region_height / 8U : 1U;
    const std::uint32_t unit = step * factor; // 1 to 8192 * 4
    require(unit != 0U);
    out.segments_per_collection = unit * (1U + (in.segments_per_collection % (65536U / unit)));
    return out;
}

/// @param[in] data any input.
/// @return the fields it stands for, reduced when the mode says so.
[[nodiscard]] inline Record parse(std::span<const std::uint8_t> data) {
    Record in;
    in.structured = get(data, 0, kMode) % 2U == 1U;
    in.width = static_cast<std::uint32_t>(get(data, 0, kWidth));
    in.height = static_cast<std::uint32_t>(get(data, 0, kHeight));
    in.bands = static_cast<std::uint32_t>(get(data, 0, kBands));
    in.transformed_bands = static_cast<std::uint32_t>(get(data, 0, kTransformedBands));
    in.depth = static_cast<std::uint32_t>(get(data, 0, kDepth));
    in.is_signed = get(data, 0, kSigned) != 0U;
    in.upshift = static_cast<std::uint32_t>(get(data, 0, kUpshift));
    in.downshift = static_cast<std::uint32_t>(get(data, 0, kDownshift));
    in.transform = static_cast<std::uint32_t>(get(data, 0, kTransform));
    in.blocks_per_segment = static_cast<std::uint32_t>(get(data, 0, kBlocksPerSegment));
    in.segments_per_collection = static_cast<std::uint32_t>(get(data, 0, kSegmentsPerCollection));
    in.word_size = static_cast<std::uint32_t>(get(data, 0, kWordSize));
    in.region_height = static_cast<std::uint32_t>(get(data, 0, kRegionHeight));
    return in.structured ? coerce(in) : in;
}

/// @param[in] in the fields; in the structured mode they are written as they are (and read back
///               reduced).
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Record &in) {
    std::vector<std::uint8_t> out;
    put(out, 0, kMode, in.structured ? 1U : 0U);
    put(out, 0, kWidth, in.width);
    put(out, 0, kHeight, in.height);
    put(out, 0, kBands, in.bands);
    put(out, 0, kTransformedBands, in.transformed_bands);
    put(out, 0, kDepth, in.depth);
    put(out, 0, kSigned, in.is_signed ? 1U : 0U);
    put(out, 0, kUpshift, in.upshift);
    put(out, 0, kDownshift, in.downshift);
    put(out, 0, kTransform, in.transform);
    put(out, 0, kBlocksPerSegment, in.blocks_per_segment);
    put(out, 0, kSegmentsPerCollection, in.segments_per_collection);
    put(out, 0, kWordSize, in.word_size);
    put(out, 0, kRegionHeight, in.region_height);
    return out;
}

} // namespace inputfmt::params

#endif // CCSDS122X1B1_FUZZ_FORMAT_PARAMS_HPP
