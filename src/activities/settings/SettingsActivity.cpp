#include "SettingsActivity.h"

#include <Board.h>

#include <cstring>
#include <GfxRenderer.h>
#include <TimeZoneCatalog.h>

#include "BatteryStatusActivity.h"
#include "ButtonRemapActivity.h"
#include "ClearCacheActivity.h"
#include "CrossPointSettings.h"
#include "FontDownloadActivity.h"
#include "FontSelectionActivity.h"
#include "KOReaderSettingsActivity.h"
#include "LanguageSelectActivity.h"
#include "MappedInputManager.h"
#include "OpdsServerListActivity.h"
#include "OtaUpdateActivity.h"
#include "SdCardFontGlobals.h"
#include "SdFirmwareUpdateActivity.h"
#include "SettingsList.h"
#include "StatusBarSettingsActivity.h"
#include "TimeZoneSelectActivity.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/OptionSheet.h"
#include "components/SettingChoices.h"
#include "components/UITheme.h"
#include "fontIds.h"

const StrId SettingsActivity::categoryNames[categoryCount] = {StrId::STR_CAT_DISPLAY, StrId::STR_CAT_READER,
                                                              StrId::STR_CAT_CONTROLS, StrId::STR_CAT_SYSTEM};

void SettingsActivity::rebuildSettingsLists() {
  displaySettings.clear();
  readerSettings.clear();
  controlsSettings.clear();
  systemSettings.clear();

  sdFontSystem.refreshIfDirty();

  for (const auto& setting : getSettingsList(&sdFontSystem.registry())) {
    if (setting.category == StrId::STR_NONE_OPT) continue;
    if (setting.category == StrId::STR_CAT_DISPLAY) {
      displaySettings.push_back(setting);
    } else if (setting.category == StrId::STR_CAT_READER) {
      readerSettings.push_back(setting);
    } else if (setting.category == StrId::STR_CAT_CONTROLS) {
      controlsSettings.push_back(setting);
    } else if (setting.category == StrId::STR_CAT_SYSTEM) {
      systemSettings.push_back(setting);
    }
    // Web-only categories (KOReader Sync, OPDS Browser) are skipped for device UI
  }

  // Append device-only ACTION items
  controlsSettings.insert(controlsSettings.begin(),
                          SettingInfo::Action(StrId::STR_REMAP_FRONT_BUTTONS, SettingAction::RemapFrontButtons));
  systemSettings.push_back(SettingInfo::Action(StrId::STR_WIFI_NETWORKS, SettingAction::Network));
  systemSettings.push_back(SettingInfo::Action(StrId::STR_BATTERY_STATUS, SettingAction::BatteryStatus));
  systemSettings.push_back(SettingInfo::Action(StrId::STR_KOREADER_SYNC, SettingAction::KOReaderSync));
  systemSettings.push_back(SettingInfo::Action(StrId::STR_OPDS_SERVERS, SettingAction::OPDSBrowser));
  systemSettings.push_back(SettingInfo::Action(StrId::STR_CLEAR_READING_CACHE, SettingAction::ClearCache));
  systemSettings.push_back(SettingInfo::Action(StrId::STR_CHECK_UPDATES, SettingAction::CheckForUpdates));
  systemSettings.push_back(SettingInfo::Action(StrId::STR_SD_FIRMWARE_UPDATE, SettingAction::SdFirmwareUpdate));
  systemSettings.push_back(SettingInfo::Action(StrId::STR_LANGUAGE, SettingAction::Language));
  if (!readerSettings.empty()) {
    readerSettings.insert(readerSettings.begin() + 1,
                          SettingInfo::Action(StrId::STR_MANAGE_FONTS, SettingAction::DownloadFonts));
  } else {
    readerSettings.push_back(SettingInfo::Action(StrId::STR_MANAGE_FONTS, SettingAction::DownloadFonts));
  }
  readerSettings.push_back(SettingInfo::Action(StrId::STR_CUSTOMISE_STATUS_BAR, SettingAction::CustomiseStatusBar));

  switch (selectedCategoryIndex) {
    case 0:
      currentSettings = &displaySettings;
      break;
    case 1:
      currentSettings = &readerSettings;
      break;
    case 2:
      currentSettings = &controlsSettings;
      break;
    case 3:
    default:
      currentSettings = &systemSettings;
      break;
  }
  settingsCount = static_cast<int>(currentSettings->size());
}

