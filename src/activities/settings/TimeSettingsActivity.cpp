#include "TimeSettingsActivity.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <I18n.h>
#include <TimeZoneCatalog.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <sys/time.h>

#include "Board.h"
#include "ClockSync.h"
#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "TimeZoneSelectActivity.h"
#include "components/StatusChrome.h"
#include "fontIds.h"

namespace {

constexpr int kCardGap = 14;
constexpr int kCardRadius = 18;
constexpr int kPillH = 40;

bool containsPoint(const Rect& rect, const int x, const int y) {
  return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

void drawValuePill(GfxRenderer& renderer, const int x, const int y, const int maxWidth, const std::string& text) {
  const std::string shown =
      renderer.truncatedText(UI_12_FONT_ID, text.c_str(), std::max(24, maxWidth - 28), EpdFontFamily::BOLD);
  const int textW = renderer.getTextWidth(UI_12_FONT_ID, shown.c_str(), EpdFontFamily::BOLD);
  const int width = std::min(maxWidth, textW + 28);
  renderer.fillRoundedRect(x, y, width, kPillH, kPillH / 2, Color::White);
  renderer.drawRoundedRect(x, y, width, kPillH, 2, kPillH / 2, true);
  const int textH = renderer.getLineHeight(UI_12_FONT_ID);
  renderer.drawText(UI_12_FONT_ID, x + (width - textW) / 2, y + (kPillH - textH) / 2, shown.c_str(), true,
                    EpdFontFamily::BOLD);
}

std::string zoneName() {
  char name[TimeZoneCatalog::kMaxIdLength];
  TimeZoneCatalog::formatDisplayName(SETTINGS.timeZoneId, name, sizeof(name));
  return name;
}

}  // namespace

void TimeSettingsActivity::readClock() {
  uint8_t hour = 0;
  uint8_t minute = 0;
  if (halClock.getTime(hour, minute)) {
    hour_ = hour;
    minute_ = minute;
  }
}

void TimeSettingsActivity::applyClock(const int hour, const int minute) {
  hour_ = std::clamp(hour, 0, 23);
  minute_ = std::clamp(minute, 0, 59);

  time_t now = 0;
  time(&now);
  tm local{};
  if (!halClock.isSystemTimeValid() || localtime_r(&now, &local) == nullptr) {
    local = {};
    local.tm_year = 2026 - 1900;
    local.tm_mon = 0;
    local.tm_mday = 1;
  }
  local.tm_hour = hour_;
  local.tm_min = minute_;
  local.tm_sec = 0;
  local.tm_isdst = -1;
  const time_t epoch = mktime(&local);
  if (epoch < 0) return;

  timeval tv{};
  tv.tv_sec = epoch;
  tv.tv_usec = 0;
  if (settimeofday(&tv, nullptr) != 0) return;
  if (halClock.isAvailable()) {
    ClockSync::commitCurrentSystemTime("Settings");
  }
  readClock();
}

void TimeSettingsActivity::openField(const Field field) {
  field_ = field;
  if (field == Field::Zone) {
    startActivityForResult(std::make_unique<TimeZoneSelectActivity>(renderer, mappedInput),
                           [this](const ActivityResult&) { requestUpdate(); });
    return;
  }

  const int count = field == Field::Hour ? 24 : 60;
  const int current = field == Field::Hour ? hour_ : minute_;
  std::vector<std::string> labels;
  labels.reserve(static_cast<size_t>(count));
  for (int i = 0; i < count; ++i) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%02d", i);
    labels.emplace_back(buf);
  }
  picker_.open(field == Field::Hour ? "Hour" : "Minute", std::move(labels), current);
  requestUpdate();
}

void TimeSettingsActivity::activateRow() {
  if (rowIndex == 0) openField(Field::Hour);
  else if (rowIndex == 1) openField(Field::Minute);
  else openField(Field::Zone);
}

void TimeSettingsActivity::onEnter() {
  Activity::onEnter();
  rowIndex = 0;
  brightnessOpen = false;
  picker_.close();
  readClock();
  requestUpdate();
}

void TimeSettingsActivity::onExit() { Activity::onExit(); }

void TimeSettingsActivity::loop() {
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
      const int choice = picker_.confirm();
      picker_.close();
      if (field_ == Field::Hour) applyClock(choice, minute_);
      else applyClock(hour_, choice);
      requestUpdate();
    } else if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
      picker_.close();
      requestUpdate();
    }
    return;
  }

  buttonNavigator.onNext([this] {
    rowIndex = ButtonNavigator::nextIndex(rowIndex, 3);
    requestUpdate();
  });
  buttonNavigator.onPrevious([this] {
    rowIndex = ButtonNavigator::previousIndex(rowIndex, 3);
    requestUpdate();
  });

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    activateRow();
  } else if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    finish();
  }
}

