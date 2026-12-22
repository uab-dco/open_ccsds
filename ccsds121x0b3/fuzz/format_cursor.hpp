// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The reader of the fields of a harness input and the fields themselves, shared by the input
// formats of ccsds121x0b3. Nothing here uses the core. Numbers are little endian. Parsing never
// fails: bytes past the end of the input read as zero. Test code, not library code.
#ifndef CCSDS121X0B3_FUZZ_FORMAT_CURSOR_HPP
#define CCSDS121X0B3_FUZZ_FORMAT_CURSOR_HPP

#include "../../common/fuzz/format_field.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::spec {

inline constexpr Field kByte{.offset = 0, .size = 1};
inline constexpr Field kHalf{.offset = 0, .size = 2};
inline constexpr Field kWord{.offset = 0, .size = 4};
inline constexpr Field kLong{.offset = 0, .size = 8};

/// Reads the fields of an input one after another.
class Cursor {
  public:
    /// @param[in] data the whole input; it must outlive the cursor.
    explicit Cursor(std::span<const std::uint8_t> data) : data_(data) {}

    /// @param[in] field a field with offset 0.
    /// @return its value at the cursor, which moves past it.
    std::uint64_t next(const Field &field) {
        const std::uint64_t value = get(data_, position_, field);
        position_ += field.size;
        return value;
    }

    /// @return what has not been read, possibly nothing.
    [[nodiscard]] std::span<const std::uint8_t> rest() const {
        const Region tail = tail_region(data_.size(), position_);
        return data_.subspan(tail.start, tail.size);
    }

  private:
    std::span<const std::uint8_t> data_;
    std::size_t position_ = 0;
};

/// Appends a field to the input being built.
///
/// @param[in,out] out the input.
/// @param[in] field a field with offset 0.
/// @param[in] value the value, at most max_value(field).
inline void append(std::vector<std::uint8_t> &out, const Field &field, std::uint64_t value) {
    put(out, out.size(), field, value);
}

} // namespace inputfmt::spec

#endif // CCSDS121X0B3_FUZZ_FORMAT_CURSOR_HPP
