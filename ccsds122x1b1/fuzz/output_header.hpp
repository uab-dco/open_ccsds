// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The outputs of fuzz_collection_header and fuzz_collection_plan for an input, computed with the
// core
// (`*_output`) and with the reference (`*_reference_output`). See output_wide.hpp. Test code.
//
//   fuzz_collection_header
//     "mandatory refused" / "setup refused" when the writer refuses the values; else
//     "bytes <hex>", "bits <length>", then what the reader makes of the header as written, or of
//     the header with one bit inverted ("flip <n>") or cut after k bytes ("cut <k>"): the fields
//     that it reads and "read <ok|truncated|invalid>".
//   fuzz_collection_plan
//     "invalid" or, for valid parameters, one line per collection (all of them up to 20, else the
//     first 10 and the last 10): "collection c segments [first, last) blocks B" and, with regions,
//     " regions [first, last) rows [first, last)", preceded by the Mandatory Metadata that the
//     collection gets: "R=.. first=.. last=..". For sizes that cannot be counted one by one only
//     "valid".
#ifndef CCSDS122X1B1_FUZZ_OUTPUT_HEADER_HPP
#define CCSDS122X1B1_FUZZ_OUTPUT_HEADER_HPP

#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/collection_header.hpp>
#include <ccsds122x1b1/core/collection_plan.hpp>

#include "format_header.hpp"
#include "format_params.hpp"
#include "output_params.hpp"
#include "reference_header.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing122x1 {

/// What the reader gets from a header.
struct DecodedHeader {
    std::string text;   ///< the lines of the fields
    std::string status; ///< "ok", "truncated" or "invalid"
};

/// @param[in] status a status of a reader.
/// @return its name in the outputs.
[[nodiscard]] inline std::string status_name(ccsds122x1::Status status) {
    switch (status) {
    case ccsds122x1::Status::Ok:
        return "ok";
    case ccsds122x1::Status::TruncatedData:
        return "truncated";
    default:
        return "invalid";
    }
}

/// @param[in] user User-Defined Data.
/// @param[in] segments R.
/// @param[in] first First Collection.
/// @param[in] last Last Collection.
/// @param[in] setup Setup Metadata Flag.
/// @return the line of the Mandatory Metadata.
[[nodiscard]] inline std::string mandatory_text(unsigned user, std::uint32_t segments, bool first,
                                                bool last, bool setup) {
    return "mandatory user=" + std::to_string(user) + " segments=" + std::to_string(segments) +
           " first=" + (first ? "1" : "0") + " last=" + (last ? "1" : "0") +
           " setup=" + (setup ? "1" : "0") + "\n";
}

/// @return the line of the Setup Metadata.
[[nodiscard]] inline std::string setup_text(std::uint32_t bands, unsigned upshift,
                                            unsigned downshift, bool is_signed, unsigned depth,
                                            unsigned word, unsigned transform) {
    return "setup bands=" + std::to_string(bands) + " up=" + std::to_string(upshift) +
           " down=" + std::to_string(downshift) + " signed=" + (is_signed ? "1" : "0") +
           " depth=" + std::to_string(depth) + " word=" + std::to_string(word) +
           " transform=" + std::to_string(transform) + "\n";
}

/// The header of an input, written by the core.
struct WrittenHeader {
    bool refused = false;
    std::string refusal;
    std::vector<std::uint8_t> bytes;
    std::uint64_t bits = 0; ///< length in bits
};

