// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_PIPELINE_HPP
#define CCSDS123X0B2_CORE_PIPELINE_HPP

// Hardware-ready core (C++17). How the parts are connected: the sequence cursor (processing
// order), the predictor (calculations), the queue and an entropy coder, for the body of the
// compressed image in both directions. The header is not handled here.
//
// Compression:
//   cursor -> predictor side (reads one sample, or one periodic error limit) -> queue
//          -> entropy encoder -> bit sink
//
// Decompression with a forward coder (sample-adaptive, block-adaptive):
//   cursor -> entropy decoder (reads the bit source) -> queue
//          -> predictor side (writes one reconstructed sample, or loads one error limit)
// The feedback loop of decompression is inside the predictor: the next prediction needs the
// representative of the sample just reconstructed. No entropy decoder needs anything from the
// predictor, because the statistics of all three coders depend only on the coded values.
//
// Decompression with the hybrid coder, in two passes, because it decodes from the end:
//   1. cursor backwards -> backward decoder (reads the backward source)
//                       -> a buffer with one value per slot of the sequence
//   2. cursor forwards  -> that buffer -> predictor side
//
// The other parts are template parameters:
//   Predictor: compress(), decompress() and set_error_limit() of predictor.hpp.
//   ImageSource: Sample read(const Position &) const;
//   ImageSink:   void write(const Position &, Sample);
//   LimitSource: std::uint32_t read(const Slot &) const; the value that the user gives for an
//                error limit slot, used with periodic error limit updating only.
//   The encoders, decoders and bit streams of entropy_interface.hpp.

#include <ccsds123x0b2/core/array_view.hpp>
#include <ccsds123x0b2/core/entropy_interface.hpp>
#include <ccsds123x0b2/core/fifo.hpp>
#include <ccsds123x0b2/core/sample_values.hpp>
#include <ccsds123x0b2/core/sequence.hpp>
#include <ccsds123x0b2/core/status.hpp>
#include <ccsds123x0b2/core/symbol.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds123 {

/// Compression, predictor side: produces the element of the entropy coder input sequence at one
/// slot.
///
/// @param[in,out] predictor the predictor.
/// @param[in] slot the place in the sequence.
/// @param[in] image the input samples.
/// @param[in] limits the periodic error limit values.
/// @param[out] symbol the element; valid when Status::Ok is returned.
/// @return Status::Ok, or what the predictor reports about the sample or the error limit.
template <typename Predictor, typename ImageSource, typename LimitSource>
[[nodiscard]] Status produce_symbol(Predictor &predictor, const Slot &slot,
                                    const ImageSource &image, const LimitSource &limits,
                                    Symbol &symbol) noexcept {
    symbol.slot = slot;
    if (slot.kind == SlotKind::MappedIndex) {
        SampleValues values;
        const Status status = predictor.compress(slot.at, image.read(slot.at), values);
        symbol.value = values.mapped_index;
        return status;
    }
    symbol.value = limits.read(slot);
    return predictor.set_error_limit(slot.kind, slot.at.z, symbol.value);
}

/// Decompression, predictor side: consumes one element of the sequence.
///
/// @param[in,out] predictor the predictor.
/// @param[in] symbol the element.
/// @param[in,out] image receives the reconstructed sample of a mapped index.
/// @return Status::Ok, or what the predictor reports about the value.
template <typename Predictor, typename ImageSink>
[[nodiscard]] Status consume_symbol(Predictor &predictor, const Symbol &symbol,
                                    ImageSink &image) noexcept {
    if (symbol.slot.kind != SlotKind::MappedIndex) {
        return predictor.set_error_limit(symbol.slot.kind, symbol.slot.at.z, symbol.value);
    }
    SampleValues values;
    const Status status = predictor.decompress(symbol.slot.at, symbol.value, values);
    if (status == Status::Ok) {
        image.write(symbol.slot.at, values.reconstructed);
    }
    return status;
}

/// Compresses the body: every element of the sequence, then what the encoder keeps pending. The
/// fill bits up to the output word boundary are not written (see append_fill_bits).
///
/// @param[in,out] predictor an initialized predictor.
/// @param[in,out] cursor a cursor on the sequence; it is moved to the start first.
/// @param[in] image the input samples.
/// @param[in] limits the periodic error limit values.
/// @param[in,out] encoder an initialized entropy encoder.
/// @param[in,out] sink the compressed image.
/// @return Status::Ok, or the first error of the predictor.
template <typename Predictor, typename ImageSource, typename LimitSource, typename Encoder,
          typename Sink>
[[nodiscard]] Status compress_body(Predictor &predictor, SequenceCursor &cursor,
                                   const ImageSource &image, const LimitSource &limits,
                                   Encoder &encoder, Sink &sink) noexcept {
    static_assert(is_bit_sink<Sink>::value, "see entropy_interface.hpp");
    SymbolQueue queue;
    cursor.seek_first();
    do {
        Symbol symbol;
        const Status status = produce_symbol(predictor, cursor.slot(), image, limits, symbol);
        if (status != Status::Ok) {
            return status;
        }
        queue.push(symbol);
        encoder.encode(queue.pop(), sink);
    } while (cursor.advance());
    encoder.finish(sink);
    return Status::Ok;
}

