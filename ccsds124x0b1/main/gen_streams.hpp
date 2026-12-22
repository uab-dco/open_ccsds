// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Small pieces shared by the case generators whose cases are runs of the compressor
// (main/gen_reference_samples.cpp, main/gen_decoder_samples.cpp): short names for the vector
// records and parameters of fuzz/format_encoder.hpp, the text of expected outputs, some streams
// that both use, and streams with rare changes. Tool code: the STL is used freely.
#ifndef CCSDS124X0B1_MAIN_GEN_STREAMS_HPP
#define CCSDS124X0B1_MAIN_GEN_STREAMS_HPP

#include "../fuzz/format_encoder.hpp"
#include "../fuzz/format_vector.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace gen124 {

using Bytes = std::vector<std::uint8_t>;

/// @param[in] outputs one line per entry, blanks between fields.
/// @return the lines without the blanks, each ended by '\n'.
[[nodiscard]] inline std::string lines(std::initializer_list<std::string_view> outputs) {
    std::string out;
    for (const std::string_view output : outputs) {
        std::ranges::copy_if(output, std::back_inserter(out), [](char c) { return c != ' '; });
        out += "\n";
    }
    return out;
}

/// @param[in] bits a vector as the standard writes it, bit F-1 first.
/// @return the record that gives it.
[[nodiscard]] inline Bytes vec(std::string_view bits) {
    Bytes record;
    inputfmt::vector_spec::append_raw(record, inputfmt::vector_spec::from_text(bits));
    return record;
}

/// @param[in] word the word to repeat.
/// @return the record of a vector made of that word.
[[nodiscard]] inline Bytes fill(std::uint32_t word) {
    Bytes record;
    inputfmt::vector_spec::append_fill(record, word);
    return record;
}

/// @param[in] word the word to repeat.
/// @return the record of the base XOR that word.
[[nodiscard]] inline Bytes exclusive_or(std::uint32_t word) {
    Bytes record;
    inputfmt::vector_spec::append_xor(record, word);
    return record;
}

/// @param[in] positions the bits to invert.
/// @return the record of the base with those bits inverted.
[[nodiscard]] inline Bytes flips(const std::vector<std::uint16_t> &positions) {
    Bytes record;
    inputfmt::vector_spec::append_flips(record, positions);
    return record;
}

/// @return the record of the base as it is.
[[nodiscard]] inline Bytes same() { return flips({}); }

/// @return R_t, p_t, f_t, r_t.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of 3.3.2
[[nodiscard]] inline inputfmt::encoder::Params params(unsigned robustness, unsigned p, unsigned f,
                                                      unsigned r) {
    return inputfmt::encoder::Params{
        .robustness = robustness, .new_mask = p != 0, .send_mask = f != 0, .uncompressed = r != 0};
}

/// Hand-worked stream H1: F = 8, the four parameters changing, and three refused
/// cycles that must leave no trace. Its six output vectors are worked out by hand.
[[nodiscard]] inline Bytes stream_h1() {
    inputfmt::encoder::Builder stream(8, vec("00000000"));
    stream.cycle(params(0, 0, 1, 1), vec("10110011"));
    stream.cycle(params(0, 0, 0, 0), vec("10110111"));
    stream.cycle(params(0, 1, 0, 0), vec("10110111"));
    stream.cycle(params(1, 1, 0, 0), vec("10110110"));
    stream.cycle(params(2, 0, 1, 0), vec("10110110"));
    stream.refused_cycle(params(8, 0, 1, 1), vec("01001001"));
    stream.refused_cycle(params(7, 0, 0, 1), vec("11111111"));
    stream.refused_cycle(params(7, 0, 1, 0), vec("00000000"));
    stream.cycle(params(0, 0, 0, 1), vec("10110110"));
    return stream.bytes();
}

/// Hand-worked stream H5 a: F = 2, nothing ever changes, 18 cycles, so that V_t
/// is min(t, 15).
[[nodiscard]] inline Bytes stream_h5a() {
    inputfmt::encoder::Builder stream(2, vec("00"));
    stream.cycle(params(0, 0, 1, 1), vec("00"));
    for (unsigned t = 1; t <= 17; ++t) {
        stream.cycle(params(0, 0, 0, 0), same());
    }
    return stream.bytes();
}

