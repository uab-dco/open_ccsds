// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_second_ext, described once for the harness (parse) and for the case
// generator (serialize).
//
//   0      mode      0xFF: every pair for n up to 6, the rows of the Green Book table up to a
//                    large gamma, and the ends of the range; otherwise value % 2: 0 the
//                    transformation of a pair, 1 the inverse of a codeword value
//   1      n         1 + value % 32
//   2-5    first     mode 0: delta_(2j-1) = value % 2^n
//   6-9    second    mode 0: delta_(2j) = value % 2^n
//   2-9    gamma     mode 1: value % (kMaxGammaInverse + 1)
#ifndef CCSDS121X0B3_FUZZ_FORMAT_SECOND_EXT_HPP
#define CCSDS121X0B3_FUZZ_FORMAT_SECOND_EXT_HPP

#include <ccsds121x0b3/core/second_extension.hpp>

#include "format_cursor.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::second_ext {

inline constexpr std::uint8_t kEveryMode = 0xFF;

enum class Mode : std::uint8_t { Pair, Inverse, Every };

struct Input {
    Mode mode = Mode::Pair;
    std::uint32_t resolution = 1U;
    std::uint32_t first = 0U;  ///< mode Pair
    std::uint32_t second = 0U; ///< mode Pair
    std::uint64_t gamma = 0U;  ///< mode Inverse
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    spec::Cursor cursor(data);
    Input in;
    const auto mode = static_cast<std::uint8_t>(cursor.next(spec::kByte));
    in.mode = mode == kEveryMode ? Mode::Every : (mode % 2 == 0 ? Mode::Pair : Mode::Inverse);
    in.resolution = 1U + static_cast<std::uint32_t>(cursor.next(spec::kByte) % 32U);
    const std::uint64_t range = std::uint64_t{1} << in.resolution;
    if (in.mode == Mode::Inverse) {
        in.gamma = cursor.next(spec::kLong) % (ccsds121::kMaxGammaInverse + 1U);
    } else {
        in.first = static_cast<std::uint32_t>(cursor.next(spec::kWord) % range);
        in.second = static_cast<std::uint32_t>(cursor.next(spec::kWord) % range);
    }
    return in;
}

/// @param[in] resolution n, 1 to 32.
/// @param[in] first delta_(2j-1), below 2^n.
/// @param[in] second delta_(2j), below 2^n.
/// @return the bytes of an input of mode Pair.
[[nodiscard]] inline std::vector<std::uint8_t>
serialize_pair(std::uint32_t resolution, std::uint32_t first, std::uint32_t second) {
    require(resolution >= 1U && resolution <= 32U);
    require(first < (std::uint64_t{1} << resolution) && second < (std::uint64_t{1} << resolution));
    std::vector<std::uint8_t> out{0};
    spec::append(out, spec::kByte, resolution - 1U);
    spec::append(out, spec::kWord, first);
    spec::append(out, spec::kWord, second);
    return out;
}

/// @param[in] resolution n, 1 to 32.
/// @param[in] gamma at most kMaxGammaInverse.
/// @return the bytes of an input of mode Inverse.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_inverse(std::uint32_t resolution,
                                                                 std::uint64_t gamma) {
    require(resolution >= 1U && resolution <= 32U && gamma <= ccsds121::kMaxGammaInverse);
    std::vector<std::uint8_t> out{1};
    spec::append(out, spec::kByte, resolution - 1U);
    spec::append(out, spec::kLong, gamma);
    return out;
}

/// @return the bytes of an input of mode Every.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_every() { return {kEveryMode}; }

} // namespace inputfmt::second_ext

#endif // CCSDS121X0B3_FUZZ_FORMAT_SECOND_EXT_HPP
