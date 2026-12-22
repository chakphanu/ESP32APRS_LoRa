#include "aprs/line.h"

#include <cassert>
#include <cstdio>
#include <memory>
#include <string>

using namespace fw::aprs;

static std::string header(const Route &route, size_t capacity)
{
    // An exact allocation lets the sanitizer see one byte too many.
    std::unique_ptr<char[]> out(new char[capacity]);
    LineWriter line(out.get(), capacity);
    appendHeader(line, route, "APE32L");
    assert(std::string(out.get()).size() == line.length() && line.ok() == (line.length() != 0));
    return out.get();
}

int main()
{
    char out[8];
    LineWriter line(out, sizeof(out));
    line.append("abc").append('d').format("%d", 42);
    assert(line.ok() && line.length() == 6 && line.space() == 2 && std::string(out) == "abcd42");
    line.append("").append('e');
    assert(line.length() == 7 && line.space() == 1);

    // The first part that does not fit ends the line, also for shorter ones.
    line.append('f');
    assert(!line.ok() && !line.length() && !line.space() && !out[0]);
    line.append("x").format("y").advance(1);
    assert(!line.length() && !out[0]);

    LineWriter formatted(out, sizeof(out));
    formatted.append("1234").format("%s", "5678");
    assert(!formatted.ok() && !out[0]);

    LineWriter direct(out, sizeof(out));
    direct.append("ab");
    direct.tail()[0] = 'c';
    direct.tail()[1] = 0;
    direct.advance(1);
    assert(direct.length() == 3 && std::string(out) == "abc");
    direct.advance(5);
    assert(!direct.ok() && !out[0]);

    // A NUL from %c ends its own part, not the line.
    LineWriter cut(out, sizeof(out));
    cut.format("a%cb", 0).append("c");
    assert(cut.length() == 2 && std::string(out) == "ac");

    LineWriter none(nullptr, 0);
    none.append("a").format("b").fail();
    assert(!none.ok() && !none.length());

    assert(header({"N0CALL", 0, 0, "WIDE1-1"}, 40) == "N0CALL>APE32L:");
    assert(header({"N0CALL", 7, 4, "WIDE1-1"}, 40) == "N0CALL-7>APE32L-4:");
    assert(header({"N0CALL", 255, 5, "WIDE1-1"}, 40) == "N0CALL-255>APE32L,WIDE1-1:");
    assert(header({"N0CALL", 7, 13, ""}, 40) == "N0CALL-7>APE32L:");
    const std::string full = header({"N0CALL", 15, 8, "WIDE1-1,WIDE2-1"}, 40);
    for (size_t capacity = 1; capacity <= full.size() + 1; ++capacity)
        assert(header({"N0CALL", 15, 8, "WIDE1-1,WIDE2-1"}, capacity) == (capacity > full.size() ? full : ""));
    puts("Line writer and header passed");
}
