#include "EpubReaderChapterSelectionActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>

#include "Board.h"
#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "components/StatusChrome.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {

constexpr int kCardGap = 10;
constexpr int kCardRadius = 16;
constexpr int kPagerH = 52;
constexpr int kPagerGap = 12;

struct ChapterLayout {
  int titleY = 0;
  int listTop = 0;
  int cardH = 0;
  int slots = 1;
  bool showPager = false;
  Rect pageUp{};
  Rect pageDown{};
};

bool containsPoint(const Rect& rect, const int x, const int y) {
  return rect.width > 0 && x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

int slotsFor(const int available, const int cardH) {
  const int stride = cardH + kCardGap;
  return std::max(1, (available + kCardGap) / std::max(1, stride));
}

ChapterLayout layoutChapters(const GfxRenderer& renderer, const int totalItems) {
  ChapterLayout layout;
  const int pageHeight = renderer.getScreenHeight();
  const int pageWidth = renderer.getScreenWidth();
  const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
  layout.titleY = StatusChrome::contentTop(renderer);
  layout.listTop = layout.titleY + titleH + 16;
  layout.cardH = 14 + titleH + 14;

  const int fullAvailable = pageHeight - layout.listTop - StatusChrome::kSide - StatusChrome::kBlockShadow;
  const int fullSlots = slotsFor(fullAvailable, layout.cardH);
  layout.showPager = totalItems > fullSlots;

  int available = fullAvailable;
  if (layout.showPager) {
    available -= kPagerH + 16 + StatusChrome::kBlockShadow;
  }
  layout.slots = slotsFor(std::max(layout.cardH, available), layout.cardH);

  if (layout.showPager) {
    const int y = pageHeight - StatusChrome::kSide - StatusChrome::kBlockShadow - kPagerH;
    const int width = pageWidth - StatusChrome::kSide * 2;
    const int half = (width - kPagerGap) / 2;
    layout.pageUp = Rect{StatusChrome::kSide, y, half, kPagerH};
    layout.pageDown = Rect{StatusChrome::kSide + half + kPagerGap, y, width - half - kPagerGap, kPagerH};
  }
  return layout;
}

void drawPagerButton(GfxRenderer& renderer, const Rect& button, const char* label, const bool enabled) {
  if (!enabled) {
    renderer.fillRoundedRect(button.x, button.y, button.width, button.height, kCardRadius, Color::LightGray);
    renderer.drawRoundedRect(button.x, button.y, button.width, button.height, 1, kCardRadius, true);
  } else {
    StatusChrome::drawBlockShadow(renderer, button.x, button.y, button.width, button.height, kCardRadius);
    renderer.fillRoundedRect(button.x, button.y, button.width, button.height, kCardRadius, Color::White);
    renderer.drawRoundedRect(button.x, button.y, button.width, button.height, 2, kCardRadius, true);
  }
  const int textW = renderer.getTextWidth(UI_12_FONT_ID, label, EpdFontFamily::BOLD);
  const int textH = renderer.getLineHeight(UI_12_FONT_ID);
  renderer.drawText(UI_12_FONT_ID, button.x + (button.width - textW) / 2, button.y + (button.height - textH) / 2, label,
                    true, EpdFontFamily::BOLD);
}

}  // namespace

int EpubReaderChapterSelectionActivity::getTotalItems() const { return epub ? epub->getTocItemsCount() : 0; }

int EpubReaderChapterSelectionActivity::getPageItems() const {
  return layoutChapters(renderer, getTotalItems()).slots;
}

void EpubReaderChapterSelectionActivity::onEnter() {
  Activity::onEnter();
  brightnessOpen = false;

  if (!epub) {
    return;
  }

  selectorIndex = epub->getTocIndexForSpineIndex(currentSpineIndex);
  if (selectorIndex == -1) {
    selectorIndex = 0;
  }

  requestUpdate();
}

void EpubReaderChapterSelectionActivity::onExit() { Activity::onExit(); }

void EpubReaderChapterSelectionActivity::loop() {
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

  const int pageItems = getPageItems();
  const int totalItems = getTotalItems();

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    const auto newSpineIndex = epub->getSpineIndexForTocIndex(selectorIndex);
    if (newSpineIndex == -1) {
      ActivityResult result;
      result.isCancelled = true;
      setResult(std::move(result));
      finish();
    } else {
      setResult(ChapterResult{newSpineIndex});
      finish();
    }
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    ActivityResult result;
    result.isCancelled = true;
    setResult(std::move(result));
    finish();
    return;
  }

  buttonNavigator.onNextRelease([this, totalItems] {
    selectorIndex = ButtonNavigator::nextIndex(selectorIndex, totalItems);
    requestUpdate();
  });

  buttonNavigator.onPreviousRelease([this, totalItems] {
    selectorIndex = ButtonNavigator::previousIndex(selectorIndex, totalItems);
    requestUpdate();
  });

  buttonNavigator.onNextContinuous([this, totalItems, pageItems] {
    selectorIndex = ButtonNavigator::nextPageIndex(selectorIndex, totalItems, pageItems);
    requestUpdate();
  });

  buttonNavigator.onPreviousContinuous([this, totalItems, pageItems] {
    selectorIndex = ButtonNavigator::previousPageIndex(selectorIndex, totalItems, pageItems);
    requestUpdate();
  });
}

