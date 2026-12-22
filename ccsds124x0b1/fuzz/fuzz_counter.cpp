// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the counter encoding function COUNT (5.2.2). Input format: format_counter.hpp. The
// codewords are checked against table 5-1 written out in literal_primitives.hpp.
//
// Properties:
//   - the codeword of A is the one of table 5-1, and count_codeword() gives its length;
//   - reading it gives A and consumes exactly its bits;
//   - every strict beginning of it reads as truncated (for every integer: the beginning that
//     lacks one bit);
//   - in a stream of any bits, each successful read is the codeword (or '10') that the stream
//     holds there, and a refusal is "truncated" exactly when the rest of the stream is the
//     beginning of a codeword, "invalid" exactly when it is not one.
//
// @req 5.2.2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds124x0b1/core/counter_code.hpp>
#include <devtool/fuzz.hpp>

#include "format_counter.hpp"
#include "literal_primitives.hpp"
#include "output_primitives.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace {

using ccsds124::Status;
using testing124::require;
using testing124::SimpleBitSink;
using testing124::SimpleBitSource;

/// Writes A, compares with the literal table and reads it back.
///
/// @param[in] value A.
/// @param[in] first_cut the shortest beginning of the codeword to try as a truncated stream.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the value and then how to check it
void check_value(std::uint32_t value, std::size_t first_cut) {
    SimpleBitSink sink;
    ccsds124::write_count(value, sink);
    require(sink.text() == literal124::count(value));
    require(ccsds124::count_codeword(value).length == sink.bit_count());
    const std::vector<std::uint8_t> bytes = sink.bytes();

    SimpleBitSource whole(bytes, sink.bit_count());
    std::uint32_t read = 0;
    require(ccsds124::read_count(whole, read) == Status::Ok);
    require(read == value && whole.bit_count() == sink.bit_count());

    for (std::size_t cut = first_cut; cut < sink.bit_count(); ++cut) {
        SimpleBitSource part(bytes, cut);
        require(ccsds124::read_count(part, read) == Status::TruncatedData);
    }
}

/// Reads a stream to its first refusal and checks every step against the literal table.
///
/// @param[in] stream any bits.
void check_stream(const inputfmt::counter::Stream &stream) {
    std::string text;
    for (std::size_t i = 0; i < stream.bit_count(); ++i) {
        text.push_back(testing124::stream_bit(stream.bytes, i) != 0U ? '1' : '0');
    }
    SimpleBitSource source(stream.bytes, stream.bit_count());
    for (;;) { // every successful read consumes at least one bit of a finite stream
        const auto at = static_cast<std::size_t>(source.bit_count());
        const literal124::Word expected = literal124::next_word(std::string_view(text).substr(at));
        std::uint32_t value = 0;
        const Status status = ccsds124::read_count(source, value);
        if (expected.kind == literal124::Kind::Truncated) {
            require(status == Status::TruncatedData);
            return;
        }
        if (expected.kind == literal124::Kind::Invalid) {
            require(status == Status::InvalidCodedData);
            return;
        }
        require(status == Status::Ok);
        require(value == expected.value); // 0 is both kRunTerminator and the literal '10'
        require(source.bit_count() == at + expected.length);
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    namespace format = inputfmt::counter;
    const std::span<const std::uint8_t> input(data, size);
    const format::Input in = format::parse(input);
    const std::string output = testing124::counter_output(input);
    if (in.mode == format::Mode::Value) {
        check_value(in.value, 0);
        require(output == literal124::count(in.value) + "\n");
    } else if (in.mode == format::Mode::Stream) {
        check_stream(in.stream);
    } else {
        for (std::uint32_t value = 1; value <= ccsds124::kMaxCountValue; ++value) {
            check_value(value, ccsds124::count_codeword(value).length - 1U);
        }
    }
    return 0;
}
