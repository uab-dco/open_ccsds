// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_encoder defines for an input, as text: "init refused" for a refused
// length; else one line per cycle, the bits of o_t as '0' and '1' in transmission order, or
// "refused". The harness checks properties on it, and main/check_expected.cpp compares it with
// the files under sample/out/. Test code, not library code.
#ifndef CCSDS124X0B1_FUZZ_OUTPUT_ENCODER_HPP
#define CCSDS124X0B1_FUZZ_OUTPUT_ENCODER_HPP

#include <ccsds124x0b1/core/encoder.hpp>

#include "core_vectors.hpp"
#include "format_encoder.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing124 {

/// What memory of an encoder holds before the first use: nothing may depend on it.
inline constexpr std::uint32_t kGarbageWord = 0xA5C3F00FU;

/// An encoder with its memory, exactly as large as needed and full of garbage.
class EncoderRun {
  public:
    /// @param[in] length F, 1 to 65535.
    explicit EncoderRun(std::uint32_t length)
        : length_(length), block_(ccsds124::encoder_memory_words(length), kGarbageWord),
          memory_(ccsds124::make_encoder_memory(view(block_), length)) {}

    EncoderRun(const EncoderRun &) = delete;
    EncoderRun &operator=(const EncoderRun &) = delete;
    EncoderRun(EncoderRun &&) = delete;
    EncoderRun &operator=(EncoderRun &&) = delete;
    ~EncoderRun() = default;

    /// @param[in] initial_mask M0, F bits.
    /// @return what Encoder::init says.
    [[nodiscard]] ccsds124::Status init(const inputfmt::vector_spec::Bits &initial_mask) {
        const Words words = to_words(initial_mask);
        return encoder_.init(length_, view(words), memory_);
    }

    /// Runs one cycle.
    ///
    /// @param[in] cycle the parameters and the input vector.
    /// @return the line of the output: o_t, or "refused".
    [[nodiscard]] std::string step(const inputfmt::encoder::Cycle &cycle) {
        ccsds124::CycleParams params;
        params.robustness = static_cast<std::uint8_t>(cycle.params.robustness);
        params.new_mask = cycle.params.new_mask;
        params.send_mask = cycle.params.send_mask;
        params.uncompressed = cycle.params.uncompressed;
        const Words input = to_words(cycle.input);
        SimpleBitSink sink;
        const ccsds124::Status status = encoder_.encode(params, view(input), sink);
        if (status == ccsds124::Status::InvalidParameter) {
            require(sink.bit_count() == 0U);
            return "refused";
        }
        require(status == ccsds124::Status::Ok);
        return sink.text();
    }

    /// @return the encoder.
    [[nodiscard]] ccsds124::Encoder &encoder() { return encoder_; }

    /// @return the views of its memory.
    [[nodiscard]] const ccsds124::EncoderMemory &memory() const { return memory_; }

    /// @return the mask M_t after a cycle.
    [[nodiscard]] inputfmt::vector_spec::Bits mask() const {
        const Words words(memory_.mask.data(), memory_.mask.data() + memory_.mask.size());
        return from_words(words, length_);
    }

  private:
    std::uint32_t length_;
    Words block_;
    ccsds124::EncoderMemory memory_;
    ccsds124::Encoder encoder_;
};

/// @param[in] data an input of fuzz_encoder.
/// @return the output of the harness.
[[nodiscard]] inline std::string encoder_output(std::span<const std::uint8_t> data) {
    const inputfmt::encoder::Input in = inputfmt::encoder::parse(data);
    if (!in.length_allowed()) {
        ccsds124::Encoder encoder;
        const ccsds124::EncoderMemory none;
        require(encoder.init(in.length, ccsds124::ConstVectorView(), none) ==
                ccsds124::Status::InvalidParameter);
        return "init refused\n";
    }
    EncoderRun run(in.length);
    require(run.init(in.initial_mask) == ccsds124::Status::Ok);
    std::string out;
    for (const inputfmt::encoder::Cycle &cycle : in.cycles) {
        out += run.step(cycle) + "\n";
    }
    return out;
}

} // namespace testing124

#endif // CCSDS124X0B1_FUZZ_OUTPUT_ENCODER_HPP
