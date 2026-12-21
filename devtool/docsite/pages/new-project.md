# A new project

The build reads the directory layout, so a project needs no `CMakeLists.txt`:

| File | Target |
|---|---|
| `<project>/src/*.hpp` | `dco::<project>`, included as `<project/x.hpp>` |
| `<project>/main/<x>.cpp` | executable `<project>_<x>` |
| `<project>/fuzz/fuzz_<x>.cpp` | harness `<project>_fuzz_<x>` |
| `<project>/sample/in/fuzz_<x>/manual/` | its cases, replayed by `ctest` |

- The same rules add a tool or a harness to an existing project
- Warnings are errors, and there are no exceptions or RTTI

Register it, one line in the root `CMakeLists.txt` after `common`:

```cmake
dco_add_project(myfmt DEPENDS common)
```

`myfmt/src/myfmt.hpp`:

```cpp
#ifndef MYFMT_MYFMT_HPP
#define MYFMT_MYFMT_HPP

#include <common/bitio.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace myfmt {

inline constexpr unsigned kLowBits = 4; // Rice code: unary high part, then the low bits

// Returns the size of the stream, or nothing when out is too small.
inline std::optional<std::size_t> encode(std::span<const std::uint8_t> in,
                                         std::span<std::uint8_t> out) noexcept {
    common::BitWriter writer(out);
    for (const unsigned byte : in) {
        writer.write_unary(byte >> kLowBits);
        writer.write_bits(byte & 0xFU, kLowBits);
    }
    if (!writer.finish()) {
        return std::nullopt;
    }
    return writer.size_bytes();
}

// Fills out; returns false when the stream is too short.
inline bool decode(std::span<const std::uint8_t> stream, std::span<std::uint8_t> out) noexcept {
    common::BitReader reader(stream);
    for (std::uint8_t &byte : out) {
        const std::uint64_t high = reader.read_unary();
        byte = static_cast<std::uint8_t>((high << kLowBits) | reader.read_bits(kLowBits));
    }
    return !reader.overrun();
}

} // namespace myfmt

#endif // MYFMT_MYFMT_HPP
```

`myfmt/main/demo.cpp`:

```cpp
#include <myfmt/myfmt.hpp>

#include <array>
#include <cstdio>

int main() {
    const std::array<std::uint8_t, 4> in{1, 20, 3, 200};
    std::array<std::uint8_t, 16> stream{};
    std::array<std::uint8_t, 4> out{};
    const auto bytes = myfmt::encode(in, stream);
    if (!bytes || !myfmt::decode(std::span(stream).first(*bytes), out) || out != in) {
        return 1;
    }
    std::printf("myfmt: %zu bytes, OK\n", *bytes);
}
```

`myfmt/fuzz/fuzz_roundtrip.cpp`:

```cpp
#include <devtool/fuzz.hpp>
#include <myfmt/myfmt.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    constexpr std::size_t kMax = 256;
    const std::span<const std::uint8_t> in(data, std::min(size, kMax));
    std::array<std::uint8_t, 3 * kMax> stream{}; // at most 20 bits per byte
    std::array<std::uint8_t, kMax> buffer{};
    const std::span<std::uint8_t> out = std::span(buffer).first(in.size());

    const auto bytes = myfmt::encode(in, stream);
    if (!bytes || !myfmt::decode(std::span(stream).first(*bytes), out) ||
        !std::ranges::equal(in, out)) {
        std::abort(); // a finding
    }
    return 0;
}
```

Add a first case (the repository names cases by the sha256 of their content), then build and test:

```sh
mkdir -p myfmt/sample/in/fuzz_roundtrip/manual myfmt/sample/in/fuzz_roundtrip/auto
name=$(printf 'hello' | sha256sum | cut -c1-64)
printf 'hello' > myfmt/sample/in/fuzz_roundtrip/manual/$name

devtool/bin/dco-run cmake --preset bin-dev
devtool/bin/dco-run cmake --build --preset bin-dev --target myfmt_demo myfmt_fuzz_roundtrip
devtool/bin/dco-run build/bin-dev/myfmt_demo
devtool/bin/dco-run ctest --preset bin-dev -R myfmt
```

Fuzz it; new cases go to the first folder, `auto/`:

```sh
devtool/bin/dco-run cmake --preset fuzz-asan
devtool/bin/dco-run cmake --build --preset fuzz-asan --target myfmt_fuzz_roundtrip
devtool/bin/dco-run build/fuzz-asan/myfmt_fuzz_roundtrip -max_total_time=20 \
    myfmt/sample/in/fuzz_roundtrip/auto myfmt/sample/in/fuzz_roundtrip/manual
```
