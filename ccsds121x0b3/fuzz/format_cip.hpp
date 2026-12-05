// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_cip, described once for the harness (parse) and for the case generator
// (serialize). Two kinds of input, by the first byte.
//
//   0      mode      value % 2: 0 the fields of a CIP, 1 the bytes of a Source Data Field
//   mode 0 (fields):
//   1      form      value % 2: 0 raw, which may say a refused value, 1 coded, which says only
//                    allowed values
//   2-8    params    a record of format_params.hpp, raw or coded as the form says
//   9-10   packets   raw: the number of packets of the group as it is (0 and 4097 or more are
//                    refused); coded: 1 + value % 4096
//   11     technique raw: as it is (2 or more is refused); coded: value % 2
//   12-13  cds       l; raw: as it is (0 and 4097 or more refused); coded: 1 + value % 4096
//   14     ics_size  the octets of the ICS, value % 6
//   15...  ics       the ICS octets (zeros past the end of the input)
//   mode 1 (bytes):
//   1...   bytes     the Source Data Field, up to the end of the input
//
// Numbers are little endian. Parsing never fails: bytes past the end of the input read as zero.
// Test code, not library code.
#ifndef CCSDS121X0B3_FUZZ_FORMAT_CIP_HPP
#define CCSDS121X0B3_FUZZ_FORMAT_CIP_HPP

#include <ccsds121x0b3/core/cip_fields.hpp>

#include "format_cursor.hpp"
#include "format_params.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::cip {

struct Input {
    bool bytes_mode = false;
    ccsds121::CipFields fields;        ///< mode 0
    std::vector<std::uint8_t> ics;     ///< mode 0
    std::span<const std::uint8_t> raw; ///< mode 1
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty; it must outlive the result.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    spec::Cursor cursor(data);
    Input in;
    in.bytes_mode = cursor.next(spec::kByte) % 2U != 0U;
    if (in.bytes_mode) {
        in.raw = cursor.rest();
        return in;
    }
    const bool coded = cursor.next(spec::kByte) % 2U != 0U;
    in.fields.params = coded ? params::parse_coded(cursor) : params::parse_raw(cursor);
    const std::uint64_t packets = cursor.next(spec::kHalf);
    const std::uint64_t technique = cursor.next(spec::kByte);
    const std::uint64_t cds = cursor.next(spec::kHalf);
    in.fields.packet_count = static_cast<std::uint32_t>(coded ? 1U + packets % 4096U : packets);
    in.fields.technique =
        static_cast<ccsds121::CompressionTechnique>(coded ? technique % 2U : technique);
    in.fields.cds_per_packet = static_cast<std::uint32_t>(coded ? 1U + cds % 4096U : cds);
    const std::uint64_t size = cursor.next(spec::kByte) % 6U;
    for (std::uint64_t i = 0; i < size; ++i) {
        in.ics.push_back(static_cast<std::uint8_t>(cursor.next(spec::kByte)));
    }
    return in;
}

/// @param[in] fields valid fields.
/// @param[in] ics the ICS, at most 5 octets.
/// @return the bytes of an input of mode 0, in the coded form.
[[nodiscard]] inline std::vector<std::uint8_t>
serialize_fields(const ccsds121::CipFields &fields, const std::vector<std::uint8_t> &ics) {
    inputfmt::require(ccsds121::validate_cip_fields(fields) == ccsds121::Status::Ok &&
                      ics.size() < 6U);
    std::vector<std::uint8_t> out;
    spec::append(out, spec::kByte, 0U);
    spec::append(out, spec::kByte, 1U);
    params::append_coded(out, fields.params);
    spec::append(out, spec::kHalf, fields.packet_count - 1U);
    spec::append(out, spec::kByte, static_cast<std::uint8_t>(fields.technique));
    spec::append(out, spec::kHalf, fields.cds_per_packet - 1U);
    spec::append(out, spec::kByte, ics.size());
    out.insert(out.end(), ics.begin(), ics.end());
    return out;
}

/// @param[in] octets the Source Data Field.
/// @return the bytes of an input of mode 1.
[[nodiscard]] inline std::vector<std::uint8_t>
serialize_bytes(const std::vector<std::uint8_t> &octets) {
    std::vector<std::uint8_t> out;
    spec::append(out, spec::kByte, 1U);
    out.insert(out.end(), octets.begin(), octets.end());
    return out;
}

} // namespace inputfmt::cip

#endif // CCSDS121X0B3_FUZZ_FORMAT_CIP_HPP
