// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// A decoder of the core with its memory, for the harnesses of the decoder: output vectors are
// given as text ('0' and '1' in transmission order), and the whole state can be saved and
// restored. Test code, not library code.
#ifndef CCSDS124X0B1_FUZZ_DECODER_RUN_HPP
#define CCSDS124X0B1_FUZZ_DECODER_RUN_HPP

#include <ccsds124x0b1/core/decoder.hpp>

#include "core_vectors.hpp"
#include "format_vector.hpp"
#include "output_encoder.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace testing124 {

/// @param[in] text characters '0' and '1'.
/// @return the bits as bytes, the first bit most significant, the last byte padded with ones. A
///         source that is told the number of bits never sees the padding.
[[nodiscard]] inline std::vector<std::uint8_t> pack_bits(std::string_view text) {
    std::vector<std::uint8_t> bytes((text.size() + 7U) / 8U, 0U);
    for (std::size_t i = 0; i < bytes.size() * 8U; ++i) {
        if (i >= text.size() || text[i] == '1') {
            bytes[i / 8U] = static_cast<std::uint8_t>(bytes[i / 8U] | (0x80U >> (i % 8U)));
        }
    }
    return bytes;
}

/// What one call of the decoder gave.
struct Decoded {
    ccsds124::Status status = ccsds124::Status::Ok;
    ccsds124::DecodeResult result;
    std::string mask = "-";   ///< M_t, bit F-1 first, or "-" without it
    std::string vector = "-"; ///< I_t, bit F-1 first, or "-" without it
};

/// @param[in] view F bits as words of the core, or nothing.
/// @param[in] length F.
/// @return the bits, bit F-1 first; aborts when a bit above bit F-1 is set.
[[nodiscard]] inline std::string vector_text(ccsds124::ConstVectorView view, std::uint32_t length) {
    const Words words(view.data(), view.data() + view.size());
    return inputfmt::vector_spec::to_text(from_words(words, length));
}

