#pragma once

#include "activities/Activity.h"
#include "components/OptionSheet.h"
#include "util/ButtonNavigator.h"

class TimeSettingsActivity final : public Activity {
 public:
  explicit TimeSettingsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("TimeSettings", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  bool onTouchTap(int16_t x, int16_t y) override;
  void render(RenderLock&&) override;

 private:
  enum class Field : uint8_t { Hour, Minute, Zone };

  void readClock();
  void applyClock(int hour, int minute);
  void openField(Field field);
  void activateRow();

  ButtonNavigator buttonNavigator;
  OptionSheet picker_;
  Field field_ = Field::Hour;
  int rowIndex = 0;
  int hour_ = 12;
  int minute_ = 0;
  bool brightnessOpen = false;
};
