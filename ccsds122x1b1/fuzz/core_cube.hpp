// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// The production core of CCSDS 122.1-B-1 run on a whole small cube: the upshift, one of the four
// spectral transforms (on every column, or on every region), the downshift and the header of every
// collection; and the way back (the headers read, the flips derived, the inverse transform). The
// core has no cube coder yet, so this file puts its pieces together the way the standard says,
// for the comparison with the reference model (fuzz_core_vs_reference, fuzz_header_vs_reference).
// Test code: the STL is used freely. Input: format_cube.hpp.
#ifndef CCSDS122X1B1_FUZZ_CORE_CUBE_HPP
#define CCSDS122X1B1_FUZZ_CORE_CUBE_HPP

#include <ccsds122x1b1/core/aat.hpp>
#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/collection_header.hpp>
#include <ccsds122x1b1/core/collection_plan.hpp>
#include <ccsds122x1b1/core/cube_params.hpp>
#include <ccsds122x1b1/core/identity_transform.hpp>
#include <ccsds122x1b1/core/iwt_1d.hpp>
#include <ccsds122x1b1/core/pot_flips.hpp>
#include <ccsds122x1b1/core/pot_plan.hpp>
#include <ccsds122x1b1/core/pot_region.hpp>
#include <ccsds122x1b1/core/shift_stage.hpp>
#include <ccsds122x1b1/core/side_info_aat.hpp>
#include <ccsds122x1b1/core/side_info_pot.hpp>

#include "format_cube.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace testing122x1::corecube {

using inputfmt::cube::CubeInput;

/// @tparam T the element type.
/// @param[in] values a vector.
/// @return a view of it.
template <typename T> [[nodiscard]] ccsds122x1::ArrayView<T> view(std::vector<T> &values) {
    return ccsds122x1::ArrayView<T>(values.data(), values.size());
}

/// @tparam T the element type.
/// @param[in] values a vector.
/// @return a read-only view of it.
template <typename T>
[[nodiscard]] ccsds122x1::ArrayView<const T> cview(const std::vector<T> &values) {
    return ccsds122x1::ArrayView<const T>(values.data(), values.size());
}

/// @param[in] in the input.
/// @return the parameters of the core.
[[nodiscard]] inline ccsds122x1::CubeParams core_params(const CubeInput &in) {
    ccsds122x1::CubeParams p;
    p.width = static_cast<std::uint32_t>(in.width);
    p.height = static_cast<std::uint32_t>(in.lines);
    p.bands = static_cast<std::uint32_t>(in.bands);
    p.transformed_bands = static_cast<std::uint32_t>(in.transform == 3U ? in.outputs : in.bands);
    p.bit_depth = in.depth;
    p.is_signed = in.is_signed();
    p.upshift = in.upshift;
    p.downshift = in.downshift;
    p.transform = static_cast<ccsds122x1::SpectralTransform>(in.transform);
    p.blocks_per_segment = static_cast<std::uint32_t>(in.blocks);
    p.segments_per_collection = static_cast<std::uint32_t>(in.segments);
    p.word_size = in.word;
    p.region_height = in.region_height;
    return p;
}

/// One region of the POT: the side information, by operation (the order of the plan).
struct PotRegion {
    std::vector<std::int64_t> means;
    std::vector<std::int32_t> b;
    std::vector<std::int32_t> c;
    std::vector<std::uint8_t> flip;
};

/// Everything the core produces for a cube.
struct Encoded {
    ccsds122x1::Status status = ccsds122x1::Status::Ok; ///< the first refusal, else Ok
    std::vector<std::int64_t> upshifted;
    std::vector<std::int64_t> transformed;
    std::vector<std::int32_t> downshifted;
    std::vector<PotRegion> regions;                   ///< POT
    std::vector<ccsds122x1::PotOperation> operations; ///< POT, the plan in the order of the runs
    std::vector<std::uint32_t> detail_index;          ///< POT
    std::vector<std::vector<std::uint8_t>> headers;
    std::vector<std::uint64_t> header_bits;
};

