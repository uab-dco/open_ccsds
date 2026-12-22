// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Small pieces shared by the output functions and the harnesses of ccsds121x0b3. Test code, not
// library code.
#ifndef CCSDS121X0B3_FUZZ_OUTPUT_SUPPORT_HPP
#define CCSDS121X0B3_FUZZ_OUTPUT_SUPPORT_HPP

#include <ccsds121x0b3/core/id_table.hpp>
#include <ccsds121x0b3/core/status.hpp>

#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing121 {

/// @param[in] status a status of a reading function other than Status::Ok.
/// @return its name in the outputs.
[[nodiscard]] inline std::string refusal_name(ccsds121::Status status) {
    require(status == ccsds121::Status::TruncatedData ||
            status == ccsds121::Status::InvalidCodedData);
    return status == ccsds121::Status::TruncatedData ? "truncated" : "invalid";
}

/// @param[in] bytes a stream.
/// @param[in] bits the number of bits of the stream, at most 8 * bytes.size().
/// @return the bits as the characters '0' and '1'.
[[nodiscard]] inline std::string bits_text(std::span<const std::uint8_t> bytes, std::size_t bits) {
    std::string text;
    for (std::size_t i = 0; i < bits; ++i) {
        text.push_back(stream_bit(bytes, i) != 0U ? '1' : '0');
    }
    return text;
}

/// @param[in] option an option of the code.
/// @return its name in the outputs: "zero-block", "second-extension", "k0" (the FS option) to
///         "k29", "no-compression".
[[nodiscard]] inline std::string option_name(const ccsds121::Option &option) {
    switch (option.kind) {
    case ccsds121::OptionKind::ZeroBlock:
        return "zero-block";
    case ccsds121::OptionKind::SecondExtension:
        return "second-extension";
    case ccsds121::OptionKind::Split:
        return "k" + std::to_string(option.k);
    case ccsds121::OptionKind::NoCompression:
        break;
    }
    return "no-compression";
}

} // namespace testing121

#endif // CCSDS121X0B3_FUZZ_OUTPUT_SUPPORT_HPP
