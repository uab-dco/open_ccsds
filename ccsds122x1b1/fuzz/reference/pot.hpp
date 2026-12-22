// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.1-B-1: the pairwise orthogonal transform, its multilevel structure
// (4.5.5, equations 59 to 73), the flip modes (4.5.7, equations 80 and 81), the regions and the
// raster scan order (4.5.6, equations 74 to 79). The levels, their input sequences, the Boolean
// values b and the unpaired sequences are built exactly as the equations say, level by level, with
// no shortcut: a plan (sizes and b values per level) first, then the sequences.
#ifndef CCSDS122X1B1_FUZZ_REFMODEL_POT_HPP
#define CCSDS122X1B1_FUZZ_REFMODEL_POT_HPP

#include "arith.hpp"
#include "pairwise.hpp"
#include "params.hpp"

#include <string>
#include <utility>
#include <vector>

namespace testing122x1::reference {

// ---- The plan of a multilevel structure (4.5.5.2 to 4.5.5.4) ----------------------------------

/// What equations 62 to 65 and 69 to 71 fix for one level, without any sample.
struct LevelPlan {
    int level = 0;       ///< ell, from 1
    Size m = 0;          ///< M_ell, the number of input sequences (equation 63)
    Size p = 0;          ///< p_ell, the number of pairwise operations (equation 64)
    std::vector<bool> b; ///< b_ell^(i) for i = 0 to M_ell - 1 (equations 69 and 71)
};

/// The plan of a multilevel structure for N_Z input sequences.
struct Plan {
    Size nz = 0;                  ///< N_Z
    int levels = 0;               ///< the number of levels, ceil(log2 N_Z) when N_Z > 1 (4.5.5.2.3)
    std::vector<LevelPlan> level; ///< index ell - 1
};

/// Where a level takes the input sequence of a given index from (equation 70).
struct Source {
    bool unpaired = false; ///< true: U_(ell-1); false: a principal output P_(ell-1)^(index)
    Size index = 0;        ///< the pairwise operation of P (ignored for U)
};

/// Equation 70: the source of the input sequence I_ell^(i) of a level ell > 1.
/// The equation writes the level as ell in some places and as the
/// letter l in others, and figure 4-9 names the levels of an eight sequence structure "4st, 5nd,
/// 6rd"; the levels are read as 1, 2, 3.
///
/// @param[in] plan_prev the plan of level ell - 1.
/// @param[in] ell the level, 2 or more.
/// @param[in] m_ell M_ell.
/// @param[in] i the index of the input sequence.
/// @return where it comes from.
inline Source input_source(const LevelPlan &plan_prev, int ell, Size m_ell, Size i) {
    const bool prev_odd = plan_prev.m % 2 == 1;
    const bool even = ell % 2 == 0;
    Source s;
    if (prev_odd && ((even && i == m_ell - 1) || (!even && i == 0))) {
        s.unpaired = true;
    } else if (prev_odd && !even && i > 0) {
        s.index = i - 1;
    } else {
        s.index = i;
    }
    return s;
}

/// 4.5.5: the plan for N_Z sequences.
///
/// @param[in] nz N_Z >= 1.
/// @return the levels with M_ell, p_ell and b_ell.
inline Plan make_plan(Size nz) {
    Plan plan;
    plan.nz = nz;
    plan.levels = nz > 1 ? ceil_log2(nz) : 0;
    for (int ell = 1; ell <= plan.levels; ++ell) {
        LevelPlan lv;
        lv.level = ell;
        lv.m = ell == 1 ? nz : (plan.level[to_size(ell - 2)].m + 1) / 2; // equation 63
        lv.p = lv.m / 2;                                                 // equation 64
        lv.b.assign(lv.m, false);
        if (ell > 1) { // equation 71
            const LevelPlan &prev = plan.level[to_size(ell - 2)];
            for (Size i = 0; i < lv.m; ++i) {
                lv.b[i] = input_source(prev, ell, lv.m, i).unpaired;
            }
        }
        plan.level.push_back(lv);
    }
    return plan;
}

/// One pairwise operation of a level, as 4.5.5.3.5 to 4.5.5.3.7 place it.
struct Slot {
    Size first = 0;       ///< j, the index of the first of its two input sequences (equation 65)
    Size primary = 0;     ///< the index of the primary input sequence
    Size secondary = 0;   ///< the index of the secondary input sequence
    bool balanced = true; ///< balanced unless an input has b true (4.5.5.3.7)
};

/// @param[in] lv the plan of a level.
/// @param[in] i the index of a pairwise operation, 0 to p_ell - 1.
/// @return its inputs and type.
inline Slot slot_of(const LevelPlan &lv, Size i) {
    Slot s;
    s.first = (lv.level % 2 == 0 && lv.m % 2 == 1) ? 2 * i + 1 : 2 * i; // equation 65
    if (lv.b[s.first]) {                                                // 4.5.5.3.6
        s.secondary = s.first;
        s.primary = s.first + 1;
    } else {
        s.primary = s.first;
        s.secondary = s.first + 1;
    }
    s.balanced = !(lv.b[s.first] || lv.b[s.first + 1]); // 4.5.5.3.7
    return s;
}

/// @param[in] lv the plan of a level with M_ell odd.
/// @return the index of the unpaired input sequence U_ell takes (equation 67).
inline Size unpaired_index(const LevelPlan &lv) { return lv.level % 2 == 0 ? 0 : lv.m - 1; }

// ---- Side information of one region -----------------------------------------------------------

/// B, C and flip of one pairwise operation (4.5.7.3).
struct OpRecord {
    int level = 0;  ///< ell
    Size index = 0; ///< i
    bool balanced = true;
    int b = 1;         ///< B
    Int c = 0;         ///< C
    bool flip = false; ///< the flip input
};

/// The side information of one region (4.5.8): the N_Z nominal means and the (N_Z - 1) operations,
/// in the order of their detail outputs R^(1), R^(2), ... (equation 73).
struct RegionSide {
    Seq means;                 ///< m for z = 0 to N_Z - 1
    std::vector<OpRecord> ops; ///< D_L^(0), D_(L-1)^(0), ..., D_1^(p_1 - 1)
};

/// @param[in] side the side information of a region.
/// @param[in] level ell.
/// @param[in] index i.
/// @return the record of that operation, or null.
inline const OpRecord *find_op(const RegionSide &side, int level, Size index) {
    for (const OpRecord &op : side.ops) {
        if (op.level == level && op.index == index) {
            return &op;
        }
    }
    return nullptr;
}

/// Equation 81 for one operation (the cases r = 0, the sign changes and "otherwise").
///
/// @param[in] mode the flip mode.
/// @param[in] previous the record of the same operation in region r - 1, null when r = 0.
/// @param[in] b B of this operation in region r.
/// @param[in] c C of this operation in region r.
/// @return flip of this operation in region r.
inline bool next_flip(FlipMode mode, const OpRecord *previous, int b, Int c) {
    if (mode == FlipMode::Bypass || previous == nullptr) { // equation 80, and r = 0 of equation 81
        return false;
    }
    if (b == -1 && previous->b == -1 &&
        ((c >= 0 && previous->c < 0) || (c < 0 && previous->c >= 0))) {
        return !previous->flip;
    }
    return previous->flip;
}

/// The order of the detail outputs (equation 73): levels from the last down to 1, and within a
/// level in ascending order of operation.
///
/// @param[in] plan the plan.
/// @return the pairs (ell, i) in that order.
inline std::vector<std::pair<int, Size>> detail_order(const Plan &plan) {
    std::vector<std::pair<int, Size>> order;
    for (int ell = plan.levels; ell >= 1; --ell) {
        for (Size i = 0; i < plan.level[to_size(ell - 1)].p; ++i) {
            order.emplace_back(ell, i);
        }
    }
    return order;
}

// ---- The multilevel structure on one region ---------------------------------------------------

/// 4.5.5: the forward multilevel structure on N_Z sequences of the same length.
///
/// @param[in] s the input sequences S^(0), ..., S^(N_Z - 1) (equation 59).
/// @param[in] omega the arithmetic precision.
/// @param[in] mode the flip mode.
/// @param[in] previous the side information of region r - 1, null for r = 0.
/// @param[out] side the side information of this region.
/// @return the output sequences R^(0), ..., R^(N_Z - 1) (equation 60).
inline std::vector<Seq> multilevel_forward(const std::vector<Seq> &s, int omega, FlipMode mode,
                                           const RegionSide *previous, RegionSide &side) {
    const Plan plan = make_plan(s.size());
    side = RegionSide{};
    // Equations 68 and 61: the mean-subtraction on each input.
    std::vector<Seq> input;
    for (const Seq &seq : s) {
        const Int m = nominal_mean(seq);
        side.means.push_back(m);
        input.push_back(mean_subtract(seq, m));
    }
    if (plan.levels == 0) { // N_Z = 1, equation 61
        return input;
    }
    std::vector<std::vector<OpRecord>> records(to_size(plan.levels));
    std::vector<std::vector<Seq>> principal(to_size(plan.levels));
    std::vector<std::vector<Seq>> detail(to_size(plan.levels));
    std::vector<Seq> unpaired(to_size(plan.levels));
    for (int ell = 1; ell <= plan.levels; ++ell) {
        const LevelPlan &lv = plan.level[to_size(ell - 1)];
        if (ell > 1) { // equation 70: the input sequences of this level
            const LevelPlan &prev = plan.level[to_size(ell - 2)];
            input.clear();
            for (Size i = 0; i < lv.m; ++i) {
                const Source src = input_source(prev, ell, lv.m, i);
                input.push_back(src.unpaired ? unpaired[to_size(ell - 2)]
                                             : principal[to_size(ell - 2)][src.index]);
            }
        }
        for (Size i = 0; i < lv.p; ++i) {
            const Slot slot = slot_of(lv, i);
            const Seq &x = input[slot.primary];
            const Seq &y = input[slot.secondary];
            OpRecord rec;
            rec.level = ell;
            rec.index = i;
            rec.balanced = slot.balanced;
            const Training tr = train(scaled_statistics(x, y), omega, slot.balanced);
            rec.b = tr.b;
            rec.c = tr.c;
            rec.flip = next_flip(mode, previous == nullptr ? nullptr : find_op(*previous, ell, i),
                                 rec.b, rec.c);
            const Weights w = weights(rec.b, rec.c, omega, slot.balanced);
            Seq chi;
            Seq phi;
            for (Size k = 0; k < x.size(); ++k) {
                const PairValues v = pair_forward(x[k], y[k], rec.b, rec.c, rec.flip, w, omega);
                chi.push_back(v.principal);
                phi.push_back(v.detail);
            }
            principal[to_size(ell - 1)].push_back(chi);
            detail[to_size(ell - 1)].push_back(phi);
            records[to_size(ell - 1)].push_back(rec);
        }
        if (lv.m % 2 == 1) { // equation 67
            unpaired[to_size(ell - 1)] = input[unpaired_index(lv)];
        }
    }
    std::vector<Seq> r;
    r.push_back(principal[to_size(plan.levels - 1)][0]); // equation 72
    for (const auto &[ell, i] : detail_order(plan)) {    // equation 73
        r.push_back(detail[to_size(ell - 1)][i]);
        side.ops.push_back(records[to_size(ell - 1)][i]);
    }
    return r;
}

/// 4.5.9.2: the inverse multilevel structure, level by level from the last, then the inverse
/// mean-subtractions.
///
/// @param[in] r the sequences R^(0), ..., R^(N_Z - 1).
/// @param[in] side the side information of the region (with the flips set).
/// @param[in] omega the arithmetic precision.
/// @return the sequences S^(0), ..., S^(N_Z - 1).
inline std::vector<Seq> multilevel_inverse(const std::vector<Seq> &r, const RegionSide &side,
                                           int omega) {
    const Plan plan = make_plan(r.size());
    if (side.means.size() != r.size() || side.ops.size() + 1 != r.size()) {
        fail("multilevel_inverse: the side information does not match N_Z");
    }
    std::vector<Seq> input = r; // the input sequences of the level just inverted, level by level
    if (plan.levels > 0) {
        const auto order = detail_order(plan);
        std::vector<std::vector<Seq>> detail(to_size(plan.levels));
        for (int ell = 1; ell <= plan.levels; ++ell) {
            detail[to_size(ell - 1)].assign(plan.level[to_size(ell - 1)].p, Seq{});
        }
        for (Size k = 0; k < order.size(); ++k) {
            detail[to_size(order[k].first - 1)][order[k].second] = r[k + 1];
        }
        // principal[ell - 1][i] is known for ell = L (equation 72) and filled below for the others.
        std::vector<std::vector<Seq>> principal(to_size(plan.levels));
        for (int ell = 1; ell <= plan.levels; ++ell) {
            principal[to_size(ell - 1)].assign(plan.level[to_size(ell - 1)].p, Seq{});
        }
        principal[to_size(plan.levels - 1)][0] = r[0];
        std::vector<Seq> unpaired(to_size(plan.levels));
        for (int ell = plan.levels; ell >= 1; --ell) {
            const LevelPlan &lv = plan.level[to_size(ell - 1)];
            std::vector<Seq> level_input(lv.m, Seq{});
            for (Size i = 0; i < lv.p; ++i) {
                const Slot slot = slot_of(lv, i);
                const OpRecord *rec = find_op(side, ell, i);
                if (rec == nullptr) {
                    fail("multilevel_inverse: missing operation record");
                }
                const Weights w = weights(rec->b, rec->c, omega, slot.balanced);
                Seq x;
                Seq y;
                const Seq &chi = principal[to_size(ell - 1)][i];
                const Seq &phi = detail[to_size(ell - 1)][i];
                for (Size k = 0; k < chi.size(); ++k) {
                    const PairValues v =
                        pair_inverse(chi[k], phi[k], rec->b, rec->c, rec->flip, w, omega);
                    x.push_back(v.principal);
                    y.push_back(v.detail);
                }
                level_input[slot.primary] = x;
                level_input[slot.secondary] = y;
            }
            if (lv.m % 2 == 1) { // the unpaired sequence is an output of the level (equation 67)
                level_input[unpaired_index(lv)] = unpaired[to_size(ell - 1)];
            }
            // The input sequences of this level are the outputs P and U of the level below
            // (equation 70, read backwards).
            if (ell > 1) {
                const LevelPlan &prev = plan.level[to_size(ell - 2)];
                for (Size i = 0; i < lv.m; ++i) {
                    const Source src = input_source(prev, ell, lv.m, i);
                    if (src.unpaired) {
                        unpaired[to_size(ell - 2)] = level_input[i];
                    } else {
                        principal[to_size(ell - 2)][src.index] = level_input[i];
                    }
                }
            } else {
                input = level_input;
            }
        }
    }
    std::vector<Seq> s;
    for (Size z = 0; z < input.size(); ++z) { // equation 35
        s.push_back(mean_restore(input[z], side.means[z]));
    }
    return s;
}

// ---- The image: regions and raster scan (4.5.6) -----------------------------------------------

/// The side information of the whole image, one entry per region.
struct PotSide {
    std::vector<RegionSide> region; ///< r = 0 to ceil(N_Y / F) - 1
};

/// Equation 74.
///
/// @param[in] ny N_Y.
/// @param[in] f F.
/// @param[in] r the region.
/// @return its height f_r.
inline Size region_height_of(Size ny, Size f, Size r) {
    return (ny - r * f) < f ? (ny - r * f) : f;
}

/// Equations 75 and 76: the sequence of band z of region r in raster scan order.
///
/// @param[in] a an image.
/// @param[in] f F.
/// @param[in] r the region.
/// @param[in] z the band.
/// @return theta_0, ..., theta_(f_r N_X - 1).
inline Seq region_sequence(const Cube &a, Size f, Size r, Size z) {
    Seq theta;
    const Size count = region_height_of(a.ny, f, r) * a.nx;
    for (Size i = 0; i < count; ++i) {
        theta.push_back(a.at(i % a.nx, i / a.nx + r * f, z));
    }
    return theta;
}

/// Equation 79: writes a region sequence into band z of region r of an image.
///
/// @param[in,out] a the image.
/// @param[in] f F.
/// @param[in] r the region.
/// @param[in] z the band.
/// @param[in] theta the sequence.
inline void put_region_sequence(Cube &a, Size f, Size r, Size z, const Seq &theta) {
    for (Size i = 0; i < theta.size(); ++i) {
        a.at(i % a.nx, i / a.nx + r * f, z) = theta[i];
    }
}

/// 4.5.6.4: the POT of an upshifted input image.
///
/// @param[in] image the upshifted input image I-up.
/// @param[in] p the parameters (F, omega and the flip mode are used).
/// @param[out] side the side information of every region.
/// @return the transformed image T.
inline Cube pot_apply(const Cube &image, const Params &p, PotSide &side) {
    Cube out(image.nx, image.ny, image.nz);
    side.region.clear();
    const Size f = to_size(p.region_height);
    for (Size r = 0; r < region_count(p); ++r) {
        std::vector<Seq> s; // equation 77
        for (Size z = 0; z < image.nz; ++z) {
            s.push_back(region_sequence(image, f, r, z));
        }
        RegionSide region;
        const std::vector<Seq> res = multilevel_forward(
            s, p.omega, p.flip_mode, r == 0 ? nullptr : &side.region[r - 1], region);
        for (Size z = 0; z < image.nz; ++z) { // equation 78
            put_region_sequence(out, f, r, z, res[z]);
        }
        side.region.push_back(region);
    }
    return out;
}

/// 4.5.9: the inverse POT.
///
/// @param[in] image the transformed image T.
/// @param[in] p the parameters.
/// @param[in] side the side information of every region, flips included.
/// @return the upshifted input image.
inline Cube pot_unapply(const Cube &image, const Params &p, const PotSide &side) {
    Cube out(image.nx, image.ny, image.nz);
    const Size f = to_size(p.region_height);
    for (Size r = 0; r < region_count(p); ++r) {
        std::vector<Seq> t;
        for (Size z = 0; z < image.nz; ++z) {
            t.push_back(region_sequence(image, f, r, z));
        }
        const std::vector<Seq> s = multilevel_inverse(t, side.region[r], p.omega);
        for (Size z = 0; z < image.nz; ++z) {
            put_region_sequence(out, f, r, z, s[z]);
        }
    }
    return out;
}

/// Equation 81 over the regions: sets the flip input of every operation from B and C.
///
/// @param[in,out] side the side information with B and C set; the flips are overwritten.
/// @param[in] mode the flip mode.
inline void derive_flips(PotSide &side, FlipMode mode) {
    for (Size r = 0; r < side.region.size(); ++r) {
        for (OpRecord &op : side.region[r].ops) {
            const OpRecord *prev =
                r == 0 ? nullptr : find_op(side.region[r - 1], op.level, op.index);
            op.flip = next_flip(mode, prev, op.b, op.c);
        }
    }
}

/// @param[in] nz N_Z.
/// @return the plan as text, one line per level: M, p, the b values and the operations with their
/// primary and secondary input and type; then the order of the detail outputs.
inline std::string describe_plan(Size nz) {
    const Plan plan = make_plan(nz);
    std::string text;
    for (const LevelPlan &lv : plan.level) {
        text += "L" + std::to_string(lv.level) + " M=" + std::to_string(lv.m) +
                " p=" + std::to_string(lv.p) + " b=";
        for (const bool is_unpaired : lv.b) {
            text += is_unpaired ? 'T' : 'F';
        }
        for (Size i = 0; i < lv.p; ++i) {
            const Slot s = slot_of(lv, i);
            text += " op" + std::to_string(i) + "(x=" + std::to_string(s.primary) +
                    ",y=" + std::to_string(s.secondary) + (s.balanced ? ",bal)" : ",unb)");
        }
        if (lv.m % 2 == 1) {
            text += " U=" + std::to_string(unpaired_index(lv));
        }
        text += "\n";
    }
    text += "R:";
    for (const auto &[ell, i] : detail_order(plan)) {
        text += " D" + std::to_string(ell) + "." + std::to_string(i);
    }
    return text;
}

} // namespace testing122x1::reference

#endif // CCSDS122X1B1_FUZZ_REFMODEL_POT_HPP
