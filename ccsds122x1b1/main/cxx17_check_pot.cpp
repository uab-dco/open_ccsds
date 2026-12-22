// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shows that the hardware-ready core compiles as strict C++17: this program includes the headers of
// the multilevel structure and of the POT of a region and instantiates their templates. It is
// compiled with -std=c++17 -Wpedantic and warnings as errors (see ../CMakeLists.txt), and run as a
// test.
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/pot_plan.hpp>
#include <ccsds122x1b1/core/pot_region.hpp>

#include <array>
#include <cstdint>

static_assert(__cplusplus == 201703L, "the core check is compiled as strict C++17");

namespace {

static_assert(ccsds122x1::pot_level_count(1U) == 0U && ccsds122x1::pot_level_count(5U) == 3U &&
              ccsds122x1::pot_level_count(65536U) == 16U);
static_assert(ccsds122x1::next_flip(ccsds122x1::FlipMode::Stable, true, -1, 3, false, -1, -3) &&
              !ccsds122x1::next_flip(ccsds122x1::FlipMode::Bypass, true, -1, 3, false, -1, -3) &&
              !ccsds122x1::next_flip(ccsds122x1::FlipMode::Stable, false, -1, 3, false, -1, -3));

/// Transforms and inverts three short sequences of one region.
///
/// @tparam Sample int32_t or int64_t.
/// @return whether the sequences came back unchanged.
template <typename Sample> bool run() {
    std::array<ccsds122x1::PotOperation, 3> operations{};
    std::array<std::uint32_t, 3> slots{};
    std::array<std::uint32_t, 6> scratch{};
    const ccsds122x1::PotPlan plan = ccsds122x1::build_pot_plan(
        3U, ccsds122x1::ArrayView<ccsds122x1::PotOperation>(operations.data(), operations.size()),
        ccsds122x1::ArrayView<std::uint32_t>(slots.data(), slots.size()),
        ccsds122x1::ArrayView<std::uint32_t>(scratch.data(), scratch.size()));
    std::array<Sample, 12> data{10, 12, 9, 11, 20, 24, 18, 22, -5, 3, -7, 1};
    const std::array<Sample, 12> original = data;
    std::array<std::int64_t, 3> means{};
    std::array<std::int32_t, 2> b{};
    std::array<std::int32_t, 2> c{};
    std::array<std::uint8_t, 2> flip{};
    const ccsds122x1::PotSideInfo info{
        ccsds122x1::ArrayView<std::int64_t>(means.data(), means.size()),
        ccsds122x1::ArrayView<std::int32_t>(b.data(), b.size()),
        ccsds122x1::ArrayView<std::int32_t>(c.data(), c.size()),
        ccsds122x1::ArrayView<std::uint8_t>(flip.data(), flip.size())};
    const ccsds122x1::ArrayView<Sample> view(data.data(), data.size());
    const bool forward =
        ccsds122x1::pot_region_forward(plan, view, 4U, 9U, ccsds122x1::FlipMode::Stable, nullptr,
                                       info) == ccsds122x1::Status::Ok;
    ccsds122x1::pot_derive_flips(plan, ccsds122x1::FlipMode::Stable, nullptr, info);
    const bool inverse =
        ccsds122x1::pot_region_inverse(plan, view, 4U, 9U, info) == ccsds122x1::Status::Ok;
    return forward && inverse && data == original;
}

} // namespace

int main() { return (run<std::int32_t>() && run<std::int64_t>()) ? 0 : 1; }
