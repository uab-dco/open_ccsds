// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_SEGMENT_DECODER_HPP
#define CCSDS122X0B2_CORE_SEGMENT_DECODER_HPP

// Hardware-ready core (C++17). The inverse of segment_encoder.hpp: reads the header, the DC data,
// the AC bit depths and the bit planes of a coded segment (4.1 to 4.5) and gives back the weighted
// coefficients. The standard specifies the compressor: what is built
// here is the exact inverse of what 4.1 to 4.5 let a compressor write.
//
// The decoder tolerates data that ends at any bit (4.1: a segment may be cut by a byte limit, and
// the data may stop anywhere else): it gives every coefficient the bits that were received and
// says how many least significant bits of each are not known (`unknown_bits`). It never reads a
// word that it cannot read whole: a word is taken into account only when all its bits, and the
// sign bits that belong to it, are there. Streams that no compressor can produce are refused as
// values (Status::InvalidCodedData), as far as the data read shows it: the syntax, the choice of
// the code options (4.3.2, 4.5.3.3), what the transition words announce (4.5.3.1), the bit
// depths (4.1, 4.2.2.2) and the fill bits (4.2.3.2.5).
//
// Where a segment ends: the decoder reports the end position in bits and the
// number of bytes that the segment takes, which is where the next segment of a stream starts.
// With UseFill that is SegByteLimit; without it the data ends at the word boundary after the last
// coded bit (4.2.3.2.5); a segment that is cut by SegByteLimit takes SegByteLimit bytes.

#include <ccsds122x0b2/core/array_view.hpp>
#include <ccsds122x0b2/core/bit_depths.hpp>
#include <ccsds122x0b2/core/bit_reader.hpp>
#include <ccsds122x0b2/core/bpe_tables.hpp>
#include <ccsds122x0b2/core/bpe_words.hpp>
#include <ccsds122x0b2/core/contracts.hpp>
#include <ccsds122x0b2/core/dc_coder.hpp>
#include <ccsds122x0b2/core/dc_tables.hpp>
#include <ccsds122x0b2/core/dwt_bounds.hpp>
#include <ccsds122x0b2/core/gaggle_coder.hpp>
#include <ccsds122x0b2/core/header.hpp>
#include <ccsds122x0b2/core/integer_math.hpp>
#include <ccsds122x0b2/core/segment_buffer.hpp>
#include <ccsds122x0b2/core/segment_encoder.hpp>
#include <ccsds122x0b2/core/status.hpp>
#include <ccsds122x0b2/core/weights.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace ccsds122 {

/// The values of the parts that a header may omit (4.2.1.3): a decoder is given them by other
/// means. They must be valid together (validate_header_fields with every part present).
struct KnownParts {
    HeaderPart2 part2; ///< SegByteLimit, DCStop, BitPlaneStop, StageStop, UseFill
    HeaderPart3 part3; ///< S, OptDCSelect, OptACSelect
    HeaderPart4 part4; ///< DWT type, depth, width, code word length, weights
    /// Whether OptDCSelect and OptACSelect of part3 were said by a header that this segment
    /// follows, not only assumed: a segment without Part 3 is then held to them.
    bool selection_known = false;
};

/// What the header of a segment and the known values say about it.
struct SegmentSetup {
    SegmentHeader header;          ///< the header as read: only the parts that are present
    std::size_t header_bytes = 0U; ///< its size
    HeaderPart2 part2;             ///< Part 2 in force (the header's or the known one)
    HeaderPart3 part3;             ///< Part 3 in force; S is the number of blocks
    HeaderPart4 part4;             ///< Part 4 in force
    bool selection_known = false;  ///< OptDCSelect and OptACSelect of part3 were said by this
                                   ///< header or by one before (KnownParts::selection_known)
};

/// How decoding ended.
enum class SegmentEnd : std::uint8_t {
    Complete,  ///< everything that the parameters code was read
    ByteLimit, ///< the data goes on to SegByteLimit and the coding was cut there
    DataEnded, ///< the data given ends before the coded data of the segment does
};

/// What a decoded segment turned out to be.
struct SegmentDecodeInfo {
    SegmentSetup setup;         ///< the parameters in force
    unsigned bit_depth_dc = 1U; ///< BitDepthDC of the segment
    unsigned bit_depth_ac = 0U; ///< BitDepthAC of the segment
    SegmentEnd end = SegmentEnd::Complete;
    bool ac_depths_read = false;       ///< the bit depth of every block was read (4.4)
    std::uint64_t end_bit = 0U;        ///< the position of the first bit not used, counted from the
                                       ///< first bit of the segment, at most the data available
    std::uint64_t consumed_bytes = 0U; ///< the bytes that the segment takes: where the next one
                                       ///< starts; with DataEnded, the bytes that were given
};

/// What the decoder keeps about one block (memory of the caller, one entry per block).
struct DecodeBlockState {
    BlockHistory history;                 ///< the history of the block (4.5.3.1.7)
    std::uint64_t decided = 0U;           ///< coefficients whose bit in the current plane is known
    std::array<std::uint8_t, 3> option{}; ///< options of the gaggle for words of 2, 3, 4 bits; used
                                          ///< in the first block of each gaggle only
    std::uint32_t announced = 0U;         ///< the sets whose transition word bit was 1 in the
                                          ///< current plane (internal::kAnnouncedB and on)
    internal::OptionCosts cost{};         ///< bits of the words of the gaggle in the current plane
                                          ///< under each option; in the first block of the gaggle
};

