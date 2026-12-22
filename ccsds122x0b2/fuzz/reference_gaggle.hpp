// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// A decoder of the gaggle coding of CCSDS 122.0-B-2 (4.3.2, equations 18 and 19, tables 4-9 and
// 4-10), written for the harnesses and sharing no code with the core: it reads the bits as text,
// with the identifiers of table 4-9 from literal_tables.hpp, and gives back the values, the code
// option of each gaggle and the mapped values, so that the harnesses can check the choices that
// the core made. The mapping of equation 19 is typed again here. The decoder is derived from the
// compressor; this is the inverse of the written coding. Test code, not library code.
#ifndef CCSDS122X0B2_FUZZ_REFERENCE_GAGGLE_HPP
#define CCSDS122X0B2_FUZZ_REFERENCE_GAGGLE_HPP

#include "literal_tables.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace reference122 {

/// The option value of the uncoded option in the results below (the same as kUncodedOption).
inline constexpr unsigned kUncodedRef = 15;

/// Equation 19, typed from the text.
///
/// @param[in] previous c'_{m-1}.
/// @param[in] value c'_m.
/// @param[in] xmin the smallest value.
/// @param[in] xmax the largest value.
/// @return the mapped value.
inline std::int64_t mapped(std::int64_t previous, std::int64_t value, std::int64_t xmin,
                           std::int64_t xmax) {
    const std::int64_t d = value - previous;
    const std::int64_t theta = std::min(previous - xmin, xmax - previous);
    if (d >= 0 && d <= theta) {
        return 2 * d;
    }
    if (d < 0 && d >= -theta) {
        return 2 * (-d) - 1;
    }
    return theta + std::abs(d);
}

/// The inverse of mapped.
///
/// @param[in] previous the value before.
/// @param[in] delta the mapped value.
/// @param[in] xmin the smallest value.
/// @param[in] xmax the largest value.
/// @return the value.
inline std::int64_t unmapped(std::int64_t previous, std::int64_t delta, std::int64_t xmin,
                             std::int64_t xmax) {
    const std::int64_t below = previous - xmin;
    const std::int64_t above = xmax - previous;
    const std::int64_t theta = std::min(below, above);
    if (delta <= 2 * theta) {
        return previous + ((delta % 2 == 0) ? delta / 2 : -(delta + 1) / 2);
    }
    // Beyond 2 theta only the side with more room is used.
    return below <= above ? previous + (delta - theta) : previous - (delta - theta);
}

/// What the decoder found.
struct Decoded {
    bool ok = false;                  ///< the bits were a whole coding of the sequence
    std::vector<std::int64_t> values; ///< the S values
    std::vector<unsigned> options;    ///< per gaggle: k, or kUncodedRef
    std::vector<std::int64_t> deltas; ///< the S - 1 mapped values
    std::size_t used = 0;             ///< bits consumed
};

/// Reads a sequence coded by 4.3.2 from a string of bits.
///
/// @param[in] bits the bits as '0' and '1'.
/// @param[in] position the first bit.
/// @param[in] count S, at least 1.
/// @param[in] n N, 2 to 10 (N = 1 is not a gaggle coding).
/// @param[in] xmin the smallest value.
/// @param[in] xmax the largest value.
/// @return the result; ok is false when the bits end early or an identifier is not in table 4-9.
inline Decoded decode_differences(std::string_view bits, std::size_t position, std::uint32_t count,
                                  unsigned n, std::int64_t xmin, std::int64_t xmax) {
    Decoded out;
    const std::size_t column = n == 2 ? 0 : (n <= 4 ? 1 : (n <= 8 ? 2 : 3));
    const std::size_t id_length = literal122::kTable49[9][column].size();
    const auto number = [&](std::size_t length) {
        std::int64_t value = 0;
        for (std::size_t i = 0; i < length; ++i) {
            value = value * 2 + (bits[position + i] == '1' ? 1 : 0);
        }
        position += length;
        return value;
    };
    bool first = true;
    std::int64_t remaining = static_cast<std::int64_t>(count) - 1; // mapped values still to read
    do {
        if (position + id_length > bits.size()) {
            return out;
        }
        unsigned option = 99;
        for (unsigned row = 0; row < 10; ++row) {
            const std::string_view id = literal122::kTable49[row][column];
            if (id != "-" && bits.substr(position, id_length) == id) {
                option = row == 9 ? kUncodedRef : row;
            }
        }
        if (option == 99) {
            return out;
        }
        position += id_length;
        out.options.push_back(option);
        if (first) {
            if (position + n > bits.size()) {
                return out;
            }
            std::int64_t reference = number(n);
            if (xmin < 0 && reference >= (std::int64_t{1} << (n - 1))) {
                reference -= std::int64_t{1} << n;
            }
            out.values.push_back(reference);
        }
        const std::int64_t j = std::min<std::int64_t>(first ? 15 : 16, remaining);
        std::vector<std::int64_t> gaggle;
        if (option == kUncodedRef) {
            for (std::int64_t i = 0; i < j; ++i) {
                if (position + n > bits.size()) {
                    return out;
                }
                gaggle.push_back(number(n));
            }
        } else {
            for (std::int64_t i = 0; i < j; ++i) {
                std::int64_t zeros = 0;
                while (position < bits.size() && bits[position] == '0') {
                    ++zeros;
                    ++position;
                }
                if (position >= bits.size()) {
                    return out;
                }
                ++position; // the one
                gaggle.push_back(zeros);
            }
            for (std::int64_t i = 0; i < j; ++i) {
                if (position + option > bits.size()) {
                    return out;
                }
                gaggle[static_cast<std::size_t>(i)] =
                    gaggle[static_cast<std::size_t>(i)] * (std::int64_t{1} << option) +
                    number(option);
            }
        }
        for (const std::int64_t delta : gaggle) {
            out.deltas.push_back(delta);
            out.values.push_back(unmapped(out.values.back(), delta, xmin, xmax));
        }
        remaining -= j;
        first = false;
    } while (remaining > 0);
    out.used = position;
    out.ok = out.values.size() == count;
    return out;
}

} // namespace reference122

#endif // CCSDS122X0B2_FUZZ_REFERENCE_GAGGLE_HPP
