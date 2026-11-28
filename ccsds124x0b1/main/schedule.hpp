// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// How the compressor tool chooses the parameters of each cycle (3.3.2). Tool code.
//
// NOT FROM THE STANDARD, which leaves R_t, p_t, f_t and r_t to the user and defines no schedule.
// This schedule has one R for the whole stream, and one period for each of the three
// flags. This is the one place to change.
#ifndef CCSDS124X0B1_MAIN_SCHEDULE_HPP
#define CCSDS124X0B1_MAIN_SCHEDULE_HPP

#include <ccsds124x0b1/core/params.hpp>

#include <cstdint>

namespace tool124 {

/// A schedule of parameters.
struct Schedule {
    std::uint8_t robustness = 0U;           ///< R, the R_t of every cycle, 0 to 7
    std::uint64_t new_mask_period = 0U;     ///< period of p_t; 0: p_t is never 1
    std::uint64_t send_mask_period = 0U;    ///< period of f_t; 0: only where 3.3.2 asks for it
    std::uint64_t uncompressed_period = 0U; ///< period of r_t; 0: only where 3.3.2 asks for it
};

/// @param[in] period a period, or 0.
/// @param[in] t a time index.
/// @return whether the flag of that period is set at t: at t = period, 2 period, and so on,
///         never at t = 0.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a period, then a time
[[nodiscard]] constexpr bool due(std::uint64_t period, std::uint64_t t) noexcept {
    return period != 0U && t != 0U && t % period == 0U;
}

/// @param[in] schedule a schedule.
/// @param[in] t the time index of a cycle.
/// @return its parameters, with f_t = r_t = 1 when t <= R, as 3.3.2 c and d require.
[[nodiscard]] constexpr ccsds124::CycleParams schedule_params(const Schedule &schedule,
                                                              std::uint64_t t) noexcept {
    const bool start = t <= schedule.robustness;
    return ccsds124::CycleParams{.robustness = schedule.robustness,
                                 .new_mask = due(schedule.new_mask_period, t),
                                 .send_mask = start || due(schedule.send_mask_period, t),
                                 .uncompressed = start || due(schedule.uncompressed_period, t)};
}

} // namespace tool124

#endif // CCSDS124X0B1_MAIN_SCHEDULE_HPP
