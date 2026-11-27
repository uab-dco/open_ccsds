// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the three bit streams of the library (bit_stream_adapters.hpp), made from the packer
// and unpacker of common/, against the simple streams of simple_bit_stream.hpp, which work one
// bit at a time and define the interface. Input format: format_tools_streams.hpp.
//
// Properties:
//   - the sink writes the bytes of the simple sink, as far as they fit in its buffer, counts the
//     bits that did not fit, says whether the stream overflowed, and changes no byte that lies
//     wholly beyond the stream except to zero;
//   - the forward source gives for every peek the value of the simple source, with the same
//     overrun() and the same number of bits consumed;
//   - the backward source the same, with the number of bits before the position;
//   - the mirroring of a word is its own inverse and moves bit i to bit 63 - i.
//
// @req 1.6.3 5.4.3.3.1
#include <devtool/fuzz.hpp>

#include "format_tools_streams.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <ccsds123x0b2/bit_stream_adapters.hpp>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {

using testing123::require;

constexpr std::uint8_t kMarker = 0xA5;

void check_sink(const inputfmt::tools_streams::Input &input) {
    testing123::SimpleBitSink simple;
    std::vector<std::uint8_t> buffer(input.capacity % 600U, kMarker);
    ccsds123::PackerSink sink(buffer);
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

void check_forward_source(const inputfmt::tools_streams::Input &input) {
    testing123::SimpleBitSource simple(input.stream);
    ccsds123::UnpackerSource source(input.stream);
    for (const std::uint8_t op : input.ops) {
        const unsigned count = (op & 0x7FU) % 33U;
        require(source.peek_bits(count) == simple.peek_bits(count));
        if ((op & 0x80U) == 0U) {
            simple.skip_bits(count);
            source.skip_bits(count);
        }
        require(source.overrun() == simple.overrun());
        require(source.bit_count() == static_cast<std::uint64_t>(simple.position()));
    }
}

void check_backward_source(const inputfmt::tools_streams::Input &input) {
    testing123::SimpleBackwardBitSource simple(input.stream);
    ccsds123::UnpackerBackwardSource source(input.stream);
    for (const std::uint8_t op : input.ops) {
        const unsigned count = (op & 0x7FU) % 33U;
        require(source.peek_bits_backward(count) == simple.peek_bits_backward(count));
        if ((op & 0x80U) == 0U) {
            simple.skip_bits_backward(count);
            source.skip_bits_backward(count);
        }
        require(source.overrun() == simple.overrun());
        require(source.bits_before_position() ==
                static_cast<std::uint64_t>(std::max<std::int64_t>(simple.position(), 0)));
    }
}

void check_mirror(const inputfmt::tools_streams::Input &input) {
    std::uint64_t word = 0;
    for (std::size_t i = 0; i < 8U && i < input.stream.size(); ++i) {
        word = (word << 8U) | input.stream[i];
    }
    const std::uint64_t mirrored = ccsds123::internal::reverse_bits(word);
    require(ccsds123::internal::reverse_bits(mirrored) == word);
    for (unsigned i = 0; i < 64U; ++i) {
        require(((word >> i) & 1U) == ((mirrored >> (63U - i)) & 1U));
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const inputfmt::tools_streams::Input input = inputfmt::tools_streams::parse({data, size});
    check_sink(input);
    check_forward_source(input);
    check_backward_source(input);
    check_mirror(input);
    return 0;
}
