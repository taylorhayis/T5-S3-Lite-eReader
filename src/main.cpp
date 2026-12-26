#include <Arduino.h>
#include <Board.h>
#include <Epub.h>
#include <FontCacheManager.h>
#include <FontDecompressor.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <HalClock.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <HalSystem.h>
#include <HalTiltSensor.h>
#include <I18n.h>
#include <Logging.h>
#include <SPI.h>
#include <builtinFonts/all.h>

#include <cstring>

#include "BlePageTurner.h"
#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "KOReaderCredentialStore.h"
#include "PowerControl.h"
#include "MappedInputManager.h"
#include "OpdsServerStore.h"
#include "network/WifiRadio.h"
#include "RecentBooksStore.h"
#include "SdCardFontSystem.h"
#include "activities/Activity.h"
#include "activities/ActivityManager.h"
#include "activities/boot_sleep/SleepActivity.h"
#include "activities/settings/SdFirmwareUpdateActivity.h"
#include "components/StatusChrome.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/ButtonNavigator.h"
#include "util/ScreenshotUtil.h"

MappedInputManager mappedInputManager(gpio);
GfxRenderer renderer(display);
ActivityManager activityManager(renderer, mappedInputManager);
FontDecompressor fontDecompressor;
SdCardFontSystem sdFontSystem;
FontCacheManager fontCacheManager(renderer.getFontMap(), renderer.getSdCardFonts());

// Fonts
EpdFont notoserif14RegularFont(&notoserif_14_regular);
EpdFont notoserif14BoldFont(&notoserif_14_bold);
EpdFont notoserif14ItalicFont(&notoserif_14_italic);
EpdFontFamily notoserif14FontFamily(&notoserif14RegularFont, &notoserif14BoldFont, &notoserif14ItalicFont);
#ifndef OMIT_FONTS
EpdFont notoserif12RegularFont(&notoserif_12_regular);
EpdFont notoserif12BoldFont(&notoserif_12_bold);
EpdFont notoserif12ItalicFont(&notoserif_12_italic);
EpdFontFamily notoserif12FontFamily(&notoserif12RegularFont, &notoserif12BoldFont, &notoserif12ItalicFont);
EpdFont notoserif16RegularFont(&notoserif_16_regular);
EpdFont notoserif16BoldFont(&notoserif_16_bold);
EpdFont notoserif16ItalicFont(&notoserif_16_italic);
EpdFontFamily notoserif16FontFamily(&notoserif16RegularFont, &notoserif16BoldFont, &notoserif16ItalicFont);
EpdFont notoserif18RegularFont(&notoserif_18_regular);
EpdFont notoserif18BoldFont(&notoserif_18_bold);
EpdFont notoserif18ItalicFont(&notoserif_18_italic);
EpdFontFamily notoserif18FontFamily(&notoserif18RegularFont, &notoserif18BoldFont, &notoserif18ItalicFont);

EpdFont notosans12RegularFont(&notosans_12_regular);
EpdFont notosans12BoldFont(&notosans_12_bold);
EpdFont notosans12ItalicFont(&notosans_12_italic);
EpdFontFamily notosans12FontFamily(&notosans12RegularFont, &notosans12BoldFont, &notosans12ItalicFont);
EpdFont notosans14RegularFont(&notosans_14_regular);
EpdFont notosans14BoldFont(&notosans_14_bold);
EpdFont notosans14ItalicFont(&notosans_14_italic);
EpdFontFamily notosans14FontFamily(&notosans14RegularFont, &notosans14BoldFont, &notosans14ItalicFont);
EpdFont notosans16RegularFont(&notosans_16_regular);
EpdFont notosans16BoldFont(&notosans_16_bold);
EpdFont notosans16ItalicFont(&notosans_16_italic);
EpdFontFamily notosans16FontFamily(&notosans16RegularFont, &notosans16BoldFont, &notosans16ItalicFont);
EpdFont notosans18RegularFont(&notosans_18_regular);
EpdFont notosans18BoldFont(&notosans_18_bold);
EpdFont notosans18ItalicFont(&notosans_18_italic);
EpdFontFamily notosans18FontFamily(&notosans18RegularFont, &notosans18BoldFont, &notosans18ItalicFont);
#endif  // OMIT_FONTS

