// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_BPE_WORDS_HPP
#define CCSDS122X0B2_CORE_BPE_WORDS_HPP

// Hardware-ready core (C++17). The words of the bit plane coder (4.5): the type of an AC
// coefficient at a bit plane (4.5.2), the words of stages 1 to 3 that describe the bits of the
// coefficients that become significant (4.5.3.1), the bits of stage 0 and of stage 4. Everything
// here is a pure function of the coefficients of a block, the bit plane, the subband weights and
// the history of the block in the more significant planes (BlockHistory); entropy coding of the
// words is bpe_encoder.hpp.
//
// Where the text leaves a choice open, the choice made here is stated at the code that makes it.

#include <ccsds122x0b2/core/bpe_tables.hpp>
#include <ccsds122x0b2/core/contracts.hpp>
#include <ccsds122x0b2/core/limits.hpp>
#include <ccsds122x0b2/core/segment_buffer.hpp>
#include <ccsds122x0b2/core/subbands.hpp>
#include <ccsds122x0b2/core/weights.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace ccsds122 {

/// @req 4.5.2 BitShift of each of the 64 coefficients of a block: that of LL3 for the DC
/// coefficient and that of the subband of origin for each AC coefficient.
///
/// @param[in] weights the weights in use.
/// @return the 64 values, indexed as block_position.
[[nodiscard]] constexpr std::array<std::uint8_t, kBlockCoefficients>
block_bit_shifts(const SubbandWeights &weights) noexcept {
    std::array<std::uint8_t, kBlockCoefficients> shifts{};
    for (unsigned i = 0U; i < kBlockCoefficients; ++i) {
        shifts[i] = static_cast<std::uint8_t>(bit_shift(weights, block_position(i).subband));
    }
    return shifts;
}

/// @req 4.5.2 The type t_b(x) of an AC coefficient at bit plane b: -1 if b < BitShift of its
/// subband (the bit is necessarily zero; this test comes first); 0 if |x| < 2^b; 1 if
/// 2^b <= |x| < 2^(b+1); 2 if |x| >= 2^(b+1).
///
/// @param[in] x the coefficient.
/// @param[in] plane b, 0 to 30.
/// @param[in] shift BitShift of the subband of the coefficient.
/// @return -1, 0, 1 or 2.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the order of 4.5.2
[[nodiscard]] constexpr int coefficient_type(std::int32_t x, unsigned plane,
                                             unsigned shift) noexcept {
    internal::assert_in_range(plane, 0U, 30U);
    if (plane < shift) {
        return -1;
    }
    const std::int64_t wide = x;
    const auto magnitude = static_cast<std::uint64_t>(wide < 0 ? -wide : wide);
    if (magnitude < (std::uint64_t{1} << plane)) {
        return 0;
    }
    return magnitude < (std::uint64_t{1} << (plane + 1U)) ? 1 : 2;
}
// NOLINTEND(bugprone-easily-swappable-parameters)

/// What the coder remembers of a block from the planes above the current one (4.5.3.1.7): the
/// whole of it is a function of the coefficients and the plane, kept here so that it is
/// updated once per plane instead of recomputed.
struct BlockHistory {
    std::uint8_t ac_depth = 0U;       ///< BitDepthAC_Block of the block (4.5.1)
    bool tran_b_one = false;          ///< tranB was 1 at a more significant plane
    std::array<bool, 3> d_one{};      ///< tmax(Di) was 1 at a more significant plane
    std::array<bool, 3> d_positive{}; ///< tmax(Di) was above 0 at a more significant plane
};

/// The types of the 63 AC coefficients of a block at one bit plane and the maxima over the sets
/// of 4.5.3.1 (tmax of an empty set does not occur).
struct PlaneTypes {
    std::array<std::int8_t, kBlockCoefficients> type{}; ///< index 0 (the DC coefficient) is unused
    int tmax_b = 0;                                     ///< tmax(B), B = {D0, D1, D2}
    std::array<int, 3> tmax_d{};                        ///< tmax(Di), Di = {Ci, Gi}
    std::array<int, 3> tmax_g{};                        ///< tmax(Gi)
    std::array<std::array<int, 4>, 3> tmax_h{};         ///< tmax(Hij)
};

