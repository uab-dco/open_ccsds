// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The runs and the text outputs of the harnesses of the library, and the library objects with
// their memory. Octets are written as two hexadecimal digits each. Test code, not library code.
//
//   fuzz_tools_roundtrip  "init refused" for a refused F; else one line per cycle: "refused", or
//                         the octets that the compressor wrote for o_t.
//   fuzz_tools_decode     one line per output vector of the stream: "ok V=<V_t>
//                         bits=<bits of o_t> I=<the octets of I_t>", or the name of the error,
//                         which ends the output.
#ifndef CCSDS124X0B1_FUZZ_OUTPUT_LIBRARY_HPP
#define CCSDS124X0B1_FUZZ_OUTPUT_LIBRARY_HPP

#include <ccsds124x0b1/ccsds124.hpp>
#include <ccsds124x0b1/framing.hpp>

#include "format_encoder.hpp"
#include "format_tools_decode.hpp"
#include "format_vector.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace testing124 {

using Octets = std::vector<std::uint8_t>;
using MemoryWords = std::vector<std::uint32_t>;

/// What memory and outputs hold before the first use: nothing may depend on it.
inline constexpr std::uint32_t kGarbageMemory = 0xA5C3F00FU;
inline constexpr std::uint8_t kGarbageOctet = 0x5A;

/// @param[in] octets any octets.
/// @return two hexadecimal digits for each one.
[[nodiscard]] inline std::string hex(std::span<const std::uint8_t> octets) {
    constexpr std::string_view kDigits = "0123456789abcdef";
    std::string text;
    text.reserve(2U * octets.size());
    for (const std::uint8_t octet : octets) {
        text.push_back(kDigits[octet >> 4U]);
        text.push_back(kDigits[octet & 0x0FU]);
    }
    return text;
}

/// @param[in] vector F bits.
/// @return its octets in the layout of format_vector.hpp, which is that of the library with
///         zero fill (raw_vectors.hpp).
[[nodiscard]] inline Octets octets_of(const inputfmt::vector_spec::Bits &vector) {
    Octets record;
    inputfmt::vector_spec::append_raw(record, vector);
    return {record.begin() + 1, record.end()};
}

/// @param[in] error an error of the library.
/// @return its name in the outputs of the harnesses.
[[nodiscard]] inline std::string error_name(ccsds124::Error error) {
    using ccsds124::Error;
    switch (error) {
    case Error::InvalidParameter:
        return "parameter";
    case Error::InsufficientMemory:
        return "memory";
    case Error::InvalidVector:
        return "vector";
    case Error::OutputOverflow:
        return "overflow";
    case Error::InvalidCodedData:
        return "invalid";
    case Error::TruncatedData:
        return "truncated";
    case Error::UndecodableVector:
        return "undecodable";
    }
    require(false);
    return "";
}

/// @param[in] params the parameters of a cycle of a harness input.
/// @return the parameters as the library takes them.
[[nodiscard]] inline ccsds124::CycleParams cycle_params(const inputfmt::encoder::Params &params) {
    return ccsds124::CycleParams{.robustness = static_cast<std::uint8_t>(params.robustness),
                                 .new_mask = params.new_mask,
                                 .send_mask = params.send_mask,
                                 .uncompressed = params.uncompressed};
}

/// A compressor of the library with its memory, exactly as large as needed and full of garbage.
class LibraryCompressor {
  public:
    /// @param[in] length F, 1 to 65535.
    /// @param[in] initial_mask M0, F bits.
    LibraryCompressor(std::uint32_t length, const inputfmt::vector_spec::Bits &initial_mask)
        : memory_(ccsds124::compressor_memory_words(length), kGarbageMemory) {
        require(compressor_.init(length, octets_of(initial_mask), memory_).has_value());
        require(compressor_.vector_length() == length);
    }

    LibraryCompressor(const LibraryCompressor &) = delete;
    LibraryCompressor &operator=(const LibraryCompressor &) = delete;
    LibraryCompressor(LibraryCompressor &&) = delete;
    LibraryCompressor &operator=(LibraryCompressor &&) = delete;
    ~LibraryCompressor() = default;

    /// @return the compressor.
    [[nodiscard]] ccsds124::Compressor &compressor() { return compressor_; }

  private:
    MemoryWords memory_;
    ccsds124::Compressor compressor_;
};

/// A decompressor of the library with its memory, exactly as large as needed and full of
/// garbage. The whole state can be saved and restored.
class LibraryDecompressor {
  public:
    struct State {
        MemoryWords memory;
        ccsds124::Decompressor decompressor;
    };

    /// @param[in] length F given to the decompressor, or 0 for it to learn F.
    /// @param[in] largest the vector length that the memory is sized for, at least `length`.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): F, then the size of the memory
    LibraryDecompressor(std::uint32_t length, std::uint32_t largest)
        : memory_(ccsds124::decompressor_memory_words(largest), kGarbageMemory) {
        require(decompressor_.init(memory_, length).has_value());
        require(decompressor_.vector_length() == length);
        require(decompressor_.capacity() >= largest);
    }

