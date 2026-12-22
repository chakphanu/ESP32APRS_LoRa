#pragma once

#include <cstddef>

namespace fw::web {

// The files of one file system on the storage page.
struct FileTable
{
    const char *title, *color, *place;
    const char *url;    // of a download, up to the name
    const char *prefix; // of the arguments that delete and download a file
    const char *form;   // start of the form ids that the script of the page uses
};

struct FileRow
{
    const char *name;
    size_t size;
    const char *date;
    bool directory;
};

// Both append to a page that ends at the given capacity. A name can hold any
// character and is escaped. A row that does not fit is left out completely.
void appendTableHead(char *page, size_t capacity, const FileTable &table);
bool appendFileRow(char *page, size_t capacity, const FileTable &table, const FileRow &row);

} // namespace fw::web
