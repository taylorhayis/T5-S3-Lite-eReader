#include "TimeZoneSelectActivity.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <I18n.h>

#include <algorithm>

#include "Board.h"
#include "CrossPointSettings.h"
#include "I18nKeys.h"
#include "MappedInputManager.h"
#include "components/StatusChrome.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {

constexpr int kCardGap = 10;
constexpr int kCardRadius = 16;
constexpr int kPagerH = 52;
constexpr int kPagerGap = 12;

struct ZoneLayout {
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

ZoneLayout layoutZones(const GfxRenderer& renderer, const int totalItems) {
  ZoneLayout layout;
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
  if (layout.showPager) available -= kPagerH + 16 + StatusChrome::kBlockShadow;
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

void TimeZoneSelectActivity::onEnter() {
  Activity::onEnter();
  brightnessOpen = false;
  region_ = TimeZoneCatalog::regionOf(SETTINGS.timeZoneId);
  mode_ = Mode::Region;
  selectedIndex = static_cast<int>(region_);
  requestUpdate();
}

void TimeZoneSelectActivity::onExit() { Activity::onExit(); }

int TimeZoneSelectActivity::currentItemCount() const {
  if (mode_ == Mode::Region) return static_cast<int>(TimeZoneRegion::Count);
  return static_cast<int>(regionCityCount_);
}

const char* TimeZoneSelectActivity::regionTitle(const TimeZoneRegion region) const {
  return TimeZoneCatalog::regionDisplayName(region);
}

void TimeZoneSelectActivity::loadRegionCities(const TimeZoneRegion region) {
  regionCityCount_ = 0;
  const auto* entries = TimeZoneCatalog::data();
  const uint16_t n = TimeZoneCatalog::count();
  for (uint16_t i = 0; i < n && regionCityCount_ < TimeZoneCatalog::kMaxCitiesPerRegion; ++i) {
    if (entries[i].region == region) {
      regionCityIndices_[regionCityCount_++] = i;
    }
  }
}

void TimeZoneSelectActivity::applySelection(const char* id) {
  TimeZoneCatalog::copyId(SETTINGS.timeZoneId, sizeof(SETTINGS.timeZoneId), id);
  halClock.configure(SETTINGS.timeZoneId, SETTINGS.rtcStoresUtc != 0, SETTINGS.rtcVariantHint,
                     SETTINGS.rtcReferenceEpoch);
  (void)halClock.syncSystemTimeFromRtc();
  SETTINGS.rtcStoresUtc = halClock.getRtcStoresUtc() ? 1 : 0;
  SETTINGS.saveToFile();
  finish();
}

void TimeZoneSelectActivity::onBack() {
  if (mode_ == Mode::City) {
    mode_ = Mode::Region;
    selectedIndex = static_cast<int>(region_);
    requestUpdate();
    return;
  }
  finish();
}

void TimeZoneSelectActivity::handleSelection() {
  if (mode_ == Mode::Region) {
    region_ = static_cast<TimeZoneRegion>(selectedIndex);
    loadRegionCities(region_);
    mode_ = Mode::City;
    selectedIndex = 0;
    const int16_t current = TimeZoneCatalog::indexOf(SETTINGS.timeZoneId);
    for (uint16_t i = 0; i < regionCityCount_; ++i) {
      if (regionCityIndices_[i] == static_cast<uint16_t>(current)) {
        selectedIndex = static_cast<int>(i);
        break;
      }
    }
    requestUpdate();
    return;
  }

  if (selectedIndex < 0 || selectedIndex >= static_cast<int>(regionCityCount_)) return;
  applySelection(TimeZoneCatalog::get(regionCityIndices_[static_cast<uint16_t>(selectedIndex)]).id);
}

void TimeZoneSelectActivity::loop() {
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
    onBack();
    return;
  }
  if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
    handleSelection();
    return;
  }

  const int itemCount = currentItemCount();
  const int pageItems = layoutZones(renderer, itemCount).slots;
  buttonNavigator.onNextRelease([this, itemCount] {
    selectedIndex = ButtonNavigator::nextIndex(selectedIndex, itemCount);
    requestUpdate();
  });
  buttonNavigator.onPreviousRelease([this, itemCount] {
    selectedIndex = ButtonNavigator::previousIndex(selectedIndex, itemCount);
    requestUpdate();
  });
  buttonNavigator.onNextContinuous([this, itemCount, pageItems] {
    selectedIndex = ButtonNavigator::nextPageIndex(selectedIndex, itemCount, pageItems);
    requestUpdate();
  });
  buttonNavigator.onPreviousContinuous([this, itemCount, pageItems] {
    selectedIndex = ButtonNavigator::previousPageIndex(selectedIndex, itemCount, pageItems);
    requestUpdate();
  });
}

bool TimeZoneSelectActivity::onTouchTap(const int16_t x, const int16_t y) {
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
    onBack();
    return true;
  }

  const int itemCount = currentItemCount();
  const ZoneLayout layout = layoutZones(renderer, itemCount);
  if (layout.showPager && itemCount > 0) {
    const int pages = (itemCount + layout.slots - 1) / layout.slots;
    const int page = selectedIndex / layout.slots;
    if (containsPoint(layout.pageUp, x, y)) {
      if (page > 0) {
        selectedIndex = (page - 1) * layout.slots;
        requestUpdate();
      }
      return true;
    }
    if (containsPoint(layout.pageDown, x, y)) {
      if (page + 1 < pages) {
        selectedIndex = (page + 1) * layout.slots;
        requestUpdate();
      }
      return true;
    }
  }

  if (y < layout.listTop) return false;
  const int row = (y - layout.listTop) / (layout.cardH + kCardGap);
  const int rowY = layout.listTop + row * (layout.cardH + kCardGap);
  if (row < 0 || row >= layout.slots || y >= rowY + layout.cardH) return false;
  const int itemIndex = (selectedIndex / layout.slots) * layout.slots + row;
  if (itemIndex < 0 || itemIndex >= itemCount) return false;
  selectedIndex = itemIndex;
  handleSelection();
  return true;
}

