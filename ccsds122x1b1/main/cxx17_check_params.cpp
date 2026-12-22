// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shows that the hardware-ready core compiles as strict C++17: this program includes the parameter
// headers and instantiates what they hold. It is compiled with -std=c++17 -Wpedantic and warnings
// as errors (see ../CMakeLists.txt), and run as a test. A few facts that need no data are checked
// at compile time.
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/contracts.hpp>
#include <ccsds122x1b1/core/cube_params.hpp>
#include <ccsds122x1b1/core/limits.hpp>
#include <ccsds122x1b1/core/sample_types.hpp>
#include <ccsds122x1b1/core/status.hpp>

#include <array>
#include <cstdint>

static_assert(__cplusplus == 201703L, "the core check is compiled as strict C++17");

namespace {

using ccsds122x1::Status;

// Limits (1.7.2.3.1.3, 3.2.1, 5.2.2.3).
static_assert(ccsds122x1::validate_image_size(17U, 17U, 1U) == Status::Ok);
static_assert(ccsds122x1::validate_image_size(16U, 17U, 1U) == Status::InvalidParameter);
static_assert(ccsds122x1::validate_image_size(65536U, 17U, 65536U) == Status::Ok);
static_assert(ccsds122x1::validate_image_size(65537U, 17U, 1U) == Status::InvalidParameter);
static_assert(ccsds122x1::validate_shifts(15U, 10U) == Status::Ok);
static_assert(ccsds122x1::validate_shifts(15U, 9U) == Status::InvalidParameter);
static_assert(ccsds122x1::validate_region_height(32U) == Status::Ok);
static_assert(ccsds122x1::validate_region_height(24U) == Status::InvalidParameter);
static_assert(ccsds122x1::sample_in_range(-32768, 16U, true) &&
              !ccsds122x1::sample_in_range(-32769, 16U, true));

// The AVIRIS example of G120.3 (tables A-1 and H-1): 680 x 512 x 224, S' = 128, R = 85, F = 32.
constexpr ccsds122x1::CubeParams kAviris{
    680U, 512U, 224U, 224U, 16U, true, 0U, 0U, ccsds122x1::SpectralTransform::Pot,
    128U, 85U,  1U,   32U};
static_assert(ccsds122x1::validate_cube_params(kAviris) == Status::Ok);
static_assert(ccsds122x1::last_collection_segments(kAviris) == 43U);
static_assert(ccsds122x1::last_segment_blocks(kAviris) == 64U);
static_assert(ccsds122x1::regions_per_collection(kAviris) == 32U);
static_assert(ccsds122x1::last_collection_regions(kAviris) == 16U);
static_assert(ccsds122x1::collection_of_region(kAviris, 15U) == 0U);

} // namespace

int main() {
    std::array<std::int32_t, 3> data{1, 2, 3};
    const ccsds122x1::ArrayView<std::int32_t> view(data.data(), data.size());
    return (view.size() == 3U && view[2] == 3 && ccsds122x1::power_of_two(4U) == 16) ? 0 : 1;
}
