#include "BleRemoteActivity.h"

#include <Board.h>
#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "components/StatusChrome.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {

constexpr uint32_t kScanSeconds = 6;
constexpr uint32_t kConnectTimeoutMs = 35000;
constexpr uint32_t kCaptureTimeoutMs = 30000;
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
  if (rssi >= -55) return "Strong";
  if (rssi >= -70) return "Good";
  if (rssi >= -85) return "Fair";
  return "Weak";
}

void drawCard(GfxRenderer& renderer, const Rect& card, const bool focused, const std::string& title,
              const std::string& detail) {
  StatusChrome::drawBlockShadow(renderer, card.x, card.y, card.width, card.height, kRadius);
  renderer.fillRoundedRect(card.x, card.y, card.width, card.height, kRadius, Color::White);
  renderer.drawRoundedRect(card.x, card.y, card.width, card.height, focused ? 3 : 2, kRadius, true);
  const int textX = card.x + 18;
  const int textW = std::max(24, card.width - 36);
  const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
  const int blockH = titleH + 4 + renderer.getLineHeight(UI_10_FONT_ID);
  int textY = card.y + (card.height - blockH) / 2;
  const std::string name = renderer.truncatedText(UI_12_FONT_ID, title.c_str(), textW, EpdFontFamily::BOLD);
  renderer.drawText(UI_12_FONT_ID, textX, textY, name.c_str(), true, EpdFontFamily::BOLD);
  textY += titleH + 4;
  const std::string shown = renderer.truncatedText(UI_10_FONT_ID, detail.c_str(), textW);
  renderer.drawText(UI_10_FONT_ID, textX, textY, shown.c_str());
}

bool packetsOverlap(const std::vector<std::vector<uint8_t>>& a, const std::vector<std::vector<uint8_t>>& b) {
  if (a.empty() || b.empty()) return false;
  int shared = 0;
  for (const auto& packet : a) {
    for (const auto& other : b) {
      if (packet == other) {
        ++shared;
        break;
      }
    }
  }
  return shared == static_cast<int>(a.size()) && shared == static_cast<int>(b.size());
}

}  // namespace

void BleRemoteActivity::onEnter() {
  Activity::onEnter();
  brightnessOpen = false;
  selectedIndex = 0;
  bindSide = 0;
  bindNotice.clear();
  connectThenBind = false;
  setStep(Step::Menu);
  requestUpdate();
}

void BleRemoteActivity::onExit() {
  if (BLE_PAGE_TURNER.sessionEnabled() && BLE_PAGE_TURNER.binding().paired()) {
    BLE_PAGE_TURNER.keepAlive();
  } else {
    BLE_PAGE_TURNER.disconnectRemote();
  }
  SETTINGS.saveToFile();
  Activity::onExit();
}

void BleRemoteActivity::setStep(const Step next) {
  step = next;
  stepStartMs = millis();
}

void BleRemoteActivity::goMenu() {
  BLE_PAGE_TURNER.abortScan();
  if (BLE_PAGE_TURNER.sessionEnabled() && BLE_PAGE_TURNER.binding().paired()) {
    BLE_PAGE_TURNER.keepAlive();
  } else {
    BLE_PAGE_TURNER.disconnectRemote();
  }
  selectedIndex = 0;
  bindSide = 0;
  bindNotice.clear();
  connectThenBind = false;
  setStep(Step::Menu);
  requestUpdate();
}

std::string BleRemoteActivity::boundLabel() const {
  const BleBinding& b = BLE_PAGE_TURNER.binding();
  if (!b.paired()) return tr(STR_BLE_NOT_SET);
  if (!b.name.empty()) return b.name;
  return b.address;
}

std::string BleRemoteActivity::bindDetail(const bool forward) const {
  const BleBinding& b = BLE_PAGE_TURNER.binding();
  const auto& packets = forward ? b.forwardPackets : b.backPackets;
  const auto& report = forward ? b.forwardReport : b.backReport;
  if (packets.empty()) return tr(STR_BLE_NOT_SET);
  if (!report.empty() && report[0] == 0xB1) {
    char buf[48];
    snprintf(buf, sizeof(buf), "%s · %d packets", tr(STR_BLE_CAPTURED), static_cast<int>(packets.size()));
    return buf;
  }
  return tr(STR_BLE_CAPTURED);
}

