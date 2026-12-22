// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shows that the hardware-ready core compiles as strict C++17: this program includes the shift
// headers and instantiates what they hold. It is compiled with -std=c++17 -Wpedantic and warnings
// as errors (see ../CMakeLists.txt), and run as a test. A few facts that need no data are checked
// at compile time.
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/identity_transform.hpp>
#include <ccsds122x1b1/core/shift_stage.hpp>

#include <array>
#include <cstdint>

static_assert(__cplusplus == 201703L, "the core check is compiled as strict C++17");

static_assert(ccsds122x1::upshift_sample(-3, 4) == -48);
static_assert(ccsds122x1::downshift_sample(-5, 1) == -2);

int main() {
    std::array<std::int32_t, 2> up{1, -2};
    ccsds122x1::upshift_samples(ccsds122x1::ArrayView<const std::int32_t>(up.data(), up.size()),
                                ccsds122x1::ArrayView<std::int32_t>(up.data(), up.size()), 3U);
    const std::array<std::int64_t, 2> wide{-5, 5};
    ccsds122x1::downshift_samples(
        ccsds122x1::ArrayView<const std::int64_t>(wide.data(), wide.size()),
        ccsds122x1::ArrayView<std::int32_t>(up.data(), up.size()), 1U);
    std::array<std::int32_t, 2> copy32{};
    std::array<std::int64_t, 2> copy64{};
    ccsds122x1::identity_transform(
        ccsds122x1::ArrayView<const std::int32_t>(up.data(), up.size()),
        ccsds122x1::ArrayView<std::int32_t>(copy32.data(), copy32.size()));
    ccsds122x1::identity_transform(
        ccsds122x1::ArrayView<const std::int32_t>(up.data(), up.size()),
        ccsds122x1::ArrayView<std::int64_t>(copy64.data(), copy64.size()));
    return (up[0] == -2 && up[1] == 2 && copy32[0] == -2 && copy64[1] == 2 &&
            ccsds122x1::inverse_upshift_sample(16, 3U) == 2 &&
            ccsds122x1::inverse_downshift_sample(3, 2U) == 12)
               ? 0
               : 1;
}
