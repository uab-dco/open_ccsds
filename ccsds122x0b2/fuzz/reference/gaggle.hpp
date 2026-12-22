// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.0-B-2: the coding of the quantized DC coefficients (4.3.2) and of
// the AC bit depths of the blocks (4.4 c), which share one procedure: the first value is a
// reference sample, the others are coded as mapped differences in gaggles of 16 values, each
// gaggle with its code option (a Rice-like code with parameter k, or uncoded).
#ifndef CCSDS122X0B2_FUZZ_REFMODEL_GAGGLE_HPP
#define CCSDS122X0B2_FUZZ_REFMODEL_GAGGLE_HPP

#include "bits.hpp"
#include "reading_switches.hpp"
#include "tables.hpp"

#include <algorithm>
#include <vector>

namespace testing122::reference {

/// Equation 19: maps the difference between a value and the previous one to a non-negative
/// integer.
///
/// @param[in] value the value c'_m.
/// @param[in] previous the previous value c'_(m-1).
/// @param[in] xmin the smallest allowed value.
/// @param[in] xmax the largest allowed value.
/// @return the mapped value delta_m.
inline Int map_difference(Int value, Int previous, Int xmin, Int xmax) {
    const Int diff = value - previous;                            // equation 18
    const Int theta = std::min(previous - xmin, xmax - previous); // below equation 19
    if (0 <= diff && diff <= theta) {
        return 2 * diff;
    }
    if (-theta <= diff && diff < 0) {
        return 2 * absolute(diff) - 1;
    }
    return theta + absolute(diff);
}

/// 4.3.2.9: the length of the codeword of a mapped value with parameter k, a first part of z zeros
/// and a one, with z = floor(delta / 2^k), then k bits.
///
/// @param[in] delta the mapped value.
/// @param[in] k the code parameter.
/// @return the number of bits.
inline Int rice_length(Int delta, int k) { return floor_div(delta, pow2(k)) + 1 + k; }

/// Table 4-10: the code option chosen by the heuristic of 4.3.2.11 b, rule by rule in the order of
/// the table. J is the number of mapped values in the gaggle (15 in the first
/// gaggle, 16, or fewer in the last), and Delta their sum; the reference sample is not counted.
///
/// @param[in] j the number J of mapped values in the gaggle.
/// @param[in] sum the sum Delta of the mapped values (equation 20).
/// @param[in] n the number of bits N.
/// @return the code parameter k, or -1 for the uncoded option.
inline int heuristic_option(Int j, Int sum, int n) {
    if (64 * sum >= 23 * j * pow2(n)) {
        return -1;
    }
    if (207 * j > 128 * sum) {
        return 0;
    }
    if (j * pow2(n + 5) <= 128 * sum + 49 * j) {
        return n - 2;
    }
    for (int k = n - 2; k >= 0; --k) {
        if (j * pow2(k + 7) <= 128 * sum + 49 * j) {
            return k;
        }
    }
    fail("heuristic_option: no k satisfies the last rule");
}

/// 4.3.2.11 a, 4.3.2.13: the code option that minimizes the number of encoded bits of the gaggle;
/// the uncoded option when it is among the best, else the smallest code parameter. The code
/// parameters considered are k = 0 to N - 2 (the heuristic never uses more; for k >= N - 1 a
/// codeword is never shorter than the N bits of the uncoded option, so the choice is the same;
/// table 4-9 lists k = 2 for N = 3 and k up to 8 for N = 10, which changes
/// nothing).
///
/// @param[in] mapped the mapped values of the gaggle.
/// @param[in] n the number of bits N.
/// @return the code parameter k, or -1 for the uncoded option.
inline int optimum_option(const std::vector<Int> &mapped, int n) {
    Int best = static_cast<Int>(mapped.size()) * n; // uncoded
    int best_k = -1;
    for (int k = 0; k <= n - 2; ++k) {
        Int cost = 0;
        for (const Int d : mapped) {
            cost += rice_length(d, k);
        }
        if (cost < best) { // strictly smaller: a tie keeps the uncoded option, then the smaller k
            best = cost;
            best_k = k;
        }
    }
    return best_k;
}

/// What is coded by the procedure of 4.3.2.
struct GaggleInput {
    std::vector<Int> values;      ///< c'_0 to c'_(S-1), or BitDepthAC_Block_0 to _(S-1)
    int n = 2;                    ///< the number of bits N of every value (2 to 10)
    Int xmin = 0;                 ///< smallest allowed value
    Int xmax = 0;                 ///< largest allowed value
    bool signed_reference = true; ///< the reference sample is two's complement (DC) or unsigned
    bool optimum = true;          ///< optimum (true) or heuristic (false) code option selection
};

/// 4.3.2.3 to 4.3.2.10: the coded values. Gaggle 0 holds the reference sample and up to 15
/// differences, the others up to 16. Each gaggle is: the code option identifier (table 4-9), the
/// reference sample (gaggle 0, N bits), then for the uncoded option the N-bit mapped values, else
/// the first parts of all the values (z zeros and a one) followed by the second parts (the k least
/// significant bits).
///
/// @param[in] in what to code, at least one value.
/// @param[in] switches the reading switches; gaggle_without_differences is used.
/// @return the bits.
inline Bits encode_gaggles(const GaggleInput &in, const ReadingSwitches &switches) {
    if (in.values.empty() || in.n < 2 || in.n > 10) {
        fail("encode_gaggles: need values and 2 <= N <= 10");
    }
    std::vector<Int> mapped; // delta_1 to delta_(S-1)
    for (Size m = 1; m < in.values.size(); ++m) {
        mapped.push_back(map_difference(in.values[m], in.values[m - 1], in.xmin, in.xmax));
    }
    Bits out;
    Size next = 0; // index in mapped of the first value of the gaggle
    bool first = true;
    while (first || next < mapped.size()) {
        const Size count = std::min<Size>(first ? 15U : 16U, mapped.size() - next);
        if (first && count == 0 && !switches.gaggle_without_differences) {
            out += in.signed_reference ? twos_bits(in.values[0], in.n)
                                       : unsigned_bits(in.values[0], in.n);
            break;
        }
        const std::vector<Int> gaggle(mapped.begin() + static_cast<std::ptrdiff_t>(next),
                                      mapped.begin() + static_cast<std::ptrdiff_t>(next + count));
        Int sum = 0;
        for (const Int d : gaggle) {
            sum += d;
        }
        const int k = in.optimum ? optimum_option(gaggle, in.n)
                                 : heuristic_option(static_cast<Int>(count), sum, in.n);
        out += code_option_id(in.n, k);
        if (first) {
            out += in.signed_reference ? twos_bits(in.values[0], in.n)
                                       : unsigned_bits(in.values[0], in.n);
        }
        if (k < 0) {
            for (const Int d : gaggle) {
                out += unsigned_bits(d, in.n);
            }
        } else {
            for (const Int d : gaggle) { // first parts
                out += Bits(to_size(floor_div(d, pow2(k))), '0');
                out += '1';
            }
            for (const Int d : gaggle) { // second parts
                out += k == 0 ? Bits() : unsigned_bits(d % pow2(k), k);
            }
        }
        next += count;
        first = false;
    }
    return out;
}

} // namespace testing122::reference

#endif // CCSDS122X0B2_FUZZ_REFMODEL_GAGGLE_HPP
