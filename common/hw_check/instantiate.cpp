// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Build check, never run: instantiates every template of the hardware-ready part of common
// (src/hw/) so that the target common_hw_cxx17 compiles their bodies strictly as C++17, with a
// sink and a source of the plainest kind. Add every new hardware-ready template here. This file
// sees only src/hw/ (see common/CMakeLists.txt).
#include <common/hw/bit_packer.hpp>
#include <common/hw/bit_unpacker.hpp>
#include <common/hw/word.hpp>

#include <cstdint>

namespace common_hw_check {

/// A sink and a source of one word.
struct Port {
    std::uint64_t word;
    void put_word(std::uint64_t value) noexcept { word = value; }
    [[nodiscard]] common::hw::SourceWord get_word() const noexcept {
        return common::hw::SourceWord{word, common::hw::kWordBits};
    }
};

/// Packs one field into a one-word port and unpacks it.
///
/// @param[in] value the field, below 2^n.
/// @param[in] n field width, 0 to 64.
/// @return the field as unpacked.
// External linkage on purpose: an unused internal function would be a warning of its own.
// NOLINTNEXTLINE(misc-use-internal-linkage)
std::uint64_t round_trip(std::uint64_t value, unsigned n) noexcept;

std::uint64_t round_trip(std::uint64_t value, unsigned n) noexcept {
    Port port{0};
    common::hw::BitPacker packer;
    packer.push(value, n, port);
    static_cast<void>(packer.flush(port));
    common::hw::BitUnpacker unpacker;
    const std::uint64_t result = unpacker.peek(n, port);
    unpacker.consume(n, port);
    return unpacker.overrun() || unpacker.bit_count() != packer.bit_count() ? 0U : result;
}

} // namespace common_hw_check
