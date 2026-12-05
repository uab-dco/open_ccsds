// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_FILE_HEADER_HPP
#define CCSDS121X0B3_CORE_FILE_HEADER_HPP

// Hardware-ready core (C++17). The 12-byte file header of 7.2.2 (table 7-1) as a string of 96 bits
// written to a bit sink or read from a bit source. The file body and its fill are the business of
// the library, which knows bytes; here only the header and the arithmetic of the fill are.

#include <ccsds121x0b3/core/contracts.hpp>
#include <ccsds121x0b3/core/header_fields.hpp>
#include <ccsds121x0b3/core/params.hpp>
#include <ccsds121x0b3/core/status.hpp>
#include <ccsds121x0b3/core/stream_interface.hpp>

#include <cstdint>

namespace ccsds121 {

/// @req 7.2.2 The file header has 12 bytes.
inline constexpr std::uint32_t kFileHeaderBytes = 12U;
/// @req 7.2.1.2 Smallest and largest Output Word Size B, in bytes.
inline constexpr std::uint32_t kMinWordSize = 1U;
inline constexpr std::uint32_t kMaxWordSize = 8U;
/// @req 7.2.2 Largest number of samples N of a file: the field holds N - 1 in 48 bits.
inline constexpr std::uint64_t kMaxFileSamples = std::uint64_t{1} << 48U;

/// What a file header says.
struct FileHeader {
    Params params;                   ///< n, J, r, the set, the sense and the preprocessor
    std::uint32_t word_size = 1U;    ///< B, the Output Word Size in bytes, 1 to 8
    std::uint64_t sample_count = 1U; ///< N, the samples of the input, 1 to 2^48
};

/// @req 7.2.1.2, 7.2.2 Checks the contents of a header.
///
/// @param[in] header any header.
/// @return Status::Ok, or Status::InvalidParameter when the parameters are not valid
///         (validate_params), B is outside 1 to 8, or N is 0 or above 2^48. (A file of no samples
///         has no header: the field holds N - 1.)
[[nodiscard]] constexpr Status validate_file_header(const FileHeader &header) noexcept {
    if (validate_params(header.params) != Status::Ok) {
        return Status::InvalidParameter;
    }
    if (header.word_size < kMinWordSize || header.word_size > kMaxWordSize) {
        return Status::InvalidParameter;
    }
    if (header.sample_count < 1U || header.sample_count > kMaxFileSamples) {
        return Status::InvalidParameter;
    }
    return Status::Ok;
}

/// @req 7.2.3.2 The fill that ends a file: bits of value zero from the end of the last CDS to the
/// next multiple of B bytes of the whole file, header included ("so that the compressed file size
/// is a multiple of the Output Word Size"). Counting from the start of the file and not from the
/// start of the body is one interpretation; this function is the single point to change.
///
/// @param[in] header_and_body_bits the bits of the header and of the CDSes of the body.
/// @param[in] word_size B, 1 to 8.
/// @return the size of the whole file in bytes.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the bits and then B
[[nodiscard]] constexpr std::uint64_t file_size_bytes(std::uint64_t header_and_body_bits,
                                                      std::uint32_t word_size) noexcept {
    const std::uint64_t bytes = (header_and_body_bits + 7U) / 8U;
    return (bytes + word_size - 1U) / word_size * word_size;
}

/// @req 7.2.2 Writes the header, 96 bits.
///
/// @tparam Sink a bit sink (stream_interface.hpp).
/// @param[in,out] sink the stream.
/// @param[in] header a valid header (validate_file_header).
template <typename Sink> void write_file_header(Sink &sink, const FileHeader &header) noexcept {
    static_assert(is_bit_sink<Sink>::value, "Sink must be a bit sink");
    internal::assert_precondition(validate_file_header(header) == Status::Ok);
    const Params &p = header.params;
    const PreprocessorCodes codes = codes_of(p.preprocessor, p.sense);
    write_field(sink, 0U, 1U);                       // reserved
    write_field(sink, header.word_size - 1U, 3U);    // B - 1
    write_field(sink, codes.present ? 1U : 0U, 1U);  // preprocessor status
    write_field(sink, codes.predictor, 3U);          // predictor type
    write_field(sink, codes.mapper, 2U);             // mapper type
    write_field(sink, codes.positive ? 1U : 0U, 1U); // data sense
    write_field(sink, 0U, 8U);                       // reserved
    write_field(sink, p.resolution - 1U, 5U);        // n - 1
    write_field(sink, 0U, 1U);                       // reserved
    write_field(sink, file_block_code(p.block_size), 2U);
    write_field(sink, p.restricted ? 1U : 0U, 1U);     // restricted code option
    write_field(sink, p.reference_interval - 1U, 12U); // r - 1
    write_field(sink, 0U, 8U);                         // reserved
    write_field(sink, header.sample_count - 1U, 48U);  // N - 1
}

/// @req 7.2.2 Reads a header, 96 bits, and checks every reserved field.
///
/// @tparam Source a bit source (stream_interface.hpp).
/// @param[in,out] source the stream, at the first bit of the header.
/// @param[out] header written only when the result is Ok.
/// @return Status::Ok; Status::TruncatedData when the stream has fewer than 96 bits;
///         Status::InvalidCodedData for a reserved field that is not zero, a reserved predictor or
///         mapper code, or an absent preprocessor with codes or a sense that it does not allow
///         (mode_of); Status::Unsupported for an application-specific predictor or mapper.
template <typename Source>
[[nodiscard]] Status read_file_header(Source &source, FileHeader &header) noexcept {
    static_assert(is_bit_source<Source>::value, "Source must be a bit source");
    const std::uint64_t reserved_first = read_field(source, 1U);
    const std::uint64_t word_size = read_field(source, 3U) + 1U;
    PreprocessorCodes codes;
    codes.present = read_field(source, 1U) != 0U;
    codes.predictor = static_cast<unsigned>(read_field(source, 3U));
    codes.mapper = static_cast<unsigned>(read_field(source, 2U));
    codes.positive = read_field(source, 1U) != 0U;
    const std::uint64_t reserved_second = read_field(source, 8U);
    const std::uint64_t resolution = read_field(source, 5U) + 1U;
    const std::uint64_t reserved_third = read_field(source, 1U);
    const std::uint64_t block_code = read_field(source, 2U);
    const std::uint64_t restricted = read_field(source, 1U);
    const std::uint64_t interval = read_field(source, 12U) + 1U;
    const std::uint64_t reserved_fourth = read_field(source, 8U);
    const std::uint64_t count = read_field(source, 48U) + 1U;
    if (source.overrun()) {
        return Status::TruncatedData;
    }
    if (reserved_first != 0U || reserved_second != 0U || reserved_third != 0U ||
        reserved_fourth != 0U) {
        return Status::InvalidCodedData;
    }
    FileHeader found;
    const Status status = mode_of(codes, kFileHeaderIgnoresCodesWhenAbsent,
                                  found.params.preprocessor, found.params.sense);
    if (status != Status::Ok) {
        return status;
    }
    found.params.resolution = static_cast<std::uint32_t>(resolution);
    found.params.block_size = block_size_of_code(static_cast<unsigned>(block_code));
    found.params.restricted = restricted != 0U;
    found.params.reference_interval = static_cast<std::uint32_t>(interval);
    found.word_size = static_cast<std::uint32_t>(word_size);
    found.sample_count = count;
    internal::assert_precondition(validate_file_header(found) == Status::Ok);
    header = found;
    return Status::Ok;
}

} // namespace ccsds121

#endif // CCSDS121X0B3_CORE_FILE_HEADER_HPP