/// @tparam kChecksHistory see ccsds124::BasicDecoder.
template <bool kChecksHistory> class BasicDecoderRun {
  public:
    /// All that a decoder holds: its object and its memory.
    struct State {
        Words block;
        ccsds124::BasicDecoder<kChecksHistory> decoder;
    };

    /// A decoder whose memory is exactly as large as needed and full of garbage.
    ///
    /// @param[in] length F given to the decoder, or 0 for it to learn F.
    /// @param[in] largest the vector length that the memory is sized for, at least `length`.
    BasicDecoderRun(std::uint32_t length, std::uint32_t largest)
        : block_(memory_words(largest), kGarbageWord) {
        require(length <= largest);
        require(decoder_.init(length, memory(view(block_), largest)) == ccsds124::Status::Ok);
    }

    BasicDecoderRun(const BasicDecoderRun &) = delete;
    BasicDecoderRun &operator=(const BasicDecoderRun &) = delete;
    BasicDecoderRun(BasicDecoderRun &&) = delete;
    BasicDecoderRun &operator=(BasicDecoderRun &&) = delete;
    ~BasicDecoderRun() = default;

    /// Decodes the output vector at the cursor of a source.
    ///
    /// @param[in,out] source the stream.
    /// @param[in] loss the output vectors lost before.
    /// @return what the decoder gave; the properties that every call must have are checked.
    [[nodiscard]] Decoded decode(SimpleBitSource &source, const ccsds124::LossCount &loss) {
        const std::uint64_t start = source.bit_count();
        const std::uint32_t known_before = decoder_.vector_length();
        Decoded out;
        out.status = decoder_.decode(source, loss, out.result);
        require(out.result.bits_consumed == source.bit_count() - start);
        require(out.result.effective_robustness <= ccsds124::kMaxEffectiveRobustness);
        require(known_before == 0U || decoder_.vector_length() == known_before);
        if (out.status != ccsds124::Status::Ok) {
            require(!out.result.mask_synchronized && !out.result.vector_delivered);
            require(decoder_.vector_length() == known_before);
        } else {
            require(!source.overrun());
        }
        if (out.result.mask_synchronized) {
            out.mask = vector_text(decoder_.mask(), decoder_.vector_length());
        }
        if (out.result.vector_delivered) {
            out.vector = vector_text(decoder_.vector(), decoder_.vector_length());
        }
        return out;
    }

    /// Decodes an output vector that is given alone.
    ///
    /// @param[in] bits its bits as text.
    /// @param[in] loss the output vectors lost before.
    /// @return as the other decode().
    [[nodiscard]] Decoded decode(std::string_view bits, const ccsds124::LossCount &loss) {
        const std::vector<std::uint8_t> bytes = pack_bits(bits);
        SimpleBitSource source(bytes, bits.size());
        return decode(source, loss);
    }

    /// Decodes an output vector as a unit of a transport (Decoder::decode_unit). The source holds
    /// all the bits, whatever the length of the unit is said to be.
    ///
    /// @param[in] bits its bits as text.
    /// @param[in] unit_bits the length of the unit that the decoder is told.
    /// @param[in] loss the output vectors lost before.
    /// @return the status and the result; the mask and the vector are not filled in.
    [[nodiscard]] Decoded decode_unit(std::string_view bits, std::uint64_t unit_bits,
                                      const ccsds124::LossCount &loss) {
        const std::vector<std::uint8_t> bytes = pack_bits(bits);
        SimpleBitSource source(bytes, bits.size());
        Decoded out;
        out.status = decoder_.decode_unit(source, unit_bits, loss, out.result);
        return out;
    }

    /// @return the decoder.
    [[nodiscard]] const ccsds124::BasicDecoder<kChecksHistory> &decoder() const { return decoder_; }

    /// @return the state, to be restored later.
    [[nodiscard]] State save() const { return State{.block = block_, .decoder = decoder_}; }

    /// @param[in] state a state saved from this object.
    void restore(const State &state) {
        require(state.block.size() == block_.size());
        std::ranges::copy(state.block, block_.begin()); // the memory stays where it is
        decoder_ = state.decoder;
    }

    /// @return the words of the kept mask and vector, empty while F is unknown.
    [[nodiscard]] Words kept() const {
        Words words;
        for (const ccsds124::ConstVectorView part : {decoder_.mask(), decoder_.vector()}) {
            words.insert(words.end(), part.data(), part.data() + part.size());
        }
        return words;
    }

  private:
    /// @return the words of memory of the decoder for F up to `largest`.
    [[nodiscard]] static std::size_t memory_words(std::uint32_t largest) {
        if constexpr (kChecksHistory) {
            return ccsds124::decoder_memory_words(largest);
        } else {
            return ccsds124::plain_decoder_memory_words(largest);
        }
    }

    /// @return the views of the decoder into a block of memory_words(largest) words.
    [[nodiscard]] static auto memory(ccsds124::VectorView block, std::uint32_t largest) {
        if constexpr (kChecksHistory) {
            return ccsds124::make_decoder_memory(block, largest);
        } else {
            return ccsds124::make_plain_decoder_memory(block, largest);
        }
    }

    Words block_;
    ccsds124::BasicDecoder<kChecksHistory> decoder_;
};

/// The forward decompressor, and the decoder without the history.
using DecoderRun = BasicDecoderRun<true>;
using PlainDecoderRun = BasicDecoderRun<false>;

/// @param[in] status a status of decode().
/// @return its name in the outputs of the harnesses.
[[nodiscard]] inline std::string decode_status_name(ccsds124::Status status) {
    if (status == ccsds124::Status::Ok) {
        return "ok";
    }
    if (status == ccsds124::Status::TruncatedData) {
        return "truncated";
    }
    if (status == ccsds124::Status::InvalidCodedData) {
        return "invalid";
    }
    require(status == ccsds124::Status::InsufficientMemory);
    return "memory";
}

/// @param[in] lost output vectors lost before.
/// @return a known loss count.
[[nodiscard]] inline ccsds124::LossCount lost_count(std::uint32_t lost) {
    return ccsds124::LossCount{.known = true, .lost = lost};
}

} // namespace testing124

#endif // CCSDS124X0B1_FUZZ_DECODER_RUN_HPP
