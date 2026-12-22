// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the fundamental sequence codeword (3.2.1, table 3-1), written and read. Input format:
// format_fs.hpp.
//
// Properties:
//   - the codeword of m is m zeros and a one, and fs_length gives its length;
//   - every write is of at most 32 bits, and the codeword is complete (also for m up to 2^32, which
//     is checked without storing the bits);
//   - reading it with a limit of m or more gives m and consumes exactly its bits; with a limit
//     below m it is refused as invalid; the beginnings of the codeword, which are all zeros, read
//     as truncated;
//   - in a stream of any bits, a successful read is the codeword that the stream holds there; a
//     codeword with more zeros than the limit is invalid; a stream that ends before a one is
//     truncated when its zeros are no more than the limit, and invalid when they are limit + 32
//     or more (in between either answer is allowed: the scan counts whole pieces of 32 bits).
//
// @req 3.2.1
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds121x0b3/core/fs_code.hpp>
#include <devtool/fuzz.hpp>

#include "format_fs.hpp"
#include "literal_primitives.hpp"
#include "output_fs.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <algorithm>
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

/// A bit sink that checks the shape of what is written to it without keeping it: zeros and then
/// a single one, in writes of at most 32 bits.
class ShapeSink {
  public:
    /// @param[in] value 0, or 1 for the last write.
    /// @param[in] count 1 to 32.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the interface of a bit sink
    void write_bits(std::uint32_t value, unsigned count) {
        require(count >= 1U && count <= 32U && !finished_);
        if (value == 0U) {
            zeros_ += count;
        } else {
            require(value == 1U);
            zeros_ += count - 1U;
            finished_ = true;
        }
        bits_ += count;
    }
    [[nodiscard]] std::uint64_t bit_count() const { return bits_; }
    [[nodiscard]] std::uint64_t zeros() const { return zeros_; }
    [[nodiscard]] bool finished() const { return finished_; }

  private:
    std::uint64_t bits_ = 0;
    std::uint64_t zeros_ = 0;
    bool finished_ = false;
};

/// @param[in] m the number of zeros, 0 to 2^32.
void check_shape(std::uint64_t m) {
    ShapeSink sink;
    ccsds121::write_fs(sink, m);
    require(sink.finished() && sink.zeros() == m && sink.bit_count() == m + 1U);
    require(ccsds121::fs_length(m) == m + 1U);
}

/// Writes m, compares with the literal codeword, and reads it back in the ways listed above.
///
/// @param[in] m the number of zeros, small enough to keep the bits.
void check_value(std::uint64_t m) {
    SimpleBitSink sink;
    ccsds121::write_fs(sink, m);
    require(sink.text() == literal121::fs_text(m));
    require(ccsds121::fs_length(m) == sink.bit_count());
    const std::vector<std::uint8_t> bytes = sink.bytes();

    for (const std::uint64_t limit : {m, m + 1U, m + 100U}) {
        SimpleBitSource whole(bytes, sink.bit_count());
        std::uint64_t read = 0;
        require(ccsds121::read_fs(whole, limit, read) == Status::Ok);
        require(read == m && whole.bit_count() == sink.bit_count());
    }
    if (m > 0U) {
        SimpleBitSource whole(bytes, sink.bit_count());
        std::uint64_t read = 0;
        require(ccsds121::read_fs(whole, m - 1U, read) == Status::InvalidCodedData);
    }
    for (const std::uint64_t cut : {std::uint64_t{0}, std::uint64_t{1}, std::uint64_t{31},
                                    std::uint64_t{32}, std::uint64_t{33}, m / 2U, m - m % 32U, m}) {
        if (cut >= sink.bit_count()) {
            continue;
        }
        SimpleBitSource part(bytes, cut);
        std::uint64_t read = 0;
        require(ccsds121::read_fs(part, m, read) == Status::TruncatedData);
    }
}

/// Reads a stream to its first refusal and checks every step against the literal model.
///
/// @param[in] stream any bits.
/// @param[in] limit the largest number of zeros allowed.
void check_stream(const inputfmt::fs::Stream &stream, std::uint64_t limit) {
    const std::string text = testing121::bits_text(stream.bytes, stream.bit_count());
    SimpleBitSource source(stream.bytes, stream.bit_count());
    for (;;) { // every successful read consumes at least one bit of a finite stream
        const auto at = static_cast<std::size_t>(source.bit_count());
        const std::string rest = text.substr(at);
        const std::size_t one = rest.find('1');
        std::uint64_t m = 0;
        const Status status = ccsds121::read_fs(source, limit, m);
        if (one != std::string::npos) {
            if (one > limit) {
                require(status == Status::InvalidCodedData);
                return;
            }
            require(status == Status::Ok && m == one);
            require(source.bit_count() == at + one + 1U);
            continue;
        }
        const std::uint64_t zeros = rest.size();
        if (zeros <= limit) {
            require(status == Status::TruncatedData);
        } else if (zeros >= limit + 32U) {
            require(status == Status::InvalidCodedData);
        } else {
            require(status == Status::TruncatedData || status == Status::InvalidCodedData);
        }
        return;
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    namespace format = inputfmt::fs;
    const std::span<const std::uint8_t> input(data, size);
    const format::Input in = format::parse(input);
    const std::string output = testing121::fs_output(input);
    if (in.mode == format::Mode::Value) {
        check_value(in.value);
        require(output == literal121::fs_text(in.value) + "\n");
    } else if (in.mode == format::Mode::Long) {
        check_shape(in.value);
    } else if (in.mode == format::Mode::Stream) {
        check_stream(in.stream, in.limit);
    } else {
        for (std::uint32_t m = 0; m <= format::kEveryMax; ++m) {
            check_value(m);
        }
        for (unsigned e = 0; e <= 24U; ++e) {
            for (std::uint64_t m = (std::uint64_t{1} << e) - 1U; m <= (std::uint64_t{1} << e) + 1U;
                 ++m) {
                check_shape(m);
                if (m <= 70000U) {
                    check_value(m);
                }
            }
        }
    }
    return 0;
}
