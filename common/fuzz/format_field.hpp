// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shared pieces of the harness input formats (format_*.hpp). A format is a sequence of
// fixed-size fields, each with an explicit offset and size inside its record, stored as
// little endian bytes. Fields are read and written one at a time, never by copying a
// struct, so neither padding nor the byte order of the host matters. Test code, not
// library code: the STL is used freely.
//
// Variable-length formats are built from three pieces: a fixed header whose fields have
// compile-time offsets (checked with tiles() in a static_assert); optionally a region whose
// length is stored in a prefix field (prefixed_region(), clamped to what remains); and a tail
// whose length is stored nowhere (tail_region(): total size minus where it starts). Parsing is
// total: every byte string, the empty one included, parses to something, with bytes past the
// end reading as zero and out-of-range values reduced by modulo or clamped.
#ifndef COMMON_FUZZ_FORMAT_FIELD_HPP
#define COMMON_FUZZ_FORMAT_FIELD_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <vector>

namespace inputfmt {

/// A fixed-size field of a record.
struct Field {
    std::size_t offset; ///< bytes from the start of the record
    std::size_t size;   ///< bytes, 1 to 8
};

/// True when the fields follow one another without gaps or overlaps from offset 0, in the
/// order given, and together are exactly `record_size` bytes long.
///
/// @param[in] fields the fields of a record, in order.
/// @param[in] record_size the size of the record (or of its fixed part) in bytes.
/// @return whether the fields tile the record.
template <std::size_t N>
[[nodiscard]] constexpr bool tiles(const std::array<Field, N> &fields,
                                   std::size_t record_size) noexcept {
    std::size_t next = 0;
    for (const Field &f : fields) {
        if (f.offset != next || f.size == 0 || f.size > 8) {
            return false;
        }
        next += f.size;
    }
    return next == record_size;
}

/// Largest value that fits in a field.
///
/// @param[in] f the field.
/// @return 2^(8 * size) - 1.
[[nodiscard]] constexpr std::uint64_t max_value(const Field &f) noexcept {
    return f.size >= 8 ? ~std::uint64_t{0} : (std::uint64_t{1} << (8U * f.size)) - 1U;
}

/// Reads a field. Bytes past the end of the input read as zero, so every input is valid.
///
/// @param[in] data the whole input.
/// @param[in] base offset of the start of the record in the input.
/// @param[in] f the field, relative to the record.
/// @return the field value (little endian).
[[nodiscard]] inline std::uint64_t get(std::span<const std::uint8_t> data, std::size_t base,
                                       const Field &f) noexcept {
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < f.size; ++i) {
        const std::size_t at = base + f.offset + i;
        if (at < data.size()) {
            value |= static_cast<std::uint64_t>(data[at]) << (8U * i);
        }
    }
    return value;
}

/// Writes a field into the input being built, growing it with zeros when needed. Aborts when
/// the value does not fit the field: a generator bug, never an input to tolerate.
///
/// @param[in,out] out the input being built.
/// @param[in] base offset of the start of the record in the input.
/// @param[in] f the field, relative to the record.
/// @param[in] value the value to store; at most max_value(f).
inline void put(std::vector<std::uint8_t> &out, std::size_t base, const Field &f,
                std::uint64_t value) {
    if (value > max_value(f)) {
        std::abort();
    }
    if (out.size() < base + f.offset + f.size) {
        out.resize(base + f.offset + f.size, 0);
    }
    for (std::size_t i = 0; i < f.size; ++i) {
        out[base + f.offset + i] = static_cast<std::uint8_t>(value >> (8U * i));
    }
}

/// A byte range of the input.
struct Region {
    std::size_t start; ///< offset in the input; never beyond the input size
    std::size_t size;  ///< bytes; start + size never beyond the input size
};

/// The variable tail of a format: everything after the fixed header (or after a previous
/// region). Its length is not stored anywhere: it is the total size minus the start. Total: an
/// input shorter than `start` gives an empty region.
///
/// @param[in] total_size size of the whole input.
/// @param[in] start offset where the tail begins.
/// @return the region, empty when the input ends before `start`.
[[nodiscard]] constexpr Region tail_region(std::size_t total_size, std::size_t start) noexcept {
    const std::size_t begin = start < total_size ? start : total_size;
    return Region{.start = begin, .size = total_size - begin};
}

/// A variable region announced by a length-prefix field. The region starts right after the
/// prefix field and holds min(stored length, bytes remaining), so a prefix that claims more
/// than what is left is clamped and the parser never fails. Whatever follows the region
/// (usually a tail_region) starts at start + size.
///
/// @param[in] data the whole input.
/// @param[in] base offset of the start of the record that holds the prefix.
/// @param[in] length_field the prefix field, relative to the record.
/// @return the region, possibly empty (also when the input is shorter than the prefix field).
[[nodiscard]] inline Region prefixed_region(std::span<const std::uint8_t> data, std::size_t base,
                                            const Field &length_field) noexcept {
    const Region rest = tail_region(data.size(), base + length_field.offset + length_field.size);
    const std::uint64_t stored = get(data, base, length_field);
    return Region{.start = rest.start,
                  .size = stored < rest.size ? static_cast<std::size_t>(stored) : rest.size};
}

/// Aborts when a serializer precondition does not hold.
///
/// @param[in] condition must be true.
inline void require(bool condition) {
    if (!condition) {
        std::abort();
    }
}

} // namespace inputfmt

#endif // COMMON_FUZZ_FORMAT_FIELD_HPP
