// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_zero_block, described once for the harness (parse) and for the case
// generator (serialize).
//
//   0      mode      0xFF: every run in every segment size; 0xFE: a stream of codewords;
//                    otherwise value % 2: 0 blocks of an input, 1 one run
//   blocks (mode 0)
//     1-2  r         1 + value % 4096, the reference sample interval
//     3-4  blocks    K = value % 1025, the number of blocks of the input
//     5... flags     bit (i % 8) of byte (i / 8) is set when block i is not all zeros; bits past
//                    the end of the input are 0, so blocks default to all zeros
//   one run (mode 1)
//     1    count     1 + value % 64
//     2    left      the larger of count and 1 + value % 64: the blocks left in the segment
//   stream (mode 0xFE)
//     1    left      1 + value % 64, the blocks left in the segment
//     2    trim      the stream ends (value % 8) bits before the end of its last byte
//     3... stream    at most kMaxStreamBytes bytes
#ifndef CCSDS121X0B3_FUZZ_FORMAT_ZERO_BLOCK_HPP
#define CCSDS121X0B3_FUZZ_FORMAT_ZERO_BLOCK_HPP

#include "format_cursor.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::zero_block {

inline constexpr std::uint8_t kEveryMode = 0xFF;
inline constexpr std::uint8_t kStreamMode = 0xFE;
inline constexpr std::size_t kMaxStreamBytes = 1024;
inline constexpr std::uint32_t kMaxBlocks = 1024;

enum class Mode : std::uint8_t { Blocks, Run, Every, Stream };

/// A coded stream that may end inside a byte.
struct Stream {
    std::vector<std::uint8_t> bytes;
    std::uint8_t trim = 0; ///< 0 to 7; no effect on an empty stream
    /// @return the number of bits of the stream.
    [[nodiscard]] std::size_t bit_count() const {
        return bytes.empty() ? 0 : bytes.size() * 8 - trim;
    }
};

struct Input {
    Mode mode = Mode::Blocks;
    std::uint32_t interval = 1U; ///< r (mode Blocks)
    std::uint32_t blocks = 0U;   ///< K (mode Blocks)
    std::vector<bool> nonzero;   ///< K flags (mode Blocks): true when the block is not all zeros
    std::uint32_t count = 1U;    ///< mode Run
    std::uint32_t left = 1U;     ///< modes Run and Stream
    Stream stream;               ///< mode Stream
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    spec::Cursor cursor(data);
    Input in;
    const auto mode = static_cast<std::uint8_t>(cursor.next(spec::kByte));
    if (mode == kEveryMode) {
        in.mode = Mode::Every;
    } else if (mode == kStreamMode) {
        in.mode = Mode::Stream;
        in.left = 1U + static_cast<std::uint32_t>(cursor.next(spec::kByte) % 64U);
        in.stream.trim = static_cast<std::uint8_t>(cursor.next(spec::kByte) % 8U);
        const std::span<const std::uint8_t> rest = cursor.rest();
        const std::size_t size = std::min(rest.size(), kMaxStreamBytes);
        in.stream.bytes.assign(rest.begin(), rest.begin() + static_cast<std::ptrdiff_t>(size));
    } else if (mode % 2 == 1) {
        in.mode = Mode::Run;
        in.count = 1U + static_cast<std::uint32_t>(cursor.next(spec::kByte) % 64U);
        in.left =
            std::max(in.count, 1U + static_cast<std::uint32_t>(cursor.next(spec::kByte) % 64U));
    } else {
        in.interval = 1U + static_cast<std::uint32_t>(cursor.next(spec::kHalf) % 4096U);
        in.blocks = static_cast<std::uint32_t>(cursor.next(spec::kHalf) % (kMaxBlocks + 1U));
        const std::span<const std::uint8_t> flags = cursor.rest();
        in.nonzero.assign(in.blocks, false);
        for (std::size_t i = 0; i < in.blocks; ++i) {
            const std::size_t byte = i / 8U;
            in.nonzero[i] = byte < flags.size() && ((flags[byte] >> (i % 8U)) & 1U) != 0U;
        }
    }
    return in;
}

/// @param[in] interval r, 1 to 4096.
/// @param[in] nonzero the flags of the K blocks, K at most kMaxBlocks.
/// @return the bytes of an input of mode Blocks.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_blocks(std::uint32_t interval,
                                                                const std::vector<bool> &nonzero) {
    require(interval >= 1U && interval <= 4096U && nonzero.size() <= kMaxBlocks);
    std::vector<std::uint8_t> out{0};
    spec::append(out, spec::kHalf, interval - 1U);
    spec::append(out, spec::kHalf, nonzero.size());
    out.resize(out.size() + (nonzero.size() + 7U) / 8U, 0);
    const std::size_t base = 5;
    for (std::size_t i = 0; i < nonzero.size(); ++i) {
        if (nonzero[i]) {
            out[base + i / 8U] = static_cast<std::uint8_t>(out[base + i / 8U] | (1U << (i % 8U)));
        }
    }
    return out;
}

/// @param[in] count 1 to 64.
/// @param[in] left count to 64.
/// @return the bytes of an input of mode Run.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_run(std::uint32_t count,
                                                             std::uint32_t left) {
    require(count >= 1U && count <= left && left <= 64U);
    std::vector<std::uint8_t> out{1};
    spec::append(out, spec::kByte, count - 1U);
    spec::append(out, spec::kByte, left - 1U);
    return out;
}

/// @return the bytes of an input of mode Every.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_every() { return {kEveryMode}; }

/// @param[in] left 1 to 64.
/// @param[in] stream a stream of at most kMaxStreamBytes bytes, trim 0 to 7.
/// @return the bytes of an input of mode Stream.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_stream(std::uint32_t left,
                                                                const Stream &stream) {
    require(left >= 1U && left <= 64U && stream.bytes.size() <= kMaxStreamBytes &&
            stream.trim < 8U);
    std::vector<std::uint8_t> out{kStreamMode};
    spec::append(out, spec::kByte, left - 1U);
    spec::append(out, spec::kByte, stream.trim);
    out.insert(out.end(), stream.bytes.begin(), stream.bytes.end());
    return out;
}

} // namespace inputfmt::zero_block

#endif // CCSDS121X0B3_FUZZ_FORMAT_ZERO_BLOCK_HPP
