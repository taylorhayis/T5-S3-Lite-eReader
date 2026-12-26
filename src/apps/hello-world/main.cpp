#include <Arduino.h>

#include "AppRuntime.h"
#include "HelloScreen.h"

// Copy this folder to make a new slot-1 app. Sleep, wake, backlight, and power
// saving stay in AppRuntime. Change APP_NAME in platformio.ini and the screen.
void setup() { hello_screen::begin(); }

void loop() { app_runtime::loop(); }
