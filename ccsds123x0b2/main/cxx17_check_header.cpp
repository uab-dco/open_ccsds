// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shows that the header module compiles as strict C++17 (see ../CMakeLists.txt): this program
// includes both headers and instantiates their templates. Running it writes the header of a
// small image and reads it back.
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds123x0b2/core/header_reader.hpp>
#include <ccsds123x0b2/core/header_writer.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

static_assert(__cplusplus == 201703L, "the core check is compiled as strict C++17");

namespace {

using ccsds123::Status;

constexpr std::size_t kRoom = 64;

/// A byte buffer with the members of a bit sink and of a forward bit source, a bit at a time.
class Buffer {
  public:
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the signature of a bit sink
    void write_bits(std::uint32_t value, unsigned count) noexcept {
        for (unsigned i = count; i > 0U; --i) {
            if (written_ < 8U * kRoom && ((value >> (i - 1U)) & 1U) != 0U) {
                bytes_[written_ / 8U] =
                    static_cast<std::uint8_t>(bytes_[written_ / 8U] | (0x80U >> (written_ % 8U)));
            }
            ++written_;
        }
    }

    [[nodiscard]] std::uint64_t bit_count() const noexcept { return written_; }

    [[nodiscard]] std::uint32_t peek_bits(unsigned count) const noexcept {
        std::uint32_t value = 0;
        for (std::uint64_t at = read_; at < read_ + count; ++at) {
            const bool bit =
                at < written_ && at < 8U * kRoom && (bytes_[at / 8U] & (0x80U >> (at % 8U))) != 0U;
            value = (value << 1U) | (bit ? 1U : 0U);
        }
        return value;
    }

    void skip_bits(unsigned count) noexcept { read_ += count; }

    [[nodiscard]] bool overrun() const noexcept { return read_ > written_; }

    void rewind() noexcept { read_ = 0; }

  private:
    std::array<std::uint8_t, kRoom> bytes_ = {};
    std::uint64_t written_ = 0;
    std::uint64_t read_ = 0;
};

/// @return whether a header with one table survives writing and reading.
bool round_trip() {
    const std::array<ccsds123::BandParams, 2> bands = {};
    const std::array<std::uint32_t, 2> elements = {3U, 5U};
    ccsds123::ImageParams image;
    image.nx = 3U;
    image.ny = 2U;
    image.nz = 2U;
    ccsds123::PredictorParams predictor;
    predictor.bands = ccsds123::ArrayView<const ccsds123::BandParams>(bands.data(), bands.size());
    const ccsds123::EncodingParams encoding;
    ccsds123::SupplementaryTable table;
    table.structure = ccsds123::TableStructure::OneDimensional;
    table.bit_depth = 3U;
    table.elements = ccsds123::ArrayView<const std::uint32_t>(elements.data(), elements.size());
    ccsds123::HeaderParams header;
    header.supplementary_tables =
        ccsds123::ArrayView<const ccsds123::SupplementaryTable>(&table, 1U);
    if (ccsds123::validate_header_params(image, predictor, encoding, header) != Status::Ok) {
        return false;
    }
    Buffer buffer;
    ccsds123::write_header(image, predictor, encoding, header, buffer);

    ccsds123::HeaderSizes sizes;
    if (ccsds123::read_header_sizes(buffer, sizes) != Status::Ok ||
        sizes.supplementary_element_count != elements.size()) {
        return false;
    }
    buffer.rewind();
    std::array<ccsds123::BandParams, 2> read_bands = {};
    std::array<ccsds123::SupplementaryTable, 1> read_tables = {};
    std::array<std::uint32_t, 2> read_elements = {};
    ccsds123::HeaderMemory memory;
    memory.bands = ccsds123::ArrayView<ccsds123::BandParams>(read_bands.data(), 2U);
    memory.tables = ccsds123::ArrayView<ccsds123::SupplementaryTable>(read_tables.data(), 1U);
    memory.table_elements = ccsds123::ArrayView<std::uint32_t>(read_elements.data(), 2U);
    ccsds123::ImageParams read_image;
    ccsds123::PredictorParams read_predictor;
    ccsds123::EncodingParams read_encoding;
    ccsds123::HeaderParams read_header;
    return ccsds123::read_header(buffer, memory, read_image, read_predictor, read_encoding,
                                 read_header) == Status::Ok &&
           read_image.nz == image.nz && read_elements == elements;
}

} // namespace

int main() { return round_trip() ? 0 : 1; }
