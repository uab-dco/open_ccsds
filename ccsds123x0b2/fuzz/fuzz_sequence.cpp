// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the entropy coder input sequence (5.4.2). The reference writes out the loop nests of
// 5.4.2.2.2 and 5.4.2.3 as the standard gives them into a list of slots. Input format:
// format_sequence.hpp.
//
// Properties:
//   - sequence_length() is the length of the list;
//   - from seek_first(), advance() visits the list in order, with index() counting from 0, and
//     returns false, without moving, exactly at the last slot;
//   - from seek_last(), retreat() visits it backwards and returns false, without moving, exactly
//     at the first slot;
//   - along a walk (each tail byte: bit 0 advance, else retreat; bits 1 to 6 + 1 repetitions) the
//     cursor and the list agree after every step;
//   - the queue between predictor and coder returns what it was given, in order (bit 7 of a walk
//     byte: pop the queue, else push the current slot; a full queue pops first, an empty one
//     pushes first).
//
// @req 5.4.2.2.2 5.4.2.3
#include <ccsds123x0b2/core/fifo.hpp>
#include <ccsds123x0b2/core/sequence.hpp>
#include <devtool/fuzz.hpp>

#include "format_sequence.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <vector>

namespace {

using ccsds123::SampleOrder;
using ccsds123::SequenceCursor;
using ccsds123::SequenceParams;
using ccsds123::Slot;
using ccsds123::SlotKind;
using testing123::require;

void add_sample(std::vector<Slot> &list, std::uint32_t z, std::uint32_t y, std::uint32_t x) {
    list.push_back(Slot{.kind = SlotKind::MappedIndex, .at = {.z = z, .y = y, .x = x}});
}

/// The error limit values that precede frame y, as in 5.4.2.2.2.
void add_limits(std::vector<Slot> &list, const SequenceParams &p, std::uint32_t y) {
    if (!p.periodic_update || y % (1U << p.update_period_exponent) != 0U) {
        return;
    }
    if (p.absolute_limits) {
        if (!p.absolute_band_dependent) {
            list.push_back(
                Slot{.kind = SlotKind::AbsoluteErrorLimit, .at = {.z = 0, .y = y, .x = 0}});
        } else {
            for (std::uint32_t z = 0; z < p.nz; ++z) {
                list.push_back(
                    Slot{.kind = SlotKind::AbsoluteErrorLimit, .at = {.z = z, .y = y, .x = 0}});
            }
        }
    }
    if (p.relative_limits) {
        if (!p.relative_band_dependent) {
            list.push_back(
                Slot{.kind = SlotKind::RelativeErrorLimit, .at = {.z = 0, .y = y, .x = 0}});
        } else {
            for (std::uint32_t z = 0; z < p.nz; ++z) {
                list.push_back(
                    Slot{.kind = SlotKind::RelativeErrorLimit, .at = {.z = z, .y = y, .x = 0}});
            }
        }
    }
}

std::vector<Slot> reference_sequence(const SequenceParams &p) {
    std::vector<Slot> list;
    if (p.order == SampleOrder::BandSequential) {
        for (std::uint32_t z = 0; z < p.nz; ++z) {
            for (std::uint32_t y = 0; y < p.ny; ++y) {
                for (std::uint32_t x = 0; x < p.nx; ++x) {
                    add_sample(list, z, y, x);
                }
            }
        }
        return list;
    }
    const std::uint32_t m = p.interleaving_depth;
    const std::uint32_t groups = (p.nz + m - 1U) / m; // ceil(NZ / M)
    for (std::uint32_t y = 0; y < p.ny; ++y) {
        add_limits(list, p, y);
        for (std::uint32_t i = 0; i < groups; ++i) {
            for (std::uint32_t x = 0; x < p.nx; ++x) {
                for (std::uint32_t z = i * m; z <= std::min((i + 1U) * m - 1U, p.nz - 1U); ++z) {
                    add_sample(list, z, y, x);
                }
            }
        }
    }
    return list;
}

bool same(const Slot &a, const Slot &b) {
    return a.kind == b.kind && a.at.z == b.at.z && a.at.y == b.at.y && a.at.x == b.at.x;
}

void check_at(const SequenceCursor &cursor, const std::vector<Slot> &list, std::size_t position) {
    require(cursor.index() == position);
    require(same(cursor.slot(), list[position]));
    require(ccsds123::is_first_index_of_band(cursor.slot()) ==
            (list[position].kind == SlotKind::MappedIndex && list[position].at.y == 0U &&
             list[position].at.x == 0U));
}

/// The number of values of each kind that precede a frame that starts an update period.
void check_limit_counts(const SequenceParams &p) {
    const auto count = [&p](bool used, bool dependent) {
        return p.periodic_update && used ? (dependent ? p.nz : 1U) : 0U;
    };
    require(ccsds123::absolute_limits_per_period(p) ==
            count(p.absolute_limits, p.absolute_band_dependent));
    require(ccsds123::relative_limits_per_period(p) ==
            count(p.relative_limits, p.relative_band_dependent));
}

void check_full_passes(const SequenceParams &p, const std::vector<Slot> &list) {
    SequenceCursor cursor(p);
    require(cursor.length() == list.size());
    for (std::size_t i = 0; i < list.size(); ++i) {
        check_at(cursor, list, i);
        require(cursor.advance() == (i + 1U < list.size()));
    }
    check_at(cursor, list, list.size() - 1U);
    cursor.seek_first();
    check_at(cursor, list, 0);
    cursor.seek_last();
    for (std::size_t i = list.size(); i > 0; --i) {
        check_at(cursor, list, i - 1U);
        require(cursor.retreat() == (i > 1U));
    }
    check_at(cursor, list, 0);
}

void check_walk(const SequenceParams &p, const std::vector<Slot> &list,
                const std::vector<std::uint8_t> &walk) {
    SequenceCursor cursor(p);
    std::size_t position = 0;
    ccsds123::SymbolQueue queue;
    std::vector<std::uint32_t> expected; // the queue, oldest first
    // (a std::deque makes the GCC analyzer report a false positive inside libstdc++)
    std::uint32_t serial = 0;
    for (const std::uint8_t step : walk) {
        const bool forward = (unsigned{step} & 1U) != 0U;
        const unsigned repeat = 1U + ((unsigned{step} >> 1U) & 63U);
        for (unsigned i = 0; i < repeat; ++i) {
            const bool possible = forward ? position + 1U < list.size() : position > 0U;
            require((forward ? cursor.advance() : cursor.retreat()) == possible);
            position = !possible ? position : (forward ? position + 1U : position - 1U);
            check_at(cursor, list, position);
        }
        const bool pop = ((unsigned{step} & 128U) != 0U && !queue.empty()) || queue.full();
        if (pop) {
            require(queue.pop().value == expected.front());
            expected.erase(expected.begin());
        } else {
            queue.push(ccsds123::Symbol{.slot = cursor.slot(), .value = serial});
            expected.push_back(serial++);
        }
        require(queue.size() == expected.size());
        require(queue.empty() == expected.empty());
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const auto in = inputfmt::sequence::parse({data, size});
    const SequenceParams params = inputfmt::sequence::parameters(in.header);
    const std::vector<Slot> list = reference_sequence(params);
    check_limit_counts(params);
    check_full_passes(params, list);
    check_walk(params, list, in.walk);
    return 0;
}
