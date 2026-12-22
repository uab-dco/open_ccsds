// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_reference_selftest. The input only selects a hand-worked case of the
// reference model (reference/):
//
//   offset 0, size 1   case number, taken modulo the number of cases (output_reference_selftest.hpp
//                      lists them); an empty input is case 0.
//
// The remaining bytes are ignored. Hand-made inputs are the one-byte files of
// sample/in/fuzz_reference_selftest/manual, named by the sha256 of their content.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_REFERENCE_SELFTEST_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_REFERENCE_SELFTEST_HPP

#include <cstddef>
#include <cstdint>
#include <span>

namespace inputfmt::reference_selftest {

/// @param[in] bytes the input of the harness.
/// @return the case number, before the modulo.
inline std::size_t case_number(std::span<const std::uint8_t> bytes) {
    return bytes.empty() ? 0U : static_cast<std::size_t>(bytes[0]);
}

} // namespace inputfmt::reference_selftest

#endif // CCSDS122X0B2_FUZZ_FORMAT_REFERENCE_SELFTEST_HPP
