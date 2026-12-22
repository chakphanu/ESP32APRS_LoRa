#include "panel_state.h"
#include <algorithm>

namespace fw::display {
namespace {
using Decision = fsm::Decision<PanelState, PanelReason>;

Decision decide(PanelState state, PanelEvent event, PanelState below)
{
    if (state == PanelState::Parked)
        return event == PanelEvent::Wake ? Decision::transition(below, PanelReason::Woken) : Decision::reject(PanelReason::NotPossible);
    switch (event)
    {
    case PanelEvent::PageDrawn:
        return Decision::transition(PanelState::Page, PanelReason::Shown);
    case PanelEvent::PopupDrawn:
        return Decision::transition(PanelState::Popup, PanelReason::Shown);
    case PanelEvent::BlackDrawn:
        return Decision::transition(PanelState::Dark, PanelReason::TimeOver);
    case PanelEvent::Rest:
        return Decision::transition(PanelState::Parked, PanelReason::PowerSaving);
    case PanelEvent::Init:
    case PanelEvent::Wake:
        break;
    }
    return Decision::reject(PanelReason::NotPossible);
}
} // namespace

void Panel::send(PanelEvent event, uint32_t now)
{
    machine.dispatch(event, now, [this](PanelState state, PanelEvent event) { return decide(state, event, below); });
}

void Panel::ask(bool button, uint32_t now)
{
    asked = true;
    byButton = button;
    pageUsed = 0;
    pageSince = now;
}

bool Panel::button(uint32_t now)
{
    ask(true, now);
    return machine.state() == PanelState::Page;
}

// Before something covers the page.
void Panel::stopPageTime(uint32_t now)
{
    if (machine.state() == PanelState::Popup)
        return; // It covers it already.
    below = machine.state();
    if (below == PanelState::Page)
        pageUsed += now - pageSince;
}

void Panel::covered(uint32_t now)
{
    if (machine.state() == PanelState::Parked)
    {
        send(PanelEvent::Wake, now);
        pageSince = now;
    }
    stopPageTime(now);
    if (asked)
        below = PanelState::Page;
    asked = stale = false;
    popupDrawn = now;
    send(PanelEvent::PopupDrawn, now);
}

uint32_t Panel::pageTime(uint32_t now) const
{
    return pageUsed + (machine.state() == PanelState::Page ? now - pageSince : 0);
}

bool Panel::pageOver(const PanelTimes &times, uint32_t now) const
{
    return pageTime(now) >= (byButton ? std::max(times.off, times.popup) : times.off);
}

bool Panel::mayTry(Draw what, uint32_t now) const
{
    const Refusal &last = refusals[static_cast<unsigned>(what)];
    return !last.on || now - last.at >= retryMs;
}

Draw Panel::next(PopupKind waiting, const PanelTimes &times, bool resting, uint32_t now)
{
    if (resting)
    {
        if (machine.state() != PanelState::Parked)
        {
            stopPageTime(now);
            send(PanelEvent::Rest, now);
            stale = true;
        }
        return stale && mayTry(Draw::Black, now) ? Draw::Black : Draw::Nothing;
    }
    if (machine.state() == PanelState::Parked)
    {
        send(PanelEvent::Wake, now);
        pageSince = now;
        stale = true; // It may have had no power, or a popup may still be on it.
    }

    if (asked)
        return mayTry(Draw::Page, now) ? Draw::Page : Draw::Nothing;
    const bool popup = machine.state() == PanelState::Popup;
    if (popup && !stale && now - popupDrawn < times.popup)
        return Draw::Nothing;
    const bool wanted = byButton && machine.state() == PanelState::Page && pageTime(now) < times.popup;
    // While a refused popup waits, what else is due gets its turn, such as the end of the page.
    if (waiting != PopupKind::None && !wanted && mayTry(Draw::Popup, now))
        return Draw::Popup;

    const bool page = (popup ? below : machine.state()) == PanelState::Page;
    Draw due = Draw::Nothing;
    if (page && !pageOver(times, now))
        due = popup || stale || now - pageDrawn >= times.refresh ? Draw::Page : Draw::Nothing;
    else if (page || popup || stale)
        due = Draw::Black;
    return mayTry(due, now) ? due : Draw::Nothing;
}

void Panel::drawn(Draw what, Drawn result, PopupKind kind, uint32_t now)
{
    refusals[static_cast<unsigned>(what)] = {result == Drawn::Refused, now};
    // The picture may be black already, and only the switch was refused. Meanwhile a longer
    // time in the settings can make the page due again.
    if (what == Draw::Black && result == Drawn::Refused)
        stale = true;
    if (result != Drawn::Done)
        return;
    switch (what)
    {
    case Draw::Nothing:
        return;
    case Draw::Page:
        asked = false;
        pageDrawn = now;
        if (machine.state() != PanelState::Page)
            pageSince = now;
        send(PanelEvent::PageDrawn, now);
        break;
    case Draw::Popup:
        covered(now);
        if (kind == PopupKind::Message)
        {
            below = PanelState::Page;
            byButton = false;
            pageUsed = 0;
        }
        break;
    case Draw::Black:
        if (machine.state() != PanelState::Parked)
            send(PanelEvent::BlackDrawn, now);
        break;
    }
    stale = false;
}

} // namespace fw::display
