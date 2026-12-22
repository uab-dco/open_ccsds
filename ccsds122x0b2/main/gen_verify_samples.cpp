// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Generator of the cases of the test verify_samples_selftest: a few synthetic vectors laid out as
// the folders OutputByte and Output2Byte of the external vectors, so that
// main/verify_samples.cpp can be tested without them. The expected files come from
// the independent reference model of fuzz/reference/ and not from the library under test.
//
//   ccsds122x0b2_gen_verify_samples <sample dir>
//
// writes <sample dir>/in/verify_samples_selftest/ok/ (vectors that the tool must pass or skip) and
// .../bad/ (each with one deliberate defect that the tool must report as a failure, see
// main/verify_samples_selftest.cmake for the counts). Only that folder is erased and rebuilt. The
// output is deterministic. Tool code: the STL is used freely.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/reference/blocks.hpp"
#include "../fuzz/reference/dwt.hpp"
#include "../fuzz/reference/segment.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace ref = testing122::reference;
using Bytes = std::vector<std::uint8_t>;

/// A file that could not be written ends the run.
bool g_failed = false;

/// @param[in] path a file to create (its folder is created).
/// @param[in] bytes its content.
void write_bytes(const fs::path &path, const Bytes &bytes) {
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char *>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    if (!out) {
        g_failed = true;
        static_cast<void>(std::fprintf(stderr, "cannot write %s\n", path.string().c_str()));
    }
}

/// @param[in] path a file to create.
/// @param[in] text its content.
void write_text(const fs::path &path, const std::string &text) {
    write_bytes(path, Bytes(text.begin(), text.end()));
}

/// @param[in] bits a string of '0' and '1'.
/// @return the octets, the last one filled with zeros.
Bytes pack(const std::string &bits) {
    Bytes bytes((bits.size() + 7U) / 8U, 0U);
    for (std::size_t i = 0; i < bits.size(); ++i) {
        if (bits[i] == '1') {
            bytes[i / 8U] = static_cast<std::uint8_t>(bytes[i / 8U] | (0x80U >> (i % 8U)));
        }
    }
    return bytes;
}

