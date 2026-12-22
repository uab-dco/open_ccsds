// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Reference model of the sample-adaptive entropy encoder, written to follow the text of
// 5.4.2 and 5.4.3.2 as printed and nothing else. It shares no code with the core: it has its
// own parameter record, computes in 128 bits, makes every codeword as a string of the characters
// '0' and '1', and codes the image one band at a time before it puts the codewords together with
// the loop nests of 5.4.2. Deliberately slow and simple. Test code, not library code: the STL is
// used freely.
#ifndef CCSDS123X0B2_FUZZ_SAMPLE_ADAPTIVE_REFERENCE_HPP
#define CCSDS123X0B2_FUZZ_SAMPLE_ADAPTIVE_REFERENCE_HPP

#include "test_text.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace reference123::sample_adaptive {

using testing123::String;

__extension__ using Wide = unsigned __int128;

/// Everything the model needs to know, with the names of the standard.
struct Params {
    std::uint64_t nx = 1;
    std::uint64_t ny = 1;
    std::uint64_t nz = 1;
    unsigned d = 16;                      ///< D
    unsigned u_max = 18;                  ///< Umax
    unsigned gamma0 = 1;                  ///< gamma0
    unsigned gamma_star = 6;              ///< gamma*
    std::vector<unsigned> k_second;       ///< k''z, one per band
    bool band_sequential = false;         ///< BSQ order instead of BI order
    std::uint64_t m = 1;                  ///< M
    bool periodic = false;                ///< periodic error limit updating is used
    unsigned u = 0;                       ///< error limit update period exponent
    bool absolute = false;                ///< absolute error limits are used
    bool absolute_band_dependent = false; ///< a_z instead of A*
    bool relative = false;                ///< relative error limits are used
    bool relative_band_dependent = false; ///< r_z instead of R*
    unsigned d_a = 1;                     ///< DA
    unsigned d_r = 1;                     ///< DR
};

/// @return 2^exponent.
[[nodiscard]] inline Wide two_to(unsigned exponent) { return static_cast<Wide>(1) << exponent; }

/// @return the `width`-bit unsigned binary representation of value, most significant bit first.
[[nodiscard]] inline String binary(std::uint64_t value, unsigned width) {
    String bits;
    for (unsigned i = width; i > 0U; --i) {
        bits.push_back(((value >> (i - 1U)) & 1U) != 0U ? '1' : '0');
    }
    return bits;
}

/// The length-limited GPO2 codeword of 5.4.3.2.2.1.
[[nodiscard]] inline String codeword(std::uint64_t j, unsigned k, unsigned u_max, unsigned d) {
    const std::uint64_t quotient = static_cast<std::uint64_t>(j / two_to(k));
    if (quotient < u_max) {
        // 'zeros', followed by a 'one', followed by the k least significant bits of j
        return String(static_cast<std::size_t>(quotient), '0') + "1" +
               binary(static_cast<std::uint64_t>(j % two_to(k)), k);
    }
    return String(u_max, '0') + binary(j, d);
}

/// The adaptive code selection statistics of one band, 5.4.3.2.3, for t >= 1.
class Statistics {
  public:
    /// The values at t = 1: equations (57) to (59).
    Statistics(unsigned d, unsigned k_second, unsigned gamma0, unsigned gamma_star)
        : d_(d), gamma_star_(gamma_star), gamma_(two_to(gamma0)) {
        const int limit = 30 - static_cast<int>(d);
        const int second = static_cast<int>(k_second);
        k_prime_ =
            static_cast<unsigned>(second <= limit ? second : 2 * second + static_cast<int>(d) - 30);
        sigma_ = ((3 * two_to(k_prime_ + 6U) - 49) * gamma_) / two_to(7);
    }

    /// @return k_z(t), 5.4.3.2.4.3.
    [[nodiscard]] unsigned k() const {
        const Wide right = sigma_ + (49 * gamma_) / two_to(7);
        if (2 * gamma_ > right) {
            return 0U;
        }
        // "the largest positive integer k_z(t) <= D - 2 such that" equation (62) holds
        for (int candidate = static_cast<int>(d_) - 2; candidate >= 1; --candidate) {
            if (gamma_ * two_to(static_cast<unsigned>(candidate)) <= right) {
                return static_cast<unsigned>(candidate);
            }
        }
        return 0U; // there is no positive integer <= D - 2 when D = 2
    }

    /// From t - 1 to t, with delta = delta_z(t - 1): equations (60) and (61).
    void next(std::uint64_t delta) {
        if (gamma_ < two_to(gamma_star_) - 1) {
            sigma_ = sigma_ + delta;
            gamma_ = gamma_ + 1;
        } else {
            sigma_ = (sigma_ + delta + 1) / 2;
            gamma_ = (gamma_ + 1) / 2;
        }
    }