/// @param[in] in the input.
/// @return the header written by the core.
[[nodiscard]] inline WrittenHeader core_header(const inputfmt::header::HeaderInput &in) {
    using namespace ccsds122x1;
    WrittenHeader out;
    std::vector<std::uint8_t> memory(256, 0xAA);
    BitWriter writer(ArrayView<std::uint8_t>(memory.data(), memory.size()));
    MandatoryMetadata mandatory;
    mandatory.user_data = in.user;
    mandatory.segments_per_band = in.segments;
    mandatory.first_collection = in.first;
    mandatory.last_collection = in.last;
    mandatory.setup_present = in.setup_present;
    SetupMetadata setup;
    setup.transformed_bands = in.bands;
    setup.upshift = in.upshift;
    setup.downshift = in.downshift;
    setup.is_signed = in.is_signed;
    setup.bit_depth = in.depth;
    setup.word_size = in.word;
    setup.transform = static_cast<SpectralTransform>(in.transform);
    require(write_mandatory_metadata(writer, mandatory) == Status::Ok);
    if (in.setup_present && write_setup_metadata(writer, setup) != Status::Ok) {
        out.refused = true;
        out.refusal = "setup refused\n";
        return out;
    }
    for (unsigned left = in.filler; left > 0;) {
        const unsigned step = std::min(left, 32U);
        writer.write(0, step);
        left -= step;
    }
    write_padding(writer, in.word);
    require(!writer.overflowed());
    out.bits = writer.bit_count();
    out.bytes.assign(memory.begin(),
                     memory.begin() + static_cast<std::ptrdiff_t>((out.bits + 7U) / 8U));
    return out;
}

/// @param[in] in the input.
/// @return the header as the reference writes it (the same refusal rule: U - D above 5).
[[nodiscard]] inline WrittenHeader reference_header(const inputfmt::header::HeaderInput &in) {
    WrittenHeader out;
    if (in.setup_present && static_cast<int>(in.upshift) - static_cast<int>(in.downshift) > 5) {
        out.refused = true;
        out.refusal = "setup refused\n";
        return out;
    }
    BitList list;
    reference_mandatory(list, in.user, in.segments, in.first, in.last, in.setup_present);
    if (in.setup_present) {
        reference_setup(list, in.bands, in.upshift, in.downshift, in.is_signed, in.depth, in.word,
                        in.transform);
    }
    for (unsigned i = 0; i < in.filler; ++i) {
        list.bits.push_back(false);
    }
    reference_padding(list, in.word);
    out.bits = list.bits.size();
    out.bytes = list.bytes();
    return out;
}

/// The reader of the core over bytes, and the text of what it reads.
///
/// @param[in] in the input (it says which parts are there, how much filler, the word size).
/// @param[in] bytes the bytes to read (all of them, or fewer).
/// @return the fields and the status of the whole.
[[nodiscard]] inline DecodedHeader core_decode(const inputfmt::header::HeaderInput &in,
                                               const std::vector<std::uint8_t> &bytes) {
    using namespace ccsds122x1;
    DecodedHeader out;
    BitReader reader(ArrayView<const std::uint8_t>(bytes.data(), bytes.size()));
    MandatoryMetadata mandatory;
    Status status = read_mandatory_metadata(reader, mandatory);
    out.text =
        mandatory_text(mandatory.user_data, mandatory.segments_per_band, mandatory.first_collection,
                       mandatory.last_collection, mandatory.setup_present);
    const bool setup_there = mandatory.setup_present;
    SetupMetadata setup;
    if (status == Status::Ok && setup_there) {
        status = read_setup_metadata(reader, setup);
        out.text +=
            setup_text(setup.transformed_bands, setup.upshift, setup.downshift, setup.is_signed,
                       setup.bit_depth, setup.word_size, static_cast<unsigned>(setup.transform));
    }
    if (status == Status::Ok) {
        for (unsigned left = in.filler; left > 0;) {
            const unsigned step = std::min(left, 32U);
            static_cast<void>(reader.read(step));
            left -= step;
        }
        status = read_padding(reader, in.word);
    }
    out.status = status_name(status);
    return out;
}

