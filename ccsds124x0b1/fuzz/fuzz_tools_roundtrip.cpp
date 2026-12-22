// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the library (ccsds124.hpp, framing.hpp) on a run of the compressor. Input format: that
// of fuzz_encoder (format_encoder.hpp), so the cases of that harness can be replayed here too.
//
// Properties of the compressor:
//   - for every cycle it writes what the core gives, with zero bits up to a whole octet, into an
//     output of exactly max_packet_bytes(F) octets, and refuses the cycles that must be refused;
//   - an input of the wrong size or with a fill bit at '1', and an output one octet short, are
//     refused, and a refused start (F, M0, memory) is refused, all without any trace: the output
//     vectors that follow are still those of the core.
// Properties of the decompressor, for one that is given F and one that learns it:
//   - every output vector, given alone, gives the input vector, consumes exactly its bits and
//     writes no octet of the output after the vector;
//   - an output one octet short is refused without any trace, and so is a refused start;
//   - an output vector without its last octet is refused as truncated;
//   - after an unknown number of lost output vectors, a vector is obtained exactly when it is
//     sent (r_t = 1), and then it is the right one.
// Properties of the framing: the output vectors one after another are taken apart again; with a
// fill bit at '1' the reader stops there and says so.
//
// @req 3.2 3.3 5.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds124x0b1/ccsds124.hpp>
#include <ccsds124x0b1/framing.hpp>
#include <devtool/fuzz.hpp>

#include "format_encoder.hpp"
#include "output_decoder.hpp"
#include "output_library.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace {

namespace format = inputfmt::encoder;
using ccsds124::Error;
using testing124::LibraryCompressor;
using testing124::LibraryDecompressor;
using testing124::MemoryWords;
using testing124::Octets;
using testing124::octets_of;
using testing124::Packet;
using testing124::require;

/// @return whether a result is the error `expected`.
template <typename T> bool is_error(const T &result, Error expected) {
    return !result.has_value() && result.error() == expected;
}

/// @param[in] bits the bits of an output vector as text.
/// @return them as octets with zero bits up to a whole octet.
Octets packed_with_zeros(const std::string &bits) {
    testing124::SimpleBitSink sink;
    for (const char bit : bits) {
        sink.write_bits(bit == '1' ? 1U : 0U, 1U);
    }
    return sink.bytes();
}

/// @param[in] octets the octets of a vector of F bits with zero fill, F not a multiple of 8.
/// @return the same with the last fill bit at '1'.
Octets with_fill_bit(Octets octets) {
    octets.back() = static_cast<std::uint8_t>(octets.back() | 1U);
    return octets;
}

/// Starts that must be refused, on a compressor that may be in the middle of a stream.
void check_refused_starts(ccsds124::Compressor &compressor, const format::Input &in) {
    const Octets mask = octets_of(in.initial_mask);
    const std::size_t words = ccsds124::compressor_memory_words(in.length);
    MemoryWords memory(words, testing124::kGarbageMemory);
    const MemoryWords untouched = memory;
    for (const std::uint32_t length : {0U, 65536U}) {
        require(is_error(compressor.init(length, mask, memory), Error::InvalidParameter));
    }
    const auto short_mask = std::span(mask).first(mask.size() - 1U);
    require(is_error(compressor.init(in.length, short_mask, memory), Error::InvalidVector));
    if (in.length % 8U != 0U) {
        require(is_error(compressor.init(in.length, with_fill_bit(mask), memory),
                         Error::InvalidVector));
    }
    const std::span<std::uint32_t> too_small = std::span(memory).first(words - 1U);
    require(is_error(compressor.init(in.length, mask, too_small), Error::InsufficientMemory));
    require(memory == untouched);
    require(compressor.vector_length() == in.length);
}

