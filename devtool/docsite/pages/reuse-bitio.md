# Shared bit I/O

- Header `<common/bitio.hpp>`, target `dco::common` (CMake setup: [Use in your project](usage.md))
- Fields of up to 56 bits, two's complement and unary codes, MSB or LSB first
- Caller's buffer; overflow and overrun are sticky, so test them once

`main.cpp`:

```cpp
#include <common/bitio.hpp>

#include <array>
#include <cstdint>
#include <cstdio>
#include <span>

int main() {
    std::array<std::uint8_t, 16> buffer{};

    common::BitWriter writer(buffer); // MSB first; common::LsbBitWriter for LSB first
    writer.write_bits(0x5, 3);
    writer.write_signed_bits(-7, 5);
    writer.write_unary(4);
    writer.write_bit(true);
    if (!writer.finish()) {
        return 1; // the buffer was too small
    }

    common::BitReader reader{std::span(buffer).first(writer.size_bytes())};
    const bool same = reader.read_bits(3) == 0x5 && reader.read_signed_bits(5) == -7 &&
                      reader.read_unary() == 4 && reader.read_bit();
    if (!same || reader.overrun()) {
        return 1;
    }
    std::printf("bit I/O: %zu bytes, OK\n", writer.size_bytes());
}
```
