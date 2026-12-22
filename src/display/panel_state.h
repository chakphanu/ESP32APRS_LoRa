#pragma once

#include "core/fsm.h"
#include <cstdint>

// What the panel shows, and until when. Has no I/O and no clock of its own: loopTask, the
// only one that draws, asks what is due, draws it and tells how that went. A drawing that
// the bus refuses changes nothing here, so it is due again.
//
// A popup covers a page or a dark panel and gives way to it again. The page keeps the time
// that it had left. Only the button and a message to this station give it the full time.
namespace fw::display {

enum class PanelState : uint8_t { Dark, Page, Popup, Parked };
enum class PanelEvent : uint8_t { Init, PageDrawn, PopupDrawn, BlackDrawn, Rest, Wake };
enum class PanelReason : uint8_t { Initial, Shown, TimeOver, PowerSaving, Woken, NotPossible };

// The next popup in the queue. Message: addressed to this station.
enum class PopupKind : uint8_t { None, Sent, Heard, Message };
enum class Draw : uint8_t { Nothing, Page, Popup, Black };
// Skipped: this packet has no popup. Take it out of the queue. Refused: the bus was busy.
enum class Drawn : uint8_t { Done, Skipped, Refused };

// In ms, from the settings in use and for the page in use.
struct PanelTimes
{
    uint32_t popup;
    uint32_t off;     // The button shows its page for the time of a popup at least.
    uint32_t refresh; // Of the page.
};

class Panel
{
public:
    static constexpr uint32_t retryMs = 100; // After a refused drawing, until the same one is due again.

    // The boot screens are over: show the page for its full time.
    void start(uint32_t now) { ask(false, now); }
    // The same for the button. True if it means the next page, because one is in view.
    bool button(uint32_t now);
    // Somebody has chosen the page to show.
    void select(uint32_t now) { ask(true, now); }
    // A box was drawn over the panel, outside of next(). It stays as long as a popup, also
    // before a page that was asked for, and on a panel that was made dark for a rest which
    // did not come.
    void covered(uint32_t now);
    // The panel had no power, or a dark one should look different. A popup on it is over.
    void contentLost() { stale = true; }

    // Call in every pass. resting: the panel gets black and stays so, and the time of the
    // page stops.
    // Popups wait until a page that was asked for has been in view for the time of a popup.
    Draw next(PopupKind waiting, const PanelTimes &times, bool resting, uint32_t now);
    // After every drawing that next() has asked for. kind is that of the popup.
    void drawn(Draw what, Drawn result, PopupKind kind, uint32_t now);

    // There is no later: next() asks for a refused black picture without the pause.
    void retryBlack() { refusals[static_cast<unsigned>(Draw::Black)] = {}; }

    fsm::Snapshot<PanelState, PanelEvent, PanelReason> snapshot() const { return machine.snapshot(); }

private:
    void ask(bool byButton, uint32_t now);
    void send(PanelEvent event, uint32_t now);
    void stopPageTime(uint32_t now);
    uint32_t pageTime(uint32_t now) const;
    bool pageOver(const PanelTimes &times, uint32_t now) const;
    bool mayTry(Draw what, uint32_t now) const;

    fsm::Machine<PanelState, PanelEvent, PanelReason> machine{PanelState::Dark, PanelEvent::Init, PanelReason::Initial, 0};
    PanelState below = PanelState::Dark; // A popup or a rest: Dark or Page.
    bool asked = false;                  // Show the page, whatever is in view.
    bool stale = false;                  // The panel does not show this state.
    bool byButton = false;               // The page: somebody wants to see it.
    uint32_t pageSince = 0, pageUsed = 0; // The time that the page was in view: pageUsed, and since then.
    uint32_t pageDrawn = 0, popupDrawn = 0;
    struct Refusal
    {
        bool on;
        uint32_t at;
    } refusals[4] = {}; // By Draw.
};

} // namespace fw::display
