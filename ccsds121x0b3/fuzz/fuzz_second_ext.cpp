// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the transformation of a pair of preprocessed samples of the second-extension option
// (3.4.1) and its inverse (Green Book 5.4). Input format: format_second_ext.hpp.
//
// Properties:
//   - gamma_of_pair is the equation of 3.4.1, exactly when the sum of the pair is below 2^32, and
//     saturated (and then at least 2^63) otherwise;
//   - pair_of_gamma inverts it for every pair that gamma_of_pair does not saturate, and the beta
//     and ms it reports are the row of the Green Book table for that gamma: the printed rows, and
//     the rows made by the rule of the Green Book up to a large gamma, agree with it;
//   - gamma is injective: no two pairs of n bits, n up to 6, have the same value;
//   - a codeword value whose inverse pair does not fit in n bits is told so by the output.
//
// @req 3.4.1
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds121x0b3/core/second_extension.hpp>
#include <devtool/fuzz.hpp>

#include "format_second_ext.hpp"
#include "literal_primitives.hpp"
#include "output_second_ext.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace {

using testing121::require;

/// The equation of 3.4.1 with explicit division.
///
/// @param[in] first d1, 0 to 2^32 - 1.
/// @param[in] second d2, 0 to 2^32 - 1.
/// @return gamma as a long double (exact up to 2^64), to compare in the saturated range.
long double literal_gamma(std::uint32_t first, std::uint32_t second) {
    const long double sum = static_cast<long double>(first) + static_cast<long double>(second);
    return sum * (sum + 1.0L) / 2.0L + static_cast<long double>(second);
}

/// Checks one pair.
///
/// @param[in] first d1.
/// @param[in] second d2.
void check_pair(std::uint32_t first, std::uint32_t second) {
    const std::uint64_t gamma = ccsds121::gamma_of_pair(first, second);
    const std::uint64_t sum = std::uint64_t{first} + second;
    if (sum < (std::uint64_t{1} << 32U)) {
        require(gamma != ccsds121::kGammaSaturated);
        require(static_cast<long double>(gamma) == literal_gamma(first, second));
        const ccsds121::GammaDecoding pair = ccsds121::pair_of_gamma(gamma);
        require(pair.first == first && pair.second == second);
        require(pair.beta == sum && pair.ms == sum * (sum + 1U) / 2U);
    } else {
        require(gamma == ccsds121::kGammaSaturated);
        require(literal_gamma(first, second) >= 9223372036854775808.0L); // 2^63
    }
}

/// Checks the inverse for every gamma up to a limit against the rows of the Green Book table.
///
/// @param[in] largest the last gamma to check.
void check_rows(std::uint64_t largest) {
    const std::vector<literal121::GammaRow> rows = literal121::gamma_rows(largest);
    for (std::size_t i = 0; i < literal121::kGammaRowsPrinted.size(); ++i) {
        const literal121::GammaRow &printed = literal121::kGammaRowsPrinted[i];
        require(rows[i].first == printed.first && rows[i].last == printed.last &&
                rows[i].beta == printed.beta && rows[i].ms == printed.ms);
    }
    for (const literal121::GammaRow &row : rows) {
        for (std::uint64_t gamma = row.first; gamma <= row.last && gamma <= largest; ++gamma) {
            const ccsds121::GammaDecoding pair = ccsds121::pair_of_gamma(gamma);
            require(pair.beta == row.beta && pair.ms == row.ms);
            require(std::uint64_t{pair.second} == gamma - row.ms &&
                    std::uint64_t{pair.first} == row.beta - (gamma - row.ms));
            require(ccsds121::gamma_of_pair(pair.first, pair.second) == gamma);
        }
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    namespace format = inputfmt::second_ext;
    const std::span<const std::uint8_t> input(data, size);
    const format::Input in = format::parse(input);
    const std::string output = testing121::second_ext_output(input);
    if (in.mode == format::Mode::Pair) {
        check_pair(in.first, in.second);
        require(output.starts_with("gamma "));
    } else if (in.mode == format::Mode::Inverse) {
        const ccsds121::GammaDecoding pair = ccsds121::pair_of_gamma(in.gamma);
        require(pair.ms == pair.beta * (pair.beta + 1U) / 2U && pair.ms <= in.gamma &&
                in.gamma < pair.ms + pair.beta + 1U);
        require(std::uint64_t{pair.first} + pair.second == pair.beta);
        require(std::uint64_t{pair.second} == in.gamma - pair.ms);
        require(ccsds121::gamma_of_pair(pair.first, pair.second) == in.gamma);
    } else {
        for (std::uint32_t n = 1; n <= 6U; ++n) {
            std::vector<bool> seen(std::size_t{1} << (2U * n + 1U), false);
            const std::uint32_t range = std::uint32_t{1} << n;
            for (std::uint32_t first = 0; first < range; ++first) {
                for (std::uint32_t second = 0; second < range; ++second) {
                    check_pair(first, second);
                    const std::uint64_t gamma = ccsds121::gamma_of_pair(first, second);
                    require(gamma < seen.size() && !seen[gamma]);
                    seen[gamma] = true;
                }
            }
        }
        check_rows(5000U);
        const std::uint32_t top = 0xFFFFFFFFU;
        for (const std::uint32_t a : {0U, 1U, 0x7FFFFFFFU, 0x80000000U, top - 1U, top}) {
            for (const std::uint32_t b : {0U, 1U, 0x7FFFFFFFU, 0x80000000U, top - 1U, top}) {
                check_pair(a, b);
            }
        }
        // The last codeword value that the inverse accepts: beta = 2^32 - 1 with the whole of it
        // in delta_(2j), that is the pair (0, 2^32 - 1).
        const ccsds121::GammaDecoding last = ccsds121::pair_of_gamma(ccsds121::kMaxGammaInverse);
        require(last.first == 0U && last.second == top);
    }
    return 0;
}
