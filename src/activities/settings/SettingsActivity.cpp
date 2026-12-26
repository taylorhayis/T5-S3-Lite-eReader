#include "SettingsActivity.h"

#include <Board.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalDisplay.h>
#include <HalPowerManager.h>
#include <I18n.h>
#include <TimeZoneCatalog.h>

#include <algorithm>
#include <string>

#include "BatteryStatusActivity.h"
#include "BleRemoteActivity.h"
#include "BlePageTurner.h"
#include "ButtonRemapActivity.h"
#include "ClearCacheActivity.h"
#include "CrossPointSettings.h"
#include "KOReaderSettingsActivity.h"
#include "LanguageSelectActivity.h"
#include "MappedInputManager.h"
#include "OpdsServerListActivity.h"
#include "OtaUpdateActivity.h"
#include "SdFirmwareUpdateActivity.h"
#include "SettingsList.h"
#include "StatusBarSettingsActivity.h"
#include "TimeSettingsActivity.h"
#include "TimeZoneSelectActivity.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/SettingChoices.h"
#include "components/StatusChrome.h"
#include "fontIds.h"

namespace {

constexpr int kCategoryCount = 5;
constexpr int kMaxRows = 5;
constexpr int kCardGap = 14;
constexpr int kRailGap = 12;
constexpr int kCardPadTop = 18;
constexpr int kTitlePillGap = 12;
constexpr int kPillH = 40;
constexpr int kCardPadBottom = 18;
constexpr int kCorner = 18;

enum class RowKind { Toggle, Sleep, TimeZone, Language, Battery, Clock, Action, BlePageTurner };

struct RowDef {
  StrId label;
  RowKind kind;
  uint8_t CrossPointSettings::* toggle;
  SettingAction action;
  const char* labelText = nullptr;
};

constexpr RowDef kPower[] = {
    {StrId::STR_TIME_TO_SLEEP, RowKind::Sleep, nullptr, SettingAction::None},
    {StrId::STR_BLUETOOTH_PAGE_TURNER, RowKind::BlePageTurner, nullptr, SettingAction::None},
    {StrId::STR_CONFIRM_SHUTDOWN, RowKind::Toggle, &CrossPointSettings::confirmShutdown, SettingAction::None},
    {StrId::STR_RESUME_ON_BOOT, RowKind::Toggle, &CrossPointSettings::resumeReaderOnBoot, SettingAction::None},
    {StrId::STR_BATTERY_STATUS, RowKind::Battery, nullptr, SettingAction::BatteryStatus},
};

constexpr RowDef kDisplay[] = {
    {StrId::STR_HIDE_CLOCK, RowKind::Toggle, &CrossPointSettings::hideClock, SettingAction::None},
    {StrId::STR_FLIP_UI, RowKind::Toggle, &CrossPointSettings::flipUi, SettingAction::None},
    {StrId::STR_CUSTOMISE_STATUS_BAR, RowKind::Action, nullptr, SettingAction::CustomiseStatusBar},
    {StrId::STR_LANGUAGE, RowKind::Language, nullptr, SettingAction::Language},
    {StrId::STR_REMAP_FRONT_BUTTONS, RowKind::Action, nullptr, SettingAction::RemapFrontButtons},
};

constexpr RowDef kLibrary[] = {
    {StrId::STR_SHOW_HIDDEN_FILES, RowKind::Toggle, &CrossPointSettings::showHiddenFiles, SettingAction::None},
    {StrId::STR_AUTO_REMOVE_FINISHED_BOOKS, RowKind::Toggle, &CrossPointSettings::autoRemoveFinishedRecentBooks,
     SettingAction::None},
    {StrId::STR_MOVE_FINISHED_TO_READ, RowKind::Toggle, &CrossPointSettings::moveFinishedToReadFolder,
     SettingAction::None},
};

constexpr RowDef kNetwork[] = {
    {StrId::STR_WIFI_NETWORKS, RowKind::Action, nullptr, SettingAction::Network},
    {StrId::STR_FILE_TRANSFER, RowKind::Action, nullptr, SettingAction::FileTransfer},
    {StrId::STR_KOREADER_SYNC, RowKind::Action, nullptr, SettingAction::KOReaderSync},
    {StrId::STR_OPDS_SERVERS, RowKind::Action, nullptr, SettingAction::OPDSBrowser},
};

constexpr RowDef kSystem[] = {
    {StrId::STR_CLOCK, RowKind::Clock, nullptr, SettingAction::Time, "Time"},
    {StrId::STR_CLEAR_READING_CACHE, RowKind::Action, nullptr, SettingAction::ClearCache},
    {StrId::STR_CHECK_UPDATES, RowKind::Action, nullptr, SettingAction::CheckForUpdates},
    {StrId::STR_SD_FIRMWARE_UPDATE, RowKind::Action, nullptr, SettingAction::SdFirmwareUpdate},
};

const StrId kRailLabels[kCategoryCount] = {StrId::STR_CAT_POWER, StrId::STR_CAT_DISPLAY, StrId::STR_CAT_LIBRARY,
                                          StrId::STR_CAT_NETWORK, StrId::STR_CAT_SYSTEM};

struct RowList {
  const RowDef* rows;
  int count;
};

RowList rowsFor(const int category) {
  switch (category) {
    case 0:
      return {kPower, static_cast<int>(sizeof(kPower) / sizeof(kPower[0]))};
    case 1:
      return {kDisplay, static_cast<int>(sizeof(kDisplay) / sizeof(kDisplay[0]))};
    case 2:
      return {kLibrary, static_cast<int>(sizeof(kLibrary) / sizeof(kLibrary[0]))};
    case 3:
      return {kNetwork, static_cast<int>(sizeof(kNetwork) / sizeof(kNetwork[0]))};
    default:
      return {kSystem, static_cast<int>(sizeof(kSystem) / sizeof(kSystem[0]))};
  }
}

bool containsPoint(const Rect& rect, const int x, const int y) {
  return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

int cardHeight(const GfxRenderer& renderer) {
  return kCardPadTop + renderer.getLineHeight(UI_12_FONT_ID) + kTitlePillGap + kPillH + kCardPadBottom;
}

struct SettingsLayout {
  Rect rail[kCategoryCount];
  Rect cards[kMaxRows];
  int dividerX;
};

SettingsLayout layoutSettings(const GfxRenderer& renderer, const int pageWidth) {
  SettingsLayout layout;
  const int top = StatusChrome::contentTop(renderer);
  const int cardH = cardHeight(renderer);
  const int stack = kMaxRows * cardH + (kMaxRows - 1) * kCardGap;
  const int railSize = std::max(84, (stack - (kCategoryCount - 1) * kRailGap) / kCategoryCount);
  for (int i = 0; i < kCategoryCount; ++i) {
    layout.rail[i] =
        Rect{StatusChrome::kSide, top + i * (railSize + kRailGap), railSize, railSize};
  }
  layout.dividerX = StatusChrome::kSide + railSize + 16;
  const int cardX = layout.dividerX + 16;
  const int cardW = std::max(40, pageWidth - StatusChrome::kSide - cardX);
  for (int i = 0; i < kMaxRows; ++i) {
    layout.cards[i] = Rect{cardX, top + i * (cardH + kCardGap), cardW, cardH};
  }
  return layout;
}

Rect settingsBackButton(const GfxRenderer& renderer) {
  const int line = StatusChrome::statusLine(renderer);
  const int height = line + 8;
  const int y = StatusChrome::kStatusY + (line - height) / 2;
  return StatusChrome::backButtonRect(renderer, StatusChrome::kSide, y);
}

void drawPowerIcon(GfxRenderer& renderer, const int cx, const int cy, const bool ink) {
  renderer.drawLine(cx + 3, cy - 12, cx - 6, cy + 1, 2, ink);
  renderer.drawLine(cx - 6, cy + 1, cx + 2, cy + 1, 2, ink);
  renderer.drawLine(cx + 2, cy + 1, cx - 4, cy + 12, 2, ink);
}

void drawDisplayIcon(GfxRenderer& renderer, const int cx, const int cy, const bool ink) {
  renderer.drawRoundedRect(cx - 11, cy - 11, 22, 22, 2, 11, ink);
  renderer.drawLine(cx, cy - 7, cx, cy + 7, 2, ink);
}

void drawLibraryIcon(GfxRenderer& renderer, const int cx, const int cy, const bool ink) {
  renderer.drawRoundedRect(cx - 9, cy - 11, 18, 22, 2, 3, ink);
  renderer.drawLine(cx - 3, cy - 11, cx - 3, cy + 10, 2, ink);
}

void drawNetworkIcon(GfxRenderer& renderer, const int cx, const int cy, const bool ink) {
  const int originY = cy + 8;
  const Color dot = ink ? Color::Black : Color::White;
  renderer.fillRoundedRect(cx - 2, originY - 3, 5, 5, 2, dot);
  renderer.drawArc(8, cx, originY, -1, -1, 2, ink);
  renderer.drawArc(8, cx, originY, 1, -1, 2, ink);
  renderer.drawArc(14, cx, originY, -1, -1, 2, ink);
  renderer.drawArc(14, cx, originY, 1, -1, 2, ink);
}

void drawSystemIcon(GfxRenderer& renderer, const int cx, const int cy, const bool ink) {
  renderer.drawRoundedRect(cx - 5, cy - 5, 10, 10, 2, 5, ink);
  renderer.drawLine(cx, cy - 13, cx, cy - 7, 2, ink);
  renderer.drawLine(cx, cy + 7, cx, cy + 13, 2, ink);
  renderer.drawLine(cx - 13, cy, cx - 7, cy, 2, ink);
  renderer.drawLine(cx + 7, cy, cx + 13, cy, 2, ink);
  renderer.drawLine(cx - 9, cy - 9, cx - 5, cy - 5, 2, ink);
  renderer.drawLine(cx + 5, cy - 5, cx + 9, cy - 9, 2, ink);
  renderer.drawLine(cx - 9, cy + 9, cx - 5, cy + 5, 2, ink);
  renderer.drawLine(cx + 5, cy + 5, cx + 9, cy + 9, 2, ink);
}

void drawRailIcon(GfxRenderer& renderer, const int category, const int cx, const int cy, const bool ink) {
  switch (category) {
    case 0:
      drawPowerIcon(renderer, cx, cy, ink);
      break;
    case 1:
      drawDisplayIcon(renderer, cx, cy, ink);
      break;
    case 2:
      drawLibraryIcon(renderer, cx, cy, ink);
      break;
    case 3:
      drawNetworkIcon(renderer, cx, cy, ink);
      break;
    default:
      drawSystemIcon(renderer, cx, cy, ink);
      break;
  }
}

std::string rowValue(const RowDef& row, const SettingInfo& sleepSetting) {
  switch (row.kind) {
    case RowKind::Toggle:
      if (row.toggle == nullptr) return tr(STR_STATE_OFF);
      return SETTINGS.*(row.toggle) != 0 ? tr(STR_STATE_ON) : tr(STR_STATE_OFF);
    case RowKind::Sleep: {
      static const char* labels[] = {"1 min", "5 min", "10 min", "15 min", "30 min"};
      const int index = std::clamp<int>(SETTINGS.sleepTimeout, 0, 4);
      return labels[index];
    }
    case RowKind::TimeZone: {
      char name[TimeZoneCatalog::kMaxIdLength];
      TimeZoneCatalog::formatDisplayName(SETTINGS.timeZoneId, name, sizeof(name));
      return name;
    }
    case RowKind::Language:
      return I18N.getLanguageName(I18N.getLanguage());
    case RowKind::Clock: {
      char buf[8];
      if (halClock.formatTime(buf, sizeof(buf))) return buf;
      return "Set";
    }
    case RowKind::Battery: {
      const int percent = std::clamp(static_cast<int>(powerManager.getBatteryPercentage()), 0, 100);
      const char* health = "Low";
      if (percent >= 60) {
        health = "Good";
      } else if (percent >= 30) {
        health = "Fair";
      }
      return std::to_string(percent) + "% · " + health;
    }
    case RowKind::BlePageTurner:
      if (BLE_PAGE_TURNER.connected()) return tr(STR_BLE_REMOTE_CONNECTED);
      if (!BLE_PAGE_TURNER.radioOn()) return tr(STR_STATE_OFF);
      return BLE_PAGE_TURNER.binding().paired() ? BLE_PAGE_TURNER.binding().name.empty()
                                                     ? tr(STR_BLE_CONNECT)
                                                     : BLE_PAGE_TURNER.binding().name
                                               : tr(STR_BLE_NOT_SET);
    case RowKind::Action:
      return "";
  }
  return "";
}

void drawValuePill(GfxRenderer& renderer, const int x, const int y, const int maxWidth, const std::string& text,
                   const bool filled) {
  const std::string shown =
      renderer.truncatedText(UI_12_FONT_ID, text.c_str(), std::max(24, maxWidth - 28), EpdFontFamily::BOLD);
  const int textW = renderer.getTextWidth(UI_12_FONT_ID, shown.c_str(), EpdFontFamily::BOLD);
  const int width = std::min(maxWidth, textW + 28);
  if (filled) {
    renderer.fillRoundedRect(x, y, width, kPillH, kPillH / 2, Color::Black);
  } else {
    renderer.fillRoundedRect(x, y, width, kPillH, kPillH / 2, Color::White);
    renderer.drawRoundedRect(x, y, width, kPillH, 2, kPillH / 2, true);
  }
  const int textH = renderer.getLineHeight(UI_12_FONT_ID);
  renderer.drawText(UI_12_FONT_ID, x + (width - textW) / 2, y + (kPillH - textH) / 2, shown.c_str(), !filled,
                    EpdFontFamily::BOLD);
}

}  // namespace

int SettingsActivity::rowCount() const { return rowsFor(categoryIndex).count; }

void SettingsActivity::changeCategory(const int index) {
  categoryIndex = (index % kCategoryCount + kCategoryCount) % kCategoryCount;
  rowIndex = 0;
  requestUpdate();
}

void SettingsActivity::onEnter() {
  Activity::onEnter();
  categoryIndex = 0;
  rowIndex = 0;
  brightnessOpen = false;
  requestUpdate();
}

void SettingsActivity::onExit() { Activity::onExit(); }

void SettingsActivity::openSleepPicker() {
  std::vector<std::string> labels = {"1 min", "5 min", "10 min", "15 min", "30 min"};
  const int current = std::clamp<int>(SETTINGS.sleepTimeout, 0, static_cast<int>(labels.size()) - 1);
  picker_.open("Time to sleep", std::move(labels), current);
}

void SettingsActivity::applyPickerChoice(const int index) {
  if (index >= 0 && index < CrossPointSettings::SLEEP_TIMEOUT_COUNT) {
    SETTINGS.sleepTimeout = static_cast<uint8_t>(index);
    SETTINGS.saveToFile();
  }
  picker_.close();
}

void SettingsActivity::activateRow() {
  const RowList list = rowsFor(categoryIndex);
  if (rowIndex < 0 || rowIndex >= list.count) return;
  const RowDef& row = list.rows[rowIndex];

  if (row.kind == RowKind::Toggle && row.toggle != nullptr) {
    SETTINGS.*(row.toggle) = SETTINGS.*(row.toggle) ? 0 : 1;
    if (row.toggle == &CrossPointSettings::flipUi) {
      display.setFlipOutput(SETTINGS.flipUi != 0);
    }
    SETTINGS.saveToFile();
    requestUpdate();
    return;
  }
  if (row.kind == RowKind::Sleep) {
    openSleepPicker();
    requestUpdate();
    return;
  }
  auto resultHandler = [this](const ActivityResult&) { SETTINGS.saveToFile(); };
  if (row.kind == RowKind::BlePageTurner) {
    startActivityForResult(std::make_unique<BleRemoteActivity>(renderer, mappedInput), resultHandler);
    return;
  }
  if (row.kind == RowKind::TimeZone) {
    startActivityForResult(std::make_unique<TimeZoneSelectActivity>(renderer, mappedInput), resultHandler);
    return;
  }
  if (row.kind == RowKind::Language) {
    startActivityForResult(std::make_unique<LanguageSelectActivity>(renderer, mappedInput), resultHandler);
    return;
  }
  if (row.kind == RowKind::Clock) {
    startActivityForResult(std::make_unique<TimeSettingsActivity>(renderer, mappedInput), resultHandler);
    return;
  }

  switch (row.action) {
    case SettingAction::Network:
      startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput, false), resultHandler);
      break;
    case SettingAction::FileTransfer:
      activityManager.goToFileTransfer();
      break;
    case SettingAction::KOReaderSync:
      startActivityForResult(std::make_unique<KOReaderSettingsActivity>(renderer, mappedInput), resultHandler);
      break;
    case SettingAction::OPDSBrowser:
      startActivityForResult(std::make_unique<OpdsServerListActivity>(renderer, mappedInput), resultHandler);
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
    case SettingAction::CustomiseStatusBar:
      startActivityForResult(std::make_unique<StatusBarSettingsActivity>(renderer, mappedInput), resultHandler);
      break;
    case SettingAction::RemapFrontButtons:
      startActivityForResult(std::make_unique<ButtonRemapActivity>(renderer, mappedInput), resultHandler);
      break;
    case SettingAction::Time:
    case SettingAction::Language:
    case SettingAction::None:
    case SettingAction::DownloadFonts:
      break;
  }
}

