// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Independent reference model of CCSDS 121.0-B-3: the preprocessor of section 4
// (unit-delay predictor, bypass predictor, prediction error mapper, reference samples), its
// inverse, and the padding of the input to whole blocks. Test code.
#ifndef CCSDS121X0B3_FUZZ_REFERENCE_PREPROCESSOR_HPP
#define CCSDS121X0B3_FUZZ_REFERENCE_PREPROCESSOR_HPP

#include "bits.hpp"
#include "params.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ref121 {

/// 4.4: the prediction error mapper.
///
/// @param[in] xhat the predicted value, within [xmin, xmax].
/// @param[in] x the sample, within [xmin, xmax].
/// @param[in] xmin smallest sample value.
/// @param[in] xmax largest sample value.
/// @return delta, the preprocessed sample.
inline std::uint64_t map_error(std::int64_t xhat, std::int64_t x, std::int64_t xmin,
                               std::int64_t xmax) {
    const std::int64_t theta = std::min(xhat - xmin, xmax - xhat);
    const std::int64_t d = x - xhat; // Delta
    const std::int64_t magnitude = d < 0 ? -d : d;
    if (0 <= d && d <= theta) {
        return static_cast<std::uint64_t>(2 * d);
    }
    if (-theta <= d && d < 0) {
        return static_cast<std::uint64_t>(2 * magnitude - 1);
    }
    // The third case is printed "theta_i + |Delta_i|"; the text layer of the PDF
    // drops the bars, the page rendering shows them. With the bars, the 2^n values of Delta map
    // onto 0 to 2^n - 1 (the self-test checks it for small n).
    return static_cast<std::uint64_t>(theta + magnitude);
}

/// The inverse of the mapper. It is derived from the compressor (1.2 of the Green Book); this is
/// the logic of CCSDS 120.0-G-4, 5.4.
///
/// @param[in] xhat the predicted value.
/// @param[in] delta the preprocessed sample.
/// @param[in] xmin smallest sample value.
/// @param[in] xmax largest sample value.
/// @param[out] x the sample, when the function returns true.
/// @return false when no sample in [xmin, xmax] maps to delta given xhat.
inline bool unmap_error(std::int64_t xhat, std::uint64_t delta, std::int64_t xmin, std::int64_t xmax,
                        std::int64_t &x) {
    const std::int64_t theta = std::min(xhat - xmin, xmax - xhat);
    if (delta > (std::uint64_t{1} << 40U)) {
        return false; // far beyond 2^n - 1, and kept clear of overflow below
    }
    const std::int64_t dl = static_cast<std::int64_t>(delta);
    std::int64_t d = 0;
    if (dl <= 2 * theta) {
        d = (dl % 2 == 0) ? dl / 2 : -(dl + 1) / 2;
    } else if (theta == xhat - xmin) {
        d = dl - theta;
    } else {
        d = theta - dl;
    }
    x = xhat + d;
    return x >= xmin && x <= xmax && map_error(xhat, x, xmin, xmax) == delta;
}

/// One block after the preprocessor, as the entropy coder sees it (figure 2-1, 2.2).
struct PreBlock {
    std::vector<std::uint64_t> delta; ///< J values; delta[0] is 0 when the block has a reference
    bool has_reference = false;       ///< whether x1 is a reference sample (4.2.6)
    std::int64_t reference = 0;       ///< x1 when has_reference
};

/// 5.2.2 and 4.2.6: the reference sample is written uncoded with n bits. The text
/// does not say how a signed reference sample is represented; the model writes the n low bits of
/// its two's complement (the data sense of the CIP is "two's complement" or "positive").
///
/// @param[in] p the parameters.
/// @param[in] value a sample.
/// @return the n bits of the reference field.
inline std::string reference_bits(const Params &p, std::int64_t value) {
    return bits_of(static_cast<std::uint64_t>(value), p.n);
}

