// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: write a random sequence of operations with BitWriter, then read it back forward and
// backward, for both bit orders, and compare everything with the bit-by-bit reference.
//
// Input format (all bytes; missing bytes read as zero, so every input is valid; the layout is
// defined once, for parsing and for the sample generator, in format_bitio_roundtrip.hpp):
//   byte 0         b: slack = b % 12: the buffer gets (reference size + slack) bytes, so that
//                  streams end both near and far from the end of the buffer (fast and tail store
//                  paths); bit 4 of b selects how the backward stream is completed: 0 write_bit(1)
//                  then finish(), 1 finish_with_end_mark().
//   then, up to 4096 times, one operation:
//     opcode byte  kind = opcode % 6, variant = (opcode / 6) % 4:
//                    0  bit:    1 operand byte, the bit is its lowest bit
//                    1  field:  1 operand byte (width = byte % 57, 0..56), then 7 operand bytes
//                               (little endian), masked to the width
//                    2  align:  write zero bits up to the next byte boundary
//                    3  signed: like field; the field is read as a two's complement value
//                    4  unary:  1 operand byte, the count of zero bits (0..255)
//                    5  bytes:  1 operand byte (length = byte % 17), then that many bytes; an
//                               align is inserted first when the position is not byte aligned
//                  The variant picks how it is read back (forward and backward): 0 plain read,
//                  1 peek then skip, 2 read, seek back and read again (forward) / read as signed
//                  (backward), 3 peek (twice) then read.
// Properties: library bytes equal reference bytes; positions, remaining bits, alignment and
// overflow agree with the reference after every operation; forward reading returns what was
// written; backward reading of the stream followed by an end mark returns the same bits in
// reverse order; seek and rewind land where asked; a read past the end is flagged as overrun
// and returns zeros.
#include <common/bitio.hpp>
#include <devtool/fuzz.hpp>

#include "bitio_reference.hpp"
#include "format_bitio_roundtrip.hpp"

#include <algorithm>
#include <span>
#include <vector>