void SettingsActivity::onEnter() {
  Activity::onEnter();

  // Reset selection to first category
  selectedCategoryIndex = 0;
  selectedSettingIndex = 1;

  rebuildSettingsLists();

  // Trigger first update
  requestUpdate();
}

void SettingsActivity::onExit() {
  Activity::onExit();

  UITheme::getInstance().reload();  // Re-apply theme in case it was changed
}

int SettingsActivity::listTop() const {
  return 64 + 56 + 10;
}

int SettingsActivity::listBottom() const {
  return renderer.getScreenHeight() - UITheme::getInstance().getMetrics().buttonHintsHeight - 8;
}

void SettingsActivity::openSettingPicker() {
  const int index = selectedSettingIndex - 1;
  if (currentSettings == nullptr || index < 0 || index >= settingsCount) return;
  const auto& setting = (*currentSettings)[index];
  if (!settingUsesChoiceList(setting)) return;
  std::vector<std::string> labels;
  int current = 0;
  settingChoiceList(setting, labels, current);
  picker_.open(settingLabel(setting), std::move(labels), current);
}

void SettingsActivity::finishSettingChange(const SettingInfo& setting) {
  if (setting.valuePtr == &CrossPointSettings::backlightLevel) {
    Board::setBacklightLevel(SETTINGS.backlightLevel);
  } else if (setting.valuePtr == &CrossPointSettings::flipUi) {
    display.setFlipOutput(SETTINGS.flipUi != 0);
  }
  if (setting.key != nullptr &&
      (strcmp(setting.key, "fontFamily") == 0 || strcmp(setting.key, "systemFontFamily") == 0)) {
    ensureSdFontLoaded();
  }
  SETTINGS.saveToFile();
}

void SettingsActivity::applyPickerChoice(const int index) {
  const int settingIndex = selectedSettingIndex - 1;
  if (currentSettings == nullptr || settingIndex < 0 || settingIndex >= settingsCount) {
    picker_.close();
    return;
  }
  auto& setting = (*currentSettings)[settingIndex];
  if (applySettingChoice(setting, index)) {
    finishSettingChange(setting);
  }
  picker_.close();
}

void SettingsActivity::loop() {
  if (picker_.isOpen()) {
    buttonNavigator.onNext([this] {
      picker_.move(1);
      requestUpdate();
    });
    buttonNavigator.onPrevious([this] {
      picker_.move(-1);
      requestUpdate();
    });
    if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
      applyPickerChoice(picker_.confirm());
      requestUpdate();
    } else if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
      picker_.close();
      requestUpdate();
    }
    return;
  }

  bool hasChangedCategory = false;

  // Handle actions with early return
  if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
    if (selectedSettingIndex == 0) {
      selectedCategoryIndex = (selectedCategoryIndex < categoryCount - 1) ? (selectedCategoryIndex + 1) : 0;
      hasChangedCategory = true;
      requestUpdate();
    } else {
      toggleCurrentSetting();
      requestUpdate();
      return;
    }
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
    if (selectedSettingIndex > 0) {
      selectedSettingIndex = 0;
      requestUpdate();
    } else {
      SETTINGS.saveToFile();
      onGoHome();
    }
    return;
  }

  // Handle navigation
  buttonNavigator.onNextRelease([this] {
    selectedSettingIndex = ButtonNavigator::nextIndex(selectedSettingIndex, settingsCount + 1);
    requestUpdate();
  });

  buttonNavigator.onPreviousRelease([this] {
    selectedSettingIndex = ButtonNavigator::previousIndex(selectedSettingIndex, settingsCount + 1);
    requestUpdate();
  });

  buttonNavigator.onNextContinuous([this, &hasChangedCategory] {
    hasChangedCategory = true;
    selectedCategoryIndex = ButtonNavigator::nextIndex(selectedCategoryIndex, categoryCount);
    requestUpdate();
  });

  buttonNavigator.onPreviousContinuous([this, &hasChangedCategory] {
    hasChangedCategory = true;
    selectedCategoryIndex = ButtonNavigator::previousIndex(selectedCategoryIndex, categoryCount);
    requestUpdate();
  });

  if (hasChangedCategory) {
    selectedSettingIndex = (selectedSettingIndex == 0) ? 0 : 1;
    switch (selectedCategoryIndex) {
      case 0:
        currentSettings = &displaySettings;
        break;
      case 1:
        currentSettings = &readerSettings;
        break;
      case 2:
        currentSettings = &controlsSettings;
        break;
      case 3:
        currentSettings = &systemSettings;
        break;
    }
    settingsCount = static_cast<int>(currentSettings->size());
  }
}

