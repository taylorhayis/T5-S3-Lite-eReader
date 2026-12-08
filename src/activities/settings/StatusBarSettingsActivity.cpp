#include "StatusBarSettingsActivity.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <I18n.h>

#include <algorithm>
#include <cstring>

#include "Board.h"
#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "components/StatusChrome.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {
enum MenuItem {
  ITEM_CHAPTER_PAGE_COUNT = 0,
  ITEM_BOOK_PROGRESS_PERCENTAGE,
  ITEM_PROGRESS_BAR,
  ITEM_PROGRESS_BAR_THICKNESS,
  ITEM_TITLE,
  ITEM_BATTERY,
  ITEM_CLOCK,
  ITEM_COUNT
};

constexpr int BASE_MENU_ITEMS = ITEM_CLOCK;
constexpr int MENU_ITEMS = ITEM_COUNT;
const StrId menuNames[MENU_ITEMS] = {StrId::STR_CHAPTER_PAGE_COUNT, StrId::STR_BOOK_PROGRESS_PERCENTAGE,
                                     StrId::STR_PROGRESS_BAR,        StrId::STR_PROGRESS_BAR_THICKNESS,
                                     StrId::STR_TITLE,               StrId::STR_BATTERY,
                                     StrId::STR_CLOCK};
constexpr int PROGRESS_BAR_ITEMS = 3;
const StrId progressBarNames[PROGRESS_BAR_ITEMS] = {StrId::STR_BOOK, StrId::STR_CHAPTER, StrId::STR_HIDE};

constexpr int PROGRESS_BAR_THICKNESS_ITEMS = 3;
const StrId progressBarThicknessNames[PROGRESS_BAR_THICKNESS_ITEMS] = {
    StrId::STR_PROGRESS_BAR_THIN, StrId::STR_PROGRESS_BAR_MEDIUM, StrId::STR_PROGRESS_BAR_THICK};

constexpr int TITLE_ITEMS = 3;
const StrId titleNames[TITLE_ITEMS] = {StrId::STR_BOOK, StrId::STR_CHAPTER, StrId::STR_HIDE};
constexpr int CLOCK_ITEMS = 3;
const StrId clockNames[CLOCK_ITEMS] = {StrId::STR_HIDE, StrId::STR_DIR_LEFT, StrId::STR_DIR_RIGHT};

constexpr int kCardGap = 12;
constexpr int kCardRadius = 16;
constexpr int kPillH = 36;
constexpr int kPreviewPad = 24;

