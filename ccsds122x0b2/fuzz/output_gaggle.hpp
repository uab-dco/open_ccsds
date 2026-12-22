// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_gaggle defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): the bits that the gaggle coder writes for a
// sequence, checked by decoding them with reference_gaggle.hpp, by the selection rules (heuristic
// of table 4-10; optimum with its ties) recomputed here, and by the length. Input format:
// format_gaggle.hpp.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_GAGGLE_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_GAGGLE_HPP

#include <ccsds122x0b2/core/gaggle_coder.hpp>

#include "format_gaggle.hpp"
#include "output_tables.hpp"
#include "reference_gaggle.hpp"
#include "simple_bit_sink.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

/// The number of bits of a gaggle of J mapped values coded with an option, by the layout of
/// figures 4-8 and 4-9, without the identifier and the reference.
///
/// @param[in] deltas the mapped values of the gaggle.
/// @param[in] n N.
/// @param[in] option k, or the uncoded option.
/// @return the bits.
inline std::uint64_t gaggle_bits(const std::vector<std::int64_t> &deltas, unsigned n,
                                 unsigned option) {
    std::uint64_t bits = 0;
    for (const std::int64_t delta : deltas) {
        // cppcheck-suppress useStlAlgorithm
        bits += option == reference122::kUncodedRef
                    ? n
                    : static_cast<std::uint64_t>(delta >> option) + 1U + option;
    }
    return bits;
}

/// Encodes a sequence with the core and checks everything about the result.
///
/// @param[in] in a case that is not Every.
/// @return the coded bits as text.
inline std::string check_sequence(const inputfmt::gaggle::Input &in) {
    const auto count = static_cast<std::uint32_t>(in.values.size());
    const auto accessor = [&in](std::uint32_t m) { return in.values[m]; };
    SimpleBitSink sink;
    if (in.n == 1) {
        ccsds122::encode_single_bits(count, accessor, sink);
        std::string expected;
        for (const std::int32_t v : in.values) {
            // cppcheck-suppress useStlAlgorithm
            expected.push_back((v & 1) != 0 ? '1' : '0');
        }
        require(sink.text() == expected);
        return expected;
    }
    ccsds122::DifferenceParams params;
    params.n = in.n;
    params.xmin = inputfmt::gaggle::smallest(in);
    params.xmax = inputfmt::gaggle::largest(in);
    params.optimum = in.optimum;
    ccsds122::encode_differences(count, params, accessor, sink);
    const std::string bits = sink.text();
    require(sink.bit_count() == bits.size() && !sink.full());

    const reference122::Decoded decoded =
        reference122::decode_differences(bits, 0, count, in.n, params.xmin, params.xmax);
    require(decoded.ok && decoded.used == bits.size());
    require(decoded.values.size() == in.values.size());
    for (std::size_t i = 0; i < in.values.size(); ++i) {
        require(decoded.values[i] == in.values[i]);
    }
    // The mapped values are those of equation 19, and the options those of the rules.
    require(decoded.deltas.size() + 1 == in.values.size());
    std::size_t at = 0;
    bool first = true;
    for (const unsigned option : decoded.options) {
        const std::size_t j = std::min<std::size_t>(first ? 15 : 16, decoded.deltas.size() - at);
        std::vector<std::int64_t> deltas;
        std::int64_t sum = 0;
        for (std::size_t i = at; i < at + j; ++i) {
            const std::int64_t expected =
                reference122::mapped(in.values[i], in.values[i + 1], params.xmin, params.xmax);
            require(decoded.deltas[i] == expected);
            deltas.push_back(expected);
            sum += expected;
        }
        unsigned wanted = reference122::kUncodedRef;
        if (j > 0 && !in.optimum) {
            wanted = literal_heuristic(static_cast<unsigned>(j), in.n,
                                       static_cast<unsigned long long>(sum));
        } else if (j > 0) {
            // The fewest bits; a tie goes to the uncoded option and then to the smallest k.
            std::uint64_t best = gaggle_bits(deltas, in.n, reference122::kUncodedRef);
            const std::size_t column = in.n == 2 ? 0 : (in.n <= 4 ? 1 : (in.n <= 8 ? 2 : 3));
            for (unsigned k = 0; k < 9; ++k) {
                if (literal122::kTable49[k][column] != "-" && gaggle_bits(deltas, in.n, k) < best) {
                    best = gaggle_bits(deltas, in.n, k);
                    wanted = k;
                }
            }
        }
        require(option == wanted);
        at += j;
        first = false;
    }
    require(at == decoded.deltas.size());
    return bits;
}

/// Every sequence of a few values over a small range, the lengths around the gaggle size, and
/// pseudo-random sequences for every N.
inline void check_everything_gaggle() {
    inputfmt::gaggle::Input in;
    for (const bool is_signed : {false, true}) {
        for (const bool optimum : {false, true}) {
            for (unsigned n = 1; n <= 3; ++n) {
                in.n = n;
                in.is_signed = is_signed;
                in.optimum = optimum;
                const std::int32_t low = inputfmt::gaggle::smallest(in);
                const std::int32_t high = inputfmt::gaggle::largest(in);
                for (std::size_t length = 1; length <= 5; ++length) {
                    in.values.assign(length, low);
                    for (;;) {
                        static_cast<void>(check_sequence(in));
                        std::size_t position = 0;
                        while (position < length && in.values[position] == high) {
                            in.values[position] = low;
                            ++position;
                        }
                        if (position == length) {
                            break;
                        }
                        ++in.values[position];
                    }
                }
            }
        }
    }
    Seeded seeded(7);
    for (unsigned n = 1; n <= 10; ++n) {
        for (const std::size_t length :
             {1U, 2U, 14U, 15U, 16U, 17U, 18U, 31U, 32U, 33U, 47U, 48U, 100U}) {
            for (unsigned flavor = 0; flavor < 8; ++flavor) {
                in.n = n;
                in.is_signed = (flavor & 1U) != 0U;
                in.optimum = (flavor & 2U) != 0U;
                const std::int32_t low = inputfmt::gaggle::smallest(in);
                const auto range =
                    static_cast<std::uint64_t>(inputfmt::gaggle::largest(in) - low + 1);
                in.values.clear();
                std::int64_t walk = static_cast<std::int64_t>(range / 2);
                for (std::size_t i = 0; i < length; ++i) {
                    // Flavors: random; a slow walk (small differences); extremes only.
                    if ((flavor & 4U) != 0U) {
                        walk = std::clamp<std::int64_t>(
                            walk + static_cast<std::int64_t>(seeded.next() % 5) - 2, 0,
                            static_cast<std::int64_t>(range) - 1);
                    } else {
                        walk = static_cast<std::int64_t>(seeded.next() % range);
                    }
                    in.values.push_back(low + static_cast<std::int32_t>(walk));
                }
                static_cast<void>(check_sequence(in));
            }
        }
    }
}

/// @param[in] input the bytes of a case of fuzz_gaggle.
/// @return the output of the case: the coded bits.
inline std::string gaggle_output(std::span<const std::uint8_t> input) {
    const inputfmt::gaggle::Input in = inputfmt::gaggle::parse(input);
    if (in.every) {
        check_everything_gaggle();
        return "all sequences consistent\n";
    }
    return check_sequence(in) + "\n";
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_GAGGLE_HPP
