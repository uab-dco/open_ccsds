// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_container, described once for the harness (parse) and for the case
// generator (serialize). The packaging of the coded data: the file format of section 7 and the
// packets of 5.3, through the library.
//
//   0      mode      value % 3: 0 a file made from parameters and samples, 1 the bytes of a file
//                    to decode (decode first), 2 packets made from parameters and samples
//   1      word      the Output Word Size B, value % 10 (0 and 9 are refused)
//   2-3    cds       l, the CDSes per packet, value % 4098 (0 and 4097 are refused); only for mode
//   2 4...   rest      mode 0 and 2: an input of format_encoder.hpp (parameters and samples, which
//                    the harness pads to whole blocks); mode 1: the file, up to the end of the
//                    input
//
// Numbers are little endian. Parsing never fails: bytes past the end of the input read as zero.
// Test code, not library code.
#ifndef CCSDS121X0B3_FUZZ_FORMAT_CONTAINER_HPP
#define CCSDS121X0B3_FUZZ_FORMAT_CONTAINER_HPP

#include "format_cursor.hpp"
#include "format_encoder.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::container {

inline constexpr std::uint8_t kFile = 0;
inline constexpr std::uint8_t kDecodeFirst = 1;
inline constexpr std::uint8_t kPackets = 2;

struct Input {
    std::uint8_t mode = kFile;
    std::uint32_t word_size = 1;
    std::uint32_t cds_per_packet = 1;
    encoder::Input coded;                ///< modes 0 and 2
    std::span<const std::uint8_t> bytes; ///< mode 1
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty; it must outlive the result.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    spec::Cursor cursor(data);
    Input in;
    in.mode = static_cast<std::uint8_t>(cursor.next(spec::kByte) % 3U);
    in.word_size = static_cast<std::uint32_t>(cursor.next(spec::kByte) % 10U);
    in.cds_per_packet = static_cast<std::uint32_t>(cursor.next(spec::kHalf) % 4098U);
    if (in.mode == kDecodeFirst) {
        in.bytes = cursor.rest();
    } else {
        in.coded = encoder::parse(cursor.rest());
    }
    return in;
}

/// @param[in] mode kFile or kPackets.
/// @param[in] word_size B.
/// @param[in] cds_per_packet l.
/// @param[in] p valid parameters.
/// @param[in] samples at most encoder::kMaxSamples samples in the range of the parameters.
/// @return the bytes of an input.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(std::uint8_t mode, std::uint32_t word_size,
                                                         std::uint32_t cds_per_packet,
                                                         const ccsds121::Params &p,
                                                         const std::vector<std::int64_t> &samples) {
    std::vector<std::uint8_t> out;
    spec::append(out, spec::kByte, mode);
    spec::append(out, spec::kByte, word_size);
    spec::append(out, spec::kHalf, cds_per_packet);
    const std::vector<std::uint8_t> rest = encoder::serialize(p, samples);
    out.insert(out.end(), rest.begin(), rest.end());
    return out;
}

/// @param[in] mode kFile or kPackets.
/// @param[in] word_size B.
/// @param[in] cds_per_packet l.
/// @param[in] p any parameters, which may be refused.
/// @return the bytes of an input with parameters in the raw form and no samples.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_raw(std::uint8_t mode,
                                                             std::uint32_t word_size,
                                                             std::uint32_t cds_per_packet,
                                                             const ccsds121::Params &p) {
    std::vector<std::uint8_t> out;
    spec::append(out, spec::kByte, mode);
    spec::append(out, spec::kByte, word_size);
    spec::append(out, spec::kHalf, cds_per_packet);
    const std::vector<std::uint8_t> rest = encoder::serialize_raw(p);
    out.insert(out.end(), rest.begin(), rest.end());
    return out;
}

/// @param[in] file the bytes to decode.
/// @return the bytes of an input of mode 1.
[[nodiscard]] inline std::vector<std::uint8_t>
serialize_file(const std::vector<std::uint8_t> &file) {
    std::vector<std::uint8_t> out;
    spec::append(out, spec::kByte, kDecodeFirst);
    spec::append(out, spec::kByte, 0);
    spec::append(out, spec::kHalf, 0);
    out.insert(out.end(), file.begin(), file.end());
    return out;
}

} // namespace inputfmt::container

#endif // CCSDS121X0B3_FUZZ_FORMAT_CONTAINER_HPP
