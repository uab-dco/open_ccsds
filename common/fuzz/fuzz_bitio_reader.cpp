// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: forward and backward readers over arbitrary bytes, truncated and overrunning
// reads included, for both bit orders, compared step by step with the bit-by-bit reference.
//
// Input format (the layout is defined once, for parsing and for the sample generator, in
// format_bitio_reader.hpp):
//   byte 0         L, the length of the stream in bytes (0..255; clipped to the input size)
//   next L bytes   the stream (arbitrary content)
//   rest           read script, two bytes per step: opcode, argument (a missing byte reads as
//                  zero). n = argument % 57 (0..56). kind = opcode % 12:
//                    kind  forward reader                    backward reader
//                     0    read_bit                          read_bit
//                     1    read_bits(n)                      read_bits(n)
//                     2    align_to_byte                     read_bits(7)
//                     3    read_bits(56)                     read_bits(56)
//                     4    peek_bits(n)                      peek_bits(n)
//                     5    skip_bits(n)                      skip_bits(n)
//                     6    peek_bits(n) then skip_bits(n)    peek_bits(n) then skip_bits(n)
//                     7    read_signed_bits(n)               read_signed_bits(n)
//                     8    read_unary                        read_bits(1)
//                     9    seek_bits(argument * (size_bits + 8) / 255), so it also goes out of
//                          range                             read_bits(n)
//                    10    read_bytes(argument % 9)          read_bits(8)
//                    11    rewind                            peek_bits(56)
// The expected values, positions and results come from the reference, which treats stream bytes
// past the end of the buffer as zero. Backward: a stream is valid when it has an end mark (its
// last byte is not zero), otherwise it behaves as an empty stream.
#include <common/analyzer.hpp>
#include <common/bitio.hpp>
#include <devtool/fuzz.hpp>

#include "bitio_reference.hpp"
#include "format_bitio_reader.hpp"

#include <optional>
#include <span>
#include <vector>

