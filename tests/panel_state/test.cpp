#include "panel_state.h"
#include <cassert>
#include <cstdio>
#include <deque>
#include <random>
#include <string>

using namespace fw::display;
using State = PanelState;
using Kind = PopupKind;

// The loop with a panel, one pass every 10 ms. The log has a letter for each change of the
// picture and the time in ms: p page, d popup of a packet, b black.
struct Loop
{
    explicit Loop(uint32_t start = 1000, PanelTimes times = {3000, 60000, 10000}) : begin(start), now(start), times(times) { panel.start(now); }

    const uint32_t begin;
    uint32_t now;
    PanelTimes times;
    Panel panel;
    struct Packet
    {
        Kind kind;
        bool skip;
    };
    std::deque<Packet> queue;
    bool resting = false, busy = false, popupsBusy = false;
    char picture = ' ';
    unsigned page = 0, drawings = 0, tries = 0;
    std::string log;

    void add(Kind kind, bool skip = false) { queue.push_back({kind, skip}); }
    void button() { page += panel.button(now); }
    void pass()
    {
        now += 10;
        const Kind kind = queue.empty() ? Kind::None : queue.front().kind;
        const Draw what = panel.next(kind, times, resting, now);
        assert(!resting || what == Draw::Nothing || what == Draw::Black);
        if (what == Draw::Nothing)
            return;
        ++tries;
        Drawn result = Drawn::Done;
        if (busy || (popupsBusy && what == Draw::Popup))
            result = Drawn::Refused;
        else if (what == Draw::Popup && queue.front().skip)
            result = Drawn::Skipped;
        if (what == Draw::Popup && result != Drawn::Refused)
            queue.pop_front();
        const State before = state();
        panel.drawn(what, result, kind, now);
        if (result != Drawn::Done)
        {
            assert(state() == before);
            return;
        }
        ++drawings;
        const char next = what == Draw::Page ? 'p' : what == Draw::Popup ? 'd' : 'b';
        assert(state() == (what == Draw::Page ? State::Page : what == Draw::Popup ? State::Popup : resting ? State::Parked : State::Dark));
        if (next != picture || next == 'd')
            log += (log.empty() ? "" : " ") + std::string(1, next) + std::to_string(now - begin);
        picture = next;
    }
    void run(uint32_t ms)
    {
        for (uint32_t i = 0; i < ms; i += 10)
            pass();
    }
    // The log since the last call.
    std::string changes()
    {
        std::string out;
        out.swap(log);
        return out;
    }
    State state() const { return panel.snapshot().state; }
};

static void expect(const std::string &log, const char *wanted)
{
    if (log != wanted)
        fprintf(stderr, "%s instead of %s\n", log.c_str(), wanted);
    assert(log == wanted);
}

static void testPage()
{
    Loop loop;
    loop.run(100000);
    expect(loop.changes(), "p10 b60010");
    assert(loop.drawings == 7); // The page again every 10 s.
    loop.run(3600000);
    assert(loop.drawings == 7 && loop.state() == State::Dark);
    // The button wakes the page that was in view, for the full time, and then goes on.
    loop.button();
    loop.run(1000);
    assert(loop.page == 0 && loop.picture == 'p');
    loop.button();
    loop.button();
    assert(loop.page == 2);
    loop.panel.select(loop.now);
    assert(loop.page == 2);
    // Shortly before the end it counts anew.
    Loop late;
    late.run(58000);
    late.button();
    late.run(100000);
    assert(late.page == 1 && late.changes() == "p10 b118000");
    // The page for the position changes every second.
    Loop fast;
    fast.times.refresh = 1000;
    fast.run(59000);
    assert(fast.drawings == 59);
    // A new time counts at once.
    fast.times.off = 120000;
    fast.run(30000);
    assert(fast.picture == 'p');
    fast.times.off = 60000;
    fast.pass();
    assert(fast.picture == 'b');
}

