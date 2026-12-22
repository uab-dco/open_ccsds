// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the arithmetic of the zero-block option (3.5, table 3-2): segments of an interval, the
// codeword of a run of all-zeros blocks, ROS, and the inverse. Input format:
// format_zero_block.hpp.
//
// Properties:
//   - blocks: cut into intervals of r blocks and these into segments of 64 blocks (the last one of
//     an interval or of the input smaller), the runs of all-zeros blocks inside segments and
//     their codewords are those of a model made from the wording of 3.5.2 and 3.5.3 (explicit
//     segment boundaries, runs counted block by block); a run is ROS exactly when it ends its
//     segment and has five blocks or more; the codewords read back to the same counts;
//   - one run: the codeword is that of table 3-2 or ROS, and reads back (also with the first
//     codeword that an encoder would not write, the explicit count of a segment's rest);
//   - every run and left count: the codewords of all of them, and the decoding of every value of
//     zeros against a literal model of the refusals;
//   - stream: each codeword read decodes as the literal model says, and refusals are those of the
//     model (more than 63 zeros, a run longer than the rest of the segment; ROS is the rest
//     of the segment, also when fewer than five blocks are left).
//
// @req 3.5, table 3-2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds121x0b3/core/array_view.hpp>
#include <ccsds121x0b3/core/fs_code.hpp>
#include <ccsds121x0b3/core/zero_block.hpp>
#include <devtool/fuzz.hpp>

#include "format_zero_block.hpp"
#include "literal_primitives.hpp"
#include "output_zero_block.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace {

using ccsds121::Status;
using testing121::require;
using testing121::SimpleBitSink;
using testing121::SimpleBitSource;

/// The lines of the output for the blocks of an input, made from the wording of 3.5.2 and 3.5.3.
///
/// @param[in] interval r.
/// @param[in] nonzero the flags of the blocks.
/// @return the lines.
std::string literal_blocks(std::uint32_t interval, const std::vector<bool> &nonzero) {
    const auto blocks = static_cast<std::uint32_t>(nonzero.size());
    std::string out;
    for (std::uint32_t base = 0; base < blocks; base += interval) { // each interval
        const std::uint32_t interval_end = std::min(base + interval, blocks);
        for (std::uint32_t start = base; start < interval_end; start += 64U) { // each segment
            const std::uint32_t end = std::min(start + 64U, interval_end);
            std::uint32_t i = start;
            while (i < end) {
                if (nonzero[i]) {
                    out += "block\n";
                    ++i;
                    continue;
                }
                std::uint32_t j = i;
                while (j < end && !nonzero[j]) {
                    ++j;
                }
                const std::uint32_t count = j - i;
                const bool ros = j == end && count >= 5U;
                out += "zero " + std::to_string(count) +
                       (ros ? " ros 00001" : " fs " + literal121::zero_table_text(count)) + "\n";
                i = j;
            }
        }
    }
    return out;
}

/// The refusals of a decoder of the codeword of a run, as the wording of table 3-2 says.
///
/// @param[in] zeros the zeros of the codeword.
/// @param[in] left the blocks left in the segment.
/// @param[out] count the blocks of the run when it is valid.
/// @return whether the codeword is valid here.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the codeword and then what is left
bool literal_decode(std::uint64_t zeros, std::uint32_t left, std::uint32_t &count) {
    if (zeros > 63U) {
        return false;
    }
    if (zeros <= 3U) {
        count = static_cast<std::uint32_t>(zeros) + 1U;
    } else if (zeros == 4U) {
        count = left; // ROS: the rest of the segment, five blocks or more
        return left >= 5U;
    } else {
        count = static_cast<std::uint32_t>(zeros);
    }
    return count <= left;
}

/// Checks the all-zeros test of 3.5.1 on a block of 8 preprocessed samples.
///
/// @param[in] place which sample is not zero, 0 to 7, or 8 for none.
/// @param[in] value what that sample is.
void check_all_zeros_block(std::size_t place, std::uint32_t value) {
    std::array<std::uint32_t, 8> block{};
    if (place < block.size()) {
        block[place] = value;
    }
    const ccsds121::ArrayView<const std::uint32_t> view(block.data(), block.size());
    const bool all_zero = place >= block.size() || value == 0U;
    require(ccsds121::is_all_zeros_block(view, false) == all_zero);
    // With a reference sample the first sample is not looked at (3.5.1).
    require(ccsds121::is_all_zeros_block(view, true) == (all_zero || place == 0U));
}

/// Checks the codeword of one run in a segment and its decoding.
///
/// @param[in] count the blocks of the run.
/// @param[in] left the blocks left in the segment.
void check_run(std::uint32_t count, std::uint32_t left) {
    const std::uint32_t zeros = ccsds121::zero_run_fs_value(count, left);
    SimpleBitSink sink;
    ccsds121::write_fs(sink, zeros);
    require(sink.text() == literal121::zero_run_text(count, left));
    const std::vector<std::uint8_t> bytes = sink.bytes();
    SimpleBitSource source(bytes, sink.bit_count());
    std::uint64_t read = 0;
    require(ccsds121::read_fs(source, ccsds121::kMaxZeroRunCount, read) == Status::Ok);
    std::uint32_t decoded = 0;
    require(ccsds121::decode_zero_run(read, left, decoded) == Status::Ok && decoded == count);
}