namespace {

using inputfmt::bitio_reader::Input;
using inputfmt::bitio_reader::Kind;
using inputfmt::bitio_reader::Step;

/// Forward reader and its reference position.
template <common::BitOrder Order> class Forward {
  public:
    explicit Forward(const std::vector<std::uint8_t> &stream)
        : stream_(stream), reader_(stream), total_(static_cast<long long>(stream.size()) * 8) {}

    void step(const Step &s) {
        switch (s.kind) {
        case Kind::ReadBit:
            consume(1, reader_.read_bit() ? 1U : 0U);
            break;
        case Kind::ReadBits:
            consume(s.n(), reader_.read_bits(s.n()));
            break;
        case Kind::Read56:
            consume(56, reader_.read_bits(56));
            break;
        case Kind::Peek:
            ref::require(reader_.peek_bits(s.n()) == field(s.n()));
            break;
        case Kind::Skip:
            reader_.skip_bits(s.n());
            position_ += s.n();
            break;
        case Kind::PeekSkip:
            ref::require(reader_.peek_bits(s.n()) == field(s.n()));
            reader_.skip_bits(s.n());
            position_ += s.n();
            break;
        case Kind::Signed:
            ref::require(reader_.read_signed_bits(s.n()) == ref::signed_value(field(s.n()), s.n()));
            position_ += s.n();
            break;
        default:
            other(s);
            break;
        }
        check_queries();
    }

  private:
    [[nodiscard]] std::uint64_t field(unsigned n) const {
        return ref::field_at(stream_, Order, position_, n);
    }

    void consume(unsigned n, std::uint64_t got) {
        ref::require(got == field(n));
        position_ += n;
    }

    void other(const Step &s) {
        switch (s.kind) {
        case Kind::Align: {
            const auto n = static_cast<unsigned>((8 - position_ % 8) % 8);
            consume(n, reader_.align_to_byte());
            break;
        }
        case Kind::Unary: {
            const ref::Unary want = ref::unary_at(stream_, Order, position_, total_);
            ref::require(reader_.read_unary() == want.count);
            position_ = want.next;
            break;
        }
        case Kind::Seek:
            seek(s.argument);
            break;
        case Kind::ReadBytes:
            read_bytes(s.argument % 9U);
            break;
        default:
            reader_.rewind();
            position_ = 0;
            break;
        }
    }

    void seek(unsigned argument) {
        const long long target = static_cast<long long>(argument) * (total_ + 8) / 255;
        const bool ok = reader_.seek_bits(static_cast<std::size_t>(target));
        ref::require(ok == (target <= total_));
        if (ok) {
            position_ = target;
        }
    }

    void read_bytes(unsigned count) {
        std::vector<std::uint8_t> got(count, 0xEE);
        const bool ok = reader_.read_bytes(got);
        if (position_ % 8 != 0) {
            ref::require(!ok);
            return;
        }
        ref::require(ok == (position_ + 8LL * count <= total_));
        // False positives of GCC -fanalyzer on std::vector: got has count elements, all initialized
        // by the constructor and written by read_bytes.
        COMMON_ANALYZER_IGNORE_BEGIN("-Wanalyzer-possible-null-dereference")
        COMMON_ANALYZER_IGNORE_BEGIN("-Wanalyzer-use-of-uninitialized-value")
        for (unsigned i = 0; i < count; ++i) {
            ref::require(got[i] == ref::field_at(stream_, Order, position_ + 8LL * i, 8));
        }
        COMMON_ANALYZER_IGNORE_END
        COMMON_ANALYZER_IGNORE_END
        position_ += 8LL * count;
    }

    void check_queries() const {
        ref::require(reader_.bit_position() == static_cast<std::size_t>(position_));
        ref::require(reader_.bits_remaining() ==
                     static_cast<std::size_t>(position_ < total_ ? total_ - position_ : 0));
        ref::require(reader_.overrun() == (position_ > total_));
        ref::require(reader_.at_end() == (position_ >= total_));
        ref::require(reader_.is_byte_aligned() == (position_ % 8 == 0));
        ref::require(reader_.size_bits() == static_cast<std::size_t>(total_));
    }

    const std::vector<std::uint8_t> &stream_;
    common::BasicBitReader<Order> reader_;
    long long total_;
    long long position_ = 0;
};

/// Backward reader and its reference position: end_ is the exclusive end of the next field.
template <common::BitOrder Order> class Backward {
  public:
    explicit Backward(const std::vector<std::uint8_t> &stream) : stream_(stream), reader_(stream) {
        const long long mark = ref::end_mark(stream, Order);
        ref::require(reader_.is_valid() == (mark >= 0));
        end_ = mark >= 0 ? mark : 0;
        total_ = end_;
        ref::require(reader_.bits_remaining() == static_cast<std::size_t>(end_));
    }

    void step(const Step &s) {
        switch (s.kind) {
        case Kind::Peek:
            ref::require(reader_.peek_bits(s.n()) == field(s.n()));
            break;
        case Kind::Skip:
            reader_.skip_bits(s.n());
            end_ -= s.n();
            break;
        case Kind::PeekSkip:
            ref::require(reader_.peek_bits(s.n()) == field(s.n()));
            reader_.skip_bits(s.n());
            end_ -= s.n();
            break;
        case Kind::Signed:
            ref::require(reader_.read_signed_bits(s.n()) == ref::signed_value(field(s.n()), s.n()));
            end_ -= s.n();
            break;
        case Kind::Rewind:
            ref::require(reader_.peek_bits(56) == field(56));
            break;
        default:
            read(s);
            break;
        }
        check_queries();
    }

  private:
    [[nodiscard]] std::uint64_t field(unsigned n) const {
        return ref::field_at(stream_, Order, end_ - static_cast<long long>(n), n);
    }

    void read(const Step &s) {
        unsigned n = s.n();
        switch (s.kind) {
        case Kind::ReadBit:
        case Kind::Unary:
            n = 1;
            break;
        case Kind::Align:
            n = 7;
            break;
        case Kind::Read56:
            n = 56;
            break;
        case Kind::ReadBytes:
            n = 8;
            break;
        default:
            break;
        }
        ref::require(reader_.read_bits(n) == field(n));
        end_ -= n;
    }

    void check_queries() const {
        ref::require(reader_.bits_remaining() == static_cast<std::size_t>(end_ > 0 ? end_ : 0));
        ref::require(reader_.bit_position() == static_cast<std::size_t>(total_ - end_));
        ref::require(reader_.overrun() == (end_ < 0));
        ref::require(reader_.at_end() == (end_ <= 0));
        ref::require(reader_.is_byte_aligned() == ((end_ > 0 ? end_ : 0) % 8 == 0));
    }

    const std::vector<std::uint8_t> &stream_;
    common::BasicBackwardBitReader<Order> reader_;
    long long end_ = 0;
    long long total_ = 0;
};

template <common::BitOrder Order> void run(const Input &c) {
    Forward<Order> forward(c.stream);
    Backward<Order> backward(c.stream);
    for (const Step &s : c.steps) {
        forward.step(s);
        backward.step(s);
    }
}

} // namespace

int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::optional<Input> input = inputfmt::bitio_reader::parse(std::span(data, size));
    if (!input) {
        return 0;
    }
    run<common::BitOrder::MsbFirst>(*input);
    run<common::BitOrder::LsbFirst>(*input);
    return 0;
}