namespace internal {

/// Which of the two methods of 4.3.2.11 give the code options of the gaggles of a sequence: all
/// of them must be those of one method.
struct SelectionAllowed {
    bool heuristic = true;
    bool optimum = true;
};

/// @param[in] indicated whether a header has said the method: that of the segment, or an earlier
/// one (SegmentSetup::selection_known).
/// @param[in] optimum OptDCSelect or OptACSelect in force.
/// @return the methods that the sequence may follow: the one that Part 3 indicates (4.3.2.12,
/// which holds for the segments that omit it, 4.2.1.3), or either when no header has said it.
[[nodiscard]] constexpr SelectionAllowed selection_of(bool indicated, bool optimum) noexcept {
    SelectionAllowed allowed; // designated initializers are not C++17
    allowed.heuristic = !indicated || !optimum;
    allowed.optimum = !indicated || optimum;
    return allowed;
}

/// The bits of DecodeBlockState::announced: tranB, then tranD (3 bits), tranG (3 bits) and tranHi
/// (4 bits for each of the 3 families).
inline constexpr unsigned kAnnouncedB = 0U;
inline constexpr unsigned kAnnouncedD = 1U;
inline constexpr unsigned kAnnouncedG = 4U;
inline constexpr unsigned kAnnouncedH = 7U;

/// The type of a candidate coefficient (4.5.2) whose bit in the current plane is not known yet.
inline constexpr int kUnknownType = -2;
/// The option of a gaggle for a word length that has not been announced in the plane.
inline constexpr std::uint8_t kNoOption = 0xFFU;

/// A run of coefficients of a block.
struct Range {
    constexpr Range() noexcept = default;
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the first coefficient and the run
    constexpr Range(unsigned first_index, unsigned run) noexcept : first(first_index), count(run) {}
    unsigned first = 0U;
    unsigned count = 0U;
};

/// One or two runs of coefficients: a set of 4.5.3.1 (P, Ci, Gi, Hij, Di, B).
struct TypeSet {
    constexpr TypeSet() noexcept = default;
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the two runs
    constexpr TypeSet(const Range &first_run, const Range &second_run) noexcept
        : a(first_run), b(second_run) {}
    Range a;
    Range b;
};

/// Bit masks to ask which types a set holds.
inline constexpr unsigned kHasUnknown = 1U;
inline constexpr unsigned kHasOne = 2U;
inline constexpr unsigned kHasTwo = 4U;

/// @param[in] mapped a mapped value of 0 to xmax - xmin.
/// @param[in] previous the value before, within [xmin, xmax].
/// @param[in] xmin the smallest value.
/// @param[in] xmax the largest value.
/// @return the value that map_difference maps to `mapped` after `previous` (equation 19 inverted).
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the order of equation 19
[[nodiscard]] constexpr std::int32_t unmap_difference(std::int32_t previous, std::uint32_t mapped,
                                                      std::int32_t xmin,
                                                      std::int32_t xmax) noexcept {
    assert_signed_in_range(previous, xmin, xmax);
    assert_precondition(std::int64_t{mapped} <= std::int64_t{xmax} - xmin);
    const std::int64_t below = std::int64_t{previous} - xmin;
    const std::int64_t above = std::int64_t{xmax} - previous;
    const std::int64_t theta = below < above ? below : above;
    std::int64_t difference = 0;
    if (std::int64_t{mapped} <= 2 * theta) {
        difference =
            (mapped % 2U == 0U) ? std::int64_t{mapped / 2U} : -std::int64_t{(mapped + 1U) / 2U};
    } else {
        const std::int64_t magnitude = std::int64_t{mapped} - theta;
        difference = below <= above ? magnitude : -magnitude; // the side that has room
    }
    return static_cast<std::int32_t>(previous + difference);
}
// NOLINTEND(bugprone-easily-swappable-parameters)

/// @param[in] status the status of what was just read.
/// @param[in] reader the bits.
/// @return whether decoding goes on: nothing invalid was found and the data did not run out. The
/// one place where the two are told together, so that the loops of the decoder have a simple
/// condition.
[[nodiscard]] inline bool proceeds(Status status, const BitReader &reader) noexcept {
    return status == Status::Ok && !reader.overrun();
}

/// @req 4.3.2.7 table 4-9 Reads the identifier of the code option of a gaggle.
///
/// @param[in,out] reader the bits.
/// @param[in] n the number of bits N of the values, kMinCodedBits to kMaxCodedBits.
/// @param[out] option the code parameter k or kUncodedOption, when Ok and not overrun.
/// @return Ok; InvalidCodedData for an identifier that table 4-9 does not give to any option.
[[nodiscard]] inline Status read_option_id(BitReader &reader, unsigned n,
                                           unsigned &option) noexcept {
    const unsigned length = option_id_length(n);
    const std::uint32_t bits = reader.read_bits(length);
    option = kUncodedOption;
    if (reader.overrun()) {
        return Status::Ok;
    }
    if (code_option_id(n, kUncodedOption).bits == bits) {
        return Status::Ok;
    }
    // Table 4-9 has the options 0 to the largest one of the column of N; the loop ends there.
    for (unsigned k = 0U; is_valid_code_parameter(n, k); ++k) {
        if (code_option_id(n, k).bits == bits) {
            option = k;
            return Status::Ok;
        }
    }
    return Status::InvalidCodedData;
}

/// @req 4.3.2.8 to 4.3.2.10 Reads the J mapped values of a gaggle coded with one option: the N-bit
/// values themselves for the uncoded option, else J first parts (zeros and a one) and then J
/// second parts of `option` bits.
///
/// @param[in,out] reader the bits.
/// @param[in] n N, kMinCodedBits to kMaxCodedBits.
/// @param[in] option the code parameter k or kUncodedOption.
/// @param[in] j the number of values, 0 to 16.
/// @param[out] mapped the values, J of them.
/// @return Ok, also when the reader ran out (ask it); InvalidCodedData for a first part that is
/// longer than any value allows or a value above 2^N - 1 (table 4-9 gives N = 5 the code
/// parameters up to 6, so a second part can be wider than the values).
// NOLINTBEGIN(bugprone-easily-swappable-parameters): N, the option and J, as in the standard
[[nodiscard]] inline Status
read_gaggle_values(BitReader &reader, unsigned n, unsigned option, std::uint32_t j,
                   std::array<std::uint32_t, kGaggleBlocks> &mapped) noexcept {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    if (option == kUncodedOption) {
        for (std::uint32_t t = 0U; t < j; ++t) {
            mapped[t] = reader.read_bits(n);
        }
        return Status::Ok;
    }
    const std::uint32_t largest = (std::uint32_t{1} << n) - 1U;
    const std::uint32_t longest = largest >> option; // largest first part
    for (std::uint32_t t = 0U; t < j; ++t) {
        std::uint32_t zeros = 0U;
        for (;;) {
            const std::uint32_t bit = reader.read_bits(1U);
            if (reader.overrun()) {
                return Status::Ok;
            }
            if (bit == 1U) {
                break;
            }
            ++zeros;
            if (zeros > longest) {
                return Status::InvalidCodedData;
            }
        }
        mapped[t] = zeros << option;
    }
    for (std::uint32_t t = 0U; t < j && option > 0U; ++t) {
        mapped[t] |= reader.read_bits(option);
        if (mapped[t] > largest) {
            return Status::InvalidCodedData;
        }
    }
    return Status::Ok;
}

/// Reads the reference sample of a sequence: N bits, two's complement when the sequence has
/// negative values.
///
/// @param[in,out] reader the bits.
/// @param[in] n N, kMinCodedBits to kMaxCodedBits.
/// @param[in] is_signed whether the values are two's complement.
/// @return the value.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): N and the sign, as in the standard
[[nodiscard]] inline std::int32_t read_reference_sample(BitReader &reader, unsigned n,
                                                        bool is_signed) noexcept {
    const std::uint32_t raw = reader.read_bits(n);
    if (is_signed && (raw >> (n - 1U)) != 0U) {
        return static_cast<std::int32_t>(std::int64_t{raw} - power_of_two(n));
    }
    return static_cast<std::int32_t>(raw);
}

/// @req 4.3.2 Reads a sequence of S values of N bits coded with the gaggle coder (the inverse of
/// encode_differences). Values are handed over a gaggle at a time, and only when the whole gaggle
/// was read: the first gaggle also gives the reference sample.
///
/// @tparam Set a type with `void operator()(std::uint32_t, std::int32_t)`.
/// @param[in,out] reader the bits.
/// @param[in] count S, at least 1.
/// @param[in] n N, kMinCodedBits to kMaxCodedBits.
/// @param[in] xmin the smallest value: -2^(N-1) for a signed sequence, 0 otherwise.
/// @param[in] set called as set(m, value) for each value that was read.
/// @param[out] committed the number of values handed over: 0 to S; less than S only when the
/// reader ran out.
/// @param[in] allowed the selection methods that the gaggles may follow.
/// @return Ok; InvalidCodedData for an identifier that is not a code option, a first part that
/// is longer than any value allows, or code options that no allowed selection method gives
/// (4.3.2.11, 4.3.2.13).
// NOLINTBEGIN(bugprone-easily-swappable-parameters): S and N, as in the standard
template <class Set>
[[nodiscard]] Status read_differences(BitReader &reader, std::uint32_t count, unsigned n,
                                      std::int32_t xmin, Set &&set, std::uint32_t &committed,
                                      SelectionAllowed allowed) noexcept {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    const std::uint32_t mask = (std::uint32_t{1} << n) - 1U;
    const auto xmax = static_cast<std::int32_t>(std::int64_t{xmin} + mask);
    std::array<std::uint32_t, kGaggleBlocks> mapped{};
    std::int32_t previous = 0;
    std::uint32_t first_value = 1U;
    bool is_first = true;
    committed = 0U;
    do {
        const std::uint32_t j = gaggle_values(count, first_value, is_first);
        unsigned option = kUncodedOption;
        Status status = read_option_id(reader, n, option);
        if (!proceeds(status, reader)) {
            return status;
        }
        const std::int32_t reference = is_first ? read_reference_sample(reader, n, xmin < 0) : 0;
        status = read_gaggle_values(reader, n, option, j, mapped);
        if (!proceeds(status, reader)) {
            return status;
        }
        // A mapped value never exceeds 2^N - 1: the N bits of the uncoded option are at most that,
        // and read_gaggle_values refuses a coded value above it.
        allowed.heuristic = allowed.heuristic && option == select_code_option(mapped, j, n, false);
        allowed.optimum = allowed.optimum && option == select_code_option(mapped, j, n, true);
        if (!allowed.heuristic && !allowed.optimum) {
            return Status::InvalidCodedData; // the compressor does not select this option
        }
        if (is_first) {
            set(0U, reference);
            previous = reference;
        }
        for (std::uint32_t t = 0U; t < j; ++t) {
            previous = unmap_difference(previous, mapped[t], xmin, xmax);
            set(first_value + t, previous);
        }
        first_value += j;
        committed = first_value;
        is_first = false;
    } while (first_value < count);
    return Status::Ok;
}

/// @param[in] kind the kind of word.
/// @param[in] length the length of the word, 2 to max_word_length(kind).
/// @param[in] symbol a symbol.
/// @return the word with that symbol (table 4-12, 4-13 or 4-14), or 0xFFFF when no word has it
/// (the symbol of the impossible value).
[[nodiscard]] constexpr unsigned word_of_symbol(WordKind kind, unsigned length,
                                                unsigned symbol) noexcept {
    for (unsigned word = 0U; word < (1U << length); ++word) {
        if (symbol_of_word(kind, length, word) == symbol) {
            return word;
        }
    }
    return 0xFFFFU;
}

/// @req 4.5.3.3 Reads one entropy coded word of 2 to 4 bits, with the option of its gaggle: the
/// identifier first when this is the first word of this length in the gaggle and plane.
///
/// @param[in,out] reader the bits.
/// @param[in,out] options the options of the gaggle for words of 2, 3 and 4 bits.
/// @param[in] kind the kind of word.
/// @param[in] length 2 to max_word_length(kind).
/// @param[out] value the word, when Ok and not overrun.
/// @return Ok; InvalidCodedData for an identifier of an option that does not exist for this length
/// or a code word of the impossible value.
[[nodiscard]] inline Status read_entropy_word(BitReader &reader, std::uint8_t *options,
                                              WordKind kind, unsigned length,
                                              unsigned &value) noexcept {
    const unsigned index = length - 2U;
    value = 0U;
    if (options[index] == kNoOption) {
        const unsigned id = reader.read_bits(length == 2U ? 1U : 2U);
        if (reader.overrun()) {
            return Status::Ok;
        }
        if (!is_valid_code_option(length, id)) {
            return Status::InvalidCodedData;
        }
        options[index] = static_cast<std::uint8_t>(id);
    }
    const unsigned option = options[index];
    unsigned accumulated = 0U;
    for (unsigned bits = 1U;; ++bits) {
        assert_precondition(bits <=
                            8U); // the codes are complete (tables 4-15 to 4-17, fuzz_tables)
        accumulated = (accumulated << 1U) | reader.read_bits(1U);
        if (reader.overrun()) {
            return Status::Ok;
        }
        for (unsigned symbol = 0U; symbol < (1U << length); ++symbol) {
            const CodeWord code = symbol_code(length, option, symbol);
            if (code.length == bits && code.bits == accumulated) {
                const unsigned word = word_of_symbol(kind, length, symbol);
                if (word == 0xFFFFU) {
                    return Status::InvalidCodedData;
                }
                value = word;
                return Status::Ok;
            }
        }
    }
}

/// Decodes the planes of the blocks of one segment (4.5): the state that the stages share.
class PlaneDecoder {
  public:
    /// @param[in] segment the coefficients being filled.
    /// @param[in] unknown 64 entries per block: the unknown low bits of each coefficient.
    /// @param[in] work one entry per block.
    /// @param[in] shifts block_bit_shifts of the weights.
    /// @param[in,out] reader the bits.
    PlaneDecoder(const SegmentBuffer &segment, ArrayView<std::uint8_t> unknown,
                 ArrayView<DecodeBlockState> work,
                 const std::array<std::uint8_t, kBlockCoefficients> &shifts,
                 BitReader &reader) noexcept
        : segment_(segment), unknown_(unknown), work_(work), shifts_(shifts), reader_(reader) {}

