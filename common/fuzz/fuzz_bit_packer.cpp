// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the hardware-ready bit packer and unpacker (common/hw/), with the software word sink
// and source (common/word_io.hpp), compared with the software BitWriter and BitReader (MSB
// first), which have their own harnesses against the bit-by-bit reference.
//
// Input format (the layout is defined once, for parsing and for the sample generator, in
// format_bit_packer.hpp): three header bytes and a list of fields (width 0 to 64, value). Header:
//   capacity  the memory sink gets a buffer of max(0, stream bytes + capacity - 9) bytes
//   cut       the unpacker is also run on the stream shortened by this many bits
//   skew      the unpacker reads field i with width (width_i + skew) % 65; 0 is a round trip
// Properties:
//   - Packing: bit_count() equals the writer's position after every push; every push calls
//     put_word at most once and exactly bit_count() / 64 words have been emitted; flush()
//     returns bit_count() % 64, emits a word only when that is not 0, and a second flush() does
//     nothing; the words hold the writer's bytes, zero padded.
//   - MemoryWordSink: the buffer, allocated with exactly its capacity, holds the first bytes of
//     the words; bytes beyond the last word are untouched.
//   - Unpacking, bit-granular source (stream of any length in bits, harness code): peek() equals
//     the reference window, zero beyond the stream; overrun() is true exactly when more bits
//     were consumed than the stream holds; each call reads the source at most once, consume()
//     after peek() never does, and the source is not read after its last word. With skew 0 and
//     nothing cut, the values read are the values written.
//   - Unpacking, MemoryWordSource (whole bytes): peek(), bit_count() and overrun() equal those of
//     BitReader over the same bytes.
#include <common/bitio.hpp>
#include <common/hw/bit_packer.hpp>
#include <common/hw/bit_unpacker.hpp>
#include <common/word_io.hpp>
#include <devtool/fuzz.hpp>

#include "bitio_reference.hpp"
#include "format_bit_packer.hpp"

#include <algorithm>
#include <span>
#include <vector>

namespace {

using inputfmt::bit_packer::Input;
using inputfmt::bit_packer::mask;
using inputfmt::bit_packer::Record;

constexpr unsigned kWord = common::hw::kWordBits;
constexpr std::uint8_t kUntouched = 0xA5;

/// Sink that keeps every word it is given.
struct RecordingSink {
    std::vector<std::uint64_t> words;
    void put_word(std::uint64_t word) { words.push_back(word); }
};

/// The packed stream, as the reference writer produces it.
struct Packed {
    std::vector<std::uint8_t> bytes; ///< ceil(bits / 8) bytes
    std::uint64_t bits = 0;
};

/// The software writer takes at most 56 bits per call.
void reference_write(common::BitWriter &writer, std::uint64_t value, unsigned width) {
    if (width > common::BitWriter::kMaxFieldBits) {
        writer.write_bits(value >> 32U, width - 32U);
        writer.write_bits(value & mask(32), 32);
    } else {
        writer.write_bits(value, width);
    }
}

void check_memory_sink(const std::vector<Record> &records, const std::vector<std::uint64_t> &words,
                       std::size_t capacity) {
    std::vector<std::uint8_t> buffer(capacity, kUntouched);
    common::MemoryWordSink sink(buffer);
    common::hw::BitPacker packer;
    for (const Record &r : records) {
        packer.push(r.value, r.width, sink);
    }
    static_cast<void>(packer.flush(sink));
    for (std::size_t i = 0; i < buffer.size(); ++i) {
        std::uint8_t expected = kUntouched;
        if (i / 8U < words.size()) {
            expected = static_cast<std::uint8_t>(words[i / 8U] >> (56U - 8U * (i % 8U)));
        }
        ref::require(buffer[i] == expected);
    }
}

Packed check_packer(const Input &in) {
    std::vector<std::uint8_t> storage(in.records.size() * 8U + 16U, 0);
    common::BitWriter writer(storage);
    RecordingSink sink;
    common::hw::BitPacker packer;
    for (const Record &r : in.records) {
        const std::size_t before = sink.words.size();
        packer.push(r.value, r.width, sink);
        reference_write(writer, r.value, r.width);
        ref::require(sink.words.size() - before <= 1);
        ref::require(packer.bit_count() == writer.bit_position());
        ref::require(sink.words.size() == packer.bit_count() / kWord);
    }
    const std::uint64_t bits = packer.bit_count();
    const unsigned last = packer.flush(sink);
    ref::require(last == bits % kWord);
    ref::require(sink.words.size() == (bits + kWord - 1U) / kWord);
    const std::size_t words = sink.words.size();
    ref::require(packer.flush(sink) == 0 && sink.words.size() == words);
    ref::require(packer.bit_count() == bits);

    ref::require(writer.finish());
    const std::size_t size = writer.size_bytes();
    for (std::size_t i = 0; i < words * 8U; ++i) {
        const auto byte = static_cast<std::uint8_t>(sink.words[i / 8U] >> (56U - 8U * (i % 8U)));
        ref::require(byte == (i < size ? storage[i] : 0));
    }
    const std::size_t capacity = size + in.capacity >= 9U ? size + in.capacity - 9U : 0U;
    check_memory_sink(in.records, sink.words, capacity);
    storage.resize(size);
    return Packed{.bytes = std::move(storage), .bits = bits};
}

/// Source of a stream of any length in bits, built with the software reader.
class BitSource {
  public:
    BitSource(std::span<const std::uint8_t> bytes, std::uint64_t bits)
        : reader_(bytes), left_(bits) {}
    common::hw::SourceWord get_word() {
        ref::require(!ended_); // never read again after the last word
        ++calls_;
        const auto bits = static_cast<unsigned>(std::min<std::uint64_t>(left_, kWord));
        left_ -= bits;
        ended_ = bits < kWord;
        std::uint64_t data = 0;
        for (unsigned i = 0; i < bits; ++i) {
            data |= static_cast<std::uint64_t>(reader_.read_bit()) << (kWord - 1U - i);
        }
        return common::hw::SourceWord{.data = data, .bits = bits};
    }
    [[nodiscard]] std::size_t calls() const { return calls_; }

