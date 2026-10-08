// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: BitWriter into a small buffer that is often too small (overflow), for both bit
// orders, compared step by step with the bit-by-bit reference.
//
// Input format (the layout is defined once, for parsing and for the sample generator, in
// format_bitio_writer.hpp):
//   byte 0   c: capacity of the buffer in bytes = c % 40 (0..39); bit 7 of c selects how the
//            script ends: 0 finish(), 1 finish_with_end_mark()
//   rest     write script, one operation after another, kind = opcode % 8:
//              0  write_bit(argument & 1)             1 operand byte
//              1  write_bits(value, n)                n = argument % 57; argument byte, then
//                                                     7 value bytes (little endian, masked)
//              2  align_to_byte                       no operand
//              3  write_bits(value, 56)               7 value bytes (little endian)
//              4  write_signed_bits(value, n)         like 1; the field is read as two's
//                                                     complement
//              5  write_unary(argument)               1 operand byte, 0..255
//              6  write_bytes                         1 length byte (% 12), then the bytes;
//                                                     returns false when not aligned (nothing
//                                                     written) or when they do not fit
//              7  write_bits(0, 0)                    no operand: a zero width field
//   A byte past the end of the input reads as zero.
// Properties: overflow() is true exactly when more bits than the capacity were written; the
// buffer is allocated with exactly the capacity (so sanitizers catch any store past it); the
// bytes inside the capacity equal the reference's; return values of write_bytes and of the
// finishing call match the reference.
#include <common/bitio.hpp>
#include <devtool/fuzz.hpp>

#include "bitio_reference.hpp"
#include "format_bitio_writer.hpp"

#include <span>
#include <vector>

namespace {

using inputfmt::bitio_writer::Input;
using inputfmt::bitio_writer::Kind;
using inputfmt::bitio_writer::Op;

template <common::BitOrder Order> class Run {
  public:
    explicit Run(unsigned capacity)
        : buffer_(capacity, 0), writer_(buffer_), model_(Order),
          cap_bits_(static_cast<std::size_t>(capacity) * 8) {}

    void op(const Op &o) {
        switch (o.kind) {
        case Kind::Bit:
            writer_.write_bit(o.value != 0);
            model_.put(o.value, 1);
            break;
        case Kind::Bits:
        case Kind::Bits56:
            writer_.write_bits(o.value, o.n);
            model_.put(o.value, o.n);
            break;
        case Kind::Align:
            model_.put(0, model_.pad());
            writer_.align_to_byte();
            break;
        case Kind::Signed: {
            const long long value = ref::signed_value(o.value, o.n);
            writer_.write_signed_bits(value, o.n);
            model_.put_signed(value, o.n);
            break;
        }
        case Kind::Unary:
            writer_.write_unary(o.value);
            model_.put_unary(o.value);
            break;
        case Kind::Bytes:
            bytes(o.bytes);
            break;
        case Kind::Zero:
            writer_.write_bits(0, 0);
            break;
        }
        check();
    }
    void finish(bool end_mark) {
        if (end_mark) {
            model_.put(1, 1);
        }
        model_.put(0, model_.pad());
        const bool ok = end_mark ? writer_.finish_with_end_mark() : writer_.finish();
        ref::require(ok == (model_.bits() <= cap_bits_));
        ref::require(writer_.size_bytes() == model_.bits() / 8);
        const std::vector<std::uint8_t> expected = model_.bytes();
        for (std::size_t i = 0; i < buffer_.size() && i < expected.size(); ++i) {
            ref::require(buffer_[i] == expected[i]);
        }
    }

  private:
    void bytes(const std::vector<std::uint8_t> &block) {
        const bool aligned = model_.bits() % 8 == 0;
        const bool ok = writer_.write_bytes(block);
        ref::require(ok == (aligned && model_.bits() + 8 * block.size() <= cap_bits_));
        if (aligned) {
            for (const std::uint8_t b : block) {
                model_.put(b, 8);
            }
        }
    }

    void check() const {
        ref::require(writer_.bit_position() == model_.bits());
        ref::require(writer_.overflow() == (model_.bits() > cap_bits_));
        ref::require(writer_.bits_remaining() ==
                     (model_.bits() < cap_bits_ ? cap_bits_ - model_.bits() : 0));
        ref::require(writer_.is_byte_aligned() == (model_.bits() % 8 == 0));
    }

    std::vector<std::uint8_t> buffer_;
    common::BasicBitWriter<Order> writer_;
    ref::Writer model_;
    std::size_t cap_bits_;
};

template <common::BitOrder Order> void run(const Input &in) {
    Run<Order> r(in.capacity);
    for (const Op &o : in.ops) {
        r.op(o);
    }
    r.finish(in.end_mark);
}

} // namespace

int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const Input input = inputfmt::bitio_writer::parse(std::span(data, size));
    run<common::BitOrder::MsbFirst>(input);
    run<common::BitOrder::LsbFirst>(input);
    return 0;
}