/// Checks the decoding of every number of zeros for one segment size.
///
/// @param[in] left the blocks left in the segment, 1 to 64.
void check_decode(std::uint32_t left) {
    for (std::uint64_t zeros = 0; zeros <= 70U; ++zeros) {
        std::uint32_t expected = 0;
        const bool valid = literal_decode(zeros, left, expected);
        std::uint32_t count = 12345U;
        const Status status = ccsds121::decode_zero_run(zeros, left, count);
        require(status == (valid ? Status::Ok : Status::InvalidCodedData));
        require(valid ? count == expected : count == 12345U);
    }
}

/// Reads a stream of codewords and checks every step against the literal model.
///
/// @param[in] stream any bits.
/// @param[in] left the blocks left in the segment, for every codeword.
void check_stream(const inputfmt::zero_block::Stream &stream, std::uint32_t left) {
    const std::string text = testing121::bits_text(stream.bytes, stream.bit_count());
    SimpleBitSource source(stream.bytes, stream.bit_count());
    for (;;) { // every successful read consumes at least one bit of a finite stream
        const auto at = static_cast<std::size_t>(source.bit_count());
        const std::string rest = text.substr(at);
        const std::size_t one = rest.find('1');
        std::uint64_t zeros = 0;
        Status status = ccsds121::read_fs(source, ccsds121::kMaxZeroRunCount, zeros);
        if (one == std::string::npos) {
            require(status == Status::TruncatedData ||
                    (status == Status::InvalidCodedData && rest.size() >= 64U));
            return;
        }
        if (one > 63U) {
            require(status == Status::InvalidCodedData);
            return;
        }
        require(status == Status::Ok && zeros == one && source.bit_count() == at + one + 1U);
        std::uint32_t expected = 0;
        const bool valid = literal_decode(zeros, left, expected);
        std::uint32_t count = 0;
        status = ccsds121::decode_zero_run(zeros, left, count);
        require(status == (valid ? Status::Ok : Status::InvalidCodedData));
        if (!valid) {
            return;
        }
        require(count == expected);
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    namespace format = inputfmt::zero_block;
    const std::span<const std::uint8_t> input(data, size);
    const format::Input in = format::parse(input);
    const std::string output = testing121::zero_block_output(input);
    if (in.mode == format::Mode::Blocks) {
        require(output == literal_blocks(in.interval, in.nonzero));
        for (std::size_t i = 0; i < in.nonzero.size(); ++i) {
            check_all_zeros_block(in.nonzero[i] ? i % 8U : 8U, 1U);
        }
        // Every run of the model is a valid codeword that reads back.
        std::uint32_t i = 0;
        while (i < in.blocks) {
            const std::uint32_t left = std::min(
                ccsds121::blocks_to_segment_end(i % in.interval, in.interval), in.blocks - i);
            require(left >= 1U && left <= 64U);
            if (in.nonzero[i]) {
                ++i;
                continue;
            }
            std::uint32_t count = 1;
            while (count < left && !in.nonzero[i + count]) {
                ++count;
            }
            check_run(count, left);
            i += count;
        }
    } else if (in.mode == format::Mode::Run) {
        check_run(in.count, in.left);
        const bool ros = in.count == in.left && in.count >= 5U;
        require(output ==
                (ros ? "ros " : "fs ") + literal121::zero_run_text(in.count, in.left) + "\n");
        check_decode(in.left);
    } else if (in.mode == format::Mode::Stream) {
        check_stream(in.stream, in.left);
    } else {
        for (std::size_t place = 0; place <= 8U; ++place) {
            for (const std::uint32_t value : {0U, 1U, 0x80000000U, 0xFFFFFFFFU}) {
                check_all_zeros_block(place, value);
            }
        }
        for (std::uint32_t left = 1; left <= 64U; ++left) {
            check_decode(left);
            for (std::uint32_t count = 1; count <= left; ++count) {
                check_run(count, left);
            }
        }
        // The position of a block in its segment, for the intervals around the segment size.
        for (const std::uint32_t r : {1U, 2U, 63U, 64U, 65U, 127U, 128U, 129U, 200U, 4096U}) {
            std::uint32_t expected_segment_start = 0;
            for (std::uint32_t b = 0; b < r; ++b) {
                if (b % 64U == 0U) {
                    expected_segment_start = b;
                }
                const std::uint32_t segment_end = std::min(expected_segment_start + 64U, r);
                require(ccsds121::blocks_to_segment_end(b, r) == segment_end - b);
            }
        }
    }
    return 0;
}