void BleRemoteActivity::startScan() {
  setStep(Step::Scanning);
  selectedIndex = 0;
  lastScanSecondsLeft = -1;
  BLE_PAGE_TURNER.startScan(kScanSeconds);
  requestUpdate();
}

void BleRemoteActivity::startTest() {
  const BleBinding& b = BLE_PAGE_TURNER.binding();
  if (!b.bound()) return;
  BLE_PAGE_TURNER.clearReports();
  BLE_PAGE_TURNER.resetReportStats();
  if (BLE_PAGE_TURNER.connected()) {
    BLE_PAGE_TURNER.keepLinkForTest();
  } else {
    BLE_PAGE_TURNER.connectForTest(b.address, b.addrType);
  }
  lastTestForward = 0;
  lastTestBack = 0;
  lastTestUnknown = 0;
  lastReportCount = -1;
  setStep(Step::Testing);
  requestUpdate();
}

void BleRemoteActivity::startBind() {
  const BleBinding& b = BLE_PAGE_TURNER.binding();
  if (!b.paired()) return;
  pendingAddress = b.address;
  pendingAddrType = b.addrType;
  pendingName = b.name;
  bindSide = 0;
  bindNotice.clear();
  BLE_PAGE_TURNER.clearReports();
  BLE_PAGE_TURNER.resetReportStats();
  if (BLE_PAGE_TURNER.connected()) {
    BLE_PAGE_TURNER.keepLinkForBind();
    setStep(Step::Bind);
  } else {
    connectThenBind = true;
    lastConnectSecondsLeft = -1;
    setStep(Step::Connecting);
    BLE_PAGE_TURNER.beginBindSession();
  }
  requestUpdate();
}

void BleRemoteActivity::beginConnect(const BlePageTurner::BleScanEntry& entry) {
  pendingAddress = entry.address;
  pendingAddrType = entry.addrType;
  pendingName = entry.name;
  connectThenBind = true;
  lastConnectSecondsLeft = -1;
  setStep(Step::Connecting);
  BLE_PAGE_TURNER.clearReports();
  BLE_PAGE_TURNER.connectRemote(entry.address, entry.addrType);
  requestUpdate();
}

void BleRemoteActivity::savePairing() {
  BleBinding b = BLE_PAGE_TURNER.binding();
  if (b.address != pendingAddress) {
    b.forwardCharUuid.clear();
    b.forwardReport.clear();
    b.forwardPackets.clear();
    b.hasForward = false;
    b.backCharUuid.clear();
    b.backReport.clear();
    b.backPackets.clear();
    b.hasBack = false;
  }
  b.address = pendingAddress;
  b.addrType = pendingAddrType;
  b.name = pendingName;
  BLE_PAGE_TURNER.applyBinding(b);
}

void BleRemoteActivity::armBind(const int side) {
  bindSide = side;
  bindNotice.clear();
  BLE_PAGE_TURNER.clearReports();
  BLE_PAGE_TURNER.resetReportStats();
  lastReportCount = -1;
  setStep(Step::WaitBind);
  requestUpdate();
}

void BleRemoteActivity::activateMenu() {
  if (selectedIndex == 0) {
    if (BLE_PAGE_TURNER.sessionEnabled()) {
      BLE_PAGE_TURNER.disableForSleep();
    } else if (BLE_PAGE_TURNER.binding().paired()) {
      BLE_PAGE_TURNER.enableUntilSleep();
    } else {
      startScan();
      return;
    }
    requestUpdate();
    return;
  }
  if (selectedIndex == 1) {
    startScan();
    return;
  }
  if (selectedIndex == 2) {
    startBind();
    return;
  }
  if (selectedIndex == 3) {
    if (!BLE_PAGE_TURNER.binding().paired()) return;
    BLE_PAGE_TURNER.enableUntilSleep();
    requestUpdate();
    return;
  }
  if (selectedIndex == 4) {
    if (BLE_PAGE_TURNER.binding().bound()) startTest();
    return;
  }
  BleBinding empty;
  BLE_PAGE_TURNER.applyBinding(empty);
  BLE_PAGE_TURNER.deleteBonds();
  BLE_PAGE_TURNER.disconnectRemote();
  selectedIndex = 0;
  requestUpdate();
}

