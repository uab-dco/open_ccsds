// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_ENTROPY_INTERFACE_HPP
#define CCSDS123X0B2_CORE_ENTROPY_INTERFACE_HPP

// Hardware-ready core (C++17). The interfaces of the entropy coders, in both directions, and of
// the bit streams they use. Every one of them is a template parameter: the traits below check the
// member functions, and this comment gives their meaning. The core has no bit packer of its own.
// fuzz/simple_bit_stream.hpp is a deliberately simple implementation of the three streams, which
// also serves as their definition in code.
//
// In all three streams bit 0 of the compressed image is the most significant bit of its first
// byte (1.6.3). Counts are 0 to 32 bits per call; longer fields take several calls.
//
// Bit sink (compression):
//   void write_bits(std::uint32_t value, unsigned count);
//       Appends the count-bit unsigned integer value, most significant bit first. The caller
//       guarantees value < 2^count. A sink that runs out of room drops what does not fit and
//       remembers it; whoever owns the sink checks that after the compressed image is complete.
//   std::uint64_t bit_count() const;
//       The number of bits written so far, including any that were dropped.
//
// Bit source, forward (decompression with the sample-adaptive and block-adaptive coders):
//   std::uint32_t peek_bits(unsigned count) const;
//       The next count bits as an unsigned integer, the first of them most significant. Bits
//       past the end of the stream read as zero.
//   void skip_bits(unsigned count);
//       Consumes count bits.
//   bool overrun() const;
//       True, for good, once more bits were consumed than the stream holds.
//
// Bit source, backward (decompression with the hybrid coder, 5.4.3.3.1). The position starts
// after the last bit of the compressed image.
//   std::uint32_t peek_bits_backward(unsigned count) const;
//       The count bits just before the position, as an unsigned integer in stream order: the bit
//       next to the position is the least significant one. Bits before the start of the stream
//       read as zero.
//   void skip_bits_backward(unsigned count);
//       Moves the position back by count bits.
//   bool overrun() const;
//       True, for good, once the position moved back past the start of what the source holds.
//
// The encoder, the forward decoder and the backward decoder of a coding method are three distinct
// types (the member names finish overlap).
//
// Entropy encoder. It is initialized by its own init function, with its parameters and memory,
// before the first symbol. It consumes the entropy coder input sequence in order.
//   template <typename Sink> void encode(const Symbol &symbol, Sink &sink);
//       Consumes one symbol and writes the bits that are ready, possibly none. The symbol is
//       valid: its value fits in D, DA or DR bits (see symbol.hpp).
//   template <typename Sink> void finish(Sink &sink);
//       After the last symbol: writes everything of the body that is still pending, such as the
//       padding and last coded data set of the block-adaptive coder or the compressed image tail
//       of the hybrid coder up to its final '1' bit (5.4.3.3.5.4.4). It does NOT write the fill
//       bits up to the output word boundary; append_fill_bits of pipeline.hpp does that for all
//       three coders.
//
// Entropy decoder, forward (sample-adaptive and block-adaptive).
//   template <typename Source> Status decode(const Slot &slot, Source &source,
//                                            std::uint32_t &value);
//       Decodes the value of the next element of the sequence, which is at `slot`. Returns
//       Status::InvalidCodedData for bits that no encoder produces and that it can tell apart;
//       whether the source ran out is checked by the pipeline through source.overrun(). The
//       value returned with Status::Ok fits in the width of the slot kind, or the predictor
//       rejects it.
//   template <typename Source> Status finish(Source &source);
//       After the last element: checks and consumes whatever of the body follows it, except the
//       fill bits up to the output word boundary.
//
// Entropy decoder, backward (hybrid).
//   template <typename Source> Status begin(Source &source);
//       Reads the compressed image tail (5.4.3.3.5.4), starting with the fill bits.
//   template <typename Source> Status decode_previous(const Slot &slot, Source &source,
//                                                     std::uint32_t &value);
//       Decodes the value of the element at `slot`; calls are made for the slots of the sequence
//       in reverse order, from the last one to the first.
//   template <typename Source> Status finish(Source &source);
//       After the first element of the sequence: the final checks.

#include <ccsds123x0b2/core/status.hpp>
#include <ccsds123x0b2/core/symbol.hpp>

#include <cstdint>
#include <type_traits>
#include <utility>

namespace ccsds123 {

/// True when T has the members of a bit sink.
template <typename T, typename = void> struct is_bit_sink : std::false_type {};
template <typename T>
struct is_bit_sink<T, std::void_t<decltype(std::declval<T &>().write_bits(std::uint32_t{}, 0U)),
                                  decltype(std::uint64_t{std::declval<const T &>().bit_count()})>>
    : std::true_type {};

/// True when T has the members of a forward bit source.
template <typename T, typename = void> struct is_bit_source : std::false_type {};
template <typename T>
struct is_bit_source<T,
                     std::void_t<decltype(std::uint32_t{std::declval<const T &>().peek_bits(0U)}),
                                 decltype(std::declval<T &>().skip_bits(0U)),
                                 decltype(bool{std::declval<const T &>().overrun()})>>
    : std::true_type {};

/// True when T has the members of a backward bit source.
template <typename T, typename = void> struct is_backward_bit_source : std::false_type {};
template <typename T>
struct is_backward_bit_source<
    T, std::void_t<decltype(std::uint32_t{std::declval<const T &>().peek_bits_backward(0U)}),
                   decltype(std::declval<T &>().skip_bits_backward(0U)),
                   decltype(bool{std::declval<const T &>().overrun()})>> : std::true_type {};

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_ENTROPY_INTERFACE_HPP