    /// @param[in] plane the bit plane being decoded, 0 to 30.
    void set_plane(unsigned plane) noexcept { plane_ = plane; }

    /// Starts a plane for the blocks that have words in it: nothing is decided, no gaggle has
    /// announced an option.
    void start_plane() noexcept {
        for (std::uint32_t m = 0U; m < segment_.block_count(); ++m) {
            work_[m].decided = 0U;
            work_[m].announced = 0U;
            if (m % kGaggleBlocks == 0U) {
                work_[m].option = {kNoOption, kNoOption, kNoOption};
                work_[m].cost = {};
            }
        }
    }

    /// Checks, after stage 3 of a block has been read whole, what that stage completes: every set
    /// that a transition word of the block announced has a coefficient of type 1 (4.5.3.1.4,
    /// 4.5.3.1.7: the bit is tmax of the set), and, after the last block of a gaggle, the option of
    /// each word length is the one that takes the fewest bits over all its words (4.5.3.3.4,
    /// 4.5.3.3.5).
    ///
    /// @param[in] block the block.
    /// @return Ok; InvalidCodedData.
    [[nodiscard]] Status end_stage3(std::uint32_t block) noexcept {
        const std::uint32_t announced = work_[block].announced;
        const auto holds_one = [this, block, announced](unsigned bit, const TypeSet &set) noexcept {
            return ((announced >> bit) & 1U) == 0U || (kinds_in(block, set) & kHasOne) != 0U;
        };
        bool consistent = holds_one(kAnnouncedB, TypeSet{Range{4U, 60U}, Range{}});
        for (unsigned i = 0U; i < 3U; ++i) {
            consistent = consistent && holds_one(kAnnouncedD + i, family(i));
            // tranHi and typesb[Hij] have no 0000 (table 4-11): an announced Gi or Hij has a one.
            assert_precondition(holds_one(kAnnouncedG + i, grandchildren(i)));
            for (unsigned j = 0U; j < 4U; ++j) {
                assert_precondition(holds_one(kAnnouncedH + 4U * i + j, group(i, j)));
            }
        }
        if (!consistent) {
            return Status::InvalidCodedData;
        }
        if (block % kGaggleBlocks != kGaggleBlocks - 1U && block + 1U != segment_.block_count()) {
            return Status::Ok;
        }
        const DecodeBlockState &gaggle = work_[block - block % kGaggleBlocks];
        for (unsigned length = 2U; length <= 4U; ++length) {
            const unsigned option = gaggle.option[length - 2U];
            if (option != kNoOption && option != choose_option(gaggle.cost, length)) {
                return Status::InvalidCodedData;
            }
        }
        return Status::Ok;
    }