bool BleRemoteActivity::pollCapture() {
  BleReportCapture cap;
  if (!BLE_PAGE_TURNER.takeReport(cap)) return false;
  if (step != Step::WaitBind || bindSide == 0) return false;

  BleBinding b = BLE_PAGE_TURNER.binding();
  const auto& other = bindSide == 1 ? b.backPackets : b.forwardPackets;
  if (packetsOverlap(cap.packets, other)) {
    bindNotice = tr(STR_BLE_SAME_BUTTON);
    requestUpdate();
    return false;
  }

  if (bindSide == 1) {
    b.serviceUuid = cap.serviceUuid;
    b.forwardCharUuid = cap.charUuid;
    b.forwardReport = cap.data;
    b.forwardPackets = cap.packets;
    b.hasForward = !b.forwardPackets.empty();
  } else {
    b.backCharUuid = cap.charUuid;
    b.backReport = cap.data;
    b.backPackets = cap.packets;
    b.hasBack = !b.backPackets.empty();
  }
  BLE_PAGE_TURNER.applyBinding(b);
  bindSide = 0;
  bindNotice = cap.summary;
  setStep(Step::Bind);
  requestUpdate();
  return true;
}

void BleRemoteActivity::loop() {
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

  switch (step) {
    case Step::Menu: {
      const int count = menuCount();
      buttonNavigator.onNext([this, count] {
        selectedIndex = ButtonNavigator::nextIndex(selectedIndex, count);
        requestUpdate();
      });
      buttonNavigator.onPrevious([this, count] {
        selectedIndex = ButtonNavigator::previousIndex(selectedIndex, count);
        requestUpdate();
      });
      if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
        activateMenu();
      } else if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
        finish();
      } else {
        static bool lastMenuRadio = false;
        static bool lastMenuConnected = false;
        static bool lastMenuSession = false;
        const bool radio = BLE_PAGE_TURNER.radioOn();
        const bool connected = BLE_PAGE_TURNER.connected();
        const bool session = BLE_PAGE_TURNER.sessionEnabled();
        if (radio != lastMenuRadio || connected != lastMenuConnected || session != lastMenuSession) {
          lastMenuRadio = radio;
          lastMenuConnected = connected;
          lastMenuSession = session;
          requestUpdate();
        }
      }
      break;
    }

    case Step::Scanning: {
      if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
        goMenu();
        break;
      }
      const int elapsedS = static_cast<int>((millis() - stepStartMs) / 1000);
      const int remainingS = elapsedS < static_cast<int>(kScanSeconds) ? static_cast<int>(kScanSeconds) - elapsedS : 0;
      if (remainingS != lastScanSecondsLeft) {
        lastScanSecondsLeft = remainingS;
        requestUpdate();
      }
      if (BLE_PAGE_TURNER.scanDone() || elapsedS >= static_cast<int>(kScanSeconds) + 3) {
        if (!BLE_PAGE_TURNER.scanDone()) BLE_PAGE_TURNER.abortScan();
        selectedIndex = 0;
        setStep(Step::DeviceList);
        requestUpdate();
      }
      break;
    }

    case Step::DeviceList: {
      const auto results = BLE_PAGE_TURNER.scanResults();
      const int count = static_cast<int>(results.size());
      if (count > 0) {
        buttonNavigator.onNext([this, count] {
          selectedIndex = ButtonNavigator::nextIndex(selectedIndex, count);
          requestUpdate();
        });
        buttonNavigator.onPrevious([this, count] {
          selectedIndex = ButtonNavigator::previousIndex(selectedIndex, count);
          requestUpdate();
        });
      }
      if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
        if (count > 0) {
          beginConnect(results[static_cast<size_t>(selectedIndex)]);
        } else {
          startScan();
        }
      } else if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
        goMenu();
      }
      break;
    }

    case Step::Connecting: {
      if (BLE_PAGE_TURNER.connected()) {
        if (connectThenBind) {
          savePairing();
          BLE_PAGE_TURNER.keepLinkForBind();
          bindSide = 0;
          bindNotice.clear();
          setStep(Step::Bind);
        } else {
          setStep(Step::Testing);
        }
        requestUpdate();
      } else if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
        goMenu();
      } else if (millis() - stepStartMs > kConnectTimeoutMs) {
        BLE_PAGE_TURNER.disconnectRemote();
        setStep(Step::Failed);
        requestUpdate();
      } else {
        const int elapsedS = static_cast<int>((millis() - stepStartMs) / 1000);
        const int remainingS =
            kConnectTimeoutMs / 1000 > static_cast<uint32_t>(elapsedS) ? static_cast<int>(kConnectTimeoutMs / 1000) - elapsedS
                                                                      : 0;
        if (remainingS != lastConnectSecondsLeft) {
          lastConnectSecondsLeft = remainingS;
          requestUpdate();
        }
      }
      break;
    }

    case Step::Bind: {
      if (mappedInput.wasPressed(MappedInputManager::Button::PageForward) ||
          mappedInput.wasReleased(MappedInputManager::Button::PageForward)) {
        armBind(1);
        break;
      }
      if (mappedInput.wasPressed(MappedInputManager::Button::PageBack) ||
          mappedInput.wasReleased(MappedInputManager::Button::PageBack)) {
        armBind(2);
        break;
      }
      buttonNavigator.onNext([this] {
        selectedIndex = ButtonNavigator::nextIndex(selectedIndex, 2);
        requestUpdate();
      });
      buttonNavigator.onPrevious([this] {
        selectedIndex = ButtonNavigator::previousIndex(selectedIndex, 2);
        requestUpdate();
      });
      if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
        armBind(selectedIndex == 0 ? 1 : 2);
      } else if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
        goMenu();
      } else if (!BLE_PAGE_TURNER.connected() && millis() - stepStartMs > kConnectTimeoutMs) {
        setStep(Step::Failed);
        requestUpdate();
      } else if (millis() - lastReportUiMs > 2000) {
        lastReportCount = BLE_PAGE_TURNER.notifyCount();
        lastReportUiMs = millis();
        requestUpdate();
      }
      break;
    }

    case Step::WaitBind:
      if (!pollCapture()) {
        if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
          bindSide = 0;
          setStep(Step::Bind);
          requestUpdate();
        } else if (millis() - stepStartMs > kCaptureTimeoutMs) {
          bindSide = 0;
          bindNotice = tr(STR_BLE_WAITING);
          setStep(Step::Bind);
          requestUpdate();
        } else if (millis() - lastReportUiMs > 2000) {
          lastReportCount = BLE_PAGE_TURNER.notifyCount();
          lastReportUiMs = millis();
          requestUpdate();
        }
      }
      break;

    case Step::Testing: {
      if (!BLE_PAGE_TURNER.connected()) {
        if (millis() - stepStartMs > kConnectTimeoutMs) {
          setStep(Step::Failed);
          requestUpdate();
        } else if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
          goMenu();
        }
        break;
      }
      const BlePageTurner::BleTestResult r = BLE_PAGE_TURNER.testResult();
      if (r.forwardMatches != lastTestForward || r.backMatches != lastTestBack || r.unknownReports != lastTestUnknown ||
          millis() - lastReportUiMs > 2000) {
        lastTestForward = r.forwardMatches;
        lastTestBack = r.backMatches;
        lastTestUnknown = r.unknownReports;
        lastReportCount = BLE_PAGE_TURNER.notifyCount();
        lastReportUiMs = millis();
        requestUpdate();
      }
      if (mappedInput.wasPressed(MappedInputManager::Button::Confirm) ||
          mappedInput.wasPressed(MappedInputManager::Button::Back)) {
        goMenu();
      }
      break;
    }

    case Step::Failed:
      if (mappedInput.wasPressed(MappedInputManager::Button::Confirm) ||
          mappedInput.wasPressed(MappedInputManager::Button::Back)) {
        goMenu();
      }
      break;
  }
}

