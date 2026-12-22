#include "file_table.h"
#include "html_escape.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace fw::web {
namespace {

// Appends to the page and remembers when something did not fit.
class Row
{
public:
    Row(char *page, size_t capacity) : start_(page + std::strlen(page)), at_(start_), end_(page + capacity), fits_(start_ < end_) {}

    __attribute__((format(printf, 2, 3))) void print(const char *format, ...)
    {
        if (!fits_)
            return;
        va_list arguments;
        va_start(arguments, format);
        const int length = vsnprintf(at_, end_ - at_, format, arguments);
        va_end(arguments);
        took(length < 0 ? end_ - at_ : length);
    }
    void html(const char *text)
    {
        if (fits_)
            took(escapeHtml(text, std::strlen(text), at_, end_ - at_), 5);
    }
    void url(const char *text)
    {
        if (fits_)
            took(escapeUrl(text, std::strlen(text), at_, end_ - at_), 3);
    }

    bool finish()
    {
        // Text that was already behind the capacity stays as it is.
        if (!fits_ && start_ < end_)
            *start_ = '\0';
        return fits_;
    }

private:
    // The escapers stop before a character without room, which takes up to
    // `spare` bytes. Less room than that afterwards counts as not fitting.
    void took(size_t length, size_t spare = 0)
    {
        if (length + spare >= static_cast<size_t>(end_ - at_))
            fits_ = false;
        else
            at_ += length;
    }
    char *start_, *at_, *end_;
    bool fits_;
};

void appendForm(Row &out, const FileTable &table, const FileRow &row, const char *id, const char *action,
                const char *color, const char *label)
{
    out.print("<td align=\"center\"><form accept-charset=\"UTF-8\" action=\"#\" enctype='multipart/form-data' id=\"%s%s\" "
              "method=\"post\"><input name=\"%s%s\" type=\"hidden\" /><input name=\"FILE\" type=\"hidden\" value=\"",
              table.form, id, table.prefix, action);
    out.html(row.name);
    out.print("\" /><button name=\"commit\" type=\"submit\" style=\"background-color:%s;color:white\">%s</button></form></td>\n",
              color, label);
}

} // namespace

void appendTableHead(char *page, size_t capacity, const FileTable &table)
{
    Row out(page, capacity);
    out.print("<table border=\"1\"><tr align=\"center\" bgcolor=\"%s\"><th width=\"100\"><b>%sDIRECTORY</b></th><th><b>%sFILE NAME</b></th>"
              "<th width=\"100\"><b>SIZE(Byte)</b></th><th width=\"170\"><b>DATE TIME</b></th><th width=\"50\"><b>DELETE</b></th>"
              "<th width=\"100\"><b>DOWNLOAD</b></th></tr>", table.color, table.title, table.title);
    out.finish();
}

bool appendFileRow(char *page, size_t capacity, const FileTable &table, const FileRow &row)
{
    Row out(page, capacity);
    if (row.directory)
    {
        out.print("<tr><td>");
        out.html(row.name);
        out.print("</td><td></td><td></td><td align=\"right\">%s</td><td></td><td></td></tr>\n", row.date);
        return out.finish();
    }
    out.print("<tr><td>%s</td><td align=\"left\"><a href=\"%s", table.place, table.url);
    out.url(row.name);
    out.print("\" target=\"_blank\">");
    out.html(row.name);
    out.print("</a></td><td align=\"right\">%u</td><td align=\"center\">%s</td>", static_cast<unsigned>(row.size), row.date);
    appendForm(out, table, row, "Delete", "delete", "red", "X");
    appendForm(out, table, row, "Download", "download", "green", "DOWNLOAD");
    out.print("</tr>\n");
    return out.finish();
}

} // namespace fw::web
