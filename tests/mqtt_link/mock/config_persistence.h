#pragma once

extern bool settingsBusy;
namespace fw::settings {
struct Read
{
    explicit operator bool() const { return !settingsBusy; }
};
} // namespace fw::settings
