#pragma once
inline unsigned restarts;
inline void systemRestart(const char *) { ++restarts; }