namespace {

using inputfmt::bitio_roundtrip::Header;
using inputfmt::bitio_roundtrip::Kind;
using inputfmt::bitio_roundtrip::Op;

/// Operations with the padding of each align resolved, plus the reference stream.
struct Plan {
    std::vector<Op> ops;
    std::vector<std::size_t> starts; // bit position where each operation starts
    ref::Writer model;
    std::size_t slack;
    bool one_call_mark;
};

/// Length of an operation in bits.
std::size_t length(const Op &op) {
    switch (op.kind) {
    case Kind::Bit:
        return 1;
    case Kind::Unary:
        return op.value + 1U;
    case Kind::Bytes:
        return 8U * op.bytes.size();
    case Kind::Field:
    case Kind::Signed:
    case Kind::Align:
        break;
    }
    return op.n;
}

void put_op(ref::Writer &model, const Op &op) {
    switch (op.kind) {
    case Kind::Unary:
        model.put_unary(op.value);
        break;
    case Kind::Bytes:
        for (const std::uint8_t byte : op.bytes) {
            model.put(byte, 8);
        }
        break;
    default:
        model.put(op.value, static_cast<unsigned>(length(op)));
        break;
    }
}

template <common::BitOrder Order> Plan make_plan(const std::vector<Op> &ops, const Header &header) {
    Plan plan{.ops = {},
              .starts = {},
              .model = ref::Writer(Order),
              .slack = header.slack,
              .one_call_mark = header.one_call_mark};
    for (Op op : ops) {
        if (op.kind == Kind::Bytes && plan.model.pad() != 0) {
            plan.ops.push_back(Op{
                .kind = Kind::Align, .n = plan.model.pad(), .value = 0, .variant = 0, .bytes = {}});
            plan.starts.push_back(plan.model.bits());
            put_op(plan.model, plan.ops.back());
        }
        if (op.kind == Kind::Align) {
            op.n = plan.model.pad();
        }
        plan.starts.push_back(plan.model.bits());
        put_op(plan.model, op);
        plan.ops.push_back(std::move(op));
    }
    return plan;
}

template <typename Writer> void apply(Writer &writer, const Op &op) {
    switch (op.kind) {
    case Kind::Bit:
        writer.write_bit(op.value != 0);
        break;
    case Kind::Field:
        writer.write_bits(op.value, op.n);
        break;
    case Kind::Signed:
        writer.write_signed_bits(ref::signed_value(op.value, op.n), op.n);
        break;
    case Kind::Unary:
        writer.write_unary(op.value);
        break;
    case Kind::Bytes:
        ref::require(writer.write_bytes(op.bytes));
        break;
    case Kind::Align:
        writer.align_to_byte();
        break;
    }
}

// Library writer, checked after every operation against a second reference run.
template <common::BitOrder Order> void check_writer(const Plan &plan) {
    const std::vector<std::uint8_t> expected = plan.model.bytes();
    std::vector<std::uint8_t> buffer(expected.size() + plan.slack, 0xA5);
    common::BasicBitWriter<Order> writer(buffer);
    ref::Writer step(Order);
    for (const Op &op : plan.ops) {
        apply(writer, op);
        put_op(step, op);
        ref::require(writer.bit_position() == step.bits());
        ref::require(writer.is_byte_aligned() == (step.bits() % 8 == 0));
        ref::require(!writer.overflow());
        ref::require(writer.size_bytes() == (step.bits() + 7) / 8);
        ref::require(writer.bits_remaining() == buffer.size() * 8 - step.bits());
        ref::require(writer.capacity_bits() == buffer.size() * 8);
    }
    ref::require(writer.finish());
    ref::require(writer.size_bytes() == expected.size());
    ref::require(writer.is_byte_aligned());
    ref::require(std::equal(expected.begin(), expected.end(), buffer.begin()));
    // Not aligned writes of bytes are refused; aligned and empty is fine.
    ref::require(writer.write_bytes({}));
}

template <typename Reader> void read_bit_op(Reader &reader, const Op &op) {
    if (op.variant == 1) {
        ref::require(reader.peek_bits(1) == op.value);
        reader.skip_bits(1);
    } else {
        if (op.variant == 3) {
            ref::require(reader.peek_bits(1) == op.value);
        }
        ref::require(reader.read_bit() == (op.value != 0));
    }
}

template <typename Reader> void read_field_op(Reader &reader, const Op &op) {
    if (op.variant == 1) {
        ref::require(reader.peek_bits(op.n) == op.value);
        reader.skip_bits(op.n);
    } else {
        if (op.variant == 3) {
            ref::require(reader.peek_bits(op.n) == op.value);
            ref::require(reader.peek_bits(op.n) == op.value);
        }
        ref::require(reader.read_bits(op.n) == op.value);
    }
}

template <typename Reader> void read_signed_op(Reader &reader, const Op &op) {
    if (op.variant == 1) {
        ref::require(ref::signed_value(reader.peek_bits(op.n), op.n) ==
                     ref::signed_value(op.value, op.n));
        reader.skip_bits(op.n);
    } else {
        ref::require(reader.read_signed_bits(op.n) == ref::signed_value(op.value, op.n));
    }
}

template <typename Reader> void read_bytes_op(Reader &reader, const Op &op) {
    std::vector<std::uint8_t> got(op.bytes.size(), 0xEE);
    ref::require(reader.read_bytes(got));
    ref::require(got == op.bytes);
}

template <typename Reader> void read_op(Reader &reader, const Op &op) {
    switch (op.kind) {
    case Kind::Bit:
        read_bit_op(reader, op);
        break;
    case Kind::Field:
        read_field_op(reader, op);
        break;
    case Kind::Signed:
        read_signed_op(reader, op);
        break;
    case Kind::Unary:
        ref::require(reader.read_unary() == op.value);
        break;
    case Kind::Bytes:
        read_bytes_op(reader, op);
        break;
    case Kind::Align:
        ref::require(reader.align_to_byte() == 0);
        break;
    }
}

template <common::BitOrder Order>
void check_seek(common::BasicBitReader<Order> &reader, const std::vector<std::uint8_t> &expected);

// Forward read of exactly the stream.
template <common::BitOrder Order> void check_forward(const Plan &plan) {
    const std::vector<std::uint8_t> expected = plan.model.bytes();
    common::BasicBitReader<Order> reader(expected);
    std::size_t position = 0;
    for (const Op &op : plan.ops) {
        read_op(reader, op);
        if (op.variant == 2) { // seek back and read the same thing again
            ref::require(reader.seek_bits(position));
            ref::require(reader.bit_position() == position);
            read_op(reader, op);
        }
        position += length(op);
        ref::require(reader.bit_position() == position);
        ref::require(reader.is_byte_aligned() == (position % 8 == 0));
        ref::require(reader.bits_remaining() == expected.size() * 8 - position);
        ref::require(!reader.overrun());
    }
    ref::require(reader.align_to_byte() == 0);
    ref::require(reader.at_end() && !reader.overrun() && reader.bits_remaining() == 0);
    ref::require(reader.read_bits(7) == 0);
    ref::require(reader.overrun() && reader.at_end());

    check_seek<Order>(reader, expected);
}

// Position control: end, out of range, rewind, and an arbitrary position.
template <common::BitOrder Order>
void check_seek(common::BasicBitReader<Order> &reader, const std::vector<std::uint8_t> &expected) {
    const std::size_t total = expected.size() * 8;
    ref::require(reader.seek_bits(total));
    ref::require(!reader.overrun() && reader.at_end() && reader.bit_position() == total);
    ref::require(!reader.seek_bits(total + 1));
    ref::require(reader.bit_position() == total);
    reader.rewind();
    ref::require(reader.bit_position() == 0 && reader.bits_remaining() == total);
    const std::size_t mid = total / 3;
    const unsigned n = static_cast<unsigned>(std::min<std::size_t>(56, total - mid));
    ref::require(reader.seek_bits(mid));
    ref::require(reader.read_bits(n) ==
                 ref::field_at(expected, Order, static_cast<long long>(mid), n));
}

// Backward: pieces of at most 56 bits, from the end of each operation.
template <common::BitOrder Order>
void read_backward_piece(common::BasicBackwardBitReader<Order> &back,
                         const std::vector<std::uint8_t> &stream, const Op &op, std::size_t start,
                         unsigned piece, bool whole) {
    const std::uint64_t want = ref::field_at(stream, Order, static_cast<long long>(start), piece);
    switch (op.variant) {
    case 1:
        ref::require(back.peek_bits(piece) == want);
        back.skip_bits(piece);
        break;
    case 2:
        ref::require(back.read_signed_bits(piece) == ref::signed_value(want, piece));
        break;
    case 3:
        ref::require(back.peek_bits(piece) == want);
        ref::require(back.peek_bits(piece) == want);
        [[fallthrough]];
    default:
        ref::require(back.read_bits(piece) == want);
        break;
    }
    if (op.kind == Kind::Field && whole) {
        ref::require(want == op.value);
    }
}

// The stream completed with an end mark, written by the library and compared with the reference.
template <common::BitOrder Order> std::vector<std::uint8_t> make_marked(const Plan &plan) {
    ref::Writer expected_marked = plan.model;
    expected_marked.put(1, 1);
    const std::vector<std::uint8_t> marked_bytes = expected_marked.bytes();
    std::vector<std::uint8_t> marked_buffer(marked_bytes.size() + plan.slack, 0x5A);
    common::BasicBitWriter<Order> marked(marked_buffer);
    for (const Op &op : plan.ops) {
        apply(marked, op);
    }
    if (plan.one_call_mark) {
        ref::require(marked.finish_with_end_mark());
    } else {
        marked.write_bit(true);
        ref::require(marked.finish());
    }
    ref::require(marked.size_bytes() == marked_bytes.size());
    ref::require(std::equal(marked_bytes.begin(), marked_bytes.end(), marked_buffer.begin()));

    return marked_bytes;
}

template <common::BitOrder Order> void check_backward(const Plan &plan) {
    const std::vector<std::uint8_t> marked_bytes = make_marked<Order>(plan);
    const std::size_t data_bits = plan.model.bits();
    common::BasicBackwardBitReader<Order> back(marked_bytes);
    ref::require(back.is_valid());
    ref::require(back.bits_remaining() == data_bits);
    std::size_t left = data_bits;
    for (std::size_t i = plan.ops.size(); i-- > 0;) {
        const Op &op = plan.ops[i];
        const std::size_t total = length(op);
        std::size_t remaining = total;
        if (total == 0) {
            ref::require(back.read_bits(0) == 0);
        }
        while (remaining > 0) {
            const auto piece = static_cast<unsigned>(std::min<std::size_t>(56, remaining));
            read_backward_piece(back, marked_bytes, op, plan.starts[i] + remaining - piece, piece,
                                piece == total);
            remaining -= piece;
        }
        left -= total;
        ref::require(back.bits_remaining() == left);
        ref::require(back.bit_position() == data_bits - left);
        ref::require(back.is_byte_aligned() == (left % 8 == 0));
        ref::require(!back.overrun());
    }
    ref::require(back.at_end() && back.bits_remaining() == 0);
    ref::require(back.peek_bits(5) == 0 && !back.overrun());
    ref::require(back.read_bits(5) == 0);
    ref::require(back.overrun() && back.bit_position() == data_bits + 5);
}

template <common::BitOrder Order> void run(const std::vector<Op> &ops, const Header &header) {
    const Plan plan = make_plan<Order>(ops, header);
    check_writer<Order>(plan);
    check_forward<Order>(plan);
    check_backward<Order>(plan);
}

} // namespace

int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const inputfmt::bitio_roundtrip::Input input =
        inputfmt::bitio_roundtrip::parse(std::span(data, size));
    run<common::BitOrder::MsbFirst>(input.ops, input.header);
    run<common::BitOrder::LsbFirst>(input.ops, input.header);
    return 0;
}
