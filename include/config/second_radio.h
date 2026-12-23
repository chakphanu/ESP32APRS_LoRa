#pragma once

// The settings of the second radio in a Configuration, null on a board with one, so that
// the code that uses them is left out there. A template takes const settings too, and
// needs no type of its own from the host tests.
#ifdef RF2
template <class Settings> auto secondRadio(Settings &settings) -> decltype(&settings.rf) { return &settings.rf1; }
#else
template <class Settings> auto secondRadio(Settings &settings) -> decltype(&settings.rf) { return nullptr; }
#endif
