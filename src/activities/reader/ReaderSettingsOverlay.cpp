#include "ReaderSettingsOverlay.h"

#include <Board.h>
#include <GfxRenderer.h>
#include <HalPowerManager.h>
#include <I18n.h>

#include <algorithm>
#include <cstring>
#include <string>

#include "BlePageTurner.h"
#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "SdCardFontGlobals.h"
#include "SettingsList.h"
#include "components/SettingChoices.h"
#include "components/StatusChrome.h"
#include "fontIds.h"

namespace {

constexpr int kCategories = 5;
constexpr int kMaxRows = 5;
constexpr int kCardGap = 12;
constexpr int kRailGap = 10;
constexpr int kPadTop = 14;
constexpr int kTitleGap = 10;
constexpr int kPillH = 36;
constexpr int kPadBottom = 14;
constexpr int kCorner = 16;

const char* kRailLabels[kCategories] = {"Book", "Screen", "Fonts", "Layout", "Render"};

struct Slot {
  StrId id;
  const char* key;
  bool backlight;
};

constexpr Slot kScreen[] = {
    {StrId::STR_READER_DISPLAY_MODE, "readerDisplayMode", false},
    {StrId::STR_ORIENTATION, "orientation", false},
    {StrId::STR_TEXT_AA, "textAntiAliasing", false},
};
constexpr Slot kFonts[] = {
    {StrId::STR_FONT_FAMILY, "fontFamily", false},
    {StrId::STR_FONT_FAMILY, "systemFontFamily", false},
    {StrId::STR_FONT_SIZE, "fontSize", false},
};
constexpr Slot kLayout[] = {
    {StrId::STR_LINE_SPACING, "lineSpacing", false},
    {StrId::STR_SCREEN_MARGIN, "screenMargin", false},
    {StrId::STR_PARA_ALIGNMENT, "paragraphAlignment", false},
    {StrId::STR_EXTRA_SPACING, "extraParagraphSpacing", false},
};
constexpr Slot kRender[] = {
    {StrId::STR_HYPHENATION, "hyphenationEnabled", false},
    {StrId::STR_EMBEDDED_STYLE, "embeddedStyle", false},
    {StrId::STR_IMAGES, "imageRendering", false},
};

bool containsPoint(const Rect& rect, const int x, const int y) {
  return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

int cardHeight(const GfxRenderer& renderer) {
  return kPadTop + renderer.getLineHeight(UI_12_FONT_ID) + kTitleGap + kPillH + kPadBottom;
}

struct ModalLayout {
  Rect card;
  Rect back;
  Rect connect;
  Rect rail[kCategories];
  Rect rows[kMaxRows];
  int dividerX;
};

ModalLayout layoutModal(const GfxRenderer& renderer) {
  ModalLayout layout;
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  const int backH = StatusChrome::statusLine(renderer) + 8;
  const int cardW = pageWidth - 36;
  const int cardX = (pageWidth - cardW) / 2;
  const int chromeH = 14 + backH + 16;
  const int maxCardH = std::max(240, pageHeight - 40);
  int rowH = cardHeight(renderer);
  int gap = kCardGap;
  int stack = kMaxRows * rowH + (kMaxRows - 1) * gap;
  if (chromeH + stack + 16 > maxCardH) {
    gap = 8;
    stack = kMaxRows * rowH + (kMaxRows - 1) * gap;
  }
  if (chromeH + stack + 16 > maxCardH) {
    const int available = maxCardH - chromeH - 16 - (kMaxRows - 1) * gap;
    rowH = std::max(56, available / kMaxRows);
    stack = kMaxRows * rowH + (kMaxRows - 1) * gap;
  }
  const int cardH = chromeH + stack + 16;
  int cardY = 64;
  if (cardY + cardH > pageHeight - 24) {
    cardY = std::max(16, pageHeight - 24 - cardH);
  }
  layout.card = Rect{cardX, cardY, cardW, cardH};
  layout.back = StatusChrome::backButtonRect(renderer, cardX + 14, cardY + 14);
  const char* connectLabel =
      BLE_PAGE_TURNER.connected() ? tr(STR_BLE_REMOTE_CONNECTED) : tr(STR_BLE_CONNECT_TO_REMOTE);
  const int connectTextW = renderer.getTextWidth(UI_12_FONT_ID, connectLabel, EpdFontFamily::BOLD);
  const int connectW = 16 + 14 + 8 + connectTextW + 14;
  layout.connect = Rect{cardX + cardW - 14 - connectW, cardY + 14, connectW, backH};
  const int innerY = layout.back.y + layout.back.height + 16;
  const int railSize = std::max(72, (stack - (kCategories - 1) * kRailGap) / kCategories);
  const int railX = cardX + 14;
  for (int i = 0; i < kCategories; ++i) {
    layout.rail[i] = Rect{railX, innerY + i * (railSize + kRailGap), railSize, railSize};
  }
  layout.dividerX = railX + railSize + 12;
  const int rowX = layout.dividerX + 12;
  const int rowW = std::max(40, cardX + cardW - 14 - rowX);
  for (int i = 0; i < kMaxRows; ++i) {
    layout.rows[i] = Rect{rowX, innerY + i * (rowH + gap), rowW, rowH};
  }
  return layout;
}

void drawPill(GfxRenderer& renderer, const int x, const int y, const int maxWidth, const std::string& text,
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

void drawBookIcon(GfxRenderer& renderer, const int cx, const int cy, const bool ink) {
  renderer.drawRoundedRect(cx - 9, cy - 11, 18, 22, 2, 3, ink);
  renderer.drawLine(cx - 3, cy - 11, cx - 3, cy + 10, 2, ink);
}

void drawScreenIcon(GfxRenderer& renderer, const int cx, const int cy, const bool ink) {
  renderer.drawRoundedRect(cx - 8, cy - 8, 16, 16, 2, 8, ink);
  renderer.drawLine(cx, cy - 13, cx, cy - 9, 2, ink);
  renderer.drawLine(cx, cy + 9, cx, cy + 13, 2, ink);
  renderer.drawLine(cx - 13, cy, cx - 9, cy, 2, ink);
  renderer.drawLine(cx + 9, cy, cx + 13, cy, 2, ink);
}

void drawFontsIcon(GfxRenderer& renderer, const int cx, const int cy, const bool ink) {
  renderer.drawText(UI_12_FONT_ID, cx - 10, cy - renderer.getLineHeight(UI_12_FONT_ID) / 2, "Tt", ink,
                    EpdFontFamily::BOLD);
}

void drawLayoutIcon(GfxRenderer& renderer, const int cx, const int cy, const bool ink) {
  renderer.drawLine(cx, cy - 12, cx, cy - 4, 2, ink);
  renderer.drawLine(cx - 4, cy - 8, cx, cy - 12, 2, ink);
  renderer.drawLine(cx + 4, cy - 8, cx, cy - 12, 2, ink);
  renderer.drawLine(cx, cy + 4, cx, cy + 12, 2, ink);
  renderer.drawLine(cx - 4, cy + 8, cx, cy + 12, 2, ink);
  renderer.drawLine(cx + 4, cy + 8, cx, cy + 12, 2, ink);
  renderer.drawLine(cx + 8, cy - 2, cx + 14, cy - 2, 2, ink);
  renderer.drawLine(cx + 8, cy + 2, cx + 14, cy + 2, 2, ink);
}

void drawRenderIcon(GfxRenderer& renderer, const int cx, const int cy, const bool ink) {
  renderer.drawRoundedRect(cx - 11, cy - 11, 22, 22, 2, 3, ink);
  renderer.drawLine(cx, cy - 11, cx, cy + 10, 2, ink);
  renderer.drawLine(cx - 11, cy, cx + 10, cy, 2, ink);
}

void drawRailIcon(GfxRenderer& renderer, const int category, const Rect& button, const bool ink) {
  const int cx = button.x + button.width / 2;
  const int cy = button.y + button.height / 2 - 10;
  switch (category) {
    case 0:
      drawBookIcon(renderer, cx, cy, ink);
      break;
    case 1:
      drawScreenIcon(renderer, cx, cy, ink);
      break;
    case 2:
      drawFontsIcon(renderer, cx, cy, ink);
      break;
    case 3:
      drawLayoutIcon(renderer, cx, cy, ink);
      break;
    default:
      drawRenderIcon(renderer, cx, cy, ink);
      break;
  }
}

const Slot* slotsFor(const int category, int& count) {
  switch (category) {
    case 1:
      count = static_cast<int>(sizeof(kScreen) / sizeof(kScreen[0]));
      return kScreen;
    case 2:
      count = static_cast<int>(sizeof(kFonts) / sizeof(kFonts[0]));
      return kFonts;
    case 3:
      count = static_cast<int>(sizeof(kLayout) / sizeof(kLayout[0]));
      return kLayout;
    default:
      count = static_cast<int>(sizeof(kRender) / sizeof(kRender[0]));
      return kRender;
  }
}

}  // namespace

const char* ReaderSettingsOverlay::bookActionLabel(const RowKind kind) const {
  switch (kind) {
    case RowKind::Chapter:
      return tr(STR_SELECT_CHAPTER);
    case RowKind::Percent:
      return tr(STR_GO_TO_PERCENT);
    case RowKind::Note:
      return "Save Page to Note";
    case RowKind::Sleep:
      return "Sleep";
    case RowKind::ConnectRemote:
      return tr(STR_BLE_CONNECT_TO_REMOTE);
    case RowKind::Setting:
      break;
  }
  return "";
}

void ReaderSettingsOverlay::prepare() {
  changed_ = false;
  close_ = false;
  command_ = Command::None;
  brightnessOpen_ = false;
  category_ = 0;
  row_ = 0;
  pickerIndex_ = -1;
  picker_.close();
  settings_.clear();
  for (const auto& setting : getSettingsList(&sdFontSystem.registry())) {
    if (setting.category == StrId::STR_CAT_READER || setting.nameId == StrId::STR_BACKLIGHT) {
      settings_.push_back(setting);
    }
  }
  rebuildRows();
}

void ReaderSettingsOverlay::rebuildRows() {
  rows_.clear();
  if (category_ == 0) {
    int backlightIndex = -1;
    for (int index = 0; index < static_cast<int>(settings_.size()); ++index) {
      const SettingInfo& setting = settings_[static_cast<size_t>(index)];
      if (setting.nameId == StrId::STR_BACKLIGHT && setting.key != nullptr &&
          std::strcmp(setting.key, "backlightLevel") == 0) {
        backlightIndex = index;
        break;
      }
    }
    rows_.push_back(Row{backlightIndex, true, RowKind::Setting});
    rows_.push_back(Row{-1, false, RowKind::Chapter});
    rows_.push_back(Row{-1, false, RowKind::Percent});
    rows_.push_back(Row{-1, false, RowKind::Note});
    rows_.push_back(Row{-1, false, RowKind::Sleep});
    if (row_ >= static_cast<int>(rows_.size())) row_ = 0;
    return;
  }

  int count = 0;
  const Slot* slots = slotsFor(category_, count);
  for (int i = 0; i < count && static_cast<int>(rows_.size()) < kMaxRows; ++i) {
    for (int index = 0; index < static_cast<int>(settings_.size()); ++index) {
      const SettingInfo& setting = settings_[static_cast<size_t>(index)];
      if (setting.nameId != slots[i].id) continue;
      if (slots[i].key != nullptr && (setting.key == nullptr || std::strcmp(setting.key, slots[i].key) != 0)) {
        continue;
      }
      rows_.push_back(Row{index, slots[i].backlight});
      break;
    }
  }
  if (row_ >= static_cast<int>(rows_.size())) row_ = 0;
}

bool ReaderSettingsOverlay::consumeClose() {
  if (!close_) return false;
  close_ = false;
  return true;
}

ReaderSettingsOverlay::Command ReaderSettingsOverlay::consumeCommand() {
  const Command command = command_;
  command_ = Command::None;
  return command;
}

const SettingInfo* ReaderSettingsOverlay::settingFor(const Row& row) const {
  if (row.settingIndex < 0 || row.settingIndex >= static_cast<int>(settings_.size())) return nullptr;
  return &settings_[static_cast<size_t>(row.settingIndex)];
}

std::string ReaderSettingsOverlay::valueFor(const Row& row) const {
  if (row.backlight) {
    return std::to_string(static_cast<int>(SETTINGS.appliedBacklightLevel()));
  }
  const SettingInfo* setting = settingFor(row);
  if (setting == nullptr) return "";
  if (setting->type == SettingType::TOGGLE && setting->valuePtr != nullptr) {
    return SETTINGS.*(setting->valuePtr) ? "On" : "Off";
  }
  return settingCurrentLabel(*setting);
}

void ReaderSettingsOverlay::openPicker() {
  if (row_ < 0 || row_ >= static_cast<int>(rows_.size())) return;
  const SettingInfo* setting = settingFor(rows_[static_cast<size_t>(row_)]);
  if (setting == nullptr || !settingUsesChoiceList(*setting)) return;
  std::vector<std::string> labels;
  int current = 0;
  settingChoiceList(*setting, labels, current);
  pickerIndex_ = rows_[static_cast<size_t>(row_)].settingIndex;
  picker_.open(settingLabel(*setting), std::move(labels), current);
}

void ReaderSettingsOverlay::applyPickerChoice(const int index) {
  if (pickerIndex_ < 0 || pickerIndex_ >= static_cast<int>(settings_.size())) {
    picker_.close();
    pickerIndex_ = -1;
    return;
  }
  SettingInfo& setting = settings_[static_cast<size_t>(pickerIndex_)];
  if (applySettingChoice(setting, index)) {
    if (setting.key != nullptr &&
        (std::strcmp(setting.key, "fontFamily") == 0 || std::strcmp(setting.key, "systemFontFamily") == 0)) {
      ensureSdFontLoaded();
    }
    if (setting.valuePtr == &CrossPointSettings::backlightLevel) {
      Board::setBacklightLevel(SETTINGS.appliedBacklightLevel());
    }
    changed_ = setting.nameId != StrId::STR_BACKLIGHT;
    SETTINGS.saveToFile();
  }
  picker_.close();
  pickerIndex_ = -1;
}

void ReaderSettingsOverlay::activateRow() {
  if (row_ < 0 || row_ >= static_cast<int>(rows_.size())) return;
  const Row& row = rows_[static_cast<size_t>(row_)];
  switch (row.kind) {
    case RowKind::Chapter:
      command_ = Command::SelectChapter;
      close_ = true;
      return;
    case RowKind::Percent:
      command_ = Command::GoToPercent;
      close_ = true;
      return;
    case RowKind::Note:
      command_ = Command::SaveNote;
      close_ = true;
      return;
    case RowKind::Sleep:
      command_ = Command::Sleep;
      close_ = true;
      return;
    case RowKind::ConnectRemote:
      command_ = Command::ConnectRemote;
      close_ = true;
      return;
    case RowKind::Setting:
      break;
  }
  if (row.backlight) {
    brightnessOpen_ = true;
    return;
  }
  const SettingInfo* setting = settingFor(row);
  if (setting == nullptr) return;
  if (setting->type == SettingType::TOGGLE && setting->valuePtr != nullptr) {
    SETTINGS.*(setting->valuePtr) = SETTINGS.*(setting->valuePtr) ? 0 : 1;
    changed_ = true;
    SETTINGS.saveToFile();
    return;
  }
  openPicker();
}

bool ReaderSettingsOverlay::loop(MappedInputManager& input) {
  bool dirty = false;
  if (brightnessOpen_) {
    buttonNavigator_.onPressAndContinuous({MappedInputManager::Button::Right}, [this, &dirty] {
      StatusChrome::setBrightnessPoint(SETTINGS.backlightLevel + 1);
      dirty = true;
    });
    buttonNavigator_.onPressAndContinuous({MappedInputManager::Button::Left}, [this, &dirty] {
      StatusChrome::setBrightnessPoint(SETTINGS.backlightLevel - 1);
      dirty = true;
    });
    if (input.wasReleased(MappedInputManager::Button::Back)) {
      brightnessOpen_ = false;
      dirty = true;
    } else if (input.wasReleased(MappedInputManager::Button::Confirm)) {
      StatusChrome::toggleBacklightPower();
      dirty = true;
    }
    return dirty;
  }

  if (picker_.isOpen()) {
    buttonNavigator_.onNext([this, &dirty] {
      picker_.move(1);
      dirty = true;
    });
    buttonNavigator_.onPrevious([this, &dirty] {
      picker_.move(-1);
      dirty = true;
    });
    if (input.wasReleased(MappedInputManager::Button::Confirm)) {
      applyPickerChoice(picker_.confirm());
      dirty = true;
    } else if (input.wasReleased(MappedInputManager::Button::Back)) {
      picker_.close();
      pickerIndex_ = -1;
      dirty = true;
    }
    return dirty;
  }

  const int count = static_cast<int>(rows_.size());
  buttonNavigator_.onNext([this, count, &dirty] {
    if (count > 0) {
      row_ = ButtonNavigator::nextIndex(row_, count);
      dirty = true;
    }
  });
  buttonNavigator_.onPrevious([this, count, &dirty] {
    if (count > 0) {
      row_ = ButtonNavigator::previousIndex(row_, count);
      dirty = true;
    }
  });
  if (input.wasReleased(MappedInputManager::Button::Confirm)) {
    activateRow();
    dirty = true;
  } else if (input.wasReleased(MappedInputManager::Button::Back)) {
    close_ = true;
    dirty = true;
  }
  return dirty;
}

bool ReaderSettingsOverlay::onTap(const GfxRenderer& renderer, const int x, const int y) {
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  if (brightnessOpen_) {
    const StatusChrome::BrightnessModal modal = StatusChrome::brightnessModal(pageWidth, pageHeight);
    if (!StatusChrome::handleBrightnessModalTap(modal, x, y)) brightnessOpen_ = false;
    return true;
  }

  if (picker_.isOpen()) {
    const int hit = picker_.tap(renderer, x, y, 8);
    if (hit == -2) {
      picker_.close();
      pickerIndex_ = -1;
    } else if (hit == -3) {
      picker_.page(-1);
    } else if (hit == -4) {
      picker_.page(1);
    } else if (hit >= 0) {
      applyPickerChoice(hit);
    }
    return true;
  }

  const ModalLayout layout = layoutModal(renderer);
  if (containsPoint(layout.connect, x, y)) {
    command_ = Command::ConnectRemote;
    return true;
  }
  if (containsPoint(layout.back, x, y)) {
    close_ = true;
    return true;
  }
  for (int i = 0; i < kCategories; ++i) {
    if (!containsPoint(layout.rail[i], x, y)) continue;
    category_ = i;
    row_ = 0;
    rebuildRows();
    return true;
  }
  for (int i = 0; i < static_cast<int>(rows_.size()) && i < kMaxRows; ++i) {
    if (!containsPoint(layout.rows[i], x, y)) continue;
    row_ = i;
    activateRow();
    return true;
  }
  if (!containsPoint(layout.card, x, y)) close_ = true;
  return true;
}

void ReaderSettingsOverlay::draw(GfxRenderer& renderer) {
  if (picker_.isOpen()) {
    picker_.draw(renderer, 8);
    return;
  }

  const ModalLayout layout = layoutModal(renderer);
  StatusChrome::drawBlockShadow(renderer, layout.card.x, layout.card.y, layout.card.width, layout.card.height, 20);
  renderer.fillRoundedRect(layout.card.x, layout.card.y, layout.card.width, layout.card.height, 20, Color::White);
  renderer.drawRoundedRect(layout.card.x, layout.card.y, layout.card.width, layout.card.height, 3, 20, true);
  const bool remoteConnected = BLE_PAGE_TURNER.connected();
  const char* connectLabel = remoteConnected ? tr(STR_BLE_REMOTE_CONNECTED) : tr(STR_BLE_CONNECT_TO_REMOTE);
  if (remoteConnected) {
    renderer.fillRoundedRect(layout.connect.x, layout.connect.y, layout.connect.width, layout.connect.height,
                             layout.connect.height / 2, Color::Black);
  } else {
    renderer.fillRoundedRect(layout.connect.x, layout.connect.y, layout.connect.width, layout.connect.height,
                             layout.connect.height / 2, Color::White);
    renderer.drawRoundedRect(layout.connect.x, layout.connect.y, layout.connect.width, layout.connect.height, 2,
                             layout.connect.height / 2, true);
  }
  const int runeX = layout.connect.x + 12;
  const int runeY = layout.connect.y + (layout.connect.height - 16) / 2;
  const int runeMidX = runeX + 6;
  const int runeMidY = runeY + 8;
  const bool runeInk = !remoteConnected;
  renderer.drawLine(runeMidX, runeY, runeMidX, runeY + 16, 2, runeInk);
  renderer.drawLine(runeMidX, runeY, runeX + 11, runeY + 4, 2, runeInk);
  renderer.drawLine(runeX + 11, runeY + 4, runeMidX, runeMidY, 2, runeInk);
  renderer.drawLine(runeMidX, runeMidY, runeX + 11, runeY + 12, 2, runeInk);
  renderer.drawLine(runeX + 11, runeY + 12, runeMidX, runeY + 16, 2, runeInk);
  renderer.drawLine(runeX + 1, runeY + 4, runeMidX, runeMidY, 2, runeInk);
  renderer.drawLine(runeX + 1, runeY + 12, runeMidX, runeMidY, 2, runeInk);
  const int connectTextH = renderer.getLineHeight(UI_12_FONT_ID);
  renderer.drawText(UI_12_FONT_ID, layout.connect.x + 30, layout.connect.y + (layout.connect.height - connectTextH) / 2,
                    connectLabel, runeInk, EpdFontFamily::BOLD);
  StatusChrome::drawBackButton(renderer, layout.back);

  const char* title = tr(STR_CAT_READER);
  const int titleW = renderer.getTextWidth(UI_12_FONT_ID, title, EpdFontFamily::BOLD);
  const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
  const int titleX = layout.card.x + (layout.card.width - titleW) / 2;
  if (titleX > layout.back.x + layout.back.width + 8 && titleX + titleW < layout.connect.x - 8) {
    renderer.drawText(UI_12_FONT_ID, titleX, layout.back.y + (layout.back.height - titleH) / 2, title, true,
                      EpdFontFamily::BOLD);
  }
  const int ruleY = layout.back.y + layout.back.height + 10;
  renderer.drawLine(layout.card.x + 12, ruleY, layout.card.x + layout.card.width - 12, ruleY, 2, true);

  for (int i = 0; i < kCategories; ++i) {
    const Rect& button = layout.rail[i];
    const bool selected = i == category_;
    StatusChrome::drawBlockShadow(renderer, button.x, button.y, button.width, button.height, kCorner);
    if (selected) {
      renderer.fillRoundedRect(button.x, button.y, button.width, button.height, kCorner, Color::Black);
    } else {
      renderer.fillRoundedRect(button.x, button.y, button.width, button.height, kCorner, Color::White);
      renderer.drawRoundedRect(button.x, button.y, button.width, button.height, 2, kCorner, true);
    }
    drawRailIcon(renderer, i, button, !selected);
    int labelFont = UI_10_FONT_ID;
    if (renderer.getTextWidth(UI_12_FONT_ID, kRailLabels[i], EpdFontFamily::BOLD) <= button.width - 8) {
      labelFont = UI_12_FONT_ID;
    }
    const int labelW = renderer.getTextWidth(labelFont, kRailLabels[i], EpdFontFamily::BOLD);
    const int labelH = renderer.getLineHeight(labelFont);
    renderer.drawText(labelFont, button.x + (button.width - labelW) / 2, button.y + button.height - 8 - labelH,
                      kRailLabels[i], !selected, EpdFontFamily::BOLD);
  }

  const int stackBottom = layout.rows[kMaxRows - 1].y + layout.rows[kMaxRows - 1].height;
  renderer.drawLine(layout.dividerX, layout.rows[0].y, layout.dividerX, stackBottom, 2, true);

  for (int i = 0; i < static_cast<int>(rows_.size()) && i < kMaxRows; ++i) {
    const Rect& card = layout.rows[i];
    const Row& row = rows_[static_cast<size_t>(i)];
    const SettingInfo* setting = settingFor(row);
    StatusChrome::drawBlockShadow(renderer, card.x, card.y, card.width, card.height, kCorner);
    renderer.fillRoundedRect(card.x, card.y, card.width, card.height, kCorner, Color::White);
    renderer.drawRoundedRect(card.x, card.y, card.width, card.height, i == row_ ? 3 : 2, kCorner, true);
    const char* label = row.kind == RowKind::Setting ? (setting != nullptr ? settingLabel(*setting) : "")
                                                     : bookActionLabel(row.kind);
    const std::string shown = renderer.truncatedText(UI_12_FONT_ID, label, card.width - 28, EpdFontFamily::BOLD);
    const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
    if (row.kind != RowKind::Setting) {
      renderer.drawText(UI_12_FONT_ID, card.x + 14, card.y + (card.height - titleH) / 2, shown.c_str(), true,
                        EpdFontFamily::BOLD);
      continue;
    }
    renderer.drawText(UI_12_FONT_ID, card.x + 14, card.y + kPadTop, shown.c_str(), true, EpdFontFamily::BOLD);
    const std::string value = valueFor(row);
    const bool filled = !row.backlight && setting != nullptr && setting->type == SettingType::TOGGLE &&
                        setting->valuePtr != nullptr && SETTINGS.*(setting->valuePtr) != 0;
    drawPill(renderer, card.x + 14, card.y + kPadTop + titleH + kTitleGap, card.width - 28, value, filled);
  }

  if (brightnessOpen_) {
    StatusChrome::drawBrightnessModal(renderer, StatusChrome::brightnessModal(renderer.getScreenWidth(),
                                                                              renderer.getScreenHeight()));
  }
}
