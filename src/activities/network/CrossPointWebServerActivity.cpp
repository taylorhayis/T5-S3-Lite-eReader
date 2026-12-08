#include "CrossPointWebServerActivity.h"

#include <DNSServer.h>
#include <ESPmDNS.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <WiFi.h>
#include <esp_task_wdt.h>

#include <cstddef>

#include <Board.h>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "NetworkModeSelectionActivity.h"
#include "components/StatusChrome.h"
#include "WifiSelectionActivity.h"
#include "activities/network/CalibreConnectActivity.h"
#include "fontIds.h"
#include "network/WifiRadio.h"
#include "util/QrUtils.h"

namespace {
// AP Mode configuration
constexpr const char* AP_SSID = "CrossPoint-Reader";
constexpr const char* AP_PASSWORD = nullptr;  // Open network for ease of use
constexpr const char* AP_HOSTNAME = "crosspoint";
constexpr uint8_t AP_CHANNEL = 1;
constexpr uint8_t AP_MAX_CONNECTIONS = 4;
constexpr int QR_CODE_WIDTH = 168;
constexpr int QR_CODE_HEIGHT = 168;
constexpr int kRadius = 16;

bool containsPoint(const Rect& rect, const int x, const int y) {
  return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

// DNS server for captive portal (redirects all DNS queries to our IP)
DNSServer* dnsServer = nullptr;
constexpr uint16_t DNS_PORT = 53;

// 0..4 bars from RSSI (dBm), with 3 dBm hysteresis on currentBars to suppress flicker.
int barsForRssi(int rssi, int currentBars) {
  static constexpr int RISE_DBM[] = {-85, -75, -65, -55};
  static constexpr int FALL_DBM[] = {-88, -78, -68, -58};
  int bars = std::clamp(currentBars, 0, 4);
  while (bars < 4 && rssi >= RISE_DBM[bars]) bars++;
  while (bars > 0 && rssi < FALL_DBM[bars - 1]) bars--;
  return bars;
}
}  // namespace

void CrossPointWebServerActivity::onEnter() {
  Activity::onEnter();

  LOG_DBG("WEBACT", "Free heap at onEnter: %d bytes", ESP.getFreeHeap());

  // Reset state
  state = WebServerActivityState::MODE_SELECTION;
  networkMode = NetworkMode::JOIN_NETWORK;
  isApMode = false;
  connectedIP.clear();
  connectedSSID.clear();
  lastHandleClientTime = 0;
  requestUpdate();

  // Launch network mode selection subactivity
  LOG_DBG("WEBACT", "Launching NetworkModeSelectionActivity...");
  startActivityForResult(std::make_unique<NetworkModeSelectionActivity>(renderer, mappedInput),
                         [this](const ActivityResult& result) {
                           if (result.isCancelled) {
                             onGoHome();
                           } else {
                             onNetworkModeSelected(std::get<NetworkModeResult>(result.data).mode);
                           }
                         });
}

void CrossPointWebServerActivity::onExit() {
  Activity::onExit();

  LOG_DBG("WEBACT", "Free heap at onExit start: %d bytes", ESP.getFreeHeap());

  state = WebServerActivityState::SHUTTING_DOWN;

  // Stop the web server first (before disconnecting WiFi)
  stopWebServer();

  // Stop mDNS
  MDNS.end();

  // Stop DNS server if running (AP mode)
  if (dnsServer) {
    LOG_DBG("WEBACT", "Stopping DNS server...");
    dnsServer->stop();
    delete dnsServer;
    dnsServer = nullptr;
  }

  LOG_DBG("WEBACT", "Setting WiFi mode OFF...");
  wifiRadioEnsureOff();

  LOG_DBG("WEBACT", "Free heap at onExit end: %d bytes", ESP.getFreeHeap());
}

void CrossPointWebServerActivity::onNetworkModeSelected(const NetworkMode mode) {
  const char* modeName = "Join Network";
  if (mode == NetworkMode::CONNECT_CALIBRE) {
    modeName = "Connect to Calibre";
  } else if (mode == NetworkMode::CREATE_HOTSPOT) {
    modeName = "Create Hotspot";
  }
  LOG_DBG("WEBACT", "Network mode selected: %s", modeName);

  networkMode = mode;
  isApMode = (mode == NetworkMode::CREATE_HOTSPOT);

  if (mode == NetworkMode::CONNECT_CALIBRE) {
    startActivityForResult(
        std::make_unique<CalibreConnectActivity>(renderer, mappedInput), [this](const ActivityResult&) {
          wifiRadioEnsureOff();
          state = WebServerActivityState::MODE_SELECTION;

          startActivityForResult(std::make_unique<NetworkModeSelectionActivity>(renderer, mappedInput),
                                 [this](const ActivityResult& result) {
                                   if (result.isCancelled) {
                                     onGoHome();
                                   } else {
                                     onNetworkModeSelected(std::get<NetworkModeResult>(result.data).mode);
                                   }
                                 });
        });
    return;
  }

  if (mode == NetworkMode::JOIN_NETWORK) {
    // STA mode - launch WiFi selection
    LOG_DBG("WEBACT", "Turning on WiFi (STA mode)...");
    WiFi.mode(WIFI_STA);

    state = WebServerActivityState::WIFI_SELECTION;
    LOG_DBG("WEBACT", "Launching WifiSelectionActivity...");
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
    // AP mode - start access point
    state = WebServerActivityState::AP_STARTING;
    requestUpdate();
    startAccessPoint();
  }
}

void CrossPointWebServerActivity::onWifiSelectionComplete(const bool connected) {
  LOG_DBG("WEBACT", "WifiSelectionActivity completed, connected=%d", connected);

  if (connected) {
    // Get connection info before exiting subactivity
    isApMode = false;

    // Start mDNS for hostname resolution
    if (MDNS.begin(AP_HOSTNAME)) {
      LOG_DBG("WEBACT", "mDNS started: http://%s.local/", AP_HOSTNAME);
    }

    // Start the web server
    startWebServer();
  } else {
    // User cancelled. The radio was only needed for the join step.
    wifiRadioEnsureOff();
    state = WebServerActivityState::MODE_SELECTION;

    startActivityForResult(std::make_unique<NetworkModeSelectionActivity>(renderer, mappedInput),
                           [this](const ActivityResult& result) {
                             if (result.isCancelled) {
                               onGoHome();
                             } else {
                               onNetworkModeSelected(std::get<NetworkModeResult>(result.data).mode);
                             }
                           });
  }
}

void CrossPointWebServerActivity::startAccessPoint() {
  LOG_DBG("WEBACT", "Starting Access Point mode...");
  LOG_DBG("WEBACT", "Free heap before AP start: %d bytes", ESP.getFreeHeap());

  // Configure and start the AP
  WiFi.mode(WIFI_AP);
  delay(100);

  // Start soft AP
  bool apStarted;
  if (AP_PASSWORD && strlen(AP_PASSWORD) >= 8) {
    apStarted = WiFi.softAP(AP_SSID, AP_PASSWORD, AP_CHANNEL, false, AP_MAX_CONNECTIONS);
  } else {
    // Open network (no password)
    apStarted = WiFi.softAP(AP_SSID, nullptr, AP_CHANNEL, false, AP_MAX_CONNECTIONS);
  }

  if (!apStarted) {
    LOG_ERR("WEBACT", "ERROR: Failed to start Access Point!");
    onGoHome();
    return;
  }

  delay(100);  // Wait for AP to fully initialize

  // Get AP IP address
  const IPAddress apIP = WiFi.softAPIP();
  char ipStr[16];
  snprintf(ipStr, sizeof(ipStr), "%d.%d.%d.%d", apIP[0], apIP[1], apIP[2], apIP[3]);
  connectedIP = ipStr;
  connectedSSID = AP_SSID;

  LOG_DBG("WEBACT", "Access Point started!");
  LOG_DBG("WEBACT", "SSID: %s", AP_SSID);
  LOG_DBG("WEBACT", "IP: %s", connectedIP.c_str());

  // Start mDNS for hostname resolution
  if (MDNS.begin(AP_HOSTNAME)) {
    LOG_DBG("WEBACT", "mDNS started: http://%s.local/", AP_HOSTNAME);
  } else {
    LOG_DBG("WEBACT", "WARNING: mDNS failed to start");
  }

  // Start DNS server for captive portal behavior
  // This redirects all DNS queries to our IP, making any domain typed resolve to us
  dnsServer = new DNSServer();
  dnsServer->setErrorReplyCode(DNSReplyCode::NoError);
  dnsServer->start(DNS_PORT, "*", apIP);
  LOG_DBG("WEBACT", "DNS server started for captive portal");

  LOG_DBG("WEBACT", "Free heap after AP start: %d bytes", ESP.getFreeHeap());

  // Start the web server
  startWebServer();
}

void CrossPointWebServerActivity::startWebServer() {
  LOG_DBG("WEBACT", "Starting web server...");

  // Create the web server instance
  webServer.reset(new CrossPointWebServer());
  webServer->begin();

  if (webServer->isRunning()) {
    state = WebServerActivityState::SERVER_RUNNING;
    LOG_DBG("WEBACT", "Web server started successfully");
    lastWifiBars = isApMode ? 0 : barsForRssi(WiFi.RSSI(), 0);

    // Force an immediate render since we're transitioning from a subactivity
    // that had its own rendering task. We need to make sure our display is shown.
    requestUpdate();
  } else {
    LOG_ERR("WEBACT", "ERROR: Failed to start web server!");
    webServer.reset();
    // Go back on error
    onGoHome();
  }
}

void CrossPointWebServerActivity::stopWebServer() {
  if (webServer && webServer->isRunning()) {
    LOG_DBG("WEBACT", "Stopping web server...");
    webServer->stop();
    LOG_DBG("WEBACT", "Web server stopped");
  }
  webServer.reset();
}

void CrossPointWebServerActivity::loop() {
  // Handle different states
  if (state == WebServerActivityState::SERVER_RUNNING) {
    // Handle DNS requests for captive portal (AP mode only)
    if (isApMode && dnsServer) {
      dnsServer->processNextRequest();
    }

    // STA mode: Monitor WiFi connection health
    if (!isApMode && webServer && webServer->isRunning()) {
      static unsigned long lastWifiCheck = 0;
      if (millis() - lastWifiCheck > 2000) {  // Check every 2 seconds
        lastWifiCheck = millis();
        const wl_status_t wifiStatus = WiFi.status();
        // Driver auto-reconnect handles retries; abandon (via onGoHome) only
        // after WIFI_ABANDON_MS, otherwise the activity freezes on a blip.
        bool repaint = false;
        if (wifiStatus != WL_CONNECTED) {
          if (consecutiveDisconnects == 0) {
            firstDisconnectAt = millis();
            repaint = true;
          }
          consecutiveDisconnects++;
          LOG_DBG("WEBACT", "WiFi not connected (status=%d, consecutive=%d, total=%lu ms)", wifiStatus,
                  consecutiveDisconnects, millis() - firstDisconnectAt);
          if (millis() - firstDisconnectAt > WIFI_ABANDON_MS) {
            LOG_DBG("WEBACT", "WiFi unavailable for >%lu s; returning to network selection", WIFI_ABANDON_MS / 1000UL);
            state = WebServerActivityState::SHUTTING_DOWN;
            onGoHome();
            return;
          }
        } else {
          if (consecutiveDisconnects > 0) {
            LOG_DBG("WEBACT", "WiFi recovered after %d failed checks (%lu ms)", consecutiveDisconnects,
                    millis() - firstDisconnectAt);
            repaint = true;
          }
          consecutiveDisconnects = 0;
          firstDisconnectAt = 0;
          const int rssi = WiFi.RSSI();
          if (rssi < -75) {
            LOG_DBG("WEBACT", "Warning: Weak WiFi signal: %d dBm", rssi);
          }
          const int bars = barsForRssi(rssi, lastWifiBars);
          if (bars != lastWifiBars) {
            lastWifiBars = bars;
            repaint = true;
          }
        }
        if (repaint) requestUpdate();
      }
    }

    // Handle web server requests - maximize throughput with watchdog safety
    if (webServer && webServer->isRunning()) {
      const unsigned long timeSinceLastHandleClient = millis() - lastHandleClientTime;

      // Log if there's a significant gap between handleClient calls (>100ms)
      if (lastHandleClientTime > 0 && timeSinceLastHandleClient > 100) {
        LOG_DBG("WEBACT", "WARNING: %lu ms gap since last handleClient", timeSinceLastHandleClient);
      }

      // Reset watchdog BEFORE processing - HTTP header parsing can be slow
      esp_task_wdt_reset();

      // Process requests in short slices so networking stays responsive
      // without monopolizing loopTask long enough to upset the watchdog.
      constexpr int MAX_ITERATIONS = 64;
      constexpr unsigned long MAX_SLICE_MS = 12;
      const unsigned long sliceStart = millis();
      for (int i = 0; i < MAX_ITERATIONS && webServer->isRunning(); i++) {
        webServer->handleClient();
        // Reset watchdog and yield regularly during bursts of requests.
        if ((i & 0x07) == 0x07) {
          esp_task_wdt_reset();
          yield();
          if (millis() - sliceStart >= MAX_SLICE_MS) {
            break;
          }
        }
        // Update input periodically so exit remains responsive.
        if ((i & 0x0F) == 0x0F) {
          mappedInput.update();
          if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
            if (brightnessOpen) {
              brightnessOpen = false;
              requestUpdate();
            } else {
              onGoHome();
              return;
            }
          }
        }
        if (millis() - sliceStart >= MAX_SLICE_MS) {
          break;
        }
      }
      lastHandleClientTime = millis();
    }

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

    // Handle exit on Back button (also check outside loop)
    if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
      if (brightnessOpen) {
        brightnessOpen = false;
        requestUpdate();
      } else {
        onGoHome();
      }
      return;
    }
  }
}

