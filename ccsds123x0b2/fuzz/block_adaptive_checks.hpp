// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Pieces shared by the harnesses of the block-adaptive coder. Test code, not library code.
#ifndef CCSDS123X0B2_FUZZ_BLOCK_ADAPTIVE_CHECKS_HPP
#define CCSDS123X0B2_FUZZ_BLOCK_ADAPTIVE_CHECKS_HPP

#include <ccsds123x0b2/block_adaptive/decoder.hpp>
#include <ccsds123x0b2/block_adaptive/encoder.hpp>

#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace testing_block_adaptive {

namespace ba = ccsds123::block_adaptive;
using testing123::require;

/// @param[in] params valid parameters.
/// @param[in] samples the sequence.
/// @return the coded data.
[[nodiscard]] inline testing123::SimpleBitSink encode(const ba::Params &params,
                                                      std::span<const std::uint32_t> samples) {
    ba::Encoder encoder;
    require(encoder.init(params) == ba::Status::Ok);
    testing123::SimpleBitSink sink;
    for (const std::uint32_t sample : samples) {
        encoder.encode(sample, sink);
    }
    encoder.finish(sink);
    return sink;
}

/// @param[in] resolution n, 2 to 32.
/// @param[in,out] samples any values; each is reduced to its n low bits.
inline void reduce_samples(unsigned resolution, std::vector<std::uint32_t> &samples) {
    const std::uint32_t mask = ba::max_sample(resolution);
    std::ranges::for_each(samples, [mask](std::uint32_t &sample) { sample &= mask; });
}

/// What the decoder makes of a stream.
struct Decoded {
    ba::Status status = ba::Status::Ok; ///< of the first call that failed, finish() included
    std::vector<std::uint32_t> samples; ///< those decoded before an error
    std::int64_t consumed = 0;          ///< bits read from the stream
};

/// Decodes a sequence and checks what holds for any stream: every sample fits in n bits, no
/// error comes with a sample, an error is final, and Status::Ok never comes with an overrun.
///
/// @param[in] params valid parameters.
/// @param[in] count the length of the sequence.
/// @param[in] stream the coded data.
/// @return the result.
[[nodiscard]] inline Decoded decode(const ba::Params &params, std::size_t count,
                                    std::span<const std::uint8_t> stream) {
    ba::Decoder decoder;
    require(decoder.init(params, count) == ba::Status::Ok);
    testing123::SimpleBitSource source(stream);
    const std::uint32_t largest = ba::max_sample(params.resolution);
    Decoded result;
    while (result.status == ba::Status::Ok && result.samples.size() < count) {
        std::uint32_t sample = 0;
        result.status = decoder.decode(source, sample);
        if (result.status == ba::Status::Ok) {
            require(sample <= largest);
            require(!source.overrun());
            result.samples.push_back(sample);
        } else {
            require(sample == 0);
        }
    }
    if (result.status == ba::Status::Ok) {
        result.status = decoder.finish(source);
        require(result.status != ba::Status::Ok || !source.overrun());
    }
    if (result.status != ba::Status::Ok) {
        std::uint32_t sample = 1;
        const std::int64_t position = source.position();
        require(decoder.decode(source, sample) == result.status);
        require(decoder.finish(source) == result.status);
        require(sample == 0 && source.position() == position);
    }
    result.consumed = source.position();
    return result;
}

} // namespace testing_block_adaptive

#endif // CCSDS123X0B2_FUZZ_BLOCK_ADAPTIVE_CHECKS_HPP
