// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shows that the block-adaptive coder and its adapter compile as strict C++17 (see
// ../CMakeLists.txt) and does a small round trip through the adapter. The headers of the
// self-contained coder come first, so that they are also shown to need nothing else of the
// project.
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds123x0b2/block_adaptive/decoder.hpp>
#include <ccsds123x0b2/block_adaptive/encoder.hpp>

#include <ccsds123x0b2/core/block_adaptive_coder.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

static_assert(__cplusplus == 201703L, "the module check is compiled as strict C++17");

namespace {

/// A bit stream in fixed memory, one bit per element: sink and forward source.
class ArrayStream {
  public:
    void write_bits(std::uint32_t value, unsigned count) noexcept {
        for (unsigned i = 0; i < count && size_ < bits_.size(); ++i) {
            bits_[size_] = ((value >> (count - 1U - i)) & 1U) != 0U;
            ++size_;
        }
    }
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return size_; }
    [[nodiscard]] std::uint32_t peek_bits(unsigned count) const noexcept {
        std::uint32_t value = 0U;
        for (unsigned i = 0; i < count; ++i) {
            const std::size_t at = position_ + i;
            value = (value << 1U) | (at < size_ && bits_[at] ? 1U : 0U);
        }
        return value;
    }
    void skip_bits(unsigned count) noexcept { position_ += count; }
    [[nodiscard]] bool overrun() const noexcept { return position_ > size_; }
    [[nodiscard]] std::size_t position() const noexcept { return position_; }

  private:
    std::array<bool, 4096> bits_{};
    std::size_t size_ = 0;
    std::size_t position_ = 0;
};

/// @return the value of element i of a sequence with zero runs, small and large values.
std::uint32_t element(std::uint32_t i) noexcept {
    if (i < 40U) {
        return 0U;
    }
    return i < 60U ? i % 3U : (i * 2654435761U) >> 20U;
}

/// @return whether a round trip of 100 values through the adapter gives them back.
bool run_adapter() {
    ccsds123::ImageParams image;
    image.dynamic_range = 12U;
    ccsds123::EncodingParams encoding;
    encoding.coder = ccsds123::EntropyCoderType::BlockAdaptive;
    encoding.block_adaptive.block_size = 8U;
    ccsds123::BlockAdaptiveEncoder encoder;
    ccsds123::BlockAdaptiveDecoder decoder;
    if (encoder.init(image, encoding) != ccsds123::Status::Ok ||
        decoder.init(image, encoding, 100U) != ccsds123::Status::Ok) {
        return false;
    }
    ArrayStream stream;
    for (std::uint32_t i = 0; i < 100U; ++i) {
        ccsds123::Symbol symbol;
        symbol.value = element(i);
        encoder.encode(symbol, stream);
    }
    encoder.finish(stream);
    for (std::uint32_t i = 0; i < 100U; ++i) {
        std::uint32_t value = 0U;
        if (decoder.decode(ccsds123::Slot{}, stream, value) != ccsds123::Status::Ok ||
            value != element(i)) {
            return false;
        }
    }
    return decoder.finish(stream) == ccsds123::Status::Ok &&
           stream.position() == stream.bit_count();
}

} // namespace

int main() { return run_adapter() ? 0 : 1; }
