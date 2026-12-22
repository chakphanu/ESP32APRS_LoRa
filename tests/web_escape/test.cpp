#include "html_escape.h"
#include <cassert>
#include <cstring>

int main()
{
    char out[16];
    assert(fw::web::escapeHtml("a<\t\\\r\n", 6, out, sizeof(out)) == 14 && !strcmp(out, "a&lt;&#9;&#92;"));
    // An entity is never cut and nothing follows a gap.
    assert(fw::web::escapeHtml("ab<c", 4, out, 6) == 2 && !strcmp(out, "ab"));
    assert(fw::web::escapeHtml("ab<c", 4, out, 7) == 6 && !strcmp(out, "ab&lt;"));
    out[0] = 'x';
    assert(fw::web::escapeHtml("a", 1, out, 0) == 0 && out[0] == 'x');
    assert(fw::web::escapeHtml("a\0b", 3, out, sizeof(out)) == 1);

    // Settings: a text that needs an entity for each character, and a full
    // field without a terminator.
    char name[9] = "\"><i>'&\\";
    assert(!strcmp(fw::web::escaped(name).text, "&#34;&gt;&lt;i&gt;&#39;&amp;&#92;"));
    memset(name, '"', sizeof(name));
    assert(strlen(fw::web::escaped(name).text) == sizeof(name) * 5);
    assert(!strcmp(fw::web::escaped<4>("ab<cdef").text, "ab&lt;c"));
    assert(!strcmp(fw::web::escaped('&').text, "&amp;") && !*fw::web::escaped('\0').text);
}
