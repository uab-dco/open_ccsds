// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The reference of the multilevel structure and of the POT of a region (4.5.5 to 4.5.9), written
// from the equations of the text and sharing nothing with the core. Every output sequence of a
// pairwise operation gets a fresh identity (no slot is reused); the levels, the inputs of each
// level and their Boolean values follow equations 62 to 73 literally. The region transform composes
// this structure with the pairwise reference of reference_pairwise.hpp: mean subtraction (equation
// 33), training over exact moments (equations 36 to 39), the flips of equations 80 and 81 kept by
// (level, index), and the lifting of equations 50 to 54. The inverse follows 4.5.9. It also holds
// the C function of annex F3 and the literal table F-2, used as oracles of the structure. Test
// code.
// Test code: plain loops read more clearly than the algorithms that cppcheck suggests.
// cppcheck-suppress-file useStlAlgorithm
#ifndef CCSDS122X1B1_FUZZ_REFERENCE_POT_HPP
#define CCSDS122X1B1_FUZZ_REFERENCE_POT_HPP

#include "reference_pairwise.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

namespace testing122x1 {

/// One pairwise operation of the reference structure.
struct RefOperation {
    int level = 0;
    int index = 0;
    int primary = 0;   ///< identity of the primary input sequence
    int secondary = 0; ///< identity of the secondary input sequence
    int principal = 0; ///< identity of the principal output sequence
    int detail = 0;    ///< identity of the detail output sequence
    bool unbalanced = false;
};

/// The reference multilevel structure of NZ sequences. Inputs have the identities 0 to NZ - 1.
struct RefStructure {
    std::vector<RefOperation> operations; ///< in the order they run: ascending level, then index
    std::vector<int> outputs;             ///< identities of R(0) ... R(NZ - 1)
    int levels = 0;
};

/// @req 4.5.5 Equations 59 to 73.
/// @param[in] bands NZ, at least 1.
/// @return the structure.
[[nodiscard]] inline RefStructure reference_structure(int bands) {
    RefStructure out;
    if (bands == 1) {
        out.outputs = {0};
        return out;
    }
    int levels = 0;
    for (int reach = 1; reach < bands; reach *= 2) {
        ++levels;
    }
    out.levels = levels;
    std::vector<int> m(static_cast<std::size_t>(levels) + 2, 0); // M_l, 1-based
    m[1] = bands;
    for (int l = 2; l <= levels; ++l) {
        m[static_cast<std::size_t>(l)] = (m[static_cast<std::size_t>(l) - 1] + 1) / 2; // (63)
    }
    int next_id = bands;
    std::vector<std::vector<int>> principal(static_cast<std::size_t>(levels) + 1);
    std::vector<std::vector<int>> detail(static_cast<std::size_t>(levels) + 1);
    std::vector<int> unpaired(static_cast<std::size_t>(levels) + 1, -1);
    for (int l = 1; l <= levels; ++l) {
        const int count = m[static_cast<std::size_t>(l)];
        std::vector<int> input(static_cast<std::size_t>(count));
        std::vector<bool> carried(static_cast<std::size_t>(count), false);
        for (int i = 0; i < count; ++i) {
            const std::size_t si = static_cast<std::size_t>(i);
            if (l == 1) {
                input[si] = i; // (68), (69)
                continue;
            }
            const std::size_t lp = static_cast<std::size_t>(l) - 1;
            const bool previous_odd = (m[lp] % 2) == 1;
            const bool takes_unpaired =
                previous_odd && (((l % 2 == 0) && i == count - 1) || ((l % 2 == 1) && i == 0));
            if (takes_unpaired) { // (70), (71)
                input[si] = unpaired[lp];
                carried[si] = true;
            } else if (previous_odd && (l % 2 == 1) && i > 0) {
                input[si] = principal[lp][si - 1];
            } else {
                input[si] = principal[lp][si];
            }
        }
        const int pairs = count / 2; // (64)
        const std::size_t sl = static_cast<std::size_t>(l);
        for (int i = 0; i < pairs; ++i) {
            const int j = (l % 2 == 0 && count % 2 == 1) ? (2 * i) + 1 : 2 * i; // (65)
            const std::size_t sj = static_cast<std::size_t>(j);
            RefOperation op;
            op.level = l;
            op.index = i;
            if (carried[sj]) { // (66): I(j) is the secondary input
                op.primary = input[sj + 1];
                op.secondary = input[sj];
            } else {
                op.primary = input[sj];
                op.secondary = input[sj + 1];
            }
            op.unbalanced = carried[sj] || carried[sj + 1];
            op.principal = next_id++;
            op.detail = next_id++;
            principal[sl].push_back(op.principal);
            detail[sl].push_back(op.detail);
            out.operations.push_back(op);
        }
        if (count % 2 == 1) { // (67)
            unpaired[sl] = (l % 2 == 0) ? input[0] : input[static_cast<std::size_t>(count) - 1];
        }
    }
    out.outputs.push_back(principal[static_cast<std::size_t>(levels)][0]); // (72)
    for (int l = levels; l >= 1; --l) {                                    // (73)
        for (const int id : detail[static_cast<std::size_t>(l)]) {
            out.outputs.push_back(id);
        }
    }
    return out;
}

/// @req annex F3 The weights of the POT, as the C function of the annex gives them (read as C, with
/// `===` as `==` and `<cmath>`).
/// @param[in] ntz the number of bands, at least 1.
/// @return the weights.
[[nodiscard]] inline std::vector<double> reference_potweights(int ntz) {
    std::vector<double> weights(static_cast<std::size_t>(ntz), 0.0);
    int index = ntz - 1;
    int current_level = 0;
    int bands_in_this_level = ntz;
    int bands_in_the_previous_level = 0;
    while (bands_in_this_level > 1) {
        const int operations_in_this_level = bands_in_this_level / 2;
        for (int j = 0; j < operations_in_this_level; j++) {
            if (bands_in_the_previous_level % 2 == 1 &&
                ((j == 0 && current_level % 2 == 1) ||
                 (j == operations_in_this_level - 1 && current_level % 2 == 0))) {
                weights[static_cast<std::size_t>(index--)] = std::pow(2.0, current_level - 2);
            } else {
                weights[static_cast<std::size_t>(index--)] = std::pow(2.0, current_level - 1);
            }
        }
        bands_in_the_previous_level = bands_in_this_level;
        bands_in_this_level = (bands_in_this_level / 2) + (bands_in_this_level % 2);
        current_level++;
    }
    weights[0] = std::pow(2.0, current_level);
    return weights;
}

/// @param[in] bands NZ, 1 to 16.
/// @return the row of table F-2 for that number of bands, typed from the table.
[[nodiscard]] inline std::vector<double> table_f2(int bands) {
    static const std::vector<std::vector<double>> rows{
        {1},
        {2, 0.5},
        {4, 0.5, 0.5},
        {4, 1, 0.5, 0.5},
        {8, 1, 0.5, 0.5, 0.5},
        {8, 1, 1, 0.5, 0.5, 0.5},
        {8, 2, 1, 0.5, 0.5, 0.5, 0.5},
        {8, 2, 1, 1, 0.5, 0.5, 0.5, 0.5},
        {16, 2, 1, 1, 0.5, 0.5, 0.5, 0.5, 0.5},
        {16, 2, 1, 1, 1, 0.5, 0.5, 0.5, 0.5, 0.5},
        {16, 2, 2, 1, 1, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5},
        {16, 2, 2, 1, 1, 1, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5},
        {16, 4, 1, 2, 1, 1, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5},
        {16, 4, 1, 2, 1, 1, 1, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5},
        {16, 4, 2, 2, 1, 1, 1, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5},
        {16, 4, 2, 2, 1, 1, 1, 1, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5}};
    require(bands >= 1 && bands <= 16);
    return rows[static_cast<std::size_t>(bands) - 1];
}

/// The rate-allocation weights that the structure implies: 2^L for R(0), and for the detail of an
/// operation of level l, 2^(l-2) if it is balanced and 2^(l-3) if it is not (annex F3 with the
/// levels counted from 1).
///
/// @param[in] structure the reference structure.
/// @return the weight of each output sequence R(z).
[[nodiscard]] inline std::vector<double> structure_weights(const RefStructure &structure) {
    std::map<int, double> by_identity;
    for (const RefOperation &op : structure.operations) {
        by_identity[op.detail] = std::pow(2.0, op.level - (op.unbalanced ? 3 : 2));
    }
    std::vector<double> out;
    out.push_back(std::pow(2.0, structure.levels));
    for (std::size_t z = 1; z < structure.outputs.size(); ++z) {
        out.push_back(by_identity.at(structure.outputs[z]));
    }
    return out;
}

/// 128-bit sums for the long sequences of the region reference.
__extension__ typedef __int128 Int128;
__extension__ typedef unsigned __int128 UInt128;

/// @param[in] value a 128-bit value.
/// @return the same value as a bignum.
[[nodiscard]] inline BigInt big_from(Int128 value) {
    const bool negative = value < 0;
    const UInt128 magnitude = negative ? -static_cast<UInt128>(value) : static_cast<UInt128>(value);
    BigInt out =
        BigInt::from_uint64(static_cast<std::uint64_t>(magnitude >> 64U)) * BigInt::pow2(64) +
        BigInt::from_uint64(static_cast<std::uint64_t>(magnitude));
    return negative ? -out : out;
}

/// Equation 36 over 128-bit sums, for sequences of up to 2^22 samples of up to 35 bits.
///
/// @param[in] x the primary sequence.
/// @param[in] y the secondary sequence.
/// @return the moments.
[[nodiscard]] inline RefMoments reference_moments_fast(const Sequence &x, const Sequence &y) {
    Int128 sx = 0;
    Int128 sy = 0;
    Int128 sxx = 0;
    Int128 syy = 0;
    Int128 sxy = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        sx += x[i];
        sy += y[i];
        sxx += static_cast<Int128>(x[i]) * x[i];
        syy += static_cast<Int128>(y[i]) * y[i];
        sxy += static_cast<Int128>(x[i]) * y[i];
    }
    const Int128 n = static_cast<Int128>(x.size());
    return RefMoments{.variance_x = big_from((n * sxx) - (sx * sx)),
                      .variance_y = big_from((n * syy) - (sy * sy)),
                      .covariance = big_from((n * sxy) - (sx * sy))};
}

