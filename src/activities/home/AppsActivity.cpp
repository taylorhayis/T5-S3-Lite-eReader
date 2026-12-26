#include "AppsActivity.h"

#include <GfxRenderer.h>
#include <HalStorage.h>
#include <Logging.h>

#include "FileBrowserActivity.h"
#include "MappedInputManager.h"
#include "components/StatusChrome.h"
#include "fontIds.h"
#include "network/AppSlot.h"
#include "network/FirmwareFlasher.h"

namespace {

constexpr int kSide = 18;
constexpr int kRowH = 88;
constexpr int kGap = 14;
constexpr int kRadius = 16;

struct AppsLayout {
  Rect back;
  Rect load;
  Rect boot;
};

AppsLayout layoutApps(const GfxRenderer& renderer) {
  AppsLayout layout;
  layout.back = StatusChrome::statusBackButton(renderer);
  const int pageWidth = renderer.getScreenWidth();
  const int top = StatusChrome::contentTop(renderer) + 36;
  const int width = pageWidth - kSide * 2;
  layout.load = Rect{kSide, top, width, kRowH};
  layout.boot = Rect{kSide, top + kRowH + kGap, width, kRowH};
  return layout;
}

bool containsPoint(const Rect& rect, const int x, const int y) {
  return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

void drawAction(GfxRenderer& renderer, const Rect& row, const char* title, const char* subtitle, const bool selected) {
  StatusChrome::drawBlockShadow(renderer, row.x, row.y, row.width, row.height, kRadius);
  renderer.fillRoundedRect(row.x, row.y, row.width, row.height, kRadius, selected ? Color::Black : Color::White);
  if (!selected) renderer.drawRoundedRect(row.x, row.y, row.width, row.height, 2, kRadius, true);
  renderer.drawText(UI_12_FONT_ID, row.x + 18, row.y + 18, title, !selected, EpdFontFamily::BOLD);
  renderer.drawText(UI_10_FONT_ID, row.x + 18, row.y + 18 + renderer.getLineHeight(UI_12_FONT_ID) + 6, subtitle,
                    !selected);
}

}  // namespace

void AppsActivity::onEnter() {
  Activity::onEnter();
  state = State::MENU;
  selectorIndex = 0;
  status.clear();
  requestUpdate();
}

void AppsActivity::openPicker() {
  Storage.mkdir("/apps");
  startActivityForResult(
      std::make_unique<FileBrowserActivity>(renderer, mappedInput, "/apps", FileBrowserActivity::Mode::PickApp),
      [this](const ActivityResult& result) { onPicked(result); });
}

void AppsActivity::onPicked(const ActivityResult& result) {
  if (result.isCancelled) {
    state = State::MENU;
    requestUpdate();
    return;
  }
  const auto* path = std::get_if<FilePathResult>(&result.data);
  if (!path) {
    state = State::FAILED;
    status = "No app selected";
    requestUpdate();
    return;
  }
  loadApp(path->path);
}

void AppsActivity::loadApp(const std::string& path) {
  state = State::LOADING;
  writtenBytes = 0;
  firmwareSize = 0;
  lastRenderedPercent = 101;
  status = path;
  requestUpdateAndWait();

  auto progressCb = +[](size_t written, size_t total, void* ctx) {
    auto* self = static_cast<AppsActivity*>(ctx);
    self->writtenBytes = written;
    self->firmwareSize = total;
    const unsigned pct = total > 0 ? static_cast<unsigned>((written * 100) / total) : 0;
    if (pct == self->lastRenderedPercent) return;
    self->lastRenderedPercent = pct;
    self->requestUpdate(true);
  };

  const auto result = firmware_flash::installAppSlotFromSdPath(path.c_str(), progressCb, this);
  if (result != firmware_flash::Result::OK) {
    LOG_ERR("APP", "load failed: %s", firmware_flash::resultName(result));
    state = State::FAILED;
    status = "Could not load that app";
    requestUpdate();
    return;
  }

  state = State::LOADED;
  status = "Loaded into slot 1";
  requestUpdate();
}

void AppsActivity::bootApp() {
  if (!firmware_flash::appSlotHasImage()) {
    state = State::FAILED;
    status = "No app in slot 1";
    requestUpdate();
    return;
  }
  if (!app_slot::boot(1)) {
    state = State::FAILED;
    status = "Could not boot slot 1";
    requestUpdate();
  }
}

void AppsActivity::loop() {
  if (state == State::LOADING) return;

  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    if (state == State::MENU) {
      finish();
    } else {
      state = State::MENU;
      requestUpdate();
    }
    return;
  }

  if (state != State::MENU) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      state = State::MENU;
      requestUpdate();
    }
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Up) ||
      mappedInput.wasReleased(MappedInputManager::Button::Left)) {
    selectorIndex = 0;
    requestUpdate();
  } else if (mappedInput.wasReleased(MappedInputManager::Button::Down) ||
             mappedInput.wasReleased(MappedInputManager::Button::Right)) {
    selectorIndex = 1;
    requestUpdate();
  } else if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    if (selectorIndex == 0) openPicker();
    else bootApp();
  }
}

bool AppsActivity::onTouchTap(int16_t x, int16_t y) {
  if (state == State::LOADING) return true;
  const AppsLayout layout = layoutApps(renderer);
  if (state != State::MENU) {
    state = State::MENU;
    requestUpdate();
    return true;
  }
  if (containsPoint(layout.back, x, y)) {
    finish();
    return true;
  }
  if (containsPoint(layout.load, x, y)) {
    selectorIndex = 0;
    openPicker();
    return true;
  }
  if (containsPoint(layout.boot, x, y)) {
    selectorIndex = 1;
    bootApp();
    return true;
  }
  return true;
}

void AppsActivity::render(RenderLock&&) {
  const int pageWidth = renderer.getScreenWidth();
  const AppsLayout layout = layoutApps(renderer);
  renderer.clearScreen();
  StatusChrome::drawBackButton(renderer, layout.back);
  StatusChrome::drawRightCluster(renderer, pageWidth);
  StatusChrome::drawRule(renderer, pageWidth);
  renderer.drawText(UI_12_FONT_ID, kSide, StatusChrome::contentTop(renderer), "Apps", true, EpdFontFamily::BOLD);

  if (state == State::LOADING) {
    const unsigned pct = firmwareSize > 0 ? static_cast<unsigned>((writtenBytes * 100) / firmwareSize) : 0;
    const std::string line = firmwareSize > 0 ? "Loading " + std::to_string(pct) + "%" : "Checking...";
    renderer.drawCenteredText(UI_12_FONT_ID, renderer.getScreenHeight() / 2, line.c_str(), true, EpdFontFamily::BOLD);
    renderer.displayBuffer();
    return;
  }

  if (state != State::MENU) {
    renderer.drawCenteredText(UI_12_FONT_ID, renderer.getScreenHeight() / 2 - 12, status.c_str(), true,
                              EpdFontFamily::BOLD);
    renderer.drawCenteredText(UI_10_FONT_ID, renderer.getScreenHeight() / 2 + 20, "Tap to go back");
    renderer.displayBuffer();
    return;
  }

  const bool slotReady = firmware_flash::appSlotHasImage();
  drawAction(renderer, layout.load, "Load app", "Choose a .bin from /apps", selectorIndex == 0);
  drawAction(renderer, layout.boot, "Boot app", slotReady ? "Start the app in slot 1" : "Slot 1 is empty",
             selectorIndex == 1);
  renderer.displayBuffer();
}
