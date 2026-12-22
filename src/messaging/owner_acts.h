#pragma once

namespace fw::signed_at {
// Hold one around whatever the owner saves or updates on the web pages, and around a setting
// or a save that does not come by message. A trial of unsigned commands ends at once and the
// old settings come back, so a stranger cannot keep the owner from it, nor take it back with
// the end of the trial. No command of a message runs, and no trial starts, as long as it exists. A signed
// trial goes on, so savesLocked() can still be true. Do not hold a settings::Edit, nor another
// OwnerActs, when you create one.
class OwnerActs
{
public:
    OwnerActs();
    ~OwnerActs();
    OwnerActs(const OwnerActs &) = delete;
    OwnerActs &operator=(const OwnerActs &) = delete;
};
} // namespace fw::signed_at
