#include "WifiSelectionActivity.h"

#include <Board.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <WiFi.h>

#include <algorithm>
#include <map>

#include "ClockSync.h"
#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "WifiCredentialStore.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/StatusChrome.h"
#include "components/UITheme.h"
#include "components/icons/wifi.h"
#include "fontIds.h"

namespace {
constexpr int kGap = 12;
constexpr int kRadius = 16;

bool containsPoint(const Rect& rect, const int x, const int y) {
  return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

int cardHeight(const GfxRenderer& renderer) {
  return 16 + renderer.getLineHeight(UI_12_FONT_ID) + 4 + renderer.getLineHeight(UI_10_FONT_ID) + 16;
}

int listTop(const GfxRenderer& renderer) {
  return StatusChrome::contentTop(renderer) + renderer.getLineHeight(UI_12_FONT_ID) + 4 +
         renderer.getLineHeight(UI_10_FONT_ID) + 16;
}

int cardSlots(const GfxRenderer& renderer) {
  const int height = cardHeight(renderer);
  const int available = renderer.getScreenHeight() - listTop(renderer) - StatusChrome::kSide - StatusChrome::kBlockShadow;
  const int stride = height + kGap;
  return std::max(1, (available + kGap) / std::max(1, stride));
}

Rect cardRect(const GfxRenderer& renderer, const int row) {
  const int height = cardHeight(renderer);
  return Rect{StatusChrome::kSide, listTop(renderer) + row * (height + kGap),
              renderer.getScreenWidth() - StatusChrome::kSide * 2, height};
}

const char* signalWord(const int rssi) {
  if (rssi >= -50) return "Excellent";
  if (rssi >= -60) return "Good";
  if (rssi >= -70) return "Fair";
  return "Weak";
}
}  // namespace

void WifiSelectionActivity::onEnter() {
  Activity::onEnter();

  // Load saved WiFi credentials - SD card operations need lock as we use SPI
  // for both
  {
    RenderLock lock(*this);
    WIFI_STORE.loadFromFile();
  }

  // Reset state
  selectedNetworkIndex = 0;
  networks.clear();
  state = WifiSelectionState::SCANNING;
  selectedSSID.clear();
  connectedIP.clear();
  connectionError.clear();
  enteredPassword.clear();
  usedSavedPassword = false;
  savePromptSelection = 0;
  forgetPromptSelection = 0;
  autoConnecting = false;
  scanAttempt = 0;

  // Cache MAC address for display
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char macStr[64];
  snprintf(macStr, sizeof(macStr), "%s %02x-%02x-%02x-%02x-%02x-%02x", tr(STR_MAC_ADDRESS), mac[0], mac[1], mac[2],
           mac[3], mac[4], mac[5]);
  cachedMacAddress = std::string(macStr);

  // Trigger first update to show scanning message
  requestUpdate();

  // Attempt to auto-connect to the last network
  if (allowAutoConnect) {
    const std::string lastSsid = WIFI_STORE.getLastConnectedSsid();
    if (!lastSsid.empty()) {
      const auto* cred = WIFI_STORE.findCredential(lastSsid);
      if (cred) {
        LOG_DBG("WIFI", "Attempting to auto-connect to %s", lastSsid.c_str());
        selectedSSID = cred->ssid;
        enteredPassword = cred->password;
        selectedRequiresPassword = !cred->password.empty();
        usedSavedPassword = true;
        autoConnecting = true;
        attemptConnection();
        requestUpdate();
        return;
      }
    }
  }

  // Fallback to scanning
  startWifiScan();
}

void WifiSelectionActivity::onExit() {
  Activity::onExit();

  LOG_DBG("WIFI", "Free heap at onExit start: %d bytes", ESP.getFreeHeap());

  // Stop any ongoing WiFi scan
  LOG_DBG("WIFI", "Deleting WiFi scan...");
  WiFi.scanDelete();
  LOG_DBG("WIFI", "Free heap after scanDelete: %d bytes", ESP.getFreeHeap());

  // Note: We do NOT disconnect WiFi here - the parent activity
  // (CrossPointWebServerActivity) manages WiFi connection state. We just clean
  // up the scan and task.

  LOG_DBG("WIFI", "Free heap at onExit end: %d bytes", ESP.getFreeHeap());
}

void WifiSelectionActivity::startWifiScan() {
  autoConnecting = false;
  scanAttempt = 0;
  startWifiScanAttempt();
}

void WifiSelectionActivity::startWifiScanAttempt() {
  state = WifiSelectionState::SCANNING;
  networks.clear();
  requestUpdate();

  WiFi.scanDelete();
  WiFi.persistent(false);

  // Fully restart STA before scanning. This avoids stale AP/STA/off state causing empty scans on ESP32-S3.
  WiFi.mode(WIFI_OFF);
  delay(150);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.disconnect(false, false);
  delay(150);

  const bool passiveScan = scanAttempt >= 2;
  const uint32_t maxMsPerChannel = scanAttempt == 0 ? 350 : (scanAttempt == 1 ? 700 : 1000);
  const int16_t scanStart =
      WiFi.scanNetworks(true, true, passiveScan, maxMsPerChannel);  // async, include hidden AP records

  LOG_DBG("WIFI", "Scan attempt %u/%u started: result=%d passive=%d max_ms=%lu mode=%d heap=%d", scanAttempt + 1,
          MAX_SCAN_ATTEMPTS, scanStart, passiveScan, maxMsPerChannel, WiFi.getMode(), ESP.getFreeHeap());

  if (scanStart == WIFI_SCAN_FAILED && scanAttempt + 1 >= MAX_SCAN_ATTEMPTS) {
    LOG_ERR("WIFI", "WiFi scan failed to start after %u attempts", MAX_SCAN_ATTEMPTS);
    state = WifiSelectionState::NETWORK_LIST;
    requestUpdate();
  } else if (scanStart == WIFI_SCAN_FAILED) {
    scanAttempt++;
    startWifiScanAttempt();
  }
}

void WifiSelectionActivity::processWifiScanResults() {
  const int16_t scanResult = WiFi.scanComplete();

  if (scanResult == WIFI_SCAN_RUNNING) {
    // Scan still in progress
    return;
  }

  if (scanResult == WIFI_SCAN_FAILED) {
    LOG_ERR("WIFI", "WiFi scan attempt %u/%u failed", scanAttempt + 1, MAX_SCAN_ATTEMPTS);
    if (scanAttempt + 1 < MAX_SCAN_ATTEMPTS) {
      scanAttempt++;
      startWifiScanAttempt();
      return;
    }
    state = WifiSelectionState::NETWORK_LIST;
    requestUpdate();
    return;
  }

  // Scan complete, process results
  // Use a map to deduplicate networks by SSID, keeping the strongest signal
  std::map<std::string, WifiNetworkInfo> uniqueNetworks;

  for (int i = 0; i < scanResult; i++) {
    std::string ssid = WiFi.SSID(i).c_str();
    const int32_t rssi = WiFi.RSSI(i);

    // Skip hidden networks (empty SSID)
    if (ssid.empty()) {
      continue;
    }

    // Check if we've already seen this SSID
    auto it = uniqueNetworks.find(ssid);
    if (it == uniqueNetworks.end() || rssi > it->second.rssi) {
      // New network or stronger signal than existing entry
      WifiNetworkInfo network;
      network.ssid = ssid;
      network.rssi = rssi;
      network.isEncrypted = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
      network.hasSavedPassword = WIFI_STORE.hasSavedCredential(network.ssid);
      uniqueNetworks[ssid] = network;
    }
  }

  // Convert map to vector
  networks.clear();
  for (const auto& pair : uniqueNetworks) {
    // cppcheck-suppress useStlAlgorithm
    networks.push_back(pair.second);
  }

  LOG_DBG("WIFI", "WiFi scan attempt %u/%u complete: raw=%d visible=%zu", scanAttempt + 1, MAX_SCAN_ATTEMPTS,
          scanResult, networks.size());

  if (networks.empty() && scanAttempt + 1 < MAX_SCAN_ATTEMPTS) {
    scanAttempt++;
    startWifiScanAttempt();
    return;
  }

  // Sort: saved-password networks first, then by signal strength (strongest first)
  std::sort(networks.begin(), networks.end(), [](const WifiNetworkInfo& a, const WifiNetworkInfo& b) {
    if (a.hasSavedPassword != b.hasSavedPassword) {
      return a.hasSavedPassword;
    }
    return a.rssi > b.rssi;
  });

  WiFi.scanDelete();
  state = WifiSelectionState::NETWORK_LIST;
  selectedNetworkIndex = 0;
  requestUpdate();
}

void WifiSelectionActivity::selectNetwork(const int index) {
  if (index < 0 || index >= static_cast<int>(networks.size())) {
    return;
  }

  const auto& network = networks[index];
  selectedSSID = network.ssid;
  selectedRequiresPassword = network.isEncrypted;
  usedSavedPassword = false;
  enteredPassword.clear();
  autoConnecting = false;

  // Check if we have saved credentials for this network
  const auto* savedCred = WIFI_STORE.findCredential(selectedSSID);
  if (savedCred && !savedCred->password.empty()) {
    // Use saved password - connect directly
    enteredPassword = savedCred->password;
    usedSavedPassword = true;
    LOG_DBG("WiFi", "Using saved password for %s, length: %zu", selectedSSID.c_str(), enteredPassword.size());
    attemptConnection();
    return;
  }

  if (selectedRequiresPassword) {
    // Show password entry
    state = WifiSelectionState::PASSWORD_ENTRY;
    // Don't allow screen updates while changing activity
    startActivityForResult(std::make_unique<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_ENTER_WIFI_PASSWORD),
                                                                   "",  // No initial text
                                                                   64,  // Max password length
                                                                   InputType::Password),
                           [this](const ActivityResult& result) {
                             if (result.isCancelled) {
                               state = WifiSelectionState::NETWORK_LIST;
                             } else {
                               enteredPassword = std::get<KeyboardResult>(result.data).text;
                               // state will be updated in next loop iteration
                             }
                           });
  } else {
    // Connect directly for open networks
    attemptConnection();
  }
}