/// The side information of one pairwise operation of a region.
struct RefOperationInfo {
    int b = 1;
    int c = 0;
    bool flip = false;
};

/// The side information of a region, by (level, index).
struct RefRegionInfo {
    std::vector<std::int64_t> means;
    std::map<std::pair<int, int>, RefOperationInfo> operations;
};

/// @req 4.5.7.4, 4.5.7.5 Equations 80 and 81.
/// @param[in] stable whether the mode is stable.
/// @param[in] previous the operation in the previous region, or null for the first region.
/// @param[in] b B of this region.
/// @param[in] c C of this region.
/// @return the flip input.
[[nodiscard]] inline bool reference_flip(bool stable, const RefOperationInfo *previous, int b,
                                         int c) {
    if (!stable || previous == nullptr) {
        return false;
    }
    if (b == -1 && previous->b == -1 &&
        ((c >= 0 && previous->c < 0) || (c < 0 && previous->c >= 0))) {
        return !previous->flip;
    }
    return previous->flip;
}

/// The forward POT of one region over sequences with identities.
///
/// @req 4.5.5, 4.5.6, 4.5.7
/// @param[in] structure the reference structure.
/// @param[in] inputs the NZ sequences S(z).
/// @param[in] omega 9 to 16.
/// @param[in] stable whether the flip mode is stable.
/// @param[in] previous the information of the previous region, or null.
/// @param[out] info the information of this region.
/// @return the NZ output sequences R(z).
[[nodiscard]] inline std::vector<Sequence>
reference_region_forward(const RefStructure &structure, const std::vector<Sequence> &inputs,
                         unsigned omega, bool stable, const RefRegionInfo *previous,
                         RefRegionInfo &info) {
    std::map<int, Sequence> sequences;
    info.means.clear();
    info.operations.clear();
    for (std::size_t z = 0; z < inputs.size(); ++z) {
        const std::int64_t mean = reference_mean(inputs[z]);
        info.means.push_back(mean);
        Sequence y = inputs[z];
        for (std::int64_t &value : y) {
            value -= mean;
        }
        sequences[static_cast<int>(z)] = y;
    }
    for (const RefOperation &op : structure.operations) {
        const Sequence &x = sequences.at(op.primary);
        const Sequence &y = sequences.at(op.secondary);
        const RefTraining training =
            reference_training(reference_moments_fast(x, y), omega, op.unbalanced);
        const std::pair<int, int> key{op.level, op.index};
        const RefOperationInfo *before = nullptr;
        if (previous != nullptr) {
            before = &previous->operations.at(key);
        }
        const bool flip = reference_flip(stable, before, training.b, training.c);
        info.operations[key] = RefOperationInfo{.b = training.b, .c = training.c, .flip = flip};
        const RefWeights weights =
            reference_weights<AnnexGArithmetic>(omega, training.b, training.c, flip, op.unbalanced);
        Sequence principal(x.size());
        Sequence detail(x.size());
        for (std::size_t i = 0; i < x.size(); ++i) {
            const RefPair out = reference_pairwise_forward(omega, training.c, weights, x[i], y[i]);
            principal[i] = out.first;
            detail[i] = out.second;
        }
        sequences[op.principal] = principal;
        sequences[op.detail] = detail;
    }
    std::vector<Sequence> outputs;
    for (const int id : structure.outputs) {
        outputs.push_back(sequences.at(id));
    }
    return outputs;
}

