// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_zero_block defines for an input: text, so that expected outputs worked out
// by hand can be read and reviewed. The harness calls this function and checks properties;
// main/check_expected.cpp compares the same text with the files under sample/out/. Bit strings
// are written as '0' and '1' in transmission order. Test code, not library code.
//
//   blocks  one line per coded data set, in order: "block" for a block that is not all zeros
//           (coded by one of the single-block options), "zero <count> <kind> <bits>" for a run of
//           all-zeros blocks, with kind "fs" or "ros" and the bits of the codeword
//   run     "<kind> <bits>"
//   stream  "count <count>" for each codeword read, up to the line "truncated" or "invalid"
//   every   "every run"
#ifndef CCSDS121X0B3_FUZZ_OUTPUT_ZERO_BLOCK_HPP
#define CCSDS121X0B3_FUZZ_OUTPUT_ZERO_BLOCK_HPP

#include <ccsds121x0b3/core/fs_code.hpp>
#include <ccsds121x0b3/core/zero_block.hpp>

#include "format_zero_block.hpp"
#include "output_support.hpp"
#include "simple_bit_stream.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace testing121 {

/// @param[in] count the blocks of a run, 1 to 64.
/// @param[in] left the blocks from the first one of the run to the end of its segment.
/// @return "<kind> <bits>" for the codeword of the run, written by the core.
[[nodiscard]] inline std::string run_codeword(std::uint32_t count, std::uint32_t left) {
    const std::uint32_t zeros = ccsds121::zero_run_fs_value(count, left);
    SimpleBitSink sink;
    ccsds121::write_fs(sink, zeros);
    return (zeros == ccsds121::kRosZeros && count >= ccsds121::kRosMinBlocks && count == left
                ? "ros "
                : "fs ") +
           sink.text();
}

/// Walks the blocks of an input with the arithmetic of the core and lists its coded data sets.
///
/// @param[in] interval r.
/// @param[in] nonzero the flags of the blocks.
/// @return the lines of the output, each ended by a newline.
[[nodiscard]] inline std::string block_lines(std::uint32_t interval,
                                             const std::vector<bool> &nonzero) {
    std::string out;
    const auto blocks = static_cast<std::uint32_t>(nonzero.size());
    std::uint32_t i = 0;
    while (i < blocks) {
        const std::uint32_t left =
            std::min(ccsds121::blocks_to_segment_end(i % interval, interval), blocks - i);
        if (nonzero[i]) {
            out += "block\n";
            i += 1U;
            continue;
        }
        std::uint32_t count = 1;
        while (count < left && !nonzero[i + count]) {
            ++count;
        }
        out += "zero " + std::to_string(count) + " " + run_codeword(count, left) + "\n";
        i += count;
    }
    return out;
}

/// @param[in] data an input of fuzz_zero_block.
/// @return the output of the harness.
[[nodiscard]] inline std::string zero_block_output(std::span<const std::uint8_t> data) {
    namespace format = inputfmt::zero_block;
    const format::Input in = format::parse(data);
    if (in.mode == format::Mode::Every) {
        return "every run\n";
    }
    if (in.mode == format::Mode::Run) {
        return run_codeword(in.count, in.left) + "\n";
    }
    if (in.mode == format::Mode::Blocks) {
        return block_lines(in.interval, in.nonzero);
    }
    SimpleBitSource source(in.stream.bytes, in.stream.bit_count());
    std::string out;
    for (;;) { // every successful read consumes at least one bit of a finite stream
        std::uint64_t zeros = 0;
        ccsds121::Status status = ccsds121::read_fs(source, ccsds121::kMaxZeroRunCount, zeros);
        std::uint32_t count = 0;
        if (status == ccsds121::Status::Ok) {
            status = ccsds121::decode_zero_run(zeros, in.left, count);
        }
        if (status != ccsds121::Status::Ok) {
            return out + refusal_name(status) + "\n";
        }
        out += "count " + std::to_string(count) + "\n";
    }
}

} // namespace testing121

#endif // CCSDS121X0B3_FUZZ_OUTPUT_ZERO_BLOCK_HPP