static void testPopups()
{
    // Over a dark panel, it is dark again afterwards.
    for (const Kind kind : {Kind::Sent, Kind::Heard})
    {
        Loop loop;
        loop.run(300000);
        loop.changes();
        loop.add(kind);
        loop.run(300000);
        expect(loop.changes(), "d300010 b303010");
        // Over a page, the page keeps the 40 s that it had left.
        loop.button();
        loop.run(20000);
        loop.add(kind);
        loop.run(100000);
        expect(loop.changes(), "p600010 d620010 p623010 b663010");
        // At its very end: no page for a moment in between.
        loop.button();
        loop.run(60000);
        loop.add(kind);
        loop.run(10000);
        expect(loop.changes(), "p720010 d780010 b783010");
    }
    // One after the other, each for its time, and then what was there before.
    Loop loop;
    loop.run(10000);
    for (const Kind kind : {Kind::Heard, Kind::Sent, Kind::Heard})
        loop.add(kind);
    loop.run(100000);
    expect(loop.changes(), "p10 d10010 d13010 d16010 p19010 b69010");
    // A message to this station gives the page its full time, also from a dark panel.
    loop.add(Kind::Message);
    loop.add(Kind::Heard);
    loop.run(100000);
    expect(loop.changes(), "d110010 d113010 p116010 b176010");
    // The button ends a popup and shows the page that was there. The next popup follows.
    loop.add(Kind::Heard);
    loop.run(1000);
    loop.button();
    loop.run(100000);
    assert(loop.page == 0 && loop.changes() == "d210010 p211010 b271010");
    // Somebody wants to see the page: what waits comes after the time of a popup.
    loop.button();
    loop.add(Kind::Message);
    loop.add(Kind::Heard);
    loop.run(1000);
    loop.button(); // The next page, and its time counts anew.
    loop.run(100000);
    assert(loop.page == 1 && loop.changes() == "p311010 d315000 d318000 p321000 b381000");
    // Also with a time of the page that is shorter.
    loop.times.off = 1000;
    loop.button();
    loop.run(1000);
    loop.add(Kind::Sent);
    loop.run(100000);
    expect(loop.changes(), "p412010 d415010 b418010");
    loop.times.off = 60000;
    // One without a time.
    loop.times.popup = 0;
    loop.add(Kind::Heard);
    loop.run(100);
    expect(loop.changes(), "d513010 b513020");
}

// A packet that the filter keeps away changes nothing.
static void testSkipped()
{
    Loop loop, same;
    for (int i = 0; i < 12000; ++i)
    {
        if (i % 7 == 0)
            loop.add(i % 2 ? Kind::Message : Kind::Heard, true);
        if (i == 2000)
        {
            loop.add(Kind::Heard);
            same.add(Kind::Heard);
        }
        loop.pass();
        same.pass();
    }
    // The popup may come a few passes later behind a skipped one.
    assert(loop.drawings == same.drawings && loop.state() == State::Dark && loop.queue.size() <= 1);
    loop.run(100);
    loop.changes();
    loop.add(Kind::Message, true);
    loop.run(100000);
    assert(loop.changes().empty() && loop.queue.empty());
}