namespace internal {

/// @param[in] types the types of a block.
/// @param[in] first the first index of a run of coefficients.
/// @param[in] count its length.
/// @return the largest type of the run.
[[nodiscard]] constexpr int max_type(const PlaneTypes &types, unsigned first,
                                     unsigned count) noexcept {
    int largest = -1;
    for (unsigned i = first; i < first + count; ++i) {
        largest = types.type[i] > largest ? types.type[i] : largest;
    }
    return largest;
}

/// @param[in] a a type.
/// @param[in] b a type.
/// @return the larger.
[[nodiscard]] constexpr int larger(int a, int b) noexcept { return a > b ? a : b; }

} // namespace internal

/// @req 4.5.2, 4.5.3.1 The types of the AC coefficients of a block at a bit plane and the maxima
/// over the sets P, Ci, Gi, Hij, Di and B (the numbering of the coefficients is that of
/// block_position: p0 to p2 are 1 to 3, Ci are 4 + 4 i to 7 + 4 i, Hij are 16 + 16 i + 4 j to
/// 19 + 16 i + 4 j).
///
/// @param[in] segment the segment.
/// @param[in] block the block, below block_count().
/// @param[in] plane b, 0 to 30.
/// @param[in] shifts block_bit_shifts of the weights.
/// @return the types and their maxima.
[[nodiscard]] inline PlaneTypes
plane_types(const SegmentBuffer &segment, std::uint32_t block, unsigned plane,
            const std::array<std::uint8_t, kBlockCoefficients> &shifts) noexcept {
    PlaneTypes types;
    for (unsigned i = 1U; i < kBlockCoefficients; ++i) {
        types.type[i] = static_cast<std::int8_t>(
            coefficient_type(segment.coefficient(block, i), plane, shifts[i]));
    }
    types.tmax_b = -1;
    for (unsigned i = 0U; i < 3U; ++i) {
        const int children = internal::max_type(types, 4U + 4U * i, 4U);
        types.tmax_g[i] = internal::max_type(types, 16U + 16U * i, 16U);
        types.tmax_d[i] = internal::larger(children, types.tmax_g[i]);
        types.tmax_b = internal::larger(types.tmax_b, types.tmax_d[i]);
        for (unsigned j = 0U; j < 4U; ++j) {
            types.tmax_h[i][j] = internal::max_type(types, 16U + 16U * i + 4U * j, 4U);
        }
    }
    return types;
}

/// The word tranB of 4.5.3.1.7: null, or one bit.
enum class TranB : std::uint8_t { Null, Zero, One };

/// @req 4.5.3.1.7 tranB: null if tranB was 1 at a more significant plane, else tword[{tmax(B)}],
/// which is null when tmax(B) is 2 or -1.
///
/// @param[in] history the history of the block.
/// @param[in] types the types at the current plane.
/// @return the word.
[[nodiscard]] constexpr TranB tran_b_word(const BlockHistory &history,
                                          const PlaneTypes &types) noexcept {
    if (!history.tran_b_one && types.tmax_b == 0) {
        return TranB::Zero;
    }
    if (!history.tran_b_one && types.tmax_b == 1) {
        return TranB::One;
    }
    return TranB::Null; // tranB was 1 before, or tmax(B) is -1 (2 only after a 1)
}

/// @req 4.5.3.1.7 The history of a block after a bit plane has been coded, for the next plane:
/// tranB was 1, and for each family tmax(Di) was 1 and was above 0.
///
/// @param[in] history the history before the plane.
/// @param[in] types the types at the plane.
/// @return the history for the next plane.
[[nodiscard]] constexpr BlockHistory next_history(const BlockHistory &history,
                                                  const PlaneTypes &types) noexcept {
    BlockHistory next = history;
    next.tran_b_one = history.tran_b_one || tran_b_word(history, types) == TranB::One;
    for (std::size_t i = 0U; i < 3U; ++i) {
        next.d_one[i] = history.d_one[i] || types.tmax_d[i] == 1;
        next.d_positive[i] = history.d_positive[i] || types.tmax_d[i] > 0;
    }
    return next;
}

/// A binary word of up to 4 bits (and a word of signs of up to 4): the first element is the most
/// significant bit.
struct Word {
    unsigned length = 0U;
    unsigned value = 0U;
};

