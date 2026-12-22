// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_IDENTITY_TRANSFORM_HPP
#define CCSDS122X1B1_CORE_IDENTITY_TRANSFORM_HPP

// Hardware-ready core (C++17). The identity transform (4.3): T = I-up, no side information.

#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/contracts.hpp>
#include <ccsds122x1b1/core/sample_types.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds122x1 {

/// @req 4.3.3 Equation 16. Copies the upshifted samples of one vector into the transformed
/// vector.
///
/// @tparam Sample the type of the transformed samples, int32_t or int64_t.
/// @param[in] input the samples of I-up.
/// @param[out] output at least as many elements as the input; receives T.
template <typename Sample>
inline void identity_transform(ArrayView<const std::int32_t> input,
                               ArrayView<Sample> output) noexcept {
    static_assert(is_transform_sample<Sample>);
    internal::assert_capacity(output.size(), input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        output[i] = static_cast<Sample>(input[i]);
    }
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_IDENTITY_TRANSFORM_HPP
