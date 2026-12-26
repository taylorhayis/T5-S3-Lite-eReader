#include "AppRuntime.h"

#include <Arduino.h>
#include <Board.h>
#include <HalClock.h>
#include <HalDisplay.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <HalSystem.h>
#include <HalTiltSensor.h>
#include <I18n.h>
#include <Logging.h>
#include <SPI.h>
#include <builtinFonts/all.h>

#include "CrossPointSettings.h"
#include "components/StatusChrome.h"
#include "fontIds.h"
#include "network/WifiRadio.h"

extern HalDisplay display;
extern HalGPIO gpio;
extern HalPowerManager powerManager;
extern HalTiltSensor halTiltSensor;

MappedInputManager mappedInputManager(gpio);
GfxRenderer appRenderer(display);

namespace {

constexpr unsigned long kBootBacklightHoldMs = 700;
constexpr unsigned long kSleepHoldMs = 3000;
constexpr uint64_t kSoftSleepUs = 36ULL * 60ULL * 60ULL * 1000000ULL;

app_runtime::AppScreen currentScreen;
bool redrawRequested = true;
bool brightnessOpen = false;

EpdFont smallFont(&notosans_8_regular);
EpdFontFamily smallFontFamily(&smallFont);
EpdFont ui10RegularFont(&ubuntu_10_regular);
EpdFont ui10BoldFont(&ubuntu_10_bold);
EpdFontFamily ui10FontFamily(&ui10RegularFont, &ui10BoldFont);
EpdFont ui12RegularFont(&ubuntu_12_regular);
EpdFont ui12BoldFont(&ubuntu_12_bold);
EpdFontFamily ui12FontFamily(&ui12RegularFont, &ui12BoldFont);

void drawArrow(GfxRenderer& gfx, const int tipX, const int tipY, const int length, const int halfHeight,
               const bool pointRight) {
  for (int i = 0; i <= length; ++i) {
    const int fromTip = pointRight ? (length - i) : i;
    const int half = halfHeight * fromTip / length;
    const int x = pointRight ? (tipX - length + i) : tipX + i;
    if (half > 0) gfx.fillRect(x, tipY - half, 1, half * 2, true);
  }
}

void drawLabeledPill(GfxRenderer& gfx, const char* label, const int pillX, const int pillY, const int pillWidth,
                     const int pillHeight) {
  const int textWidth = gfx.getTextWidth(UI_12_FONT_ID, label, EpdFontFamily::BOLD);
  const int lineHeight = gfx.getLineHeight(UI_12_FONT_ID);
  gfx.fillRoundedRect(pillX, pillY, pillWidth, pillHeight, pillHeight / 2, Color::Black);
  gfx.drawText(UI_12_FONT_ID, pillX + (pillWidth - textWidth) / 2, pillY + (pillHeight - lineHeight) / 2, label, false,
               EpdFontFamily::BOLD);
}

void measurePill(GfxRenderer& gfx, const char* label, int& pillWidth, int& pillHeight) {
  pillWidth = gfx.getTextWidth(UI_12_FONT_ID, label, EpdFontFamily::BOLD) + 32;
  pillHeight = gfx.getLineHeight(UI_12_FONT_ID) + 16;
}

void drawCenterPill(GfxRenderer& gfx, const char* label) {
  int pillWidth = 0;
  int pillHeight = 0;
  measurePill(gfx, label, pillWidth, pillHeight);
  const int pillX = (gfx.getScreenWidth() - pillWidth) / 2;
  const int pillY = (gfx.getScreenHeight() - pillHeight) / 2;
  gfx.fillRoundedRect(pillX - 6, pillY - 6, pillWidth + 12, pillHeight + 12, (pillHeight + 12) / 2, Color::White);
  drawLabeledPill(gfx, label, pillX, pillY, pillWidth, pillHeight);
}

void drawWakePill(GfxRenderer& gfx, const int physicalCenterY) {
  const char* label = "Wake up";
  int pillWidth = 0;
  int pillHeight = 0;
  measurePill(gfx, label, pillWidth, pillHeight);
  const int screenWidth = gfx.getScreenWidth();
  const int screenHeight = gfx.getScreenHeight();
  const bool flipped = SETTINGS.flipUi != 0;
  const bool pointRight = !flipped;
  constexpr int arrowLength = 16;
  constexpr int margin = 8;
  constexpr int gap = 6;

  int pillY = (flipped ? (screenHeight - physicalCenterY) : physicalCenterY) - pillHeight / 2;
  if (pillY < 8) pillY = 8;
  if (pillY + pillHeight > screenHeight - 8) pillY = screenHeight - 8 - pillHeight;

  const int tipX = pointRight ? (screenWidth - margin) : margin;
  const int pillX = pointRight ? (tipX - arrowLength - gap - pillWidth) : (tipX + arrowLength + gap);
  int plateLeft = pillX < tipX ? pillX : tipX;
  int plateRight = (pillX + pillWidth) > tipX ? (pillX + pillWidth) : tipX;
  plateLeft -= 6;
  plateRight += 6;
  gfx.fillRoundedRect(plateLeft, pillY - 6, plateRight - plateLeft, pillHeight + 12, (pillHeight + 12) / 2, Color::White);
  drawLabeledPill(gfx, label, pillX, pillY, pillWidth, pillHeight);
  drawArrow(gfx, tipX, pillY + pillHeight / 2, arrowLength, pillHeight / 3, pointRight);
}

void drawAppSleepModal(GfxRenderer& gfx, const char* appName, const bool deepSleepChrome) {
  gfx.setRenderMode(GfxRenderer::BW);
  gfx.setOrientation(GfxRenderer::Orientation::Portrait);

  constexpr int margin = 15;
  const int y = static_cast<int>(gfx.getScreenHeight() * 0.075f);
  const int textWidth = gfx.getTextWidth(UI_12_FONT_ID, appName, EpdFontFamily::BOLD);
  const int textHeight = gfx.getLineHeight(UI_12_FONT_ID);
  const int w = textWidth + margin * 2;
  const int h = textHeight + margin * 2;
  const int x = (gfx.getScreenWidth() - w) / 2;
  gfx.fillRect(x - 2, y - 2, w + 4, h + 4, true);
  gfx.fillRect(x, y, w, h, false);
  gfx.drawText(UI_12_FONT_ID, x + (w - textWidth) / 2, y + margin - 2, appName, true, EpdFontFamily::BOLD);

  const int powerY = gfx.getScreenHeight() - gfx.getScreenHeight() / 4;
  if (deepSleepChrome) {
    drawCenterPill(gfx, "Deep Sleep");
    drawWakePill(gfx, powerY);
  } else {
    drawWakePill(gfx, powerY - gfx.getScreenHeight() / 8);
  }
  gfx.displayBuffer(HalDisplay::FAST_REFRESH);
}

void sleepUntilReset() {
  Board::setBacklightLevel(0);
  halTiltSensor.deepSleep();
  display.deepSleep();
  gpio.startTimedDeepSleep(kSoftSleepUs);
}

void enterAppSleep(const bool deepSleepChrome) {
  HalPowerManager::Lock powerLock;
  drawAppSleepModal(appRenderer, currentScreen.name, deepSleepChrome);
  if (deepSleepChrome) {
    LOG_INF("APP", "36 hour sleep elapsed");
  } else {
    LOG_DBG("APP", "Entering sleep");
  }
  if (deepSleepChrome && !gpio.isUsbConnected()) {
    Board::setBacklightLevel(0);
    halTiltSensor.deepSleep();
    display.deepSleep();
    gpio.quiesceTouch();
    if (Board::shutdownBatteryPower()) {
      delay(2000);
    }
  }
  sleepUntilReset();
}

void setupFonts() {
  display.begin();
  appRenderer.begin();
  appRenderer.insertFont(UI_10_FONT_ID, ui10FontFamily);
  appRenderer.insertFont(UI_12_FONT_ID, ui12FontFamily);
  appRenderer.insertFont(SMALL_FONT_ID, smallFontFamily);
}

void drawFrame() {
  if (currentScreen.draw) currentScreen.draw(appRenderer);
  if (brightnessOpen) {
    StatusChrome::drawBrightnessModal(appRenderer, StatusChrome::brightnessModal(appRenderer.getScreenWidth(),
                                                                                appRenderer.getScreenHeight()));
  }
  appRenderer.displayBuffer();
}

}  // namespace

