#include "components/StatusChrome.h"

#include <Board.h>
#include <GfxRenderer.h>
#include <HalPowerManager.h>
#include <I18n.h>

#include <algorithm>
#include <string>

#include "BlePageTurner.h"
#include "CrossPointSettings.h"
#include "fontIds.h"
#include "network/WifiRadio.h"

namespace StatusChrome {

void drawBlockShadow(GfxRenderer& renderer, const int x, const int y, const int width, const int height,
                     const int radius) {
  renderer.fillRoundedRect(x + kBlockShadow, y + kBlockShadow, width, height, radius, Color::Black);
}

namespace {

void drawSun(const GfxRenderer& renderer, const int x, const int y) {
  constexpr int diameter = 14;
  renderer.drawRoundedRect(x, y, diameter, diameter, 2, diameter / 2, true);
  const int cx = x + diameter / 2;
  const int cy = y + diameter / 2;
  renderer.drawLine(cx, y - 4, cx, y - 1, 2, true);
  renderer.drawLine(cx, y + diameter + 1, cx, y + diameter + 4, 2, true);
  renderer.drawLine(x - 4, cy, x - 1, cy, 2, true);
  renderer.drawLine(x + diameter + 1, cy, x + diameter + 4, cy, 2, true);
}

void drawBatteryGlyph(const GfxRenderer& renderer, const int x, const int y, const int percent) {
  constexpr int width = 22;
  constexpr int height = 12;
  renderer.drawRect(x, y, width - 3, height);
  renderer.fillRect(x + width - 3, y + 3, 2, height - 6);
  const int fill = std::max(0, std::min(width - 8, percent * (width - 8) / 100));
  if (fill > 0) {
    renderer.fillRect(x + 2, y + 2, fill, height - 4);
  }
}

int drawBtMark(const GfxRenderer& renderer, const int rightX, const int y) {
  constexpr int width = 12;
  constexpr int height = 16;
  const int x = rightX - width;
  const int top = y;
  const int midX = x + width / 2;
  const int midY = top + height / 2;
  renderer.drawLine(midX, top, midX, top + height, 2, true);
  renderer.drawLine(midX, top, x + width - 1, top + 4, 2, true);
  renderer.drawLine(x + width - 1, top + 4, midX, midY, 2, true);
  renderer.drawLine(midX, midY, x + width - 1, top + height - 4, 2, true);
  renderer.drawLine(x + width - 1, top + height - 4, midX, top + height, 2, true);
  renderer.drawLine(x + 1, top + 4, midX, midY, 2, true);
  renderer.drawLine(x + 1, top + height - 4, midX, midY, 2, true);
  return width + 8;
}

}  // namespace

int statusLine(const GfxRenderer& renderer) { return renderer.getLineHeight(UI_12_FONT_ID); }

int ruleY(const GfxRenderer& renderer) { return kStatusY + statusLine(renderer) + 8; }

int contentTop(const GfxRenderer& renderer) { return ruleY(renderer) + 16; }

void drawRightCluster(GfxRenderer& renderer, const int pageWidth) {
  const int statusLineHeight = statusLine(renderer);
  const int brightness = std::clamp(static_cast<int>(SETTINGS.appliedBacklightLevel()), 0, 100);
  const std::string brightnessLabel = std::to_string(brightness) + "%";
  const bool showBattery = SETTINGS.hideBatteryPercentage != CrossPointSettings::HIDE_BATTERY_PERCENTAGE::HIDE_ALWAYS;
  const int batteryPercent = powerManager.getBatteryPercentage();
  const std::string batteryLabel = std::to_string(batteryPercent) + "%";
  int cursorX = pageWidth - kSide;
  if (showBattery) {
    const int batteryTextW = renderer.getTextWidth(UI_12_FONT_ID, batteryLabel.c_str());
    cursorX -= batteryTextW;
    renderer.drawText(UI_12_FONT_ID, cursorX, kStatusY, batteryLabel.c_str());
    cursorX -= 6 + 22;
    drawBatteryGlyph(renderer, cursorX, kStatusY + (statusLineHeight - 12) / 2, batteryPercent);
    cursorX -= 16;
  }
  const int brightnessTextW = renderer.getTextWidth(UI_12_FONT_ID, brightnessLabel.c_str());
  cursorX -= brightnessTextW;
  renderer.drawText(UI_12_FONT_ID, cursorX, kStatusY, brightnessLabel.c_str());
  cursorX -= 6 + 14;
  drawSun(renderer, cursorX, kStatusY + (statusLineHeight - 14) / 2);
  int markRight = cursorX - 10;
  if (wifiRadioIsOn()) {
    markRight -= drawWifiOnMark(renderer, markRight, kStatusY);
  }
  if (BLE_PAGE_TURNER.radioOn()) {
    drawBtMark(renderer, markRight, kStatusY + 1);
  }
}

int drawBtOnMark(const GfxRenderer& renderer, const int rightX, const int y) {
  if (!BLE_PAGE_TURNER.radioOn()) {
    return 0;
  }
  return drawBtMark(renderer, rightX, y);
}

void drawRule(GfxRenderer& renderer, const int pageWidth) {
  const int y = ruleY(renderer);
  renderer.drawLine(kSide, y, pageWidth - kSide, y, 2, true);
}

Rect backlightHitRect(const GfxRenderer& renderer, const int pageWidth) {
  const int brightness = std::clamp(static_cast<int>(SETTINGS.appliedBacklightLevel()), 0, 100);
  const std::string brightnessLabel = std::to_string(brightness) + "%";
  const bool showBattery = SETTINGS.hideBatteryPercentage != CrossPointSettings::HIDE_BATTERY_PERCENTAGE::HIDE_ALWAYS;
  int cursorX = pageWidth - kSide;
  if (showBattery) {
    const std::string batteryLabel = std::to_string(powerManager.getBatteryPercentage()) + "%";
    cursorX -= renderer.getTextWidth(UI_12_FONT_ID, batteryLabel.c_str());
    cursorX -= 6 + 22;
    cursorX -= 16;
  }
  const int brightnessTextW = renderer.getTextWidth(UI_12_FONT_ID, brightnessLabel.c_str());
  cursorX -= brightnessTextW;
  const int textRight = cursorX + brightnessTextW;
  cursorX -= 6 + 14;
  const int sunX = cursorX;
  const int line = statusLine(renderer);
  return Rect{sunX - 8, kStatusY - 6, textRight - (sunX - 8) + 8, line + 12};
}

BrightnessModal brightnessModal(const int pageWidth, const int pageHeight) {
  BrightnessModal modal;
  const int width = std::min(pageWidth - 48, 440);
  const int height = 292;
  modal.card = Rect{(pageWidth - width) / 2, (pageHeight - height) / 2, width, height};
  constexpr int button = 44;
  constexpr int gap = 8;
  const int rowY = modal.card.y + 118;
  modal.minus = Rect{modal.card.x + 16, rowY, button, 48};
  modal.plus = Rect{modal.card.x + modal.card.width - 16 - button, rowY, button, 48};
  const int sliderX = modal.minus.x + button + gap;
  modal.slider = Rect{sliderX, rowY, modal.plus.x - gap - sliderX, 48};
  modal.toggle = Rect{modal.card.x + 28, modal.card.y + modal.card.height - 28 - 56, modal.card.width - 56, 56};
  return modal;
}

int sliderLevelForTap(const Rect& slider, const int x) {
  if (slider.width <= 1) return 0;
  int rel = x - slider.x;
  if (rel < 0) rel = 0;
  if (rel >= slider.width) rel = slider.width - 1;
  return std::clamp((rel * 100 + slider.width / 2) / slider.width, 0, 100);
}

namespace {

bool containsPoint(const Rect& rect, const int x, const int y) {
  return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

void drawStepButton(GfxRenderer& renderer, const Rect& button, const char* label) {
  renderer.fillRoundedRect(button.x, button.y, button.width, button.height, button.height / 2, Color::White);
  renderer.drawRoundedRect(button.x, button.y, button.width, button.height, 2, button.height / 2, true);
  const int textW = renderer.getTextWidth(UI_12_FONT_ID, label, EpdFontFamily::BOLD);
  const int textH = renderer.getLineHeight(UI_12_FONT_ID);
  renderer.drawText(UI_12_FONT_ID, button.x + (button.width - textW) / 2, button.y + (button.height - textH) / 2, label,
                    true, EpdFontFamily::BOLD);
}

}  // namespace

bool handleBrightnessModalTap(const BrightnessModal& modal, const int x, const int y) {
  if (containsPoint(modal.minus, x, y)) {
    setBrightnessPoint(static_cast<int>(SETTINGS.backlightLevel) - 1);
    return true;
  }
  if (containsPoint(modal.plus, x, y)) {
    setBrightnessPoint(static_cast<int>(SETTINGS.backlightLevel) + 1);
    return true;
  }
  if (containsPoint(modal.slider, x, y)) {
    setBrightnessPoint(sliderLevelForTap(modal.slider, x));
    return true;
  }
  if (containsPoint(modal.toggle, x, y)) {
    toggleBacklightPower();
    return true;
  }
  return containsPoint(modal.card, x, y);
}

void drawBrightnessModal(GfxRenderer& renderer, const BrightnessModal& modal) {
  const int sliderLevel = std::clamp(static_cast<int>(SETTINGS.backlightLevel), 0, 100);
  const bool on = SETTINGS.backlightEnabled != 0;
  drawBlockShadow(renderer, modal.card.x, modal.card.y, modal.card.width, modal.card.height, 20);
  renderer.fillRoundedRect(modal.card.x, modal.card.y, modal.card.width, modal.card.height, 20, Color::White);
  renderer.drawRoundedRect(modal.card.x, modal.card.y, modal.card.width, modal.card.height, 3, 20, true);

  renderer.drawCenteredText(UI_12_FONT_ID, modal.card.y + 22, tr(STR_BACKLIGHT), true, EpdFontFamily::BOLD);
  const std::string pointLabel = std::to_string(sliderLevel);
  const int pointW = renderer.getTextWidth(UI_12_FONT_ID, pointLabel.c_str(), EpdFontFamily::BOLD);
  renderer.drawText(UI_12_FONT_ID, modal.card.x + (modal.card.width - pointW) / 2, modal.card.y + 58, pointLabel.c_str(),
                    true, EpdFontFamily::BOLD);

  drawStepButton(renderer, modal.minus, "-");
  drawStepButton(renderer, modal.plus, "+");
  renderer.fillRoundedRect(modal.slider.x, modal.slider.y, modal.slider.width, modal.slider.height, 16, Color::White);
  const int fillW = modal.slider.width * sliderLevel / 100;
  if (fillW > 0) {
    renderer.fillRoundedRect(modal.slider.x, modal.slider.y, std::min(fillW, modal.slider.width), modal.slider.height,
                             16, Color::Black);
  }
  renderer.drawRoundedRect(modal.slider.x, modal.slider.y, modal.slider.width, modal.slider.height, 2, 16, true);

  if (on) {
    renderer.fillRoundedRect(modal.toggle.x, modal.toggle.y, modal.toggle.width, modal.toggle.height, 16, Color::Black);
  } else {
    renderer.fillRoundedRect(modal.toggle.x, modal.toggle.y, modal.toggle.width, modal.toggle.height, 16, Color::White);
    renderer.drawRoundedRect(modal.toggle.x, modal.toggle.y, modal.toggle.width, modal.toggle.height, 2, 16, true);
  }
  const char* toggleLabel = on ? tr(STR_STATE_ON) : tr(STR_STATE_OFF);
  const int toggleW = renderer.getTextWidth(UI_12_FONT_ID, toggleLabel, EpdFontFamily::BOLD);
  const int toggleH = renderer.getLineHeight(UI_12_FONT_ID);
  renderer.drawText(UI_12_FONT_ID, modal.toggle.x + (modal.toggle.width - toggleW) / 2,
                    modal.toggle.y + (modal.toggle.height - toggleH) / 2, toggleLabel, !on, EpdFontFamily::BOLD);
}

bool backlightDirty = false;

void setBrightnessPoint(const int level) {
  const int clamped = std::clamp(level, 0, 100);
  SETTINGS.rememberBacklightSlider(static_cast<uint8_t>(clamped));
  Board::setBacklightLevel(SETTINGS.appliedBacklightLevel());
  backlightDirty = true;
}

void toggleBacklightPower() {
  SETTINGS.setBacklightEnabled(SETTINGS.backlightEnabled == 0);
  Board::setBacklightLevel(SETTINGS.appliedBacklightLevel());
  backlightDirty = true;
}

void persistBacklightIfDirty() {
  if (!backlightDirty) return;
  backlightDirty = false;
  SETTINGS.saveToFile();
}

Rect statusBackButton(const GfxRenderer& renderer) {
  const int line = statusLine(renderer);
  const int height = line + 8;
  const int y = kStatusY + (line - height) / 2;
  return backButtonRect(renderer, kSide, y);
}

Rect backButtonRect(const GfxRenderer& renderer, const int x, const int y) {
  const char* label = "Back";
  const int textW = renderer.getTextWidth(UI_12_FONT_ID, label, EpdFontFamily::BOLD);
  const int height = statusLine(renderer) + 8;
  const int width = 16 + 8 + textW + 14;
  return Rect{x, y, width, height};
}

void drawBackButton(GfxRenderer& renderer, const Rect& button) {
  renderer.fillRoundedRect(button.x, button.y, button.width, button.height, button.height / 2, Color::White);
  renderer.drawRoundedRect(button.x, button.y, button.width, button.height, 2, button.height / 2, true);
  const int midY = button.y + button.height / 2;
  const int arrowX = button.x + 14;
  renderer.drawLine(arrowX + 6, midY - 5, arrowX, midY, 2, true);
  renderer.drawLine(arrowX, midY, arrowX + 6, midY + 5, 2, true);
  const int textH = renderer.getLineHeight(UI_12_FONT_ID);
  renderer.drawText(UI_12_FONT_ID, arrowX + 12, button.y + (button.height - textH) / 2, "Back", true,
                    EpdFontFamily::BOLD);
}

}  // namespace StatusChrome