/// Calls of compress() that must be refused without looking at the parameters.
void check_refused_calls(ccsds124::Compressor &compressor, const format::Cycle &cycle) {
    const ccsds124::CycleParams params = testing124::cycle_params(cycle.params);
    const Octets input = octets_of(cycle.input);
    const std::size_t room = ccsds124::max_packet_bytes(compressor.vector_length());
    Octets output(room, testing124::kGarbageOctet);
    const auto short_input = std::span(input).first(input.size() - 1U);
    require(is_error(compressor.compress(params, short_input, output), Error::InvalidVector));
    Octets longer = input;
    longer.push_back(0U);
    require(is_error(compressor.compress(params, longer, output), Error::InvalidVector));
    if (cycle.input.size() % 8U != 0U) {
        require(is_error(compressor.compress(params, with_fill_bit(input), output),
                         Error::InvalidVector));
    }
    const std::span<std::uint8_t> short_output = std::span(output).first(room - 1U);
    require(is_error(compressor.compress(params, input, short_output), Error::OutputOverflow));
    require(output == Octets(room, testing124::kGarbageOctet));
}

/// Compresses the run, with refused calls in between, and holds it against the core.
std::vector<Packet> check_compressor(const format::Input &in) {
    const std::vector<testing124::Sent> sent = testing124::compress_run(in);
    LibraryCompressor run(in.length, in.initial_mask);
    std::vector<Packet> packets;
    std::size_t next = 0;
    for (std::size_t n = 0; n < in.cycles.size(); ++n) {
        if (n < 2U) { // before the first cycle and in the middle of the stream
            check_refused_starts(run.compressor(), in);
        }
        check_refused_calls(run.compressor(), in.cycles[n]);
        Packet packet;
        const bool accepted = testing124::compress_cycle(run.compressor(), in.cycles[n], packet);
        require(accepted == in.cycles[n].allowed);
        if (accepted) {
            require(packet.bits == sent[next].bits.size());
            require(packet.octets == packed_with_zeros(sent[next].bits));
            packet.cycle = n;
            packets.push_back(std::move(packet));
            ++next;
        }
    }
    require(next == sent.size());
    return packets;
}

/// Starts that must be refused, on a decompressor that may be in the middle of a stream.
void check_refused_starts(ccsds124::Decompressor &decompressor, std::uint32_t length) {
    const std::uint32_t before = decompressor.vector_length();
    MemoryWords memory(ccsds124::decompressor_memory_words(length), testing124::kGarbageMemory);
    require(is_error(decompressor.init(memory, 65536U), Error::InvalidParameter));
    const std::span<std::uint32_t> too_small = std::span(memory).first(memory.size() - 1U);
    require(is_error(decompressor.init(too_small, length), Error::InsufficientMemory));
    // With F unknown, one word for each vector is the least.
    const std::size_t least = ccsds124::decompressor_memory_words(1U);
    MemoryWords few(least - 1U, testing124::kGarbageMemory);
    require(is_error(decompressor.init(few), Error::InsufficientMemory));
    require(decompressor.vector_length() == before);
}

/// Decompresses one output vector given alone and checks all that comes out.
void check_vector(ccsds124::Decompressor &decompressor, const Packet &packet,
                  const Octets &expected) {
    const std::size_t room = decompressor.output_bytes();
    Octets output(room + 1U, testing124::kGarbageOctet);
    const auto result = decompressor.decompress(packet.octets, testing124::lost_count(0), output);
    require(result.has_value());
    require((*result).vector_delivered && (*result).mask_synchronized);
    require((*result).bits_consumed == packet.bits);
    require(decompressor.vector_length() != 0U);
    require(expected.size() == ccsds124::vector_bytes(decompressor.vector_length()));
    require(std::equal(expected.begin(), expected.end(), output.begin()));
    for (std::size_t i = expected.size(); i < output.size(); ++i) {
        require(output[i] == testing124::kGarbageOctet);
    }
}

/// An output one octet short, and an output vector without its last octet.
void check_refused_vector(LibraryDecompressor &run, const Packet &packet) {
    ccsds124::Decompressor &decompressor = run.decompressor();
    Octets output(decompressor.output_bytes(), testing124::kGarbageOctet);
    const std::span<std::uint8_t> short_output = std::span(output).first(output.size() - 1U);
    require(
        is_error(decompressor.decompress(packet.octets, testing124::lost_count(0), short_output),
                 Error::OutputOverflow));
    const LibraryDecompressor::State before = run.save();
    const auto cut = std::span(packet.octets).first(packet.octets.size() - 1U);
    require(is_error(decompressor.decompress(cut, testing124::lost_count(0), output),
                     Error::TruncatedData));
    require(output == Octets(output.size(), testing124::kGarbageOctet));
    run.restore(before);
}

