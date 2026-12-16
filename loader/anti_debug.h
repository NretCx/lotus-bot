#pragma once

#include <string>

namespace guard {

// True when a debugger / inspection tool is detected.
bool detected(std::wstring* reason = nullptr);

// Starts a background thread that checks every ~1.2 s. When something is found
// the callback runs (main.cpp uses it to stop the payload and exit silently).
void start_watchdog(void (*on_detect)());

} // namespace guard