/// @param[in] in the input.
/// @return Ok when the core accepts the parameters, the transform's own constraints and the
/// samples, else the status that says no.
[[nodiscard]] inline ccsds122x1::Status validate(const CubeInput &in) {
    using namespace ccsds122x1;
    const CubeParams p = core_params(in);
    Status status = validate_cube_params(p);
    if (status == Status::Ok && uses_regions(p.transform)) {
        status = validate_region_counts(p);
    }
    if (status == Status::Ok && p.transform == SpectralTransform::Aat) {
        status = validate_aat_psi(in.psi);
    }
    if (status == Status::Ok && p.transform == SpectralTransform::Pot &&
        !is_valid_omega(in.omega)) {
        status = Status::InvalidParameter;
    }
    if (status == Status::Ok) {
        const bool inside = std::all_of(in.samples.begin(), in.samples.end(), [&](std::int64_t s) {
            return sample_in_range(s, in.depth, in.is_signed());
        });
        status = inside ? Status::Ok : Status::InvalidParameter;
    }
    return status;
}

/// The IWT of every column (every x, y), forward or inverse.
///
/// @tparam Sample int32_t or int64_t.
/// @param[in] in the input (the sizes).
/// @param[in,out] cube the image, band after band.
/// @param[in] inverse whether to undo it.
template <typename Sample>
inline void iwt_columns(const CubeInput &in, std::vector<std::int64_t> &cube, bool inverse) {
    const std::size_t nz = static_cast<std::size_t>(in.bands);
    const std::size_t plane = static_cast<std::size_t>(in.width * in.lines);
    std::vector<Sample> data(nz);
    std::vector<Sample> scratch(ccsds122x1::iwt_scratch_size(nz) + 1U);
    for (std::size_t i = 0; i < plane; ++i) {
        for (std::size_t z = 0; z < nz; ++z) {
            data[z] = static_cast<Sample>(cube[(z * plane) + i]);
        }
        if (inverse) {
            ccsds122x1::iwt_inverse_five<Sample>(view(data), view(scratch));
        } else {
            ccsds122x1::iwt_forward_five<Sample>(view(data), view(scratch));
        }
        for (std::size_t z = 0; z < nz; ++z) {
            cube[(z * plane) + i] = data[z];
        }
    }
}

/// The plan of the POT for the NZ of an input.
struct PotPlanMemory {
    std::vector<ccsds122x1::PotOperation> operations;
    std::vector<std::uint32_t> slots;
    std::vector<std::uint32_t> scratch;
    ccsds122x1::PotPlan plan;
    std::vector<std::uint32_t> detail_index;

    /// @param[in] bands NZ.
    explicit PotPlanMemory(std::uint32_t bands)
        : operations(std::max<std::size_t>(bands - 1U, 1U)), slots(bands),
          scratch(ccsds122x1::pot_plan_scratch_size(bands)), detail_index(bands) {
        plan = ccsds122x1::build_pot_plan(bands, view(operations), view(slots), view(scratch));
        ccsds122x1::build_detail_index(plan, view(detail_index));
    }
    PotPlanMemory(const PotPlanMemory &) = delete;
    PotPlanMemory &operator=(const PotPlanMemory &) = delete;
};

/// @param[in] region the side information of a region.
/// @return the views of it for the core.
[[nodiscard]] inline ccsds122x1::PotSideInfo side_views(PotRegion &region) {
    ccsds122x1::PotSideInfo info;
    info.means = view(region.means);
    info.b = view(region.b);
    info.c = view(region.c);
    info.flip = view(region.flip);
    return info;
}

/// @param[in] in the input.
/// @param[in] region r.
/// @return the number of rows of the region, f_r.
[[nodiscard]] inline std::size_t region_rows(const CubeInput &in, std::size_t region) {
    const std::size_t first = region * in.region_height;
    return std::min<std::size_t>(in.region_height, static_cast<std::size_t>(in.lines) - first);
}

