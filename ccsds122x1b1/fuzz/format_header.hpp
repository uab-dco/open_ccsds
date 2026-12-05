// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input formats of fuzz_collection_header and fuzz_side_aat, described once for the harnesses
// (parse) and for the case generators (serialize). Little endian; parsing never fails (bytes past
// the end read as zero). (fuzz_collection_plan uses format_params.hpp; fuzz_side_pot uses
// format_pot_region.hpp.)
//
// fuzz_collection_header: a header made of the Mandatory Metadata, optionally the Setup Metadata,
// some bits that stand for the side information, and the padding; then, optionally, one flipped bit
// or a cut.
//
//   0      mode        0
//   1      user        User-Defined Data
//   2-3    segments    R, 1 + value (1 to 65536)
//   4      flags       bit 0: first collection; bit 1: last collection; bit 2: Setup Metadata
//   present 5-6    bands       NTZ, 1 + value (1 to 65536) 7      upshift     U, value % 16 8
//   downshift   D, value % 16 (the pair may be one that the standard refuses) 9      sample bit 0:
//   signed; bits 1-2: the spectral transform (0 identity, 1 IWT, 2 POT, 3 AAT) 10     depth n, 1 +
//   value % 16 11     word        W, 1 + value % 8 12-13  filler      the number of zero bits that
//   stand for the side information, value % 400 14-15  flip        0xFFFF: none; else the position
//   of the bit to invert in the written header,
//                      value % (length in bits)
//   16     cut        0xFF: none; else the header is read from its first (value % length) bytes
//                      (ignored when a bit is flipped)
//
// fuzz_side_aat: the side information of the AAT of one or more collections.
//
//   0      mode        0
//   1      bands       NZ, 1 + value % 24
//   2      outputs     NTZ, 1 + value % NZ
//   3      psi         value % 32
//   4      height      F = 2^(value % 6)
//   5      regions     K of every collection but the last, 1 + value % 4
//   6      flags       bit 0: repeat; bit 1: extreme elements; bit 2: two collections (the second
//   has
//                      1 + (K - 1) / 2 regions); bit 3: literal elements (4 bytes, as they are)
//   7...   stream      4 bytes per element, taken around the stream, as in format_aat.hpp: first
//   the
//                      elements of V then those of Q of the first stored region of the first
//                      collection, then those of the next, and so on
#ifndef CCSDS122X1B1_FUZZ_FORMAT_HEADER_HPP
#define CCSDS122X1B1_FUZZ_FORMAT_HEADER_HPP

#include "../../common/fuzz/format_field.hpp"
#include "format_aat.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::header {

inline constexpr Field kByte{.offset = 0, .size = 1};
inline constexpr Field kHalf{.offset = 0, .size = 2};
inline constexpr std::uint16_t kNoFlip = 0xFFFF;
inline constexpr std::uint8_t kNoCut = 0xFF;

struct HeaderInput {
    std::uint8_t user = 0;
    std::uint32_t segments = 1;
    bool first = false;
    bool last = false;
    bool setup_present = false;
    std::uint32_t bands = 1;
    unsigned upshift = 0;
    unsigned downshift = 0;
    bool is_signed = false;
    unsigned transform = 0;
    unsigned depth = 1;
    unsigned word = 1;
    unsigned filler = 0;
    std::uint16_t flip = kNoFlip;
    std::uint8_t cut = kNoCut;
};

/// @param[in] data any input.
/// @return the input of fuzz_collection_header.
[[nodiscard]] inline HeaderInput parse_header(std::span<const std::uint8_t> data) {
    HeaderInput in;
    in.user = static_cast<std::uint8_t>(get(data, 1, kByte));
    in.segments = 1U + static_cast<std::uint32_t>(get(data, 2, kHalf));
    const std::uint64_t flags = get(data, 4, kByte);
    in.first = (flags & 1U) != 0U;
    in.last = (flags & 2U) != 0U;
    in.setup_present = (flags & 4U) != 0U;
    in.bands = 1U + static_cast<std::uint32_t>(get(data, 5, kHalf));
    in.upshift = static_cast<unsigned>(get(data, 7, kByte) % 16U);
    in.downshift = static_cast<unsigned>(get(data, 8, kByte) % 16U);
    const std::uint64_t sample = get(data, 9, kByte);
    in.is_signed = (sample & 1U) != 0U;
    in.transform = static_cast<unsigned>((sample >> 1U) & 3U);
    in.depth = 1U + static_cast<unsigned>(get(data, 10, kByte) % 16U);
    in.word = 1U + static_cast<unsigned>(get(data, 11, kByte) % 8U);
    in.filler = static_cast<unsigned>(get(data, 12, kHalf) % 400U);
    in.flip = static_cast<std::uint16_t>(get(data, 14, kHalf));
    in.cut = static_cast<std::uint8_t>(get(data, 16, kByte));
    return in;
}

/// @param[in] in the input.
/// @return the bytes of the file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_header(const HeaderInput &in) {
    require(in.segments >= 1 && in.segments <= 65536 && in.bands >= 1 && in.bands <= 65536 &&
            in.upshift < 16 && in.downshift < 16 && in.transform < 4 && in.depth >= 1 &&
            in.depth <= 16 && in.word >= 1 && in.word <= 8 && in.filler < 400);
    std::vector<std::uint8_t> out;
    put(out, 0, kByte, 0);
    put(out, 1, kByte, in.user);
    put(out, 2, kHalf, in.segments - 1U);
    put(out, 4, kByte, (in.first ? 1U : 0U) | (in.last ? 2U : 0U) | (in.setup_present ? 4U : 0U));
    put(out, 5, kHalf, in.bands - 1U);
    put(out, 7, kByte, in.upshift);
    put(out, 8, kByte, in.downshift);
    put(out, 9, kByte, (in.is_signed ? 1U : 0U) | (in.transform << 1U));
    put(out, 10, kByte, in.depth - 1U);
    put(out, 11, kByte, in.word - 1U);
    put(out, 12, kHalf, in.filler);
    put(out, 14, kHalf, in.flip);
    put(out, 16, kByte, in.cut);
    return out;
}

