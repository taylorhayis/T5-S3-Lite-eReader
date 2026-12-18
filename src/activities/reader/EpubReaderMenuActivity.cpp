#include "EpubReaderMenuActivity.h"

#include <Board.h>
#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstring>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "SdCardFontGlobals.h"
#include "components/SettingChoices.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {
constexpr int kHeaderHeight = 108;
constexpr int kTabHeight = 60;

Rect closeButtonRect(const int screenWidth) {
  return Rect{screenWidth - 12 - 52, 8, 52, 44};
}

void drawCloseButton(const GfxRenderer& renderer, const Rect rect) {
  constexpr int radius = 12;
  renderer.fillRoundedRect(rect.x, rect.y, rect.width, rect.height, radius, Color::White);
  renderer.drawRoundedRect(rect.x, rect.y, rect.width, rect.height, 3, radius, true);

  constexpr int fontId = UI_12_FONT_ID;
  constexpr auto style = EpdFontFamily::BOLD;
  const char* label = "X";
  const int textWidth = renderer.getTextWidth(fontId, label, style);
  const int lineHeight = renderer.getLineHeight(fontId);
  const int textX = rect.x + std::max(0, (rect.width - textWidth) / 2);
  const int textY = rect.y + std::max(0, (rect.height - lineHeight) / 2);
  renderer.drawText(fontId, textX, textY, label, true, style);
}

std::string readerSettingValue(const SettingInfo& setting) {
  if (setting.type == SettingType::TOGGLE && setting.valuePtr != nullptr) {
    return SETTINGS.*(setting.valuePtr) ? tr(STR_STATE_ON) : tr(STR_STATE_OFF);
  }
  if (setting.type == SettingType::ENUM && setting.valuePtr != nullptr) {
    const uint8_t value = SETTINGS.*(setting.valuePtr);
    if (value < setting.enumValues.size()) {
      return I18N.get(setting.enumValues[value]);
    }
  }
  if (setting.type == SettingType::ENUM && setting.valueGetter) {
    const uint8_t value = setting.valueGetter();
    if (!setting.enumStringValues.empty() && value < setting.enumStringValues.size()) {
      return setting.enumStringValues[value];
    }
    if (value < setting.enumValues.size()) {
      return I18N.get(setting.enumValues[value]);
    }
  }
  if (setting.type == SettingType::VALUE && setting.valuePtr != nullptr) {
    return std::to_string(SETTINGS.*(setting.valuePtr));
  }
  return "";
}
}  // namespace

EpubReaderMenuActivity::EpubReaderMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                               const std::string& title, const int currentPage, const int totalPages,
                                               const int bookProgressPercent, const uint8_t currentOrientation,
                                               const bool hasFootnotes, const bool hasBookmarks)
    : Activity("EpubReaderMenu", renderer, mappedInput),
      menuItems(buildMenuItems(hasFootnotes, hasBookmarks)),
      title(title),
      pendingOrientation(currentOrientation),
      currentPage(currentPage),
      totalPages(totalPages),
      bookProgressPercent(bookProgressPercent) {}

std::vector<EpubReaderMenuActivity::MenuItem> EpubReaderMenuActivity::buildMenuItems(bool hasFootnotes,
                                                                                     bool hasBookmarks) {
  std::vector<MenuItem> items;
  items.reserve(13);
  items.push_back({MenuAction::BACKLIGHT, StrId::STR_BACKLIGHT});
  items.push_back({MenuAction::SELECT_CHAPTER, StrId::STR_SELECT_CHAPTER});
  if (hasFootnotes) {
    items.push_back({MenuAction::FOOTNOTES, StrId::STR_FOOTNOTES});
  }
  if (hasBookmarks) {
    items.push_back({MenuAction::BOOKMARKS, StrId::STR_BOOKMARKS});
  }
  items.push_back({MenuAction::TOGGLE_BOOKMARK, StrId::STR_TOGGLE_BOOKMARK});
  items.push_back({MenuAction::ROTATE_SCREEN, StrId::STR_ORIENTATION});
  items.push_back({MenuAction::AUTO_PAGE_TURN, StrId::STR_AUTO_TURN_PAGES_PER_MIN});
  items.push_back({MenuAction::GO_TO_PERCENT, StrId::STR_GO_TO_PERCENT});
  items.push_back({MenuAction::SCREENSHOT, StrId::STR_SCREENSHOT_BUTTON});
  items.push_back({MenuAction::DISPLAY_QR, StrId::STR_DISPLAY_QR});
  items.push_back({MenuAction::GO_HOME, StrId::STR_GO_HOME_BUTTON});
  items.push_back({MenuAction::SYNC, StrId::STR_SYNC_PROGRESS});
  items.push_back({MenuAction::DELETE_CACHE, StrId::STR_DELETE_CACHE});
  return items;
}