/// The reader of the reference: fields cut at the offsets of the tables.
///
/// @param[in] in the input.
/// @param[in] list the bits of the header, possibly changed.
/// @param[in] cut_bytes how many bytes there are, or a negative number for all.
/// @return the fields and the status.
[[nodiscard]] inline DecodedHeader reference_decode(const inputfmt::header::HeaderInput &in,
                                                    const BitList &list, long cut_bytes) {
    DecodedHeader out;
    const std::size_t available =
        cut_bytes < 0 ? list.bits.size() : static_cast<std::size_t>(cut_bytes) * 8U;
    const auto has = [&](std::size_t end) { return end <= available && end <= list.bits.size(); };
    if (!has(32)) {
        out.text = mandatory_text(0, 65536, false, false, false);
        out.status = "truncated";
        // the core reads zeros past the end: the same fields as an all-zero part
        BitList padded = list;
        padded.bits.resize(32, false);
        for (std::size_t i = available; i < 32; ++i) {
            padded.bits[i] = false;
        }
        const std::uint64_t r = padded.get(8, 16);
        out.text = mandatory_text(static_cast<unsigned>(padded.get(0, 8)),
                                  r == 0 ? 65536U : static_cast<std::uint32_t>(r), padded.bits[24],
                                  padded.bits[25], padded.bits[26]);
        return out;
    }
    const std::uint64_t r = list.get(8, 16);
    const bool setup_there = list.bits[26];
    out.text = mandatory_text(static_cast<unsigned>(list.get(0, 8)),
                              r == 0 ? 65536U : static_cast<std::uint32_t>(r), list.bits[24],
                              list.bits[25], setup_there);
    out.status = list.get(27, 5) == 0 ? "ok" : "invalid";
    std::size_t at = 32;
    if (out.status == "ok" && setup_there) {
        BitList part;
        for (std::size_t i = 0; i < 40; ++i) {
            const std::size_t position = at + i;
            part.bits.push_back(
                position < available && position < list.bits.size() ? list.bits[position] : false);
        }
        const std::uint64_t bands = part.get(0, 16);
        const std::uint64_t depth = part.get(28, 4);
        const std::uint64_t word = part.get(32, 3);
        const unsigned up = static_cast<unsigned>(part.get(16, 4));
        const unsigned down = static_cast<unsigned>(part.get(20, 4));
        out.text += setup_text(bands == 0 ? 65536U : static_cast<std::uint32_t>(bands), up, down,
                               part.bits[24], depth == 0 ? 16U : static_cast<unsigned>(depth),
                               word == 0 ? 8U : static_cast<unsigned>(word),
                               static_cast<unsigned>(part.get(38, 2)));
        if (!has(at + 40)) {
            out.status = "truncated";
        } else if (part.get(25, 3) != 0 || part.get(35, 3) != 0 || (up > down && up - down > 5)) {
            out.status = "invalid";
        }
        at += 40;
    }
    if (out.status == "ok") {
        at += in.filler;
        const std::size_t word_bits = 8U * in.word;
        const std::size_t end = ((at + word_bits - 1U) / word_bits) * word_bits;
        if (!has(end)) {
            out.status = "truncated";
        } else {
            for (std::size_t i = at; i < end; ++i) {
                if (list.bits[i]) {
                    out.status = "invalid";
                }
            }
        }
    }
    return out;
}

/// The text of the whole of fuzz_collection_header, from a writer and a reader.
///
/// @tparam Write a function from the input to a WrittenHeader.
/// @tparam Decode a function from bytes (and, for the reference, the bit list) to a DecodedHeader.
template <typename Write, typename Decode>
[[nodiscard]] inline std::string header_text(const inputfmt::header::HeaderInput &in,
                                             const Write &write, const Decode &decode) {
    const WrittenHeader header = write(in);
    if (header.refused) {
        return header.refusal;
    }
    std::string out =
        "bytes " + hex_text(header.bytes) + "\nbits " + std::to_string(header.bits) + "\n";
    if (in.flip != inputfmt::header::kNoFlip) {
        const std::size_t position = in.flip % header.bits;
        out += "flip " + std::to_string(position) + "\n";
        const DecodedHeader decoded = decode(in, header.bytes, static_cast<long>(position), -1L);
        out += decoded.text + "read " + decoded.status + "\n";
    } else if (in.cut != inputfmt::header::kNoCut) {
        const std::size_t cut = in.cut % header.bytes.size();
        out += "cut " + std::to_string(cut) + "\n";
        const DecodedHeader decoded = decode(in, header.bytes, -1L, static_cast<long>(cut));
        out += decoded.text + "read " + decoded.status + "\n";
    } else {
        const DecodedHeader decoded = decode(in, header.bytes, -1L, -1L);
        out += decoded.text + "read " + decoded.status + "\n";
    }
    return out;
}