bool CrossPointWebServerActivity::onTouchTap(int16_t x, int16_t y) {
  if (state != WebServerActivityState::SERVER_RUNNING && state != WebServerActivityState::AP_STARTING) return false;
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
    onGoHome();
    return true;
  }
  return true;
}

void CrossPointWebServerActivity::render(RenderLock&&) {
  if (state != WebServerActivityState::SERVER_RUNNING && state != WebServerActivityState::AP_STARTING) return;

  const int pageWidth = renderer.getScreenWidth();
  renderer.clearScreen();
  StatusChrome::drawBackButton(renderer, StatusChrome::statusBackButton(renderer));
  StatusChrome::drawRightCluster(renderer, pageWidth);
  StatusChrome::drawRule(renderer, pageWidth);

  const char* title = isApMode ? tr(STR_HOTSPOT_MODE) : tr(STR_FILE_TRANSFER);
  const int titleY = StatusChrome::contentTop(renderer);
  renderer.drawText(UI_12_FONT_ID, StatusChrome::kSide, titleY, title, true, EpdFontFamily::BOLD);
  const int subtitleY = titleY + renderer.getLineHeight(UI_12_FONT_ID) + 4;
  if (state == WebServerActivityState::AP_STARTING) {
    renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, subtitleY, tr(STR_STARTING_HOTSPOT));
  } else {
    const std::string network =
        renderer.truncatedText(UI_10_FONT_ID, connectedSSID.c_str(), pageWidth - StatusChrome::kSide * 2 - 40);
    renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, subtitleY, network.c_str());
    if (!isApMode) {
      renderWifiIndicator(pageWidth - StatusChrome::kSide, subtitleY + renderer.getLineHeight(UI_10_FONT_ID));
    }
    renderServerRunning();
  }

  if (brightnessOpen) {
    StatusChrome::drawBrightnessModal(renderer, StatusChrome::brightnessModal(pageWidth, renderer.getScreenHeight()));
  }
  renderer.displayBuffer();
}