    /// @param[in] block the block.
    /// @return whether the block has anything to decode in the current plane (4.5.1).
    [[nodiscard]] bool is_coded(std::uint32_t block) const noexcept {
        return plane_ < work_[block].history.ac_depth;
    }

    /// Decodes stage 1, 2 or 3 for one block.
    ///
    /// @param[in] stage 1 to 3.
    /// @param[in] block the block.
    /// @return Ok, also when the data ran out (ask the reader); InvalidCodedData.
    [[nodiscard]] Status decode_stage(unsigned stage, std::uint32_t block) noexcept {
        if (stage == 1U) {
            return read_group(block, WordKind::TypesP, Range{1U, 3U});
        }
        return stage == 2U ? stage2(block) : stage3(block);
    }

    /// Decodes stage 4 for one block: the refinement bits.
    ///
    /// @param[in] block the block.
    void decode_stage4(std::uint32_t block) noexcept {
        for (unsigned i = 1U; i < kBlockCoefficients; ++i) {
            if (type_of(block, i) == 2) {
                const std::uint32_t bit = reader_.read_bits(1U);
                if (reader_.overrun()) {
                    return;
                }
                if (bit != 0U) {
                    add_magnitude_bit(block, i);
                }
                unknown_[std::size_t{block} * kBlockCoefficients + i] =
                    static_cast<std::uint8_t>(plane_);
            }
        }
    }

    /// Updates the history of a block once its plane is decoded.
    ///
    /// @param[in] block the block.
    void end_plane_of_block(std::uint32_t block) noexcept {
        work_[block].history =
            next_history(work_[block].history, plane_types(segment_, block, plane_, shifts_));
    }

  private:
    /// @return -1, 0, 1, 2 as in 4.5.2, or kUnknownType for a candidate whose bit is not known.
    [[nodiscard]] int type_of(std::uint32_t block, unsigned i) const noexcept {
        if (plane_ < shifts_[i]) {
            return -1;
        }
        const std::int64_t value = segment_.coefficient(block, i);
        const auto magnitude = static_cast<std::uint64_t>(value < 0 ? -value : value);
        if ((magnitude >> (plane_ + 1U)) != 0U) {
            return 2;
        }
        if (((work_[block].decided >> i) & 1U) != 0U) {
            return static_cast<int>((magnitude >> plane_) & 1U);
        }
        return kUnknownType;
    }

    [[nodiscard]] unsigned kinds_in(std::uint32_t block, const Range &range) const noexcept {
        unsigned kinds = 0U;
        for (unsigned i = range.first; i < range.first + range.count; ++i) {
            const int type = type_of(block, i);
            kinds |= type == kUnknownType ? kHasUnknown : 0U;
            kinds |= type == 1 ? kHasOne : 0U;
            kinds |= type == 2 ? kHasTwo : 0U;
        }
        return kinds;
    }

    [[nodiscard]] unsigned kinds_in(std::uint32_t block, const TypeSet &set) const noexcept {
        return kinds_in(block, set.a) | kinds_in(block, set.b);
    }

    /// tmax is 1 or 2, or may be (a candidate that a tran word has said is not all zeros).
    [[nodiscard]] bool maybe_positive(std::uint32_t block, const TypeSet &set) const noexcept {
        return kinds_in(block, set) != 0U;
    }

    /// tmax is 0 or 1 and not -1: no coefficient of type 2 and at least one candidate.
    [[nodiscard]] bool is_zero_or_one(std::uint32_t block, const TypeSet &set) const noexcept {
        const unsigned kinds = kinds_in(block, set);
        return (kinds & kHasTwo) == 0U && (kinds & kHasUnknown) != 0U;
    }

    void decide(std::uint32_t block, unsigned i) noexcept {
        work_[block].decided |= std::uint64_t{1} << i;
        unknown_[std::size_t{block} * kBlockCoefficients + i] = static_cast<std::uint8_t>(plane_);
    }

    void decide_zero(std::uint32_t block, const TypeSet &set) noexcept {
        for (const Range &range : {set.a, set.b}) {
            for (unsigned i = range.first; i < range.first + range.count; ++i) {
                if (type_of(block, i) == kUnknownType) {
                    decide(block, i);
                }
            }
        }
    }

    /// Sets the bit of the current plane of a coefficient that already has a sign.
    void add_magnitude_bit(std::uint32_t block, unsigned i) noexcept {
        std::int32_t &value = segment_.coefficient(block, i);
        const auto unit = static_cast<std::int32_t>(std::uint32_t{1} << plane_);
        value = value < 0 ? value - unit : value + unit;
    }

    [[nodiscard]] std::uint8_t *options_of(std::uint32_t block) noexcept {
        return work_[block - block % kGaggleBlocks].option.data();
    }

    /// Reads a word of `length` bits: nothing, one bit as it is, or an entropy coded word.
    [[nodiscard]] Status read_word(std::uint32_t block, WordKind kind, unsigned length,
                                   unsigned &value) noexcept {
        value = 0U;
        if (length == 1U) {
            value = reader_.read_bits(1U);
            return Status::Ok;
        }
        if (length == 0U) {
            return Status::Ok;
        }
        const Status status = read_entropy_word(reader_, options_of(block), kind, length, value);
        if (proceeds(status, reader_)) {
            add_word_cost(work_[block - block % kGaggleBlocks].cost, length,
                          symbol_of_word(kind, length, value));
        }
        return status;
    }

    /// typesb of a run of coefficients with the signs of those of type 1.
    [[nodiscard]] Status read_group(std::uint32_t block, WordKind kind,
                                    const Range &range) noexcept {
        std::array<std::uint8_t, 4> candidate{};
        unsigned length = 0U;
        for (unsigned i = range.first; i < range.first + range.count; ++i) {
            if (type_of(block, i) == kUnknownType) {
                candidate[length] = static_cast<std::uint8_t>(i);
                ++length;
            }
        }
        unsigned word = 0U;
        const Status status = read_word(block, kind, length, word);
        if (!proceeds(status, reader_)) {
            return status;
        }
        unsigned ones = 0U;
        for (unsigned k = 0U; k < length; ++k) {
            ones += (word >> k) & 1U;
        }
        const std::uint32_t signs = ones > 0U ? reader_.read_bits(ones) : 0U;
        if (reader_.overrun()) {
            return Status::Ok;
        }
        unsigned seen = 0U;
        for (unsigned k = 0U; k < length; ++k) {
            const unsigned i = candidate[k];
            decide(block, i);
            if (((word >> (length - 1U - k)) & 1U) != 0U) {
                const bool negative = ((signs >> (ones - 1U - seen)) & 1U) != 0U;
                ++seen;
                const auto unit = static_cast<std::int32_t>(std::uint32_t{1} << plane_);
                segment_.coefficient(block, i) = negative ? -unit : unit;
            }
        }
        return Status::Ok;
    }

    /// tranD, tranG or tranHi: one bit for each set in `sets` (a bit of 0 says that every
    /// candidate of the set is 0, a bit of 1 is kept in `announced`, from bit `first` on).
    [[nodiscard]] Status read_tran(std::uint32_t block, WordKind kind, const TypeSet *sets,
                                   const std::array<bool, 4> &included, unsigned set_count,
                                   unsigned first) noexcept {
        std::array<std::uint8_t, 4> member{};
        unsigned length = 0U;
        for (unsigned s = 0U; s < set_count; ++s) {
            if (included[s]) {
                member[length] = static_cast<std::uint8_t>(s);
                ++length;
            }
        }
        unsigned word = 0U;
        const Status status = read_word(block, kind, length, word);
        if (!proceeds(status, reader_)) {
            return status;
        }
        for (unsigned k = 0U; k < length; ++k) {
            if (((word >> (length - 1U - k)) & 1U) == 0U) {
                decide_zero(block, sets[member[k]]);
            } else {
                work_[block].announced |= std::uint32_t{1} << (first + member[k]);
            }
        }
        return Status::Ok;
    }

