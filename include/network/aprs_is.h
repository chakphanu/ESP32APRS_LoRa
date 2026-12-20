#pragma once

// The network task owns the socket. Other tasks may read status or request a reset.
bool aprsFeedActive();
bool aprsUplinkActive();
void aprsDisconnect();