int EpubReaderMenuActivity::listTop() const { return kHeaderHeight + kTabHeight + 8; }

int EpubReaderMenuActivity::listBottom() const {
  return renderer.getScreenHeight() - UITheme::getInstance().getMetrics().buttonHintsHeight - 8;
}

int EpubReaderMenuActivity::itemCount() const {
  return tabIndex == 0 ? static_cast<int>(menuItems.size()) : static_cast<int>(readerSettings.size());
}

std::string EpubReaderMenuActivity::settingValue(const SettingInfo& setting) const { return readerSettingValue(setting); }

void EpubReaderMenuActivity::onEnter() {
  Activity::onEnter();
  const auto settings = getSettingsList(&sdFontSystem.registry());
  readerSettings.clear();
  SettingInfo backlight;
  bool hasBacklight = false;
  for (const auto& setting : settings) {
    if (setting.nameId == StrId::STR_BACKLIGHT) {
      backlight = setting;
      hasBacklight = true;
    }
    if (setting.category == StrId::STR_CAT_READER) {
      readerSettings.push_back(setting);
    }
  }
  if (hasBacklight) {
    readerSettings.insert(readerSettings.begin(), backlight);
  }
  requestUpdate();
}

void EpubReaderMenuActivity::onExit() { Activity::onExit(); }

void EpubReaderMenuActivity::closeMenu(const bool cancelled) {
  ActivityResult result;
  result.isCancelled = cancelled;
  result.data = MenuResult{-1, pendingOrientation, selectedPageTurnOption, settingsChanged};
  setResult(std::move(result));
  finish();
}

void EpubReaderMenuActivity::loop() {
  const int hintHeight = UITheme::getInstance().getMetrics().buttonHintsHeight;
  if (picker_.isOpen()) {
    buttonNavigator.onNext([this] {
      picker_.move(1);
      requestUpdate();
    });
    buttonNavigator.onPrevious([this] {
      picker_.move(-1);
      requestUpdate();
    });
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      applyPickerChoice(picker_.confirm());
    } else if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      picker_.close();
      pickerTarget = PickerTarget::None;
      requestUpdate();
    }
    (void)hintHeight;
    return;
  }

  buttonNavigator.onNext([this] {
    const int count = itemCount();
    if (count <= 0) {
      return;
    }
    selectedIndex = ButtonNavigator::nextIndex(selectedIndex, count);
    requestUpdate();
  });

  buttonNavigator.onPrevious([this] {
    if (selectedIndex == 0) {
      tabIndex = tabIndex == 0 ? 1 : 0;
      selectedIndex = 0;
    } else {
      selectedIndex = ButtonNavigator::previousIndex(selectedIndex, itemCount());
    }
    requestUpdate();
  });

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    if (tabIndex == 0 && selectedIndex >= 0 && selectedIndex < static_cast<int>(menuItems.size())) {
      const auto action = menuItems[selectedIndex].action;
      if (action == MenuAction::ROTATE_SCREEN || action == MenuAction::AUTO_PAGE_TURN ||
          action == MenuAction::BACKLIGHT) {
        openPickerForSelection();
      } else {
        confirmBookSelection();
      }
    } else {
      openPickerForSelection();
    }
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    closeMenu(true);
  }
}