bool containsPoint(const Rect& rect, const int x, const int y) {
  return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

const char* itemValue(const int index) {
  if (index == ITEM_CHAPTER_PAGE_COUNT) return SETTINGS.statusBarChapterPageCount ? "Show" : "Hide";
  if (index == ITEM_BOOK_PROGRESS_PERCENTAGE) return SETTINGS.statusBarBookProgressPercentage ? "Show" : "Hide";
  if (index == ITEM_PROGRESS_BAR) return I18N.get(progressBarNames[SETTINGS.statusBarProgressBar]);
  if (index == ITEM_PROGRESS_BAR_THICKNESS) {
    return I18N.get(progressBarThicknessNames[SETTINGS.statusBarProgressBarThickness]);
  }
  if (index == ITEM_TITLE) return I18N.get(titleNames[SETTINGS.statusBarTitle]);
  if (index == ITEM_CLOCK) return I18N.get(clockNames[SETTINGS.statusBarClock]);
  if (index == ITEM_BATTERY) return SETTINGS.statusBarBattery ? "Show" : "Hide";
  return "Hide";
}

bool itemIsOn(const int index) {
  if (index == ITEM_CHAPTER_PAGE_COUNT) return SETTINGS.statusBarChapterPageCount != 0;
  if (index == ITEM_BOOK_PROGRESS_PERCENTAGE) return SETTINGS.statusBarBookProgressPercentage != 0;
  if (index == ITEM_BATTERY) return SETTINGS.statusBarBattery != 0;
  return false;
}

void drawValuePill(GfxRenderer& renderer, const int right, const int cardY, const int cardH, const char* text,
                   const bool filled) {
  const std::string shown = renderer.truncatedText(UI_12_FONT_ID, text, 140, EpdFontFamily::BOLD);
  const int textW = renderer.getTextWidth(UI_12_FONT_ID, shown.c_str(), EpdFontFamily::BOLD);
  const int width = textW + 28;
  const int x = right - width;
  const int y = cardY + (cardH - kPillH) / 2;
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

int previewTop(const GfxRenderer& renderer, const int pageHeight) {
  const int bar = std::max(28, UITheme::getInstance().getStatusBarHeight());
  const int label = renderer.getLineHeight(UI_10_FONT_ID);
  return pageHeight - kPreviewPad - bar - 12 - label;
}
}  // namespace

void StatusBarSettingsActivity::onEnter() {
  Activity::onEnter();

  selectedIndex = 0;
  visibleItemCount = halClock.isAvailable() ? MENU_ITEMS : BASE_MENU_ITEMS;
  brightnessOpen = false;

  if (SETTINGS.statusBarProgressBar >= PROGRESS_BAR_ITEMS) {
    SETTINGS.statusBarProgressBar = CrossPointSettings::STATUS_BAR_PROGRESS_BAR::HIDE_PROGRESS;
  }
  if (SETTINGS.statusBarProgressBarThickness >= PROGRESS_BAR_THICKNESS_ITEMS) {
    SETTINGS.statusBarProgressBarThickness =
        CrossPointSettings::STATUS_BAR_PROGRESS_BAR_THICKNESS::PROGRESS_BAR_NORMAL;
  }
  if (SETTINGS.statusBarTitle >= TITLE_ITEMS) {
    SETTINGS.statusBarTitle = CrossPointSettings::STATUS_BAR_TITLE::HIDE_TITLE;
  }
  if (SETTINGS.statusBarClock >= CLOCK_ITEMS) {
    SETTINGS.statusBarClock = CrossPointSettings::STATUS_BAR_CLOCK_MODE::STATUS_BAR_CLOCK_HIDE;
  }

  requestUpdate();
}

void StatusBarSettingsActivity::onExit() { Activity::onExit(); }

void StatusBarSettingsActivity::loop() {
  if (brightnessOpen) {
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Right}, [this] {
      StatusChrome::setBrightnessPoint(SETTINGS.backlightLevel + 1);
      requestUpdate();
    });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Left}, [this] {
      StatusChrome::setBrightnessPoint(SETTINGS.backlightLevel - 1);
      requestUpdate();
    });
    if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      brightnessOpen = false;
      requestUpdate();
    } else if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      StatusChrome::toggleBacklightPower();
      requestUpdate();
    }
    return;
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
    finish();
    return;
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
    handleSelection();
    requestUpdate();
    return;
  }

  buttonNavigator.onNext([this] {
    selectedIndex = ButtonNavigator::nextIndex(selectedIndex, visibleItemCount);
    requestUpdate();
  });
  buttonNavigator.onPrevious([this] {
    selectedIndex = ButtonNavigator::previousIndex(selectedIndex, visibleItemCount);
    requestUpdate();
  });
}

void StatusBarSettingsActivity::handleSelection() {
  if (selectedIndex == ITEM_CHAPTER_PAGE_COUNT) {
    SETTINGS.statusBarChapterPageCount = (SETTINGS.statusBarChapterPageCount + 1) % 2;
  } else if (selectedIndex == ITEM_BOOK_PROGRESS_PERCENTAGE) {
    SETTINGS.statusBarBookProgressPercentage = (SETTINGS.statusBarBookProgressPercentage + 1) % 2;
  } else if (selectedIndex == ITEM_PROGRESS_BAR) {
    SETTINGS.statusBarProgressBar = (SETTINGS.statusBarProgressBar + 1) % PROGRESS_BAR_ITEMS;
  } else if (selectedIndex == ITEM_PROGRESS_BAR_THICKNESS) {
    SETTINGS.statusBarProgressBarThickness =
        (SETTINGS.statusBarProgressBarThickness + 1) % PROGRESS_BAR_THICKNESS_ITEMS;
  } else if (selectedIndex == ITEM_TITLE) {
    SETTINGS.statusBarTitle = (SETTINGS.statusBarTitle + 1) % TITLE_ITEMS;
  } else if (selectedIndex == ITEM_CLOCK) {
    SETTINGS.statusBarClock = (SETTINGS.statusBarClock + 1) % CLOCK_ITEMS;
  } else if (selectedIndex == ITEM_BATTERY) {
    SETTINGS.statusBarBattery = (SETTINGS.statusBarBattery + 1) % 2;
  }
  SETTINGS.saveToFile();
}