bool EpubReaderChapterSelectionActivity::onTouchTap(const int16_t x, const int16_t y) {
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
    ActivityResult result;
    result.isCancelled = true;
    setResult(std::move(result));
    finish();
    return true;
  }

  const int totalItems = getTotalItems();
  const ChapterLayout layout = layoutChapters(renderer, totalItems);
  if (layout.showPager) {
    const int pages = (totalItems + layout.slots - 1) / layout.slots;
    const int page = selectorIndex / layout.slots;
    if (containsPoint(layout.pageUp, x, y)) {
      if (page > 0) {
        selectorIndex = (page - 1) * layout.slots;
        requestUpdate();
      }
      return true;
    }
    if (containsPoint(layout.pageDown, x, y)) {
      if (page + 1 < pages) {
        selectorIndex = (page + 1) * layout.slots;
        requestUpdate();
      }
      return true;
    }
  }

  if (y < layout.listTop) return false;
  const int row = (y - layout.listTop) / (layout.cardH + kCardGap);
  const int rowY = layout.listTop + row * (layout.cardH + kCardGap);
  if (row < 0 || row >= layout.slots || y >= rowY + layout.cardH) return false;

  const int itemIndex = (selectorIndex / layout.slots) * layout.slots + row;
  if (itemIndex < 0 || itemIndex >= totalItems) return false;

  selectorIndex = itemIndex;
  const auto newSpineIndex = epub->getSpineIndexForTocIndex(selectorIndex);
  if (newSpineIndex == -1) {
    ActivityResult result;
    result.isCancelled = true;
    setResult(std::move(result));
  } else {
    setResult(ChapterResult{newSpineIndex});
  }
  finish();
  return true;
}

void EpubReaderChapterSelectionActivity::render(RenderLock&&) {
  const int pageWidth = renderer.getScreenWidth();
  const int totalItems = getTotalItems();
  const ChapterLayout layout = layoutChapters(renderer, totalItems);
  const int pageStart = totalItems == 0 ? 0 : (selectorIndex / layout.slots) * layout.slots;
  const int pages = totalItems == 0 ? 1 : (totalItems + layout.slots - 1) / layout.slots;
  const int page = totalItems == 0 ? 1 : selectorIndex / layout.slots + 1;
  const std::string pageLabel = pages > 1 ? std::to_string(page) + " / " + std::to_string(pages) : std::string();
  const int pageLabelW = pageLabel.empty() ? 0 : renderer.getTextWidth(UI_12_FONT_ID, pageLabel.c_str());
  const int titleMaxW = std::max(40, pageWidth - StatusChrome::kSide * 2 - (pageLabelW > 0 ? pageLabelW + 12 : 0));
  const std::string title =
      renderer.truncatedText(UI_12_FONT_ID, tr(STR_SELECT_CHAPTER), titleMaxW, EpdFontFamily::BOLD);

  renderer.clearScreen();
  StatusChrome::drawBackButton(renderer, StatusChrome::statusBackButton(renderer));
  StatusChrome::drawRightCluster(renderer, pageWidth);
  StatusChrome::drawRule(renderer, pageWidth);
  renderer.drawText(UI_12_FONT_ID, StatusChrome::kSide, layout.titleY, title.c_str(), true, EpdFontFamily::BOLD);
  if (!pageLabel.empty()) {
    renderer.drawText(UI_12_FONT_ID, pageWidth - StatusChrome::kSide - pageLabelW, layout.titleY, pageLabel.c_str());
  }

  if (totalItems == 0) {
    renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, layout.listTop, tr(STR_NO_CHAPTERS));
  } else {
    const int cardX = StatusChrome::kSide;
    const int cardW = pageWidth - StatusChrome::kSide * 2;
    for (int row = 0; row < layout.slots; ++row) {
      const int itemIndex = pageStart + row;
      if (itemIndex >= totalItems) break;
      const int cardY = layout.listTop + row * (layout.cardH + kCardGap);
      const bool focused = itemIndex == selectorIndex;
      auto item = epub->getTocItem(itemIndex);
      const int indent = std::max(0, item.level - 1) * 16;

      StatusChrome::drawBlockShadow(renderer, cardX, cardY, cardW, layout.cardH, kCardRadius);
      renderer.fillRoundedRect(cardX, cardY, cardW, layout.cardH, kCardRadius, Color::White);
      renderer.drawRoundedRect(cardX, cardY, cardW, layout.cardH, focused ? 3 : 2, kCardRadius, true);

      const int textX = cardX + 16 + indent;
      const int textMax = std::max(24, cardX + cardW - 16 - textX);
      const std::string name = BaseTheme::truncatedTextForRole(renderer, UI_12_FONT_ID, TextRole::UserContent,
                                                              item.title.c_str(), textMax);
      const int textH = renderer.getLineHeight(UI_12_FONT_ID);
      BaseTheme::drawTextForRole(renderer, UI_12_FONT_ID, TextRole::UserContent, textX,
                                 cardY + (layout.cardH - textH) / 2, name.c_str(), true);
    }
  }

  if (layout.showPager) {
    const int pageIndex = totalItems == 0 ? 0 : selectorIndex / layout.slots;
    drawPagerButton(renderer, layout.pageUp, "Page Up", pageIndex > 0);
    drawPagerButton(renderer, layout.pageDown, "Page Down", pageIndex + 1 < pages);
  }

  if (brightnessOpen) {
    StatusChrome::drawBrightnessModal(renderer, StatusChrome::brightnessModal(pageWidth, renderer.getScreenHeight()));
  }
  renderer.displayBuffer();
}
