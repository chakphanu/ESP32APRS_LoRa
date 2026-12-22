#pragma once
#include <set>
#include <string>
struct FilesMock
{
    std::set<std::string> names;
    bool stuck = false;
    bool exists(const char *name) const { return names.count(name); }
    bool remove(const char *name) { return !stuck && names.erase(name); }
};
inline FilesMock LITTLEFS;
