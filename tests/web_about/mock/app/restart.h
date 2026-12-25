#pragma once
inline unsigned restarts;
inline void systemRestart(const char *) { ++restarts; }
inline const char *startCause() { return "user request (web)"; }
