// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: extreme sizes. F is at its maximum, 2^16 - 1 (3.2), or just below it, and the number of
// cycles is small. The vectors are made from a few bytes, so that the case files stay tiny. Input
// format: format_extreme.hpp.
//
// Properties:
//   - the compressor gives what the independent reference model gives, bit for bit
//     (output_reference.hpp);
//   - the library compressor, with an output of exactly max_packet_bytes(F) octets and memory of
//     exactly the size asked for, writes the same bits, and no output vector is longer than
//     max_packet_bits(F);
//   - a decompressor of the library that has to learn F, with memory for exactly the largest F,
//     takes the framed stream apart and gives every input vector back.
//
// @req 3.2 5.2 5.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds124x0b1/ccsds124.hpp>
#include <ccsds124x0b1/framing.hpp>
#include <devtool/fuzz.hpp>

#include "format_encoder.hpp"
#include "format_extreme.hpp"
#include "output_decoder.hpp"
#include "output_extreme.hpp"
#include "output_reference.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace {

namespace format = inputfmt::encoder;
using testing124::Octets;
using testing124::require;

void check_run(const format::Input &in) {
    const std::vector<testing124::Sent> sent = testing124::compress_run(in);
    const std::vector<testing124::Packet> packets = testing124::library_packets(in);
    require(packets.size() == sent.size());
    Octets stream;
    for (std::size_t k = 0; k < packets.size(); ++k) {
        require(packets[k].bits <= ccsds124::max_packet_bits(in.length));
        require(packets[k].bits == sent[k].bits.size());
        testing124::SimpleBitSink bits;
        for (const char bit : sent[k].bits) {
            bits.write_bits(bit == '1' ? 1U : 0U, 1U);
        }
        require(packets[k].octets == bits.bytes());
        stream.insert(stream.end(), packets[k].octets.begin(), packets[k].octets.end());
    }
    testing124::LibraryDecompressor run(0U, format::kMaxLength);
    ccsds124::FramedReader reader(stream);
    for (const testing124::Packet &packet : packets) {
        require(!reader.at_end());
        Octets output(run.decompressor().output_bytes(), testing124::kGarbageOctet);
        require(reader.next(run.decompressor(), output).has_value());
        const Octets expected = testing124::octets_of(in.cycles[packet.cycle].input);
        require(run.decompressor().vector_length() == in.length);
        require(std::equal(expected.begin(), expected.end(), output.begin()));
    }
    require(reader.at_end());
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const std::vector<std::uint8_t> run = inputfmt::extreme::to_encoder_input(input);
    static_cast<void>(testing124::reference_output(run));
    const format::Input in = format::parse(run);
    require(in.length_allowed());
    check_run(in);
    return 0;
}
