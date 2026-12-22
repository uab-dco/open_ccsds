// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the run-length encoding RLE (5.2.3) of a reversed vector, as the standard uses it.
// Input format: format_run_length.hpp. The code is checked against equation 10 written out in
// literal_primitives.hpp, applied to the reversed vector.
//
// Properties, for a vector v:
//   - the code is RLE(<v>);
//   - reading it with the limit F gives v and consumes exactly its bits;
//   - with a limit just above the highest '1' of v it still reads, and with a limit at that '1'
//     it is refused as invalid;
//   - without its last bit it reads as truncated.
// Properties, for a stream of any bits read with the limit F:
//   - it is accepted exactly when it starts with codewords whose positions stay below F and then
//     '10'; the positions are then those, and the code of the result is the bits consumed;
//   - else it is refused as truncated or invalid, as its first bad part says.
//
// @req 5.2.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds124x0b1/core/run_length.hpp>
#include <devtool/fuzz.hpp>

#include "core_vectors.hpp"
#include "format_run_length.hpp"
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
using inputfmt::vector_spec::Bits;
using testing124::require;
using testing124::SimpleBitSink;
using testing124::SimpleBitSource;
using testing124::Words;

/// @param[in] bytes a stream.
/// @param[in] bits its number of bits.
/// @param[in] limit the limit of the positions.
/// @param[in] word_total the number of words of the result.
/// @return the status of reading it.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the stream and then how to read it
Status read_status(const std::vector<std::uint8_t> &bytes, std::uint64_t bits, std::uint32_t limit,
                   std::size_t word_total) {
    SimpleBitSource source(bytes, bits);
    Words words(word_total, ~std::uint32_t{0});
    return ccsds124::read_reversed_run_length(source, limit, testing124::view(words));
}

void check_vector(const Bits &v) {
    const auto length = static_cast<std::uint32_t>(v.size());
    const Words words = testing124::to_words(v);
    SimpleBitSink sink;
    ccsds124::write_reversed_run_length(testing124::view(words), sink);
    // <v> starts with bit 0 of v.
    require(sink.text() ==
            literal124::run_length(literal124::reversed(inputfmt::vector_spec::to_text(v))));

    const std::vector<std::uint8_t> bytes = sink.bytes();
    SimpleBitSource source(bytes, sink.bit_count());
    Words read(words.size(), ~std::uint32_t{0}); // every word must be written
    require(ccsds124::read_reversed_run_length(source, length, testing124::view(read)) ==
            Status::Ok);
    require(read == words);
    require(source.bit_count() == sink.bit_count());

    std::uint32_t above = 0; // one past the highest '1', 0 without one
    for (std::uint32_t i = 0; i < length; ++i) {
        if (v[i]) {
            above = i + 1U;
        }
    }
    if (above != 0) {
        require(read_status(bytes, sink.bit_count(), above, words.size()) == Status::Ok);
        require(read_status(bytes, sink.bit_count(), above - 1U, words.size()) ==
                Status::InvalidCodedData);
    }
    require(read_status(bytes, sink.bit_count() - 1U, length, words.size()) ==
            Status::TruncatedData);
}

void check_stream(std::uint32_t length, const inputfmt::counter::Stream &stream) {
    std::string text;
    for (std::size_t i = 0; i < stream.bit_count(); ++i) {
        text.push_back(testing124::stream_bit(stream.bytes, i) != 0U ? '1' : '0');
    }
    // The literal reading of equation 10.
    Bits expected(length, false);
    std::size_t at = 0;
    std::uint64_t next = 0;
    Status outcome = Status::Ok;
    for (;;) {
        const literal124::Word word = literal124::next_word(std::string_view(text).substr(at));
        if (word.kind == literal124::Kind::Truncated) {
            outcome = Status::TruncatedData;
            break;
        }
        if (word.kind == literal124::Kind::Invalid) {
            outcome = Status::InvalidCodedData;
            break;
        }
        at += word.length;
        if (word.kind == literal124::Kind::Terminator) {
            break;
        }
        next += word.value;
        if (next > length) {
            outcome = Status::InvalidCodedData;
            break;
        }
        expected[static_cast<std::size_t>(next - 1)] = true;
    }

    SimpleBitSource source(stream.bytes, stream.bit_count());
    Words words((length + 31U) / 32U, ~std::uint32_t{0});
    require(ccsds124::read_reversed_run_length(source, length, testing124::view(words)) == outcome);
    if (outcome != Status::Ok) {
        return;
    }
    require(testing124::from_words(words, length) == expected);
    require(source.bit_count() == at);
    SimpleBitSink sink;
    ccsds124::write_reversed_run_length(ccsds124::read_only(testing124::view(words)), sink);
    require(sink.text() == text.substr(0, at)); // one code per vector
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    namespace format = inputfmt::run_length;
    const std::span<const std::uint8_t> input(data, size);
    const format::Input in = format::parse(input);
    require(!testing124::run_length_output(input).empty());
    if (in.mode == format::Mode::Vector) {
        check_vector(in.vector);
    } else {
        check_stream(in.length, in.stream);
    }
    return 0;
}