/// Saving and cutting cost time in proportion to F: only some output vectors are tried so.
constexpr std::size_t kRefusalBudget = std::size_t{1} << 19U;

/// An output vector after an unknown number of lost ones: only a vector that is sent can be
/// obtained (r_t = 1), and nothing else is written.
void check_unknown_loss(LibraryDecompressor &run, const Packet &packet, const Octets &expected,
                        bool uncompressed) {
    const LibraryDecompressor::State before = run.save();
    ccsds124::Decompressor &decompressor = run.decompressor();
    Octets output(decompressor.output_bytes(), testing124::kGarbageOctet);
    const auto result = decompressor.decompress(
        packet.octets, ccsds124::LossCount{.known = false, .lost = 0U}, output);
    require(result.has_value());
    require((*result).vector_delivered == uncompressed);
    if (uncompressed) {
        require(std::equal(expected.begin(), expected.end(), output.begin()));
    } else {
        require(output == Octets(output.size(), testing124::kGarbageOctet));
    }
    run.restore(before);
}

void check_packets(const format::Input &in, const std::vector<Packet> &packets) {
    LibraryDecompressor given(in.length, in.length);
    LibraryDecompressor learning(0U, format::kMaxLength);
    std::size_t budget = kRefusalBudget;
    for (std::size_t k = 0; k < packets.size(); ++k) {
        const Octets expected = octets_of(in.cycles[packets[k].cycle].input);
        if (k < 2U) {
            check_refused_starts(given.decompressor(), in.length);
        }
        if (in.length <= budget) {
            budget -= in.length;
            const bool uncompressed = in.cycles[packets[k].cycle].params.uncompressed;
            check_refused_vector(given, packets[k]);
            check_refused_vector(learning, packets[k]);
            check_unknown_loss(given, packets[k], expected, uncompressed);
            check_unknown_loss(learning, packets[k], expected, uncompressed);
        }
        check_vector(given.decompressor(), packets[k], expected);
        check_vector(learning.decompressor(), packets[k], expected);
        require(learning.decompressor().vector_length() == in.length);
    }
}

/// The output vectors one after another, and the same with one fill bit at '1'.
void check_framing(const format::Input &in, const std::vector<Packet> &packets) {
    Octets stream;
    std::size_t filled = packets.size(); // the first output vector that has fill bits
    std::size_t filled_end = 0;
    for (std::size_t k = 0; k < packets.size(); ++k) {
        stream.insert(stream.end(), packets[k].octets.begin(), packets[k].octets.end());
        if (filled == packets.size() && packets[k].bits % 8U != 0U) {
            filled = k;
            filled_end = stream.size();
        }
    }
    for (const bool spoiled : {false, true}) {
        if (spoiled && filled == packets.size()) {
            continue;
        }
        const Octets read = [&] {
            Octets copy = stream;
            if (spoiled) {
                copy[filled_end - 1U] = static_cast<std::uint8_t>(copy[filled_end - 1U] | 1U);
            }
            return copy;
        }();
        LibraryDecompressor run(0U, format::kMaxLength);
        ccsds124::FramedReader reader(read);
        std::size_t position = 0;
        for (std::size_t k = 0; k < packets.size(); ++k) {
            require(!reader.at_end());
            Octets output(run.decompressor().output_bytes(), testing124::kGarbageOctet);
            const auto result = reader.next(run.decompressor(), output);
            if (spoiled && k == filled) {
                require(is_error(result, Error::InvalidCodedData));
                require(reader.position() == position);
                break;
            }
            require(result.has_value());
            position += packets[k].octets.size();
            require(reader.position() == position);
            const Octets expected = octets_of(in.cycles[packets[k].cycle].input);
            require(std::equal(expected.begin(), expected.end(), output.begin()));
        }
        require(spoiled || reader.at_end());
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const format::Input in = format::parse(input);
    static_cast<void>(testing124::tools_roundtrip_output(input));
    if (!in.length_allowed()) {
        ccsds124::Compressor compressor;
        require(is_error(compressor.init(in.length, {}, {}), Error::InvalidParameter));
        require(compressor.vector_length() == 0U);
        return 0;
    }
    const std::vector<Packet> packets = check_compressor(in);
    check_packets(in, packets);
    check_framing(in, packets);
    return 0;
}
