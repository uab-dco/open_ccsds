# An HLS core on its own

- Example: the block coder of 121.0-B-3, target `dco::ccsds121x0b3`
- C++17: no heap, no `std::span`, all memory is yours
- You give it a bit sink and a bit source; here on top of the shared 64-bit packer and unpacker

Build it as C++17:

```cmake
set_target_properties(my_app PROPERTIES CXX_STANDARD 17)
```

`main.cpp`:

```cpp
#include <ccsds121x0b3/core/block_decoder.hpp>
#include <ccsds121x0b3/core/block_encoder.hpp>
#include <common/hw/bit_packer.hpp>
#include <common/hw/bit_unpacker.hpp>

#include <cstdint>
#include <cstdio>

constexpr unsigned kWords = 64; // your stream memory, in 64-bit words

struct Sink {
    common::hw::BitPacker packer;
    std::uint64_t word[kWords] = {};
    unsigned used = 0;

    void put_word(std::uint64_t value) noexcept { // called by the packer
        if (used < kWords) {
            word[used] = value;
        }
        ++used;
    }
    void write_bits(std::uint32_t value, unsigned count) noexcept { // called by the core
        packer.push(value, count, *this);
    }
    std::uint64_t bit_count() const noexcept { return packer.bit_count(); }
};

struct Words {
    const std::uint64_t *next;
    std::uint64_t bits_left;

    common::hw::SourceWord get_word() noexcept { // called by the unpacker
        const unsigned bits = bits_left < 64U ? static_cast<unsigned>(bits_left) : 64U;
        bits_left -= bits;
        return {bits != 0U ? *next++ : 0U, bits};
    }
};

struct Source { // called by the core
    mutable common::hw::BitUnpacker unpacker;
    mutable Words words;

    std::uint32_t peek_bits(unsigned count) const noexcept {
        return static_cast<std::uint32_t>(unpacker.peek(count, words));
    }
    void skip_bits(unsigned count) noexcept { unpacker.consume(count, words); }
    bool overrun() const noexcept { return unpacker.overrun(); }
    std::uint64_t bit_count() const noexcept { return unpacker.bit_count(); }
};

int main() {
    constexpr unsigned count = 64; // a whole number of blocks of 16 samples
    ccsds121::Params params;       // block size 16, unit-delay preprocessor
    params.resolution = 12;

    Sink sink;
    ccsds121::BlockEncoder encoder;
    encoder.init(params);
    for (unsigned i = 0; i < count; ++i) {
        encoder.push_sample(sink, 2000 + i % 5);
    }
    encoder.finish(sink);
    sink.packer.flush(sink);
    if (sink.used > kWords) {
        return 1;
    }

    Source source{{}, {sink.word, sink.bit_count()}};
    ccsds121::BlockDecoder decoder;
    decoder.init(params, count);
    for (unsigned i = 0; i < count; ++i) {
        std::int64_t sample = 0;
        if (decoder.next_sample(source, sample) != ccsds121::Status::Ok || sample != 2000 + i % 5) {
            return 1;
        }
    }
    std::printf("core: %u samples, %u bits, OK\n", count, static_cast<unsigned>(sink.bit_count()));
}
```
