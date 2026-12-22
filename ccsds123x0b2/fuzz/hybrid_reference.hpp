// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// A deliberately simple model of the hybrid entropy encoder, written directly from the text of
// CCSDS 123.0-B-2 (5.4.3.3 and annex B): the bits are characters, the active prefixes are strings
// of input symbols, the code tables are maps from such strings, and every "largest ... such that"
// is a search through all candidates. It shares nothing with the library but the transcription of
// the rows of annex B, whose notation it reads on its own. Test code: the STL is used freely.
//
// @req 5.4.3.3 Annex B
#ifndef CCSDS123X0B2_FUZZ_HYBRID_REFERENCE_HPP
#define CCSDS123X0B2_FUZZ_HYBRID_REFERENCE_HPP

#include <ccsds123x0b2/core/hybrid_annex_b.hpp>
#include <ccsds123x0b2/core/symbol.hpp>

#include "test_support.hpp"
#include "test_text.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace reference_hybrid {

using testing123::require;
using testing123::String;

/// @param[in] value an unsigned integer below 2^width.
/// @param[in] width a number of bits, 0 to 64.
/// @return the binary representation of value with that many bits, as characters '0' and '1'.
[[nodiscard]] inline String binary(std::uint64_t value, unsigned width) {
    String text;
    for (unsigned i = 0; i < width; ++i) {
        text.insert(text.begin(), (value & 1U) != 0U ? '1' : '0');
        value >>= 1U;
    }
    require(value == 0U);
    return text;
}

/// A table of annex B: input codeword or active prefix, to output codeword or flush word.
using Map = testing123::StringMap;

/// @param[in] table the rows of a table of annex B.
/// @return the entries that the rows stand for, in the order of the rows.
[[nodiscard]] inline std::vector<std::pair<String, String>>
expand(const ccsds123::internal::annex_b::Table &table) {
    std::vector<std::pair<String, String>> entries;
    for (std::size_t i = 0; i < table.size; ++i) {
        const ccsds123::internal::annex_b::Row &row = table.rows[i];
        for (unsigned r = row.first_run; r <= row.last_run; ++r) {
            String word = binary(row.hex + std::uint64_t{row.step} * r, row.bits);
            if (row.reversed) { // angle brackets
                std::ranges::reverse(word);
            }
            entries.emplace_back(String(r, '0') + row.symbols, word);
        }
    }
    return entries;
}

/// All the tables of annex B as maps.
struct Tables {
    std::array<Map, 16> code;
    std::array<Map, 16> flush;
};

/// @return the tables, built once.
[[nodiscard]] inline const Tables &tables() {
    static const Tables built = [] {
        Tables t;
        for (std::size_t i = 0; i < 16; ++i) {
            for (const auto &[input, output] :
                 expand(ccsds123::internal::annex_b::kCodeTables[i])) {
                require(t.code[i].insert(input, output));
            }
            for (const auto &[prefix, word] :
                 expand(ccsds123::internal::annex_b::kFlushTables[i])) {
                require(t.flush[i].insert(prefix, word));
            }
        }
        return t;
    }();
    return built;
}

/// Table 5-16, typed again from the standard.
inline constexpr std::array<unsigned, 16> kLimit = {12, 10, 8, 6, 6, 4, 4, 4,
                                                    2,  2,  2, 2, 2, 2, 2, 0};
inline constexpr std::array<std::uint64_t, 16> kThreshold = {
    303336, 225404, 166979, 128672, 95597, 69670, 50678, 34898,
    23331,  14935,  9282,   5510,   3195,  1928,  1112,  408};

/// The parameters of the model.
struct Parameters {
    std::uint32_t nx = 1;
    std::uint32_t nz = 1;
    unsigned d = 16;
    unsigned da = 1;
    unsigned dr = 1;
    unsigned umax = 18;
    unsigned gamma_star = 6;
    unsigned gamma0 = 1;
};

/// The model of the encoder. The bits it has produced are in `bits`.
class Encoder {
  public:
    /// @param[in] parameters the parameters.
    /// @param[in] initial the initial high-resolution accumulator value of each band.
    Encoder(const Parameters &parameters, const std::vector<std::uint64_t> &initial)
        : p_(parameters), sigma_(initial),
          gamma_(parameters.nz, std::uint64_t{1} << parameters.gamma0) { // equation (63)
    }

    String bits; ///< the compressed image body so far

