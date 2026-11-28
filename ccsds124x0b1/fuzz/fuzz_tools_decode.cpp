// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: decode first, through the library: any octets read as a framed stream
// (framing.hpp). Input format: format_tools_decode.hpp. The decompressor is derived (the standard
// has none).
//
// Properties:
//   - the reader and the library decompressor give, vector by vector, what the core decoder gives
//     on the same bits: the same error; or "undecodable" when the core gives no input vector; or
//     "invalid" when a bit between the end of o_t and the next octet is '1'; or else the same
//     V_t, number of bits and input vector. The reader moves to the next octet after o_t, and
//     stays on an error; no octet of the output after the vector is written;
//   - decode first: the vectors that were obtained, compressed again by the
//     library with R_t = 0, p_t = 0, M0 of zeros and f_t = r_t = 1 at t = 0 only, framed and
//     decompressed again, come out as they were.
//
// @req 5.2 5.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds124x0b1/ccsds124.hpp>
#include <ccsds124x0b1/framing.hpp>
#include <devtool/fuzz.hpp>

#include "decoder_run.hpp"
#include "format_tools_decode.hpp"
#include "output_library.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace {

using ccsds124::Error;
using ccsds124::Status;
using inputfmt::vector_spec::Bits;
using testing124::LibraryDecompressor;
using testing124::Octets;
using testing124::require;

/// What the reader must give for the next output vector, found with the core.
struct Step {
    bool ok = false;
    Error error = Error::InvalidCodedData; ///< without ok
    std::size_t octets = 0;                ///< with ok: those that o_t and its fill take
    ccsds124::DecodeResult result;         ///< with ok
    Bits vector;                           ///< with ok, and when only the fill is wrong; else empty
};

/// @param[in,out] core the core decoder of the stream.
/// @param[in] rest the stream from the next output vector on.
/// @param[in] first whether that is the first one, whose time index the reader does not claim.
Step expected_step(testing124::DecoderRun &core, std::span<const std::uint8_t> rest, bool first) {
    testing124::SimpleBitSource source(rest);
    const testing124::Decoded decoded =
        core.decode(source, ccsds124::LossCount{.known = !first, .lost = 0U});
    Step step;
    if (decoded.status != Status::Ok) {
        require(decoded.status == Status::TruncatedData ||
                decoded.status == Status::InvalidCodedData ||
                decoded.status == Status::InsufficientMemory);
        step.error = decoded.status == Status::TruncatedData        ? Error::TruncatedData
                     : decoded.status == Status::InsufficientMemory ? Error::InsufficientMemory
                                                                    : Error::InvalidCodedData;
        return step;
    }
    if (!decoded.result.vector_delivered) {
        step.error = Error::UndecodableVector;
        return step;
    }
    // From here on the decompressor has delivered the vector, whatever the reader says.
    step.vector = inputfmt::vector_spec::from_text(decoded.vector);
    const auto bits = static_cast<std::size_t>(decoded.result.bits_consumed);
    step.octets = (bits + 7U) / 8U;
    for (std::size_t i = bits; i < 8U * step.octets; ++i) {
        if (testing124::stream_bit(rest, i) != 0U) {
            step.error = Error::InvalidCodedData;
            return step;
        }
    }
    step.ok = true;
    step.result = decoded.result;
    return step;
}

/// Reads the stream with the library and the core side by side.
///
/// @return the vectors that were obtained.
std::vector<Bits> check_stream(const inputfmt::tools_decode::Input &in) {
    testing124::DecoderRun core(in.length, in.largest);
    LibraryDecompressor run(in.length, in.largest);
    require(run.decompressor().capacity() == core.decoder().capacity());
    ccsds124::FramedReader reader(in.stream);
    std::vector<Bits> vectors;
    for (std::size_t n = 0; n < in.max_vectors() && !reader.at_end(); ++n) {
        const std::size_t position = reader.position();
        const Step step = expected_step(core, in.stream.subspan(position), position == 0U);
        Octets output(run.decompressor().output_bytes() + 1U, testing124::kGarbageOctet);
        const auto result = reader.next(run.decompressor(), output);
        require(result.has_value() == step.ok);
        // With a fill bit at '1' the vector was written before the reader looked at the fill.
        const Octets expected = step.vector.empty() ? Octets{} : testing124::octets_of(step.vector);
        require(std::equal(expected.begin(), expected.end(), output.begin()));
        for (std::size_t i = expected.size(); i < output.size(); ++i) {
            require(output[i] == testing124::kGarbageOctet);
        }
        if (!step.ok) {
            require(result.error() == step.error);
            require(reader.position() == position);
            break;
        }
        require(reader.position() == position + step.octets);
        require((*result).vector_delivered);
        require((*result).bits_consumed == step.result.bits_consumed);
        require((*result).effective_robustness == step.result.effective_robustness);
        require((*result).mask_synchronized == step.result.mask_synchronized);
        vectors.push_back(step.vector);
    }
    return vectors;
}

/// Compresses vectors with the library, frames them and reads them back.
void check_again(const std::vector<Bits> &vectors) {
    const auto length = static_cast<std::uint32_t>(vectors.front().size());
    testing124::LibraryCompressor compressor(length, Bits(length, false));
    Octets stream;
    for (std::size_t t = 0; t < vectors.size(); ++t) {
        inputfmt::encoder::Cycle cycle;
        cycle.params.send_mask = t == 0U;
        cycle.params.uncompressed = t == 0U;
        cycle.input = vectors[t];
        testing124::Packet packet;
        require(testing124::compress_cycle(compressor.compressor(), cycle, packet));
        stream.insert(stream.end(), packet.octets.begin(), packet.octets.end());
    }
    LibraryDecompressor run(0U, length);
    ccsds124::FramedReader reader(stream);
    for (const Bits &vector : vectors) {
        require(!reader.at_end());
        Octets output(run.decompressor().output_bytes(), testing124::kGarbageOctet);
        require(reader.next(run.decompressor(), output).has_value());
        const Octets expected = testing124::octets_of(vector);
        require(std::equal(expected.begin(), expected.end(), output.begin()));
    }
    require(reader.at_end());
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    static_cast<void>(testing124::tools_decode_output(input));
    const inputfmt::tools_decode::Input in = inputfmt::tools_decode::parse(input);
    const std::vector<Bits> vectors = check_stream(in);
    if (!vectors.empty()) {
        check_again(vectors);
    }
    return 0;
}