    LibraryDecompressor(const LibraryDecompressor &) = delete;
    LibraryDecompressor &operator=(const LibraryDecompressor &) = delete;
    LibraryDecompressor(LibraryDecompressor &&) = delete;
    LibraryDecompressor &operator=(LibraryDecompressor &&) = delete;
    ~LibraryDecompressor() = default;

    /// @return the decompressor.
    [[nodiscard]] ccsds124::Decompressor &decompressor() { return decompressor_; }

    /// @return the state, to be restored later.
    [[nodiscard]] State save() const {
        return State{.memory = memory_, .decompressor = decompressor_};
    }

    /// @param[in] state a state saved from this object.
    void restore(const State &state) {
        require(state.memory.size() == memory_.size());
        for (std::size_t i = 0; i < memory_.size(); ++i) { // the memory stays where it is
            memory_[i] = state.memory[i];
        }
        decompressor_ = state.decompressor;
    }

  private:
    MemoryWords memory_;
    ccsds124::Decompressor decompressor_;
};

/// One output vector of a run of the library compressor.
struct Packet {
    std::size_t cycle = 0; ///< index in the cycles of the input, refused ones counted
    std::uint32_t bits = 0;
    Octets octets; ///< what the compressor wrote for o_t
};

/// Compresses one cycle into an output of exactly max_packet_bytes(F) octets.
///
/// @param[in,out] compressor the compressor.
/// @param[in] cycle the parameters and the input vector.
/// @param[out] packet o_t, when it was not refused.
/// @return whether the cycle was accepted; the only refusal that can happen is that of the
///         parameters, which leaves the output as it was.
[[nodiscard]] inline bool compress_cycle(ccsds124::Compressor &compressor,
                                         const inputfmt::encoder::Cycle &cycle, Packet &packet) {
    Octets output(ccsds124::max_packet_bytes(compressor.vector_length()), kGarbageOctet);
    const auto result =
        compressor.compress(cycle_params(cycle.params), octets_of(cycle.input), output);
    if (!result.has_value()) {
        require(result.error() == ccsds124::Error::InvalidParameter);
        require(output == Octets(output.size(), kGarbageOctet));
        return false;
    }
    require((*result).bytes == ccsds124::octets_for_bits((*result).bits));
    require((*result).bytes <= output.size());
    packet.bits = (*result).bits;
    output.resize((*result).bytes);
    packet.octets = std::move(output);
    return true;
}

/// @param[in] in the parsed input of fuzz_encoder; its F must be allowed.
/// @return one entry for each cycle that was not refused.
[[nodiscard]] inline std::vector<Packet> library_packets(const inputfmt::encoder::Input &in) {
    LibraryCompressor run(in.length, in.initial_mask);
    std::vector<Packet> packets;
    for (std::size_t n = 0; n < in.cycles.size(); ++n) {
        Packet packet;
        const bool accepted = compress_cycle(run.compressor(), in.cycles[n], packet);
        require(accepted == in.cycles[n].allowed);
        if (accepted) {
            packet.cycle = n;
            packets.push_back(std::move(packet));
        }
    }
    return packets;
}

/// @param[in] data an input in the format of fuzz_encoder.
/// @return the output of fuzz_tools_roundtrip.
[[nodiscard]] inline std::string tools_roundtrip_output(std::span<const std::uint8_t> data) {
    const inputfmt::encoder::Input in = inputfmt::encoder::parse(data);
    if (!in.length_allowed()) {
        return "init refused\n";
    }
    const std::vector<Packet> packets = library_packets(in);
    std::string out;
    std::size_t next = 0;
    for (std::size_t n = 0; n < in.cycles.size(); ++n) {
        if (!in.cycles[n].allowed) {
            out += "refused\n";
            continue;
        }
        out += hex(packets[next].octets) + "\n";
        ++next;
    }
    return out;
}

/// @param[in] data an input of fuzz_tools_decode.
/// @return the output of the harness.
[[nodiscard]] inline std::string tools_decode_output(std::span<const std::uint8_t> data) {
    const inputfmt::tools_decode::Input in = inputfmt::tools_decode::parse(data);
    MemoryWords memory(ccsds124::decompressor_memory_words(in.largest), kGarbageMemory);
    ccsds124::Decompressor decompressor;
    require(decompressor.init(memory, in.length).has_value()); // the memory fits the length
    ccsds124::FramedReader reader(in.stream);
    std::string out;
    for (std::size_t n = 0; n < in.max_vectors() && !reader.at_end(); ++n) {
        Octets vector(decompressor.output_bytes(), kGarbageOctet);
        const auto result = reader.next(decompressor, vector);
        if (!result.has_value()) {
            out += error_name(result.error()) + "\n";
            break;
        }
        const std::size_t size = ccsds124::vector_bytes(decompressor.vector_length());
        out += "ok V=" + std::to_string((*result).effective_robustness) +
               " bits=" + std::to_string((*result).bits_consumed) +
               " I=" + hex(std::span(vector).first(size)) + "\n";
    }
    return out;
}

} // namespace testing124

#endif // CCSDS124X0B1_FUZZ_OUTPUT_LIBRARY_HPP
