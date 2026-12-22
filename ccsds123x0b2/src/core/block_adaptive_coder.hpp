// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_BLOCK_ADAPTIVE_CODER_HPP
#define CCSDS123X0B2_CORE_BLOCK_ADAPTIVE_CODER_HPP

// Hardware-ready core (C++17). The block-adaptive entropy coder of CCSDS 123.0-B-2 (5.4.3.4): the
// self-contained coder of ../block_adaptive/ behind the entropy coder interfaces of
// entropy_interface.hpp. Mapped quantizer indices and periodic error limit values are ordinary
// values of one sequence, all coded with the resolution n = D (5.4.3.4.2.3); they fit, since the
// error limit bit depths are below D (4.8.2.2). Neither adapter writes or reads the fill bits up
// to the output word boundary (5.4.3.4.3.2).

#include <ccsds123x0b2/block_adaptive/decoder.hpp>
#include <ccsds123x0b2/block_adaptive/encoder.hpp>
#include <ccsds123x0b2/core/encoding_params.hpp>
#include <ccsds123x0b2/core/entropy_interface.hpp>
#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/status.hpp>
#include <ccsds123x0b2/core/symbol.hpp>

#include <cstdint>

namespace ccsds123 {

namespace internal {

/// @param[in] status a status of the block-adaptive coder.
/// @return the same status in the terms of the core.
[[nodiscard]] inline Status to_core_status(block_adaptive::Status status) noexcept {
    if (status == block_adaptive::Status::Ok) {
        return Status::Ok;
    }
    if (status == block_adaptive::Status::InvalidParameter) {
        return Status::InvalidEncodingParameter;
    }
    return status == block_adaptive::Status::TruncatedData ? Status::TruncatedData
                                                           : Status::InvalidCodedData;
}

/// @req 5.4.3.4.2.3 5.4.3.4.2.4 5.4.3.4.2.5 5.4.3.4.2.6
///
/// @param[in] image a valid image.
/// @param[in] params block-adaptive parameters that are valid for that image.
/// @return the parameters of the coder, with n = D.
[[nodiscard]] inline block_adaptive::Params
make_block_adaptive_params(const ImageParams &image, const BlockAdaptiveParams &params) noexcept {
    block_adaptive::Params coder;
    coder.resolution = static_cast<std::uint8_t>(image.dynamic_range);
    coder.block_size = params.block_size;
    coder.reference_sample_interval = params.reference_sample_interval;
    coder.restricted_code_options = params.restricted_code_options;
    return coder;
}

} // namespace internal

/// The block-adaptive entropy encoder of the core (see entropy_interface.hpp).
class BlockAdaptiveEncoder {
  public:
    /// Prepares the encoding of the body of a compressed image.
    ///
    /// @param[in] image a valid image.
    /// @param[in] encoding encoder parameters; only the block-adaptive ones are used.
    /// @return Status::Ok, or Status::InvalidEncodingParameter, after which the encoder must not
    ///         be used.
    [[nodiscard]] Status init(const ImageParams &image, const EncodingParams &encoding) noexcept {
        if (!internal::valid_block_adaptive(image, encoding.block_adaptive)) {
            return Status::InvalidEncodingParameter;
        }
        return internal::to_core_status(
            coder_.init(internal::make_block_adaptive_params(image, encoding.block_adaptive)));
    }

    /// @req 5.4.3.4.1
    ///
    /// @param[in] symbol the next element of the sequence; its value is below 2^D.
    /// @param[in,out] sink the compressed image.
    template <typename Sink> void encode(const Symbol &symbol, Sink &sink) noexcept {
        static_assert(is_bit_sink<Sink>::value, "see entropy_interface.hpp");
        coder_.encode(symbol.value, sink);
    }

    /// Pads the last block and writes what is pending (5.4.3.4.2.7).
    ///
    /// @param[in,out] sink the compressed image.
    template <typename Sink> void finish(Sink &sink) noexcept {
        static_assert(is_bit_sink<Sink>::value, "see entropy_interface.hpp");
        coder_.finish(sink);
    }

  private:
    block_adaptive::Encoder coder_;
};

/// The block-adaptive entropy decoder of the core (see entropy_interface.hpp).
class BlockAdaptiveDecoder {
  public:
    /// Prepares the decoding of the body of a compressed image.
    ///
    /// @param[in] image a valid image.
    /// @param[in] encoding encoder parameters; only the block-adaptive ones are used.
    /// @param[in] sequence_length the number of elements of the entropy coder input sequence,
    ///            as sequence_length() of sequence.hpp gives it.
    /// @return Status::Ok, or Status::InvalidEncodingParameter, after which the decoder must not
    ///         be used.
    [[nodiscard]] Status init(const ImageParams &image, const EncodingParams &encoding,
                              std::uint64_t sequence_length) noexcept {
        if (!internal::valid_block_adaptive(image, encoding.block_adaptive)) {
            return Status::InvalidEncodingParameter;
        }
        return internal::to_core_status(coder_.init(
            internal::make_block_adaptive_params(image, encoding.block_adaptive), sequence_length));
    }

    /// @req 5.4.3.4.1
    ///
    /// @param[in] slot the place of the element in the sequence; the coder does not need it.
    /// @param[in,out] source the compressed image.
    /// @param[out] value the value, below 2^D; 0 on error.
    /// @return Status::Ok, Status::InvalidCodedData or Status::TruncatedData; after a failed
    ///         init(), Status::InvalidEncodingParameter.
    template <typename Source>
    [[nodiscard]] Status decode(const Slot & /*slot*/, Source &source,
                                std::uint32_t &value) noexcept {
        static_assert(is_bit_source<Source>::value, "see entropy_interface.hpp");
        return internal::to_core_status(coder_.decode(source, value));
    }

    /// After the last element: checks the padding of the last block (5.4.3.4.2.7) and the splits
    /// of the runs of all-zeros blocks (121 3.4.3.3). The fill bits that follow are not read.
    ///
    /// @param[in,out] source the compressed image.
    /// @return Status::Ok, Status::InvalidCodedData, or the error that decode() returned.
    template <typename Source> [[nodiscard]] Status finish(Source &source) noexcept {
        static_assert(is_bit_source<Source>::value, "see entropy_interface.hpp");
        return internal::to_core_status(coder_.finish(source));
    }

  private:
    block_adaptive::Decoder coder_;
};

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_BLOCK_ADAPTIVE_CODER_HPP