// ---------------------------------------------------------------------------------------------

/// The side information of the AAT of the collections of an image.
struct AatSideInput {
    std::size_t bands = 1;
    std::size_t outputs = 1;
    unsigned psi = 0;
    unsigned region_height = 1;
    unsigned regions = 1; ///< K
    bool repeat = false;
    bool extreme = false;
    bool two_collections = false;
    bool literal = false;
    /// per collection: the regions it has, then the vectors and matrices it stores
    struct Collection {
        std::uint32_t regions = 1;
        std::vector<std::int32_t> vectors;
        std::vector<std::int32_t> matrices;
    };
    std::vector<Collection> collections;
};

/// @param[in] data any input.
/// @return the input of fuzz_side_aat.
[[nodiscard]] inline AatSideInput parse_aat_side(std::span<const std::uint8_t> data) {
    AatSideInput in;
    in.bands = 1U + static_cast<std::size_t>(get(data, 1, kByte) % 24U);
    in.outputs = 1U + static_cast<std::size_t>(get(data, 2, kByte) % in.bands);
    in.psi = static_cast<unsigned>(get(data, 3, kByte) % 32U);
    in.region_height = 1U << static_cast<unsigned>(get(data, 4, kByte) % 6U);
    in.regions = 1U + static_cast<unsigned>(get(data, 5, kByte) % 4U);
    const std::uint64_t flags = get(data, 6, kByte);
    in.repeat = (flags & 1U) != 0U;
    in.extreme = (flags & 2U) != 0U;
    in.two_collections = (flags & 4U) != 0U;
    in.literal = (flags & 8U) != 0U;
    // The stream starts at byte 7: reuse the reader of format_aat.hpp with its own header offset.
    std::vector<std::uint8_t> shifted(data.begin(), data.end());
    shifted.insert(shifted.begin(), inputfmt::aat::kHeaderBytes - 7U, 0U);
    inputfmt::aat::Stream stream(shifted);
    const std::size_t count = in.two_collections ? 2U : 1U;
    for (std::size_t c = 0; c < count; ++c) {
        AatSideInput::Collection collection;
        collection.regions = (c == 0U) ? in.regions : 1U + (in.regions - 1U) / 2U;
        const std::size_t stored = in.repeat ? 1U : collection.regions;
        const auto element = [&]() {
            const std::uint64_t raw = stream.next_word();
            return static_cast<std::int32_t>(in.literal ? inputfmt::aat::literal_element(raw)
                                                        : inputfmt::aat::element(raw, in.extreme));
        };
        for (std::size_t r = 0; r < stored; ++r) {
            for (std::size_t i = 0; i < in.bands; ++i) {
                collection.vectors.push_back(element());
            }
            for (std::size_t i = 0; i < in.outputs * in.bands; ++i) {
                collection.matrices.push_back(element());
            }
        }
        in.collections.push_back(collection);
    }
    return in;
}

/// @param[in] in the input, with literal elements: the vectors and matrices of its collections.
/// @return the bytes of the file: the header and the 4 bytes of every element.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_aat_side(const AatSideInput &in) {
    require(in.literal && in.bands >= 1 && in.bands <= 24 && in.outputs >= 1 &&
            in.outputs <= in.bands && in.psi < 32 && in.regions >= 1 && in.regions <= 4 &&
            in.region_height >= 1 && in.region_height <= 32 &&
            (in.region_height & (in.region_height - 1U)) == 0U);
    unsigned code = 0;
    while ((1U << code) < in.region_height) {
        ++code;
    }
    std::vector<std::uint8_t> out;
    put(out, 0, kByte, 0);
    put(out, 1, kByte, in.bands - 1U);
    put(out, 2, kByte, in.outputs - 1U);
    put(out, 3, kByte, in.psi);
    put(out, 4, kByte, code);
    put(out, 5, kByte, in.regions - 1U);
    put(out, 6, kByte,
        (in.repeat ? 1U : 0U) | (in.extreme ? 2U : 0U) | (in.two_collections ? 4U : 0U) | 8U);
    std::size_t at = 7;
    for (const AatSideInput::Collection &collection : in.collections) {
        for (std::size_t r = 0; r < (in.repeat ? 1U : collection.regions); ++r) {
            for (std::size_t i = 0; i < in.bands; ++i) {
                put(out, at, Field{.offset = 0, .size = 4},
                    static_cast<std::uint32_t>(collection.vectors[(r * in.bands) + i]));
                at += 4;
            }
            for (std::size_t i = 0; i < in.outputs * in.bands; ++i) {
                put(out, at, Field{.offset = 0, .size = 4},
                    static_cast<std::uint32_t>(
                        collection.matrices[(r * in.outputs * in.bands) + i]));
                at += 4;
            }
        }
    }
    return out;
}

} // namespace inputfmt::header

#endif // CCSDS122X1B1_FUZZ_FORMAT_HEADER_HPP