/// @param[in,out] bytes a file.
/// @param[in] value a 32-bit word to append, most significant octet first.
void append_be32(Bytes &bytes, std::uint32_t value) {
    for (unsigned shift = 24U; shift <= 24U; shift -= 8U) {
        bytes.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

/// What one vector is: the image, the parameters and the defect to put in it, if any.
struct Spec {
    std::string folder;
    std::string base; ///< the file name of the image
    std::size_t width = 32;
    std::size_t height = 32;
    int depth = 8;
    std::int64_t seg_blocks = 16; ///< S of the stream
    int config_s = 0;             ///< S written in the configuration (0: the same)
    int word = 1;
    std::int64_t limit = 134217728;
    bool fill = false;
    bool integer_dwt = true;
    bool opt_in_stream = true;
    bool opt_in_config = true;
    bool custom = false;
    std::array<int, 10> exponent{};
    int headers = 2; ///< headers_to_include
    bool adjust_last = false;
    int seed = 1;
    // What goes into the folder.
    bool write_expected = true;
    bool write_dwt = true;
    bool write_bpe600 = false;
    bool write_2021 = false; ///< also `.block.coef.shifted` (integer) or `.block.coef.new` (float)
    // Defects.
    int flip_at = -1;       ///< flip the low bit of this octet of the expected file
    bool cut_one = false;   ///< drop the last octet of the expected file
    bool alter_dwt = false; ///< change one coefficient of the DWT file
};

/// @param[in] spec a vector.
/// @return its image, a smooth gradient with a little noise.
ref::Grid<ref::Int> make_image(const Spec &spec) {
    ref::Grid<ref::Int> image(spec.height, spec.width);
    std::uint32_t state = 12345U + static_cast<std::uint32_t>(spec.seed);
    const ref::Int maximum = ref::pow2(spec.depth) - 1;
    for (std::size_t y = 0; y < spec.height; ++y) {
        for (std::size_t x = 0; x < spec.width; ++x) {
            state = state * 1664525U + 1013904223U;
            const auto noise = static_cast<ref::Int>((state >> 24U) & 3U);
            const auto slope =
                static_cast<ref::Int>(((x + 2U * y) * static_cast<std::size_t>(maximum)) /
                                      (spec.width + 2U * spec.height));
            image.at(y, x) = std::min<ref::Int>(maximum, slope + noise);
        }
    }
    return image;
}

/// @param[in] image the image.
/// @param[in] spec its vector.
/// @return the raw file: one octet per pixel up to 8 bits, else two, most significant first.
Bytes raw_file(const ref::Grid<ref::Int> &image, const Spec &spec) {
    Bytes bytes;
    for (const ref::Int v : image.v) {
        if (spec.depth > 8) {
            bytes.push_back(static_cast<std::uint8_t>(static_cast<std::uint64_t>(v) >> 8U));
        }
        bytes.push_back(static_cast<std::uint8_t>(static_cast<std::uint64_t>(v) & 0xFFU));
    }
    return bytes;
}

/// The file layout of the .block.coef files, built from the arrangement of the subbands inside
/// 8 x 8 (3.7, figure 3-2 for one block): the value at (r, c) of the 8 x 8 of block (br, bc).
///
/// @tparam T the type of the values.
/// @param[in] g the transformed image (padded size).
/// @return the values in the order of the file.
template <class T> std::vector<T> block_file(const ref::Grid<T> &g) {
    // The subbands by level (3, 2, 1) and by place inside the 8 x 8: HL (right only), LH (below
    // only), HH (both).
    static constexpr std::array<std::array<ref::Subband, 3>, 3> kNames = {
        {{ref::kHL3, ref::kLH3, ref::kHH3},
         {ref::kHL2, ref::kLH2, ref::kHH2},
         {ref::kHL1, ref::kLH1, ref::kHH1}}};
    std::vector<T> out(g.v.size());
    const std::size_t width = g.cols;
    for (std::size_t br = 0; br < g.rows / 8U; ++br) {
        for (std::size_t bc = 0; bc < width / 8U; ++bc) {
            for (std::size_t r = 0; r < 8U; ++r) {
                for (std::size_t c = 0; c < 8U; ++c) {
                    ref::Subband band = ref::kLL3;
                    std::size_t s = 1;
                    std::size_t local_r = 0;
                    std::size_t local_c = 0;
                    if (r != 0U || c != 0U) {
                        const std::size_t m = std::max(r, c);
                        s = m >= 4U ? 4U : (m >= 2U ? 2U : 1U);
                        const bool below = r >= s;
                        const bool right = c >= s;
                        const std::size_t level = s == 1U ? 0U : (s == 2U ? 1U : 2U);
                        band = kNames[level][(right && below) ? 2U : (below ? 1U : 0U)];
                        local_r = below ? r - s : r;
                        local_c = right ? c - s : c;
                    }
                    const auto origin = ref::subband_origin(band, g.rows, g.cols);
                    out[(br * 8U + r) * width + bc * 8U + c] =
                        g.at(origin[0] + br * s + local_r, origin[1] + bc * s + local_c);
                }
            }
        }
    }
    return out;
}

/// @param[in] values the values of a `.block.coef` file (blocks of 8 x 8 in raster order).
/// @param[in] columns the width of the padded image.
/// @return the values in the order of the files of 2021: block
/// after block in raster order, each as 64 values in a row, in the order in which the bits of the
/// index within the block take turns, the column bit first (0 0, 0 1, 1 0, 1 1, then the 2 x 2
/// square to the right, and so on).
template <class T> std::vector<T> zorder_file(const std::vector<T> &values, std::size_t columns) {
    std::vector<T> out;
    out.reserve(values.size());
    const std::size_t rows = values.size() / columns;
    for (std::size_t br = 0; br < rows / 8U; ++br) {
        for (std::size_t bc = 0; bc < columns / 8U; ++bc) {
            for (std::size_t i = 0; i < 64U; ++i) {
                const std::size_t c = (i & 1U) | ((i >> 1U) & 2U) | ((i >> 2U) & 4U);
                const std::size_t r = ((i >> 1U) & 1U) | ((i >> 2U) & 2U) | ((i >> 3U) & 4U);
                out.push_back(values[(br * 8U + r) * columns + bc * 8U + c]);
            }
        }
    }
    return out;
}

/// @param[in,out] bytes a file.
/// @param[in] value a 64-bit word to append, least significant octet first.
void append_le64(Bytes &bytes, std::uint64_t value) {
    for (unsigned shift = 0; shift < 64U; shift += 8U) {
        bytes.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

/// @param[in] values int32 values.
/// @return them as a file, most significant octet first.
Bytes int32_file(const std::vector<ref::Int> &values) {
    Bytes bytes;
    for (const ref::Int v : values) {
        append_be32(bytes, static_cast<std::uint32_t>(static_cast<std::int32_t>(v)));
    }
    return bytes;
}

/// @param[in] values real values.
/// @return them as float32 values of a file, most significant octet first.
Bytes float32_file(const std::vector<ref::Real> &values) {
    Bytes bytes;
    for (const ref::Real v : values) {
        append_be32(bytes, std::bit_cast<std::uint32_t>(static_cast<float>(v)));
    }
    return bytes;
}

/// @param[in] spec a vector.
/// @return its configuration file, in the form of the CCSDS files.
std::string config_text(const Spec &spec) {
    std::string t;
    const auto line = [&t](const std::string &key, std::int64_t value) {
        t += key + " = " + std::to_string(value) + "\n";
    };
    line("SegByteLimit", spec.limit);
    line("DCStop", 0);
    line("BitPlaneStop", 0);
    line("StageStop", 3);
    line("UseFill", spec.fill ? 1 : 0);
    line("S", spec.config_s != 0 ? spec.config_s : spec.seg_blocks);
    line("OptDCSelect", spec.opt_in_config ? 1 : 0);
    line("OptACSelect", spec.opt_in_config ? 1 : 0);
    line("DWTType", spec.integer_dwt ? 1 : 0);
    line("SignedPixels", 0);
    line("TransposeImg", 0);
    line("ImageWidth", static_cast<std::int64_t>(spec.width));
    line("CodeWordLength", spec.word);
    line("CustomWtFlag", spec.custom ? 1 : 0);
    if (spec.custom) {
        for (std::size_t i = 0; i < spec.exponent.size(); ++i) {
            line("CustomWt[" + std::to_string(i) + "]", spec.exponent[i]);
        }
    }
    line("PixelBitDepth", spec.depth);
    line("ImageHeight", static_cast<std::int64_t>(spec.height));
    line("adjust_byte_limit_for_last_segment", spec.adjust_last ? 1 : 0);
    line("headers_to_include", spec.headers);
    return t;
}

/// What the reference model makes of an image.
struct Made {
    ref::Grid<ref::Int> coefficients; ///< weighted or rounded, padded size
    ref::Grid<ref::Real> reals;       ///< the float DWT before rounding (empty for the integer one)
    std::vector<ref::Block> blocks;
    std::array<int, 10> exponents{};
    std::size_t pad_rows = 0;
};

/// @param[in] spec a vector.
/// @param[in] image its image.
/// @return the transform and the blocks of the reference model.
Made transform(const Spec &spec, const ref::Grid<ref::Int> &image) {
    Made made;
    made.pad_rows = (8U - spec.height % 8U) % 8U;
    ref::Grid<ref::Int> padded = ref::pad_image(image);
    if (spec.integer_dwt) {
        ref::forward_3_levels(
            padded, [](const std::vector<ref::Int> &x) { return ref::int_forward_1d_lifting(x); });
        made.exponents = spec.custom ? spec.exponent : ref::kStandardWeightExponent;
        ref::apply_weights(padded, made.exponents);
        made.coefficients = padded;
    } else {
        ref::Grid<ref::Real> real(padded.rows, padded.cols);
        for (std::size_t i = 0; i < padded.v.size(); ++i) {
            real.v[i] = static_cast<ref::Real>(padded.v[i]);
        }
        ref::forward_3_levels(
            real, [](const std::vector<ref::Real> &x) { return ref::float_forward_1d(x); });
        made.reals = real;
        made.coefficients = ref::round_coefficients(real, ref::TieRule::AwayFromZero);
    }
    made.blocks = ref::extract_blocks(made.coefficients);
    return made;
}

/// The segments of a vector, one after the other.
///
/// @param[in] spec the vector.
/// @param[in] made the blocks.
/// @return the stream.
Bytes make_stream(const Spec &spec, const Made &made) {
    const std::size_t total = made.blocks.size();
    const auto size = static_cast<std::size_t>(spec.seg_blocks);
    const std::size_t count = (total + size - 1U) / size;
    std::string bits;
    for (std::size_t s = 0; s < count; ++s) {
        const std::size_t first = s * size;
        const std::size_t n = std::min(size, total - first);
        const std::vector<ref::Block> blocks(
            made.blocks.begin() + static_cast<std::ptrdiff_t>(first),
            made.blocks.begin() + static_cast<std::ptrdiff_t>(first + n));
        ref::HeaderFields f;
        const bool last = s + 1U == count;
        f.p1.start_image = s == 0U;
        f.p1.end_image = last;
        f.p1.segment_count = static_cast<int>(s % 256U);
        f.p1.pad_rows = last ? static_cast<int>(made.pad_rows) : 0;
        if (spec.headers != 0 && s == 0U) {
            f.has_part2 = f.has_part3 = f.has_part4 = true;
        } else if (spec.headers != 0 && last && n != size) {
            f.has_part3 = true;
        }
        f.p2.seg_byte_limit = spec.limit;
        f.p2.use_fill = spec.fill;
        if (spec.adjust_last && last) {
            f.p2.seg_byte_limit = spec.limit / 8 * (8 - static_cast<std::int64_t>(made.pad_rows));
            f.has_part2 = false;
        }
        f.p3.opt_dc_select = f.p3.opt_ac_select = spec.opt_in_stream;
        f.p4.integer_dwt = spec.integer_dwt;
        f.p4.pixel_bit_depth = spec.depth;
        f.p4.image_width = static_cast<ref::Int>(spec.width);
        f.p4.code_word_bytes = spec.word;
        f.p4.custom_weights = spec.custom;
        f.p4.weight_exponent = spec.exponent;
        const auto segment = ref::encode_segment(blocks, f);
        if (!segment) {
            g_failed = true;
            static_cast<void>(std::fprintf(stderr, "reference refuses %s: %s\n", spec.base.c_str(),
                                           segment.error().c_str()));
            return {};
        }
        bits += *segment;
    }
    return pack(bits);
}

/// Writes the files of a vector.
///
/// @param[in] root the folder of the set (ok/OutputByte, ...).
/// @param[in] spec the vector.
void emit(const fs::path &root, const Spec &spec) {
    const fs::path folder = root / spec.folder;
    const ref::Grid<ref::Int> image = make_image(spec);
    write_bytes(folder / spec.base, raw_file(image, spec));
    write_text(folder / (spec.base + ".configuration"), config_text(spec));
    if (spec.height < 17U) {
        return; // outside B-2: nothing else exists for the tool to use
    }
    const Made made = transform(spec, image);
    if (spec.write_expected) {
        Bytes stream = make_stream(spec, made);
        if (spec.cut_one) {
            stream.pop_back();
        }
        if (spec.flip_at >= 0) {
            stream[static_cast<std::size_t>(spec.flip_at)] ^= 1U;
        }
        write_bytes(folder / (spec.base + ".block.coef.out"), stream);
    }
    if (spec.write_dwt) {
        std::vector<ref::Int> values = block_file(made.coefficients);
        if (spec.alter_dwt) {
            values[5] += 1;
        }
        if (spec.write_2021) {
            const std::vector<ref::Int> shuffled = zorder_file(values, made.coefficients.cols);
            Bytes file;
            if (spec.integer_dwt) {
                for (const ref::Int v : shuffled) {
                    const auto word = static_cast<std::uint32_t>(static_cast<std::int32_t>(v));
                    for (unsigned shift = 0; shift < 32U; shift += 8U) {
                        file.push_back(static_cast<std::uint8_t>(word >> shift));
                    }
                }
                write_bytes(folder / (spec.base + ".block.coef.shifted"), file);
            } else {
                for (const ref::Real v :
                     zorder_file(block_file(made.reals), made.coefficients.cols)) {
                    append_le64(file, std::bit_cast<std::uint64_t>(static_cast<double>(v)));
                }
                write_bytes(folder / (spec.base + ".block.coef.new"), file);
            }
        }
        if (spec.integer_dwt) {
            write_bytes(folder / (spec.base + ".block.coef"), int32_file(values));
        } else {
            write_bytes(folder / (spec.base + ".block.coef.f0i4"), int32_file(values));
            write_bytes(folder / (spec.base + ".block.coef.f0"),
                        float32_file(block_file(made.reals)));
        }
    }
    if (spec.write_bpe600) {
        write_bytes(folder / (spec.base + ".block.coef.out.BPEdecoded.600"),
                    int32_file(block_file(made.coefficients)));
    }
}

/// Writes the files of coded bits of test_DCAC for an image of the set (a single segment).
///
/// @param[in] root the folder of the set.
/// @param[in] spec the vector, whose stream is one segment of Part 1 only.
void emit_bits(const fs::path &root, const Spec &spec, bool alter) {
    const fs::path folder = root / "test_DCAC";
    const ref::Grid<ref::Int> image = make_image(spec);
    write_bytes(folder / spec.base, raw_file(image, spec));
    const Made made = transform(spec, image);
    int bit_depth_dc = 0;
    int bit_depth_ac = 0;
    const ref::CodedBody body = ref::code_body(made.blocks, made.exponents, true, true,
                                               ref::ReadingSwitches(), bit_depth_dc, bit_depth_ac);
    std::string dc = body.bits.substr(0, body.after_dc);
    const std::string ac = body.bits.substr(body.after_dc, body.after_ac_depths - body.after_dc);
    if (alter) {
        dc[3] = dc[3] == '0' ? '1' : '0';
        dc += "1"; // the last 1 bit of the file must still end on a 1
    }
    write_bytes(folder / (spec.base + ".dcBitsOnly"), pack(dc));
    write_bytes(folder / (spec.base + ".acBitsOnly"), pack(ac));
    write_bytes(folder / (spec.base + ".dcacBitsOnly"), pack(dc + ac));
    write_bytes(folder / (spec.base + ".block.coef"), int32_file(block_file(made.coefficients)));
}

/// @param[in] folder the name of a folder of the real sets.
/// @param[in] base the image.
/// @return a vector of that folder with the defaults of this generator.
Spec make(const std::string &folder, const std::string &base) {
    Spec spec;
    spec.folder = folder;
    spec.base = base;
    return spec;
}

/// The vectors that the tool must pass or skip.
///
/// @param[in] dir the folder ok.
void make_ok(const fs::path &dir) {
    const fs::path byte = dir / "OutputByte";
    {
        Spec s = make("test_hdr1_byte", "img32.dat"); // S = 23 in the file, 16 blocks
        s.config_s = 23;
        s.headers = 0;
        emit(byte, s);
        emit_bits(byte, s, false);
    }
    {
        Spec s = make("test_hdr234_byte", "img48x40.dat"); // two segments, the last of 14 blocks
        s.width = 48;
        s.height = 40;
        s.depth = 12;
        s.write_2021 = true;
        emit(byte, s);
    }
    {
        Spec s = make("test_hdr234_lossy_byte", "rate.dat"); // 64 blocks, 4 segments, 6 bpp
        s.width = 64;
        s.height = 64;
        s.limit = 768;
        s.fill = true;
        s.write_bpe600 = true;
        emit(byte, s);
    }
    {
        Spec s = make("test_hdr234_lossy_byte", "odd.dat"); // 5 rows of blocks, 4 padded rows
        s.width = 128;
        s.height = 36;
        s.limit = 768;
        s.fill = true;
        s.adjust_last = true;
        s.seed = 2;
        emit(byte, s);
    }
    {
        Spec s = make("test_hdr234_CustW_byte", "cw.dat");
        s.width = 40;
        s.height = 40;
        s.seg_blocks = 25;
        s.custom = true;
        s.exponent = {0, 0, 0, 0, 1, 1, 1, 2, 2, 2};
        emit(byte, s);
    }
    {
        Spec s = make("test_hdr234_float_byte", "fl.dat");
        s.width = 40;
        s.height = 40;
        s.seg_blocks = 25;
        s.integer_dwt = false;
        s.limit = 1200;
        s.fill = true;
        s.write_2021 = true;
        emit(byte, s);
    }
    {
        Spec s = make("test_hdr234_433_byte", "tiny.dat"); // 16 rows: below the limit of B-2
        s.width = 64;
        s.height = 16;
        s.seg_blocks = 16;
        emit(byte, s);
    }
    {
        Spec s = make("test_hdr234_2byte", "img48x40.dat");
        s.width = 48;
        s.height = 40;
        s.depth = 12;
        s.word = 2;
        emit(dir / "Output2Byte", s);
    }
}

/// The vectors with one defect each.
///
/// @param[in] dir the folder bad.
void make_bad(const fs::path &dir) {
    const fs::path byte = dir / "OutputByte";
    {
        Spec s = make("test_hdr1_byte", "flip.dat");
        s.headers = 0;
        s.flip_at = 20;
        emit(byte, s);
    }
    {
        Spec s = make("test_hdr1_byte", "bits.dat"); // its configuration serves test_DCAC
        s.headers = 0;
        s.write_expected = false;
        s.write_dwt = false;
        emit(byte, s);
        emit_bits(byte, s, true);
    }
    {
        Spec s = make("test_hdr234_byte", "hdrflip.dat");
        s.flip_at = 6;
        emit(byte, s);
    }
    {
        Spec s = make("test_hdr234_byte", "dwtbad.dat");
        s.alter_dwt = true;
        emit(byte, s);
    }
    {
        Spec s = make("test_hdr234_byte", "short.dat");
        s.cut_one = true;
        emit(byte, s);
    }
    {
        Spec s = make("test_hdr234_CustW_byte", "opt.dat"); // the file says 1, the stream was 0
        s.width = 40;
        s.height = 40;
        s.seg_blocks = 25;
        s.opt_in_stream = false;
        emit(byte, s);
    }
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 2) {
        static_cast<void>(
            std::fprintf(stderr, "usage: ccsds122x0b2_gen_verify_samples <sample dir>\n"));
        return 2;
    }
    const fs::path root = fs::path(argv[1]) / "in" / "verify_samples_selftest";
    std::error_code error;
    fs::remove_all(root, error);
    make_ok(root / "ok");
    make_bad(root / "bad");
    return g_failed ? 1 : 0;
}
