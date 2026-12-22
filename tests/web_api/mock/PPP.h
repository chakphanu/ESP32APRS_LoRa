#pragma once
struct PppMock { bool up = false; bool connected() const { return up; } };
inline PppMock PPP;
