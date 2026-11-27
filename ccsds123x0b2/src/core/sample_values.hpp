// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_SAMPLE_VALUES_HPP
#define CCSDS123X0B2_CORE_SAMPLE_VALUES_HPP

// Hardware-ready core (C++17). The values that the predictor stages compute for one sample, named
// after the quantities of section 4 and visible to the caller.

#include <ccsds123x0b2/core/image_params.hpp>

#include <cstdint>

namespace ccsds123 {

/// What is known about sample sz(t) before its value or its mapped index: the same in
/// compression and decompression. @req 4.4 4.7 4.8.2
struct Prediction {
    Sample local_sum = 0;                    ///< sigma_z(t); 0 at t = 0, where it is not defined
    Sample predicted_central_difference = 0; ///< hat d_z(t); 0 at t = 0
    Sample high_resolution = 0;              ///< breve s_z(t), 4.7.2; 0 at t = 0
    Sample double_resolution = 0;            ///< tilde s_z(t), 4.7.3
    Sample predicted = 0;                    ///< hat s_z(t), 4.7.4
    std::uint32_t max_error = 0;             ///< m_z(t), 4.8.2.1; 0 at t = 0
};

/// Everything the predictor computes for sample sz(t).
struct SampleValues {
    Prediction prediction;
    Sample quantizer_index = 0;     ///< qz(t), 4.8.1
    Sample reconstructed = 0;       ///< s'z(t), the clipped quantizer bin center, equation (48)
    Sample representative = 0;      ///< s''z(t), the sample representative, 4.9
    std::uint32_t mapped_index = 0; ///< delta_z(t), 4.11
};

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_SAMPLE_VALUES_HPP