bool EpubReaderMenuActivity::onTouchTap(const int16_t x, const int16_t y) {
  const int hintHeight = UITheme::getInstance().getMetrics().buttonHintsHeight;
  if (picker_.isOpen()) {
    const int hit = picker_.tap(renderer, x, y, hintHeight + 8);
    if (hit == -2) {
      picker_.close();
      pickerTarget = PickerTarget::None;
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

  const Rect closeRect = closeButtonRect(renderer.getScreenWidth());
  if (x >= closeRect.x && x < closeRect.x + closeRect.width && y >= closeRect.y && y < closeRect.y + closeRect.height) {
    closeMenu(true);
    return true;
  }

  if (y >= kHeaderHeight && y < kHeaderHeight + kTabHeight) {
    const int nextTab = x < renderer.getScreenWidth() / 2 ? 0 : 1;
    if (nextTab != tabIndex) {
      tabIndex = nextTab;
      selectedIndex = 0;
      requestUpdate();
    }
    return true;
  }

  const BigPage page = layoutBigPage(listTop(), listBottom(), itemCount(), selectedIndex);
  const PagerHit pager = pagerHitTest(renderer, page, x, y);
  if (pager == PagerHit::Up || pager == PagerHit::Down) {
    selectedIndex = shiftBigPage(selectedIndex, itemCount(), pager == PagerHit::Up ? -1 : 1);
    requestUpdate();
    return true;
  }
  const int hit = bigButtonHit(renderer, page, x, y);
  if (hit < 0) return true;
  selectedIndex = hit;
  if (tabIndex == 0) {
    const auto action = menuItems[selectedIndex].action;
    if (action == MenuAction::ROTATE_SCREEN || action == MenuAction::AUTO_PAGE_TURN ||
        action == MenuAction::BACKLIGHT) {
      openPickerForSelection();
    } else {
      confirmBookSelection();
    }
  } else {
    openPickerForSelection();
  }
  return true;
}

void EpubReaderMenuActivity::confirmBookSelection() {
  if (selectedIndex < 0 || selectedIndex >= static_cast<int>(menuItems.size())) {
    return;
  }
  const auto selectedAction = menuItems[selectedIndex].action;
  if (selectedAction == MenuAction::ROTATE_SCREEN) {
    pendingOrientation = (pendingOrientation + 1) % orientationLabels.size();
    requestUpdate();
    return;
  }

  if (selectedAction == MenuAction::AUTO_PAGE_TURN) {
    selectedPageTurnOption = (selectedPageTurnOption + 1) % pageTurnLabels.size();
    requestUpdate();
    return;
  }

  setResult(MenuResult{static_cast<int>(selectedAction), pendingOrientation, selectedPageTurnOption, settingsChanged});
  finish();
}

void EpubReaderMenuActivity::openPickerForSelection() {
  if (tabIndex == 0) {
    if (selectedIndex < 0 || selectedIndex >= static_cast<int>(menuItems.size())) return;
    const auto action = menuItems[selectedIndex].action;
    if (action == MenuAction::ROTATE_SCREEN) {
      std::vector<std::string> labels;
      for (const StrId id : orientationLabels) labels.emplace_back(I18N.get(id));
      pickerTarget = PickerTarget::Orientation;
      picker_.open(I18N.get(StrId::STR_ORIENTATION), std::move(labels), pendingOrientation);
      requestUpdate();
    } else if (action == MenuAction::AUTO_PAGE_TURN) {
      std::vector<std::string> labels(pageTurnLabels.begin(), pageTurnLabels.end());
      pickerTarget = PickerTarget::PageTurn;
      picker_.open(I18N.get(StrId::STR_AUTO_TURN_PAGES_PER_MIN), std::move(labels), selectedPageTurnOption);
      requestUpdate();
    } else if (action == MenuAction::BACKLIGHT) {
      std::vector<std::string> labels;
      labels.reserve(11);
      labels.emplace_back(tr(STR_STATE_OFF));
      for (int level = 10; level <= 100; level += 10) labels.push_back(std::to_string(level));
      pickerTarget = PickerTarget::Backlight;
      picker_.open(I18N.get(StrId::STR_BACKLIGHT), std::move(labels),
                   std::min(10, SETTINGS.appliedBacklightLevel() / 10));
      requestUpdate();
    }
    return;
  }

  if (selectedIndex < 0 || selectedIndex >= static_cast<int>(readerSettings.size())) return;
  auto& setting = readerSettings[selectedIndex];
  if (!settingUsesChoiceList(setting)) return;
  std::vector<std::string> labels;
  int current = 0;
  settingChoiceList(setting, labels, current);
  pickerTarget = PickerTarget::Setting;
  picker_.open(settingLabel(setting), std::move(labels), current);
  requestUpdate();
}

void EpubReaderMenuActivity::applyPickerChoice(const int index) {
  if (pickerTarget == PickerTarget::Orientation) {
    if (index >= 0 && index < static_cast<int>(orientationLabels.size())) {
      pendingOrientation = static_cast<uint8_t>(index);
    }
  } else if (pickerTarget == PickerTarget::PageTurn) {
    if (index >= 0 && index < static_cast<int>(pageTurnLabels.size())) {
      selectedPageTurnOption = static_cast<uint8_t>(index);
    }
  } else if (pickerTarget == PickerTarget::Setting && selectedIndex >= 0 &&
             selectedIndex < static_cast<int>(readerSettings.size())) {
    auto& setting = readerSettings[selectedIndex];
    if (applySettingChoice(setting, index)) {
      if (setting.valuePtr == &CrossPointSettings::orientation) {
        pendingOrientation = SETTINGS.orientation;
      }
      if (setting.valuePtr == &CrossPointSettings::backlightLevel) {
        Board::setBacklightLevel(SETTINGS.appliedBacklightLevel());
      } else {
        settingsChanged = true;
      }
      if (setting.key != nullptr &&
          (strcmp(setting.key, "fontFamily") == 0 || strcmp(setting.key, "systemFontFamily") == 0)) {
        ensureSdFontLoaded();
      }
      SETTINGS.saveToFile();
    }
  } else if (pickerTarget == PickerTarget::Backlight) {
    if (index >= 0 && index <= 10) {
      if (index == 0) {
        SETTINGS.setBacklightEnabled(false);
      } else {
        SETTINGS.rememberBacklightSlider(static_cast<uint8_t>(index * 10));
      }
      Board::setBacklightLevel(SETTINGS.appliedBacklightLevel());
      SETTINGS.saveToFile();
    }
  }
  picker_.close();
  pickerTarget = PickerTarget::None;
  requestUpdate();
}

void EpubReaderMenuActivity::render(RenderLock&&) {
  const int hintHeight = UITheme::getInstance().getMetrics().buttonHintsHeight;
  if (picker_.isOpen()) {
    picker_.draw(renderer, hintHeight + 8);
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    renderer.displayBuffer();
    return;
  }

  const auto pageWidth = renderer.getScreenWidth();
  renderer.clearScreen();

  const Rect closeRect = closeButtonRect(pageWidth);
  const std::string heading =
      renderer.truncatedText(NOTOSANS_18_FONT_ID, title.c_str(), closeRect.x - 20, EpdFontFamily::BOLD);
  renderer.drawText(NOTOSANS_18_FONT_ID, 16, 16, heading.c_str(), true, EpdFontFamily::BOLD);
  drawCloseButton(renderer, closeRect);
  std::string progressLine;
  if (totalPages > 0) {
    progressLine = std::string(tr(STR_CHAPTER_PREFIX)) + std::to_string(currentPage) + "/" + std::to_string(totalPages) +
                   std::string(tr(STR_PAGES_SEPARATOR));
  }
  progressLine += std::string(tr(STR_BOOK_PREFIX)) + std::to_string(bookProgressPercent) + "%";
  progressLine = renderer.truncatedText(NOTOSANS_14_FONT_ID, progressLine.c_str(), pageWidth - 32);
  renderer.drawText(NOTOSANS_14_FONT_ID, 16, 64, progressLine.c_str(), true);

  const char* tabLabels[2] = {tr(STR_BOOK), tr(STR_CAT_READER)};
  const int tabWidth = pageWidth / 2;
  for (int tab = 0; tab < 2; ++tab) {
    const bool active = tabIndex == tab;
    const Rect tabRect{8 + tab * (tabWidth - 4), kHeaderHeight, tabWidth - 16, kTabHeight - 8};
    drawBigButton(renderer, tabRect, tabLabels[tab], "", active);
  }

  const int count = itemCount();
  const BigPage page = layoutBigPage(listTop(), listBottom(), count, selectedIndex);
  for (int row = 0; row < page.pageItems; ++row) {
    const int index = page.pageStart + row;
    std::string label;
    std::string value;
    if (tabIndex == 0) {
      label = I18N.get(menuItems[index].labelId);
      if (menuItems[index].action == MenuAction::ROTATE_SCREEN) {
        value = I18N.get(orientationLabels[pendingOrientation]);
      } else if (menuItems[index].action == MenuAction::AUTO_PAGE_TURN) {
        value = pageTurnLabels[selectedPageTurnOption];
      } else if (menuItems[index].action == MenuAction::BACKLIGHT) {
        value = SETTINGS.appliedBacklightLevel() == 0 ? tr(STR_STATE_OFF)
                                                      : std::to_string(SETTINGS.appliedBacklightLevel());
      }
    } else {
      label = settingLabel(readerSettings[index]);
      value = settingValue(readerSettings[index]);
    }
    drawBigButton(renderer, bigButtonRect(page, pageWidth, row), label, value, index == selectedIndex);
  }
  drawPager(renderer, page);

  const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