EpdFont smallFont(&notosans_8_regular);
EpdFontFamily smallFontFamily(&smallFont);

EpdFont ui10RegularFont(&ubuntu_10_regular);
EpdFont ui10BoldFont(&ubuntu_10_bold);
EpdFontFamily ui10FontFamily(&ui10RegularFont, &ui10BoldFont);

EpdFont ui12RegularFont(&ubuntu_12_regular);
EpdFont ui12BoldFont(&ubuntu_12_bold);
EpdFontFamily ui12FontFamily(&ui12RegularFont, &ui12BoldFont);

// measurement of power button press duration calibration value
unsigned long t1 = 0;
unsigned long t2 = 0;
constexpr unsigned long kBootBacklightHoldMs = 700;
constexpr unsigned long kSleepHoldMs = 3000;

// Verify power button press duration on wake-up from deep sleep
// Pre-condition: isWakeupByPowerButton() == true
void verifyPowerButtonDuration() {
  if (SETTINGS.shortPwrBtn == CrossPointSettings::SHORT_PWRBTN::SLEEP) {
    // Fast path for short press
    // Needed because inputManager.isPressed() may take up to ~500ms to return the correct state
    return;
  }

  // Give the user up to 1000ms to start holding the power button, and must hold for SETTINGS.getPowerButtonDuration()
  const auto start = millis();
  bool abort = false;
  // Subtract the current time, because inputManager only starts counting the HeldTime from the first update()
  // This way, we remove the time we already took to reach here from the duration,
  // assuming the button was held until now from millis()==0 (i.e. device start time).
  const uint16_t calibration = start;
  const uint16_t calibratedPressDuration =
      (calibration < SETTINGS.getPowerButtonDuration()) ? SETTINGS.getPowerButtonDuration() - calibration : 1;

  gpio.update();
  // Needed because inputManager.isPressed() may take up to ~500ms to return the correct state
  while (!gpio.isPressed(HalGPIO::BTN_POWER) && millis() - start < 1000) {
    delay(10);  // only wait 10ms each iteration to not delay too much in case of short configured duration.
    gpio.update();
  }

  t2 = millis();
  if (gpio.isPressed(HalGPIO::BTN_POWER)) {
    do {
      delay(10);
      gpio.update();
    } while (gpio.isPressed(HalGPIO::BTN_POWER) && gpio.getHeldTime() < calibratedPressDuration);
    abort = gpio.getHeldTime() < calibratedPressDuration;
  } else {
    abort = true;
  }

  if (abort) {
    // Button released too early. Returning to sleep.
    // IMPORTANT: Re-arm the wakeup trigger before sleeping again
    powerManager.startDeepSleep(gpio);
  }
}
void waitForPowerRelease() {
  gpio.update();
  while (gpio.isPressed(HalGPIO::BTN_POWER)) {
    delay(50);
    gpio.update();
  }
}

bool shouldSuppressDeepSleepForDebug() {
#ifdef ENABLE_SERIAL_LOG
  return Serial;
#else
  return false;
#endif
}

// 36 hours, in microseconds. Reset wakes the chip for this whole window because the
// battery is still connected. When the timer fires, the reader redraws and disconnects it.
constexpr uint64_t kSoftSleepUs = 36ULL * 60ULL * 60ULL * 1000000ULL;

void sleepUntilReset() {
  // Tear the BLE stack down before the radio is powered off: NimBLE's host task
  // and ~100 KB of RAM would otherwise stay allocated across the sleep boundary.
  BLE_PAGE_TURNER.disableForSleep();
  Board::setBacklightLevel(0);
  halTiltSensor.deepSleep();
  display.deepSleep();
  gpio.startTimedDeepSleep(kSoftSleepUs);
}

void enterDeepSleepKeepingScreen(bool wakeOnTouch = true) {
  (void)wakeOnTouch;
  HalPowerManager::Lock powerLock;
  APP_STATE.lastSleepFromReader = APP_STATE.lastSleepFromReader || activityManager.isReaderActivityInStack();
  APP_STATE.saveToFile();

  if (!SleepActivity::sleepChromeReady()) {
    SleepActivity::presentSleepingHint(renderer);
  }
  LOG_DBG("MAIN", "Entering sleep with current screen preserved");

  sleepUntilReset();
}