/// @param[in] data an input of fuzz_collection_header.
/// @return the output, computed by the core.
[[nodiscard]] inline std::string header_output(std::span<const std::uint8_t> data) {
    const inputfmt::header::HeaderInput in = inputfmt::header::parse_header(data);
    return header_text(
        in, [](const inputfmt::header::HeaderInput &i) { return core_header(i); },
        [](const inputfmt::header::HeaderInput &i, const std::vector<std::uint8_t> &bytes,
           long flip, long cut) {
            std::vector<std::uint8_t> changed = bytes;
            if (flip >= 0) {
                changed[static_cast<std::size_t>(flip) / 8U] ^=
                    static_cast<std::uint8_t>(128U >> (static_cast<std::size_t>(flip) % 8U));
            }
            if (cut >= 0) {
                changed.resize(static_cast<std::size_t>(cut));
            }
            return core_decode(i, changed);
        });
}

/// @param[in] data an input of fuzz_collection_header.
/// @return the output, computed by the reference.
[[nodiscard]] inline std::string header_reference_output(std::span<const std::uint8_t> data) {
    const inputfmt::header::HeaderInput in = inputfmt::header::parse_header(data);
    return header_text(
        in, [](const inputfmt::header::HeaderInput &i) { return reference_header(i); },
        [](const inputfmt::header::HeaderInput &i, const std::vector<std::uint8_t> &bytes,
           long flip, long cut) {
            BitList list;
            for (const std::uint8_t byte : bytes) {
                list.put(byte, 8);
            }
            if (flip >= 0) {
                list.bits[static_cast<std::size_t>(flip)] =
                    !list.bits[static_cast<std::size_t>(flip)];
            }
            return reference_decode(i, list, cut);
        });
}

/// One line of the plan output.
///
/// @param[in] c the collection index.
/// @param[in] segments_per_band R or R' of the collection.
/// @param[in] first_segment its first segment.
/// @param[in] blocks the blocks of the segments of one band.
/// @param[in] last whether it is the last collection.
/// @param[in] regions whether the transform has regions.
/// @param[in] first_region the first region.
/// @param[in] region_count the regions.
/// @param[in] first_row the first row that the regions cover.
/// @param[in] end_row the end of the rows that they cover.
/// @return the text.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the numbers of a line
[[nodiscard]] inline std::string plan_line(std::uint64_t c, std::uint64_t segments_per_band,
                                           std::uint64_t first_segment, std::uint64_t blocks,
                                           bool last, bool regions, std::uint64_t first_region,
                                           std::uint64_t region_count, std::uint64_t first_row,
                                           std::uint64_t end_row) {
    std::string out = "R=" + std::to_string(segments_per_band) + " first=" + (c == 0 ? "1" : "0") +
                      " last=" + (last ? "1" : "0") + " collection " + std::to_string(c) +
                      " segments [" + std::to_string(first_segment) + ", " +
                      std::to_string(first_segment + segments_per_band) + ") blocks " +
                      std::to_string(blocks);
    if (regions) {
        out += " regions [" + std::to_string(first_region) + ", " +
               std::to_string(first_region + region_count) + ") rows [" +
               std::to_string(first_row) + ", " + std::to_string(end_row) + ")";
    }
    return out + "\n";
}
// NOLINTEND(bugprone-easily-swappable-parameters)

/// @param[in] count the number of collections.
/// @param[in] c a collection index.
/// @return whether the line of that collection is printed (all up to 20, else the first and last
/// 10).
[[nodiscard]] inline bool plan_prints(std::uint64_t count, std::uint64_t c) {
    return count <= 20U || c < 10U || c + 10U >= count;
}

