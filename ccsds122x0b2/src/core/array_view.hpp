// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_ARRAY_VIEW_HPP
#define CCSDS122X0B2_CORE_ARRAY_VIEW_HPP

// Hardware-ready core (C++17). A view of an array that somebody else owns. All memory of the core
// whose size depends on the vector length is passed in through these views (C++17 has no
// std::span).
//
// Local copy of the same class of ccsds124x0b1, unchanged except for the namespace
// (which copied it from ccsds123x0b2).

#include <ccsds122x0b2/core/contracts.hpp>

#include <cstddef>

namespace ccsds122 {

/// Non-owning view of `size` contiguous elements of type T (T may be const).
template <typename T> class ArrayView {
  public:
    /// An empty view.
    constexpr ArrayView() noexcept = default;

    /// A view of an array.
    ///
    /// @param[in] data first element; may be null only when size is 0.
    /// @param[in] size number of elements.
    constexpr ArrayView(T *data, std::size_t size) noexcept : data_(data), size_(size) {}

    /// @return the first element, or null for an empty view made by default.
    [[nodiscard]] constexpr T *data() const noexcept { return data_; }

    /// @return the number of elements.
    [[nodiscard]] constexpr std::size_t size() const noexcept { return size_; }

    /// @param[in] index element number; must be below size().
    /// @return the element.
    [[nodiscard]] T &operator[](std::size_t index) const noexcept {
        internal::assert_index_in_bounds(index, size_);
        return data_[index];
    }

  private:
    T *data_ = nullptr;
    std::size_t size_ = 0;
};

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_ARRAY_VIEW_HPP
