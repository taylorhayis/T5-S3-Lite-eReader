#include "NetworkModeSelectionActivity.h"

#include <Board.h>
#include <GfxRenderer.h>
#include <I18n.h>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "components/StatusChrome.h"
#include "components/icons/hotspot.h"
#include "components/icons/library.h"
#include "components/icons/wifi.h"
#include "fontIds.h"

namespace {
constexpr int kCount = 3;
constexpr int kGap = 12;
constexpr int kRadius = 16;

struct ModeRow {
  StrId title;
  StrId detail;
  const uint8_t* icon;
  NetworkMode mode;
};

constexpr ModeRow kRows[kCount] = {
    {StrId::STR_JOIN_NETWORK, StrId::STR_JOIN_DESC, WifiIcon, NetworkMode::JOIN_NETWORK},
    {StrId::STR_CALIBRE_WIRELESS, StrId::STR_CALIBRE_DESC, LibraryIcon, NetworkMode::CONNECT_CALIBRE},
    {StrId::STR_CREATE_HOTSPOT, StrId::STR_HOTSPOT_DESC, HotspotIcon, NetworkMode::CREATE_HOTSPOT},
};

bool containsPoint(const Rect& rect, const int x, const int y) {
  return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

int cardHeight(const GfxRenderer& renderer) {
  return 16 + renderer.getLineHeight(UI_12_FONT_ID) + 4 + renderer.getLineHeight(UI_10_FONT_ID) + 16;
}

int listTop(const GfxRenderer& renderer) {
  return StatusChrome::contentTop(renderer) + renderer.getLineHeight(UI_12_FONT_ID) + 16;
}

Rect cardRect(const GfxRenderer& renderer, const int row) {
  const int height = cardHeight(renderer);
  return Rect{StatusChrome::kSide, listTop(renderer) + row * (height + kGap),
              renderer.getScreenWidth() - StatusChrome::kSide * 2, height};
}

void drawCard(GfxRenderer& renderer, const Rect& card, const bool focused, const uint8_t* icon, const char* title,
              const char* subtitle) {
  StatusChrome::drawBlockShadow(renderer, card.x, card.y, card.width, card.height, kRadius);
  renderer.fillRoundedRect(card.x, card.y, card.width, card.height, kRadius, Color::White);
  renderer.drawRoundedRect(card.x, card.y, card.width, card.height, focused ? 3 : 2, kRadius, true);
  const int iconSize = 32;
  renderer.drawIcon(icon, card.x + 16, card.y + (card.height - iconSize) / 2, iconSize, iconSize);
  const int textX = card.x + 16 + iconSize + 12;
  const int textW = std::max(24, card.x + card.width - 16 - textX);
  const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
  const int blockH = titleH + 4 + renderer.getLineHeight(UI_10_FONT_ID);
  int textY = card.y + (card.height - blockH) / 2;
  const std::string shown = renderer.truncatedText(UI_12_FONT_ID, title, textW, EpdFontFamily::BOLD);
  renderer.drawText(UI_12_FONT_ID, textX, textY, shown.c_str(), true, EpdFontFamily::BOLD);
  textY += titleH + 4;
  const std::string detail = renderer.truncatedText(UI_10_FONT_ID, subtitle, textW);
  renderer.drawText(UI_10_FONT_ID, textX, textY, detail.c_str());
}
}  // namespace

void NetworkModeSelectionActivity::onEnter() {
  Activity::onEnter();
  selectedIndex = 0;
  brightnessOpen = false;
  requestUpdate();
}

void NetworkModeSelectionActivity::onExit() { Activity::onExit(); }

void NetworkModeSelectionActivity::loop() {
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
    onCancel();
    return;
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
    onModeSelected(kRows[selectedIndex].mode);
    return;
  }

  buttonNavigator.onNext([this] {
    selectedIndex = ButtonNavigator::nextIndex(selectedIndex, kCount);
    requestUpdate();
  });
  buttonNavigator.onPrevious([this] {
    selectedIndex = ButtonNavigator::previousIndex(selectedIndex, kCount);
    requestUpdate();
  });
}

bool NetworkModeSelectionActivity::onTouchTap(int16_t x, int16_t y) {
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
    onCancel();
    return true;
  }
  for (int i = 0; i < kCount; ++i) {
    if (!containsPoint(cardRect(renderer, i), x, y)) continue;
    selectedIndex = i;
    onModeSelected(kRows[i].mode);
    return true;
  }
  return true;
}

void NetworkModeSelectionActivity::render(RenderLock&&) {
  const int pageWidth = renderer.getScreenWidth();
  renderer.clearScreen();
  StatusChrome::drawBackButton(renderer, StatusChrome::statusBackButton(renderer));
  StatusChrome::drawRightCluster(renderer, pageWidth);
  StatusChrome::drawRule(renderer, pageWidth);

  const char* title = tr(STR_FILE_TRANSFER);
  renderer.drawText(UI_12_FONT_ID, StatusChrome::kSide, StatusChrome::contentTop(renderer), title, true,
                    EpdFontFamily::BOLD);
  for (int i = 0; i < kCount; ++i) {
    drawCard(renderer, cardRect(renderer, i), i == selectedIndex, kRows[i].icon, I18N.get(kRows[i].title),
             I18N.get(kRows[i].detail));
  }
  if (brightnessOpen) {
    StatusChrome::drawBrightnessModal(renderer, StatusChrome::brightnessModal(pageWidth, renderer.getScreenHeight()));
  }
  renderer.displayBuffer();
}

void NetworkModeSelectionActivity::onModeSelected(NetworkMode mode) {
  setResult(NetworkModeResult{mode});
  finish();
}

void NetworkModeSelectionActivity::onCancel() {
  ActivityResult result;
  result.isCancelled = true;
  setResult(std::move(result));
  finish();
}