  private:
    common::BitReader reader_;
    std::uint64_t left_;
    std::size_t calls_ = 0;
    bool ended_ = false;
};

/// MemoryWordSource with the same call count and end-of-stream checks.
class CountedMemorySource {
  public:
    explicit CountedMemorySource(std::span<const std::uint8_t> bytes) : source_(bytes) {}
    common::hw::SourceWord get_word() {
        ref::require(!ended_);
        ++calls_;
        const common::hw::SourceWord word = source_.get_word();
        ended_ = word.bits < kWord;
        return word;
    }
    [[nodiscard]] std::size_t calls() const { return calls_; }

  private:
    common::MemoryWordSource source_;
    std::size_t calls_ = 0;
    bool ended_ = false;
};

/// The next width bits of a stream of `length` bits read through the software reader: bits past
/// the length are zero. The reader is a copy, so the caller's position does not move.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): length then width, both local to the test
std::uint64_t reference_peek(common::BitReader reader, std::uint64_t length, unsigned width) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < width; ++i) {
        const bool inside = reader.bit_position() < length;
        const bool bit = reader.read_bit();
        value = (value << 1U) | static_cast<std::uint64_t>(inside && bit);
    }
    return value;
}

void reference_skip(common::BitReader &reader, unsigned width) {
    if (width > common::BitReader::kMaxFieldBits) {
        reader.skip_bits(32);
        reader.skip_bits(width - 32U);
    } else {
        reader.skip_bits(width);
    }
}

/// An unpacker over one source, compared with the software reader over the same stream.
template <class Source> class UnpackRun {
  public:
    UnpackRun(std::span<const std::uint8_t> bytes, std::uint64_t length, Source &source)
        : reader_(bytes), length_(length), source_(source) {}

    /// Peeks (optionally) and consumes one field.
    ///
    /// @return the field value as the reference sees it.
    std::uint64_t field(unsigned width, bool peek) {
        const std::uint64_t expected = reference_peek(reader_, length_, width);
        if (peek) {
            std::size_t calls = source_.calls();
            ref::require(unpacker_.peek(width, source_) == expected);
            ref::require(source_.calls() - calls <= 1);
            calls = source_.calls();
            ref::require(unpacker_.peek(width, source_) == expected);
            unpacker_.consume(width, source_);
            ref::require(source_.calls() == calls);
        } else {
            const std::size_t calls = source_.calls();
            unpacker_.consume(width, source_);
            ref::require(source_.calls() - calls <= 1);
        }
        reference_skip(reader_, width);
        ref::require(unpacker_.bit_count() == reader_.bit_position());
        ref::require(unpacker_.overrun() == (reader_.bit_position() > length_));
        return expected;
    }

    /// Reads past whatever is left, to exercise the behavior after the end.
    void drain() {
        static_cast<void>(field(kWord, true));
        static_cast<void>(field(kWord, false));
        static_cast<void>(field(1, true));
    }

    [[nodiscard]] bool overrun() const { return unpacker_.overrun(); }

  private:
    common::BitReader reader_;
    std::uint64_t length_;
    Source &source_;
    common::hw::BitUnpacker unpacker_;
};

template <class Source>
void check_unpacker(const Input &in, std::span<const std::uint8_t> bytes, std::uint64_t length,
                    Source &source, bool round_trip) {
    UnpackRun<Source> run(bytes, length, source);
    for (const Record &r : in.records) {
        const std::uint64_t value =
            run.field((r.width + in.skew) % inputfmt::bit_packer::kWidthModulus, r.peek);
        if (round_trip) {
            ref::require(value == r.value);
        }
    }
    if (round_trip) {
        ref::require(!run.overrun());
    }
    run.drain();
}

} // namespace

int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const Input input = inputfmt::bit_packer::parse(std::span(data, size));
    const Packed packed = check_packer(input);

    // A stream of any length in bits.
    const std::uint64_t length = packed.bits - std::min<std::uint64_t>(input.cut, packed.bits);
    const std::vector<std::uint8_t> prefix(packed.bytes.begin(),
                                           packed.bytes.begin() +
                                               static_cast<std::ptrdiff_t>((length + 7U) / 8U));
    BitSource bit_source(prefix, length);
    check_unpacker(input, prefix, length, bit_source, input.skew == 0 && input.cut == 0);

    // A stream of whole bytes, from memory (allocated with its exact size).
    const std::vector<std::uint8_t> whole(
        packed.bytes.begin(), packed.bytes.begin() + static_cast<std::ptrdiff_t>(length / 8U));
    CountedMemorySource memory_source(whole);
    check_unpacker(input, whole, whole.size() * 8U, memory_source, false);
    return 0;
}
