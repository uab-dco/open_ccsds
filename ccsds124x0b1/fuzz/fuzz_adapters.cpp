// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the two bit streams of the library (bit_stream_adapters.hpp), made from the packer and
// unpacker of common/, against the simple streams of simple_bit_stream.hpp, which work one bit
// at a time and define the interface; and the octet layout of a vector (raw_vectors.hpp) against
// the one of format_vector.hpp, which is written one bit at a time too. Input format:
// format_adapters.hpp.
//
// Properties:
//   - the sink writes the bytes of the simple sink, as far as they fit in its buffer, counts the
//     bits that did not fit, says whether the stream overflowed, and changes no byte that lies
//     wholly beyond the stream except to zero;
//   - the source gives for every peek the value of the simple source, with the same overrun() and
//     the same number of bits consumed;
//   - octets hold a vector exactly when there are ceil(F / 8) of them and the fill bits are zero;
//     read and written again they give the same octets with zero fill, and the words read are the
//     bits that the layout of format_vector.hpp gives.
//
// @req 1.6.1
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds124x0b1/bit_stream_adapters.hpp>
#include <ccsds124x0b1/raw_vectors.hpp>
#include <devtool/fuzz.hpp>

#include "core_vectors.hpp"
#include "format_adapters.hpp"
#include "format_vector.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace {

using testing124::require;

constexpr std::uint8_t kMarker = 0xA5;

void check_sink(const inputfmt::adapters::Input &input) {
    testing124::SimpleBitSink simple;
    std::vector<std::uint8_t> buffer(input.capacity, kMarker);
    ccsds124::PackerSink sink(buffer);
    for (std::size_t i = 0; i + 5U <= input.ops.size(); i += 5U) {
        const unsigned count = input.ops[i] % 33U;
        std::uint64_t value = 0;
        for (unsigned j = 1; j <= 4U; ++j) {
            value = (value << 8U) | input.ops[i + j];
        }
        const auto field = static_cast<std::uint32_t>(value & ((std::uint64_t{1} << count) - 1U));
        simple.write_bits(field, count);
        sink.write_bits(field, count);
        require(sink.bit_count() == simple.bit_count());
        require(sink.overflowed() == (simple.bit_count() > 8U * buffer.size()));
    }
    sink.finish();
    const std::vector<std::uint8_t> expected = simple.bytes();
    for (std::size_t i = 0; i < buffer.size(); ++i) {
        if (i < expected.size()) {
            require(buffer[i] == expected[i]);
        } else {
            require(buffer[i] == kMarker || buffer[i] == 0U);
        }
    }
}

void check_source(const inputfmt::adapters::Input &input) {
    testing124::SimpleBitSource simple(input.stream);
    ccsds124::UnpackerSource source(input.stream);
    for (const std::uint8_t op : input.ops) {
        const unsigned count = (op & 0x7FU) % 33U;
        require(source.peek_bits(count) == simple.peek_bits(count));
        if ((op & 0x80U) == 0U) {
            simple.skip_bits(count);
            source.skip_bits(count);
        }
        require(source.overrun() == simple.overrun());
        require(source.bit_count() == simple.bit_count());
    }
}

/// @return the octets of a vector as format_vector.hpp writes them: its raw record without the
///         first byte.
std::vector<std::uint8_t> simple_octets(const inputfmt::vector_spec::Bits &vector) {
    std::vector<std::uint8_t> record;
    inputfmt::vector_spec::append_raw(record, vector);
    return {record.begin() + 1, record.end()};
}

/// @return the vector that format_vector.hpp reads from octets, whatever their fill bits.
inputfmt::vector_spec::Bits simple_vector(const std::vector<std::uint8_t> &octets,
                                          std::uint32_t length) {
    std::vector<std::uint8_t> record{static_cast<std::uint8_t>(inputfmt::vector_spec::kKindRaw)};
    record.insert(record.end(), octets.begin(), octets.end());
    inputfmt::vector_spec::Cursor cursor(record);
    return inputfmt::vector_spec::read_vector(cursor, inputfmt::vector_spec::Bits(length, false));
}

void check_layout(const inputfmt::adapters::Input &input) {
    const std::size_t size = ccsds124::vector_bytes(input.length);
    require(size == inputfmt::vector_spec::octet_count(input.length));
    std::vector<std::uint8_t> octets(size, 0U);
    const std::size_t given = std::min(size, input.stream.size());
    std::copy_n(input.stream.begin(), given, octets.begin());
    const inputfmt::vector_spec::Bits expected = simple_vector(octets, input.length);
    const std::vector<std::uint8_t> clean = simple_octets(expected); // with zero fill
    require(ccsds124::has_zero_fill(octets, input.length) == (clean == octets));
    require(ccsds124::is_raw_vector(octets, input.length) == (clean == octets));
    require(ccsds124::is_raw_vector(clean, input.length));
    // One octet less, and one more, hold no vector of F bits.
    require(!ccsds124::is_raw_vector(std::span(clean).first(size - 1U), input.length));
    std::vector<std::uint8_t> longer = clean;
    longer.push_back(0U);
    require(!ccsds124::is_raw_vector(longer, input.length));

    testing124::Words words(ccsds124::word_count(input.length), 0xFFFFFFFFU);
    ccsds124::read_raw_vector(octets, input.length, testing124::view(words)); // fill not read
    require(testing124::from_words(words, input.length) == expected);
    std::vector<std::uint8_t> written(size, kMarker);
    ccsds124::write_raw_vector(testing124::view(std::as_const(words)), input.length, written);
    require(written == clean);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const inputfmt::adapters::Input input = inputfmt::adapters::parse({data, size});
    check_sink(input);
    check_source(input);
    check_layout(input);
    return 0;
}