/// The POT of every region, forward.
///
/// @tparam Sample int32_t or int64_t.
/// @param[in] in the input.
/// @param[in,out] cube I-up on entry, T on return.
/// @param[in,out] out receives the plan and the side information of the regions.
/// @return the first refusal of the core, else Ok.
template <typename Sample>
inline ccsds122x1::Status pot_forward(const CubeInput &in, std::vector<std::int64_t> &cube,
                                      Encoded &out) {
    const std::size_t nz = static_cast<std::size_t>(in.bands);
    const std::size_t nx = static_cast<std::size_t>(in.width);
    const std::size_t ny = static_cast<std::size_t>(in.lines);
    const std::size_t plane = nx * ny;
    const std::size_t regions = static_cast<std::size_t>(inputfmt::cube::region_total(in));
    const PotPlanMemory memory(static_cast<std::uint32_t>(nz));
    out.operations.assign(memory.plan.operations.data(),
                          memory.plan.operations.data() + memory.plan.operations.size());
    out.detail_index = memory.detail_index;
    out.regions.assign(regions, PotRegion{});
    const ccsds122x1::FlipMode mode =
        in.stable() ? ccsds122x1::FlipMode::Stable : ccsds122x1::FlipMode::Bypass;
    for (std::size_t r = 0; r < regions; ++r) {
        const std::size_t length = region_rows(in, r) * nx;
        const std::size_t first = r * in.region_height * nx;
        std::vector<Sample> data(nz * length);
        for (std::size_t z = 0; z < nz; ++z) {
            for (std::size_t i = 0; i < length; ++i) {
                data[(z * length) + i] = static_cast<Sample>(cube[(z * plane) + first + i]);
            }
        }
        PotRegion &region = out.regions[r];
        region.means.assign(nz, 0);
        region.b.assign(nz - 1U, 0);
        region.c.assign(nz - 1U, 0);
        region.flip.assign(nz - 1U, 0);
        const ccsds122x1::PotSideInfo info = side_views(region);
        ccsds122x1::PotSideInfo previous;
        const bool use_previous = r > 0U && in.stable();
        if (use_previous) {
            previous = side_views(out.regions[r - 1U]);
        }
        const ccsds122x1::Status status =
            ccsds122x1::pot_region_forward<Sample>(memory.plan, view(data), length, in.omega, mode,
                                                   use_previous ? &previous : nullptr, info);
        if (status != ccsds122x1::Status::Ok) {
            return status;
        }
        for (std::size_t z = 0; z < nz; ++z) {
            const std::size_t slot = memory.plan.output_slots[z];
            for (std::size_t i = 0; i < length; ++i) {
                cube[(z * plane) + first + i] = data[(slot * length) + i];
            }
        }
    }
    return ccsds122x1::Status::Ok;
}

/// The inverse POT of every region.
///
/// @tparam Sample int32_t or int64_t.
/// @param[in] in the input.
/// @param[in,out] cube T on entry, I-up on return.
/// @param[in,out] regions the side information of the regions, with the flips.
/// @return the first refusal of the core, else Ok.
template <typename Sample>
inline ccsds122x1::Status pot_inverse(const CubeInput &in, std::vector<std::int64_t> &cube,
                                      std::vector<PotRegion> &regions) {
    const std::size_t nz = static_cast<std::size_t>(in.bands);
    const std::size_t nx = static_cast<std::size_t>(in.width);
    const std::size_t plane = nx * static_cast<std::size_t>(in.lines);
    const PotPlanMemory memory(static_cast<std::uint32_t>(nz));
    for (std::size_t r = 0; r < regions.size(); ++r) {
        const std::size_t length = region_rows(in, r) * nx;
        const std::size_t first = r * in.region_height * nx;
        std::vector<Sample> data(nz * length);
        for (std::size_t z = 0; z < nz; ++z) {
            const std::size_t slot = memory.plan.output_slots[z];
            for (std::size_t i = 0; i < length; ++i) {
                data[(slot * length) + i] = static_cast<Sample>(cube[(z * plane) + first + i]);
            }
        }
        const ccsds122x1::PotSideInfo info = side_views(regions[r]);
        const ccsds122x1::Status status =
            ccsds122x1::pot_region_inverse<Sample>(memory.plan, view(data), length, in.omega, info);
        if (status != ccsds122x1::Status::Ok) {
            return status;
        }
        for (std::size_t z = 0; z < nz; ++z) {
            for (std::size_t i = 0; i < length; ++i) {
                cube[(z * plane) + first + i] = data[(z * length) + i];
            }
        }
    }
    return ccsds122x1::Status::Ok;
}

