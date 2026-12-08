#pragma once

#include <I18n.h>

#include <algorithm>
#include <string>
#include <vector>

#include "CrossPointSettings.h"
#include "activities/settings/SettingsActivity.h"

inline const char* settingLabel(const SettingInfo& setting) {
  if (!setting.labelOverride.empty()) return setting.labelOverride.c_str();
  return I18N.get(setting.nameId);
}

inline bool settingUsesChoiceList(const SettingInfo& setting) {
  if (setting.type == SettingType::TOGGLE && setting.valuePtr != nullptr) return true;
  if (setting.type == SettingType::ENUM && setting.valuePtr != nullptr && !setting.enumValues.empty()) return true;
  if (setting.type == SettingType::ENUM && setting.valueGetter && setting.valueSetter) return true;
  if (setting.type == SettingType::VALUE && setting.valuePtr != nullptr && setting.valueRange.step > 0) return true;
  return false;
}

inline void settingChoiceList(const SettingInfo& setting, std::vector<std::string>& labels, int& current) {
  labels.clear();
  current = 0;
  if (setting.type == SettingType::TOGGLE && setting.valuePtr != nullptr) {
    labels.push_back(tr(STR_STATE_OFF));
    labels.push_back(tr(STR_STATE_ON));
    current = SETTINGS.*(setting.valuePtr) ? 1 : 0;
    return;
  }
  if (setting.type == SettingType::ENUM && setting.valuePtr != nullptr) {
    labels.reserve(setting.enumValues.size());
    for (const StrId id : setting.enumValues) {
      labels.emplace_back(I18N.get(id));
    }
    if (!labels.empty()) {
      current = std::clamp<int>(SETTINGS.*(setting.valuePtr), 0, static_cast<int>(labels.size()) - 1);
    }
    return;
  }
  if (setting.type == SettingType::ENUM && setting.valueGetter) {
    if (!setting.enumStringValues.empty()) {
      labels = setting.enumStringValues;
    } else {
      for (const StrId id : setting.enumValues) {
        labels.emplace_back(I18N.get(id));
      }
    }
    if (!labels.empty()) {
      current = std::clamp<int>(setting.valueGetter(), 0, static_cast<int>(labels.size()) - 1);
    }
    return;
  }
  if (setting.type == SettingType::VALUE && setting.valuePtr != nullptr && setting.valueRange.step > 0) {
    const int minValue = setting.valueRange.min;
    const int maxValue = setting.valueRange.max;
    const int step = setting.valueRange.step;
    for (int value = minValue; value <= maxValue; value += step) {
      if (setting.valuePtr == &CrossPointSettings::backlightLevel && value == 0) {
        labels.push_back(tr(STR_STATE_OFF));
      } else {
        labels.push_back(std::to_string(value));
      }
    }
    if (!labels.empty()) {
      const int currentValue = setting.valuePtr == &CrossPointSettings::backlightLevel
                                   ? SETTINGS.appliedBacklightLevel()
                                   : SETTINGS.*(setting.valuePtr);
      current = std::clamp((currentValue - minValue) / step, 0, static_cast<int>(labels.size()) - 1);
    }
  }
}

inline std::string settingCurrentLabel(const SettingInfo& setting) {
  std::vector<std::string> labels;
  int current = 0;
  settingChoiceList(setting, labels, current);
  if (current >= 0 && current < static_cast<int>(labels.size())) {
    return labels[current];
  }
  return "";
}

inline bool applySettingChoice(const SettingInfo& setting, const int index) {
  if (index < 0) return false;
  if (setting.type == SettingType::TOGGLE && setting.valuePtr != nullptr) {
    SETTINGS.*(setting.valuePtr) = index == 1;
    return true;
  }
  if (setting.type == SettingType::ENUM && setting.valuePtr != nullptr && !setting.enumValues.empty()) {
    if (index >= static_cast<int>(setting.enumValues.size())) return false;
    SETTINGS.*(setting.valuePtr) = static_cast<uint8_t>(index);
    return true;
  }
  if (setting.type == SettingType::ENUM && setting.valueSetter) {
    const int count = setting.enumStringValues.empty() ? static_cast<int>(setting.enumValues.size())
                                                       : static_cast<int>(setting.enumStringValues.size());
    if (index >= count) return false;
    setting.valueSetter(static_cast<uint8_t>(index));
    return true;
  }
  if (setting.type == SettingType::VALUE && setting.valuePtr != nullptr && setting.valueRange.step > 0) {
    const int value = setting.valueRange.min + index * setting.valueRange.step;
    if (value > setting.valueRange.max) return false;
    if (setting.valuePtr == &CrossPointSettings::backlightLevel) {
      if (value == 0) {
        SETTINGS.setBacklightEnabled(false);
      } else {
        SETTINGS.rememberBacklightSlider(static_cast<uint8_t>(value));
      }
      return true;
    }
    SETTINGS.*(setting.valuePtr) = static_cast<uint8_t>(value);
    return true;
  }
  return false;
}
