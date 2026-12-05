// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.1-B-1: the whole spectral preprocessing of a small image.
// encode_cube applies the upshift (3.2.2), one of the four spectral transforms (section 4), the
// downshift (3.2.3) and writes the header of every collection (5.4); decode_cube reads the headers
// and inverts the chain. The band coder of 122.0 is out of scope: the output of the model is the
// downshifted transformed image T-down and the header bits.
#ifndef CCSDS122X1B1_FUZZ_REFMODEL_CODEC_HPP
#define CCSDS122X1B1_FUZZ_REFMODEL_CODEC_HPP

#include "aat.hpp"
#include "arith.hpp"
#include "header.hpp"
#include "iwt.hpp"
#include "params.hpp"
#include "pot.hpp"
#include "reading_switches.hpp"
#include "shift.hpp"

#include <expected>
#include <string>
#include <vector>

namespace testing122x1::reference {

/// Everything the encoder produces, and its intermediate images.
struct EncodeResult {
    Cube upshifted;            ///< I-up, equation 11
    Cube transformed;          ///< T, section 4
    Cube downshifted;          ///< T-down, equation 13: the input of the 2D encoders
    PotSide pot;               ///< the POT side information (empty for the other transforms)
    Layout layout;             ///< the collections
    std::vector<Bits> headers; ///< the header of every collection
};

/// The transform stage of section 4.
///
/// @param[in] image the upshifted input image.
/// @param[in] p the parameters.
/// @param[in] switches the reading switches.
/// @param[out] side the POT side information, set for the POT.
/// @return the transformed image T.
inline Cube transform_stage(const Cube &image, const Params &p, const ReadingSwitches &switches,
                            PotSide &side) {
    switch (p.transform) {
    case Transform::Identity:
        return image; // equation 16
    case Transform::Iwt:
        return iwt_apply(image);
    case Transform::Pot:
        return pot_apply(image, p, side);
    case Transform::Aat:
        return aat_apply(image, p, switches);
    }
    fail("transform_stage: unknown transform");
}

/// The model of the encoder side.
///
/// @param[in] p the parameters.
/// @param[in] image the input image I.
/// @param[in] switches the reading switches.
/// @return the images and the headers, or the reason the parameters or the image are not valid or
/// the header cannot be written.
inline std::expected<EncodeResult, std::string>
encode_cube(const Params &p, const Cube &image,
            const ReadingSwitches &switches = ReadingSwitches{}) {
    const std::string bad_params = check_params(p, switches);
    if (!bad_params.empty()) {
        return std::unexpected(bad_params);
    }
    const std::string bad_image = check_image(p, image);
    if (!bad_image.empty()) {
        return std::unexpected(bad_image);
    }
    EncodeResult out;
    out.upshifted = upshift(image, p.upshift);
    out.transformed = transform_stage(out.upshifted, p, switches, out.pot);
    out.downshifted = downshift(out.transformed, p.downshift);
    out.layout = make_layout(p);
    for (Size c = 0; c < out.layout.collections; ++c) {
        const std::expected<Bits, std::string> header =
            collection_header(p, out.layout, c, out.pot, switches);
        if (!header) {
            return std::unexpected(header.error());
        }
        out.headers.push_back(*header);
    }
    return out;
}

/// Reads every header and checks it against the parameters and the layout.
///
/// @param[in] p the parameters.
/// @param[in] headers the header of every collection, in order.
/// @return the fields of the headers, or the reason one of them is not valid.
inline std::expected<std::vector<ParsedHeader>, std::string>
read_headers(const Params &p, const std::vector<Bits> &headers,
             const ReadingSwitches &switches = ReadingSwitches{}) {
    const std::string bad_params = check_params(p, switches);
    if (!bad_params.empty()) {
        return std::unexpected(bad_params);
    }
    const Layout l = make_layout(p);
    if (headers.size() != l.collections) {
        return std::unexpected("the number of headers is not the number of collections");
    }
    std::vector<ParsedHeader> parsed;
    for (Size c = 0; c < headers.size(); ++c) {
        const std::expected<ParsedHeader, std::string> h = parse_header(headers[c], p, l);
        if (!h) {
            return std::unexpected(h.error());
        }
        const bool last = c + 1 == l.collections;
        if (h->bits != headers[c].size()) {
            return std::unexpected("the header has bits after its padding");
        }
        if (h->user_data != p.user_data || h->first != (c == 0) || h->last != last ||
            h->segments_per_band != (last ? l.last_segments : to_size(p.r_segments))) {
            return std::unexpected(
                "table 5-1: a field of the Mandatory Metadata is not as expected");
        }
        if (h->has_setup != has_setup(p, l, c)) {
            return std::unexpected("the Setup Metadata Flag is not as expected");
        }
        if (h->has_setup &&
            (h->ntz != transformed_bands(p) % 65536 || h->upshift != p.upshift ||
             h->downshift != p.downshift || h->is_signed != p.is_signed ||
             h->bit_depth != p.bit_depth % 16 || h->word_bytes != p.word_bytes % 8 ||
             h->transform != static_cast<int>(p.transform))) {
            return std::unexpected("table 5-2: a field of the Setup Metadata is not as expected");
        }
        if (p.transform == Transform::Pot || p.transform == Transform::Aat) {
            if (h->regions != regions_in_collection(l, c) % 65536 ||
                h->region_height != p.region_height) {
                return std::unexpected(
                    "the number of regions or the region height is not as expected");
            }
        }
        if (p.transform == Transform::Pot && (h->omega != p.omega || h->flip_mode != p.flip_mode)) {
            return std::unexpected("table 5-3: omega or the flip mode is not as expected");
        }
        if (p.transform == Transform::Aat && (h->psi != p.psi % 32 || h->input_z != p.nz % 65536)) {
            return std::unexpected("table 5-6: psi or the input Z size is not as expected");
        }
        parsed.push_back(*h);
    }
    return parsed;
}

/// The model of the decoder side.
///
/// @param[in] p the parameters.
/// @param[in] headers the header of every collection.
/// @param[in] downshifted the downshifted transformed image T-down.
/// @return the recovered image I (equal to the input of the encoder when D is 0 and the transform
/// is the identity, the IWT or the POT), or the reason it cannot be recovered. The inverse of the
/// AAT is user-defined (4.6.3.4) and is refused.
inline std::expected<Cube, std::string>
decode_cube(const Params &p, const std::vector<Bits> &headers, const Cube &downshifted) {
    const std::expected<std::vector<ParsedHeader>, std::string> parsed = read_headers(p, headers);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (p.transform == Transform::Aat) {
        return std::unexpected("4.6.3.4: the inverse of the affine transform is user-defined");
    }
    if (downshifted.nx != p.nx || downshifted.ny != p.ny || downshifted.nz != p.nz) {
        return std::unexpected("the transformed image does not have the sizes of the parameters");
    }
    const Cube transformed = undo_downshift(downshifted, p.downshift); // equation 14
    Cube upshifted;
    if (p.transform == Transform::Identity) {
        upshifted = transformed;
    } else if (p.transform == Transform::Iwt) {
        upshifted = iwt_unapply(transformed);
    } else {
        PotSide side;
        for (const ParsedHeader &h : *parsed) {
            for (const RegionSide &r : h.region_side) {
                side.region.push_back(r);
            }
        }
        if (side.region.size() != region_count(p)) {
            return std::unexpected("the headers do not describe every region");
        }
        // The flip of the first region of a collection depends on the previous
        // collection (equation 81), which the third piece does not carry for this collection; the
        // model derives all flips from B and C over the whole image and checks the third piece.
        derive_flips(side, p.flip_mode);       // equation 81
        if (p.flip_mode == FlipMode::Stable) { // the third piece must agree with equation 81
            Size last_region = 0;
            for (const ParsedHeader &h : *parsed) {
                last_region += h.regions;
                const RegionSide &r = side.region[last_region - 1];
                for (Size k = 0; k < r.ops.size(); ++k) {
                    if (h.last_flips[k] != r.ops[k].flip) {
                        return std::unexpected(
                            "table 5-5: a stored flip differs from the value of equation 81");
                    }
                }
            }
        }
        upshifted = pot_unapply(transformed, p, side);
    }
    return undo_upshift(upshifted, p.upshift); // equation 12
}

} // namespace testing122x1::reference

#endif // CCSDS122X1B1_FUZZ_REFMODEL_CODEC_HPP
