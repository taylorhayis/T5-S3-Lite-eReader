#include "CalibreConnectActivity.h"

#include <algorithm>

#include <Board.h>
#include <ESPmDNS.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <WiFi.h>
#include <esp_task_wdt.h>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "WifiSelectionActivity.h"
#include "components/StatusChrome.h"
#include "fontIds.h"
#include "network/WifiRadio.h"

namespace {
bool containsPoint(const Rect& rect, const int x, const int y) {
  return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}
}  // namespace

namespace {
constexpr const char* HOSTNAME = "crosspoint";
constexpr int kRadius = 16;
}  // namespace

void CalibreConnectActivity::onEnter() {
  Activity::onEnter();

  requestUpdate();
  state = CalibreConnectState::WIFI_SELECTION;
  connectedIP.clear();
  connectedSSID.clear();
  lastHandleClientTime = 0;
  lastProgressReceived = 0;
  lastProgressTotal = 0;
  currentUploadName.clear();
  lastCompleteName.clear();
  lastCompleteAt = 0;
  lastProcessedCompleteAt = 0;
  exitRequested = false;

  if (WiFi.status() != WL_CONNECTED) {
    startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput),
                           [this](const ActivityResult& result) {
                             if (!result.isCancelled) {
                               const auto& wifi = std::get<WifiResult>(result.data);
                               connectedIP = wifi.ip;
                               connectedSSID = wifi.ssid;
                             }
                             onWifiSelectionComplete(!result.isCancelled);
                           });
  } else {
    connectedIP = WiFi.localIP().toString().c_str();
    connectedSSID = WiFi.SSID().c_str();
    startWebServer();
  }
}

void CalibreConnectActivity::onExit() {
  Activity::onExit();

  stopWebServer();
  MDNS.end();

  wifiRadioEnsureOff();
}

void CalibreConnectActivity::onWifiSelectionComplete(const bool connected) {
  if (!connected) {
    finish();
    return;
  }

  startWebServer();
}

void CalibreConnectActivity::startWebServer() {
  state = CalibreConnectState::SERVER_STARTING;
  requestUpdate();

  if (MDNS.begin(HOSTNAME)) {
    // mDNS is optional for the Calibre plugin but still helpful for users.
    LOG_DBG("CAL", "mDNS started: http://%s.local/", HOSTNAME);
  }

  webServer.reset(new CrossPointWebServer());
  webServer->begin();

  if (webServer->isRunning()) {
    state = CalibreConnectState::SERVER_RUNNING;
    requestUpdate();
  } else {
    state = CalibreConnectState::ERROR;
    requestUpdate();
  }
}

void CalibreConnectActivity::stopWebServer() {
  if (webServer) {
    webServer->stop();
    webServer.reset();
  }
}

void CalibreConnectActivity::loop() {
  if (brightnessOpen) {
    if (mappedInput.wasPressed(MappedInputManager::Button::Right)) {
      StatusChrome::setBrightnessPoint(SETTINGS.backlightLevel + 1);
      requestUpdate();
    } else if (mappedInput.wasPressed(MappedInputManager::Button::Left)) {
      StatusChrome::setBrightnessPoint(SETTINGS.backlightLevel - 1);
      requestUpdate();
    } else if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
      StatusChrome::toggleBacklightPower();
      requestUpdate();
    }
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
    if (brightnessOpen) {
      brightnessOpen = false;
      requestUpdate();
    } else {
      exitRequested = true;
    }
  }

  if (webServer && webServer->isRunning()) {
    const unsigned long timeSinceLastHandleClient = millis() - lastHandleClientTime;
    if (lastHandleClientTime > 0 && timeSinceLastHandleClient > 100) {
      LOG_DBG("CAL", "WARNING: %lu ms gap since last handleClient", timeSinceLastHandleClient);
    }

    esp_task_wdt_reset();
    constexpr int MAX_ITERATIONS = 80;
    for (int i = 0; i < MAX_ITERATIONS && webServer->isRunning(); i++) {
      webServer->handleClient();
      if ((i & 0x07) == 0x07) {
        esp_task_wdt_reset();
      }
      if ((i & 0x0F) == 0x0F) {
        yield();
        if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
          if (brightnessOpen) {
            brightnessOpen = false;
            requestUpdate();
          } else {
            exitRequested = true;
            break;
          }
        }
      }
    }
    lastHandleClientTime = millis();

    const auto status = webServer->getWsUploadStatus();
    bool changed = false;
    if (status.inProgress) {
      if (status.received != lastProgressReceived || status.total != lastProgressTotal ||
          status.filename != currentUploadName) {
        lastProgressReceived = status.received;
        lastProgressTotal = status.total;
        currentUploadName = status.filename;
        changed = true;
      }
    } else if (lastProgressReceived != 0 || lastProgressTotal != 0) {
      lastProgressReceived = 0;
      lastProgressTotal = 0;
      currentUploadName.clear();
      changed = true;
    }
    // Only update lastCompleteAt if the server has a NEW value (not one we already processed)
    // This prevents restoring an old value after the 6s timeout clears it
    if (status.lastCompleteAt != 0 && status.lastCompleteAt != lastProcessedCompleteAt) {
      lastCompleteAt = status.lastCompleteAt;
      lastCompleteName = status.lastCompleteName;
      lastProcessedCompleteAt = status.lastCompleteAt;  // Mark this value as processed
      changed = true;
    }
    if (lastCompleteAt > 0 && (millis() - lastCompleteAt) >= 6000) {
      lastCompleteAt = 0;
      lastCompleteName.clear();
      // Note: we DON'T reset lastProcessedCompleteAt here, so we won't re-process the old server value
      changed = true;
    }
    if (changed) {
      requestUpdate();
    }
  }

  if (exitRequested) {
    finish();
    return;
  }
}

