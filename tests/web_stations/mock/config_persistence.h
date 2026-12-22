#pragma once
namespace fw::settings {
extern bool busy;
struct Read { explicit operator bool() const { return !busy; } };
}
