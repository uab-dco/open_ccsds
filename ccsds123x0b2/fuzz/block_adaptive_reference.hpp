// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// A deliberately simple model of the encoder, written from the text of CCSDS 121.0-B-2 and from
// 5.4.3.4 of CCSDS 123.0-B-2, to compare the library with. It takes the whole sequence at once,
// builds every candidate coded data set as a string of '0' and '1' characters, and has table 5-1
// of 121.0-B-2 written out as strings. It shares no code with the library. Test code, not
// library code: the STL is used freely.
#ifndef CCSDS123X0B2_FUZZ_BLOCK_ADAPTIVE_REFERENCE_HPP
#define CCSDS123X0B2_FUZZ_BLOCK_ADAPTIVE_REFERENCE_HPP

#include "test_text.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace reference_block_adaptive {

using testing123::String;

/// One column of table 5-1.
struct Column {
    String zero_block;
    String second_extension;
    std::vector<String> splits; ///< FS first, then k = 1, 2, ...
    String no_compression;
};

/// @param[in] n 2 to 32.
/// @param[in] restricted the Restricted set of code options.
/// @return the column of table 5-1 that applies.
[[nodiscard]] inline Column column(unsigned n, bool restricted) {
    if (restricted && n <= 2) {
        return {"00", "01", {}, "1"};
    }
    if (restricted && n <= 4) {
        return {"000", "001", {"01", "10"}, "11"};
    }
    if (n <= 8) {
        return {"0000", "0001", {"001", "010", "011", "100", "101", "110"}, "111"};
    }
    if (n <= 16) {
        return {"00000",
                "00001",
                {"0001", "0010", "0011", "0100", "0101", "0110", "0111", "1000", "1001", "1010",
                 "1011", "1100", "1101", "1110"},
                "1111"};
    }
    return {"000000",
            "000001",
            {"00001", "00010", "00011", "00100", "00101", "00110", "00111", "01000",
             "01001", "01010", "01011", "01100", "01101", "01110", "01111", "10000",
             "10001", "10010", "10011", "10100", "10101", "10110", "10111", "11000",
             "11001", "11010", "11011", "11100", "11101", "11110"},
            "11111"};
}

/// @param[in] value an unsigned integer.
/// @param[in] width bits.
/// @return its binary form, most significant bit first (121 1.5).
[[nodiscard]] inline String binary(std::uint64_t value, unsigned width) {
    String bits;
    for (unsigned i = width; i > 0; --i) {
        bits += ((value >> (i - 1)) & 1U) != 0 ? '1' : '0';
    }
    return bits;
}

/// @param[in] m a number.
/// @return the Fundamental Sequence codeword of table 3-1: m zeros and a one.
[[nodiscard]] inline String fundamental(std::uint64_t m) {
    return String(static_cast<std::size_t>(m), '0') + "1";
}

/// @param[in] count 1 to 63, or the length of a run that ends its segment.
/// @param[in] rest_of_segment whether the run is the remainder of its segment.
/// @return the codeword of table 3-2.
[[nodiscard]] inline String zero_codeword(std::size_t count, bool rest_of_segment) {
    if (rest_of_segment && count >= 5) {
        return "00001";
    }
    return count <= 4 ? fundamental(count - 1) : fundamental(count);
}

/// The coded data set of a block that is not all zeros: the shortest candidate, the first one in
/// the order of preference of 121 3.6.2. Candidates longer than the uncompressed one by far are
/// not built, since their strings could be astronomically long.
///
/// @param[in] block J samples.
/// @param[in] n the resolution.
/// @param[in] table the column of table 5-1.
/// @return the bits.
[[nodiscard]] inline String coded_block(const std::vector<std::uint32_t> &block, unsigned n,
                                        const Column &table) {
    String uncompressed = table.no_compression;
    for (const std::uint32_t sample : block) {
        uncompressed += binary(sample, n);
    }
    const std::uint64_t cap = uncompressed.size() + 8;
    std::vector<String> candidates = {uncompressed};

    std::optional<String> second = table.second_extension;
    for (std::size_t i = 0; i < block.size() && second; i += 2) {
        const std::uint64_t sum = std::uint64_t{block[i]} + block[i + 1];
        if (sum > 100000 || sum * (sum + 1) / 2 + block[i + 1] > cap) {
            second.reset();
        } else {
            *second += fundamental(sum * (sum + 1) / 2 + block[i + 1]);
        }
    }
    if (second) {
        candidates.push_back(*second);
    }

    for (std::size_t k = 0; k < table.splits.size(); ++k) {
        std::optional<String> coded = table.splits[k];
        String low;
        for (const std::uint32_t sample : block) {
            const std::uint64_t high = std::uint64_t{sample} >> k;
            if (high > cap || !coded || coded->size() > cap) {
                coded.reset();
                break;
            }
            *coded += fundamental(high);
            low += binary(sample, static_cast<unsigned>(k));
        }
        if (coded) {
            candidates.push_back(*coded + low);
        }
    }

    return *std::min_element(candidates.begin(), candidates.end(),
                             [](const String &a, const String &b) { return a.size() < b.size(); });
}

/// @param[in] samples the entropy coder input sequence, every value below 2^n.
/// @param[in] n 2 to 32.
/// @param[in] j 8, 16, 32 or 64.
/// @param[in] r 1 to 4096.
/// @param[in] restricted the Restricted set of code options.
/// @return the coded data, one character per bit.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): named after the standard's symbols
[[nodiscard]] inline String encode(std::vector<std::uint32_t> samples, unsigned n, unsigned j,
                                   unsigned r, bool restricted) {
    while (samples.size() % j != 0) {
        samples.push_back(0); // 123 5.4.3.4.2.7
    }
    const std::size_t blocks = samples.size() / j;
    const Column table = column(n, restricted);
    const auto all_zeros = [&](std::size_t b) {
        for (std::size_t i = b * j; i < (b + 1) * j; ++i) {
            if (samples[i] != 0) {
                return false;
            }
        }
        return true;
    };
    String out;
    for (std::size_t interval = 0; interval < blocks; interval += r) {
        const std::size_t interval_end = std::min(blocks, interval + r);
        for (std::size_t segment = interval; segment < interval_end; segment += 64) {
            const std::size_t segment_end = std::min(interval_end, segment + 64);
            std::size_t b = segment;
            while (b < segment_end) {
                if (all_zeros(b)) {
                    std::size_t end = b;
                    while (end < segment_end && all_zeros(end)) {
                        ++end;
                    }
                    out += table.zero_block + zero_codeword(end - b, end == segment_end);
                    b = end;
                } else {
                    const auto first = samples.begin() + static_cast<std::ptrdiff_t>(b * j);
                    out += coded_block({first, first + static_cast<std::ptrdiff_t>(j)}, n, table);
                    ++b;
                }
            }
        }
    }
    return out;
}

} // namespace reference_block_adaptive

#endif // CCSDS123X0B2_FUZZ_BLOCK_ADAPTIVE_REFERENCE_HPP
