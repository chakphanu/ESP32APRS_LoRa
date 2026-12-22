#pragma once

#include <stddef.h>

// The network task owns the socket. Other tasks use the serialized line writer,
// read status or request a reset.
bool aprsFeedActive();
// Why there is no connection, or how good it is. The names go to the web pages.
enum class AprsIsState : unsigned char { Off, BadCall, Connecting, NoServer, NoAnswer, Lost, ReadOnly, Verified };
AprsIsState aprsIsState();
bool aprsUplinkActive();
bool aprsWriteLine(const char *text);
bool aprsWriteLine(const char *data, size_t len);
