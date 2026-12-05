// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// How a harness input describes the parameters of a run, shared by the input formats of
// ccsds121x0b3. Two forms, chosen by the first byte of the input of the harness (see the formats
// that use them): raw, which can say anything including a refused value, and coded, which says
// only valid combinations so that a fuzzer reaches the interesting code at once.
//
//   raw record (7 bytes)
//     0     n            resolution as it is (0 and 33 or more are refused)
//     1     J            block size as it is (anything but 8, 16, 32, 64 is refused)
//     2-3   r            reference sample interval as it is (0 and 4097 or more are refused)
//     4     restricted   value % 2
//     5     sense        as it is: 0 unsigned, 1 signed, others refused
//     6     preprocessor as it is: 0 absent, 1 bypass, 2 unit delay, others refused
//   coded record (7 bytes, same offsets)
//     0     n = 1 + value % 32
//     1     J = 8 << (value % 4)
//     2-3   r = 1 + value % 4096
//     4     restricted = value % 2
//     5     sense = value % 2 (the sense of an absent preprocessor is forced to unsigned)
//     6     preprocessor = value % 3
//
// Test code, not library code.
#ifndef CCSDS121X0B3_FUZZ_FORMAT_PARAMS_HPP
#define CCSDS121X0B3_FUZZ_FORMAT_PARAMS_HPP

#include <ccsds121x0b3/core/params.hpp>

#include "format_cursor.hpp"

#include <cstdint>
#include <vector>

namespace inputfmt::params {

/// @param[in,out] cursor the input at a raw record.
/// @return the parameters as written, valid or not.
[[nodiscard]] inline ccsds121::Params parse_raw(spec::Cursor &cursor) {
    ccsds121::Params p;
    p.resolution = static_cast<std::uint32_t>(cursor.next(spec::kByte));
    p.block_size = static_cast<std::uint32_t>(cursor.next(spec::kByte));
    p.reference_interval = static_cast<std::uint32_t>(cursor.next(spec::kHalf));
    p.restricted = cursor.next(spec::kByte) % 2U != 0U;
    p.sense = static_cast<ccsds121::Sense>(cursor.next(spec::kByte));
    p.preprocessor = static_cast<ccsds121::PreprocessorMode>(cursor.next(spec::kByte));
    return p;
}

/// @param[in,out] cursor the input at a coded record.
/// @return valid parameters.
[[nodiscard]] inline ccsds121::Params parse_coded(spec::Cursor &cursor) {
    ccsds121::Params p;
    p.resolution = 1U + static_cast<std::uint32_t>(cursor.next(spec::kByte) % 32U);
    p.block_size = 8U << (cursor.next(spec::kByte) % 4U);
    p.reference_interval = 1U + static_cast<std::uint32_t>(cursor.next(spec::kHalf) % 4096U);
    p.restricted = cursor.next(spec::kByte) % 2U != 0U;
    p.sense =
        cursor.next(spec::kByte) % 2U != 0U ? ccsds121::Sense::Signed : ccsds121::Sense::Unsigned;
    p.preprocessor = static_cast<ccsds121::PreprocessorMode>(cursor.next(spec::kByte) % 3U);
    if (p.preprocessor == ccsds121::PreprocessorMode::Absent) {
        p.sense = ccsds121::Sense::Unsigned;
    }
    return p;
}

/// @param[in,out] out the input being built.
/// @param[in] p any parameters.
inline void append_raw(std::vector<std::uint8_t> &out, const ccsds121::Params &p) {
    spec::append(out, spec::kByte, p.resolution);
    spec::append(out, spec::kByte, p.block_size);
    spec::append(out, spec::kHalf, p.reference_interval);
    spec::append(out, spec::kByte, p.restricted ? 1U : 0U);
    spec::append(out, spec::kByte, static_cast<std::uint8_t>(p.sense));
    spec::append(out, spec::kByte, static_cast<std::uint8_t>(p.preprocessor));
}

/// @param[in,out] out the input being built.
/// @param[in] p valid parameters, with an unsigned sense when the preprocessor is absent.
inline void append_coded(std::vector<std::uint8_t> &out, const ccsds121::Params &p) {
    inputfmt::require(ccsds121::validate_params(p) == ccsds121::Status::Ok);
    unsigned block_code = 0U;
    while ((8U << block_code) != p.block_size) {
        ++block_code; // valid block sizes only: 8, 16, 32, 64
    }
    spec::append(out, spec::kByte, p.resolution - 1U);
    spec::append(out, spec::kByte, block_code);
    spec::append(out, spec::kHalf, p.reference_interval - 1U);
    spec::append(out, spec::kByte, p.restricted ? 1U : 0U);
    spec::append(out, spec::kByte, p.sense == ccsds121::Sense::Signed ? 1U : 0U);
    spec::append(out, spec::kByte, static_cast<std::uint8_t>(p.preprocessor));
}

} // namespace inputfmt::params

#endif // CCSDS121X0B3_FUZZ_FORMAT_PARAMS_HPP
