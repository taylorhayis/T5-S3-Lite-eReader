#pragma once

#include <string>
#include <vector>

#include "BlePageTurner.h"
#include "activities/Activity.h"
#include "util/ButtonNavigator.h"

// Pair a BLE HID page-turner, then bind its buttons. Layout matches the Wi-Fi
// picker: status chrome, title, and rounded cards. Scan/connect never run on
// the UI thread.
class BleRemoteActivity final : public Activity {
 public:
  explicit BleRemoteActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("BleRemote", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  bool onTouchTap(int16_t x, int16_t y) override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return step != Step::Menu; }

 private:
  enum class Step { Menu, Scanning, DeviceList, Connecting, Bind, WaitBind, Testing, Failed };

  Step step = Step::Menu;
  unsigned long stepStartMs = 0;
  ButtonNavigator buttonNavigator;
  int selectedIndex = 0;
  std::string pendingAddress;
  uint8_t pendingAddrType = 1;
  std::string pendingName;
  int bindSide = 0;
  std::string bindNotice;
  bool brightnessOpen = false;
  bool connectThenBind = false;

  int lastScanSecondsLeft = -1;
  int lastConnectSecondsLeft = -1;
  int lastTestForward = 0;
  int lastTestBack = 0;
  int lastTestUnknown = 0;
  int lastReportCount = -1;
  unsigned long lastReportUiMs = 0;

  void setStep(Step next);
  void startScan();
  void startTest();
  void startBind();
  void beginConnect(const BlePageTurner::BleScanEntry& entry);
  void armBind(int side);
  bool pollCapture();
  void savePairing();
  void goMenu();
  void activateMenu();
  std::string boundLabel() const;
  std::string bindDetail(bool forward) const;
  int menuCount() const { return 6; }
};
