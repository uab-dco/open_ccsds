// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.1-B-1: the collection layout (5.2.2, equations 91 to 97) and the
// header of a collection (5.4) as lists of bits: Mandatory Metadata (table 5-1), Setup Metadata
// (table 5-2), Side Information of the POT (tables 5-3 to 5-5) or the AAT (tables 5-6, 5-7) and the
// Padding (5.4.5). Each field is written in the order and with the width of its table. The coded
// segments of the 2D encoder (122.0) are out of scope: a collection here is its header only.
#ifndef CCSDS122X1B1_FUZZ_REFMODEL_HEADER_HPP
#define CCSDS122X1B1_FUZZ_REFMODEL_HEADER_HPP

#include "aat.hpp"
#include "arith.hpp"
#include "params.hpp"
#include "pot.hpp"
#include "reading_switches.hpp"

#include <expected>
#include <string>
#include <vector>

namespace testing122x1::reference {

// ---- Layout of the collections ----------------------------------------------------------------

/// The numbers that fix how the coded segments and the regions are grouped into collections.
struct Layout {
    Size blocks_x = 0;      ///< ceil(N_X / 8)
    Size blocks_y = 0;      ///< ceil(N_Y / 8)
    Size segments = 0;      ///< coded segments per band: ceil(blocks_x blocks_y / S')
    Size collections = 0;   ///< ceil(segments / R)
    Size last_segments = 0; ///< R' (equation 91)
    Size last_blocks = 0;   ///< S of the last segment of a band (equation 94)
    Size regions = 0;       ///< ceil(N_Y / F), POT and AAT
    Size k = 0;             ///< K (equation 95), POT and AAT
    Size k_last = 0;        ///< K' (equation 96), POT and AAT
};

/// 5.2.2.2, 5.3.2 a) and 5.4.4.2.
///
/// @param[in] p the parameters, already checked.
/// @return the layout.
inline Layout make_layout(const Params &p) {
    Layout l;
    const Size s_prime = to_size(p.s_prime);
    const Size r = to_size(p.r_segments);
    l.blocks_x = ceil_div_size(p.nx, 8);
    l.blocks_y = ceil_div_size(p.ny, 8);
    const Size blocks = l.blocks_x * l.blocks_y;
    l.segments = ceil_div_size(blocks, s_prime);
    l.collections = ceil_div_size(l.segments, r);
    l.last_segments = (l.segments - 1) % r + 1; // equation 91
    l.last_blocks = (blocks - 1) % s_prime + 1; // equation 94
    if (p.transform == Transform::Pot || p.transform == Transform::Aat) {
        l.regions = region_count(p);
        l.k = 8 * r * s_prime / (to_size(p.region_height) * l.blocks_x); // equation 95
        l.k_last = (l.regions - 1) % l.k + 1;                            // equation 96
    }
    return l;
}

// ---- Fields ------------------------------------------------------------------------------------

/// @param[in] p the parameters.
/// @param[in] l the layout.
/// @param[in] c the collection, 0 to l.collections - 1.
/// @return whether the Setup Metadata part is present in its header (5.4.1.3).
inline bool has_setup(const Params &p, const Layout &l, Size c) {
    static_cast<void>(l);
    switch (p.setup) {
    case SetupPolicy::Never:
        return false;
    case SetupPolicy::FirstOnly:
        return c == 0;
    case SetupPolicy::Always:
        return true;
    }
    return false;
}

/// Table 5-1: 32 bits.
///
/// @param[in] p the parameters.
/// @param[in] l the layout.
/// @param[in] c the collection.
/// @return the Mandatory Metadata part.
inline Bits mandatory_metadata(const Params &p, const Layout &l, Size c) {
    Bits out;
    const bool last = c + 1 == l.collections;
    put_unsigned(out, p.user_data, 8);                                        // User-Defined Data
    put_unsigned(out, last ? Wide{l.last_segments} : Wide{p.r_segments}, 16); // Segments per Band
    put_unsigned(out, c == 0 ? 1 : 0, 1);                                     // First Collection
    put_unsigned(out, last ? 1 : 0, 1);                                       // Last Collection
    put_unsigned(out, has_setup(p, l, c) ? 1 : 0, 1);                         // Setup Metadata Flag
    put_zeros(out, 5);                                                        // Reserved
    return out;
}

/// Table 5-2: 40 bits.
///
/// @param[in] p the parameters.
/// @return the Setup Metadata part.
inline Bits setup_metadata(const Params &p) {
    Bits out;
    put_unsigned(out, Wide{transformed_bands(p)}, 16);   // Transformed Z Size, N_TZ mod 2^16
    put_unsigned(out, p.upshift, 4);                     // Upshift
    put_unsigned(out, p.downshift, 4);                   // Downshift
    put_unsigned(out, p.is_signed ? 1 : 0, 1);           // Sample Type
    put_zeros(out, 3);                                   // Reserved
    put_unsigned(out, p.bit_depth, 4);                   // Bit Depth, mod 2^4
    put_unsigned(out, p.word_bytes, 3);                  // Output Word Size, W mod 2^3
    put_zeros(out, 3);                                   // Reserved
    put_unsigned(out, static_cast<int>(p.transform), 2); // Spectral Transform
    return out;
}

/// @param[in] p the parameters.
/// @param[in] l the layout.
/// @param[in] c the collection.
/// @return K, or K' for the last collection (5.4.4.2.2).
inline Size regions_in_collection(const Layout &l, Size c) {
    return c + 1 == l.collections ? l.k_last : l.k;
}

/// @param[in] ordered the operations of a region in the order of their detail outputs.
/// @param[in] omega the arithmetic precision.
/// @return the pairs (B, C) of table 5-4, each as E = 2 C + (1 - B) / 2 in omega bits, two's
/// complement.
inline Bits pairs_field(const std::vector<OpRecord> &ordered, int omega) {
    Bits out;
    for (const OpRecord &op : ordered) {
        put_signed(out, 2 * Wide{op.c} + (1 - op.b) / 2, omega);
    }
    return out;
}

/// Tables 5-3 to 5-5: the side information of the POT for one collection.
///
/// @param[in] p the parameters.
/// @param[in] l the layout.
/// @param[in] c the collection.
/// @param[in] side the side information of every region of the image (flips included).
/// @return the side information part.
inline Bits pot_side_information(const Params &p, const Layout &l, Size c, const PotSide &side) {
    Bits out;
    const Size first = c * l.k;
    const Size count = regions_in_collection(l, c);
    put_unsigned(out, Wide{count}, 16); // Number of Regions
    int log2f = 0;
    while ((1 << log2f) < p.region_height) {
        ++log2f;
    }
    put_unsigned(out, log2f, 3);                                   // Region Height
    put_unsigned(out, p.omega - 9, 3);                             // Arithmetic Precision
    put_unsigned(out, p.flip_mode == FlipMode::Stable ? 1 : 0, 1); // Flip Mode
    put_zeros(out, 1);                                             // Reserved
    const int mean_depth = p.bit_depth + p.upshift;
    for (Size r = first; r < first + count; ++r) { // second piece
        for (const Int m : side.region[r].means) {
            if (p.is_signed) {
                put_signed(out, m, mean_depth);
            } else {
                if (m < 0 || Wide{m} >= pow2(mean_depth)) {
                    fail("pot_side_information: a nominal mean does not fit in its bit depth");
                }
                put_unsigned(out, m, mean_depth);
            }
        }
        out += pairs_field(side.region[r].ops, p.omega);
    }
    if (p.flip_mode == FlipMode::Stable) { // third piece
        for (const OpRecord &op : side.region[first + count - 1].ops) {
            out += op.flip ? '1' : '0';
        }
    }
    return out;
}

/// @param[in] values integers.
/// @return the fewest bits b >= 1 such that every value fits b bits in two's complement.
inline int minimal_depth(const Seq &values) {
    int b = 1;
    for (const Int v : values) {
        while (Wide{v} < -pow2(b - 1) || Wide{v} > pow2(b - 1) - 1) {
            ++b;
        }
    }
    return b;
}

/// Table 5-7 for one affine operation.
///
/// @param[in] op Q and V.
/// @param[in] switches the reading switches (how the two bit depths are chosen).
/// @return the instance of the fields of table 5-7.
inline Bits aat_instance(const AffineOp &op, const ReadingSwitches &switches) {
    const int vector_depth = switches.aat_depth == AatDepth::Minimal ? minimal_depth(op.v) : 32;
    const int matrix_depth = switches.aat_depth == AatDepth::Minimal ? minimal_depth(op.q) : 32;
    Bits out;
    put_zeros(out, 3);
    put_unsigned(out, vector_depth, 5); // mod 2^5: 32 is written as 0
    put_zeros(out, 3);
    put_unsigned(out, matrix_depth, 5);
    for (const Int v : op.v) {
        put_signed(out, v, vector_depth);
    }
    for (const Int q : op.q) {
        put_signed(out, q, matrix_depth);
    }
    return out;
}

/// Tables 5-6 and 5-7: the side information of the AAT for one collection.
///
/// @param[in] p the parameters.
/// @param[in] l the layout.
/// @param[in] c the collection.
/// @param[in] switches the reading switches.
/// @return the side information part, or the reason it cannot be written.
inline std::expected<Bits, std::string>
aat_side_information(const Params &p, const Layout &l, Size c, const ReadingSwitches &switches) {
    Bits out;
    const Size first = c * l.k;
    const Size count = regions_in_collection(l, c);
    bool repeat = true; // 5.4.4.4.2: all regions of the collection have the same (Q, V)
    for (Size r = first; r < first + count; ++r) {
        repeat = repeat && p.affine[r].q == p.affine[first].q && p.affine[r].v == p.affine[first].v;
    }
    put_unsigned(out, Wide{count}, 16); // Number of Regions
    int log2f = 0;
    while ((1 << log2f) < p.region_height) {
        ++log2f;
    }
    put_unsigned(out, log2f, 3); // Region Height
    if (p.psi > 31 && switches.psi_header == PsiHeader::Refuse) {
        return std::unexpected("table 5-6: the Scaling Factor field has 5 bits and cannot hold 32");
    }
    put_unsigned(out, p.psi, 5); // Scaling Factor
    // Table 5-6 says Input Z Size = N_Z, figure 5-11 labels the field N_TZ and 4.6.5
    // lists N_TZ among the side information; the table is followed.
    put_unsigned(out, Wide{p.nz}, 16); // Input Z Size
    put_unsigned(out, repeat ? 1 : 0, 1);
    put_zeros(out, 7);
    if (repeat) { // 5.4.4.4.5
        out += aat_instance(p.affine[first], switches);
    } else { // 5.4.4.4.3 and 5.4.4.4.4
        for (Size r = first; r < first + count; ++r) {
            out += aat_instance(p.affine[r], switches);
        }
    }
    return out;
}

/// The whole header of one collection (5.4.1.1): Mandatory Metadata, Setup Metadata when present,
/// Side Information when the POT or the AAT is used, and Padding (5.4.5) up to a multiple of
/// 8 W bits. 5.4.5.1 says "a multiple of the word size W" without the unit; the
/// note of 5.4.5 ("at most 8 W - 1 bits") shows that W is in bytes.
///
/// @param[in] p the parameters.
/// @param[in] l the layout.
/// @param[in] c the collection.
/// @param[in] pot the POT side information of the image (used when the transform is the POT).
/// @param[in] switches the reading switches.
/// @return the header bits, or the reason they cannot be written.
inline std::expected<Bits, std::string> collection_header(const Params &p, const Layout &l, Size c,
                                                          const PotSide &pot,
                                                          const ReadingSwitches &switches) {
    Bits out = mandatory_metadata(p, l, c);
    if (has_setup(p, l, c)) {
        out += setup_metadata(p);
    }
    if (p.transform == Transform::Pot) {
        out += pot_side_information(p, l, c, pot);
    } else if (p.transform == Transform::Aat) {
        const std::expected<Bits, std::string> side = aat_side_information(p, l, c, switches);
        if (!side) {
            return side;
        }
        out += *side;
    }
    const Size word_bits = 8 * to_size(p.word_bytes);
    if (out.size() % word_bits != 0) { // 5.4.5.1 and 5.4.5.2
        out.append(word_bits - out.size() % word_bits, '0');
    }
    return out;
}

// ---- Reading a header ---------------------------------------------------------------------------

/// What a header says, field by field.
struct ParsedHeader {
    int user_data = 0;
    Size segments_per_band = 0;
    bool first = false;
    bool last = false;
    bool has_setup = false;
    Size ntz = 0; ///< the setup fields, valid when has_setup
    int upshift = 0;
    int downshift = 0;
    bool is_signed = false;
    int bit_depth = 0;  ///< as written, modulo 16
    int word_bytes = 0; ///< as written, modulo 8
    int transform = 0;
    Size regions = 0; ///< Number of Regions
    int region_height = 0;
    int omega = 0;                         ///< POT
    FlipMode flip_mode = FlipMode::Bypass; ///< POT
    std::vector<RegionSide> region_side;   ///< POT: means and (B, C), flips not yet set
    std::vector<bool> last_flips;          ///< POT, stable mode: the third piece
    int psi = 0;                           ///< AAT
    Size input_z = 0;                      ///< AAT
    bool repeat = false;                   ///< AAT
    std::vector<AffineOp> ops;             ///< AAT: one, or one per region
    Size bits = 0;                         ///< the length of the header including the padding
};

/// Reads the operations (B, C) of table 5-4 for N_Z bands in the order of the detail outputs.
///
/// @param[in,out] in the reader.
/// @param[in] nz N_Z.
/// @param[in] omega the arithmetic precision.
/// @return the records with level, index, type, B and C set.
inline std::vector<OpRecord> read_pairs(BitReader &in, Size nz, int omega) {
    const Plan plan = make_plan(nz);
    std::vector<OpRecord> ops;
    for (const auto &[ell, i] : detail_order(plan)) {
        OpRecord rec;
        rec.level = ell;
        rec.index = i;
        rec.balanced = slot_of(plan.level[to_size(ell - 1)], i).balanced;
        const Wide e = in.signed_field(omega);
        rec.b = floor_div(e, 2) * 2 == e ? 1 : -1; // E = 2 C + (1 - B) / 2
        rec.c = to_int(floor_div(e, 2));
        ops.push_back(rec);
    }
    return ops;
}

/// The field Number of Regions is K or K' modulo 2^16 and NZ, the
/// sample type, the bit depth and U are only in the optional Setup Metadata, so a reader cannot
/// always work without outside knowledge; the model takes them from the parameters and checks them
/// against the Setup Metadata when it is there.
///
/// Reads one header at the start of a bit stream; the parameters give what the header does not
/// carry (the sizes, the sample type, the bit depth and U when the Setup Metadata is absent).
///
/// @param[in] bits the stream, starting at the Mandatory Metadata of the collection.
/// @param[in] p the parameters.
/// @param[in] l the layout.
/// @return the fields, or the reason the header is not valid.
inline std::expected<ParsedHeader, std::string> parse_header(const Bits &bits, const Params &p,
                                                             const Layout &l) {
    BitReader in{bits};
    ParsedHeader h;
    h.user_data = static_cast<int>(in.unsigned_field(8));
    h.segments_per_band = to_size(to_int(in.unsigned_field(16)));
    h.first = in.unsigned_field(1) == 1;
    h.last = in.unsigned_field(1) == 1;
    h.has_setup = in.unsigned_field(1) == 1;
    if (in.unsigned_field(5) != 0) {
        return std::unexpected("table 5-1: the reserved bits are not zero");
    }
    if (h.has_setup) {
        h.ntz = to_size(to_int(in.unsigned_field(16)));
        h.upshift = static_cast<int>(in.unsigned_field(4));
        h.downshift = static_cast<int>(in.unsigned_field(4));
        h.is_signed = in.unsigned_field(1) == 1;
        const Wide reserved1 = in.unsigned_field(3);
        h.bit_depth = static_cast<int>(in.unsigned_field(4));
        h.word_bytes = static_cast<int>(in.unsigned_field(3));
        const Wide reserved2 = in.unsigned_field(3);
        h.transform = static_cast<int>(in.unsigned_field(2));
        if (reserved1 != 0 || reserved2 != 0) {
            return std::unexpected("table 5-2: the reserved bits are not zero");
        }
    }
    const int transform = h.has_setup ? h.transform : static_cast<int>(p.transform);
    if (transform == static_cast<int>(Transform::Pot)) {
        h.regions = to_size(to_int(in.unsigned_field(16)));
        h.region_height = 1 << static_cast<int>(in.unsigned_field(3));
        h.omega = static_cast<int>(in.unsigned_field(3)) + 9;
        h.flip_mode = in.unsigned_field(1) == 1 ? FlipMode::Stable : FlipMode::Bypass;
        if (in.unsigned_field(1) != 0) {
            return std::unexpected("table 5-3: the reserved bit is not zero");
        }
        const int mean_depth = p.bit_depth + p.upshift;
        for (Size r = 0; r < h.regions; ++r) {
            RegionSide side;
            for (Size z = 0; z < p.nz; ++z) {
                side.means.push_back(to_int(p.is_signed ? in.signed_field(mean_depth)
                                                        : in.unsigned_field(mean_depth)));
            }
            side.ops = read_pairs(in, p.nz, h.omega);
            h.region_side.push_back(side);
            if (in.overrun) {
                return std::unexpected("the header ends before its side information does");
            }
        }
        if (h.flip_mode == FlipMode::Stable) {
            for (Size k = 0; k + 1 < p.nz; ++k) {
                h.last_flips.push_back(in.unsigned_field(1) == 1);
            }
        }
    } else if (transform == static_cast<int>(Transform::Aat)) {
        h.regions = to_size(to_int(in.unsigned_field(16)));
        h.region_height = 1 << static_cast<int>(in.unsigned_field(3));
        h.psi = static_cast<int>(in.unsigned_field(5));
        h.input_z = to_size(to_int(in.unsigned_field(16)));
        h.repeat = in.unsigned_field(1) == 1;
        if (in.unsigned_field(7) != 0) {
            return std::unexpected("table 5-6: the reserved bits are not zero");
        }
        const Size instances = h.repeat ? 1 : h.regions;
        const Size ntz = h.has_setup ? h.ntz : p.ntz;
        for (Size r = 0; r < instances; ++r) {
            AffineOp op;
            const Wide reserved1 = in.unsigned_field(3);
            int vector_depth = static_cast<int>(in.unsigned_field(5));
            const Wide reserved2 = in.unsigned_field(3);
            int matrix_depth = static_cast<int>(in.unsigned_field(5));
            if (reserved1 != 0 || reserved2 != 0) {
                return std::unexpected("table 5-7: the reserved bits are not zero");
            }
            vector_depth = vector_depth == 0 ? 32 : vector_depth; // the field is the depth mod 2^5
            matrix_depth = matrix_depth == 0 ? 32 : matrix_depth;
            for (Size i = 0; i < h.input_z && !in.overrun; ++i) {
                op.v.push_back(to_int(in.signed_field(vector_depth)));
            }
            for (Size i = 0; i < ntz * h.input_z && !in.overrun; ++i) {
                op.q.push_back(to_int(in.signed_field(matrix_depth)));
            }
            h.ops.push_back(op);
            if (in.overrun) {
                return std::unexpected("the header ends before its side information does");
            }
        }
    }
    const Size word_bits =
        8 * to_size(h.has_setup ? h.word_bytes == 0 ? 8 : h.word_bytes : p.word_bytes);
    const Size before_padding = in.pos;
    const Size padded = before_padding % word_bits == 0
                            ? before_padding
                            : (before_padding / word_bits + 1) * word_bits;
    if (in.overrun || padded > bits.size()) {
        return std::unexpected("the header ends before its fields do");
    }
    for (Size i = before_padding; i < padded; ++i) {
        if (bits[i] != '0') {
            return std::unexpected("5.4.5.3: a padding bit is not zero");
        }
    }
    h.bits = padded;
    static_cast<void>(l);
    return h;
}

} // namespace testing122x1::reference

#endif // CCSDS122X1B1_FUZZ_REFMODEL_HEADER_HPP
