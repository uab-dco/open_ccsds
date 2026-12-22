// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_mapper, described once for the harness (parse) and for the case generator
// (serialize).
//
//   0      mode      0xFF: every n up to 8, both senses, every predicted value and sample;
//                    otherwise value % 2: 0 map a sample, 1 invert a preprocessed value
//   1      n         1 + value % 32
//   2      sense     value % 2: 1 signed
//   3-6    predicted raw; the predicted value is x_min + raw % 2^n
//   7-10   value     raw; mode 0: the sample is x_min + raw % 2^n; mode 1: delta = raw % 2^n
#ifndef CCSDS121X0B3_FUZZ_FORMAT_MAPPER_HPP
#define CCSDS121X0B3_FUZZ_FORMAT_MAPPER_HPP

#include <ccsds121x0b3/core/params.hpp>

#include "format_cursor.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::mapper {

inline constexpr std::uint8_t kEveryMode = 0xFF;

enum class Mode : std::uint8_t { Map, Unmap, Every };

struct Input {
    Mode mode = Mode::Map;
    std::uint32_t resolution = 1U;
    ccsds121::Sense sense = ccsds121::Sense::Unsigned;
    std::uint32_t predicted_raw = 0U;
    std::uint32_t value_raw = 0U;

    /// @return 2^n.
    [[nodiscard]] std::uint64_t range() const { return std::uint64_t{1} << resolution; }
    /// @return x_min.
    [[nodiscard]] std::int64_t minimum() const {
        return sense == ccsds121::Sense::Signed ? -static_cast<std::int64_t>(range() / 2U) : 0;
    }
    /// @return the predicted value.
    [[nodiscard]] std::int64_t predicted() const {
        return minimum() + static_cast<std::int64_t>(predicted_raw % range());
    }
    /// @return the sample (mode Map).
    [[nodiscard]] std::int64_t sample() const {
        return minimum() + static_cast<std::int64_t>(value_raw % range());
    }
    /// @return the preprocessed value (mode Unmap).
    [[nodiscard]] std::uint32_t delta() const {
        return static_cast<std::uint32_t>(value_raw % range());
    }
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    spec::Cursor cursor(data);
    Input in;
    const auto mode = static_cast<std::uint8_t>(cursor.next(spec::kByte));
    in.mode = mode == kEveryMode ? Mode::Every : (mode % 2 == 0 ? Mode::Map : Mode::Unmap);
    in.resolution = 1U + static_cast<std::uint32_t>(cursor.next(spec::kByte) % 32U);
    in.sense =
        cursor.next(spec::kByte) % 2U != 0U ? ccsds121::Sense::Signed : ccsds121::Sense::Unsigned;
    in.predicted_raw = static_cast<std::uint32_t>(cursor.next(spec::kWord));
    in.value_raw = static_cast<std::uint32_t>(cursor.next(spec::kWord));
    return in;
}

/// @param[in] mode Map or Unmap.
/// @param[in] resolution n, 1 to 32.
/// @param[in] sense the sense.
/// @param[in] predicted the predicted value, in the range of the samples.
/// @param[in] value the sample (Map) or delta (Unmap), in the range.
/// @return the bytes of the input.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(Mode mode, std::uint32_t resolution,
                                                         ccsds121::Sense sense,
                                                         std::int64_t predicted,
                                                         std::int64_t value) {
    require(mode != Mode::Every && resolution >= 1U && resolution <= 32U);
    const std::int64_t minimum =
        sense == ccsds121::Sense::Signed
            ? -static_cast<std::int64_t>(std::uint64_t{1} << ((resolution - 1U) % 64U))
            : 0;
    const std::int64_t value_minimum = mode == Mode::Map ? minimum : 0;
    require(predicted >= minimum &&
            predicted <
                minimum + static_cast<std::int64_t>(std::uint64_t{1} << (resolution % 64U)));
    require(value >= value_minimum &&
            value <
                value_minimum + static_cast<std::int64_t>(std::uint64_t{1} << (resolution % 64U)));
    std::vector<std::uint8_t> out{mode == Mode::Map ? std::uint8_t{0} : std::uint8_t{1}};
    spec::append(out, spec::kByte, resolution - 1U);
    spec::append(out, spec::kByte, sense == ccsds121::Sense::Signed ? 1U : 0U);
    spec::append(out, spec::kWord, static_cast<std::uint64_t>(predicted - minimum));
    spec::append(out, spec::kWord, static_cast<std::uint64_t>(value - value_minimum));
    return out;
}

/// @return the bytes of an input of mode Every.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_every() { return {kEveryMode}; }

} // namespace inputfmt::mapper

#endif // CCSDS121X0B3_FUZZ_FORMAT_MAPPER_HPP
