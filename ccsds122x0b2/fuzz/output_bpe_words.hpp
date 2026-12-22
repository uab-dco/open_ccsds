// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_bpe_words defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): for one block, at every bit plane from its
// BitDepthAC_Block - 1 down to 0, the words of stages 1 to 3 and the bits of stage 4, with the core
// compared with the literal model of literal_bpe.hpp (which recomputes the history of every plane
// from the coefficients). Input format: format_bpe_words.hpp.
//
// A line of the output is "b<plane> | stage 1 | stage 2 | stage 3 | stage 4"; a stage is a list of
// tokens separated by blanks: a letter and the bits of a word that is entropy coded (P typesb[P], C
// typesb[Ci], H typesb[Hij], D tranD, G tranG, I tranHi), or "r" and the bits that go out as they
// are (tranB, one-bit words, signs), or, in stage 4, "R" and the bits of the block.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_BPE_WORDS_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_BPE_WORDS_HPP

#include <ccsds122x0b2/core/bit_depths.hpp>
#include <ccsds122x0b2/core/bpe_words.hpp>

#include "format_bpe_words.hpp"
#include "literal_bpe.hpp"
#include "test_support.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

/// @param[in] kind a kind of word of the core.
/// @return its letter.
inline char kind_letter(ccsds122::WordKind kind) {
    switch (kind) {
    case ccsds122::WordKind::TypesP:
        return 'P';
    case ccsds122::WordKind::TypesC:
        return 'C';
    case ccsds122::WordKind::TypesH:
        return 'H';
    case ccsds122::WordKind::TranD:
        return 'D';
    case ccsds122::WordKind::TranG:
        return 'G';
    case ccsds122::WordKind::TranH:
        break;
    }
    return 'I';
}

/// A visitor that records the tokens that the core hands out, as the text of the output.
struct TokenCollector {
    std::string text;

    /// @param[in] kind the kind of the word.
    /// @param[in] length 2 to 4.
    /// @param[in] value the word.
    void entropy(ccsds122::WordKind kind, unsigned length, unsigned value) {
        require(length >= 2 && length <= ccsds122::max_word_length(kind));
        require(ccsds122::symbol_of_word(kind, length, value) !=
                ccsds122::kNoSymbol); // never an impossible word
        begin_token(kind_letter(kind));
        literal122::append_binary(text, value, length);
    }

    /// @param[in] value the bits.
    /// @param[in] count how many.
    void raw(unsigned value, unsigned count) {
        begin_token('r');
        literal122::append_binary(text, value, count);
    }

    /// @param[in] letter the kind of the token, after a blank when it is not the first.
    void begin_token(char letter) {
        if (!text.empty()) {
            text.push_back(' ');
        }
        text.push_back(letter);
    }
};

/// @param[in] tokens tokens.
/// @return "P010 r1 ...".
inline std::string tokens_text(const std::vector<literal122::Token> &tokens) {
    std::string text;
    for (const literal122::Token &token : tokens) {
        if (!text.empty()) {
            text += ' ';
        }
        text += token.kind;
        text += token.bits;
    }
    return text;
}

