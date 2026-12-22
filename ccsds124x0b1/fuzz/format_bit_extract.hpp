// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_bit_extract, described once for the harness (parse) and for the case
// generator (serialize).
//
//   0-1    length    F; 0 stands for 1
//   2...   three vector records (format_vector.hpp), each with a base of F zeros:
//            a       the vector the bits are taken from, also used as a mask for equation 21
//            b       the vector that selects
//            c       the target of the deposits, also read as a transformed mask
#ifndef CCSDS124X0B1_FUZZ_FORMAT_BIT_EXTRACT_HPP
#define CCSDS124X0B1_FUZZ_FORMAT_BIT_EXTRACT_HPP

#include "format_run_length.hpp"
#include "format_vector.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::bit_extract {

struct Input {
    std::uint16_t length = 1; ///< F, 1 to 65535
    vector_spec::Bits a;
    vector_spec::Bits b;
    vector_spec::Bits c;
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    vector_spec::Cursor cursor(data);
    Input in;
    in.length = run_length::parse_length(cursor);
    const vector_spec::Bits zeros(in.length, false);
    in.a = vector_spec::read_vector(cursor, zeros);
    in.b = vector_spec::read_vector(cursor, zeros);
    in.c = vector_spec::read_vector(cursor, zeros);
    return in;
}

/// @param[in] length F, 1 to 65535.
/// @param[in] a record of a (format_vector.hpp).
/// @param[in] b record of b.
/// @param[in] c record of c.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(std::uint16_t length,
                                                         const std::vector<std::uint8_t> &a,
                                                         const std::vector<std::uint8_t> &b,
                                                         const std::vector<std::uint8_t> &c) {
    require(length != 0);
    std::vector<std::uint8_t> out;
    vector_spec::append(out, vector_spec::kHalf, length);
    for (const std::vector<std::uint8_t> *record : {&a, &b, &c}) {
        out.insert(out.end(), record->begin(), record->end());
    }
    return out;
}

} // namespace inputfmt::bit_extract

#endif // CCSDS124X0B1_FUZZ_FORMAT_BIT_EXTRACT_HPP
