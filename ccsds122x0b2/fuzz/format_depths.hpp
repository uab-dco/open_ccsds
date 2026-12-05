// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_depths, described once for the harness (parse) and for the case generator
// (serialize). Mode 0xFF runs the exhaustive checks (the other bytes are ignored); else:
//
//   0      mode    0xFF: exhaustive; anything else: one segment
//   1      blocks  S - 1, mod 40: S from 1 to 40
//   2      flags   bit 0: optimum selection (OptACSelect)
//   3...   blocks  10 bytes each, as many as S (missing bytes read as zero): the position of one AC
//                  coefficient (1 byte, 1 + value mod 63), the shift (1 byte, mod 32), the AC
//                  coefficient (4 bytes, signed, little endian, shifted right by the shift; the
//                  value -2^31 is read as -2^31 + 1) and the DC coefficient (4 bytes, signed). All
//                  other AC coefficients of the block are zero.
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_DEPTHS_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_DEPTHS_HPP

#include "../../common/fuzz/format_field.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::depths {

inline constexpr std::uint8_t kEveryMode = 0xFF;
inline constexpr std::size_t kRecordSize = 10;

inline constexpr Field kMode{.offset = 0, .size = 1};
inline constexpr Field kBlocks{.offset = 1, .size = 1};
inline constexpr Field kFlags{.offset = 2, .size = 1};
inline constexpr std::size_t kRecordsOffset = 3;
inline constexpr Field kPosition{.offset = 0, .size = 1};
inline constexpr Field kShift{.offset = 1, .size = 1};
inline constexpr Field kAc{.offset = 2, .size = 4};
inline constexpr Field kDc{.offset = 6, .size = 4};

/// What a block holds: one AC coefficient and the DC coefficient.
struct BlockContent {
    unsigned position = 1; ///< 1 to 63
    std::int32_t ac = 0;   ///< the value at that position, not -2^31
    std::int32_t dc = 0;
};

struct Input {
    bool every = false;
    bool optimum = false;
    std::vector<BlockContent> blocks; ///< 1 to 40
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    const auto mode = static_cast<std::uint8_t>(get(data, 0, kMode));
    if (mode == kEveryMode) {
        in.every = true;
        return in;
    }
    const std::size_t count = 1U + static_cast<std::size_t>(get(data, 0, kBlocks) % 40U);
    in.optimum = (get(data, 0, kFlags) & 1U) != 0U;
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t base = kRecordsOffset + kRecordSize * i;
        BlockContent block;
        block.position = 1U + static_cast<unsigned>(get(data, base, kPosition) % 63U);
        const auto shift = static_cast<unsigned>(get(data, base, kShift) % 32U);
        const auto raw =
            static_cast<std::int32_t>(static_cast<std::uint32_t>(get(data, base, kAc)));
        block.ac = raw == INT32_MIN ? INT32_MIN + 1 : (raw >> shift);
        block.dc = static_cast<std::int32_t>(static_cast<std::uint32_t>(get(data, base, kDc)));
        in.blocks.push_back(block);
    }
    return in;
}

/// @param[in] in a case; every AC value is not -2^31.
/// @return the bytes of the input file (shift 0); parse(serialize(in)) is in.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out;
    if (in.every) {
        put(out, 0, kMode, kEveryMode);
        return out;
    }
    require(!in.blocks.empty() && in.blocks.size() <= 40);
    put(out, 0, kMode, 0);
    put(out, 0, kBlocks, in.blocks.size() - 1U);
    put(out, 0, kFlags, in.optimum ? 1U : 0U);
    for (std::size_t i = 0; i < in.blocks.size(); ++i) {
        const std::size_t base = kRecordsOffset + kRecordSize * i;
        require(in.blocks[i].position >= 1 && in.blocks[i].position <= 63 &&
                in.blocks[i].ac != INT32_MIN);
        put(out, base, kPosition, in.blocks[i].position - 1U);
        put(out, base, kShift, 0);
        put(out, base, kAc, static_cast<std::uint32_t>(in.blocks[i].ac));
        put(out, base, kDc, static_cast<std::uint32_t>(in.blocks[i].dc));
    }
    return out;
}

} // namespace inputfmt::depths

#endif // CCSDS122X0B2_FUZZ_FORMAT_DEPTHS_HPP