namespace internal {

/// tword of 4.5.3.1.4: appends a type to a word when it is 0 or 1.
///
/// @param[in,out] word the word.
/// @param[in] type a type.
constexpr void append_type(Word &word, int type) noexcept {
    if (type == 0 || type == 1) {
        word.value = word.value * 2U + static_cast<unsigned>(type);
        ++word.length;
    }
}

/// @param[in] segment the segment.
/// @param[in] block the block.
/// @param[in] types the types at the plane.
/// @param[in] first the first index of the run.
/// @param[in] count the length of the run.
/// @param[out] signs the sign bits of the coefficients of type 1 (1 for negative).
/// @return typesb of the run: the bits of the coefficients whose type is 0 or 1.
[[nodiscard]] inline Word types_and_signs(const SegmentBuffer &segment, std::uint32_t block,
                                          const PlaneTypes &types, unsigned first, unsigned count,
                                          Word &signs) noexcept {
    Word word;
    signs = Word{};
    for (unsigned i = first; i < first + count; ++i) {
        append_type(word, types.type[i]);
        if (types.type[i] == 1) {
            signs.value = signs.value * 2U + (segment.coefficient(block, i) < 0 ? 1U : 0U);
            ++signs.length;
        }
    }
    return word;
}

/// Hands a word to a visitor: entropy coded when it has 2 or more bits, as it is when it has 1,
/// nothing when it is null (4.5.3.1.9).
///
/// @tparam Visitor see stage_words.
/// @param[in,out] visitor the visitor.
/// @param[in] kind the kind of the word.
/// @param[in] word the word.
template <class Visitor>
void hand_word(Visitor &visitor, WordKind kind, const Word &word) noexcept {
    if (word.length >= 2U) {
        visitor.entropy(kind, word.length, word.value);
    } else if (word.length == 1U) {
        visitor.raw(word.value, 1U);
    }
}

/// Hands sign bits to a visitor, as they are.
///
/// @tparam Visitor see stage_words.
/// @param[in,out] visitor the visitor.
/// @param[in] signs the signs.
template <class Visitor> void hand_signs(Visitor &visitor, const Word &signs) noexcept {
    if (signs.length > 0U) {
        visitor.raw(signs.value, signs.length);
    }
}

} // namespace internal

namespace internal {

/// Stage 1 of 4.5.3.1.8: typesb[P] and signsb[P].
///
/// @tparam Visitor see stage_words.
/// @param[in] segment the segment.
/// @param[in] block the block.
/// @param[in] types the types at the plane.
/// @param[in,out] visitor receives the words.
template <class Visitor>
void stage1_words(const SegmentBuffer &segment, std::uint32_t block, const PlaneTypes &types,
                  Visitor &visitor) noexcept {
    Word signs;
    hand_word(visitor, WordKind::TypesP, types_and_signs(segment, block, types, 1U, 3U, signs));
    hand_signs(visitor, signs);
}

/// Stage 2 of 4.5.3.1.8: tranB; tranD if tranB is not 0 and tmax(B) is not -1; typesb[Ci] and
/// signsb[Ci] for the families with tmax(Di) above 0 in the current or a more significant plane.
///
/// @tparam Visitor see stage_words.
/// @param[in] segment the segment.
/// @param[in] block the block.
/// @param[in] types the types at the plane.
/// @param[in] history the history of the block.
/// @param[in,out] visitor receives the words.
template <class Visitor>
void stage2_words(const SegmentBuffer &segment, std::uint32_t block, const PlaneTypes &types,
                  const BlockHistory &history, Visitor &visitor) noexcept {
    const TranB tran_b = tran_b_word(history, types);
    if (tran_b != TranB::Null) {
        visitor.raw(tran_b == TranB::One ? 1U : 0U, 1U);
    }
    if (tran_b != TranB::Zero && types.tmax_b != -1) {
        Word tran_d;
        for (std::size_t i = 0U; i < 3U; ++i) {
            if (!history.d_one[i]) {
                append_type(tran_d, types.tmax_d[i]);
            }
        }
        hand_word(visitor, WordKind::TranD, tran_d);
    }
    Word signs;
    for (unsigned i = 0U; i < 3U; ++i) {
        if (history.d_positive[i] || types.tmax_d[i] > 0) {
            hand_word(visitor, WordKind::TypesC,
                      types_and_signs(segment, block, types, 4U + 4U * i, 4U, signs));
            hand_signs(visitor, signs);
        }
    }
}

/// Stage 3 of 4.5.3.1.8, omitted if tranB is 0 or tmax(B) is -1: tranG; tranHi for each family with
/// tmax(Gi) not 0 or -1; typesb[Hij] and signsb[Hij] for each such family and each group with
/// tmax(Hij) not 0 or -1.
///
/// @tparam Visitor see stage_words.
/// @param[in] segment the segment.
/// @param[in] block the block.
/// @param[in] types the types at the plane.
/// @param[in] history the history of the block.
/// @param[in,out] visitor receives the words.
template <class Visitor>
void stage3_words(const SegmentBuffer &segment, std::uint32_t block, const PlaneTypes &types,
                  const BlockHistory &history, Visitor &visitor) noexcept {
    if (tran_b_word(history, types) == TranB::Zero || types.tmax_b == -1) {
        return;
    }
    Word tran_g;
    for (std::size_t i = 0U; i < 3U; ++i) {
        if (history.d_positive[i] || types.tmax_d[i] > 0) {
            append_type(tran_g, types.tmax_g[i]);
        }
    }
    hand_word(visitor, WordKind::TranG, tran_g);
    for (std::size_t i = 0U; i < 3U; ++i) {
        if (types.tmax_g[i] != 0 && types.tmax_g[i] != -1) {
            Word tran_h;
            for (std::size_t j = 0U; j < 4U; ++j) {
                append_type(tran_h, types.tmax_h[i][j]);
            }
            hand_word(visitor, WordKind::TranH, tran_h);
        }
    }
    Word signs;
    for (unsigned i = 0U; i < 3U; ++i) {
        for (unsigned j = 0U; j < 4U; ++j) {
            const bool family = types.tmax_g[i] != 0 && types.tmax_g[i] != -1;
            const bool group = types.tmax_h[i][j] != 0 && types.tmax_h[i][j] != -1;
            if (family && group) {
                hand_word(
                    visitor, WordKind::TypesH,
                    types_and_signs(segment, block, types, 16U + 16U * i + 4U * j, 4U, signs));
                hand_signs(visitor, signs);
            }
        }
    }
}

} // namespace internal