/// @param[in] in the input.
/// @param[in] region r.
/// @return the Q and V of the group of the region.
[[nodiscard]] inline const inputfmt::cube::Elements &elements_of(const CubeInput &in,
                                                                 std::size_t region) {
    return in.groups[region >> in.share];
}

/// @param[in] values elements.
/// @return them as 32-bit integers.
[[nodiscard]] inline std::vector<std::int32_t> narrow(const std::vector<std::int64_t> &values) {
    std::vector<std::int32_t> out;
    for (const std::int64_t value : values) {
        out.push_back(static_cast<std::int32_t>(value));
    }
    return out;
}

/// The AAT of every pixel.
///
/// @param[in] in the input.
/// @param[in,out] cube I-up on entry (NZ bands); T on return (the first NTZ bands).
inline void aat_forward(const CubeInput &in, std::vector<std::int64_t> &cube) {
    const std::size_t nz = static_cast<std::size_t>(in.bands);
    const std::size_t ntz = static_cast<std::size_t>(in.outputs);
    const std::size_t nx = static_cast<std::size_t>(in.width);
    const std::size_t ny = static_cast<std::size_t>(in.lines);
    const std::size_t plane = nx * ny;
    std::vector<std::int64_t> result(plane * ntz);
    std::vector<std::int32_t> x(nz);
    std::vector<std::int64_t> y(ntz);
    for (std::size_t row = 0; row < ny; ++row) {
        const inputfmt::cube::Elements &elements = elements_of(in, row / in.region_height);
        const std::vector<std::int32_t> q = narrow(elements.q);
        const std::vector<std::int32_t> v = narrow(elements.v);
        for (std::size_t column = 0; column < nx; ++column) {
            const std::size_t i = (row * nx) + column;
            for (std::size_t z = 0; z < nz; ++z) {
                x[z] = static_cast<std::int32_t>(cube[(z * plane) + i]);
            }
            ccsds122x1::aat_apply(cview(q), cview(v), cview(x), in.psi, view(y));
            for (std::size_t z = 0; z < ntz; ++z) {
                result[(z * plane) + i] = y[z];
            }
        }
    }
    cube = result;
}

/// The core on a cube, without the headers: the upshift, the transform, the downshift.
///
/// @param[in] in the input.
/// @return the images and the side information of the POT; the status is the first refusal.
[[nodiscard]] inline Encoded encode_samples(const CubeInput &in) {
    using namespace ccsds122x1;
    Encoded out;
    out.status = validate(in);
    if (out.status != Status::Ok) {
        return out;
    }
    std::vector<std::int32_t> input;
    for (const std::int64_t s : in.samples) {
        input.push_back(static_cast<std::int32_t>(s));
    }
    std::vector<std::int32_t> up(input.size());
    upshift_samples(cview(input), view(up), in.upshift);
    out.upshifted.assign(up.begin(), up.end());
    std::vector<std::int64_t> cube = out.upshifted;
    const unsigned span = in.depth + in.upshift;
    switch (in.transform) {
    case 0U: {
        std::vector<std::int64_t> copy(cube.size());
        identity_transform<std::int64_t>(cview(up), view(copy));
        cube = copy;
        break;
    }
    case 1U:
        if (span <= 29U) {
            iwt_columns<std::int32_t>(in, cube, false);
        } else {
            iwt_columns<std::int64_t>(in, cube, false);
        }
        break;
    case 2U:
        out.status = span <= 24U ? pot_forward<std::int32_t>(in, cube, out)
                                 : pot_forward<std::int64_t>(in, cube, out);
        break;
    default:
        aat_forward(in, cube);
        break;
    }
    out.transformed = cube;
    out.downshifted.assign(cube.size(), 0);
    downshift_samples(cview(cube), view(out.downshifted), in.downshift);
    return out;
}

/// @param[in] bytes bytes.
/// @param[in] bits the number of bits to show.
/// @return the bits as a string of '0' and '1', first bit first.
[[nodiscard]] inline std::string bit_string(const std::vector<std::uint8_t> &bytes,
                                            std::uint64_t bits) {
    std::string out;
    for (std::uint64_t i = 0; i < bits; ++i) {
        out +=
            ((bytes[static_cast<std::size_t>(i / 8U)] >> (7U - (i % 8U))) & 1U) != 0U ? '1' : '0';
    }
    return out;
}

