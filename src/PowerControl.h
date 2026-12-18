#pragma once

// Request sleep, the same path as holding a side button. The battery stays connected
// for 36 hours so reset can wake the reader, then the screen is redrawn and the
// battery is disconnected. The request is a flag consumed by the main loop, so it is
// safe to call from within an activity.
// Implemented in main.cpp.
void requestShutdown();
