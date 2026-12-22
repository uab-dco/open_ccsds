// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shows that the hardware-ready core compiles as strict C++17: this program includes the header of
// the affine operation and runs it. It is compiled with -std=c++17 -Wpedantic and warnings as
// errors (see ../CMakeLists.txt), and run as a test.
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/aat.hpp>
#include <ccsds122x1b1/core/array_view.hpp>

#include <array>
#include <cstdint>

static_assert(__cplusplus == 201703L, "the core check is compiled as strict C++17");

static_assert(ccsds122x1::validate_aat_psi(31U) == ccsds122x1::Status::Ok &&
              ccsds122x1::validate_aat_psi(32U) == ccsds122x1::Status::InvalidParameter);

int main() {
    // Psi = 1: [3/2 x] with x = 1 is [1.5] = 1; [1/2 x] with x = 1 is [0.5] = 0; with x = -3 -1 and
    // -1.
    const std::array<std::int32_t, 4> q{3, 1, 1, 1};
    const std::array<std::int32_t, 2> v{0, 0};
    const std::array<std::int32_t, 2> x{1, -3};
    std::array<std::int64_t, 2> y{};
    ccsds122x1::aat_apply(ccsds122x1::ArrayView<const std::int32_t>(q.data(), q.size()),
                          ccsds122x1::ArrayView<const std::int32_t>(v.data(), v.size()),
                          ccsds122x1::ArrayView<const std::int32_t>(x.data(), x.size()), 1U,
                          ccsds122x1::ArrayView<std::int64_t>(y.data(), y.size()));
    // y0 = [3/2 * 1] + [1/2 * -3] = 1 + [-1.5] = 1 - 1 = 0; y1 = [1/2] + [-3/2] = 0 - 1 = -1.
    return (y[0] == 0 && y[1] == -1) ? 0 : 1;
}