/// Runs a block through the core and the literal model and returns the output.
///
/// @param[in] in a case that is not Every.
/// @return the output text.
inline std::string check_words(const inputfmt::bpe_words::Input &in) {
    ccsds122::SubbandWeights weights;
    for (std::size_t i = 0; i < 10; ++i) {
        weights.exponent[i] = static_cast<std::uint8_t>(in.weights[i]);
    }
    const std::array<std::uint8_t, ccsds122::kBlockCoefficients> shifts =
        ccsds122::block_bit_shifts(weights);
    literal122::Shifts literal_shifts{};
    for (unsigned i = 0; i < 64; ++i) {
        require(shifts[i] ==
                in.weights[inputfmt::bpe_words::weight_index(i)]); // table 4-2 typed twice
        literal_shifts[i] = shifts[i];
    }
    std::vector<std::int32_t> storage(ccsds122::kBlockCoefficients);
    const ccsds122::ArrayView<std::int32_t> view(storage.data(), storage.size());
    const ccsds122::SegmentBuffer segment(view, 1);
    literal122::Coefficients literal_block{};
    for (unsigned i = 0; i < 64; ++i) {
        storage[i] = inputfmt::bpe_words::coefficient(in, i);
        literal_block[i] = storage[i];
    }
    const unsigned depth = ccsds122::block_ac_bit_depth(segment, 0);
    const literal122::BlockPlane literal(literal_block, literal_shifts);
    ccsds122::BlockHistory history;
    std::string text;
    for (unsigned k = 0; k < depth; ++k) {
        const unsigned plane = depth - 1 - k;
        const int b = static_cast<int>(plane);
        const ccsds122::PlaneTypes types = ccsds122::plane_types(segment, 0, plane, shifts);
        // The types and their maxima.
        for (unsigned i = 1; i < 64; ++i) {
            require(types.type[i] == literal.type(i, b));
        }
        require(types.tmax_b == literal.tmax(literal122::set_b(), b));
        for (unsigned i = 0; i < 3; ++i) {
            require(types.tmax_d[i] == literal.tmax(literal122::set_d(i), b));
            require(types.tmax_g[i] == literal.tmax(literal122::set_g(i), b));
            for (unsigned j = 0; j < 4; ++j) {
                require(types.tmax_h[i][j] == literal.tmax(literal122::set_h(i, j), b));
            }
        }
        // The history that the core carries is the one the literal model recomputes.
        require(history.tran_b_one == literal.tran_b_was_one(b));
        for (unsigned i = 0; i < 3; ++i) {
            require(history.d_one[i] == literal.d_was_one(i, b));
            require(history.d_positive[i] == literal.d_positive_before(i, b));
        }
        text += 'b';
        text += std::to_string(plane);
        for (unsigned stage = 1; stage <= 3; ++stage) {
            TokenCollector core;
            ccsds122::stage_words(stage, segment, 0, types, history, core);
            const std::vector<literal122::Token> expected = literal.stage(stage, b);
            require(core.text == tokens_text(expected));
            text += " | ";
            text += core.text;
        }
        struct Bits {
            std::string bits;
            void raw(unsigned value, unsigned count) {
                literal122::append_binary(bits, value, count);
            }
        } stage4;
        ccsds122::stage4_bits(segment, 0, types, plane, stage4);
        require(stage4.bits == literal.stage4(b));
        text += " | ";
        if (!stage4.bits.empty()) {
            text += 'R';
            text += stage4.bits;
        }
        text += '\n';
        // The history for the next plane, and the literal conditions that it stands for.
        history = ccsds122::next_history(history, types);
    }
    return text;
}

/// The checks of the case of kind Every: many pseudo-random blocks, dense and sparse, with the
/// standard, the unit and random weights.
inline void check_everything_words() {
    Seeded seeded(17);
    for (unsigned round = 0; round < 250; ++round) {
        inputfmt::bpe_words::Input in;
        in.spread = static_cast<unsigned>(seeded.next() % 12);
        for (unsigned i = 0; i < 10; ++i) {
            in.weights[i] =
                round % 3 == 0
                    ? static_cast<unsigned>(seeded.next() % 4)
                    : (round % 3 == 1 ? 0U : (i < 3 ? 0U : (i < 6 ? 1U : (i < 9 ? 2U : 3U))));
        }
        const unsigned density = static_cast<unsigned>(seeded.next() % 4); // how many are nonzero
        for (unsigned i = 0; i < 64; ++i) {
            const bool present = density == 0 || seeded.next() % (1U << density) == 0;
            in.raw[i] = present ? static_cast<std::int16_t>(seeded.next()) : std::int16_t{0};
        }
        static_cast<void>(check_words(in));
    }
}

/// @param[in] input the bytes of a case of fuzz_bpe_words.
/// @return the output of the case.
inline std::string bpe_words_output(std::span<const std::uint8_t> input) {
    const inputfmt::bpe_words::Input in = inputfmt::bpe_words::parse(input);
    if (in.every) {
        check_everything_words();
        return "all blocks consistent\n";
    }
    return check_words(in);
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_BPE_WORDS_HPP