/// @param[in] bits a string of '0' and '1'.
/// @return the bytes (the last one padded with zero bits).
[[nodiscard]] inline std::vector<std::uint8_t> bytes_of(const std::string &bits) {
    std::vector<std::uint8_t> out((bits.size() + 7U) / 8U, 0U);
    for (std::size_t i = 0; i < bits.size(); ++i) {
        if (bits[i] == '1') {
            out[i / 8U] = static_cast<std::uint8_t>(out[i / 8U] | (0x80U >> (i % 8U)));
        }
    }
    return out;
}

/// @param[in] in the input.
/// @param[in] collection c.
/// @return K or K' for the collection (0 for the transforms without regions).
[[nodiscard]] inline std::uint64_t region_count_of(const CubeInput &in, std::uint64_t collection) {
    const ccsds122x1::CubeParams p = core_params(in);
    return ccsds122x1::uses_regions(p.transform)
               ? ccsds122x1::collection_region_count(p, collection)
               : 0U;
}

/// @param[in] in the input.
/// @param[in] collection c.
/// @return whether the header of the collection has the Setup Metadata part.
[[nodiscard]] inline bool has_setup(const CubeInput &in, std::uint64_t collection) {
    return in.setup == 2U || (in.setup == 1U && collection == 0U);
}

/// Writes the header of one collection and appends it to out.headers.
///
/// @param[in] in the input.
/// @param[in,out] out the result of encode_samples (the side information of the POT is used).
/// @param[in] c the collection.
inline void write_header(const CubeInput &in, Encoded &out, std::uint64_t c) {
    using namespace ccsds122x1;
    const CubeParams p = core_params(in);
    const std::size_t nz = static_cast<std::size_t>(in.bands);
    const std::size_t operations = nz - 1U;
    {
        std::uint64_t side_bits = 0;
        std::vector<std::int64_t> means;
        std::vector<std::int32_t> b;
        std::vector<std::int32_t> cc;
        std::vector<std::uint8_t> last_flips;
        std::vector<std::int32_t> vectors;
        std::vector<std::int32_t> matrices;
        PotSideContext pot_context;
        PotSideFields pot_fields;
        AatSideContext aat_context;
        AatSideFields aat_fields;
        if (p.transform == SpectralTransform::Pot) {
            const std::uint64_t first = collection_first_region(p, c);
            const std::uint64_t count = collection_region_count(p, c);
            for (std::uint64_t r = first; r < first + count; ++r) {
                const PotRegion &region = out.regions[static_cast<std::size_t>(r)];
                means.insert(means.end(), region.means.begin(), region.means.end());
                b.insert(b.end(), region.b.begin(), region.b.end());
                cc.insert(cc.end(), region.c.begin(), region.c.end());
            }
            last_flips = out.regions[static_cast<std::size_t>(first + count - 1U)].flip;
            last_flips.resize(std::max<std::size_t>(operations, 1U), 0U);
            pot_context.bands = p.bands;
            pot_context.mean_bits = in.depth + in.upshift;
            pot_context.is_signed = in.is_signed();
            pot_fields.region_height = in.region_height;
            pot_fields.omega = in.omega;
            pot_fields.flip_mode = in.stable() ? FlipMode::Stable : FlipMode::Bypass;
            pot_fields.regions = static_cast<std::uint32_t>(count);
            side_bits = pot_side_info_bits(pot_context, pot_fields);
        } else if (p.transform == SpectralTransform::Aat) {
            const std::uint64_t first = collection_first_region(p, c);
            const std::uint64_t count = collection_region_count(p, c);
            bool repeat = true;
            for (std::uint64_t r = first; r < first + count; ++r) {
                const inputfmt::cube::Elements &e = elements_of(in, static_cast<std::size_t>(r));
                const inputfmt::cube::Elements &f =
                    elements_of(in, static_cast<std::size_t>(first));
                repeat = repeat && e.q == f.q && e.v == f.v;
            }
            const std::uint64_t stored = repeat ? 1U : count;
            for (std::uint64_t r = first; r < first + stored; ++r) {
                const inputfmt::cube::Elements &e = elements_of(in, static_cast<std::size_t>(r));
                for (const std::int32_t value : narrow(e.v)) {
                    vectors.push_back(value);
                }
                for (const std::int32_t value : narrow(e.q)) {
                    matrices.push_back(value);
                }
            }
            aat_context.bands = p.bands;
            aat_context.outputs = p.transformed_bands;
            aat_fields.region_height = in.region_height;
            aat_fields.psi = in.psi;
            aat_fields.repeat = repeat;
            aat_fields.regions = static_cast<std::uint32_t>(count);
            AatCollectionInfo info;
            info.vectors = view(vectors);
            info.matrices = view(matrices);
            side_bits = aat_side_info_bits(aat_context, aat_fields, info);
        }
        std::vector<std::uint8_t> buffer(((32U + 40U + side_bits + 64U) / 8U) + 16U, 0xCCU);
        BitWriter writer(view(buffer));
        Status status = write_mandatory_metadata(
            writer,
            make_mandatory_metadata(p, c, static_cast<std::uint8_t>(in.user), has_setup(in, c)));
        if (status == Status::Ok && has_setup(in, c)) {
            status = write_setup_metadata(writer, make_setup_metadata(p));
        }
        if (status == Status::Ok && p.transform == SpectralTransform::Pot) {
            PotCollectionInfo info;
            info.means = view(means);
            info.b = view(b);
            info.c = view(cc);
            info.last_flips = view(last_flips);
            status =
                write_pot_side_info(writer, pot_context, pot_fields, cview(out.detail_index), info);
        }
        if (status == Status::Ok && p.transform == SpectralTransform::Aat) {
            AatCollectionInfo info;
            info.vectors = view(vectors);
            info.matrices = view(matrices);
            status = write_aat_side_info(writer, aat_context, aat_fields, info);
        }
        if (status != Status::Ok) {
            out.status = status;
            return;
        }
        write_padding(writer, in.word);
        if (writer.overflowed()) {
            out.status = Status::InsufficientMemory;
            return;
        }
        buffer.resize(static_cast<std::size_t>((writer.bit_count() + 7U) / 8U));
        out.headers.push_back(buffer);
        out.header_bits.push_back(writer.bit_count());
    }
}