namespace app_runtime {

void begin(const AppScreen& screen) {
  currentScreen = screen;
  if (currentScreen.name == nullptr || currentScreen.name[0] == '\0') currentScreen.name = "App";

  HalSystem::begin();
  // The reader refuses an app image that does not contain this marker.
  LOG_INF("APP", "board %s", Board::firmwareMarker());
  wifiRadioEnsureOff();
  gpio.begin();
  powerManager.begin();
  halClock.begin();
  halTiltSensor.begin();

#ifdef ENABLE_SERIAL_LOG
  Serial.begin(115200);
  const unsigned long serialStart = millis();
  while (!Serial && (millis() - serialStart) < 500) {
    delay(10);
  }
#endif

  if (!Storage.begin()) {
    setupFonts();
    appRenderer.clearScreen();
    appRenderer.drawCenteredText(UI_12_FONT_ID, appRenderer.getScreenHeight() / 2, "SD card error", true,
                                 EpdFontFamily::BOLD);
    appRenderer.displayBuffer();
    return;
  }

  HalSystem::checkPanic();
  SETTINGS.loadFromFile();
  I18N.setLanguage(static_cast<Language>(SETTINGS.language));

  const auto wakeupReason = gpio.getWakeupReason();
  if (wakeupReason == HalGPIO::WakeupReason::AfterUSBPower) {
    powerManager.startDeepSleep(gpio);
  }

  Board::setBacklightLevel(SETTINGS.appliedBacklightLevel());
  setupFonts();
  display.setFlipOutput(SETTINGS.flipUi != 0);
  display.suppressInitialFullRefresh();
  appRenderer.requestNextRefresh(HalDisplay::HALF_REFRESH);

  if (gpio.wokeFromSleepTimer()) {
    enterAppSleep(true);
  }

  drawFrame();
  redrawRequested = false;
}

void loop() {
  gpio.update();
  halTiltSensor.update(false, SETTINGS.orientation, false);
  StatusChrome::persistBacklightIfDirty();

  if (gpio.wasTouchHomeLongPress()) {
    enterAppSleep(false);
    return;
  }

  static unsigned long lastActivityTime = millis();
  if (gpio.wasAnyPressed() || gpio.wasAnyReleased() || gpio.hadTouchActivity() || halTiltSensor.hadActivity()) {
    lastActivityTime = millis();
    powerManager.setPowerSaving(false);
  }

  static bool powerButtonLongPressHandled = false;
  if (gpio.isPressed(HalGPIO::BTN_POWER)) {
    if (!powerButtonLongPressHandled && gpio.getHeldTime() >= kBootBacklightHoldMs) {
      powerButtonLongPressHandled = true;
      StatusChrome::toggleBacklightPower();
    }
  } else {
    if (gpio.wasReleased(HalGPIO::BTN_POWER) && !powerButtonLongPressHandled) {
      mappedInputManager.injectButtonTap(SETTINGS.flipUi ? MappedInputManager::Button::Down
                                                         : MappedInputManager::Button::Up);
    }
    powerButtonLongPressHandled = false;
  }

  static bool pcaPowerOffHandled = false;
  if (!gpio.isPressed(HalGPIO::BTN_PCA)) {
    if (gpio.wasReleased(HalGPIO::BTN_PCA) && !pcaPowerOffHandled) {
      mappedInputManager.injectButtonTap(SETTINGS.flipUi ? MappedInputManager::Button::Up
                                                         : MappedInputManager::Button::Down);
    }
    pcaPowerOffHandled = false;
  } else if (!pcaPowerOffHandled && gpio.getHeldTime() >= kSleepHoldMs) {
    pcaPowerOffHandled = true;
    enterAppSleep(false);
    return;
  }

  const unsigned long sleepTimeoutMs = SETTINGS.getSleepTimeoutMs();
  if (millis() - lastActivityTime >= sleepTimeoutMs) {
    if (gpio.isUsbConnected()) {
      lastActivityTime = millis();
    } else {
      enterAppSleep(false);
      return;
    }
  }

  MappedInputManager::TouchPoint tap{};
  if (mappedInputManager.wasTouchTapped(tap, appRenderer)) {
    if (brightnessOpen) {
      const auto modal = StatusChrome::brightnessModal(appRenderer.getScreenWidth(), appRenderer.getScreenHeight());
      if (!StatusChrome::handleBrightnessModalTap(modal, tap.x, tap.y)) brightnessOpen = false;
      redrawRequested = true;
    } else {
      const Rect hit = StatusChrome::backlightHitRect(appRenderer, appRenderer.getScreenWidth());
      if (tap.x >= hit.x && tap.x < hit.x + hit.width && tap.y >= hit.y && tap.y < hit.y + hit.height) {
        brightnessOpen = true;
        redrawRequested = true;
      } else if (currentScreen.onTap) {
        currentScreen.onTap(tap.x, tap.y);
      }
    }
  }

  if (currentScreen.loop) currentScreen.loop(mappedInputManager);
  mappedInputManager.clearInjectedButtonTap();

  if (redrawRequested) {
    drawFrame();
    redrawRequested = false;
  }

  if (millis() - lastActivityTime >= HalPowerManager::IDLE_POWER_SAVING_MS) {
    powerManager.setPowerSaving(true);
    delay(50);
  } else {
    delay(10);
  }
}

void requestRedraw() { redrawRequested = true; }

GfxRenderer& renderer() { return appRenderer; }

MappedInputManager& input() { return mappedInputManager; }

const char* appName() { return currentScreen.name; }

}  // namespace app_runtime