    [[nodiscard]] static TypeSet family(unsigned i) noexcept {
        return TypeSet{Range{4U + 4U * i, 4U}, Range{16U + 16U * i, 16U}};
    }
    [[nodiscard]] static TypeSet grandchildren(unsigned i) noexcept {
        return TypeSet{Range{16U + 16U * i, 16U}, Range{}};
    }
    [[nodiscard]] static TypeSet group(unsigned i, unsigned j) noexcept {
        return TypeSet{Range{16U + 16U * i + 4U * j, 4U}, Range{}};
    }

    /// Stage 2 (4.5.3.1.8 b): tranB, tranD and the types of the children.
    [[nodiscard]] Status stage2(std::uint32_t block) noexcept {
        const TypeSet all_b{Range{4U, 60U}, Range{}};
        const BlockHistory &history = work_[block].history;
        bool tran_zero = false;
        if (!history.tran_b_one && is_zero_or_one(block, all_b)) {
            const std::uint32_t bit = reader_.read_bits(1U);
            if (reader_.overrun()) {
                return Status::Ok;
            }
            if (bit == 0U) {
                decide_zero(block, all_b);
                tran_zero = true;
            } else {
                work_[block].announced |= std::uint32_t{1} << kAnnouncedB;
            }
        }
        if (tran_zero || !maybe_positive(block, all_b)) {
            return Status::Ok; // tranB is 0, or tmax(B) is -1: nothing else in stages 2 and 3
        }
        std::array<TypeSet, 3> sets{family(0U), family(1U), family(2U)};
        std::array<bool, 4> included{};
        for (unsigned i = 0U; i < 3U; ++i) {
            included[i] = !history.d_one[i] && is_zero_or_one(block, sets[i]);
        }
        Status status = read_tran(block, WordKind::TranD, sets.data(), included, 3U, kAnnouncedD);
        for (unsigned i = 0U; i < 3U && proceeds(status, reader_); ++i) {
            status = read_group(block, WordKind::TypesC, Range{4U + 4U * i, 4U});
        }
        return status;
    }

    /// Stage 3 (4.5.3.1.8 c): tranG, tranHi and the types of the grandchildren.
    [[nodiscard]] Status stage3(std::uint32_t block) noexcept {
        const TypeSet all_b{Range{4U, 60U}, Range{}};
        if (!maybe_positive(block, all_b)) {
            return Status::Ok; // tranB was 0 or tmax(B) is -1: no stage 3
        }
        std::array<TypeSet, 3> g{grandchildren(0U), grandchildren(1U), grandchildren(2U)};
        std::array<bool, 4> included{};
        for (unsigned i = 0U; i < 3U; ++i) {
            included[i] = is_zero_or_one(block, g[i]);
        }
        Status status = read_tran(block, WordKind::TranG, g.data(), included, 3U, kAnnouncedG);
        for (unsigned i = 0U; i < 3U && proceeds(status, reader_); ++i) {
            if (maybe_positive(block, g[i])) {
                std::array<TypeSet, 4> h{group(i, 0U), group(i, 1U), group(i, 2U), group(i, 3U)};
                std::array<bool, 4> in_word{};
                for (unsigned j = 0U; j < 4U; ++j) {
                    in_word[j] = is_zero_or_one(block, h[j]);
                }
                status =
                    read_tran(block, WordKind::TranH, h.data(), in_word, 4U, kAnnouncedH + 4U * i);
            }
        }
        for (unsigned i = 0U; i < 3U && proceeds(status, reader_); ++i) {
            for (unsigned j = 0U; j < 4U && proceeds(status, reader_); ++j) {
                if (maybe_positive(block, g[i]) && maybe_positive(block, group(i, j))) {
                    status = read_group(block, WordKind::TypesH, group(i, j).a);
                }
            }
        }
        return status;
    }

    SegmentBuffer segment_;
    ArrayView<std::uint8_t> unknown_;
    ArrayView<DecodeBlockState> work_;
    const std::array<std::uint8_t, kBlockCoefficients> &shifts_;
    BitReader &reader_;
    unsigned plane_ = 0U;
};

} // namespace internal

/// @req 4.2.1.3 Reads the header of a segment and joins it with the values known for the parts
/// that it omits.
///
/// @param[in] in the bytes of the segment, and perhaps what follows.
/// @param[in] data_bits the number of bits of `in` that exist (use UINT64_MAX for all of them); a
/// header that is not whole inside them is truncated.
/// @param[in] known the values of the omitted parts; valid together.
/// @param[out] setup the result, when Ok.
/// @return Ok; InvalidParameter when `known` is not valid; TruncatedData when the header is not
/// whole; InvalidCodedData when the header is invalid or contradicts the known values (for
/// instance a SegByteLimit that is not a multiple of the known word length, 4.2.3.2.1 NOTE, or
/// that is smaller than the header, 4.2.3.2.1 a).
[[nodiscard]] inline Status setup_segment(ArrayView<const std::uint8_t> in, std::uint64_t data_bits,
                                          const KnownParts &known, SegmentSetup &setup) noexcept {
    SegmentHeader every;
    every.part1.end_image = true; // S may be below 16 for the known part: the header decides
    every.has_part2 = true;
    every.has_part3 = true;
    every.has_part4 = true;
    every.part2 = known.part2;
    every.part3 = known.part3;
    every.part4 = known.part4;
    if (validate_header_fields(every) != Status::Ok) {
        return Status::InvalidParameter;
    }
    const std::uint64_t whole_bytes = data_bits / 8U;
    const std::size_t usable =
        whole_bytes < in.size() ? static_cast<std::size_t>(whole_bytes) : in.size();
    setup = SegmentSetup{};
    const Status read = read_segment_header({in.data(), usable}, setup.header, setup.header_bytes);
    if (read != Status::Ok) {
        return read;
    }
    setup.part2 = setup.header.has_part2 ? setup.header.part2 : known.part2;
    setup.part3 = setup.header.has_part3 ? setup.header.part3 : known.part3;
    setup.part4 = setup.header.has_part4 ? setup.header.part4 : known.part4;
    setup.selection_known = setup.header.has_part3 || known.selection_known;
    SegmentHeader joined = setup.header;
    joined.has_part2 = true;
    joined.has_part3 = true;
    joined.has_part4 = true;
    joined.part2 = setup.part2;
    joined.part3 = setup.part3;
    joined.part4 = setup.part4;
    if (validate_header_fields(joined) != Status::Ok ||
        setup.part2.seg_byte_limit < setup.header_bytes) { // the limit counts the header
        return Status::InvalidCodedData;
    }
    return Status::Ok;
}