/// Writes the header of every collection into out.headers.
///
/// @param[in] in the input.
/// @param[in,out] out the result of encode_samples (the side information of the POT is used).
inline void write_headers(const CubeInput &in, Encoded &out) {
    const std::uint64_t collections = ccsds122x1::collection_count(core_params(in));
    for (std::uint64_t c = 0; c < collections && out.status == ccsds122x1::Status::Ok; ++c) {
        write_header(in, out, c);
    }
}

/// What the core reads in the header of a collection.
struct ReadHeader {
    ccsds122x1::Status status = ccsds122x1::Status::Ok;
    ccsds122x1::MandatoryMetadata mandatory;
    bool has_setup = false;
    ccsds122x1::SetupMetadata setup;
    std::uint32_t regions = 0;
    unsigned region_height = 0;
    unsigned omega = 0;
    bool stable = false;
    unsigned psi = 0;
    bool repeat = false;
    std::vector<std::int64_t> means;      ///< POT: regions x NZ
    std::vector<std::int32_t> b;          ///< POT: regions x (NZ - 1), by operation
    std::vector<std::int32_t> c;          ///< POT
    std::vector<std::uint8_t> last_flips; ///< POT
    std::vector<std::int32_t> vectors;    ///< AAT: stored x NZ
    std::vector<std::int32_t> matrices;   ///< AAT: stored x NTZ x NZ
    std::uint64_t bits = 0;               ///< the length read, padding included
};

