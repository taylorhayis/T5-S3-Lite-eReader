#include "JsonSettingsIO.h"

#include <ArduinoJson.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>

#include "CrossPointSettings.h"

namespace {

uint8_t clampByte(const uint8_t value, const uint8_t maxValue, const uint8_t fallback) {
  return value < maxValue ? value : fallback;
}

}  // namespace

// App builds load the shared settings file, then write back only the fields
// the app itself can change. The rest of the reader settings stay untouched.
bool JsonSettingsIO::saveSettings(const CrossPointSettings& s, const char* path) {
  JsonDocument doc;
  if (Storage.exists(path)) {
    const String json = Storage.readFile(path);
    if (!json.isEmpty() && deserializeJson(doc, json)) {
      LOG_ERR("APP", "settings JSON parse failed, leaving file unchanged");
      return false;
    }
  }

  doc["backlightLevel"] = s.backlightLevel;
  doc["backlightEnabled"] = s.backlightEnabled;
  doc["backlightFine"] = static_cast<uint8_t>(1);

  String json;
  serializeJson(doc, json);
  return Storage.writeFile(path, json);
}

bool JsonSettingsIO::loadSettings(CrossPointSettings& s, const char* json, bool* needsResave) {
  if (needsResave) *needsResave = false;
  JsonDocument doc;
  if (deserializeJson(doc, json)) {
    LOG_ERR("APP", "settings JSON parse failed");
    return false;
  }

  using S = CrossPointSettings;
  s.sleepTimeout = clampByte(doc["sleepTimeout"] | s.sleepTimeout, S::SLEEP_TIMEOUT_COUNT, s.sleepTimeout);
  s.orientation = clampByte(doc["orientation"] | s.orientation, S::ORIENTATION_COUNT, s.orientation);
  s.sideButtonLayout = clampByte(doc["sideButtonLayout"] | s.sideButtonLayout, static_cast<uint8_t>(2), s.sideButtonLayout);
  s.hideBatteryPercentage =
      clampByte(doc["hideBatteryPercentage"] | s.hideBatteryPercentage, S::HIDE_BATTERY_PERCENTAGE_COUNT,
                s.hideBatteryPercentage);
  s.flipUi = clampByte(doc["flipUi"] | s.flipUi, static_cast<uint8_t>(2), s.flipUi);
  s.fadingFix = clampByte(doc["fadingFix"] | s.fadingFix, static_cast<uint8_t>(2), s.fadingFix);
  s.backlightLevel = doc["backlightLevel"] | s.backlightLevel;
  if (s.backlightLevel > 100) s.backlightLevel = 100;
  s.backlightEnabled =
      clampByte(doc["backlightEnabled"] | static_cast<uint8_t>(1), static_cast<uint8_t>(2), static_cast<uint8_t>(1));
  if (!(doc["backlightFine"] | 0)) {
    if (s.backlightLevel == 0) {
      s.backlightLevel = 20;
      s.backlightEnabled = 0;
    } else if (s.backlightLevel <= 10) {
      s.backlightLevel = static_cast<uint8_t>(s.backlightLevel * 10);
    }
  }

  s.frontButtonBack =
      clampByte(doc["frontButtonBack"] | static_cast<uint8_t>(S::FRONT_HW_BACK), S::FRONT_BUTTON_HARDWARE_COUNT,
                S::FRONT_HW_BACK);
  s.frontButtonConfirm =
      clampByte(doc["frontButtonConfirm"] | static_cast<uint8_t>(S::FRONT_HW_CONFIRM), S::FRONT_BUTTON_HARDWARE_COUNT,
                S::FRONT_HW_CONFIRM);
  s.frontButtonLeft =
      clampByte(doc["frontButtonLeft"] | static_cast<uint8_t>(S::FRONT_HW_LEFT), S::FRONT_BUTTON_HARDWARE_COUNT,
                S::FRONT_HW_LEFT);
  s.frontButtonRight =
      clampByte(doc["frontButtonRight"] | static_cast<uint8_t>(S::FRONT_HW_RIGHT), S::FRONT_BUTTON_HARDWARE_COUNT,
                S::FRONT_HW_RIGHT);
  CrossPointSettings::validateFrontButtonMapping(s);

  if (doc["language"].is<const char*>()) {
    s.language = static_cast<uint8_t>(I18n::languageFromCode(doc["language"].as<const char*>()));
  }
  return true;
}