bool StatusBarSettingsActivity::onTouchTap(const int16_t x, const int16_t y) {
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  if (brightnessOpen) {
    const StatusChrome::BrightnessModal modal = StatusChrome::brightnessModal(pageWidth, pageHeight);
    if (containsPoint(modal.slider, x, y)) {
      StatusChrome::setBrightnessPoint(StatusChrome::sliderLevelForTap(modal.slider, x));
      requestUpdate();
      return true;
    }
    if (containsPoint(modal.toggle, x, y)) {
      StatusChrome::toggleBacklightPower();
      requestUpdate();
      return true;
    }
    if (!containsPoint(modal.card, x, y)) {
      brightnessOpen = false;
      requestUpdate();
    }
    return true;
  }

  if (Board::capabilities().hasBacklight && containsPoint(StatusChrome::backlightHitRect(renderer, pageWidth), x, y)) {
    brightnessOpen = true;
    requestUpdate();
    return true;
  }
  if (containsPoint(StatusChrome::statusBackButton(renderer), x, y)) {
    finish();
    return true;
  }

  const int listTop = StatusChrome::contentTop(renderer) + renderer.getLineHeight(UI_12_FONT_ID) + 16;
  const int listBottom = previewTop(renderer, pageHeight) - 16;
  const int count = std::max(1, visibleItemCount);
  const int cardH = std::min(88, std::max(64, (listBottom - listTop - (count - 1) * kCardGap) / count));
  const int cardX = StatusChrome::kSide;
  const int cardW = pageWidth - StatusChrome::kSide * 2;
  if (y >= listTop) {
    const int row = (y - listTop) / (cardH + kCardGap);
    const int rowY = listTop + row * (cardH + kCardGap);
    if (row >= 0 && row < visibleItemCount && y < rowY + cardH && x >= cardX && x < cardX + cardW) {
      selectedIndex = row;
      handleSelection();
      requestUpdate();
      return true;
    }
  }
  return false;
}

void StatusBarSettingsActivity::render(RenderLock&&) {
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
  const int listTop = StatusChrome::contentTop(renderer) + titleH + 16;
  const int listBottom = previewTop(renderer, pageHeight) - 16;
  const int count = std::max(1, visibleItemCount);
  const int cardH = std::min(88, std::max(64, (listBottom - listTop - (count - 1) * kCardGap) / count));
  const int cardX = StatusChrome::kSide;
  const int cardW = pageWidth - StatusChrome::kSide * 2;

  renderer.clearScreen();
  StatusChrome::drawBackButton(renderer, StatusChrome::statusBackButton(renderer));
  StatusChrome::drawRightCluster(renderer, pageWidth);
  StatusChrome::drawRule(renderer, pageWidth);
  renderer.drawText(UI_12_FONT_ID, StatusChrome::kSide, StatusChrome::contentTop(renderer), tr(STR_CUSTOMISE_STATUS_BAR),
                    true, EpdFontFamily::BOLD);

  for (int i = 0; i < visibleItemCount; ++i) {
    const int cardY = listTop + i * (cardH + kCardGap);
    const bool focused = i == selectedIndex;
    StatusChrome::drawBlockShadow(renderer, cardX, cardY, cardW, cardH, kCardRadius);
    renderer.fillRoundedRect(cardX, cardY, cardW, cardH, kCardRadius, Color::White);
    renderer.drawRoundedRect(cardX, cardY, cardW, cardH, focused ? 3 : 2, kCardRadius, true);

    const char* value = itemValue(i);
    const int valueW =
        renderer.getTextWidth(UI_12_FONT_ID, renderer.truncatedText(UI_12_FONT_ID, value, 140, EpdFontFamily::BOLD).c_str(),
                              EpdFontFamily::BOLD) +
        28;
    const std::string title =
        renderer.truncatedText(UI_12_FONT_ID, I18N.get(menuNames[i]), cardW - 36 - valueW - 16, EpdFontFamily::BOLD);
    renderer.drawText(UI_12_FONT_ID, cardX + 18, cardY + (cardH - titleH) / 2, title.c_str(), true, EpdFontFamily::BOLD);
    drawValuePill(renderer, cardX + cardW - 18, cardY, cardH, value, itemIsOn(i));
  }

  renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, previewTop(renderer, pageHeight), tr(STR_PREVIEW));

  std::string previewTitle;
  if (SETTINGS.statusBarTitle == CrossPointSettings::STATUS_BAR_TITLE::BOOK_TITLE) {
    previewTitle = tr(STR_EXAMPLE_BOOK);
  } else if (SETTINGS.statusBarTitle == CrossPointSettings::STATUS_BAR_TITLE::CHAPTER_TITLE) {
    previewTitle = tr(STR_EXAMPLE_CHAPTER);
  }
  GUI.drawStatusBar(renderer, 75, 8, 32, previewTitle, kPreviewPad);

  if (brightnessOpen) {
    StatusChrome::drawBrightnessModal(renderer, StatusChrome::brightnessModal(pageWidth, pageHeight));
  }
  renderer.displayBuffer();
}