    [[nodiscard]] std::uint64_t sigma() const { return static_cast<std::uint64_t>(sigma_); }
    [[nodiscard]] std::uint64_t gamma() const { return static_cast<std::uint64_t>(gamma_); }
    [[nodiscard]] unsigned k_prime() const { return k_prime_; }

  private:
    unsigned d_;
    unsigned gamma_star_;
    unsigned k_prime_ = 0;
    Wide gamma_;
    Wide sigma_ = 0;
};

/// The mapped index delta_{z,y,x}.
using Index = std::function<std::uint64_t(std::uint64_t z, std::uint64_t y, std::uint64_t x)>;
/// A periodic error limit value: `absolute` says which kind, z the band (0 for A* or R*), y the
/// first frame of the update period.
using Limit = std::function<std::uint64_t(bool absolute, std::uint64_t z, std::uint64_t y)>;

/// The codewords of the mapped indices of band z, for t = 0 to NX * NY - 1.
[[nodiscard]] inline std::vector<String> band_codewords(const Params &p, std::uint64_t z,
                                                        const Index &delta) {
    std::vector<String> words;
    Statistics statistics(p.d, p.k_second[static_cast<std::size_t>(z)], p.gamma0, p.gamma_star);
    const std::uint64_t samples = p.nx * p.ny;
    for (std::uint64_t t = 0; t < samples; ++t) {
        const std::uint64_t value = delta(z, t / p.nx, t % p.nx);
        if (t == 0U) {
            words.push_back(binary(value, p.d)); // 5.4.3.2.4.2
            continue;
        }
        if (t > 1U) {
            statistics.next(delta(z, (t - 1U) / p.nx, (t - 1U) % p.nx)); // 5.4.3.2.3.4
        }
        words.push_back(codeword(value, statistics.k(), p.u_max, p.d)); // 5.4.3.2.4.3
    }
    return words;
}

/// The periodic error limit values that precede frame y in BI order (5.4.2.2.2), coded as of
/// 5.4.3.2.4.1.
[[nodiscard]] inline String limits_before_frame(const Params &p, std::uint64_t y,
                                                const Limit &limit) {
    String bits;
    if (y % static_cast<std::uint64_t>(two_to(p.u)) != 0U || !p.periodic) {
        return bits;
    }
    if (p.absolute) {
        const std::uint64_t count = p.absolute_band_dependent ? p.nz : 1U;
        for (std::uint64_t z = 0; z < count; ++z) {
            bits += binary(limit(true, z, y), p.d_a);
        }
    }
    if (p.relative) {
        const std::uint64_t count = p.relative_band_dependent ? p.nz : 1U;
        for (std::uint64_t z = 0; z < count; ++z) {
            bits += binary(limit(false, z, y), p.d_r);
        }
    }
    return bits;
}

/// The body of the compressed image, without the fill bits: the entropy coder input sequence of
/// 5.4.2 with every element coded.
[[nodiscard]] inline String body(const Params &p, const Index &delta, const Limit &limit) {
    std::vector<std::vector<String>> words;
    for (std::uint64_t z = 0; z < p.nz; ++z) {
        words.push_back(band_codewords(p, z, delta));
    }
    const auto word = [&p, &words](std::uint64_t z, std::uint64_t y, std::uint64_t x) {
        return words[static_cast<std::size_t>(z)][static_cast<std::size_t>(y * p.nx + x)];
    };
    String bits;
    if (p.band_sequential) { // 5.4.2.3
        for (std::uint64_t z = 0; z < p.nz; ++z) {
            for (std::uint64_t y = 0; y < p.ny; ++y) {
                for (std::uint64_t x = 0; x < p.nx; ++x) {
                    bits += word(z, y, x);
                }
            }
        }
        return bits;
    }
    for (std::uint64_t y = 0; y < p.ny; ++y) { // 5.4.2.2.2
        bits += limits_before_frame(p, y, limit);
        for (std::uint64_t i = 0; i <= (p.nz + p.m - 1U) / p.m - 1U; ++i) {
            for (std::uint64_t x = 0; x < p.nx; ++x) {
                for (std::uint64_t z = i * p.m; z <= std::min((i + 1U) * p.m - 1U, p.nz - 1U);
                     ++z) {
                    bits += word(z, y, x);
                }
            }
        }
    }
    return bits;
}

} // namespace reference123::sample_adaptive

#endif // CCSDS123X0B2_FUZZ_SAMPLE_ADAPTIVE_REFERENCE_HPP
