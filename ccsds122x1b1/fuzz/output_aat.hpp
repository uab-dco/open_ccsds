// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output of fuzz_aat for an input, computed with the core (`aat_output`) and with the bignum
// and the definitions of the text (`aat_reference_output`), and the properties of the bounds. See
// output_wide.hpp. Test code, not library code.
//
//   one line "nz=.. ntz=.. psi=.. mode"; in the derived mode "q" and "v" lines with the matrix and
//   the vector that equations Q = [2^(D-U+Psi) Q'], V = [2^U V'] give ("refused" when an element
//   leaves the range of 4.6.3.2.3); then, for each vector X, "y [..]" with the NTZ outputs of
//   equation 86 (with the samples upshifted by U in the derived mode) or "y does not fit" when an
//   output leaves `int64_t`, and in the derived mode also "down [..]" with [2^-D y].
// Test code: plain loops read more clearly than the algorithms that cppcheck suggests.
// cppcheck-suppress-file useStlAlgorithm
#ifndef CCSDS122X1B1_FUZZ_OUTPUT_AAT_HPP
#define CCSDS122X1B1_FUZZ_OUTPUT_AAT_HPP

#include <ccsds122x1b1/core/aat.hpp>
#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/shift_stage.hpp>

#include "format_aat.hpp"
#include "output_pairwise.hpp"
#include "output_rounding.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing122x1 {

/// The matrix and the vector that the affine operation uses, with the samples it receives.
struct AatPrepared {
    bool refused = false;
    std::vector<std::int32_t> q;
    std::vector<std::int32_t> v;
    std::vector<std::vector<std::int32_t>> x; ///< upshifted samples, one vector per entry
    std::string header;
};

/// @param[in] value any value.
/// @return whether it is in -2^31 to 2^31 - 1.
[[nodiscard]] inline bool in_element_range(const BigInt &value) { return value.fits_signed(32); }

/// @param[in] in the input.
/// @return the matrix, the vector and the samples as the operation takes them.
[[nodiscard]] inline AatPrepared aat_prepare(const inputfmt::aat::Input &in) {
    AatPrepared out;
    out.header = "nz=" + std::to_string(in.bands) + " ntz=" + std::to_string(in.outputs) +
                 " psi=" + std::to_string(in.psi) + (in.derived ? " derived" : " plain") + "\n";
    if (!in.derived) {
        for (const std::int64_t value : in.matrix) {
            out.q.push_back(static_cast<std::int32_t>(value));
        }
        for (const std::int64_t value : in.offsets) {
            out.v.push_back(static_cast<std::int32_t>(value));
        }
        for (const std::vector<std::int64_t> &x : in.vectors) {
            out.x.emplace_back(x.begin(), x.end());
        }
        return out;
    }
    // Q = [2^(D-U+Psi) Q'] with Q' = numerator / 2^8, V = [2^U V'] with V' = numerator / 2^8.
    const auto derive = [&](std::int64_t numerator, int exponent) {
        const BigInt value = BigInt::from_int64(numerator);
        // 2^exponent * numerator / 2^8
        return exponent >= 8 ? value.shifted_left(static_cast<unsigned>(exponent - 8))
                             : reference_tie_zero_shift(value, static_cast<unsigned>(8 - exponent));
    };
    const int q_exponent =
        static_cast<int>(in.downshift) - static_cast<int>(in.upshift) + static_cast<int>(in.psi);
    for (const std::int64_t numerator : in.matrix) {
        const BigInt value = derive(numerator, q_exponent);
        out.refused = out.refused || !in_element_range(value);
        std::int64_t small = 0;
        out.q.push_back(value.to_int64(small) ? static_cast<std::int32_t>(small) : 0);
    }
    for (const std::int64_t numerator : in.offsets) {
        const BigInt value = derive(numerator, static_cast<int>(in.upshift));
        out.refused = out.refused || !in_element_range(value);
        std::int64_t small = 0;
        out.v.push_back(value.to_int64(small) ? static_cast<std::int32_t>(small) : 0);
    }
    for (const std::vector<std::int64_t> &x : in.vectors) {
        std::vector<std::int32_t> up;
        for (const std::int64_t sample : x) {
            const std::int64_t shifted = sample * testing122x1::pow2_i64(in.upshift);
            out.refused = out.refused || shifted < -testing122x1::pow2_i64(31) ||
                          shifted >= testing122x1::pow2_i64(31);
            up.push_back(static_cast<std::int32_t>(out.refused ? 0 : shifted));
        }
        out.x.push_back(up);
    }
    return out;
}