static void testRefused()
{
    // The packet waits for the bus, and tries it ten times a second.
    Loop loop;
    loop.run(100000);
    loop.changes();
    loop.add(Kind::Heard);
    loop.busy = true;
    loop.tries = 0;
    loop.run(10000);
    assert(loop.tries == 100 && loop.queue.size() == 1 && loop.state() == State::Dark);
    loop.busy = false;
    loop.run(10000);
    expect(loop.changes(), "d110010 b113010");
    // Neither a refused popup nor a refused page moves the end of the page.
    loop.button();
    loop.run(50000);
    loop.popupsBusy = true;
    loop.add(Kind::Sent);
    loop.run(20000);
    expect(loop.changes(), "p120010 b180020");
    assert(loop.queue.size() == 1);
    loop.popupsBusy = false;
    loop.run(10000);
    assert(loop.changes().find("d190") == 0 && loop.picture == 'b');
    // The dark panel is refused: it follows as soon as the bus is free.
    loop.button();
    loop.run(59000);
    loop.busy = true;
    loop.run(5000);
    assert(loop.picture == 'p' && loop.state() == State::Page);
    loop.busy = false;
    loop.run(200);
    assert(loop.picture == 'b');
    // Only the switch is refused, so the picture is black, and then the settings get a longer
    // time: the page is back at once, not with its next refresh.
    loop.button();
    loop.run(55000);
    loop.busy = true;
    loop.run(5050);
    loop.times.off = 120000;
    loop.busy = false;
    const unsigned drawn = loop.drawings;
    loop.run(20);
    assert(loop.state() == State::Page && loop.drawings == drawn + 1);
    loop.times.off = 60000;
    loop.run(200);
    assert(loop.picture == 'b');
    // Before a sleep there is no time for the pause.
    Loop hurry;
    hurry.run(100);
    hurry.resting = hurry.busy = true;
    hurry.pass();
    assert(hurry.panel.next(Kind::None, hurry.times, true, hurry.now) == Draw::Nothing);
    hurry.panel.retryBlack();
    assert(hurry.panel.next(Kind::None, hurry.times, true, hurry.now) == Draw::Black);
    // The button is not lost either, and its time counts from the picture on.
    loop.changes();
    loop.busy = true;
    loop.button();
    loop.run(5000);
    loop.busy = false;
    loop.run(100);
    assert(loop.picture == 'p');
    loop.run(59800);
    assert(loop.picture == 'p');
    loop.run(300);
    assert(loop.picture == 'b');
}

// With a time of 0 the panel is dark, but the button shows a page for the time of a popup.
static void testNoTime()
{
    Loop loop(1000, {3000, 0, 10000});
    loop.run(1000);
    expect(loop.changes(), "p10 b20");
    loop.add(Kind::Heard);
    loop.run(10000);
    loop.add(Kind::Message);
    loop.run(10000);
    expect(loop.changes(), "d1010 b4010 d11010 b14010");
    loop.button();
    loop.run(10000);
    expect(loop.changes(), "p21010 b24010");
    // A popup waits until it is over. The next press shows the next page.
    loop.button();
    loop.run(1000);
    loop.add(Kind::Heard);
    loop.run(10000);
    expect(loop.changes(), "p31010 d34010 b37010");
    loop.button();
    loop.run(2000);
    loop.button();
    loop.run(10000);
    assert(loop.page == 1 && loop.changes() == "p42010 b47000");
    // A message is a popup here, also after the page of the button.
    loop.button();
    loop.run(1000);
    loop.add(Kind::Message);
    loop.run(10000);
    expect(loop.changes(), "p54010 d57010 b60010");
}

// A box is there for the time of a popup, and then what was there before.
static void testBox()
{
    Loop loop;
    loop.run(20000);
    loop.panel.covered(loop.now);
    assert(loop.state() == State::Popup);
    loop.run(100000);
    expect(loop.changes(), "p10 b63010");
    const unsigned drawings = loop.drawings;
    loop.panel.covered(loop.now);
    loop.run(2990);
    assert(loop.drawings == drawings);
    loop.run(10000);
    assert(loop.drawings == drawings + 1 && loop.state() == State::Dark);
    // The page that was asked for comes after it.
    Loop other;
    other.panel.covered(other.now);
    other.run(10000);
    expect(other.changes(), "p3000");
    // The panel is dark for a sleep that is refused. The box says so, and then the page goes on.
    assert(other.panel.next(Kind::None, other.times, true, other.now) == Draw::Black);
    other.panel.drawn(Draw::Black, Drawn::Done, Kind::None, other.now);
    assert(other.state() == State::Parked);
    other.panel.covered(other.now);
    assert(other.state() == State::Popup);
    other.picture = 'x';
    other.run(100000);
    expect(other.changes(), "p13000 b66000");
    // A rest makes the box black, too.
    other.panel.covered(other.now);
    other.picture = 'x';
    other.resting = true;
    other.run(1000);
    expect(other.changes(), "b110010");
}