/// Reads the header of one collection with the core.
///
/// @param[in] in the input (what the reader knows: the transform, NZ, NTZ, n, U, W).
/// @param[in] collection c.
/// @param[in] bytes the header.
/// @param[in] detail_index the map of the POT plan (ignored for the other transforms).
/// @return what was read, with the first refusal as the status.
[[nodiscard]] inline ReadHeader read_header(const CubeInput &in, std::uint64_t collection,
                                            const std::vector<std::uint8_t> &bytes,
                                            const std::vector<std::uint32_t> &detail_index) {
    using namespace ccsds122x1;
    const CubeParams p = core_params(in);
    ReadHeader out;
    BitReader reader(cview(bytes));
    out.status = read_mandatory_metadata(reader, out.mandatory);
    out.has_setup = out.mandatory.setup_present;
    if (out.status == Status::Ok && out.has_setup) {
        out.status = read_setup_metadata(reader, out.setup);
    }
    const std::size_t nz = static_cast<std::size_t>(in.bands);
    const std::uint64_t count =
        uses_regions(p.transform) ? collection_region_count(p, collection) : 0U;
    if (out.status == Status::Ok && p.transform == SpectralTransform::Pot) {
        PotSideContext context;
        context.bands = p.bands;
        context.mean_bits = in.depth + in.upshift;
        context.is_signed = in.is_signed();
        out.means.assign(static_cast<std::size_t>(count) * nz, 0);
        out.b.assign(static_cast<std::size_t>(count) * (nz - 1U), 0);
        out.c.assign(out.b.size(), 0);
        out.last_flips.assign(std::max<std::size_t>(nz - 1U, 1U), 0U);
        PotCollectionInfo info;
        info.means = view(out.means);
        info.b = view(out.b);
        info.c = view(out.c);
        info.last_flips = view(out.last_flips);
        PotSideFields fields;
        out.status = read_pot_side_info(reader, context, cview(detail_index), fields, info);
        out.regions = fields.regions;
        out.region_height = fields.region_height;
        out.omega = fields.omega;
        out.stable = fields.flip_mode == FlipMode::Stable;
    } else if (out.status == Status::Ok && p.transform == SpectralTransform::Aat) {
        AatSideContext context;
        context.bands = p.bands;
        context.outputs = p.transformed_bands;
        out.vectors.assign(static_cast<std::size_t>(count) * nz, 0);
        out.matrices.assign(static_cast<std::size_t>(count) * nz * in.outputs, 0);
        AatCollectionInfo info;
        info.vectors = view(out.vectors);
        info.matrices = view(out.matrices);
        AatSideFields fields;
        out.status = read_aat_side_info(reader, context, fields, info);
        out.regions = fields.regions;
        out.region_height = fields.region_height;
        out.psi = fields.psi;
        out.repeat = fields.repeat;
    }
    if (out.status == Status::Ok) {
        out.status = read_padding(reader, in.word);
    }
    out.bits = reader.bit_count();
    return out;
}

/// The result of the decoder side of the core.
struct Decoded {
    ccsds122x1::Status status = ccsds122x1::Status::Ok;
    std::string note;                ///< what went wrong, for a refusal
    std::vector<ReadHeader> headers; ///< what the core read, per collection
    std::vector<std::int64_t> image; ///< I, recovered (not for the AAT)
    bool fits = true;                ///< whether every recovered sample fits 32 bits
};

/// The inverse of the downshift, the transform and the upshift, from the side information.
///
/// @param[in] in the input (what a decoder knows).
/// @param[in] downshifted T-down.
/// @param[in,out] regions the side information of the POT regions, with the flips.
/// @param[in,out] out receives the image, `fits` and the status; not for the AAT.
inline void invert_samples(const CubeInput &in, const std::vector<std::int32_t> &downshifted,
                           std::vector<PotRegion> &regions, Decoded &out) {
    using namespace ccsds122x1;
    out.image.resize(downshifted.size());
    for (std::size_t i = 0; i < downshifted.size(); ++i) {
        out.image[i] = inverse_downshift_sample(downshifted[i], in.downshift);
    }
    const unsigned span = in.depth + in.upshift;
    if (in.transform == 1U) {
        if (span <= 29U && in.downshift == 0U) {
            iwt_columns<std::int32_t>(in, out.image, true);
        } else {
            iwt_columns<std::int64_t>(in, out.image, true);
        }
    } else if (in.transform == 2U) {
        out.status = (span <= 24U && in.downshift == 0U)
                         ? pot_inverse<std::int32_t>(in, out.image, regions)
                         : pot_inverse<std::int64_t>(in, out.image, regions);
        if (out.status != Status::Ok) {
            out.note = "pot_region_inverse";
            return;
        }
    }
    for (std::int64_t &sample : out.image) {
        if (sample < INT32_MIN || sample > INT32_MAX) {
            out.fits = false;
            return;
        }
        sample = inverse_upshift_sample(static_cast<std::int32_t>(sample), in.upshift);
    }
}

