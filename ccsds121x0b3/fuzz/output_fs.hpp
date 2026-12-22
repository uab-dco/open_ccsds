// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_fs defines for an input: text, so that expected outputs worked out by
// hand can be read and reviewed. The harness calls this function and checks properties;
// main/check_expected.cpp compares the same text with the files under sample/out/. Bit strings
// are written as '0' and '1' in transmission order. Test code, not library code.
//
//   one codeword  its bits
//   very long     "long m=<m> bits=<m + 1>"
//   stream        one line with m (decimal) for each codeword read, up to the line "truncated" or
//                 "invalid"
//   every         "every m"
#ifndef CCSDS121X0B3_FUZZ_OUTPUT_FS_HPP
#define CCSDS121X0B3_FUZZ_OUTPUT_FS_HPP

#include <ccsds121x0b3/core/fs_code.hpp>

#include "format_fs.hpp"
#include "output_support.hpp"
#include "simple_bit_stream.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace testing121 {

/// @param[in] data an input of fuzz_fs.
/// @return the output of the harness.
[[nodiscard]] inline std::string fs_output(std::span<const std::uint8_t> data) {
    namespace format = inputfmt::fs;
    const format::Input in = format::parse(data);
    if (in.mode == format::Mode::Every) {
        return "every m\n";
    }
    if (in.mode == format::Mode::Long) {
        return "long m=" + std::to_string(in.value) + " bits=" + std::to_string(in.value + 1U) +
               "\n";
    }
    if (in.mode == format::Mode::Value) {
        SimpleBitSink sink;
        ccsds121::write_fs(sink, in.value);
        return sink.text() + "\n";
    }
    SimpleBitSource source(in.stream.bytes, in.stream.bit_count());
    std::string out;
    for (;;) { // every successful read consumes at least one bit of a finite stream
        std::uint64_t m = 0;
        const ccsds121::Status status = ccsds121::read_fs(source, in.limit, m);
        if (status != ccsds121::Status::Ok) {
            return out + refusal_name(status) + "\n";
        }
        out += std::to_string(m) + "\n";
    }
}

} // namespace testing121

#endif // CCSDS121X0B3_FUZZ_OUTPUT_FS_HPP
