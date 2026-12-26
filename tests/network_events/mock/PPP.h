#pragma once

inline struct Modem
{
    bool online = false;
    bool connected() const { return online; }
    bool linkUp() const { return online; }
} PPP;