void CrossPointWebServerActivity::renderServerRunning() const {
  const int pageWidth = renderer.getScreenWidth();
  const int cardX = StatusChrome::kSide;
  const int cardW = pageWidth - StatusChrome::kSide * 2;
  const int line10 = renderer.getLineHeight(UI_10_FONT_ID);
  int top = StatusChrome::contentTop(renderer) + renderer.getLineHeight(UI_12_FONT_ID) + 4 + line10 + 16;

  auto drawPanel = [&](const int height) {
    StatusChrome::drawBlockShadow(renderer, cardX, top, cardW, height, kRadius);
    renderer.fillRoundedRect(cardX, top, cardW, height, kRadius, Color::White);
    renderer.drawRoundedRect(cardX, top, cardW, height, 2, kRadius, true);
  };

  if (isApMode) {
    const int panelH = 18 + line10 + 12 + QR_CODE_HEIGHT + 12 + line10 + 18;
    drawPanel(panelH);
    int y = top + 18;
    const std::string connect = renderer.truncatedText(UI_10_FONT_ID, tr(STR_CONNECT_WIFI_HINT), cardW - 32,
                                                      EpdFontFamily::BOLD);
    renderer.drawText(UI_10_FONT_ID, cardX + 16, y, connect.c_str(), true, EpdFontFamily::BOLD);
    y += line10 + 12;
    const int qrX = cardX + (cardW - QR_CODE_WIDTH) / 2;
    const std::string wifiConfig = std::string("WIFI:S:") + connectedSSID + ";;";
    QrUtils::drawQrCode(renderer, Rect{qrX, y, QR_CODE_WIDTH, QR_CODE_HEIGHT}, wifiConfig);
    y += QR_CODE_HEIGHT + 12;
    const std::string ssid = renderer.truncatedText(UI_10_FONT_ID, connectedSSID.c_str(), cardW - 32);
    const int ssidW = renderer.getTextWidth(UI_10_FONT_ID, ssid.c_str());
    renderer.drawText(UI_10_FONT_ID, cardX + (cardW - ssidW) / 2, y, ssid.c_str());

    top += panelH + 14;
    const std::string hostnameUrl = std::string("http://") + AP_HOSTNAME + ".local/";
    const std::string ipUrl = std::string(tr(STR_OR_HTTP_PREFIX)) + connectedIP + "/";
    const int urlPanelH = 18 + line10 + 12 + QR_CODE_HEIGHT + 12 + line10 + 4 + line10 + 18;
    drawPanel(urlPanelH);
    y = top + 18;
    const std::string open = renderer.truncatedText(UI_10_FONT_ID, tr(STR_OPEN_URL_HINT), cardW - 32, EpdFontFamily::BOLD);
    renderer.drawText(UI_10_FONT_ID, cardX + 16, y, open.c_str(), true, EpdFontFamily::BOLD);
    y += line10 + 12;
    QrUtils::drawQrCode(renderer, Rect{qrX, y, QR_CODE_WIDTH, QR_CODE_HEIGHT}, hostnameUrl);
    y += QR_CODE_HEIGHT + 12;
    const std::string host = renderer.truncatedText(UI_10_FONT_ID, hostnameUrl.c_str(), cardW - 32);
    const int hostW = renderer.getTextWidth(UI_10_FONT_ID, host.c_str());
    renderer.drawText(UI_10_FONT_ID, cardX + (cardW - hostW) / 2, y, host.c_str(), true, EpdFontFamily::BOLD);
    y += line10 + 4;
    const std::string ip = renderer.truncatedText(UI_10_FONT_ID, ipUrl.c_str(), cardW - 32);
    const int ipW = renderer.getTextWidth(UI_10_FONT_ID, ip.c_str());
    renderer.drawText(UI_10_FONT_ID, cardX + (cardW - ipW) / 2, y, ip.c_str());
    return;
  }

  const std::string webInfo = "http://" + connectedIP + "/";
  const std::string hostnameUrl = std::string(tr(STR_OR_HTTP_PREFIX)) + AP_HOSTNAME + ".local/";
  const int panelH = 18 + line10 + 4 + line10 + 16 + QR_CODE_HEIGHT + 16 + renderer.getLineHeight(UI_12_FONT_ID) + 4 +
                     line10 + 18;
  drawPanel(panelH);
  int y = top + 18;
  const std::string open = renderer.truncatedText(UI_10_FONT_ID, tr(STR_OPEN_URL_HINT), cardW - 32, EpdFontFamily::BOLD);
  const int openW = renderer.getTextWidth(UI_10_FONT_ID, open.c_str(), EpdFontFamily::BOLD);
  renderer.drawText(UI_10_FONT_ID, cardX + (cardW - openW) / 2, y, open.c_str(), true, EpdFontFamily::BOLD);
  y += line10 + 4;
  const std::string scan = renderer.truncatedText(UI_10_FONT_ID, tr(STR_SCAN_QR_HINT), cardW - 32);
  const int scanW = renderer.getTextWidth(UI_10_FONT_ID, scan.c_str());
  renderer.drawText(UI_10_FONT_ID, cardX + (cardW - scanW) / 2, y, scan.c_str());
  y += line10 + 16;
  const int qrX = cardX + (cardW - QR_CODE_WIDTH) / 2;
  QrUtils::drawQrCode(renderer, Rect{qrX, y, QR_CODE_WIDTH, QR_CODE_HEIGHT}, webInfo);
  y += QR_CODE_HEIGHT + 16;
  const std::string url = renderer.truncatedText(UI_12_FONT_ID, webInfo.c_str(), cardW - 32, EpdFontFamily::BOLD);
  const int urlW = renderer.getTextWidth(UI_12_FONT_ID, url.c_str(), EpdFontFamily::BOLD);
  renderer.drawText(UI_12_FONT_ID, cardX + (cardW - urlW) / 2, y, url.c_str(), true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(UI_12_FONT_ID) + 4;
  const std::string host = renderer.truncatedText(UI_10_FONT_ID, hostnameUrl.c_str(), cardW - 32);
  const int hostW = renderer.getTextWidth(UI_10_FONT_ID, host.c_str());
  renderer.drawText(UI_10_FONT_ID, cardX + (cardW - hostW) / 2, y, host.c_str());
}

void CrossPointWebServerActivity::renderWifiIndicator(int right, int bottom) const {
  constexpr int BAR_COUNT = 4;
  constexpr int BAR_WIDTH = 4;
  constexpr int BAR_GAP = 2;
  constexpr int ICON_HEIGHT = 14;
  const int iconWidth = BAR_COUNT * BAR_WIDTH + (BAR_COUNT - 1) * BAR_GAP;
  const int iconLeft = right - iconWidth;
  const int iconBottom = bottom;

  const bool wifiUp = (WiFi.status() == WL_CONNECTED) && (consecutiveDisconnects == 0);
  if (wifiUp) {
    for (int i = 0; i < BAR_COUNT; i++) {
      const int barHeight = (i + 1) * ICON_HEIGHT / BAR_COUNT;
      const int x = iconLeft + i * (BAR_WIDTH + BAR_GAP);
      const int y = iconBottom - barHeight;
      if (i < lastWifiBars) {
        renderer.fillRect(x, y, BAR_WIDTH, barHeight, true);
      } else {
        renderer.drawRect(x, y, BAR_WIDTH, barHeight, true);
      }
    }
  } else {
    const int xSize = ICON_HEIGHT;
    const int x0 = right - xSize;
    const int y0 = iconBottom - xSize;
    renderer.drawLine(x0, y0, x0 + xSize, y0 + xSize, 2, true);
    renderer.drawLine(x0, y0 + xSize, x0 + xSize, y0, 2, true);
  }
}
