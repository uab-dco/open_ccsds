// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_STREAM_INTERFACE_HPP
#define CCSDS124X0B1_CORE_STREAM_INTERFACE_HPP

// Hardware-ready core (C++17). The bit streams that the core writes to and reads from. Both are
// template parameters: the traits below check the member functions, and this comment gives their
// meaning. The core has no bit packer of its own and knows no bytes: an output vector o_t is a
// string of bits of any length (5.3.1). fuzz/simple_bit_stream.hpp is a deliberately simple
// implementation of both, which also serves as their definition in code.
//
// The first bit written or read is the first bit transmitted (1.6.1). Counts are 0 to 32 bits per
// call; longer fields take several calls.
//
// Bit sink (compression):
//   void write_bits(std::uint32_t value, unsigned count);
//       Appends the count-bit unsigned integer value, most significant bit first. The caller
//       guarantees value < 2^count. A sink that runs out of room drops what does not fit and
//       remembers it; whoever owns the sink checks that.
//   std::uint64_t bit_count() const;
//       The number of bits written so far, including any that were dropped.
//
// Bit source (decompression):
//   std::uint32_t peek_bits(unsigned count) const;
//       The next count bits as an unsigned integer, the first of them most significant. Bits
//       past the end of the stream read as zero.
//   void skip_bits(unsigned count);
//       Consumes count bits.
//   bool overrun() const;
//       True, for good, once more bits were consumed than the stream holds.
//   std::uint64_t bit_count() const;
//       The number of bits consumed so far.
//
// Close to the traits of ccsds123x0b2, whose source has no bit_count().

#include <cstdint>
#include <type_traits>
#include <utility>

namespace ccsds124 {

/// True when T has the members of a bit sink.
template <typename T, typename = void> struct is_bit_sink : std::false_type {};
template <typename T>
struct is_bit_sink<T, std::void_t<decltype(std::declval<T &>().write_bits(std::uint32_t{}, 0U)),
                                  decltype(std::uint64_t{std::declval<const T &>().bit_count()})>>
    : std::true_type {};

/// True when T has the members of a bit source.
template <typename T, typename = void> struct is_bit_source : std::false_type {};
template <typename T>
struct is_bit_source<T,
                     std::void_t<decltype(std::uint32_t{std::declval<const T &>().peek_bits(0U)}),
                                 decltype(std::declval<T &>().skip_bits(0U)),
                                 decltype(bool{std::declval<const T &>().overrun()}),
                                 decltype(std::uint64_t{std::declval<const T &>().bit_count()})>>
    : std::true_type {};

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_STREAM_INTERFACE_HPP