namespace internal {

/// Reads the DC data (4.3): the quantized coefficients and the additional bit planes.
///
/// @param[in,out] reader the bits.
/// @param[in] segment the coefficients.
/// @param[in] unknown the unknown bits of every coefficient.
/// @param[in] quantization the quantization of the segment.
/// @param[in] bit_depth_ac BitDepthAC of the segment.
/// @param[in] bit_shift_ll3 BitShift(LL3).
/// @param[in] allowed the selection methods of the gaggles (OptDCSelect).
/// @return Ok; InvalidCodedData.
[[nodiscard]] inline Status read_dc(BitReader &reader, const SegmentBuffer &segment,
                                    ArrayView<std::uint8_t> unknown,
                                    const DcQuantization &quantization, unsigned bit_depth_ac,
                                    unsigned bit_shift_ll3, SelectionAllowed allowed) noexcept {
    const std::uint32_t blocks = segment.block_count();
    const std::int64_t scale = power_of_two(quantization.q);
    const auto set = [&segment, &unknown, &quantization, scale](std::uint32_t m,
                                                                std::int32_t value) noexcept {
        segment.coefficient(m, 0U) = static_cast<std::int32_t>(std::int64_t{value} * scale);
        unknown[std::size_t{m} * kBlockCoefficients] = static_cast<std::uint8_t>(quantization.q);
    };
    std::uint32_t committed = 0U;
    if (quantization.n == 1U) {
        for (std::uint32_t m = 0U; m < blocks; ++m) {
            const std::uint32_t bit = reader.read_bits(1U);
            if (reader.overrun()) {
                return Status::Ok;
            }
            set(m, bit != 0U ? -1 : 0);
        }
    } else {
        const auto xmin = static_cast<std::int32_t>(-power_of_two(quantization.n - 1U));
        const Status status =
            read_differences(reader, blocks, quantization.n, xmin, set, committed, allowed);
        if (status != Status::Ok || committed < blocks) {
            return status;
        }
    }
    const unsigned planes = dc_additional_planes(quantization, bit_depth_ac, bit_shift_ll3);
    for (unsigned k = 0U; k < planes; ++k) {
        const unsigned plane = quantization.q - 1U - k;
        for (std::uint32_t m = 0U; m < blocks; ++m) {
            const std::uint32_t bit = reader.read_bits(1U);
            if (reader.overrun()) {
                return Status::Ok;
            }
            segment.coefficient(m, 0U) += static_cast<std::int32_t>(bit << plane);
            unknown[std::size_t{m} * kBlockCoefficients] = static_cast<std::uint8_t>(plane);
        }
    }
    return Status::Ok;
}

/// Reads the AC bit depths of the blocks (4.4).
///
/// @param[in,out] reader the bits.
/// @param[in] work one entry per block, which receives ac_depth.
/// @param[in] blocks S.
/// @param[in] bit_depth_ac BitDepthAC of the segment, at least 1.
/// @param[in] allowed the selection methods of the gaggles (OptACSelect).
/// @return Ok; InvalidCodedData also for a depth above BitDepthAC.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): S and BitDepthAC, as in the standard
[[nodiscard]] inline Status read_ac_depths(BitReader &reader, ArrayView<DecodeBlockState> work,
                                           std::uint32_t blocks, unsigned bit_depth_ac,
                                           SelectionAllowed allowed) noexcept {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    const unsigned n = ac_depth_bits(bit_depth_ac);
    std::uint32_t committed = 0U;
    bool too_deep = false;
    const auto set = [&work, &too_deep, bit_depth_ac](std::uint32_t m,
                                                      std::int32_t value) noexcept {
        too_deep = too_deep || value > static_cast<std::int32_t>(bit_depth_ac);
        work[m].history.ac_depth = static_cast<std::uint8_t>(value);
    };
    if (n == 1U) {
        for (; committed < blocks; ++committed) {
            const std::uint32_t bit = reader.read_bits(1U);
            if (reader.overrun()) {
                break;
            }
            set(committed, static_cast<std::int32_t>(bit));
        }
    } else {
        const Status status = read_differences(reader, blocks, n, 0, set, committed, allowed);
        if (status != Status::Ok) {
            return status;
        }
    }
    // committed is below `blocks` only when the reader ran out, which the caller sees in the
    // reader.
    return too_deep ? Status::InvalidCodedData : Status::Ok;
}

/// What the decoding of the planes needs to know.
struct PlaneSchedule {
    unsigned bit_depth_ac = 0U; ///< BitDepthAC: the first plane is one below
    unsigned stop_plane = 0U;   ///< BitPlaneStop
    unsigned stop_stage = 4U;   ///< the stage (1 to 4) of that plane after which coding ends
    unsigned dc_q = 0U;         ///< q: DC bits of the planes below q are in stage 0
    unsigned dc_low = 0U;       ///< BitShift(LL3): DC bits below it are zero
};

/// Decodes the stages of one bit plane (4.5).
///
/// @param[in,out] planes the decoder of the planes.
/// @param[in,out] reader the bits.
/// @param[in] segment the coefficients.
/// @param[in] unknown the unknown bits of every coefficient.
/// @param[in] schedule the stops and the DC planes.
/// @param[in] plane the bit plane.
/// @return Ok; InvalidCodedData.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the objects of one plane
[[nodiscard]] inline Status decode_plane(PlaneDecoder &planes, BitReader &reader,
                                         const SegmentBuffer &segment,
                                         ArrayView<std::uint8_t> unknown,
                                         const PlaneSchedule &schedule, unsigned plane) noexcept {
    const std::uint32_t blocks = segment.block_count();
    planes.set_plane(plane);
    planes.start_plane();
    if (plane < schedule.dc_q && plane >= schedule.dc_low) { // stage 0
        for (std::uint32_t m = 0U; m < blocks && !reader.overrun(); ++m) {
            const std::uint32_t bit = reader.read_bits(1U);
            if (!reader.overrun()) {
                segment.coefficient(m, 0U) += static_cast<std::int32_t>(bit << plane);
                unknown[std::size_t{m} * kBlockCoefficients] = static_cast<std::uint8_t>(plane);
            }
        }
    }
    Status status = Status::Ok;
    for (unsigned stage = 1U; stage <= 3U && proceeds(status, reader); ++stage) {
        for (std::uint32_t m = 0U; m < blocks && proceeds(status, reader); ++m) {
            status = planes.is_coded(m) ? planes.decode_stage(stage, m) : Status::Ok;
            if (stage == 3U && proceeds(status, reader)) {
                status = planes.end_stage3(m);
            }
        }
        if (plane == schedule.stop_plane && stage == schedule.stop_stage) {
            return status; // the last plane: the loop of the caller ends at its stop plane
        }
    }
    for (std::uint32_t m = 0U; m < blocks && proceeds(status, reader); ++m) {
        if (planes.is_coded(m)) {
            planes.decode_stage4(m);
        }
    }
    for (std::uint32_t m = 0U; m < blocks && proceeds(status, reader); ++m) {
        if (planes.is_coded(m)) {
            planes.end_plane_of_block(m);
        }
    }
    return status;
}

/// Reads everything that follows the header: the DC data, then, when the parameters code them,
/// the AC bit depths and the bit planes.
///
/// @param[in,out] reader the bits.
/// @param[in] setup the parameters in force.
/// @param[in] segment the coefficients, set to their starting values.
/// @param[in] unknown the unknown bits of every coefficient, set to their starting values.
/// @param[in] work one entry per block.
/// @param[in,out] info the BitDepthDC and BitDepthAC of the segment; receives ac_depths_read.
/// @return Ok; InvalidCodedData.
[[nodiscard]] inline Status read_body(BitReader &reader, const SegmentSetup &setup,
                                      const SegmentBuffer &segment, ArrayView<std::uint8_t> unknown,
                                      ArrayView<DecodeBlockState> work,
                                      SegmentDecodeInfo &info) noexcept {
    const std::uint32_t blocks = segment.block_count();
    const std::array<std::uint8_t, kBlockCoefficients> shifts =
        block_bit_shifts(effective_weights(setup.part4));
    const DcQuantization quantization =
        dc_quantization(info.bit_depth_dc, info.bit_depth_ac, shifts[0]); // 4.3
    const bool part3 = setup.selection_known;
    Status status = read_dc(reader, segment, unknown, quantization, info.bit_depth_ac, shifts[0],
                            selection_of(part3, setup.part3.opt_dc_select));
    if (!proceeds(status, reader) || !ac_data_is_coded(setup.part2, info.bit_depth_ac)) {
        return status;
    }
    status = read_ac_depths(reader, work, blocks, info.bit_depth_ac,
                            selection_of(part3, setup.part3.opt_ac_select)); // 4.4
    if (!proceeds(status, reader)) {
        return status;
    }
    info.ac_depths_read = true;
    for (std::uint32_t m = 0U; m < blocks; ++m) {
        for (unsigned i = 1U; i < kBlockCoefficients; ++i) {
            unknown[std::size_t{m} * kBlockCoefficients + i] = work[m].history.ac_depth;
        }
    }
    PlaneDecoder planes(segment, unknown, work, shifts, reader); // 4.5
    PlaneSchedule schedule;
    schedule.bit_depth_ac = info.bit_depth_ac;
    schedule.stop_plane = setup.part2.bit_plane_stop;
    schedule.stop_stage = setup.part2.stage_stop + 1U;
    schedule.dc_q = quantization.q;
    schedule.dc_low = shifts[0];
    for (unsigned next = schedule.bit_depth_ac;
         next > schedule.stop_plane && proceeds(status, reader);) {
        --next;
        status = decode_plane(planes, reader, segment, unknown, schedule, next);
    }
    return status;
}

/// Sets the starting values: an AC coefficient is within +-(2^BitDepthAC - 1); a DC coefficient is
/// a two's complement integer of BitDepthDC bits, [-2^(BitDepthDC-1), 2^(BitDepthDC-1) - 1], which
/// is its lowest value with all its bits unknown (and 0 when the weight alone fixes it).
///
/// @param[in] segment the coefficients.
/// @param[in] unknown the unknown bits of every coefficient.
/// @param[in] work one entry per block.
/// @param[in] info BitDepthDC and BitDepthAC of the segment.
/// @param[in] bit_shift_ll3 BitShift(LL3).
inline void start_decoding(const SegmentBuffer &segment, ArrayView<std::uint8_t> unknown,
                           ArrayView<DecodeBlockState> work, const SegmentDecodeInfo &info,
                           unsigned bit_shift_ll3) noexcept {
    const bool dc_fixed = info.bit_depth_dc <= bit_shift_ll3;
    const auto dc_start =
        static_cast<std::int32_t>(dc_fixed ? 0 : -power_of_two(info.bit_depth_dc - 1U));
    for (std::uint32_t m = 0U; m < segment.block_count(); ++m) {
        work[m] = DecodeBlockState{};
        for (unsigned i = 0U; i < kBlockCoefficients; ++i) {
            segment.coefficient(m, i) = i == 0U ? dc_start : 0;
            unknown[std::size_t{m} * kBlockCoefficients + i] = static_cast<std::uint8_t>(
                i == 0U ? (dc_fixed ? 0U : info.bit_depth_dc) : info.bit_depth_ac);
        }
    }
}

/// @req 4.1 eq. 12, 4.2.2.2.4 Whether the DC coefficients can be those of a segment of this
/// BitDepthDC: each has a value, among those that the received bits allow, that fits in BitDepthDC
/// bits and that the image can give, and at least one of them needs all BitDepthDC bits.
///
/// @param[in] coefficients 64 * blocks weighted coefficients of a decoded segment.
/// @param[in] unknown their unknown bits.
/// @param[in] bit_depth_dc BitDepthDC.
/// @param[in] bit_shift_ll3 BitShift(LL3).
/// @param[in] image the values that the image can give to a DC coefficient.
/// @return Ok; InvalidCodedData.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the depth and the shift
[[nodiscard]] inline Status check_dc_values(ArrayView<const std::int32_t> coefficients,
                                            ArrayView<const std::uint8_t> unknown,
                                            unsigned bit_depth_dc, unsigned bit_shift_ll3,
                                            const ValueRange &image) noexcept {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    const std::int64_t half = power_of_two(bit_depth_dc - 1U);
    bool needed = bit_depth_dc == 1U;
    for (std::size_t at = 0U; at < coefficients.size(); at += kBlockCoefficients) {
        const std::int64_t first = coefficients[at];
        const std::int64_t last = first + power_of_two(unknown[at]) - 1;
        std::int64_t low = first > -half ? first : -half;
        low = low > image.low ? low : image.low;
        std::int64_t high = last < half - 1 ? last : half - 1;
        high = high < image.high ? high : image.high;
        // The coefficient is a multiple of its weight (3.9.2).
        low = -floor_div_pow2(-low, bit_shift_ll3) * power_of_two(bit_shift_ll3);
        high = floor_div_pow2(high, bit_shift_ll3) * power_of_two(bit_shift_ll3);
        if (low > high) {
            return Status::InvalidCodedData;
        }
        needed = needed || high >= half / 2 || low < -(half / 2);
    }
    return needed ? Status::Ok : Status::InvalidCodedData;
}

/// @req 4.1 eq. 13, 14, 4.2.2.2.5 Whether the AC coefficients can be those of a segment of this
/// BitDepthAC and, when they were read, of these bit depths of the blocks: every magnitude is one
/// that the image can give; each block can have its depth; the largest depth is BitDepthAC.
///
/// @param[in] coefficients 64 * blocks weighted coefficients of a decoded segment.
/// @param[in] unknown their unknown bits.
/// @param[in] work one entry per block: its bit depth, when depths_read.
/// @param[in] depths_read whether the bit depth of every block was read.
/// @param[in] bit_depth_ac BitDepthAC.
/// @param[in] shifts block_bit_shifts of the weights.
/// @param[in] image the values that the image can give to the coefficients of each subband.
/// @return Ok; InvalidCodedData.
[[nodiscard]] inline Status
check_ac_values(ArrayView<const std::int32_t> coefficients, ArrayView<const std::uint8_t> unknown,
                ArrayView<const DecodeBlockState> work, bool depths_read, unsigned bit_depth_ac,
                const std::array<std::uint8_t, kBlockCoefficients> &shifts,
                const CoefficientBounds &image) noexcept {
    unsigned deepest = 0U;
    std::int64_t segment_largest = 0;
    for (std::size_t m = 0U; m < coefficients.size() / kBlockCoefficients; ++m) {
        std::int64_t largest = 0; // the largest magnitude that the block can have
        for (unsigned i = 1U; i < kBlockCoefficients; ++i) {
            const std::size_t at = m * kBlockCoefficients + i;
            const std::int64_t value = coefficients[at];
            const std::int64_t magnitude = value < 0 ? -value : value;
            const ValueRange &range = image[subband_index(block_position(i).subband)];
            const std::int64_t above = value < 0 ? 0 : range.high;
            const std::int64_t below = value > 0 ? 0 : -range.low;
            const std::int64_t bound = above > below ? above : below;
            if (magnitude > bound) {
                return Status::InvalidCodedData;
            }
            const unsigned bits = unknown[at];
            std::int64_t reach =
                magnitude +
                (bits > shifts[i] ? power_of_two(bits) - power_of_two(shifts[i]) : std::int64_t{0});
            reach = reach < bound ? reach : bound;
            largest = reach > largest ? reach : largest;
        }
        segment_largest = largest > segment_largest ? largest : segment_largest;
        if (depths_read) {
            const unsigned depth = work[m].history.ac_depth;
            if (depth > 0U && largest < power_of_two(depth - 1U)) {
                return Status::InvalidCodedData;
            }
            deepest = depth > deepest ? depth : deepest;
        }
    }
    if (depths_read) {
        return deepest == bit_depth_ac ? Status::Ok : Status::InvalidCodedData;
    }
    return bit_depth_ac == 0U || segment_largest >= power_of_two(bit_depth_ac - 1U)
               ? Status::Ok
               : Status::InvalidCodedData;
}

/// The two checks above for a decoded segment.
///
/// @param[in] coefficients 64 * S weighted coefficients.
/// @param[in] unknown their unknown bits.
/// @param[in] work one entry per block, as decode_segment left it.
/// @param[in] info what decode_segment said of the segment.
/// @param[in] image the values that the image can give to the coefficients of each subband.
/// @return Ok; InvalidCodedData.
[[nodiscard]] inline Status check_values(ArrayView<const std::int32_t> coefficients,
                                         ArrayView<const std::uint8_t> unknown,
                                         ArrayView<const DecodeBlockState> work,
                                         const SegmentDecodeInfo &info,
                                         const CoefficientBounds &image) noexcept {
    const std::array<std::uint8_t, kBlockCoefficients> shifts =
        block_bit_shifts(effective_weights(info.setup.part4));
    const Status dc = check_dc_values(coefficients, unknown, info.bit_depth_dc, shifts[0],
                                      image[subband_index(Subband::LL3)]);
    if (dc != Status::Ok) {
        return dc;
    }
    return check_ac_values(coefficients, unknown, work, info.ac_depths_read, info.bit_depth_ac,
                           shifts, image);
}

/// @req 4.2.3.2.5 c Whether the bits from the end of the coded data to the end of the segment are
/// zeros, as far as they exist.
///
/// @param[in] in the bytes of the segment and perhaps what follows.
/// @param[in] first the first bit after the coded data.
/// @param[in] end the bit after the last one of the segment that exists.
/// @return whether they are all zeros.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the two ends
[[nodiscard]] inline bool fill_is_zero(ArrayView<const std::uint8_t> in, std::uint64_t first,
                                       std::uint64_t end) noexcept {
    BitReader reader(in, first, end);
    while (reader.position() < reader.limit()) {
        const std::uint64_t left = reader.limit() - reader.position();
        if (reader.read_bits(left < 32U ? static_cast<unsigned>(left) : 32U) != 0U) {
            return false;
        }
    }
    return true;
}

} // namespace internal