// Enter deep sleep mode
void enterDeepSleep() {
  if (shouldSuppressDeepSleepForDebug()) {
    LOG_DBG("MAIN", "Deep sleep suppressed while serial is connected");
    waitForPowerRelease();
    return;
  }

  // Keep the current page only when no book is open. Otherwise SleepActivity draws that book's cover.
  if (SETTINGS.sleepScreen == CrossPointSettings::SLEEP_SCREEN_MODE::KEEP_LAST && APP_STATE.openEpubPath.empty()) {
    enterDeepSleepKeepingScreen(false);
    return;
  }

  HalPowerManager::Lock powerLock;  // Ensure we are at normal CPU frequency for sleep preparation
  APP_STATE.lastSleepFromReader = APP_STATE.lastSleepFromReader || activityManager.isReaderActivityInStack();
  APP_STATE.saveToFile();

  activityManager.goToSleep();
  LOG_DBG("MAIN", "Entering sleep");

  sleepUntilReset();
}

void enterPowerOffKeepingScreen(const char* status) {
  (void)status;  // Status line intentionally not shown; the sleep screen setting is used instead.
  {
    HalPowerManager::Lock powerLock;
    APP_STATE.lastSleepFromReader = activityManager.isReaderActivityInStack();
    APP_STATE.saveToFile();

    // KEEP_LAST leaves the current framebuffer as-is when no book is open. An open book
    // still gets its cover. Render before display.deepSleep(), which disconnects the SD card
    // (Board::deinitForSleep) that cover images are read from.
    if (SETTINGS.powerOffScreen != CrossPointSettings::SLEEP_SCREEN_MODE::KEEP_LAST ||
        !APP_STATE.openEpubPath.empty()) {
      activityManager.goToSleep(/*poweringOff=*/true);
    }
  }

  enterDeepSleepKeepingScreen(false);
}

// Set by activities (e.g. the reader menu's Shut Down button) to request a full
// power-off. Consumed at the top of loop() so the battery-cut runs in the main-loop
// context rather than inside an activity's call stack.
bool g_shutdownRequested = false;
void requestShutdown() { g_shutdownRequested = true; }

void setupDisplayAndFonts() {
  display.begin();
  renderer.begin();
  activityManager.begin();
  LOG_DBG("MAIN", "Display initialized");

  // Initialize font decompressor for compressed reader fonts
  if (!fontDecompressor.init()) {
    LOG_ERR("MAIN", "Font decompressor init failed");
  }
  fontCacheManager.setFontDecompressor(&fontDecompressor);
  renderer.setFontCacheManager(&fontCacheManager);
  renderer.insertFont(NOTOSERIF_14_FONT_ID, notoserif14FontFamily);
#ifndef OMIT_FONTS
  renderer.insertFont(NOTOSERIF_12_FONT_ID, notoserif12FontFamily);
  renderer.insertFont(NOTOSERIF_16_FONT_ID, notoserif16FontFamily);
  renderer.insertFont(NOTOSERIF_18_FONT_ID, notoserif18FontFamily);

  renderer.insertFont(NOTOSANS_12_FONT_ID, notosans12FontFamily);
  renderer.insertFont(NOTOSANS_14_FONT_ID, notosans14FontFamily);
  renderer.insertFont(NOTOSANS_16_FONT_ID, notosans16FontFamily);
  renderer.insertFont(NOTOSANS_18_FONT_ID, notosans18FontFamily);
#endif  // OMIT_FONTS
  renderer.insertFont(UI_10_FONT_ID, ui10FontFamily);
  renderer.insertFont(UI_12_FONT_ID, ui12FontFamily);
  renderer.insertFont(SMALL_FONT_ID, smallFontFamily);

  sdFontSystem.begin(renderer);
  LOG_DBG("MAIN", "Fonts setup");
}

void ensureSdFontLoaded() { sdFontSystem.ensureLoaded(renderer); }