void WifiSelectionActivity::attemptConnection() {
  state = autoConnecting ? WifiSelectionState::AUTO_CONNECTING : WifiSelectionState::CONNECTING;
  connectionStartTime = millis();
  connectedIP.clear();
  connectionError.clear();
  requestUpdate();

  WiFi.persistent(false);  // Credentials are managed by WifiCredentialStore; suppress SDK NVS auto-connect
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true, true);  // Abort any in-progress SDK auto-connect and clear NVS-saved SSID
  delay(100);

  // Set hostname so routers show "CrossPoint-Reader-AABBCCDDEEFF" instead of "esp32-XXXXXXXXXXXX"
  String mac = WiFi.macAddress();
  mac.replace(":", "");
  String hostname = "CrossPoint-Reader-" + mac;
  WiFi.setHostname(hostname.c_str());

  if (selectedRequiresPassword && !enteredPassword.empty()) {
    WiFi.begin(selectedSSID.c_str(), enteredPassword.c_str());
  } else {
    WiFi.begin(selectedSSID.c_str());
  }
}

void WifiSelectionActivity::checkConnectionStatus() {
  if (state != WifiSelectionState::CONNECTING && state != WifiSelectionState::AUTO_CONNECTING) {
    return;
  }

  const wl_status_t status = WiFi.status();

  if (status == WL_CONNECTED) {
    // Successfully connected
    IPAddress ip = WiFi.localIP();
    char ipStr[16];
    snprintf(ipStr, sizeof(ipStr), "%d.%d.%d.%d", ip[0], ip[1], ip[2], ip[3]);
    connectedIP = ipStr;
    autoConnecting = false;

    // Save this as the last connected network - SD card operations need lock as
    // we use SPI for both
    {
      RenderLock lock(*this);
      WIFI_STORE.setLastConnectedSsid(selectedSSID);
    }

    // If we entered a new password, ask if user wants to save it
    // Otherwise, immediately complete so parent can start web server
    if (!usedSavedPassword && !enteredPassword.empty()) {
      state = WifiSelectionState::SAVE_PROMPT;
      savePromptSelection = 0;  // Default to "Yes"
      requestUpdate();
    } else {
      // Using saved password or open network - complete immediately
      LOG_DBG("WIFI",
              "Connected with saved/open credentials, "
              "completing immediately");
      onComplete(true);
    }
    return;
  }

  if (status == WL_CONNECT_FAILED || status == WL_NO_SSID_AVAIL) {
    connectionError = tr(STR_ERROR_GENERAL_FAILURE);
    if (status == WL_NO_SSID_AVAIL) {
      connectionError = tr(STR_ERROR_NETWORK_NOT_FOUND);
    }
    state = WifiSelectionState::CONNECTION_FAILED;
    requestUpdate();
    return;
  }

  // Check for timeout
  if (millis() - connectionStartTime > CONNECTION_TIMEOUT_MS) {
    WiFi.disconnect();
    connectionError = tr(STR_ERROR_CONNECTION_TIMEOUT);
    state = WifiSelectionState::CONNECTION_FAILED;
    requestUpdate();
    return;
  }
}

