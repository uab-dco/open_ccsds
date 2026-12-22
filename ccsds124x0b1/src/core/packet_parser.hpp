// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_PACKET_PARSER_HPP
#define CCSDS124X0B1_CORE_PACKET_PARSER_HPP

// Hardware-ready core (C++17). Reading the part of an output vector o_t that needs no state: h_t
// and q_t (5.3.3.1, 5.3.3.2). The length of u_t depends on the mask, so it is read by the decoder.
//
// DERIVED: the standard specifies the compressor only and says nothing about reading its output
// (the note of 5.2.2 only says that a decompressor can parse the code of COUNT). Every function
// here is the inverse of the clause it names, and every refusal is ours: bits that equations 9 to
// 22 cannot produce, as far as h_t and q_t alone show it. The refusals are named N-1, N-2 and N-4
// in doc/architecture.md, section 9, which also lists those that need more than the prefix.

#include <ccsds124x0b1/core/bit_extract.hpp>
#include <ccsds124x0b1/core/bit_vector.hpp>
#include <ccsds124x0b1/core/contracts.hpp>
#include <ccsds124x0b1/core/limits.hpp>
#include <ccsds124x0b1/core/run_length.hpp>
#include <ccsds124x0b1/core/status.hpp>
#include <ccsds124x0b1/core/stream_interface.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds124 {

/// The single values of h_t and q_t of one output vector.
struct PacketPrefix {
    std::uint8_t effective_robustness = 0U; ///< V_t
    bool values_flag_present = false;       ///< e_t is not empty: V_t > 0 and X_t != 0
    bool values_present = false;            ///< e_t is '1': k_t and c_t are in the stream
    bool new_mask_twice = false;            ///< c_t is '1'
    bool no_flags = false;                  ///< d_t
    bool mask_sent = false;                 ///< q_t starts with '1', so f_t is 1
};

/// Where the parser puts the vectors of h_t and q_t. Each has word_count(limit) words, with the
/// limit that is given to parse_prefix().
struct PrefixVectors {
    VectorView changes;   ///< written: <X_t>, the positions coded by RLE(X_t)
    VectorView values;    ///< written: y_t at the positions of <X_t> when k_t is sent, else zeros
    VectorView transform; ///< written: M_t XOR (M_t<<) when the mask is sent, else zeros
};

namespace internal {

/// Reads a field of one bit. The caller checks source.overrun().
///
/// @param[in,out] source the stream.
/// @return whether the bit is '1'; false past the end of the stream.
template <typename Source> [[nodiscard]] bool read_flag(Source &source) noexcept {
    const std::uint32_t bit = source.peek_bits(1U);
    source.skip_bits(1U);
    return bit != 0U;
}

/// @param[in] vector any vector.
/// @return whether it has a '1'.
[[nodiscard]] inline bool has_one(ConstVectorView vector) noexcept {
    std::uint32_t any = 0U;
    for (std::size_t w = 0; w < vector.size(); ++w) {
        any |= vector[w];
    }
    return any != 0U;
}

/// @req 5.3.3.1 Reads e_t, k_t and c_t: the inverse of equations 18 to 20.
///
/// @param[in,out] source the stream, just after BIT_4(V_t).
/// @param[in] changes <X_t>.
/// @param[in] values zeros on entry; y_t is put at the positions of <X_t> when k_t is sent.
/// @param[in,out] prefix V_t is set on entry; what e_t and c_t say is added.
/// @return Status::Ok; Status::TruncatedData; or Status::InvalidCodedData when e_t is '1' and all
///         bits of k_t are '0' (N-4).
template <typename Source>
[[nodiscard]] Status read_mask_values(Source &source, ConstVectorView changes, VectorView values,
                                      PacketPrefix &prefix) noexcept {
    // Equation 18: e_t is empty when V_t = 0 or X_t = 0.
    const bool changes_seen = has_one(changes);
    prefix.values_flag_present = prefix.effective_robustness > 0U && changes_seen;
    if (!prefix.values_flag_present) {
        return Status::Ok;
    }
    prefix.values_present = read_flag(source); // e_t
    if (!prefix.values_present) {
        return Status::Ok; // y_t = 0
    }
    // k_t = y_t = BE(<~M_t>, X_t): from the highest changed position down (equations 17, 19).
    read_reversed_bit_deposit(source, changes, values);
    prefix.new_mask_twice = read_flag(source); // c_t
    if (source.overrun()) {
        return Status::TruncatedData;
    }
    // Equations 18 and 19: e_t is '1' and k_t is sent only when y_t != 0.
    return has_one(read_only(values)) ? Status::Ok : Status::InvalidCodedData;
}

} // namespace internal

/// @req 5.3.3.1 5.3.3.2 Reads h_t and q_t. DERIVED: the inverse of equations 15 to 21.
///
/// @param[in,out] source the stream, at the first bit of o_t (core/stream_interface.hpp); left at
///                the first bit of u_t when the result is Status::Ok.
/// @param[in] limit the vector length F, or the largest accepted one while F is unknown, 1 to
///            kMaxVectorLength; coded positions must be below it.
/// @param[in] vectors where the vectors of the prefix go, each of word_count(limit) words, none
///            of them overlapping another. Their contents need no initialization. They are
///            meaningful only with Status::Ok.
/// @param[out] prefix the single values of the prefix; meaningful only with Status::Ok.
/// @return Status::Ok; Status::TruncatedData when the stream ends inside h_t or q_t; or
///         Status::InvalidCodedData for bits that no compressor produces: bits that are no code
///         of COUNT up to 65535 (N-1), a position of `limit` or above (N-2), or a k_t of zeros
///         (N-4).
template <typename Source>
[[nodiscard]] Status parse_prefix(Source &source, std::uint32_t limit, const PrefixVectors &vectors,
                                  PacketPrefix &prefix) noexcept {
    static_assert(is_bit_source<Source>::value, "parse_prefix needs a bit source");
    internal::assert_precondition(limit >= kMinVectorLength);
    internal::assert_precondition(vectors.changes.size() == word_count(limit));
    internal::assert_precondition(vectors.values.size() == word_count(limit));
    internal::assert_precondition(vectors.transform.size() == word_count(limit));
    prefix = PacketPrefix{};
    clear_vector(vectors.values);
    clear_vector(vectors.transform);

    // h_t, equation 15: RLE(X_t) || BIT_4(V_t) || e_t || k_t || c_t || d_t.
    const Status changes_status = read_reversed_run_length(source, limit, vectors.changes);
    if (changes_status != Status::Ok) {
        return changes_status;
    }
    prefix.effective_robustness =
        static_cast<std::uint8_t>(source.peek_bits(kEffectiveRobustnessBits));
    source.skip_bits(kEffectiveRobustnessBits);
    const Status values_status =
        internal::read_mask_values(source, read_only(vectors.changes), vectors.values, prefix);
    if (values_status != Status::Ok) {
        return values_status;
    }
    prefix.no_flags = internal::read_flag(source); // d_t
    if (source.overrun()) {
        return Status::TruncatedData;
    }

    // q_t, equation 21: nothing when d_t = 1, else '0', or '1' and the coded mask.
    if (prefix.no_flags) {
        return Status::Ok;
    }
    prefix.mask_sent = internal::read_flag(source);
    if (source.overrun()) {
        return Status::TruncatedData;
    }
    if (!prefix.mask_sent) {
        return Status::Ok;
    }
    return read_reversed_run_length(source, limit, vectors.transform);
}

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_PACKET_PARSER_HPP
