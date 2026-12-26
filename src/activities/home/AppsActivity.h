#pragma once

#include <string>

#include "../Activity.h"

// Reader-side app loader. Load writes a .bin from /apps into slot 1.
// Boot restarts into slot 1. The two actions are separate.
class AppsActivity final : public Activity {
  enum class State { MENU, LOADING, LOADED, FAILED };

  State state = State::MENU;
  int selectorIndex = 0;
  std::string status;
  size_t writtenBytes = 0;
  size_t firmwareSize = 0;
  unsigned lastRenderedPercent = 101;

  void openPicker();
  void onPicked(const ActivityResult& result);
  void loadApp(const std::string& path);
  void bootApp();

 public:
  explicit AppsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("Apps", renderer, mappedInput) {}
  void onEnter() override;
  void loop() override;
  bool onTouchTap(int16_t x, int16_t y) override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return state == State::LOADING; }
  bool skipLoopDelay() override { return state == State::LOADING; }
};