void WifiSelectionActivity::loop() {
  // Check scan progress
  if (state == WifiSelectionState::SCANNING) {
    processWifiScanResults();
    return;
  }

  // Check connection progress
  if (state == WifiSelectionState::CONNECTING || state == WifiSelectionState::AUTO_CONNECTING) {
    checkConnectionStatus();
    return;
  }

  if (state == WifiSelectionState::PASSWORD_ENTRY) {
    // Reach here once password entry finished in subactivity
    attemptConnection();
    return;
  }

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

  // Handle save prompt state
  if (state == WifiSelectionState::SAVE_PROMPT) {
    if (mappedInput.wasPressed(MappedInputManager::Button::Up) ||
        mappedInput.wasPressed(MappedInputManager::Button::Left)) {
      if (savePromptSelection > 0) {
        savePromptSelection--;
        requestUpdate();
      }
    } else if (mappedInput.wasPressed(MappedInputManager::Button::Down) ||
               mappedInput.wasPressed(MappedInputManager::Button::Right)) {
      if (savePromptSelection < 1) {
        savePromptSelection++;
        requestUpdate();
      }
    } else if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
      if (savePromptSelection == 0) {
        // User chose "Yes" - save the password
        RenderLock lock(*this);
        WIFI_STORE.addCredential(selectedSSID, enteredPassword);
      }
      // Complete - parent will start web server
      onComplete(true);
    } else if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
      // Skip saving, complete anyway
      onComplete(true);
    }
    return;
  }

  // Handle forget prompt state (connection failed with saved credentials)
  if (state == WifiSelectionState::FORGET_PROMPT) {
    if (mappedInput.wasPressed(MappedInputManager::Button::Up) ||
        mappedInput.wasPressed(MappedInputManager::Button::Left)) {
      if (forgetPromptSelection > 0) {
        forgetPromptSelection--;
        requestUpdate();
      }
    } else if (mappedInput.wasPressed(MappedInputManager::Button::Down) ||
               mappedInput.wasPressed(MappedInputManager::Button::Right)) {
      if (forgetPromptSelection < 1) {
        forgetPromptSelection++;
        requestUpdate();
      }
    } else if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
      if (forgetPromptSelection == 1) {
        RenderLock lock(*this);
        // User chose "Forget network" - forget the network
        WIFI_STORE.removeCredential(selectedSSID);
        // Update the network list to reflect the change
        const auto network = find_if(networks.begin(), networks.end(),
                                     [this](const WifiNetworkInfo& net) { return net.ssid == selectedSSID; });
        if (network != networks.end()) {
          network->hasSavedPassword = false;
        }
      }
      // Go back to network list (whether Cancel or Forget network was selected)
      startWifiScan();
    } else if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
      // Skip forgetting, go back to network list
      startWifiScan();
    }
    return;
  }

  // Handle connected state (should not normally be reached - connection
  // completes immediately)
  if (state == WifiSelectionState::CONNECTED) {
    // Safety fallback - immediately complete
    onComplete(true);
    return;
  }

  // Handle connection failed state
  if (state == WifiSelectionState::CONNECTION_FAILED) {
    if (mappedInput.wasPressed(MappedInputManager::Button::Back) ||
        mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
      // If we were auto-connecting or using a saved credential, offer to forget
      // the network
      if (autoConnecting || usedSavedPassword) {
        autoConnecting = false;
        state = WifiSelectionState::FORGET_PROMPT;
        forgetPromptSelection = 0;  // Default to "Cancel"
      } else {
        // Go back to network list on failure for non-saved credentials
        state = WifiSelectionState::NETWORK_LIST;
      }
      requestUpdate();
      return;
    }
  }

  // Handle network list state
  if (state == WifiSelectionState::NETWORK_LIST) {
    // Check for Back button to exit (cancel)
    if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
      onComplete(false);
      return;
    }

    // Check for Confirm button to select network or rescan
    if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
      if (!networks.empty()) {
        selectNetwork(selectedNetworkIndex);
      } else {
        startWifiScan();
      }
      return;
    }

    if (mappedInput.wasPressed(MappedInputManager::Button::Right)) {
      startWifiScan();
      return;
    }

    const bool leftPressed = mappedInput.wasPressed(MappedInputManager::Button::Left);
    if (leftPressed) {
      const bool hasSavedPassword = !networks.empty() && networks[selectedNetworkIndex].hasSavedPassword;
      if (hasSavedPassword) {
        selectedSSID = networks[selectedNetworkIndex].ssid;
        state = WifiSelectionState::FORGET_PROMPT;
        forgetPromptSelection = 0;  // Default to "Cancel"
        requestUpdate();
        return;
      }
    }

    // Handle navigation
    buttonNavigator.onNext([this] {
      selectedNetworkIndex = ButtonNavigator::nextIndex(selectedNetworkIndex, networks.size());
      requestUpdate();
    });

    buttonNavigator.onPrevious([this] {
      selectedNetworkIndex = ButtonNavigator::previousIndex(selectedNetworkIndex, networks.size());
      requestUpdate();
    });
  }
}