/// Equation 86 over the bignum.
///
/// @param[in] p the matrix, the vector and the samples.
/// @param[in] in the input.
/// @param[in] vector the index of the vector X.
/// @return the NTZ values y_j, exact.
[[nodiscard]] inline std::vector<BigInt>
aat_exact(const AatPrepared &p, const inputfmt::aat::Input &in, std::size_t vector) {
    std::vector<BigInt> y;
    for (std::size_t j = 0; j < in.outputs; ++j) {
        BigInt sum;
        for (std::size_t i = 0; i < in.bands; ++i) {
            const BigInt product =
                BigInt::from_int64(p.q[(j * in.bands) + i]) *
                (BigInt::from_int64(p.x[vector][i]) + BigInt::from_int64(p.v[i]));
            sum = sum + reference_tie_zero_shift(product, in.psi);
        }
        y.push_back(sum);
    }
    return y;
}

/// @param[in] y the exact outputs.
/// @return whether all fit `int64_t`.
[[nodiscard]] inline bool all_fit(const std::vector<BigInt> &y) {
    for (const BigInt &value : y) {
        if (!value.fits_signed(64)) {
            return false;
        }
    }
    return true;
}

/// @param[in] values big integers.
/// @return "[v0 v1 ...]".
[[nodiscard]] inline std::string big_list(const std::vector<BigInt> &values) {
    std::string out = "[";
    for (std::size_t i = 0; i < values.size(); ++i) {
        out += (i == 0 ? "" : " ") + values[i].to_string();
    }
    return out + "]";
}

/// @param[in] p the prepared operation.
/// @param[in] in the input.
/// @param[in] y the outputs of one vector.
/// @return the text of the downshift of the outputs (derived mode).
[[nodiscard]] inline std::string down_text(const inputfmt::aat::Input &in,
                                           const std::vector<BigInt> &y) {
    std::vector<BigInt> down;
    for (const BigInt &value : y) {
        down.push_back(reference_tie_zero_shift(value, in.downshift));
    }
    return "down " + big_list(down) + "\n";
}

/// @param[in] p the prepared operation.
/// @return the lines "q [..]" and "v [..]".
[[nodiscard]] inline std::string matrix_text(const AatPrepared &p) {
    if (p.refused) {
        return "refused\n";
    }
    std::vector<std::int64_t> q(p.q.begin(), p.q.end());
    std::vector<std::int64_t> v(p.v.begin(), p.v.end());
    return "q " + list_text(q) + "\nv " + list_text(v) + "\n";
}

/// @param[in] data an input of fuzz_aat.
/// @return the output, computed by the core.
[[nodiscard]] inline std::string aat_output(std::span<const std::uint8_t> data) {
    using namespace ccsds122x1;
    const inputfmt::aat::Input in = inputfmt::aat::parse(data);
    const AatPrepared p = aat_prepare(in);
    std::string text = p.header + (in.derived ? matrix_text(p) : std::string());
    if (p.refused) {
        return text;
    }
    for (std::size_t k = 0; k < p.x.size(); ++k) {
        if (!all_fit(aat_exact(p, in, k))) { // a contract of the core: the outputs fit int64_t
            text += "y does not fit\n";
            continue;
        }
        std::vector<std::int64_t> y(in.outputs);
        aat_apply(ArrayView<const std::int32_t>(p.q.data(), p.q.size()),
                  ArrayView<const std::int32_t>(p.v.data(), p.v.size()),
                  ArrayView<const std::int32_t>(p.x[k].data(), p.x[k].size()), in.psi,
                  ArrayView<std::int64_t>(y.data(), y.size()));
        text += "y " + list_text(y) + "\n";
        if (in.derived) {
            std::vector<std::int64_t> down;
            for (const std::int64_t value : y) {
                down.push_back(ccsds122x1::round_tie_zero_shift(value, in.downshift));
            }
            text += "down " + list_text(down) + "\n";
        }
    }
    return text;
}

/// @param[in] data an input of fuzz_aat.
/// @return the output, computed with the bignum.
[[nodiscard]] inline std::string aat_reference_output(std::span<const std::uint8_t> data) {
    const inputfmt::aat::Input in = inputfmt::aat::parse(data);
    const AatPrepared p = aat_prepare(in);
    std::string text = p.header + (in.derived ? matrix_text(p) : std::string());
    if (p.refused) {
        return text;
    }
    for (std::size_t k = 0; k < p.x.size(); ++k) {
        const std::vector<BigInt> y = aat_exact(p, in, k);
        if (!all_fit(y)) {
            text += "y does not fit\n";
            continue;
        }
        text += "y " + big_list(y) + "\n";
        if (in.derived) {
            text += down_text(in, y);
        }
    }
    return text;
}

} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_OUTPUT_AAT_HPP
