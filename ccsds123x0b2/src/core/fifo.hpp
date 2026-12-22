// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_FIFO_HPP
#define CCSDS123X0B2_CORE_FIFO_HPP

// Hardware-ready core (C++17). A first in, first out queue of fixed capacity: the boundary between
// the predictor and the entropy coder. In software the two sides run in turns; in hardware this
// is where a stream between two processes goes.

#include <ccsds123x0b2/core/contracts.hpp>
#include <ccsds123x0b2/core/symbol.hpp>

#include <array>

namespace ccsds123 {

/// A queue of at most Capacity elements.
template <typename T, unsigned Capacity> class Fifo {
    static_assert(Capacity > 0U && (Capacity & (Capacity - 1U)) == 0U,
                  "the capacity is a power of two, so that the ring index is a mask");

  public:
    /// @return whether the queue holds nothing.
    [[nodiscard]] bool empty() const noexcept { return count_ == 0U; }

    /// @return whether no further element fits.
    [[nodiscard]] bool full() const noexcept { return count_ == Capacity; }

    /// @return the number of elements held.
    [[nodiscard]] unsigned size() const noexcept { return count_; }

    /// @param[in] item the element to append; the queue must not be full.
    void push(const T &item) noexcept {
        internal::assert_precondition(!full());
        items_[(head_ + count_) & (Capacity - 1U)] = item;
        ++count_;
    }

    /// @return the oldest element, removed from the queue; the queue must not be empty.
    [[nodiscard]] T pop() noexcept {
        internal::assert_precondition(!empty());
        const T item = items_[head_];
        head_ = (head_ + 1U) & (Capacity - 1U);
        --count_;
        return item;
    }

  private:
    std::array<T, Capacity> items_ = {};
    unsigned head_ = 0;
    unsigned count_ = 0;
};

/// Capacity of the queue between the predictor and the entropy coder.
inline constexpr unsigned kSymbolQueueCapacity = 4U;

/// The queue between the predictor and the entropy coder.
using SymbolQueue = Fifo<Symbol, kSymbolQueueCapacity>;

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_FIFO_HPP