bool WifiSelectionActivity::onTouchTap(int16_t x, int16_t y) {
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();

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
    if (state == WifiSelectionState::SAVE_PROMPT || state == WifiSelectionState::CONNECTED) {
      onComplete(true);
    } else if (state == WifiSelectionState::FORGET_PROMPT) {
      startWifiScan();
    } else if (state == WifiSelectionState::CONNECTION_FAILED) {
      if (autoConnecting || usedSavedPassword) {
        autoConnecting = false;
        state = WifiSelectionState::FORGET_PROMPT;
        forgetPromptSelection = 0;
        requestUpdate();
      } else {
        state = WifiSelectionState::NETWORK_LIST;
        requestUpdate();
      }
    } else if (state == WifiSelectionState::NETWORK_LIST) {
      onComplete(false);
    }
    return true;
  }

  if (state == WifiSelectionState::NETWORK_LIST) {
    if (networks.empty()) {
      startWifiScan();
      return true;
    }

    const int pageItems = cardSlots(renderer);
    const int pageStartIndex = (static_cast<int>(selectedNetworkIndex) / pageItems) * pageItems;
    for (int row = 0; row < pageItems; ++row) {
      const int touchedIndex = pageStartIndex + row;
      if (touchedIndex < 0 || touchedIndex >= static_cast<int>(networks.size())) break;
      if (!containsPoint(cardRect(renderer, row), x, y)) continue;
      selectedNetworkIndex = static_cast<size_t>(touchedIndex);
      selectNetwork(touchedIndex);
      return true;
    }
    return true;
  }

  if (state == WifiSelectionState::SAVE_PROMPT) {
    const auto height = renderer.getLineHeight(UI_10_FONT_ID);
    const int top = (pageHeight - height * 3) / 2;
    const int buttonY = top + 80;
    constexpr int buttonWidth = 60;
    constexpr int buttonSpacing = 30;
    constexpr int totalWidth = buttonWidth * 2 + buttonSpacing;
    const int startX = (pageWidth - totalWidth) / 2;

    if (y >= buttonY - 8 && y <= buttonY + height + 8) {
      if (x >= startX && x < startX + buttonWidth) {
        savePromptSelection = 0;
      } else if (x >= startX + buttonWidth + buttonSpacing &&
                 x < startX + buttonWidth + buttonSpacing + buttonWidth) {
        savePromptSelection = 1;
      } else {
        return false;
      }

      if (savePromptSelection == 0) {
        RenderLock lock(*this);
        WIFI_STORE.addCredential(selectedSSID, enteredPassword);
      }
      onComplete(true);
      return true;
    }
    return false;
  }

  if (state == WifiSelectionState::FORGET_PROMPT) {
    const auto height = renderer.getLineHeight(UI_10_FONT_ID);
    const int top = (pageHeight - height * 3) / 2;
    const int buttonY = top + 80;
    constexpr int buttonWidth = 120;
    constexpr int buttonSpacing = 30;
    constexpr int totalWidth = buttonWidth * 2 + buttonSpacing;
    const int startX = (pageWidth - totalWidth) / 2;

    if (y >= buttonY - 8 && y <= buttonY + height + 8) {
      if (x >= startX && x < startX + buttonWidth) {
        forgetPromptSelection = 0;
      } else if (x >= startX + buttonWidth + buttonSpacing &&
                 x < startX + buttonWidth + buttonSpacing + buttonWidth) {
        forgetPromptSelection = 1;
      } else {
        return false;
      }

      if (forgetPromptSelection == 1) {
        RenderLock lock(*this);
        WIFI_STORE.removeCredential(selectedSSID);
        const auto network =
            find_if(networks.begin(), networks.end(), [this](const WifiNetworkInfo& net) { return net.ssid == selectedSSID; });
        if (network != networks.end()) {
          network->hasSavedPassword = false;
        }
      }
      startWifiScan();
      return true;
    }
    return false;
  }

  if (state == WifiSelectionState::CONNECTED) {
    onComplete(true);
    return true;
  }

  if (state == WifiSelectionState::CONNECTION_FAILED) {
    if (autoConnecting || usedSavedPassword) {
      autoConnecting = false;
      state = WifiSelectionState::FORGET_PROMPT;
      forgetPromptSelection = 0;
    } else {
      state = WifiSelectionState::NETWORK_LIST;
    }
    requestUpdate();
    return true;
  }

  return false;
}