static void testParked()
{
    // The time of the page stops. The panel gets black once, and packets wait.
    Loop loop;
    loop.run(20000);
    loop.resting = true;
    loop.add(Kind::Heard);
    const unsigned drawings = loop.drawings;
    loop.run(600000);
    assert(loop.drawings == drawings + 1 && loop.state() == State::Parked && loop.queue.size() == 1);
    expect(loop.changes(), "p10 b20010");
    loop.resting = false;
    loop.run(100000);
    expect(loop.changes(), "d620010 p623010 b663010");
    // A dark one is made black once more: the panel may have lost its content.
    loop.resting = true;
    loop.run(1000);
    loop.resting = false;
    const unsigned before = loop.drawings;
    loop.run(100000);
    assert(loop.drawings == before + 1 && loop.picture == 'b' && loop.state() == State::Dark);
    // A popup is over after a rest. Below it was a dark panel, or a page.
    loop.changes();
    loop.add(Kind::Heard);
    loop.run(1000);
    loop.resting = true;
    loop.run(1000);
    loop.resting = false;
    loop.run(100000);
    expect(loop.changes(), "d821010 b822010");
    loop.add(Kind::Message);
    loop.run(1000);
    loop.resting = true;
    loop.run(1000);
    loop.resting = false;
    loop.run(100000);
    expect(loop.changes(), "d923010 b924010 p925010 b985010");
    // The button in a rest shows the page afterwards.
    loop.resting = true;
    loop.run(1000);
    loop.button();
    loop.run(1000);
    loop.resting = false;
    loop.run(100000);
    assert(loop.page == 0 && loop.changes() == "p1027010 b1087010");
    // The panel alone lost its power.
    loop.button();
    loop.run(5000);
    loop.add(Kind::Heard);
    loop.run(1000);
    loop.panel.contentLost();
    loop.pass();
    expect(loop.changes(), "p1127010 d1132010 p1133010");
    loop.run(5000);
    const unsigned page = loop.drawings;
    loop.panel.contentLost();
    loop.pass();
    assert(loop.drawings == page + 1 && loop.state() == State::Page);
    loop.run(100000);
    loop.panel.contentLost();
    loop.pass();
    assert(loop.drawings > page + 1 && loop.state() == State::Dark);
    // The bus is busy at the start of a rest, or the dark panel should look different.
    loop.resting = loop.busy = true;
    loop.run(1000);
    loop.busy = false;
    const unsigned rested = loop.drawings;
    loop.run(1000);
    assert(loop.drawings == rested + 1);
    loop.panel.contentLost();
    loop.run(1000);
    assert(loop.drawings == rested + 2 && loop.state() == State::Parked);
}

// Anything in any order, also when millis() starts again. Afterwards the panel is dark in time.
static void testWalks()
{
    std::mt19937 random(7);
    for (int walk = 0; walk < 300; ++walk)
    {
        Loop loop(walk % 2 ? UINT32_MAX - random() % 200000 : random());
        for (int step = 0; step < 300; ++step)
        {
            switch (random() % 9)
            {
            case 0: loop.button(); break;
            case 1: case 2: loop.add(static_cast<Kind>(1 + random() % 3), random() % 3 == 0); break;
            case 3: loop.resting = random() % 2; break;
            case 4: loop.busy = random() % 2; break;
            case 5: loop.popupsBusy = random() % 2; break;
            case 6: loop.panel.contentLost(); break;
            case 7: loop.panel.covered(loop.now); break;
            case 8: break;
            }
            loop.run(random() % 3 ? random() % 300 : random() % 20000);
        }
        loop.busy = loop.popupsBusy = loop.resting = false;
        loop.run(uint32_t(loop.queue.size() + 1) * 3100 + 60200);
        assert(loop.queue.empty() && loop.state() == State::Dark && loop.picture == 'b');
    }
    // The same at every place of the clock.
    const auto log = [](uint32_t start) {
        Loop loop(start);
        loop.run(20000);
        loop.add(Kind::Heard);
        loop.run(30000);
        loop.add(Kind::Message);
        loop.run(100000);
        loop.button();
        loop.run(100000);
        return loop.changes();
    };
    for (uint32_t before = 10; before < 250000; before += 990)
        assert(log(UINT32_MAX - before) == log(1000));
}

int main()
{
    testPage();
    testPopups();
    testSkipped();
    testRefused();
    testNoTime();
    testBox();
    testParked();
    testWalks();
    puts("Panel states passed");
}