/// The decoder side of the core: the headers are read, the flips derived (POT), the downshift
/// undone, the transform inverted and the upshift undone.
///
/// @param[in] in the input (what a decoder knows besides the headers).
/// @param[in] headers the header of every collection, in order.
/// @param[in] downshifted T-down.
/// @param[in] detail_index the map of the POT plan.
/// @return the image, or the first refusal.
[[nodiscard]] inline Decoded decode(const CubeInput &in,
                                    const std::vector<std::vector<std::uint8_t>> &headers,
                                    const std::vector<std::int32_t> &downshifted,
                                    const std::vector<std::uint32_t> &detail_index) {
    using namespace ccsds122x1;
    Decoded out;
    const CubeParams p = core_params(in);
    const std::size_t nz = static_cast<std::size_t>(in.bands);
    std::vector<PotRegion> regions;
    for (std::uint64_t c = 0; c < headers.size(); ++c) {
        ReadHeader h = read_header(in, c, headers[static_cast<std::size_t>(c)], detail_index);
        out.status = h.status;
        if (h.status == Status::Ok &&
            h.bits !=
                static_cast<std::uint64_t>(headers[static_cast<std::size_t>(c)].size()) * 8U) {
            out.status = Status::InvalidCodedData;
            out.note = "the header has bits after its padding";
        }
        if (out.status != Status::Ok) {
            out.headers.push_back(h);
            return out;
        }
        if (p.transform == SpectralTransform::Pot) {
            const PotPlanMemory memory(static_cast<std::uint32_t>(nz));
            const std::size_t count = h.regions;
            const std::size_t operations = nz - 1U;
            std::vector<std::uint8_t> flips(count * operations);
            PotSideInfo previous;
            PotRegion previous_region;
            FlipContinuity continuity = FlipContinuity::First;
            if (c > 0U) {
                continuity = FlipContinuity::Continues;
                previous_region = regions.back();
                previous = side_views(previous_region);
            }
            out.status = derive_collection_flips(
                memory.plan, h.stable ? FlipMode::Stable : FlipMode::Bypass,
                static_cast<std::uint32_t>(count), cview(h.b), cview(h.c), cview(h.last_flips),
                continuity, c > 0U ? &previous : nullptr, view(flips));
            if (out.status != Status::Ok) {
                out.note = "derive_collection_flips";
                out.headers.push_back(h);
                return out;
            }
            for (std::size_t r = 0; r < count; ++r) {
                PotRegion region;
                region.means.assign(h.means.begin() + static_cast<std::ptrdiff_t>(r * nz),
                                    h.means.begin() + static_cast<std::ptrdiff_t>((r + 1U) * nz));
                region.b.assign(h.b.begin() + static_cast<std::ptrdiff_t>(r * operations),
                                h.b.begin() + static_cast<std::ptrdiff_t>((r + 1U) * operations));
                region.c.assign(h.c.begin() + static_cast<std::ptrdiff_t>(r * operations),
                                h.c.begin() + static_cast<std::ptrdiff_t>((r + 1U) * operations));
                region.flip.assign(flips.begin() + static_cast<std::ptrdiff_t>(r * operations),
                                   flips.begin() +
                                       static_cast<std::ptrdiff_t>((r + 1U) * operations));
                regions.push_back(region);
            }
        }
        out.headers.push_back(h);
    }
    if (p.transform == SpectralTransform::Aat) {
        return out; // the inverse of the AAT is user defined (4.6.3.4)
    }
    invert_samples(in, downshifted, regions, out);
    return out;
}

} // namespace testing122x1::corecube

#endif // CCSDS122X1B1_FUZZ_CORE_CUBE_HPP