HalDisplay::RefreshMode readerResumeRefreshMode() {
  switch (SETTINGS.readerDisplayMode) {
    case CrossPointSettings::READER_DISPLAY_FAST:
      return HalDisplay::FAST_REFRESH;
    case CrossPointSettings::READER_DISPLAY_STANDARD:
      return HalDisplay::BALANCED_REFRESH;
    case CrossPointSettings::READER_DISPLAY_QUALITY:
    default:
      return HalDisplay::HALF_REFRESH;
  }
}

bool shouldResumeReaderOnBoot() {
  return SETTINGS.resumeReaderOnBoot && !APP_STATE.openEpubPath.empty() && APP_STATE.lastSleepFromReader &&
         !mappedInputManager.isPressed(MappedInputManager::Button::Back) && APP_STATE.readerActivityLoadCount == 0;
}

void setup() {
  t1 = millis();

  HalSystem::begin();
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

  LOG_INF("MAIN", "Hardware detect: %s", gpio.getDeviceName());
  LOG_INF("MAIN", "Touch detect: %d", gpio.isTouchAvailable());

  // SD Card Initialization
  // We need 6 open files concurrently when parsing a new chapter
  if (!Storage.begin()) {
    LOG_ERR("MAIN", "SD card initialization failed");
    setupDisplayAndFonts();
    activityManager.goToFullScreenMessage("SD card error", EpdFontFamily::BOLD);
    return;
  }

  HalSystem::checkPanic();

  SETTINGS.loadFromFile();
  LOG_DBG("MAIN", "Clock settings: tz=%s rtcStoresUtc=%u rtcVariantHint=%u rtcReferenceEpoch=%lu",
          SETTINGS.timeZoneId, static_cast<unsigned>(SETTINGS.rtcStoresUtc),
          static_cast<unsigned>(SETTINGS.rtcVariantHint), static_cast<unsigned long>(SETTINGS.rtcReferenceEpoch));
  halClock.configure(SETTINGS.timeZoneId, SETTINGS.rtcStoresUtc != 0, SETTINGS.rtcVariantHint, SETTINGS.rtcReferenceEpoch);
  if (!halClock.syncSystemTimeFromRtc()) {
    LOG_DBG("MAIN", "RTC time unavailable or invalid at boot");
  } else if (SETTINGS.rtcStoresUtc != static_cast<uint8_t>(halClock.getRtcStoresUtc())) {
    SETTINGS.rtcStoresUtc = halClock.getRtcStoresUtc() ? 1 : 0;
    if (SETTINGS.saveToFile()) {
      LOG_DBG("MAIN", "Updated RTC storage mode setting after boot auto-correction");
    } else {
      LOG_ERR("MAIN", "Failed to persist RTC storage mode auto-correction");
    }
  }
  I18N.setLanguage(static_cast<Language>(SETTINGS.language));
  KOREADER_STORE.loadFromFile();
  OPDS_STORE.loadFromFile();
  BLE_PAGE_TURNER.loadFromFile();
  BLE_PAGE_TURNER.disableForSleep();
  UITheme::getInstance().reload();
  ButtonNavigator::setMappedInputManager(mappedInputManager);

  const auto wakeupReason = gpio.getWakeupReason();
  switch (wakeupReason) {
    case HalGPIO::WakeupReason::PowerButton:
      LOG_DBG("MAIN", "Verifying power button wakeup");
      gpio.verifyPowerButtonWakeup(10, true);
      break;
    case HalGPIO::WakeupReason::Touch:
      LOG_DBG("MAIN", "Wakeup reason: Touch");
      break;
    case HalGPIO::WakeupReason::AfterUSBPower:
      // If USB power caused a cold boot, go back to sleep
      LOG_DBG("MAIN", "Wakeup reason: After USB Power");
      powerManager.startDeepSleep(gpio);
      break;
    case HalGPIO::WakeupReason::AfterFlash:
      // After flashing, just proceed to boot
    case HalGPIO::WakeupReason::Other:
    default:
      break;
  }

  Board::setBacklightLevel(SETTINGS.appliedBacklightLevel());

  // Recovery firmware mode: hold left side button (BTN_UP) together with the power button at
  // boot to skip directly to the SD-card firmware update screen. Useful on devices where USB
  // flashing has been locked down (e.g. recent X3 firmware).
  bool recoveryFirmwareMode = false;
  if (wakeupReason == HalGPIO::WakeupReason::PowerButton) {
    // Refresh the cached button state a few times — isPressed() needs ~half a second to settle
    // after boot per the HalGPIO contract. Use a millis-based deadline so we always wait the full
    // settle window even if the loop body takes longer than expected on slow boots.
    const unsigned long settleStart = millis();
    while (millis() - settleStart < 500) {
      gpio.update();
      delay(10);
    }
    if (gpio.isPressed(HalGPIO::BTN_UP)) {
      recoveryFirmwareMode = true;
      LOG_INF("MAIN", "Recovery firmware mode (UP + POWER held at boot)");
    }
  }

  // First serial output only here to avoid timing inconsistencies for power button press duration verification
  LOG_DBG("MAIN", "Starting CrossPoint version " CROSSPOINT_VERSION);

  setupDisplayAndFonts();
  display.setFlipOutput(SETTINGS.flipUi != 0);

  APP_STATE.loadFromFile();
  RECENT_BOOKS.loadFromFile();

  // The 36-hour timer woke the chip. On battery, replace the reset hint with the
  // deep-sleep hint and disconnect the battery. On USB the cut is refused, so leave
  // the reset hint on the panel and wait another 36 hours.
  if (gpio.wokeFromSleepTimer()) {
    LOG_INF("MAIN", "36 hour sleep elapsed");
    if (!gpio.isUsbConnected()) {
      SleepActivity::useDeepSleepChrome();
      activityManager.goToSleep();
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

  const bool resumeReaderOnBoot = shouldResumeReaderOnBoot();
  const auto prepareStartupRefresh = [](HalDisplay::RefreshMode refreshMode) {
    display.suppressInitialFullRefresh();
    renderer.requestNextRefresh(refreshMode);
  };

  if (recoveryFirmwareMode) {
    prepareStartupRefresh(HalDisplay::HALF_REFRESH);
    // Skip the boot splash and jump straight into the SD firmware picker.
    activityManager.replaceActivity(
        std::make_unique<SdFirmwareUpdateActivity>(renderer, mappedInputManager, /*recoveryMode=*/true),
        HalDisplay::HALF_REFRESH);
  } else if (HalSystem::isRebootFromPanic()) {
    prepareStartupRefresh(HalDisplay::HALF_REFRESH);
    // If we rebooted from a panic, go directly to the crash report screen to show the panic info.
    activityManager.goToCrashReport();
  } else if (!resumeReaderOnBoot) {
    prepareStartupRefresh(HalDisplay::HALF_REFRESH);
    // Boot directly to home screen to avoid a full-refresh boot splash before the main page.
    activityManager.goHome();
  } else {
    // Clear app state to avoid getting into a boot loop if the epub doesn't load
    const auto path = APP_STATE.openEpubPath;
    APP_STATE.openEpubPath = "";
    APP_STATE.readerActivityLoadCount++;
    APP_STATE.saveToFile();
    display.suppressInitialFullRefresh();
    activityManager.goToReader(path, readerResumeRefreshMode());
  }

  // Ensure we're not still holding the power button before leaving setup
  waitForPowerRelease();
}

void loop() {
  static unsigned long maxLoopDuration = 0;
  const unsigned long loopStartTime = millis();
  static unsigned long lastMemPrint = 0;

  gpio.update();
  halTiltSensor.update(SETTINGS.tiltPageTurn, SETTINGS.orientation, activityManager.isReaderActivity());

  if (gpio.wasTouchHomeLongPress()) {
    LOG_DBG("MAIN", "Home button held, entering sleep");
    enterPowerOffKeepingScreen("");
    return;
  }

  // Handle a shutdown requested by an activity (e.g. the reader menu Sleep button).
  if (g_shutdownRequested) {
    g_shutdownRequested = false;
    enterPowerOffKeepingScreen("");
    return;
  }

  renderer.setFadingFix(SETTINGS.fadingFix);
  BLE_PAGE_TURNER.ensureReaderLink();
  powerManager.setIdleHold(BLE_PAGE_TURNER.sessionEnabled() || BLE_PAGE_TURNER.radioOn());

  if (Serial && millis() - lastMemPrint >= 10000) {
    LOG_INF("MEM", "Free: %d bytes, Total: %d bytes, Min Free: %d bytes, MaxAlloc: %d bytes", ESP.getFreeHeap(),
            ESP.getHeapSize(), ESP.getMinFreeHeap(), ESP.getMaxAllocHeap());
    lastMemPrint = millis();
  }

  // Handle incoming serial commands,
  // nb: we use logSerial from logging to avoid deprecation warnings
  if (logSerial.available() > 0) {
    String line = logSerial.readStringUntil('\n');
    if (line.startsWith("CMD:")) {
      String cmd = line.substring(4);
      cmd.trim();
      if (cmd == "SCREENSHOT") {
        const uint32_t bufferSize = display.getBufferSize();
        logSerial.printf("SCREENSHOT_START:%d\n", bufferSize);
        uint8_t* buf = display.getFrameBuffer();
        logSerial.write(buf, bufferSize);
        logSerial.printf("SCREENSHOT_END\n");
      }
    }
  }

  // Check for any user activity (button press or release) or active background work
  static unsigned long lastActivityTime = millis();
  if (gpio.wasAnyPressed() || gpio.wasAnyReleased() || gpio.hadTouchActivity() || halTiltSensor.hadActivity() ||
      BLE_PAGE_TURNER.hadActivity() || activityManager.preventAutoSleep()
#ifdef ENABLE_SERIAL_LOG
      || Serial
#endif
  ) {
    lastActivityTime = millis();         // Reset inactivity timer
    powerManager.setPowerSaving(false);  // Restore normal CPU frequency on user activity
  }

  static bool screenshotButtonsReleased = true;
  if (gpio.isPressed(HalGPIO::BTN_POWER) && gpio.isPressed(HalGPIO::BTN_DOWN)) {
    if (screenshotButtonsReleased) {
      screenshotButtonsReleased = false;
      {
        RenderLock lock;
        ScreenshotUtil::takeScreenshot(renderer);
      }
    }
    return;
  } else {
    screenshotButtonsReleased = true;
  }

  bool hasHardwareButtonTap = false;
  auto hardwareButtonTap = MappedInputManager::Button::Up;
  auto queueHardwareButtonTap = [&](const MappedInputManager::Button button) {
    if (!hasHardwareButtonTap) {
      hardwareButtonTap = button;
      hasHardwareButtonTap = true;
    }
  };
  const bool isReaderPage = activityManager.isReaderPageActivity();
  // Reader page-turn direction of the two physical buttons follows the Side Button Layout
  // setting. BOOT plays the "up" side-button role and IO48/PCA plays the "down" role, so
  // NEXT_PREV swaps which one turns forward vs back. A 180° UI flip swaps the two physical
  // buttons as well (top is now bottom), composing with the side-layout swap via XOR.
  const bool flipUi = SETTINGS.flipUi != 0;
  const bool swapSideButtons = SETTINGS.sideButtonLayout == CrossPointSettings::NEXT_PREV;
  const bool effectiveSwap = swapSideButtons != flipUi;
  const auto bootPageButton = effectiveSwap ? MappedInputManager::Button::PageForward
                                            : MappedInputManager::Button::PageBack;
  const auto pcaPageButton = effectiveSwap ? MappedInputManager::Button::PageBack
                                           : MappedInputManager::Button::PageForward;
  // Non-reader navigation: BOOT is Up and IO48 is Down, swapped when the UI is flipped.
  const auto bootNavButton = flipUi ? MappedInputManager::Button::Down : MappedInputManager::Button::Up;
  const auto pcaNavButton = flipUi ? MappedInputManager::Button::Up : MappedInputManager::Button::Down;

  static bool powerButtonLongPressHandled = false;
  if (gpio.isPressed(HalGPIO::BTN_POWER)) {
    if (!powerButtonLongPressHandled && gpio.getHeldTime() >= kBootBacklightHoldMs) {
      LOG_DBG("MAIN", "BOOT held, toggling backlight");
      powerButtonLongPressHandled = true;
      StatusChrome::toggleBacklightPower();
    }
  } else {
    if (gpio.wasReleased(HalGPIO::BTN_POWER) && !powerButtonLongPressHandled) {
      LOG_DBG("MAIN", "BOOT short press mapped to %s",
              isReaderPage ? (effectiveSwap ? "PageForward" : "PageBack") : (flipUi ? "Down" : "Up"));
      queueHardwareButtonTap(isReaderPage ? bootPageButton : bootNavButton);
    }
    powerButtonLongPressHandled = false;
  }

  static bool pcaPowerOffHandled = false;
  if (!gpio.isPressed(HalGPIO::BTN_PCA)) {
    if (gpio.wasReleased(HalGPIO::BTN_PCA) && !pcaPowerOffHandled) {
      LOG_DBG("MAIN", "PCA9535 button short press mapped to %s",
              isReaderPage ? (effectiveSwap ? "PageBack" : "PageForward") : (flipUi ? "Up" : "Down"));
      queueHardwareButtonTap(isReaderPage ? pcaPageButton : pcaNavButton);
    }
    pcaPowerOffHandled = false;
  } else if (!pcaPowerOffHandled && gpio.getHeldTime() >= kSleepHoldMs) {
    LOG_DBG("MAIN", "Side button held %lu ms, entering sleep", kSleepHoldMs);
    pcaPowerOffHandled = true;
    enterPowerOffKeepingScreen("Shutting down...");
    return;
  }

  const unsigned long sleepTimeoutMs = SETTINGS.getSleepTimeoutMs();
  if (millis() - lastActivityTime >= sleepTimeoutMs) {
    if (gpio.isUsbConnected()) {
      LOG_DBG("SLP", "Auto sleep skipped after %lu ms of inactivity because USB is connected", sleepTimeoutMs);
      lastActivityTime = millis();
    } else {
      LOG_DBG("SLP", "Auto sleep triggered after %lu ms of inactivity", sleepTimeoutMs);
      enterDeepSleep();
      // This should never be hit as `enterDeepSleep` calls esp_deep_sleep_start
      return;
    }
  }

  // Refresh the battery icon when USB is plugged or unplugged.
  // Placed after sleep guards so we never queue a render that won't be processed.
  if (gpio.wasUsbStateChanged()) {
    activityManager.requestUpdate();
  }

  const unsigned long activityStartTime = millis();
  if (hasHardwareButtonTap) {
    mappedInputManager.injectButtonTap(hardwareButtonTap);
  }
  activityManager.loop();
  if (hasHardwareButtonTap) {
    mappedInputManager.clearInjectedButtonTap();
  }
  static bool lastBleRadioOn = false;
  static bool lastBleConnected = false;
  const bool bleRadioOn = BLE_PAGE_TURNER.radioOn();
  const bool bleConnected = BLE_PAGE_TURNER.connected();
  if (bleRadioOn != lastBleRadioOn || bleConnected != lastBleConnected) {
    lastBleRadioOn = bleRadioOn;
    lastBleConnected = bleConnected;
    activityManager.requestUpdate();
  }
  const unsigned long activityDuration = millis() - activityStartTime;

  const unsigned long loopDuration = millis() - loopStartTime;
  if (loopDuration > maxLoopDuration) {
    maxLoopDuration = loopDuration;
    if (maxLoopDuration > 50) {
      LOG_DBG("LOOP", "New max loop duration: %lu ms (activity: %lu ms)", maxLoopDuration, activityDuration);
    }
  }

  // Add delay at the end of the loop to prevent tight spinning
  // When an activity requests skip loop delay (e.g., webserver running), use yield() for faster response
  // Otherwise, use longer delay to save power
  if (activityManager.skipLoopDelay()) {
    powerManager.setPowerSaving(false);  // Make sure we're at full performance when skipLoopDelay is requested
    yield();                             // Give FreeRTOS a chance to run tasks, but return immediately
  } else {
    const bool bleHoldCpu = BLE_PAGE_TURNER.sessionEnabled() || BLE_PAGE_TURNER.radioOn();
    if (!bleHoldCpu && millis() - lastActivityTime >= HalPowerManager::IDLE_POWER_SAVING_MS) {
      // If we've been inactive for a while, increase the delay to save power
      powerManager.setPowerSaving(true);  // Lower CPU frequency after extended inactivity
      delay(50);
    } else {
      // Short delay to prevent tight loop while still being responsive
      delay(10);
    }
  }
}
