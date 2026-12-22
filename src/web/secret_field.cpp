#include "secret_field.h"
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <cstdio>
#include <cstring>

namespace fw::web {

SecretInput secretInput(const char *name, bool set, unsigned length, const char *attributes, bool clears)
{
    SecretInput input;
    // "new-password" keeps the browser from filling in its login for the device.
    const int used = snprintf(input.text, sizeof(input.text),
                              "<input size=\"40\" maxlength=\"%u\" id=\"%s\" name=\"%s\" type=\"password\" autocomplete=\"new-password\" "
                              "placeholder=\"%s\" %s/>",
                              length, name, name, set ? "set, empty keeps it" : "not set", attributes);
    if (set && clears)
        snprintf(input.text + used, sizeof(input.text) - used,
                 " <label><input type=\"checkbox\" name=\"%s_clear\" value=\"OK\"/> Clear</label>", name);
    return input;
}

bool takeSecret(AsyncWebServerRequest *request, const char *name, char *stored, size_t size)
{
    char clear[32];
    snprintf(clear, sizeof(clear), "%s_clear", name);
    const String &sent = request->arg(name);
    if (!sent.length() && !request->hasArg(clear))
        return false;
    // The rest of an old value must not stay behind a shorter one.
    std::memset(stored, 0, size);
    strlcpy(stored, sent.c_str(), size);
    return true;
}

} // namespace fw::web