void TimeZoneSelectActivity::render(RenderLock&&) {
  const int pageWidth = renderer.getScreenWidth();
  const int itemCount = currentItemCount();
  const ZoneLayout layout = layoutZones(renderer, itemCount);
  const int pageStart = itemCount == 0 ? 0 : (selectedIndex / layout.slots) * layout.slots;
  const int pages = itemCount == 0 ? 1 : (itemCount + layout.slots - 1) / layout.slots;
  const int page = itemCount == 0 ? 1 : selectedIndex / layout.slots + 1;
  const char* heading = mode_ == Mode::Region ? tr(STR_TIME_ZONE) : regionTitle(region_);
  const std::string pageLabel = pages > 1 ? std::to_string(page) + " / " + std::to_string(pages) : std::string();
  const int pageLabelW = pageLabel.empty() ? 0 : renderer.getTextWidth(UI_12_FONT_ID, pageLabel.c_str());
  const int titleMaxW = std::max(40, pageWidth - StatusChrome::kSide * 2 - (pageLabelW > 0 ? pageLabelW + 12 : 0));
  const std::string title = renderer.truncatedText(UI_12_FONT_ID, heading, titleMaxW, EpdFontFamily::BOLD);

  const int16_t currentZoneIndex = TimeZoneCatalog::indexOf(SETTINGS.timeZoneId);
  const TimeZoneRegion currentRegion = TimeZoneCatalog::regionOf(SETTINGS.timeZoneId);
  const int textH = renderer.getLineHeight(UI_12_FONT_ID);

  renderer.clearScreen();
  StatusChrome::drawBackButton(renderer, StatusChrome::statusBackButton(renderer));
  StatusChrome::drawRightCluster(renderer, pageWidth);
  StatusChrome::drawRule(renderer, pageWidth);
  renderer.drawText(UI_12_FONT_ID, StatusChrome::kSide, layout.titleY, title.c_str(), true, EpdFontFamily::BOLD);
  if (!pageLabel.empty()) {
    renderer.drawText(UI_12_FONT_ID, pageWidth - StatusChrome::kSide - pageLabelW, layout.titleY, pageLabel.c_str());
  }

  const int cardX = StatusChrome::kSide;
  const int cardW = pageWidth - StatusChrome::kSide * 2;
  const char* selectedLabel = tr(STR_SELECTED);
  const int selectedW = renderer.getTextWidth(UI_10_FONT_ID, selectedLabel, EpdFontFamily::BOLD);
  for (int row = 0; row < layout.slots; ++row) {
    const int itemIndex = pageStart + row;
    if (itemIndex >= itemCount) break;
    const int cardY = layout.listTop + row * (layout.cardH + kCardGap);
    const bool focused = itemIndex == selectedIndex;
    bool selected = false;
    std::string name;
    if (mode_ == Mode::Region) {
      const auto region = static_cast<TimeZoneRegion>(itemIndex);
      name = regionTitle(region);
      selected = region == currentRegion;
    } else {
      char city[TimeZoneCatalog::kMaxIdLength];
      TimeZoneCatalog::formatDisplayName(TimeZoneCatalog::get(regionCityIndices_[static_cast<uint16_t>(itemIndex)]).id,
                                         city, sizeof(city));
      name = city;
      selected = regionCityIndices_[static_cast<uint16_t>(itemIndex)] == static_cast<uint16_t>(currentZoneIndex);
    }

    StatusChrome::drawBlockShadow(renderer, cardX, cardY, cardW, layout.cardH, kCardRadius);
    renderer.fillRoundedRect(cardX, cardY, cardW, layout.cardH, kCardRadius, Color::White);
    renderer.drawRoundedRect(cardX, cardY, cardW, layout.cardH, focused ? 3 : 2, kCardRadius, true);

    const int reserve = selected ? selectedW + 28 : 0;
    const std::string shown =
        renderer.truncatedText(UI_12_FONT_ID, name.c_str(), cardW - 32 - reserve, EpdFontFamily::BOLD);
    renderer.drawText(UI_12_FONT_ID, cardX + 16, cardY + (layout.cardH - textH) / 2, shown.c_str(), true,
                      EpdFontFamily::BOLD);
    if (selected) {
      renderer.drawText(UI_10_FONT_ID, cardX + cardW - 16 - selectedW, cardY + (layout.cardH - renderer.getLineHeight(UI_10_FONT_ID)) / 2,
                        selectedLabel, true, EpdFontFamily::BOLD);
    }
  }

  if (layout.showPager) {
    const int pageIndex = itemCount == 0 ? 0 : selectedIndex / layout.slots;
    drawPagerButton(renderer, layout.pageUp, "Page Up", pageIndex > 0);
    drawPagerButton(renderer, layout.pageDown, "Page Down", pageIndex + 1 < pages);
  }

  if (brightnessOpen) {
    StatusChrome::drawBrightnessModal(renderer, StatusChrome::brightnessModal(pageWidth, renderer.getScreenHeight()));
  }
  renderer.displayBuffer();
}