bool CalibreConnectActivity::onTouchTap(int16_t x, int16_t y) {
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
    exitRequested = true;
    return true;
  }
  return true;
}

void CalibreConnectActivity::render(RenderLock&&) {
  const int pageWidth = renderer.getScreenWidth();
  renderer.clearScreen();
  StatusChrome::drawBackButton(renderer, StatusChrome::statusBackButton(renderer));
  StatusChrome::drawRightCluster(renderer, pageWidth);
  StatusChrome::drawRule(renderer, pageWidth);

  const int titleY = StatusChrome::contentTop(renderer);
  renderer.drawText(UI_12_FONT_ID, StatusChrome::kSide, titleY, tr(STR_CALIBRE_WIRELESS), true, EpdFontFamily::BOLD);
  const int line10 = renderer.getLineHeight(UI_10_FONT_ID);
  const int line12 = renderer.getLineHeight(UI_12_FONT_ID);
  const int subtitleY = titleY + line12 + 4;

  if (state == CalibreConnectState::SERVER_STARTING) {
    renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, subtitleY, tr(STR_CALIBRE_STARTING));
  } else if (state == CalibreConnectState::ERROR) {
    renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, subtitleY, tr(STR_CONNECTION_FAILED), true,
                      EpdFontFamily::BOLD);
  } else if (state == CalibreConnectState::SERVER_RUNNING) {
    const std::string where = connectedSSID + " · " + connectedIP;
    const std::string shown = renderer.truncatedText(UI_10_FONT_ID, where.c_str(), pageWidth - StatusChrome::kSide * 2);
    renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, subtitleY, shown.c_str());

    const int cardX = StatusChrome::kSide;
    const int cardW = pageWidth - StatusChrome::kSide * 2;
    const int cardY = subtitleY + line10 + 16;
    const char* steps[] = {tr(STR_CALIBRE_INSTRUCTION_1), tr(STR_CALIBRE_INSTRUCTION_2), tr(STR_CALIBRE_INSTRUCTION_3),
                           tr(STR_CALIBRE_INSTRUCTION_4)};
    const int cardH = 18 + line12 + 12 + line10 * 4 + 12 + 18;
    StatusChrome::drawBlockShadow(renderer, cardX, cardY, cardW, cardH, kRadius);
    renderer.fillRoundedRect(cardX, cardY, cardW, cardH, kRadius, Color::White);
    renderer.drawRoundedRect(cardX, cardY, cardW, cardH, 2, kRadius, true);
    int y = cardY + 18;
    renderer.drawText(UI_12_FONT_ID, cardX + 16, y, tr(STR_CALIBRE_SETUP), true, EpdFontFamily::BOLD);
    y += line12 + 12;
    for (const char* step : steps) {
      const std::string line = renderer.truncatedText(UI_10_FONT_ID, step, cardW - 32);
      renderer.drawText(UI_10_FONT_ID, cardX + 16, y, line.c_str());
      y += line10;
    }

    y = cardY + cardH + 16;
    renderer.drawText(UI_12_FONT_ID, cardX, y, tr(STR_CALIBRE_STATUS), true, EpdFontFamily::BOLD);
    y += line12 + 8;
    if (lastProgressTotal > 0 && lastProgressReceived <= lastProgressTotal) {
      std::string label = tr(STR_CALIBRE_RECEIVING);
      if (!currentUploadName.empty()) label += currentUploadName;
      label = renderer.truncatedText(UI_10_FONT_ID, label.c_str(), cardW);
      renderer.drawText(UI_10_FONT_ID, cardX, y, label.c_str());
      y += line10 + 8;
      renderer.fillRoundedRect(cardX, y, cardW, 8, 4, Color::LightGray);
      const int fillW = std::max(lastProgressReceived > 0 ? 8 : 0,
                                 static_cast<int>(cardW * lastProgressReceived / lastProgressTotal));
      if (fillW > 0) renderer.fillRoundedRect(cardX, y, std::min(cardW, fillW), 8, 4, Color::Black);
      y += 16;
    }
    if (lastCompleteAt > 0 && (millis() - lastCompleteAt) < 6000) {
      std::string msg = std::string(tr(STR_CALIBRE_RECEIVED)) + lastCompleteName;
      msg = renderer.truncatedText(UI_10_FONT_ID, msg.c_str(), cardW);
      renderer.drawText(UI_10_FONT_ID, cardX, y, msg.c_str());
    }
  }

  if (brightnessOpen) {
    StatusChrome::drawBrightnessModal(renderer, StatusChrome::brightnessModal(pageWidth, renderer.getScreenHeight()));
  }
  renderer.displayBuffer();
}