std::string WifiSelectionActivity::getSignalStrengthIndicator(const int32_t rssi) const {
  // Convert RSSI to signal bars representation
  if (rssi >= -50) {
    return "||||";  // Excellent
  }
  if (rssi >= -60) {
    return " |||";  // Good
  }
  if (rssi >= -70) {
    return "  ||";  // Fair
  }
  return "   |";  // Very weak
}

void WifiSelectionActivity::render(RenderLock&&) {
  // Don't render if we're in PASSWORD_ENTRY state - we're just transitioning
  // from the keyboard subactivity back to the main activity
  if (state == WifiSelectionState::PASSWORD_ENTRY) {
    return;
  }

  renderer.clearScreen();

  const auto pageWidth = renderer.getScreenWidth();
  StatusChrome::drawBackButton(renderer, StatusChrome::statusBackButton(renderer));
  StatusChrome::drawRightCluster(renderer, pageWidth);
  StatusChrome::drawRule(renderer, pageWidth);
  renderer.drawText(UI_12_FONT_ID, StatusChrome::kSide, StatusChrome::contentTop(renderer), tr(STR_WIFI_NETWORKS), true,
                    EpdFontFamily::BOLD);
  char countStr[48];
  snprintf(countStr, sizeof(countStr), tr(STR_NETWORKS_FOUND), networks.size());
  const int pages = networks.empty() ? 1 : (static_cast<int>(networks.size()) + cardSlots(renderer) - 1) / cardSlots(renderer);
  const int page = networks.empty() ? 1 : static_cast<int>(selectedNetworkIndex) / cardSlots(renderer) + 1;
  std::string subtitle = countStr;
  if (state == WifiSelectionState::NETWORK_LIST && pages > 1) {
    subtitle += "  " + std::to_string(page) + " / " + std::to_string(pages);
  }
  const std::string subtitleShown =
      renderer.truncatedText(UI_10_FONT_ID, subtitle.c_str(), pageWidth - StatusChrome::kSide * 2);
  renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide,
                    StatusChrome::contentTop(renderer) + renderer.getLineHeight(UI_12_FONT_ID) + 4, subtitleShown.c_str());

  switch (state) {
    case WifiSelectionState::AUTO_CONNECTING:
      renderConnecting();
      break;
    case WifiSelectionState::SCANNING:
      renderConnecting();  // Reuse connecting screen with different message
      break;
    case WifiSelectionState::NETWORK_LIST:
      renderNetworkList();
      break;
    case WifiSelectionState::CONNECTING:
      renderConnecting();
      break;
    case WifiSelectionState::CONNECTED:
      renderConnected();
      break;
    case WifiSelectionState::SAVE_PROMPT:
      renderSavePrompt();
      break;
    case WifiSelectionState::CONNECTION_FAILED:
      renderConnectionFailed();
      break;
    case WifiSelectionState::FORGET_PROMPT:
      renderForgetPrompt();
      break;
    case WifiSelectionState::PASSWORD_ENTRY:
      break;
  }

  if (brightnessOpen) {
    StatusChrome::drawBrightnessModal(renderer, StatusChrome::brightnessModal(pageWidth, renderer.getScreenHeight()));
  }
  renderer.displayBuffer();
}

