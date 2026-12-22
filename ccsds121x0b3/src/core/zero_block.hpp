// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_ZERO_BLOCK_HPP
#define CCSDS121X0B3_CORE_ZERO_BLOCK_HPP

// Hardware-ready core (C++17). The arithmetic of the zero-block option (3.5): segments of an
// interval, the value of the FS codeword of a run of all-zeros blocks (table 3-2), and its
// inverse. Grouping blocks into runs belongs to the block encoder, which also knows how many
// blocks the input has left.

#include <ccsds121x0b3/core/array_view.hpp>
#include <ccsds121x0b3/core/contracts.hpp>
#include <ccsds121x0b3/core/limits.hpp>
#include <ccsds121x0b3/core/status.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds121 {

/// @req 3.5.2 Where a block is in its segment. The r blocks between consecutive reference samples
/// (or fewer at the end of the input) are cut into segments of 64 blocks, the last of them
/// possibly smaller. Counted from the block itself, inclusive, to the end of its segment, not
/// looking at the end of the input.
///
/// @param[in] block_in_interval the index of the block in its interval, 0 to r - 1.
/// @param[in] interval r, 1 to 4096.
/// @return the number of blocks from this one to the end of its segment, 1 to 64.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the block and then its interval
[[nodiscard]] constexpr std::uint32_t blocks_to_segment_end(std::uint32_t block_in_interval,
                                                            std::uint32_t interval) noexcept {
    internal::assert_in_range(interval, kMinReferenceInterval, kMaxReferenceInterval);
    internal::assert_index_in_bounds(block_in_interval, interval);
    const std::uint32_t to_segment_boundary = kSegmentBlocks - block_in_interval % kSegmentBlocks;
    const std::uint32_t to_interval_end = interval - block_in_interval;
    return to_segment_boundary < to_interval_end ? to_segment_boundary : to_interval_end;
}

/// @req 3.5.1 Whether a block is an all-zeros block: all its preprocessed samples are zero, except
/// that for a block with a reference sample the reference sample itself is not looked at (only
/// the J - 1 samples after it), whatever its value.
///
/// @param[in] block the preprocessed samples of the block (J of them; the first one is the place
///            of the reference sample when there is one).
/// @param[in] first_is_reference whether the first sample is a reference sample.
/// @return whether the block is all zeros in this sense.
[[nodiscard]] constexpr bool is_all_zeros_block(ArrayView<const std::uint32_t> block,
                                                bool first_is_reference) noexcept {
    for (std::size_t i = first_is_reference ? 1U : 0U; i < block.size(); ++i) {
        if (block[i] != 0U) {
            return false;
        }
    }
    return true;
}

/// @req 3.5.3 table 3-2 The number of zeros of the FS codeword for a run of all-zeros blocks inside
/// one segment.
///
/// 1 to 4 blocks: the count less one (1, 01, 001, 0001). 5 to 63 blocks: the count. The ROS
/// codeword (four zeros) is used when the run reaches the end of its segment and has five or more
/// blocks, in every segment, also in the smaller last one of an interval or of the input (3.5.3;
/// the note after table 3-2 says that leaving it out in smaller segments still decodes).
/// A run of 1 to 4 blocks at the end of a segment is not ROS.
///
/// @param[in] count the blocks of the run, 1 to 64.
/// @param[in] blocks_left the blocks from the first block of the run to the end of its segment,
///            count to 64 (blocks_to_segment_end, cut where the input ends).
/// @return the number of zeros m of the codeword.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the run and then what is left
[[nodiscard]] constexpr std::uint32_t zero_run_fs_value(std::uint32_t count,
                                                        std::uint32_t blocks_left) noexcept {
    internal::assert_in_range(count, 1, blocks_left);
    internal::assert_in_range(blocks_left, 1, kSegmentBlocks);
    if (count == blocks_left && count >= kRosMinBlocks) {
        return kRosZeros;
    }
    return count < kRosMinBlocks ? count - 1U : count;
}

/// @req 3.5.3 table 3-2 Inverse of zero_run_fs_value: how many blocks a codeword stands for.
///
/// 0 to 3 zeros: the count is the zeros plus one. 4 zeros: ROS, the rest of the segment, which
/// denotes five blocks or more (3.5.3), so with fewer left no encoder writes it. 5 to 63
/// zeros: the count is the zeros. That a count of the whole
/// rest of the segment should have been ROS is not looked at here, because it needs the end of the
/// segment to be certain (BlockDecoder).
///
/// @param[in] zeros the number of zeros m of the codeword.
/// @param[in] blocks_left the blocks left in the segment, counting from the first of the run,
///            1 to 64.
/// @param[out] count the blocks of the run; written only when the result is Ok.
/// @return Status::Ok, or Status::InvalidCodedData when the codeword is longer than 63 zeros,
///         counts more blocks than are left, or is ROS with fewer than five blocks left.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the codeword and then what is left
[[nodiscard]] constexpr Status decode_zero_run(std::uint64_t zeros, std::uint32_t blocks_left,
                                               std::uint32_t &count) noexcept {
    internal::assert_in_range(blocks_left, 1, kSegmentBlocks);
    if (zeros > kMaxZeroRunCount) {
        return Status::InvalidCodedData;
    }
    const auto value = static_cast<std::uint32_t>(zeros);
    std::uint32_t blocks = 0U;
    if (value == kRosZeros) {
        if (blocks_left < kRosMinBlocks) {
            return Status::InvalidCodedData;
        }
        blocks = blocks_left;
    } else {
        blocks = value < kRosZeros ? value + 1U : value;
        if (blocks > blocks_left) {
            return Status::InvalidCodedData;
        }
    }
    count = blocks;
    return Status::Ok;
}

} // namespace ccsds121

#endif // CCSDS121X0B3_CORE_ZERO_BLOCK_HPP