/// Decompresses the body with a forward entropy decoder.
///
/// @param[in,out] predictor an initialized predictor.
/// @param[in,out] cursor a cursor on the sequence; it is moved to the start first.
/// @param[in,out] decoder an initialized forward entropy decoder.
/// @param[in,out] source the compressed image, positioned at the start of the body.
/// @param[in,out] image receives the reconstructed samples.
/// @return Status::Ok, Status::TruncatedData, or the first error of the decoder or predictor.
template <typename Predictor, typename Decoder, typename Source, typename ImageSink>
[[nodiscard]] Status decompress_body(Predictor &predictor, SequenceCursor &cursor, Decoder &decoder,
                                     Source &source, ImageSink &image) noexcept {
    static_assert(is_bit_source<Source>::value, "see entropy_interface.hpp");
    SymbolQueue queue;
    cursor.seek_first();
    do {
        Symbol decoded;
        decoded.slot = cursor.slot();
        Status status = decoder.decode(decoded.slot, source, decoded.value);
        if (source.overrun()) {
            return Status::TruncatedData;
        }
        if (status != Status::Ok) {
            return status;
        }
        queue.push(decoded);
        status = consume_symbol(predictor, queue.pop(), image);
        if (status != Status::Ok) {
            return status;
        }
    } while (cursor.advance());
    const Status status = decoder.finish(source);
    return source.overrun() ? Status::TruncatedData : status;
}

/// First pass of hybrid decompression: decodes the whole body, from its end, into a buffer.
///
/// @param[in,out] cursor a cursor on the sequence; it is moved to the end first.
/// @param[in,out] decoder an initialized backward entropy decoder.
/// @param[in,out] source the compressed image, positioned after its last bit.
/// @param[out] values entry i receives the value of the slot of index i; at least
///             cursor.length() entries.
/// @return Status::Ok, Status::InsufficientMemory, Status::TruncatedData, or the first error of
///         the decoder.
template <typename Decoder, typename Source>
[[nodiscard]] Status decode_body_backward(SequenceCursor &cursor, Decoder &decoder, Source &source,
                                          ArrayView<std::uint32_t> values) noexcept {
    static_assert(is_backward_bit_source<Source>::value, "see entropy_interface.hpp");
    if (values.size() < cursor.length()) {
        return Status::InsufficientMemory;
    }
    Status status = decoder.begin(source);
    cursor.seek_last();
    bool more = true;
    while (status == Status::Ok && more && !source.overrun()) {
        status = decoder.decode_previous(cursor.slot(), source,
                                         values[static_cast<std::size_t>(cursor.index())]);
        more = cursor.retreat();
    }
    if (status == Status::Ok && !source.overrun()) {
        status = decoder.finish(source);
    }
    return source.overrun() ? Status::TruncatedData : status;
}

/// Second pass of hybrid decompression: runs the predictor over the decoded values.
///
/// @param[in,out] predictor an initialized predictor.
/// @param[in,out] cursor a cursor on the sequence; it is moved to the start first.
/// @param[in] values entry i holds the value of the slot of index i; at least cursor.length()
///            entries.
/// @param[in,out] image receives the reconstructed samples. A sample may be written over the
///                memory that held its mapped index, if the image keeps both, because each
///                value is read before its sample is written.
/// @return Status::Ok, or the first error of the predictor.
template <typename Predictor, typename ImageSink>
[[nodiscard]] Status reconstruct_body(Predictor &predictor, SequenceCursor &cursor,
                                      ArrayView<const std::uint32_t> values,
                                      ImageSink &image) noexcept {
    cursor.seek_first();
    do {
        Symbol symbol;
        symbol.slot = cursor.slot();
        symbol.value = values[static_cast<std::size_t>(cursor.index())];
        const Status status = consume_symbol(predictor, symbol, image);
        if (status != Status::Ok) {
            return status;
        }
    } while (cursor.advance());
    return Status::Ok;
}

/// Appends the zero fill bits that make the compressed image a multiple of the output word.
/// @req 5.4.3.2.4.4 5.4.3.3.5.4.5 5.4.3.4.3.2
///
/// @param[in,out] sink a sink whose bit count covers the whole compressed image, header included.
/// @param[in] output_word_size B in bytes, 1 to 8.
template <typename Sink> void append_fill_bits(Sink &sink, unsigned output_word_size) noexcept {
    static_assert(is_bit_sink<Sink>::value, "see entropy_interface.hpp");
    const unsigned word_bits = 8U * output_word_size;
    const auto excess = static_cast<unsigned>(sink.bit_count() % word_bits);
    unsigned missing = excess == 0U ? 0U : word_bits - excess;
    while (missing > 0U) { // at most two turns: missing < 64
        const unsigned count = missing < 32U ? missing : 32U;
        sink.write_bits(0U, count);
        missing -= count;
    }
}

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_PIPELINE_HPP
