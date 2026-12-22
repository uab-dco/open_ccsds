// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_BIT_SINK_HPP
#define CCSDS122X0B2_CORE_BIT_SINK_HPP

// Hardware-ready core (C++17). The bit sink that the coders write to. It is a template parameter:
// the trait below checks the member functions and this comment gives their meaning. The core has
// no bit packer of its own and knows no bytes; fuzz/simple_bit_stream.hpp is a deliberately simple
// implementation that also serves as the definition in code, and LimitedSink (segment_encoder.hpp)
// is the one that enforces SegByteLimit.
//
// The first bit written is the first bit transmitted. Counts are 0 to 32 bits per call.
//
//   void write_bits(std::uint32_t value, unsigned count);
//       Appends the count-bit unsigned integer value, most significant bit first. The caller
//       guarantees value < 2^count. A sink that cannot take more bits drops what does not fit.
//   std::uint64_t bit_count() const;
//       The number of bits accepted so far.
//   bool full() const;
//       True once the sink takes no more bits, so that an encoder may stop early. A sink of
//       unlimited size returns false.

#include <cstdint>
#include <type_traits>
#include <utility>

namespace ccsds122 {

/// True when T has the members of a bit sink.
template <typename T, typename = void> struct is_bit_sink : std::false_type {};
template <typename T>
struct is_bit_sink<T, std::void_t<decltype(std::declval<T &>().write_bits(std::uint32_t{}, 0U)),
                                  decltype(std::uint64_t{std::declval<const T &>().bit_count()}),
                                  decltype(bool{std::declval<const T &>().full()})>>
    : std::true_type {};

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_BIT_SINK_HPP
