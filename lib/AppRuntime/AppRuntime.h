#pragma once

#include <GfxRenderer.h>

#include "MappedInputManager.h"

// Shared device runtime for slot-1 apps. Sleep, wake, backlight, and power
// saving live here. The app supplies its name, drawing, and input handling.
namespace app_runtime {

struct AppScreen {
  const char* name = "App";
  void (*draw)(GfxRenderer& renderer) = nullptr;
  void (*loop)(MappedInputManager& input) = nullptr;
  bool (*onTap)(int16_t x, int16_t y) = nullptr;
};

void begin(const AppScreen& screen);
void loop();
void requestRedraw();
GfxRenderer& renderer();
MappedInputManager& input();
const char* appName();

}  // namespace app_runtime