void SettingsActivity::toggleCurrentSetting() {
  int selectedSetting = selectedSettingIndex - 1;
  if (selectedSetting < 0 || selectedSetting >= settingsCount) {
    return;
  }

  const auto& setting = (*currentSettings)[selectedSetting];

  if (settingUsesChoiceList(setting)) {
    openSettingPicker();
    return;
  }
  if (setting.type == SettingType::TIMEZONE) {
    startActivityForResult(std::make_unique<TimeZoneSelectActivity>(renderer, mappedInput),
                           [this](const ActivityResult&) { SETTINGS.saveToFile(); });
    return;
  } else if (setting.type == SettingType::ACTION) {
    auto resultHandler = [this](const ActivityResult&) { SETTINGS.saveToFile(); };

    switch (setting.action) {
      case SettingAction::RemapFrontButtons:
        startActivityForResult(std::make_unique<ButtonRemapActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::CustomiseStatusBar:
        startActivityForResult(std::make_unique<StatusBarSettingsActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::KOReaderSync:
        startActivityForResult(std::make_unique<KOReaderSettingsActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::OPDSBrowser:
        startActivityForResult(std::make_unique<OpdsServerListActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::Network:
        startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput, false), resultHandler);
        break;
      case SettingAction::BatteryStatus:
        startActivityForResult(std::make_unique<BatteryStatusActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::ClearCache:
        startActivityForResult(std::make_unique<ClearCacheActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::CheckForUpdates:
        startActivityForResult(std::make_unique<OtaUpdateActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::SdFirmwareUpdate:
        startActivityForResult(std::make_unique<SdFirmwareUpdateActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::DownloadFonts:
        startActivityForResult(std::make_unique<FontDownloadActivity>(renderer, mappedInput),
                               [this](const ActivityResult&) {
                                 SETTINGS.saveToFile();
                                 rebuildSettingsLists();
                               });
        break;
      case SettingAction::Language:
        startActivityForResult(std::make_unique<LanguageSelectActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::None:
        // Do nothing
        break;
    }
    return;  // Results will be handled in the result handler, so we can return early here
  }
}

bool SettingsActivity::onTouchTap(int16_t x, int16_t y) {
  const auto pageWidth = renderer.getScreenWidth();
  const int hintHeight = UITheme::getInstance().getMetrics().buttonHintsHeight;
  if (picker_.isOpen()) {
    const int hit = picker_.tap(renderer, x, y, hintHeight + 8);
    if (hit == -2) {
      picker_.close();
    } else if (hit == -3) {
      picker_.page(-1);
    } else if (hit == -4) {
      picker_.page(1);
    } else if (hit >= 0) {
      applyPickerChoice(hit);
    }
    requestUpdate();
    return true;
  }

  constexpr int tabTop = 64;
  constexpr int tabHeight = 56;
  if (y >= tabTop && y < tabTop + tabHeight) {
    const int tappedCategory = std::clamp((x * categoryCount) / std::max(1, pageWidth), 0, categoryCount - 1);
    selectedCategoryIndex = tappedCategory;
    switch (selectedCategoryIndex) {
      case 0:
        currentSettings = &displaySettings;
        break;
      case 1:
        currentSettings = &readerSettings;
        break;
      case 2:
        currentSettings = &controlsSettings;
        break;
      default:
        currentSettings = &systemSettings;
        break;
    }
    settingsCount = static_cast<int>(currentSettings->size());
    selectedSettingIndex = 1;
    requestUpdate();
    return true;
  }

  const int listIndex = std::max(0, selectedSettingIndex - 1);
  const BigPage page = layoutBigPage(listTop(), listBottom(), settingsCount, listIndex);
  const PagerHit pager = pagerHitTest(renderer, page, x, y);
  if (pager == PagerHit::Up || pager == PagerHit::Down) {
    selectedSettingIndex = shiftBigPage(listIndex, settingsCount, pager == PagerHit::Up ? -1 : 1) + 1;
    requestUpdate();
    return true;
  }
  const int hit = bigButtonHit(renderer, page, x, y);
  if (hit < 0) return true;
  selectedSettingIndex = hit + 1;
  toggleCurrentSetting();
  requestUpdate();
  return true;
}

void SettingsActivity::render(RenderLock&&) {
  const int hintHeight = UITheme::getInstance().getMetrics().buttonHintsHeight;
  if (picker_.isOpen()) {
    picker_.draw(renderer, hintHeight + 8);
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    renderer.displayBuffer(HalDisplay::BALANCED_REFRESH);
    return;
  }

  renderer.clearScreen();
  const auto pageWidth = renderer.getScreenWidth();

  const std::string heading = tr(STR_SETTINGS_TITLE);
  renderer.drawText(NOTOSANS_18_FONT_ID, 16, 16, heading.c_str(), true, EpdFontFamily::BOLD);

  constexpr int tabTop = 64;
  constexpr int tabHeight = 52;
  const int tabWidth = pageWidth / categoryCount;
  for (int i = 0; i < categoryCount; ++i) {
    const bool active = i == selectedCategoryIndex;
    const int tabX = i * tabWidth;
    if (active) {
      renderer.fillRect(tabX + 8, tabTop + tabHeight - 4, tabWidth - 16, 4, true);
    }
    const char* label = I18N.get(categoryNames[i]);
    const std::string shown = renderer.truncatedText(NOTOSANS_14_FONT_ID, label, tabWidth - 12, EpdFontFamily::BOLD);
    const int textWidth = renderer.getTextWidth(NOTOSANS_14_FONT_ID, shown.c_str(), EpdFontFamily::BOLD);
    renderer.drawText(NOTOSANS_14_FONT_ID, tabX + (tabWidth - textWidth) / 2, tabTop + 8, shown.c_str(), true,
                      EpdFontFamily::BOLD);
  }

  const auto& settings = *currentSettings;
  const int listIndex = std::max(0, selectedSettingIndex - 1);
  const BigPage page = layoutBigPage(listTop(), listBottom(), settingsCount, listIndex);
  for (int row = 0; row < page.pageItems; ++row) {
    const int index = page.pageStart + row;
    const auto& setting = settings[index];
    std::string value = settingCurrentLabel(setting);
    if (value.empty() && setting.type == SettingType::TIMEZONE) {
      char name[TimeZoneCatalog::kMaxIdLength];
      TimeZoneCatalog::formatDisplayName(SETTINGS.timeZoneId, name, sizeof(name));
      value = name;
    }
    const bool selected = selectedSettingIndex == index + 1;
    drawBigButton(renderer, bigButtonRect(page, pageWidth, row), settingLabel(setting), value, selected);
  }
  drawPager(renderer, page);

  const auto confirmLabel = (selectedSettingIndex == 0)
                                ? I18N.get(categoryNames[(selectedCategoryIndex + 1) % categoryCount])
                                : tr(STR_SELECT);
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), confirmLabel, tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer(HalDisplay::BALANCED_REFRESH);
}