void WifiSelectionActivity::renderNetworkList() const {
  if (networks.empty()) {
    renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, listTop(renderer), tr(STR_NO_NETWORKS));
    renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, listTop(renderer) + renderer.getLineHeight(UI_10_FONT_ID) + 8,
                      tr(STR_PRESS_OK_SCAN));
    return;
  }

  const int pageItems = cardSlots(renderer);
  const int pageStart = (static_cast<int>(selectedNetworkIndex) / pageItems) * pageItems;
  const int pageEnd = std::min(pageStart + pageItems, static_cast<int>(networks.size()));
  for (int index = pageStart; index < pageEnd; ++index) {
    const WifiNetworkInfo& network = networks[static_cast<size_t>(index)];
    const Rect card = cardRect(renderer, index - pageStart);
    const bool focused = static_cast<size_t>(index) == selectedNetworkIndex;
    StatusChrome::drawBlockShadow(renderer, card.x, card.y, card.width, card.height, kRadius);
    renderer.fillRoundedRect(card.x, card.y, card.width, card.height, kRadius, Color::White);
    renderer.drawRoundedRect(card.x, card.y, card.width, card.height, focused ? 3 : 2, kRadius, true);
    renderer.drawIcon(WifiIcon, card.x + 16, card.y + (card.height - 32) / 2, 32, 32);
    const int textX = card.x + 16 + 32 + 12;
    const int textW = std::max(24, card.x + card.width - 16 - textX);
    const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
    const int blockH = titleH + 4 + renderer.getLineHeight(UI_10_FONT_ID);
    int textY = card.y + (card.height - blockH) / 2;
    const std::string name = renderer.truncatedText(UI_12_FONT_ID, network.ssid.c_str(), textW, EpdFontFamily::BOLD);
    renderer.drawText(UI_12_FONT_ID, textX, textY, name.c_str(), true, EpdFontFamily::BOLD);
    std::string detail = network.isEncrypted ? "Secured" : "Open";
    if (network.hasSavedPassword) detail = std::string("Saved · ") + detail;
    detail += std::string(" · ") + signalWord(network.rssi);
    textY += titleH + 4;
    const std::string shown = renderer.truncatedText(UI_10_FONT_ID, detail.c_str(), textW);
    renderer.drawText(UI_10_FONT_ID, textX, textY, shown.c_str());
  }
}

