// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_HEADER_FIELDS_HPP
#define CCSDS121X0B3_CORE_HEADER_FIELDS_HPP

// Hardware-ready core (C++17). The fields that the Compression Identification Packet (6.3.3.5) and
// the file header (7.2.2, table 7-1) both carry, and the way a header field is written to a bit
// sink and read from a bit source: the preprocessor status, predictor type, mapper type and data
// sense, the block size codes, and the data resolution range.

#include <ccsds121x0b3/core/params.hpp>
#include <ccsds121x0b3/core/status.hpp>
#include <ccsds121x0b3/core/stream_interface.hpp>

#include <cstdint>

namespace ccsds121 {

/// @req 6.3.3.5.2.2 b Predictor type: bypass predictor or preprocessor absent.
inline constexpr unsigned kPredictorBypass = 0b000U;
/// @req 6.3.3.5.2.2 b Predictor type: unit delay predictor.
inline constexpr unsigned kPredictorUnitDelay = 0b001U;
/// @req 6.3.3.5.2.2 b Predictor type: application-specific predictor (not supported here).
inline constexpr unsigned kPredictorApplication = 0b111U;
/// @req 6.3.3.5.2.2 c Mapper type: the prediction error mapper of 4.4, or preprocessor absent.
inline constexpr unsigned kMapperPredictionError = 0b00U;
/// @req 6.3.3.5.2.2 c Mapper type: application-specific mapper (not supported here).
inline constexpr unsigned kMapperApplication = 0b11U;

/// The preprocessor fields of a header, as the codes that are written: 6.3.3.5.2.2 a, b, c and e
/// and the same four fields of table 7-1.
struct PreprocessorCodes {
    bool present = false;    ///< preprocessor status: 1 present, 0 absent
    unsigned predictor = 0U; ///< predictor type, 3 bits
    unsigned mapper = 0U;    ///< mapper type, 2 bits
    bool positive = false;   ///< data sense: 1 positive, 0 two's complement
};

/// The single point that decides what a reader does with the predictor and mapper codes when the
/// preprocessor status says absent. The CIP text says to ignore them (6.3.3.5.2.2 b and c); the
/// file header table lists only the code 000 for an absent preprocessor, and says nothing about
/// ignoring. To change the choice, change the constant.
inline constexpr bool kCipIgnoresCodesWhenAbsent = true;
inline constexpr bool kFileHeaderIgnoresCodesWhenAbsent = false;

/// @req 6.3.3.5.2.2, 7.2.2 The codes that a writer puts for a preprocessor mode and a data sense.
/// An absent preprocessor writes 000 and 00 and the positive sense.
///
/// @param[in] mode a preprocessor mode.
/// @param[in] sense a data sense that goes with the mode (is_sense_allowed).
/// @return the codes.
[[nodiscard]] constexpr PreprocessorCodes codes_of(PreprocessorMode mode, Sense sense) noexcept {
    PreprocessorCodes codes;
    codes.present = mode != PreprocessorMode::Absent;
    codes.predictor = mode == PreprocessorMode::UnitDelay ? kPredictorUnitDelay : kPredictorBypass;
    codes.mapper = kMapperPredictionError;
    codes.positive = mode == PreprocessorMode::Absent || sense == Sense::Unsigned;
    return codes;
}

/// @req 6.3.3.5.2.2, 7.2.2 The preprocessor mode and data sense that codes stand for.
///
/// @param[in] codes the codes read.
/// @param[in] ignore_when_absent whether the predictor and mapper codes mean nothing when the
///            preprocessor is absent (kCipIgnoresCodesWhenAbsent,
///            kFileHeaderIgnoresCodesWhenAbsent).
/// @param[out] mode written when the result is Ok.
/// @param[out] sense written when the result is Ok.
/// @return Status::Ok; Status::InvalidCodedData for a reserved code, for a code that an absent
///         preprocessor does not allow, or for the two's complement sense with an absent
///         preprocessor (6.3.3.5.2.2 e); Status::Unsupported for an application-specific
///         predictor or mapper.
[[nodiscard]] constexpr Status mode_of(const PreprocessorCodes &codes, bool ignore_when_absent,
                                       PreprocessorMode &mode, Sense &sense) noexcept {
    PreprocessorMode found = PreprocessorMode::Absent;
    if (codes.present) {
        const bool predictor_known =
            codes.predictor == kPredictorBypass || codes.predictor == kPredictorUnitDelay;
        const bool mapper_known = codes.mapper == kMapperPredictionError;
        const bool predictor_reserved =
            !predictor_known && codes.predictor != kPredictorApplication;
        const bool mapper_reserved = !mapper_known && codes.mapper != kMapperApplication;
        if (predictor_reserved || mapper_reserved) {
            return Status::InvalidCodedData;
        }
        if (!predictor_known || !mapper_known) {
            return Status::Unsupported;
        }
        found = codes.predictor == kPredictorUnitDelay ? PreprocessorMode::UnitDelay
                                                       : PreprocessorMode::Bypass;
    } else if (!ignore_when_absent &&
               (codes.predictor != kPredictorBypass || codes.mapper != kMapperPredictionError)) {
        return Status::InvalidCodedData;
    }
    const Sense read = codes.positive ? Sense::Unsigned : Sense::Signed;
    if (!is_sense_allowed(found, read)) {
        return Status::InvalidCodedData;
    }
    mode = found;
    sense = read;
    return Status::Ok;
}

/// @req 6.3.3.5.2.2 d, 6.3.3.5.5.2 b The block size code of the Preprocessor subfield of a CIP.
/// J = 32 and J = 64 share the code 10 and are told apart by the Extended Parameters subfield.
///
/// @param[in] block_size J, 8, 16, 32 or 64.
/// @return 0 for 8, 1 for 16, 2 for 32 and 64.
[[nodiscard]] constexpr unsigned cip_block_code(std::uint32_t block_size) noexcept {
    return block_size == 8U ? 0U : (block_size == 16U ? 1U : 2U);
}

/// @req 6.3.3.5.5.2 b The block size code of the Extended Parameters subfield of a CIP.
///
/// @param[in] block_size J, 8, 16, 32 or 64.
/// @return 0 for 8, 1 for 16, 2 for 32, 3 for 64.
[[nodiscard]] constexpr unsigned extended_block_code(std::uint32_t block_size) noexcept {
    return block_size == 8U ? 0U : (block_size == 16U ? 1U : (block_size == 32U ? 2U : 3U));
}

/// @req 7.2.2 The block size code of the file header.
///
/// @param[in] block_size J, 8, 16, 32 or 64.
/// @return 0 for 8, 1 for 16, 2 for 32, 3 for 64 (the same as extended_block_code).
[[nodiscard]] constexpr unsigned file_block_code(std::uint32_t block_size) noexcept {
    return extended_block_code(block_size);
}

/// @param[in] code a code of file_block_code or extended_block_code, 0 to 3.
/// @return the block size J.
[[nodiscard]] constexpr std::uint32_t block_size_of_code(unsigned code) noexcept {
    return 8U << (code % 4U);
}

/// @req 6.3.3.5.3.2 a The data resolution range of the Entropy Coder subfield of a CIP.
///
/// @param[in] resolution n, 1 to 32.
/// @return 1 (binary 01) for n <= 8, 2 for n <= 16, 3 for n <= 32.
[[nodiscard]] constexpr unsigned resolution_range_code(std::uint32_t resolution) noexcept {
    return resolution <= 8U ? 1U : (resolution <= 16U ? 2U : 3U);
}

/// Writes a field of a header: at most 48 bits are written by two calls.
///
/// @tparam Sink a bit sink (stream_interface.hpp).
/// @param[in,out] sink the stream.
/// @param[in] value an unsigned integer below 2^count.
/// @param[in] count 0 to 48.
template <typename Sink>
void write_field(Sink &sink, std::uint64_t value, unsigned count) noexcept {
    static_assert(is_bit_sink<Sink>::value, "Sink must be a bit sink");
    if (count > 32U) {
        sink.write_bits(static_cast<std::uint32_t>(value >> 32U), count - 32U);
        count = 32U;
    }
    sink.write_bits(static_cast<std::uint32_t>(value & 0xFFFFFFFFU), count);
}

/// Reads a field of a header. Past the end of the stream the bits read as zero and overrun() of the
/// source becomes true.
///
/// @tparam Source a bit source (stream_interface.hpp).
/// @param[in,out] source the stream.
/// @param[in] count 0 to 48.
/// @return the field as an unsigned integer.
template <typename Source>
[[nodiscard]] std::uint64_t read_field(Source &source, unsigned count) noexcept {
    static_assert(is_bit_source<Source>::value, "Source must be a bit source");
    std::uint64_t value = 0U;
    if (count > 32U) {
        value = std::uint64_t{source.peek_bits(count - 32U)} << 32U;
        source.skip_bits(count - 32U);
        count = 32U;
    }
    value |= source.peek_bits(count);
    source.skip_bits(count);
    return value;
}

} // namespace ccsds121

#endif // CCSDS121X0B3_CORE_HEADER_FIELDS_HPP