/// The inverse POT of one region.
///
/// @req 4.5.9
/// @param[in] structure the reference structure.
/// @param[in] outputs the NZ sequences R(z).
/// @param[in] omega 9 to 16.
/// @param[in] info the side information of the region, with the flips.
/// @return the NZ input sequences S(z).
[[nodiscard]] inline std::vector<Sequence>
reference_region_inverse(const RefStructure &structure, const std::vector<Sequence> &outputs,
                         unsigned omega, const RefRegionInfo &info) {
    std::map<int, Sequence> sequences;
    for (std::size_t z = 0; z < outputs.size(); ++z) {
        sequences[structure.outputs[z]] = outputs[z];
    }
    for (std::size_t step = structure.operations.size(); step > 0; --step) {
        const RefOperation &op = structure.operations[step - 1];
        const RefOperationInfo &data = info.operations.at({op.level, op.index});
        const RefWeights weights =
            reference_weights<AnnexGArithmetic>(omega, data.b, data.c, data.flip, op.unbalanced);
        const Sequence &principal = sequences.at(op.principal);
        const Sequence &detail = sequences.at(op.detail);
        Sequence x(principal.size());
        Sequence y(principal.size());
        for (std::size_t i = 0; i < principal.size(); ++i) {
            const RefPair back =
                reference_pairwise_inverse(omega, data.c, weights, principal[i], detail[i]);
            x[i] = back.first;
            y[i] = back.second;
        }
        sequences[op.primary] = x;
        sequences[op.secondary] = y;
    }
    std::vector<Sequence> inputs;
    for (std::size_t z = 0; z < outputs.size(); ++z) {
        Sequence s = sequences.at(static_cast<int>(z));
        for (std::int64_t &value : s) {
            value += info.means[z];
        }
        inputs.push_back(s);
    }
    return inputs;
}

} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_REFERENCE_POT_HPP