/// @param[in] data an input of fuzz_collection_plan.
/// @return the output, computed by the core.
[[nodiscard]] inline std::string plan_collections_output(std::span<const std::uint8_t> data) {
    using namespace ccsds122x1;
    const inputfmt::params::Record in = inputfmt::params::parse(data);
    const CubeParams params = to_params(in);
    if (validate_cube_params(params) != Status::Ok) {
        return "invalid\n";
    }
    std::string out = "valid\n";
    if (validate_region_counts(params) != Status::Ok) {
        return out + "regions refused\n";
    }
    if (!simulable(in)) {
        return out;
    }
    const std::uint64_t count = collection_count(params);
    for (std::uint64_t c = 0; c < count; ++c) {
        if (!plan_prints(count, c)) {
            continue;
        }
        const MandatoryMetadata mandatory = make_mandatory_metadata(params, c, 0, false);
        const std::uint64_t first = collection_first_segment(params, c);
        const std::uint64_t segments = collection_segment_count(params, c);
        std::uint64_t blocks = 0;
        for (std::uint64_t s = first; s < first + segments; ++s) {
            blocks += segment_block_count(params, s);
        }
        require(mandatory.segments_per_band == segments &&
                mandatory.last_collection == is_last_collection(params, c));
        std::uint64_t first_region = 0;
        std::uint64_t regions = 0;
        std::uint64_t first_row = 0;
        std::uint64_t end_row = 0;
        if (uses_regions(params.transform)) {
            first_region = collection_first_region(params, c);
            regions = collection_region_count(params, c);
            first_row = region_first_row(params, first_region);
            end_row = region_first_row(params, first_region + regions - 1U) +
                      region_row_count(params, first_region + regions - 1U);
        }
        out += plan_line(c, segments, first, blocks, mandatory.last_collection,
                         uses_regions(params.transform), first_region, regions, first_row, end_row);
    }
    return out;
}

/// @param[in] data an input of fuzz_collection_plan.
/// @return the output, computed by counting.
[[nodiscard]] inline std::string
plan_collections_reference_output(std::span<const std::uint8_t> data) {
    const inputfmt::params::Record in = inputfmt::params::parse(data);
    if (!reference_valid(in)) {
        return "invalid\n";
    }
    std::string out = "valid\n";
    const bool with_regions = inputfmt::params::has_regions(in.transform);
    const std::uint64_t columns = (static_cast<std::uint64_t>(in.width) + 7U) / 8U;
    const std::uint64_t rows_per_collection =
        8U *
        (static_cast<std::uint64_t>(in.segments_per_collection) * in.blocks_per_segment / columns);
    if (with_regions && rows_per_collection / in.region_height > 65535U) {
        return out + "regions refused\n";
    }
    if (!simulable(in)) {
        return out;
    }
    // segments of a band
    std::vector<std::uint64_t> segment_blocks;
    for (std::uint64_t left = columns * ((static_cast<std::uint64_t>(in.height) + 7U) / 8U);
         left > 0;) {
        const std::uint64_t size = std::min<std::uint64_t>(left, in.blocks_per_segment);
        segment_blocks.push_back(size);
        left -= size;
    }
    const std::uint64_t count =
        (segment_blocks.size() + in.segments_per_collection - 1U) / in.segments_per_collection;
    // regions
    std::vector<std::uint64_t> region_rows; // the rows of each region
    for (std::uint64_t row = 0; with_regions && row < in.height; row += in.region_height) {
        region_rows.push_back(std::min<std::uint64_t>(in.region_height, in.height - row));
    }
    std::uint64_t next_region = 0;
    for (std::uint64_t c = 0; c < count; ++c) {
        const std::uint64_t first = c * in.segments_per_collection;
        const std::uint64_t end =
            std::min<std::uint64_t>(segment_blocks.size(), first + in.segments_per_collection);
        std::uint64_t blocks = 0;
        for (std::uint64_t s = first; s < end; ++s) {
            blocks += segment_blocks[s];
        }
        // the regions that start before the end of the rows of this collection
        std::uint64_t first_region = next_region;
        std::uint64_t first_row = 0;
        std::uint64_t end_row = 0;
        std::uint64_t used = 0;
        while (next_region < region_rows.size() &&
               (next_region * in.region_height) / rows_per_collection == c) {
            end_row = (next_region * in.region_height) + region_rows[next_region];
            ++next_region;
            ++used;
        }
        first_row = first_region * in.region_height;
        if (plan_prints(count, c)) {
            out += plan_line(c, end - first, first, blocks, c + 1U == count, with_regions,
                             first_region, used, first_row, end_row);
        }
    }
    return out;
}

} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_OUTPUT_HEADER_HPP