void SettingsActivity::loop() {
  if (brightnessOpen) {
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Right},
                                         [this] { StatusChrome::setBrightnessPoint(SETTINGS.backlightLevel + 1); requestUpdate(); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Left},
                                         [this] { StatusChrome::setBrightnessPoint(SETTINGS.backlightLevel - 1); requestUpdate(); });
    if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      brightnessOpen = false;
      requestUpdate();
    } else if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      StatusChrome::toggleBacklightPower();
      requestUpdate();
    }
    return;
  }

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

  const int count = rowCount();
  buttonNavigator.onNext([this, count] {
    rowIndex = ButtonNavigator::nextIndex(rowIndex, count);
    requestUpdate();
  });
  buttonNavigator.onPrevious([this, count] {
    rowIndex = ButtonNavigator::previousIndex(rowIndex, count);
    requestUpdate();
  });

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    activateRow();
  } else if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    SETTINGS.saveToFile();
    onGoHome();
  }
}

bool SettingsActivity::onTouchTap(const int16_t x, const int16_t y) {
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  if (brightnessOpen) {
    const StatusChrome::BrightnessModal modal = StatusChrome::brightnessModal(pageWidth, pageHeight);
    if (!StatusChrome::handleBrightnessModalTap(modal, x, y)) {
      brightnessOpen = false;
    }
    requestUpdate();
    return true;
  }

  if (picker_.isOpen()) {
    const int hit = picker_.tap(renderer, x, y, 8);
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

  if (Board::capabilities().hasBacklight && containsPoint(StatusChrome::backlightHitRect(renderer, pageWidth), x, y)) {
    brightnessOpen = true;
    requestUpdate();
    return true;
  }

  if (containsPoint(settingsBackButton(renderer), x, y)) {
    SETTINGS.saveToFile();
    onGoHome();
    return true;
  }

  const SettingsLayout layout = layoutSettings(renderer, pageWidth);
  for (int i = 0; i < kCategoryCount; ++i) {
    if (!containsPoint(layout.rail[i], x, y)) continue;
    changeCategory(i);
    return true;
  }

  const int count = rowCount();
  for (int i = 0; i < count; ++i) {
    if (!containsPoint(layout.cards[i], x, y)) continue;
    rowIndex = i;
    activateRow();
    return true;
  }
  return false;
}

void SettingsActivity::render(RenderLock&&) {
  if (picker_.isOpen()) {
    picker_.draw(renderer, 8);
    renderer.displayBuffer();
    return;
  }

  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  const SettingsLayout layout = layoutSettings(renderer, pageWidth);
  const RowList list = rowsFor(categoryIndex);

  renderer.clearScreen();
  StatusChrome::drawBackButton(renderer, settingsBackButton(renderer));
  StatusChrome::drawRightCluster(renderer, pageWidth);
  StatusChrome::drawRule(renderer, pageWidth);
  renderer.drawLine(layout.dividerX, StatusChrome::ruleY(renderer), layout.dividerX, pageHeight, 2, true);

  for (int i = 0; i < kCategoryCount; ++i) {
    const Rect& button = layout.rail[i];
    const bool selected = i == categoryIndex;
    StatusChrome::drawBlockShadow(renderer, button.x, button.y, button.width, button.height, kCorner);
    if (selected) {
      renderer.fillRoundedRect(button.x, button.y, button.width, button.height, kCorner, Color::Black);
    } else {
      renderer.fillRoundedRect(button.x, button.y, button.width, button.height, kCorner, Color::White);
      renderer.drawRoundedRect(button.x, button.y, button.width, button.height, 2, kCorner, true);
    }
    drawRailIcon(renderer, i, button.x + button.width / 2, button.y + button.height / 2 - 12, !selected);
    const char* railLabel = I18N.get(kRailLabels[i]);
    int labelFont = UI_12_FONT_ID;
    if (renderer.getTextWidth(labelFont, railLabel, EpdFontFamily::BOLD) > button.width - 12) {
      labelFont = UI_10_FONT_ID;
    }
    const int labelW = renderer.getTextWidth(labelFont, railLabel, EpdFontFamily::BOLD);
    const int labelH = renderer.getLineHeight(labelFont);
    renderer.drawText(labelFont, button.x + (button.width - labelW) / 2, button.y + button.height - 12 - labelH,
                      railLabel, !selected, EpdFontFamily::BOLD);
  }

  for (int i = 0; i < list.count && i < kMaxRows; ++i) {
    const Rect& card = layout.cards[i];
    const RowDef& row = list.rows[i];
    const bool focused = i == rowIndex;
    StatusChrome::drawBlockShadow(renderer, card.x, card.y, card.width, card.height, kCorner);
    renderer.fillRoundedRect(card.x, card.y, card.width, card.height, kCorner, Color::White);
    renderer.drawRoundedRect(card.x, card.y, card.width, card.height, focused ? 3 : 2, kCorner, true);

    const std::string value = rowValue(row, sleepSetting);
    const char* title = row.labelText != nullptr ? row.labelText : I18N.get(row.label);
    const std::string shown = renderer.truncatedText(UI_12_FONT_ID, title, card.width - 36, EpdFontFamily::BOLD);
    const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
    if (value.empty()) {
      renderer.drawText(UI_12_FONT_ID, card.x + 18, card.y + (card.height - titleH) / 2, shown.c_str(), true,
                        EpdFontFamily::BOLD);
    } else {
      renderer.drawText(UI_12_FONT_ID, card.x + 18, card.y + kCardPadTop, shown.c_str(), true, EpdFontFamily::BOLD);
      drawValuePill(renderer, card.x + 18, card.y + kCardPadTop + titleH + kTitlePillGap, card.width - 36, value,
                    row.kind == RowKind::Toggle && row.toggle != nullptr && SETTINGS.*(row.toggle) != 0);
    }
  }

  if (brightnessOpen) {
    StatusChrome::drawBrightnessModal(renderer, StatusChrome::brightnessModal(pageWidth, pageHeight));
  }
  renderer.displayBuffer();
}