    /// @param[in] symbol the next element of the entropy coder input sequence.
    void encode(const ccsds123::Symbol &symbol) {
        // 5.4.3.3.5.1.1
        if (symbol.slot.kind == ccsds123::SlotKind::AbsoluteErrorLimit) {
            bits += binary(symbol.value, p_.da);
            return;
        }
        if (symbol.slot.kind == ccsds123::SlotKind::RelativeErrorLimit) {
            bits += binary(symbol.value, p_.dr);
            return;
        }
        const std::size_t z = symbol.slot.at.z;
        const std::uint64_t t = std::uint64_t{symbol.slot.at.y} * p_.nx + symbol.slot.at.x;
        const std::uint64_t delta = symbol.value;
        if (t == 0U) { // 5.4.3.3.5.1.3
            bits += binary(delta, p_.d);
            return;
        }
        const std::uint64_t full = (std::uint64_t{1} << p_.gamma_star) - 1U;
        if (gamma_[z] == full) { // 5.4.3.3.5.1.2
            bits += sigma_[z] % 2U == 1U ? "1" : "0";
            ++rescale_count;
        }
        require(gamma_[z] <= full);
        if (gamma_[z] < full) { // equations (64) and (65)
            sigma_[z] = sigma_[z] + 4U * delta;
            gamma_[z] = gamma_[z] + 1U;
        } else {
            sigma_[z] = (sigma_[z] + 4U * delta + 1U) / 2U;
            gamma_[z] = (gamma_[z] + 1U) / 2U;
        }
        if (sigma_[z] * 16384U >= kThreshold[0] * gamma_[z]) { // 5.4.3.3.5.1.4
            high_entropy(z, delta);
        } else {
            low_entropy(z, delta);
        }
    }

    /// The compressed image tail without the fill bits (5.4.3.3.5.4).
    void finish() {
        for (std::size_t i = 0; i < 16; ++i) { // 5.4.3.3.5.4.2
            const auto word = tables().flush[i].find(prefix_[i]);
            require(word != nullptr);
            bits += word->second;
        }
        for (std::size_t z = 0; z < p_.nz; ++z) { // 5.4.3.3.5.4.3
            bits += binary(sigma_[z], 2U + p_.d + p_.gamma_star);
        }
        bits += "1"; // 5.4.3.3.5.4.4
    }

    /// 5.4.3.3.5.4.5, for a body that starts the compressed image.
    ///
    /// @param[in] word_size B.
    void fill(unsigned word_size) {
        while (bits.size() % (8U * word_size) != 0U) {
            bits += "0";
        }
    }

    /// @param[in] z band.
    /// @return the counter of the band.
    [[nodiscard]] std::uint64_t counter(std::size_t z) const { return gamma_[z]; }

    unsigned high_entropy_count = 0; ///< how many indices were high-entropy
    unsigned longest_k = 0;          ///< the largest k of a high-entropy index
    unsigned escape_count = 0;       ///< how many times X went to a low-entropy code
    unsigned rescale_count = 0;      ///< how many times the statistics were rescaled
    std::array<unsigned, 16> low_entropy_count = {}; ///< indices given to each code

  private:
    /// The codeword of 5.4.3.3.3.2.1.
    [[nodiscard]] String reversed_gpo2(std::uint64_t j, unsigned k) const {
        const std::uint64_t quotient = j / (std::uint64_t{1} << k);
        if (quotient < p_.umax) {
            return binary(j % (std::uint64_t{1} << k), k) + "1" + String(quotient, '0');
        }
        return binary(j, p_.d) + String(p_.umax, '0');
    }

    /// 5.4.3.3.5.2, equation (66).
    void high_entropy(std::size_t z, std::uint64_t delta) {
        const unsigned largest = std::max(p_.d - 2U, 2U); // D is at least 2
        unsigned chosen = 0;
        for (unsigned k = 1; k <= largest; ++k) {
            if (gamma_[z] * (std::uint64_t{1} << (k + 2U)) <= sigma_[z] + (49U * gamma_[z]) / 32U) {
                chosen = k;
            }
        }
        require(chosen >= 2U); // the note of 5.4.3.3.5.2
        bits += reversed_gpo2(delta, chosen);
        ++high_entropy_count;
        longest_k = std::max(longest_k, chosen);
    }

    /// 5.4.3.3.5.3.
    void low_entropy(std::size_t z, std::uint64_t delta) {
        int chosen = -1;
        for (int i = 0; i < 16; ++i) {
            if (sigma_[z] * 16384U < gamma_[z] * kThreshold[static_cast<std::size_t>(i)]) {
                chosen = i;
            }
        }
        require(chosen >= 0);
        const auto i = static_cast<std::size_t>(chosen);
        char input_symbol = 'X';
        if (delta <= kLimit[i]) { // equation (67)
            input_symbol = "0123456789ABC"[delta];
        } else {
            bits += reversed_gpo2(delta - kLimit[i] - 1U, 0U); // 5.4.3.3.5.3.3
            ++escape_count;
        }
        ++low_entropy_count[i];
        prefix_[i] += input_symbol; // 5.4.3.3.5.3.4
        const auto word = tables().code[i].find(prefix_[i]);
        if (word != nullptr) { // 5.4.3.3.5.3.5
            bits += word->second;
            prefix_[i].clear();
        }
    }

    Parameters p_;
    std::vector<std::uint64_t> sigma_;
    std::vector<std::uint64_t> gamma_;
    std::array<String, 16> prefix_;
};

} // namespace reference_hybrid

#endif // CCSDS123X0B2_FUZZ_HYBRID_REFERENCE_HPP
