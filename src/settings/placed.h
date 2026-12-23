#pragma once

#include "config.h"
#include "settings/schema.h"
#include <array>
#include <string_view>

// For settings that are spread over the configuration: packs them into a draft.
namespace fw::settings {

template <size_t N> struct Placed
{
    std::array<Field, N> fields{};
    std::array<Place, N> places{};
    uint16_t size = 0;

    constexpr Group group(decltype(Group::narrow) narrow = nullptr) const
    {
        return {fields.data(), N, size, narrow, nullptr, nullptr, places.data()};
    }
    // The index of a field that the rules need. The table must have it.
    constexpr unsigned at(std::string_view key) const
    {
        unsigned index = 0;
        while (fields[index].key != key)
            ++index;
        return index;
    }
    bool flag(unsigned index, const void *draft) const { return numberOf(fields[index], draft) != 0; }
};

// The rows hold the place in the live side. A list has a stride for each row.
template <size_t N> constexpr Placed<N> placeRows(const Field *rows, const uint16_t *strides)
{
    Placed<N> out;
    for (size_t i = 0; i < N; ++i)
    {
        const Store store = rows[i].store;
        const unsigned align = store == Store::F32 || store == Store::I32 || store == Store::U32 ? 4 : store == Store::U16 ? 2 : 1;
        const unsigned offset = (out.size + align - 1) / align * align;
        out.fields[i] = rows[i];
        out.fields[i].offset = offset;
        out.places[i] = {rows[i].offset, strides[i]};
        out.size = offset + rows[i].size;
    }
    return out;
}
template <size_t N> constexpr Placed<N> place(const Field (&rows)[N], const uint16_t (&strides)[N])
{
    return placeRows<N>(rows, strides);
}
template <size_t N> constexpr Placed<N> place(const Field (&rows)[N])
{
    const uint16_t strides[N] = {};
    return placeRows<N>(rows, strides);
}
template <size_t N> constexpr Placed<N> place(const std::array<Field, N> &rows)
{
    const uint16_t strides[N] = {};
    return placeRows<N>(rows.data(), strides);
}

// The fixed position follows use_gnss and counts only without it.
template <const auto &table> void narrowPosition(unsigned index, const void *draft, Limits &limits)
{
    constexpr unsigned gnss = table.at("use_gnss");
    if (index > gnss && index <= gnss + 3)
        limits.active = !table.flag(gnss, draft);
}

} // namespace fw::settings