bool TimeSettingsActivity::onTouchTap(const int16_t x, const int16_t y) {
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

  if (picker_.isOpen()) {
    const int hit = picker_.tap(renderer, x, y, 8);
    if (hit == -2) {
      picker_.close();
    } else if (hit == -3) {
      picker_.page(-1);
    } else if (hit == -4) {
      picker_.page(1);
    } else if (hit >= 0) {
      picker_.close();
      if (field_ == Field::Hour) applyClock(hit, minute_);
      else applyClock(hour_, hit);
    }
    requestUpdate();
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

  const int titleH = renderer.getLineHeight(NOTOSANS_18_FONT_ID);
  const int cardH = 18 + titleH + 12 + kPillH + 18;
  const int listTop = StatusChrome::contentTop(renderer) + renderer.getLineHeight(UI_12_FONT_ID) + 24 +
                      renderer.getLineHeight(NOTOSANS_18_FONT_ID) + 28;
  const int cardX = StatusChrome::kSide;
  const int cardW = pageWidth - StatusChrome::kSide * 2;
  for (int i = 0; i < 3; ++i) {
    const int cardY = listTop + i * (cardH + kCardGap);
    if (x >= cardX && x < cardX + cardW && y >= cardY && y < cardY + cardH) {
      rowIndex = i;
      activateRow();
      return true;
    }
  }
  return false;
}

void TimeSettingsActivity::render(RenderLock&&) {
  if (picker_.isOpen()) {
    picker_.draw(renderer, 8);
    renderer.displayBuffer();
    return;
  }

  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  char clock[8];
  snprintf(clock, sizeof(clock), "%02d:%02d", hour_, minute_);
  const char* rows[] = {"Hour", "Minute", "Time Zone"};
  char hourLabel[8];
  char minuteLabel[8];
  snprintf(hourLabel, sizeof(hourLabel), "%02d", hour_);
  snprintf(minuteLabel, sizeof(minuteLabel), "%02d", minute_);
  const std::string values[] = {hourLabel, minuteLabel, zoneName()};

  const int titleH = renderer.getLineHeight(NOTOSANS_18_FONT_ID);
  const int cardH = 18 + titleH + 12 + kPillH + 18;
  const int clockH = renderer.getLineHeight(NOTOSANS_18_FONT_ID);
  const int listTop = StatusChrome::contentTop(renderer) + renderer.getLineHeight(UI_12_FONT_ID) + 24 + clockH + 28;
  const int cardX = StatusChrome::kSide;
  const int cardW = pageWidth - StatusChrome::kSide * 2;

  renderer.clearScreen();
  StatusChrome::drawBackButton(renderer, StatusChrome::statusBackButton(renderer));
  StatusChrome::drawRightCluster(renderer, pageWidth);
  StatusChrome::drawRule(renderer, pageWidth);
  renderer.drawText(UI_12_FONT_ID, StatusChrome::kSide, StatusChrome::contentTop(renderer), "Time", true,
                    EpdFontFamily::BOLD);

  const int clockW = renderer.getTextWidth(NOTOSANS_18_FONT_ID, clock, EpdFontFamily::BOLD);
  renderer.drawText(NOTOSANS_18_FONT_ID, (pageWidth - clockW) / 2,
                    StatusChrome::contentTop(renderer) + renderer.getLineHeight(UI_12_FONT_ID) + 24, clock, true,
                    EpdFontFamily::BOLD);

  for (int i = 0; i < 3; ++i) {
    const int cardY = listTop + i * (cardH + kCardGap);
    const bool focused = i == rowIndex;
    StatusChrome::drawBlockShadow(renderer, cardX, cardY, cardW, cardH, kCardRadius);
    renderer.fillRoundedRect(cardX, cardY, cardW, cardH, kCardRadius, Color::White);
    renderer.drawRoundedRect(cardX, cardY, cardW, cardH, focused ? 3 : 2, kCardRadius, true);
    renderer.drawText(NOTOSANS_18_FONT_ID, cardX + 18, cardY + 18, rows[i], true, EpdFontFamily::BOLD);
    drawValuePill(renderer, cardX + 18, cardY + 18 + titleH + 12, cardW - 36, values[i]);
  }

  if (brightnessOpen) {
    StatusChrome::drawBrightnessModal(renderer, StatusChrome::brightnessModal(pageWidth, pageHeight));
  }
  renderer.displayBuffer();
}
