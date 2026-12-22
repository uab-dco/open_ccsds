// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the two bit streams of the library (bit_stream_adapters.hpp), made from the packer and
// unpacker of common/, against the simple streams of simple_bit_stream.hpp, which work one bit at
// a time and define the interface; and the layout of samples in octets (sample_layout.hpp) against
// a model that works one bit at a time too. Input format: format_adapters.hpp.
//
// Properties:
//   - the sink writes the bytes of the simple sink, as far as they fit in its buffer, counts the
//     bits that did not fit, says whether the stream overflowed, and changes no byte that lies
//     wholly beyond the stream except to zero;
//   - the source gives for every peek the value of the simple source, with the same overrun() and
//     the same number of bits consumed;
//   - octets hold samples exactly when there are a whole number of them and each is in the range of
//     n bits (unsigned, or two's complement with the sign repeated in the bits above n - 1), as
//     the model says; what is read is written again to the same octets, and samples written and
//     read give the same samples, in both byte orders.
//
// @req 1.5.2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds121x0b3/bit_stream_adapters.hpp>
#include <ccsds121x0b3/sample_layout.hpp>
#include <devtool/fuzz.hpp>

#include "format_adapters.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace {

using testing121::require;
using Bytes = std::vector<std::uint8_t>;

constexpr std::uint8_t kMarker = 0xA5;

void check_sink(const inputfmt::adapters::Input &input) {
    testing121::SimpleBitSink simple;
    std::vector<std::uint8_t> buffer(input.capacity, kMarker);
    ccsds121::PackerSink sink(buffer);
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
    testing121::SimpleBitSource simple(input.stream);
    ccsds121::UnpackerSource source(input.stream);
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

/// The model of one sample of the layout: the bits of its octets, most significant first, one
/// character each.
///
/// @param[in] octets the octets of one sample.
/// @param[in] big_endian the order of the octets.
/// @return the bits as a vector of 0 and 1.
std::vector<unsigned> bits_of(std::span<const std::uint8_t> octets, bool big_endian) {
    std::vector<unsigned> bits;
    for (std::size_t i = 0; i < octets.size(); ++i) {
        const std::uint8_t octet = octets[big_endian ? i : octets.size() - 1U - i];
        for (unsigned b = 8; b != 0U; --b) {
            bits.push_back(static_cast<unsigned>(octet >> (b - 1U)) & 1U);
        }
    }
    return bits;
}

/// @param[in] bits the bits of one sample.
/// @param[in] n the resolution.
/// @param[in] is_signed the sense.
/// @return the sample, or nothing when the bits hold none: for an unsigned sample a bit above bit
///         n - 1 is one, for a signed one the bits from the top down to bit n - 1 are not all
///         equal.
std::optional<std::int64_t> model_sample(const std::vector<unsigned> &bits, std::uint32_t n,
                                         bool is_signed) {
    const std::size_t width = bits.size();
    const std::size_t high = width - n; // bits above bit n - 1
    for (std::size_t i = 0; i < high; ++i) {
        if (bits[i] != (is_signed ? bits[high] : 0U)) {
            return std::nullopt;
        }
    }
    std::int64_t value = 0;
    for (std::size_t i = high; i < width; ++i) {
        value = value * 2 + static_cast<std::int64_t>(bits[i]);
    }
    if (is_signed && bits[high] == 1U) {
        value -= static_cast<std::int64_t>(std::uint64_t{1} << n);
    }
    return value;
}

void check_layout(const inputfmt::adapters::Input &input) {
    const std::uint32_t n = input.resolution;
    const std::size_t width = (n + 7U) / 8U;
    require(ccsds121::sample_bytes(n) == width);
    const ccsds121::Sense sense =
        input.is_signed ? ccsds121::Sense::Signed : ccsds121::Sense::Unsigned;
    const ccsds121::ByteOrder order =
        input.big_endian ? ccsds121::ByteOrder::Big : ccsds121::ByteOrder::Little;
    const std::size_t count =
        std::min(input.stream.size() / width, inputfmt::adapters::kMaxSamples);
    const std::span<const std::uint8_t> octets = input.stream.first(count * width);

    bool all_valid = true;
    std::vector<std::int64_t> expected;
    for (std::size_t i = 0; i < count; ++i) {
        const auto value = model_sample(bits_of(octets.subspan(i * width, width), input.big_endian),
                                        n, input.is_signed);
        all_valid = all_valid && value.has_value();
        expected.push_back(value.value_or(0));
    }
    std::vector<std::int64_t> samples(count, 77);
    const auto read = ccsds121::read_samples(octets, n, sense, order, samples);
    require(read.has_value() == all_valid);
    if (!read.has_value()) {
        require(read.error() == ccsds121::Error::InvalidSamples);
    } else {
        require(samples == expected);
        std::vector<std::uint8_t> written(octets.size(), kMarker);
        ccsds121::write_samples(samples, n, order, written);
        require(std::equal(written.begin(), written.end(), octets.begin()));
    }
    // A size that does not fit is refused, whatever the octets say.
    std::vector<std::int64_t> more(count + 1U, 0);
    const auto wrong = ccsds121::read_samples(octets, n, sense, order, more);
    require(!wrong.has_value() && wrong.error() == ccsds121::Error::InvalidSamples);
    if (width > 1U) { // a whole number of samples and a part of one more
        Bytes partial(octets.begin(), octets.end());
        partial.resize(partial.size() + width - 1U, 0U);
        std::vector<std::int64_t> same(count, 0);
        const auto part = ccsds121::read_samples(partial, n, sense, order, same);
        require(!part.has_value() && part.error() == ccsds121::Error::InvalidSamples);
    }
    if (!octets.empty()) {
        std::vector<std::int64_t> same(count, 0);
        const auto cut =
            ccsds121::read_samples(octets.first(octets.size() - 1U), n, sense, order, same);
        require(!cut.has_value() && cut.error() == ccsds121::Error::InvalidSamples);
    }
    // Samples in range are written to octets that the model reads back to them.
    std::vector<std::int64_t> inside;
    for (std::size_t i = 0; i < count; ++i) {
        std::uint64_t raw = 0;
        for (std::size_t j = 0; j < width; ++j) {
            raw = (raw << 8U) | octets[i * width + j];
        }
        const std::uint64_t modulus = std::uint64_t{1} << n;
        const std::uint64_t low = raw % modulus;
        const bool negative = input.is_signed && low >= modulus / 2U;
        inside.push_back(negative
                             ? static_cast<std::int64_t>(low) - static_cast<std::int64_t>(modulus)
                             : static_cast<std::int64_t>(low));
    }
    std::vector<std::uint8_t> out(count * width, kMarker);
    ccsds121::write_samples(inside, n, order, out);
    for (std::size_t i = 0; i < count; ++i) {
        const auto value = model_sample(
            bits_of(std::span<const std::uint8_t>(out).subspan(i * width, width), input.big_endian),
            n, input.is_signed);
        require(value.has_value() && *value == inside[i]);
    }
    std::vector<std::int64_t> back(count, 0);
    require(ccsds121::read_samples(out, n, sense, order, back).has_value() && back == inside);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const inputfmt::adapters::Input input = inputfmt::adapters::parse({data, size});
    check_sink(input);
    check_source(input);
    check_layout(input);
    return 0;
}
