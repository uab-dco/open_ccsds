// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// A coder that does not compress, with the three interfaces of core/entropy_interface.hpp: every
// element of the sequence is written with its full width (D, DA or DR bits), and the body ends
// with a '1' bit, which lets the backward decoder find it behind the fill bits. It lets the
// predictor harnesses run the whole pipeline, in both decompression forms, before and without the
// real entropy coders. Not part of any standard. Test code.
#ifndef CCSDS123X0B2_FUZZ_RAW_CODER_HPP
#define CCSDS123X0B2_FUZZ_RAW_CODER_HPP

#include <ccsds123x0b2/core/status.hpp>
#include <ccsds123x0b2/core/symbol.hpp>

#include <cstdint>

namespace testing123 {

/// The widths of the three kinds of element.
struct RawWidths {
    unsigned mapped_index = 16;  ///< D
    unsigned absolute_limit = 1; ///< DA
    unsigned relative_limit = 1; ///< DR

    [[nodiscard]] unsigned of(ccsds123::SlotKind kind) const {
        if (kind == ccsds123::SlotKind::MappedIndex) {
            return mapped_index;
        }
        return kind == ccsds123::SlotKind::AbsoluteErrorLimit ? absolute_limit : relative_limit;
    }
};

class RawEncoder {
  public:
    explicit RawEncoder(const RawWidths &widths) : widths_(widths) {}

    template <typename Sink> void encode(const ccsds123::Symbol &symbol, Sink &sink) {
        sink.write_bits(symbol.value, widths_.of(symbol.slot.kind)); // the sink checks the width
    }

    template <typename Sink> void finish(Sink &sink) { sink.write_bits(1U, 1U); }

  private:
    RawWidths widths_;
};

class RawDecoder {
  public:
    explicit RawDecoder(const RawWidths &widths) : widths_(widths) {}

    template <typename Source>
    ccsds123::Status decode(const ccsds123::Slot &slot, Source &source, std::uint32_t &value) {
        const unsigned width = widths_.of(slot.kind);
        value = source.peek_bits(width);
        source.skip_bits(width);
        return ccsds123::Status::Ok;
    }

    template <typename Source> ccsds123::Status finish(Source &source) {
        const std::uint32_t end = source.peek_bits(1U);
        source.skip_bits(1U);
        return end == 1U ? ccsds123::Status::Ok : ccsds123::Status::InvalidCodedData;
    }

  private:
    RawWidths widths_;
};

class RawBackwardDecoder {
  public:
    explicit RawBackwardDecoder(const RawWidths &widths) : widths_(widths) {}

    template <typename Source> ccsds123::Status begin(Source &source) {
        for (unsigned i = 0; i < 64U; ++i) { // fewer than 64 fill bits
            const std::uint32_t bit = source.peek_bits_backward(1U);
            source.skip_bits_backward(1U);
            if (bit == 1U) {
                return ccsds123::Status::Ok;
            }
        }
        return ccsds123::Status::InvalidCodedData;
    }

    template <typename Source>
    ccsds123::Status decode_previous(const ccsds123::Slot &slot, Source &source,
                                     std::uint32_t &value) {
        const unsigned width = widths_.of(slot.kind);
        value = source.peek_bits_backward(width);
        source.skip_bits_backward(width);
        return ccsds123::Status::Ok;
    }

    template <typename Source> ccsds123::Status finish(Source & /*source*/) {
        return ccsds123::Status::Ok;
    }

  private:
    RawWidths widths_;
};

} // namespace testing123

#endif // CCSDS123X0B2_FUZZ_RAW_CODER_HPP