/// @req 4.5.3.1.8 The words that stage 1, 2 or 3 produces for a block at a bit plane, in the order
/// of the standard, handed to a visitor: `entropy(kind, length, value)` for a word of 2 to 4 bits
/// that is entropy coded and `raw(value, count)` for bits that go out as they are (one-bit words,
/// tranB, signs). The block must have b < BitDepthAC_Block (4.5.1); for other blocks there is
/// nothing to code. A null tranB counts as not 0; the order inside stages 2 and 3 is fixed.
///
/// @tparam Visitor a type with `void entropy(WordKind, unsigned, unsigned)` and
/// `void raw(unsigned, unsigned)`.
/// @param[in] stage 1, 2 or 3.
/// @param[in] segment the segment.
/// @param[in] block the block.
/// @param[in] types plane_types of the block at the plane.
/// @param[in] history the history of the block before the plane.
/// @param[in,out] visitor receives the words.
template <class Visitor>
void stage_words(unsigned stage, const SegmentBuffer &segment, std::uint32_t block,
                 const PlaneTypes &types, const BlockHistory &history, Visitor &visitor) noexcept {
    internal::assert_in_range(stage, 1U, 3U);
    if (stage == 1U) {
        internal::stage1_words(segment, block, types, visitor);
    } else if (stage == 2U) {
        internal::stage2_words(segment, block, types, history, visitor);
    } else {
        internal::stage3_words(segment, block, types, history, visitor);
    }
}

/// @req 4.5.4 The bits of stage 4 of a block at a bit plane, handed to a visitor as `raw(bit, 1)`
/// in the order p0 to p2, members of C0 to C2, members of H00 to H23: the bit b of the magnitude of
/// every coefficient of type 2.
///
/// @tparam Visitor see stage_words.
/// @param[in] segment the segment.
/// @param[in] block the block.
/// @param[in] types plane_types of the block at the plane.
/// @param[in] plane b.
/// @param[in,out] visitor receives the bits.
template <class Visitor>
void stage4_bits(const SegmentBuffer &segment, std::uint32_t block, const PlaneTypes &types,
                 unsigned plane, Visitor &visitor) noexcept {
    for (unsigned i = 1U; i < kBlockCoefficients; ++i) {
        if (types.type[i] == 2) {
            const std::int64_t wide = segment.coefficient(block, i);
            const auto magnitude = static_cast<std::uint64_t>(wide < 0 ? -wide : wide);
            visitor.raw(static_cast<unsigned>((magnitude >> plane) & 1U), 1U);
        }
    }
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_BPE_WORDS_HPP
