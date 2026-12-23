#pragma once

#include <array>
#include <cstddef>
#include <utility>

// A table of settings lists the rows of every build. A row whose key is from(flag) starts
// a section that this build has only if the flag is true, and from(true) ends it.
// kept<rows>() is the table of this build, without the markers, made at compile time.
namespace fw::table {

// No key begins with these.
constexpr char present = '\1', absent = '\2';
constexpr const char *marker(bool have) { return have ? "\1" : "\2"; }

template <typename Row> constexpr Row from(bool have)
{
    Row row{};
    row.key = marker(have);
    return row;
}

// The place of the row number `wanted` of this build, or the count of rows in front of N.
template <typename Row, size_t N> constexpr size_t scan(const Row (&rows)[N], size_t wanted)
{
    bool have = true;
    size_t count = 0;
    for (size_t i = 0; i < N; ++i)
    {
        if (rows[i].key[0] == present || rows[i].key[0] == absent)
            have = rows[i].key[0] == present;
        else if (have)
        {
            if (count == wanted)
                return i;
            ++count;
        }
    }
    return count;
}

template <typename Row, size_t N, size_t... I>
constexpr std::array<Row, sizeof...(I)> pick(const Row (&rows)[N], std::index_sequence<I...>)
{
    return {{rows[scan(rows, I)]...}};
}

template <const auto &rows> constexpr auto kept() { return pick(rows, std::make_index_sequence<scan(rows, size_t(-1))>{}); }

} // namespace fw::table
