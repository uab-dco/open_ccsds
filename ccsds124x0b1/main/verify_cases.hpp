// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The input cases of the external encoder verification set (main/verify_samples.cpp): how a case
// file is read and how the compressor of the library runs over it. Tool code: the STL is used
// freely.
//
// NOT FROM THE STANDARD. The layout of a case is that of the description that comes with the set
// (encoder_verification/README.md, not in the repository). Its numbers are big endian:
//   F in 32 bits; M_0 in ceil(F / 8) octets; then, for each input vector, one flag octet and the
//   vector in ceil(F / 8) octets.
// The flag octet, from its most significant bit: reserved (ignored), f_t, p_t, r_t, and R_t in
// four bits. The expected output holds the output vectors, each filled with zero bits to an octet,
// up to the last one before the first thing that is not allowed: an F outside the standard,
// parameters that are not allowed, a fill bit at '1' in M_0 or in a vector, or an input that ends
// inside a vector.
#ifndef CCSDS124X0B1_MAIN_VERIFY_CASES_HPP
#define CCSDS124X0B1_MAIN_VERIFY_CASES_HPP

#include "tool_support.hpp"

#include <ccsds124x0b1/ccsds124.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace verify124 {

using Bytes = std::vector<std::uint8_t>;

/// The octets of the field F of a case.
inline constexpr std::size_t kLengthOctets = 4U;

/// One input vector of a case with its flag octet.
struct Cycle {
    ccsds124::CycleParams params;
    std::span<const std::uint8_t> vector; ///< vector_bytes(F) octets, not checked
};

/// A case file taken apart.
struct EncoderCase {
    std::uint32_t length = 0U;          ///< F as the file gives it, 0 when it does not
    std::span<const std::uint8_t> mask; ///< M_0, not checked
    std::vector<Cycle> cycles;          ///< the whole input vectors
    /// Empty when the file holds F, M_0 and whole input vectors only; else what is wrong with the
    /// file, apart from what only the compressor looks at.
    std::string defect;
};

/// @param[in] flags a flag octet.
/// @return the parameters that it holds, allowed or not.
[[nodiscard]] inline ccsds124::CycleParams read_flags(std::uint8_t flags) {
    return ccsds124::CycleParams{.robustness = static_cast<std::uint8_t>(flags & 0x0FU),
                                 .new_mask = (flags & 0x20U) != 0U,
                                 .send_mask = (flags & 0x40U) != 0U,
                                 .uncompressed = (flags & 0x10U) != 0U};
}

/// @param[in] bytes a case file; the result refers to it.
/// @return its parts.
[[nodiscard]] inline EncoderCase parse_case(std::span<const std::uint8_t> bytes) {
    EncoderCase parts;
    if (bytes.size() < kLengthOctets) {
        parts.defect = "input ends inside F";
        return parts;
    }
    for (std::size_t i = 0; i < kLengthOctets; ++i) {
        parts.length = (parts.length << 8U) | bytes[i];
    }
    if (parts.length < ccsds124::kMinVectorLength || parts.length > ccsds124::kMaxVectorLength) {
        parts.defect = "F outside the standard";
        return parts;
    }
    const std::size_t size = ccsds124::vector_bytes(parts.length);
    std::span<const std::uint8_t> rest = bytes.subspan(kLengthOctets);
    if (rest.size() < size) {
        parts.defect = "input ends inside M_0";
        return parts;
    }
    parts.mask = rest.first(size);
    rest = rest.subspan(size);
    while (rest.size() >= size + 1U) {
        parts.cycles.push_back(
            Cycle{.params = read_flags(rest[0]), .vector = rest.subspan(1U, size)});
        rest = rest.subspan(size + 1U);
    }
    if (!rest.empty()) {
        parts.defect = "input ends inside an input vector";
    }
    return parts;
}

/// What the compressor gives for a case.
struct Compressed {
    Bytes bytes;                     ///< the output vectors, one after another
    std::vector<std::size_t> starts; ///< the first octet of each; its size is their number
    std::string stop;                ///< why no further output vector follows
};

/// @param[in] error why a cycle was refused.
/// @param[in] params its parameters.
/// @return the reason in words.
[[nodiscard]] inline std::string refusal(ccsds124::Error error,
                                         const ccsds124::CycleParams &params) {
    if (error == ccsds124::Error::InvalidVector) {
        return "an input vector has a fill bit at 1";
    }
    if (error == ccsds124::Error::InvalidParameter) {
        return params.robustness > ccsds124::kMaxRobustness ? "R above 7"
                                                            : "f or r is 0 while t <= R";
    }
    return tool124::describe(error);
}

/// Runs the compressor over a case until the first thing that is refused.
///
/// @param[in] parts the case.
/// @return the output.
[[nodiscard]] inline Compressed compress_case(const EncoderCase &parts) {
    Compressed made;
    if (parts.mask.empty()) {
        made.stop = parts.defect;
        return made;
    }
    ccsds124::Compressor compressor;
    std::vector<std::uint32_t> memory(ccsds124::compressor_memory_words(parts.length));
    const auto started = compressor.init(parts.length, parts.mask, memory);
    if (!started.has_value()) {
        made.stop = started.error() == ccsds124::Error::InvalidVector
                        ? "M_0 has a fill bit at 1"
                        : tool124::describe(started.error());
        return made;
    }
    Bytes packet(ccsds124::max_packet_bytes(parts.length));
    for (const Cycle &cycle : parts.cycles) {
        const auto size = compressor.compress(cycle.params, cycle.vector, packet);
        if (!size.has_value()) {
            made.stop = refusal(size.error(), cycle.params);
            return made;
        }
        made.starts.push_back(made.bytes.size());
        made.bytes.insert(made.bytes.end(), packet.begin(),
                          packet.begin() + static_cast<std::ptrdiff_t>((*size).bytes));
    }
    made.stop = parts.defect.empty() ? "end of the input" : parts.defect;
    return made;
}

} // namespace verify124

#endif // CCSDS124X0B1_MAIN_VERIFY_CASES_HPP
