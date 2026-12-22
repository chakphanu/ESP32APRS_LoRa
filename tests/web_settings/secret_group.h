#pragma once
#include "settings/schema.h"

// A group as the ones that will hold a password.
struct SecretLive
{
    char password[16];
    char name[16];
};
extern SecretLive secretLive;
extern const fw::settings::Group secretGroup;