/// Two streams about 2.1 on the synchronization of the mask.
/// F = 1, constant input; only M_0 differs, and o_1 is the same in both.
///
/// @param[in] m0 M_0.
/// @return an input of fuzz_encoder.
[[nodiscard]] inline Bytes stream_unknown_mask(unsigned m0) {
    inputfmt::encoder::Builder stream(1, vec(m0 != 0 ? "1" : "0"));
    stream.cycle(params(0, 0, 1, 1), vec("0"));
    stream.cycle(params(0, 0, 0, 1), vec("0"));
    return stream.bytes();
}

/// Two streams for the claim of 1.2 on decoding what arrived before the synchronization
/// F = 2: o_2 and o_3 are the same in both, and I_2 is not.
///
/// @param[in] second which of the two.
/// @return an input of fuzz_encoder.
[[nodiscard]] inline Bytes stream_backwards(bool second) {
    inputfmt::encoder::Builder stream(2, vec("00"));
    stream.cycle(params(0, 0, 1, 1), vec(second ? "01" : "10"));
    stream.cycle(params(0, 1, 0, 0), vec("11"));
    stream.cycle(params(0, 1, 0, 0), vec(second ? "10" : "01"));
    stream.cycle(params(1, 0, 1, 1), vec("00"));
    return stream.bytes();
}

/// The same with a synchronization before the losses: o_0 is the same in both, three cycles that
/// differ follow, and then o_4 and o_5 are the same in both while I_4 is not.
///
/// @param[in] second which of the two.
/// @return an input of fuzz_encoder.
[[nodiscard]] inline Bytes stream_backwards_after_sync(bool second) {
    inputfmt::encoder::Builder stream(2, vec("00"));
    stream.cycle(params(0, 0, 1, 1), vec("00"));
    stream.cycle(params(0, 1, 0, 0), vec(second ? "01" : "10"));
    stream.cycle(params(0, 1, 0, 0), same()); // M_2 = 0 again
    stream.cycle(params(0, 1, 0, 0), vec("11"));
    stream.cycle(params(0, 1, 0, 0), vec(second ? "10" : "01"));
    stream.cycle(params(1, 0, 1, 1), vec("00"));
    return stream.bytes();
}

/// A stream with rare changes of the input, so that V_t grows large and stays there for a while,
/// with all values of R_t and short runs of cycles with p_t = 1.
///
/// @param[in] length F, 1 to 65535.
/// @param[in] cycles the number of cycles, at most format::max_cycles(length).
/// @param[in] seed any number; it picks the parameters and the changes.
/// @return an input of fuzz_encoder.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a size, a count and a seed
[[nodiscard]] inline Bytes sparse_stream(std::uint32_t length, unsigned cycles,
                                         std::uint32_t seed) {
    inputfmt::encoder::Builder stream(length, fill(seed % 2 == 0 ? 0U : 0x0F0F0F0FU));
    std::uint32_t state = seed;
    const auto next = [&state] {
        state = state * 1664525U + 1013904223U; // a linear congruential generator
        return state >> 8U;
    };
    unsigned robustness = seed % 8U;
    for (unsigned t = 0; t < cycles; ++t) {
        const std::uint32_t pick = next();
        if (pick % 23U == 0) {
            robustness = (pick >> 8U) % 8U;
        }
        const bool start = t <= robustness;
        const auto flag = [&](unsigned shift, unsigned one_in) {
            return (pick >> shift) % one_in == 0 ? 1U : 0U;
        };
        const gen124::Bytes record =
            flag(5, 9) != 0 ? flips({static_cast<std::uint16_t>(next() % std::min(length, 12U))})
                            : same();
        stream.cycle(
            params(robustness, flag(9, 6), start ? 1U : flag(13, 11), start ? 1U : flag(17, 13)),
            record);
    }
    return stream.bytes();
}

} // namespace gen124

#endif // CCSDS124X0B1_MAIN_GEN_STREAMS_HPP