/// Sections 4.2 to 4.4.
///
/// @param[in] p valid parameters.
/// @param[in] x the samples, a multiple of J of them, each within [xmin, xmax].
/// @return the blocks of preprocessed samples.
inline std::vector<PreBlock> preprocess(const Params &p, const std::vector<std::int64_t> &x) {
    const std::int64_t xmin = sample_min(p);
    const std::int64_t xmax = sample_max(p);
    const std::size_t blocks = x.size() / p.j;
    std::vector<PreBlock> out(blocks);
    for (std::size_t b = 0; b < blocks; ++b) {
        PreBlock &block = out[b];
        block.delta.assign(p.j, 0U);
        // 4.2.6 and 5.2.2: the first block, and then every r blocks, starts a reference interval
        // and carries a reference sample, when and only when the unit-delay predictor is used.
        block.has_reference = uses_reference(p) && (b % p.r) == 0U;
        for (std::size_t i = 0; i < p.j; ++i) {
            const std::size_t at = b * p.j + i;
            if (i == 0U && block.has_reference) {
                block.reference = x[at];
                block.delta[0] = 0U; // 2.2: the coding of the block proceeds with delta_1 = 0
                continue;
            }
            if (p.pre == Preprocessor::Absent) {
                block.delta[i] = static_cast<std::uint64_t>(x[at]);
            } else if (p.pre == Preprocessor::Bypass) {
                block.delta[i] = map_error(0, x[at], xmin, xmax);
            } else {
                block.delta[i] = map_error(x[at - 1U], x[at], xmin, xmax); // 4.2.5
            }
        }
    }
    return out;
}

/// The inverse of preprocess().
///
/// @param[in] p valid parameters.
/// @param[in] blocks the preprocessed blocks.
/// @param[out] x the samples, when the function returns true.
/// @return false when a value cannot come from any sample.
inline bool postprocess(const Params &p, const std::vector<PreBlock> &blocks,
                        std::vector<std::int64_t> &x) {
    const std::int64_t xmin = sample_min(p);
    const std::int64_t xmax = sample_max(p);
    x.clear();
    for (const PreBlock &block : blocks) {
        for (std::size_t i = 0; i < block.delta.size(); ++i) {
            std::int64_t value = 0;
            if (i == 0U && block.has_reference) {
                value = block.reference;
            } else if (p.pre == Preprocessor::Absent) {
                value = static_cast<std::int64_t>(block.delta[i]);
                if (value < xmin || value > xmax) {
                    return false;
                }
            } else {
                const std::int64_t xhat = p.pre == Preprocessor::Bypass ? 0 : x.back();
                if (!unmap_error(xhat, block.delta[i], xmin, xmax, value)) {
                    return false;
                }
            }
            x.push_back(value);
        }
    }
    return true;
}

/// 2.2 only says that padding "will be minimized when padding samples are chosen
/// so that the corresponding padded preprocessed samples are zero", and where the padded
/// samples go (the end of the data set) is implied, not stated.
/// The reference decoder, like the library, refuses padding that does not preprocess to zero.
///
/// 2.2: when the input is not a multiple of J, padding samples are appended, best chosen so that
/// the padded preprocessed samples are zero. That is a recommendation, not a requirement (it
/// only minimizes the size), and the text does not say which sample does it for each
/// preprocessor; the model repeats the last sample for the unit-delay predictor (Delta = 0) and
/// appends zeros for the bypass predictor (predicted value 0, so Delta = 0) and for the absent
/// preprocessor (delta = x = 0).
///
/// @param[in] p valid parameters.
/// @param[in] x the samples.
/// @return the samples, padded to a multiple of J.
inline std::vector<std::int64_t> pad_samples(const Params &p, std::vector<std::int64_t> x) {
    const std::int64_t filler = (p.pre == Preprocessor::UnitDelay && !x.empty()) ? x.back() : 0;
    while (x.size() % p.j != 0U) {
        x.push_back(filler);
    }
    return x;
}

} // namespace ref121

#endif // CCSDS121X0B3_FUZZ_REFERENCE_PREPROCESSOR_HPP
