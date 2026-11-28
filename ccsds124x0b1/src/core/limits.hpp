// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_LIMITS_HPP
#define CCSDS124X0B1_CORE_LIMITS_HPP

// Hardware-ready core (C++17). Ranges of the inputs and parameters of CCSDS 124.0-B-1, each with
// the clause that sets it.

#include <cstdint>

namespace ccsds124 {

/// @req 3.2 Smallest input vector length F, in bits.
inline constexpr std::uint32_t kMinVectorLength = 1U;
/// @req 3.2 Largest input vector length F, in bits: 2^16 - 1.
inline constexpr std::uint32_t kMaxVectorLength = 65535U;
/// @req 3.3.2 Largest minimum required effective robustness level R_t; the smallest is 0.
inline constexpr unsigned kMaxRobustness = 7U;
/// @req 5.3.2.2 Largest effective robustness level V_t; the smallest is 0.
inline constexpr unsigned kMaxEffectiveRobustness = 15U;
/// @req 5.3.3.1 Number of bits of the field BIT_4(V_t).
inline constexpr unsigned kEffectiveRobustnessBits = 4U;
/// @req 5.2.2 Largest integer that COUNT can code; the smallest is 1.
inline constexpr std::uint32_t kMaxCountValue = 65535U;

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_LIMITS_HPP
