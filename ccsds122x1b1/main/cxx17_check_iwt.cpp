// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shows that the hardware-ready core compiles as strict C++17: this program includes the IWT header
// and instantiates its templates for both sample types.
// It is compiled with -std=c++17 -Wpedantic and warnings as errors (see ../CMakeLists.txt), and
// run as a test. A few facts that need no data are checked at compile time.
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/iwt_1d.hpp>

#include <array>
#include <cstdint>

static_assert(__cplusplus == 201703L, "the core check is compiled as strict C++17");

namespace {

/// Transforms a short sequence and inverts it.
///
/// @tparam Sample int32_t or int64_t.
/// @return whether the sequence came back unchanged and the transform changed it.
template <typename Sample> bool round_trip() {
    const std::array<Sample, 7> original{3, -1, 4, -1, 5, -9, 2};
    std::array<Sample, 7> single = original;
    std::array<Sample, 7> five = original;
    std::array<Sample, 3> scratch{};
    const ccsds122x1::ArrayView<Sample> work(scratch.data(), scratch.size());
    const ccsds122x1::ArrayView<Sample> single_view(single.data(), single.size());
    const ccsds122x1::ArrayView<Sample> five_view(five.data(), five.size());
    ccsds122x1::iwt_forward_single(single_view, work);
    ccsds122x1::iwt_forward_five(five_view, work);
    const bool changed = single != original && five != original;
    ccsds122x1::iwt_inverse_single(single_view, work);
    ccsds122x1::iwt_inverse_five(five_view, work);
    return changed && single == original && five == original;
}

} // namespace

int main() { return (round_trip<std::int32_t>() && round_trip<std::int64_t>()) ? 0 : 1; }
