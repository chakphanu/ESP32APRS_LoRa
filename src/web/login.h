#pragma once

class AsyncWebServerRequest;

namespace fw::web {

// The only login check of the web pages and the API. The name and password in
// the settings are compared as they are. Empty ones do not open the device:
// the browser still asks, and the user logs in with an empty name or password.
// False as well while the client has to wait after wrong passwords.
bool loggedIn(AsyncWebServerRequest *request);

// The answer to a request without login: the browser asks for the password, or the
// client hears how long it has to wait.
void askLogin(AsyncWebServerRequest *request);

// GET /logout. A browser forgets a login only when the device refuses it, so this request
// gets a 401. Then it asks for a password: who types it is logged in again.
void endLogin(AsyncWebServerRequest *request);

// The guard says that a request is new, before anything else looks at it.
void newRequest(AsyncWebServerRequest *request);

} // namespace fw::web