void WifiSelectionActivity::renderConnecting() const {
  const auto pageHeight = renderer.getScreenHeight();
  const auto height = renderer.getLineHeight(UI_10_FONT_ID);
  const auto top = (pageHeight - height) / 2;

  if (state == WifiSelectionState::SCANNING) {
    renderer.drawCenteredText(UI_10_FONT_ID, top, tr(STR_SCANNING));
  } else {
    renderer.drawCenteredText(UI_12_FONT_ID, top - 40, tr(STR_CONNECTING), true, EpdFontFamily::BOLD);

    std::string ssidInfo = std::string(tr(STR_TO_PREFIX)) + selectedSSID;
    if (ssidInfo.length() > 25) {
      ssidInfo.replace(22, ssidInfo.length() - 22, "...");
    }
    renderer.drawCenteredText(UI_10_FONT_ID, top, ssidInfo.c_str());
  }
}

void WifiSelectionActivity::renderConnected() const {
  const auto pageHeight = renderer.getScreenHeight();
  const auto height = renderer.getLineHeight(UI_10_FONT_ID);
  const auto top = (pageHeight - height * 4) / 2;

  renderer.drawCenteredText(UI_12_FONT_ID, top - 30, tr(STR_CONNECTED), true, EpdFontFamily::BOLD);

  std::string ssidInfo = std::string(tr(STR_NETWORK_PREFIX)) + selectedSSID;
  if (ssidInfo.length() > 28) {
    ssidInfo.replace(25, ssidInfo.length() - 25, "...");
  }
  renderer.drawCenteredText(UI_10_FONT_ID, top + 10, ssidInfo.c_str());

  const std::string ipInfo = std::string(tr(STR_IP_ADDRESS_PREFIX)) + connectedIP;
  renderer.drawCenteredText(UI_10_FONT_ID, top + 40, ipInfo.c_str());

  // Use centralized button hints
  const auto labels = mappedInput.mapLabels("", tr(STR_DONE), "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void WifiSelectionActivity::renderSavePrompt() const {
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  const auto height = renderer.getLineHeight(UI_10_FONT_ID);
  const auto top = (pageHeight - height * 3) / 2;

  renderer.drawCenteredText(UI_12_FONT_ID, top - 40, tr(STR_CONNECTED), true, EpdFontFamily::BOLD);

  std::string ssidInfo = std::string(tr(STR_NETWORK_PREFIX)) + selectedSSID;
  if (ssidInfo.length() > 28) {
    ssidInfo.replace(25, ssidInfo.length() - 25, "...");
  }
  renderer.drawCenteredText(UI_10_FONT_ID, top, ssidInfo.c_str());

  renderer.drawCenteredText(UI_10_FONT_ID, top + 40, tr(STR_SAVE_PASSWORD));

  // Draw Yes/No buttons
  const int buttonY = top + 80;
  constexpr int buttonWidth = 60;
  constexpr int buttonSpacing = 30;
  constexpr int totalWidth = buttonWidth * 2 + buttonSpacing;
  const int startX = (pageWidth - totalWidth) / 2;

  // Draw "Yes" button
  if (savePromptSelection == 0) {
    std::string text = "[" + std::string(tr(STR_YES)) + "]";
    renderer.drawText(UI_10_FONT_ID, startX, buttonY, text.c_str());
  } else {
    renderer.drawText(UI_10_FONT_ID, startX + 4, buttonY, tr(STR_YES));
  }

  // Draw "No" button
  if (savePromptSelection == 1) {
    std::string text = "[" + std::string(tr(STR_NO)) + "]";
    renderer.drawText(UI_10_FONT_ID, startX + buttonWidth + buttonSpacing, buttonY, text.c_str());
  } else {
    renderer.drawText(UI_10_FONT_ID, startX + buttonWidth + buttonSpacing + 4, buttonY, tr(STR_NO));
  }

  // Use centralized button hints
  const auto labels = mappedInput.mapLabels(tr(STR_CANCEL), tr(STR_SELECT), tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void WifiSelectionActivity::renderConnectionFailed() const {
  const auto pageHeight = renderer.getScreenHeight();
  const auto height = renderer.getLineHeight(UI_10_FONT_ID);
  const auto top = (pageHeight - height * 2) / 2;

  renderer.drawCenteredText(UI_12_FONT_ID, top - 20, tr(STR_CONNECTION_FAILED), true, EpdFontFamily::BOLD);
  renderer.drawCenteredText(UI_10_FONT_ID, top + 20, connectionError.c_str());

  // Use centralized button hints
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_DONE), "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void WifiSelectionActivity::renderForgetPrompt() const {
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  const auto height = renderer.getLineHeight(UI_10_FONT_ID);
  const auto top = (pageHeight - height * 3) / 2;

  renderer.drawCenteredText(UI_12_FONT_ID, top - 40, tr(STR_FORGET_NETWORK), true, EpdFontFamily::BOLD);

  std::string ssidInfo = std::string(tr(STR_NETWORK_PREFIX)) + selectedSSID;
  if (ssidInfo.length() > 28) {
    ssidInfo.replace(25, ssidInfo.length() - 25, "...");
  }
  renderer.drawCenteredText(UI_10_FONT_ID, top, ssidInfo.c_str());

  renderer.drawCenteredText(UI_10_FONT_ID, top + 40, tr(STR_FORGET_AND_REMOVE));

  // Draw Cancel/Forget network buttons
  const int buttonY = top + 80;
  constexpr int buttonWidth = 120;
  constexpr int buttonSpacing = 30;
  constexpr int totalWidth = buttonWidth * 2 + buttonSpacing;
  const int startX = (pageWidth - totalWidth) / 2;

  // Draw "Cancel" button
  if (forgetPromptSelection == 0) {
    std::string text = "[" + std::string(tr(STR_CANCEL)) + "]";
    renderer.drawText(UI_10_FONT_ID, startX, buttonY, text.c_str());
  } else {
    renderer.drawText(UI_10_FONT_ID, startX + 4, buttonY, tr(STR_CANCEL));
  }

  // Draw "Forget network" button
  if (forgetPromptSelection == 1) {
    std::string text = "[" + std::string(tr(STR_FORGET_BUTTON)) + "]";
    renderer.drawText(UI_10_FONT_ID, startX + buttonWidth + buttonSpacing, buttonY, text.c_str());
  } else {
    renderer.drawText(UI_10_FONT_ID, startX + buttonWidth + buttonSpacing + 4, buttonY, tr(STR_FORGET_BUTTON));
  }

  // Use centralized button hints
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void WifiSelectionActivity::onComplete(const bool connected) {
  if (connected) {
    // Opportunistically refresh system time whenever the user successfully
    // joins WiFi. This keeps RTC drift bounded without adding a separate
    // "sync clock" workflow to the UI.
    (void)ClockSync::syncWithNtp(8000, false);
  }

  ActivityResult result;
  result.isCancelled = !connected;
  if (connected) {
    result.data = WifiResult{true, selectedSSID, connectedIP};
  }
  setResult(std::move(result));
  finish();
}
