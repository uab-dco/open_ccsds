// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_encoder: a vector length, an initial mask and, for each cycle, the four
// parameters and the input vector. Described once for the harness (parse) and for the case
// generator (the builder at the end). It uses nothing of the core, so that other harnesses of
// the compressor, written apart from it, can share the format and the cases.
//
//   0-1    length    F
//   2      flags     bit 0: 65536 is added to the length
//   A length outside 1 to 65535 ends the input: it must be refused. Otherwise:
//   3...   one vector record (format_vector.hpp) with a base of F zeros: M0
//   ...    the cycles, up to the end of the input (and at most max_cycles(F)), each one:
//     0      control   bit 7 "as given".
//                      as given 0: R_t = bits 0-2, p_t = bit 4, f_t = bit 5, r_t = bit 6, and
//                      f_t and r_t become 1 when t <= R_t (3.3.2)
//                      as given 1: R_t = bits 0-3 (8 to 15 must be refused), p_t, f_t and r_t
//                      the same bits, none changed
//     1...   one vector record whose base is the input vector of the last cycle that was not
//            refused (F zeros before the first): I_t
//
// t counts the cycles that were not refused. A cycle must be refused when R_t > 7, or when
// t <= R_t and f_t or r_t is 0. Parsing never fails: bytes past the end read as zero.
#ifndef CCSDS124X0B1_FUZZ_FORMAT_ENCODER_HPP
#define CCSDS124X0B1_FUZZ_FORMAT_ENCODER_HPP

#include "format_vector.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::encoder {

inline constexpr std::uint32_t kMaxLength = 65535;
inline constexpr std::size_t kMaxCycles = 512;
/// Bound on F times the number of cycles, so that one input never takes long.
inline constexpr std::size_t kMaxInputBits = std::size_t{1} << 22U;

/// @param[in] length F, 1 to 65535.
/// @return the most cycles an input of this length can hold.
[[nodiscard]] constexpr std::size_t max_cycles(std::uint32_t length) {
    return std::min(kMaxCycles, kMaxInputBits / length);
}

/// The parameters of a cycle as the input states them.
struct Params {
    unsigned robustness = 0;   ///< R_t, 0 to 15
    bool new_mask = false;     ///< p_t
    bool send_mask = false;    ///< f_t
    bool uncompressed = false; ///< r_t
};

struct Cycle {
    Params params;
    bool allowed = false;    ///< false: the cycle must be refused
    vector_spec::Bits input; ///< I_t, F bits
};

struct Input {
    std::uint32_t length = 0;       ///< F, possibly outside 1 to 65535
    vector_spec::Bits initial_mask; ///< M0; empty when the length is refused
    std::vector<Cycle> cycles;      ///< empty when the length is refused
    /// @return whether the length is one the standard allows.
    [[nodiscard]] bool length_allowed() const { return length >= 1 && length <= kMaxLength; }
};

/// @param[in] params the parameters of a cycle.
/// @param[in] time t.
/// @return whether the cycle must be accepted.
[[nodiscard]] inline bool allowed(const Params &params, std::size_t time) {
    return params.robustness <= 7 &&
           (time > params.robustness || (params.send_mask && params.uncompressed));
}

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    vector_spec::Cursor cursor(data);
    Input in;
    in.length = static_cast<std::uint32_t>(cursor.next(vector_spec::kHalf));
    if (cursor.next(vector_spec::kByte) % 2 != 0) {
        in.length += kMaxLength + 1;
    }
    if (!in.length_allowed()) {
        return in;
    }
    const vector_spec::Bits zeros(in.length, false);
    in.initial_mask = vector_spec::read_vector(cursor, zeros);
    vector_spec::Bits previous = zeros;
    std::size_t time = 0;
    while (!cursor.at_end() && in.cycles.size() < max_cycles(in.length)) {
        const auto control = static_cast<unsigned>(cursor.next(vector_spec::kByte));
        const bool as_given = (control & 0x80U) != 0;
        Cycle cycle;
        cycle.params.robustness = control & (as_given ? 0x0FU : 0x07U);
        cycle.params.new_mask = (control & 0x10U) != 0;
        cycle.params.send_mask = (control & 0x20U) != 0;
        cycle.params.uncompressed = (control & 0x40U) != 0;
        if (!as_given && time <= cycle.params.robustness) {
            cycle.params.send_mask = true;
            cycle.params.uncompressed = true;
        }
        cycle.allowed = allowed(cycle.params, time);
        cycle.input = vector_spec::read_vector(cursor, previous);
        if (cycle.allowed) {
            previous = cycle.input;
            ++time;
        }
        in.cycles.push_back(std::move(cycle));
    }
    return in;
}

/// Builds the bytes of an input, for the case generator.
class Builder {
  public:
    /// @param[in] length F, 0 to 131071 (a refused one ends the input).
    /// @param[in] initial_mask a vector record for M0; ignored for a refused length.
    Builder(std::uint32_t length, const std::vector<std::uint8_t> &initial_mask) : length_(length) {
        require(length <= 2 * kMaxLength + 1);
        vector_spec::append(bytes_, vector_spec::kHalf, length & kMaxLength);
        bytes_.push_back(length > kMaxLength ? 1 : 0);
        if (length >= 1 && length <= kMaxLength) {
            bytes_.insert(bytes_.end(), initial_mask.begin(), initial_mask.end());
        }
    }

    /// Adds a cycle that is not refused.
    ///
    /// @param[in] params the parameters: R_t at most 7, f_t and r_t 1 when t <= R_t.
    /// @param[in] input a vector record for I_t, based on the last accepted input.
    /// @return this builder.
    Builder &cycle(const Params &params, const std::vector<std::uint8_t> &input) {
        require(allowed(params, time_));
        append(params, false, input);
        ++time_;
        return *this;
    }

    /// Adds a cycle whose parameters are taken as given and must be refused.
    ///
    /// @param[in] params the parameters: not allowed at this time; R_t at most 15.
    /// @param[in] input a vector record for I_t.
    /// @return this builder.
    Builder &refused_cycle(const Params &params, const std::vector<std::uint8_t> &input) {
        require(!allowed(params, time_));
        append(params, true, input);
        return *this;
    }

    /// @return the bytes of the input file.
    [[nodiscard]] const std::vector<std::uint8_t> &bytes() const {
        require(cycles_ <= max_cycles(std::max(length_, 1U)));
        return bytes_;
    }

  private:
    void append(const Params &params, bool as_given, const std::vector<std::uint8_t> &input) {
        require(params.robustness <= (as_given ? 15U : 7U));
        bytes_.push_back(static_cast<std::uint8_t>(
            (as_given ? 0x80U : 0U) | params.robustness | (params.new_mask ? 0x10U : 0U) |
            (params.send_mask ? 0x20U : 0U) | (params.uncompressed ? 0x40U : 0U)));
        bytes_.insert(bytes_.end(), input.begin(), input.end());
        ++cycles_;
    }

    std::vector<std::uint8_t> bytes_;
    std::uint32_t length_;
    std::size_t time_ = 0;
    std::size_t cycles_ = 0;
};

} // namespace inputfmt::encoder

#endif // CCSDS124X0B1_FUZZ_FORMAT_ENCODER_HPP
