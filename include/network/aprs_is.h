#pragma once

#include <stddef.h>

// The network task owns the socket. Other tasks use the serialized line writer,
// read status or request a reset.
bool aprsFeedActive();
bool aprsUplinkActive();
void aprsDisconnect();
bool aprsWriteLine(const char *text);
bool aprsWriteLine(const char *data, size_t len);