/// @req 4.1 to 4.5 Decodes a coded segment: the inverse of encode_segment. The coefficients are the
/// weighted ones that the encoder was given (multiples of 2^BitShift of their subband), with the
/// bits that were not received set to zero; `unknown_bits` says how many least significant bits of
/// each are not known: the coefficient c of the encoder satisfies c0 <= c <= c0 + 2^L - 1 for the
/// DC coefficient and the coefficients with a sign (c0 the decoded value, L its unknown bits),
/// and for an AC coefficient whose decoded value is 0 and L > 0, |c| <= 2^L - 1. A DC coefficient
/// of which nothing is known has the value -2^(BitDepthDC - 1) and L = BitDepthDC. A coefficient
/// whose unknown bits are all below its BitShift counts as exact (L = 0).
///
/// @param[in] in the bytes of the segment and perhaps what follows.
/// @param[in] data_bits the number of bits of `in` that exist (UINT64_MAX for all of them).
/// @param[in] known the values of the parts that the header omits.
/// @param[in] segment S blocks, with S the number of blocks in force (see setup_segment); every
/// coefficient is set.
/// @param[out] unknown_bits 64 * S entries, one per coefficient in the order of the segment.
/// @param[out] work S entries of memory for the decoder.
/// @param[out] info what the segment turned out to be, when Ok.
/// @return Ok, also when the data ends early (info.end says so); InvalidParameter when `known` is
/// not valid or segment has a number of blocks that is not S; InsufficientMemory when
/// unknown_bits or work is too small; TruncatedData when the header is not whole; InvalidCodedData
/// for a header or data that no compressor can produce. Outputs are unspecified after an error.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the arguments of the standard's decoder
[[nodiscard]] inline Status
decode_segment(ArrayView<const std::uint8_t> in, std::uint64_t data_bits, const KnownParts &known,
               const SegmentBuffer &segment, ArrayView<std::uint8_t> unknown_bits,
               ArrayView<DecodeBlockState> work, SegmentDecodeInfo &info) noexcept {
    info = SegmentDecodeInfo{};
    const Status setup = setup_segment(in, data_bits, known, info.setup);
    if (setup != Status::Ok) {
        return setup;
    }
    const SegmentSetup &s = info.setup;
    const std::uint32_t blocks = s.part3.segment_blocks;
    if (segment.block_count() != blocks) {
        return Status::InvalidParameter;
    }
    if (unknown_bits.size() < segment_buffer_size(blocks) || work.size() < blocks) {
        return Status::InsufficientMemory;
    }
    info.bit_depth_dc = s.header.part1.bit_depth_dc;
    info.bit_depth_ac = s.header.part1.bit_depth_ac;
    const SubbandWeights weights = effective_weights(s.part4);
    const std::array<std::uint8_t, kBlockCoefficients> shifts = block_bit_shifts(weights);
    internal::start_decoding(segment, unknown_bits, work, info, shifts[0]);
    const std::uint64_t available =
        data_bits < std::uint64_t{in.size()} * 8U ? data_bits : std::uint64_t{in.size()} * 8U;
    const std::uint64_t limit_bits = std::uint64_t{s.part2.seg_byte_limit} * 8U;
    BitReader reader(in, std::uint64_t{s.header_bytes} * 8U,
                     available < limit_bits ? available : limit_bits);
    const Status status = internal::read_body(reader, s, segment, unknown_bits, work, info);
    if (status != Status::Ok) {
        return status;
    }
    // Bits below the BitShift of a subband are zero by the weight: they are known.
    for (std::uint32_t m = 0U; m < blocks; ++m) {
        for (unsigned i = 0U; i < kBlockCoefficients; ++i) {
            std::uint8_t &bits = unknown_bits[std::size_t{m} * kBlockCoefficients + i];
            bits = bits <= shifts[i] ? std::uint8_t{0} : bits;
        }
    }
    const std::uint64_t limit_bytes = s.part2.seg_byte_limit;
    info.end_bit = reader.position();
    if (reader.overrun()) {
        info.end = available >= limit_bits ? SegmentEnd::ByteLimit : SegmentEnd::DataEnded;
        info.consumed_bytes =
            info.end == SegmentEnd::ByteLimit ? limit_bytes : (available + 7U) / 8U;
    } else {
        info.end = SegmentEnd::Complete;
        const std::uint64_t word_bits = std::uint64_t{s.part4.code_word_bytes} * 8U;
        info.consumed_bytes = s.part2.use_fill ? limit_bytes
                                               : (info.end_bit + word_bits - 1U) / word_bits *
                                                     s.part4.code_word_bytes;
        const std::uint64_t segment_bits = info.consumed_bytes * 8U;
        if (!internal::fill_is_zero(in, info.end_bit,
                                    available < segment_bits ? available : segment_bits)) {
            return Status::InvalidCodedData;
        }
    }
    const std::size_t values = segment_buffer_size(blocks);
    return internal::check_values({&segment.coefficient(0U, 0U), values},
                                  {unknown_bits.data(), values}, {work.data(), blocks}, info,
                                  unbounded_coefficients());
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_SEGMENT_DECODER_HPP
