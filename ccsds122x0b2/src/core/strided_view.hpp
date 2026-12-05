// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_STRIDED_VIEW_HPP
#define CCSDS122X0B2_CORE_STRIDED_VIEW_HPP

// Hardware-ready core (C++17). A view of `size` elements of an array that somebody else owns,
// spaced `stride` elements apart: a row (stride 1) or a column (stride = pitch) of an image.

#include <ccsds122x0b2/core/array_view.hpp>
#include <ccsds122x0b2/core/contracts.hpp>

#include <cassert>
#include <cstddef>

namespace ccsds122::internal {

/// Asserts that a line of `size` elements spaced `stride` apart, starting at `first`, is inside an
/// array.
///
/// @param[in] array_size the number of elements of the array.
/// @param[in] first the index of the first element of the line.
/// @param[in] size the number of elements of the line.
/// @param[in] stride the distance between elements, at least 1.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the four numbers of a line in an array
constexpr void assert_line_in_array([[maybe_unused]] std::size_t array_size,
                                    [[maybe_unused]] std::size_t first,
                                    [[maybe_unused]] std::size_t size,
                                    [[maybe_unused]] std::size_t stride) noexcept {
    assert(stride >= 1U && size >= 1U && first < array_size &&
           (size - 1U) <= (array_size - 1U - first) / stride);
}
// NOLINTEND(bugprone-easily-swappable-parameters)

} // namespace ccsds122::internal

namespace ccsds122 {

/// Non-owning view of a line of elements of type T (T may be const).
template <typename T> class StridedView {
  public:
    /// An empty view.
    constexpr StridedView() noexcept = default;

    /// A view of a line of an array.
    ///
    /// @param[in] array the array that holds the line.
    /// @param[in] first index in the array of element 0 of the line.
    /// @param[in] size number of elements of the line, at least 1.
    /// @param[in] stride distance in the array between consecutive elements, at least 1.
    /// The last element must be inside the array.
    StridedView(ArrayView<T> array, std::size_t first, std::size_t size,
                std::size_t stride) noexcept
        : data_(array.data() + first), size_(size), stride_(stride) {
        internal::assert_line_in_array(array.size(), first, size, stride);
    }

    /// @return the number of elements.
    [[nodiscard]] constexpr std::size_t size() const noexcept { return size_; }

    /// @param[in] index element number; must be below size().
    /// @return the element.
    [[nodiscard]] T &operator[](std::size_t index) const noexcept {
        internal::assert_index_in_bounds(index, size_);
        return data_[index * stride_];
    }

  private:
    T *data_ = nullptr;
    std::size_t size_ = 0;
    std::size_t stride_ = 1;
};

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_STRIDED_VIEW_HPP
