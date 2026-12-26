#include "HelloScreen.h"

#include <GfxRenderer.h>
#include <Logging.h>

#include "AppRuntime.h"
#include "MappedInputManager.h"
#include "components/StatusChrome.h"
#include "fontIds.h"
#include "network/AppSlot.h"

namespace {

constexpr int kSide = 18;
constexpr int kTileH = 124;
constexpr int kRadius = 16;
constexpr int kCardRadius = 16;

struct HelloLayout {
  Rect card;
  Rect close;
};

HelloLayout layoutHello(const GfxRenderer& renderer) {
  HelloLayout layout;
  const int pageWidth = renderer.getScreenWidth();
  const int cardY = StatusChrome::contentTop(renderer);
  const int cardW = pageWidth - kSide * 2;
  layout.card = Rect{kSide, cardY, cardW, 220};
  layout.close = Rect{kSide, layout.card.y + layout.card.height + 16, (cardW - 14) / 2, kTileH};
  return layout;
}

bool containsPoint(const Rect& rect, const int x, const int y) {
  return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

void closeApp() {
  if (!app_slot::boot(0)) {
    LOG_ERR("HELLO", "could not return to the reader");
  }
}

void draw(GfxRenderer& renderer) {
  const int pageWidth = renderer.getScreenWidth();
  const HelloLayout layout = layoutHello(renderer);
  renderer.clearScreen();

  renderer.fillRect(0, 0, pageWidth, StatusChrome::ruleY(renderer) + 2, false);
  StatusChrome::drawRightCluster(renderer, pageWidth);
  StatusChrome::drawRule(renderer, pageWidth);

  StatusChrome::drawBlockShadow(renderer, layout.card.x, layout.card.y, layout.card.width, layout.card.height,
                                kCardRadius);
  renderer.fillRoundedRect(layout.card.x, layout.card.y, layout.card.width, layout.card.height, kCardRadius,
                           Color::White);
  renderer.drawRoundedRect(layout.card.x, layout.card.y, layout.card.width, layout.card.height, 2, kCardRadius, true);
  renderer.drawText(UI_10_FONT_ID, layout.card.x + 18, layout.card.y + 22, "APP", true, EpdFontFamily::BOLD);
  renderer.drawText(UI_12_FONT_ID, layout.card.x + 18, layout.card.y + 56, app_runtime::appName(), true,
                    EpdFontFamily::BOLD);
  renderer.drawText(UI_10_FONT_ID, layout.card.x + 18, layout.card.y + 92, "Running from slot 1");

  StatusChrome::drawBlockShadow(renderer, layout.close.x, layout.close.y, layout.close.width, layout.close.height,
                                kRadius);
  renderer.fillRoundedRect(layout.close.x, layout.close.y, layout.close.width, layout.close.height, kRadius,
                           Color::White);
  renderer.drawRoundedRect(layout.close.x, layout.close.y, layout.close.width, layout.close.height, 2, kRadius, true);
  renderer.drawText(UI_12_FONT_ID, layout.close.x + 16, layout.close.y + 36, "Close app", true, EpdFontFamily::BOLD);
  renderer.drawText(UI_10_FONT_ID, layout.close.x + 16, layout.close.y + 64, "Back to the reader");
}

void loop(MappedInputManager& input) {
  if (input.wasReleased(MappedInputManager::Button::Confirm)) closeApp();
}

bool onTap(const int16_t x, const int16_t y) {
  const HelloLayout layout = layoutHello(app_runtime::renderer());
  if (containsPoint(layout.close, x, y)) {
    closeApp();
    return true;
  }
  return true;
}

}  // namespace

namespace hello_screen {

void begin() {
  static const app_runtime::AppScreen screen{APP_NAME, draw, loop, onTap};
  app_runtime::begin(screen);
}

}  // namespace hello_screen