bool BleRemoteActivity::onTouchTap(const int16_t x, const int16_t y) {
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();

  if (brightnessOpen) {
    const StatusChrome::BrightnessModal modal = StatusChrome::brightnessModal(pageWidth, pageHeight);
    if (!StatusChrome::handleBrightnessModalTap(modal, x, y)) brightnessOpen = false;
    requestUpdate();
    return true;
  }
  if (Board::capabilities().hasBacklight && containsPoint(StatusChrome::backlightHitRect(renderer, pageWidth), x, y)) {
    brightnessOpen = true;
    requestUpdate();
    return true;
  }
  if (containsPoint(StatusChrome::statusBackButton(renderer), x, y)) {
    if (step == Step::Menu) finish();
    else if (step == Step::WaitBind) {
      bindSide = 0;
      setStep(Step::Bind);
      requestUpdate();
    } else {
      goMenu();
    }
    return true;
  }

  if (step == Step::Menu) {
    const int slots = cardSlots(renderer);
    const int pageStart = (selectedIndex / slots) * slots;
    for (int i = 0; i < menuCount(); ++i) {
      if (i < pageStart || i >= pageStart + slots) continue;
      if (!containsPoint(cardRect(renderer, i - pageStart), x, y)) continue;
      selectedIndex = i;
      activateMenu();
      return true;
    }
    return false;
  }

  if (step == Step::Bind) {
    if (containsPoint(cardRect(renderer, 0), x, y)) {
      selectedIndex = 0;
      armBind(1);
      return true;
    }
    if (containsPoint(cardRect(renderer, 1), x, y)) {
      selectedIndex = 1;
      armBind(2);
      return true;
    }
    return false;
  }

  if (step == Step::DeviceList) {
    const auto results = BLE_PAGE_TURNER.scanResults();
    const int count = static_cast<int>(results.size());
    if (count <= 0) {
      startScan();
      return true;
    }
    const int slots = cardSlots(renderer);
    const int pageStart = (selectedIndex / slots) * slots;
    for (int i = pageStart; i < count && i < pageStart + slots; ++i) {
      if (!containsPoint(cardRect(renderer, i - pageStart), x, y)) continue;
      selectedIndex = i;
      beginConnect(results[static_cast<size_t>(i)]);
      return true;
    }
  }
  return false;
}

void BleRemoteActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();

  StatusChrome::drawBackButton(renderer, StatusChrome::statusBackButton(renderer));
  StatusChrome::drawRightCluster(renderer, pageWidth);
  StatusChrome::drawRule(renderer, pageWidth);
  renderer.drawText(UI_12_FONT_ID, StatusChrome::kSide, StatusChrome::contentTop(renderer), tr(STR_BLUETOOTH_PAGE_TURNER),
                    true, EpdFontFamily::BOLD);

  auto drawHints = [this](const char* back, const char* confirm) {
    const auto labels = mappedInput.mapLabels(back, confirm, tr(STR_DIR_UP), tr(STR_DIR_DOWN));
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  };

  const int subtitleY = StatusChrome::contentTop(renderer) + renderer.getLineHeight(UI_12_FONT_ID) + 4;

  switch (step) {
    case Step::Menu: {
      renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, subtitleY, boundLabel().c_str());
      const int slots = cardSlots(renderer);
      const int pageStart = (selectedIndex / slots) * slots;
      const std::string titles[6] = {tr(STR_BLUETOOTH), tr(STR_BLE_PAIR_REMOTE), tr(STR_BLE_BIND_BUTTONS),
                                     tr(STR_BLE_CONNECT), tr(STR_BLE_TEST_REMOTE), tr(STR_BLE_FORGET_REMOTE)};
      const std::string details[6] = {
          BLE_PAGE_TURNER.sessionEnabled() ? tr(STR_STATE_ON) : tr(STR_STATE_OFF),
          boundLabel(),
          BLE_PAGE_TURNER.binding().bound() ? tr(STR_BLE_CAPTURED) : tr(STR_BLE_NOT_SET),
          BLE_PAGE_TURNER.connected() ? tr(STR_BLE_CONNECTED) : boundLabel(),
          tr(STR_BLE_TEST_PENDING),
          tr(STR_BLE_REMOTE)};
      for (int i = pageStart; i < menuCount() && i < pageStart + slots; ++i) {
        drawCard(renderer, cardRect(renderer, i - pageStart), i == selectedIndex, titles[i], details[i]);
      }
      drawHints(tr(STR_BACK), tr(STR_SELECT));
      break;
    }

    case Step::Scanning: {
      renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, subtitleY, tr(STR_BLE_SCANNING));
      const int elapsedS = static_cast<int>((millis() - stepStartMs) / 1000);
      const int remainingS = elapsedS < static_cast<int>(kScanSeconds) ? static_cast<int>(kScanSeconds) - elapsedS : 0;
      char progress[48];
      snprintf(progress, sizeof(progress), tr(STR_BLE_CONNECT_COUNTDOWN), remainingS);
      renderer.drawCenteredText(UI_12_FONT_ID, pageHeight / 2 - 12, tr(STR_BLE_SCANNING), true, EpdFontFamily::BOLD);
      renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 + 20, progress);
      drawHints(tr(STR_CANCEL), "");
      break;
    }

    case Step::DeviceList: {
      const auto results = BLE_PAGE_TURNER.scanResults();
      char countStr[48];
      snprintf(countStr, sizeof(countStr), "%d found", static_cast<int>(results.size()));
      renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, subtitleY, countStr);
      if (results.empty()) {
        renderer.drawCenteredText(UI_12_FONT_ID, pageHeight / 2 - 10, tr(STR_BLE_NO_REMOTES), true, EpdFontFamily::BOLD);
        renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 + 22, tr(STR_BLE_SCAN));
      } else {
        const int slots = cardSlots(renderer);
        const int pageStart = (selectedIndex / slots) * slots;
        const int pageEnd = std::min(pageStart + slots, static_cast<int>(results.size()));
        for (int i = pageStart; i < pageEnd; ++i) {
          const auto& e = results[static_cast<size_t>(i)];
          const std::string title = e.name.empty() ? e.address : e.name;
          std::string detail = e.address;
          if (e.advertisesHid) detail += " · HID";
          detail += " · ";
          detail += signalWord(e.rssi);
          drawCard(renderer, cardRect(renderer, i - pageStart), i == selectedIndex, title, detail);
        }
      }
      drawHints(tr(STR_BACK), results.empty() ? tr(STR_BLE_SCAN) : tr(STR_BLE_CONNECT));
      break;
    }

    case Step::Connecting: {
      renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, subtitleY,
                        pendingName.empty() ? pendingAddress.c_str() : pendingName.c_str());
      const int elapsedS = static_cast<int>((millis() - stepStartMs) / 1000);
      const int remainingS =
          kConnectTimeoutMs / 1000 > static_cast<uint32_t>(elapsedS) ? static_cast<int>(kConnectTimeoutMs / 1000) - elapsedS
                                                                    : 0;
      char progress[32];
      snprintf(progress, sizeof(progress), tr(STR_BLE_CONNECT_COUNTDOWN), remainingS);
      renderer.drawCenteredText(UI_12_FONT_ID, pageHeight / 2 - 12, tr(STR_CONNECTING), true, EpdFontFamily::BOLD);
      renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 + 20, progress);
      drawHints(tr(STR_CANCEL), "");
      break;
    }

    case Step::Bind: {
      renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, subtitleY, tr(STR_BLE_BIND_HINT));
      drawCard(renderer, cardRect(renderer, 0), selectedIndex == 0, tr(STR_BLE_PAGE_FORWARD), bindDetail(true));
      drawCard(renderer, cardRect(renderer, 1), selectedIndex == 1, tr(STR_BLE_PAGE_BACK), bindDetail(false));
      char link[80];
      snprintf(link, sizeof(link), "%s · sub %d · ack %d · notifies %d",
               BLE_PAGE_TURNER.connected() ? (BLE_PAGE_TURNER.encrypted() ? "Encrypted" : "Not encrypted") : "Connecting",
               BLE_PAGE_TURNER.subscribedCount(), BLE_PAGE_TURNER.cccdAckCount(), BLE_PAGE_TURNER.notifyCount());
      renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, cardRect(renderer, 2).y + 8, link);
      if (!bindNotice.empty()) {
        const std::string shown = renderer.truncatedText(UI_10_FONT_ID, bindNotice.c_str(), pageWidth - StatusChrome::kSide * 2);
        renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, cardRect(renderer, 2).y + 28, shown.c_str());
      } else {
        const std::string action = BLE_PAGE_TURNER.lastActionName();
        if (!action.empty()) {
          const std::string shown = renderer.truncatedText(UI_10_FONT_ID, action.c_str(), pageWidth - StatusChrome::kSide * 2);
          renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, cardRect(renderer, 2).y + 28, shown.c_str());
        }
      }
      drawHints(tr(STR_BACK), tr(STR_SELECT));
      break;
    }

    case Step::WaitBind: {
      renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, subtitleY,
                        BLE_PAGE_TURNER.connected() ? tr(STR_BLE_CONNECTED) : tr(STR_CONNECTING));
      renderer.drawCenteredText(UI_12_FONT_ID, pageHeight / 2 - 36,
                                bindSide == 1 ? tr(STR_BLE_PRESS_FORWARD) : tr(STR_BLE_PRESS_BACK), true,
                                EpdFontFamily::BOLD);
      renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 - 4, tr(STR_BLE_WAITING));
      char link[64];
      snprintf(link, sizeof(link), "%s · sub %d · ack %d · %lus",
               BLE_PAGE_TURNER.encrypted() ? "Encrypted" : "Not encrypted", BLE_PAGE_TURNER.subscribedCount(),
               BLE_PAGE_TURNER.cccdAckCount(), (millis() - stepStartMs) / 1000);
      renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 + 24, link);
      char reports[48];
      snprintf(reports, sizeof(reports), "Notifies: %d   Reports: %d", BLE_PAGE_TURNER.notifyCount(),
               BLE_PAGE_TURNER.reportCount());
      renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 + 48, reports);
      const std::string summary = BLE_PAGE_TURNER.lastActionName();
      if (!summary.empty()) {
        const std::string shown = renderer.truncatedText(UI_10_FONT_ID, summary.c_str(), pageWidth - 36);
        renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 + 72, shown.c_str());
      }
      if (!bindNotice.empty()) {
        renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 + 96, bindNotice.c_str());
      }
      drawHints(tr(STR_BACK), "");
      break;
    }

    case Step::Testing: {
      const BlePageTurner::BleTestResult r = BLE_PAGE_TURNER.testResult();
      renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, subtitleY,
                        BLE_PAGE_TURNER.connected() ? tr(STR_BLE_TEST_PENDING) : tr(STR_CONNECTING));
      if (!BLE_PAGE_TURNER.connected()) {
        renderer.drawCenteredText(UI_12_FONT_ID, pageHeight / 2, tr(STR_CONNECTING), true, EpdFontFamily::BOLD);
      } else {
        char fwd[32];
        char back[32];
        snprintf(fwd, sizeof(fwd), "%s · %d", r.forwardMatches > 0 ? tr(STR_BLE_TEST_OK) : tr(STR_BLE_WAITING),
                 r.forwardMatches);
        snprintf(back, sizeof(back), "%s · %d", r.backMatches > 0 ? tr(STR_BLE_TEST_OK) : tr(STR_BLE_WAITING),
                 r.backMatches);
        drawCard(renderer, cardRect(renderer, 0), false, tr(STR_BLE_PAGE_FORWARD), fwd);
        drawCard(renderer, cardRect(renderer, 1), false, tr(STR_BLE_PAGE_BACK), back);
        char link[64];
        snprintf(link, sizeof(link), "%s · sub %d · ack %d · %lus",
                 BLE_PAGE_TURNER.encrypted() ? "Encrypted" : "Not encrypted", BLE_PAGE_TURNER.subscribedCount(),
                 BLE_PAGE_TURNER.cccdAckCount(), (millis() - stepStartMs) / 1000);
        renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, cardRect(renderer, 2).y + 8, link);
        const std::string summary = BLE_PAGE_TURNER.lastActionName();
        if (!summary.empty()) {
          const std::string shown =
              renderer.truncatedText(UI_10_FONT_ID, summary.c_str(), pageWidth - StatusChrome::kSide * 2);
          renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, cardRect(renderer, 2).y + 28, shown.c_str());
        }
        if (r.unknownReports > 0) {
          renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, cardRect(renderer, 2).y + 48, tr(STR_BLE_UNKNOWN_REPORT));
        }
      }
      drawHints(tr(STR_BACK), tr(STR_BLE_DISCONNECT));
      break;
    }

    case Step::Failed:
      renderer.drawCenteredText(UI_12_FONT_ID, pageHeight / 2, tr(STR_BLE_CONNECT_FAILED), true, EpdFontFamily::BOLD);
      drawHints(tr(STR_BACK), tr(STR_SELECT));
      break;
  }

  if (brightnessOpen) {
    StatusChrome::drawBrightnessModal(renderer, StatusChrome::brightnessModal(pageWidth, pageHeight));
  }
  renderer.displayBuffer();
}
