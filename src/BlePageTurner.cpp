#include "BlePageTurner.h"

#include <ArduinoJson.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <Logging.h>
#include <NimBLEDevice.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "nimble/nimble/host/include/host/ble_gatt.h"
#include "nimble/nimble/host/include/host/ble_hs.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "CrossPointSettings.h"

namespace {

constexpr char kBleFileJson[] = "/.crosspoint/bluetooth.json";
constexpr char kHostName[] = "THereader";
constexpr uint32_t kWorkerStack = 20480;
constexpr UBaseType_t kWorkerPriority = 1;
constexpr uint16_t kHidService = 0x1812;
constexpr uint16_t kHidReport = 0x2A4D;
constexpr uint16_t kHidBootKeyboard = 0x2A22;
constexpr uint16_t kHidBootMouse = 0x2A33;
constexpr uint16_t kHidProtocolMode = 0x2A4E;
constexpr uint16_t kHidControlPoint = 0x2A4C;
constexpr uint16_t kCccd = 0x2902;
constexpr uint32_t kBondWaitMs = 6000;
constexpr uint32_t kGattWriteTimeoutMs = 1500;
constexpr uint32_t kBurstIdleMs = 280;
constexpr uint32_t kBurstMaxMs = 1200;
constexpr int kMaxScanDevices = 32;
constexpr int kSwipeMin = 40;

// Classified HID actions. Phone remotes rarely send Page Up / Page Down.
// The J06 sends digitizer swipes for short presses and consumer/media keys
// for long presses. Pairing stores one of these signatures, not a raw packet.
constexpr uint8_t kActKey = 1;
constexpr uint8_t kActConsumer = 2;
constexpr uint8_t kActSwipeUp = 3;
constexpr uint8_t kActSwipeDown = 4;
constexpr uint8_t kActSwipeLeft = 5;
constexpr uint8_t kActSwipeRight = 6;
constexpr uint8_t kActTap = 7;
constexpr uint8_t kActRaw = 8;

constexpr int kModeIdle = 0;
constexpr int kModePair = 1;
constexpr int kModeTest = 2;
constexpr int kModeBind = 3;
constexpr size_t kMaxBurstReports = 40;
constexpr size_t kMaxStoredPackets = 16;

bool hasPayload(const uint8_t* data, const size_t len) {
  for (size_t i = 0; i < len; ++i) {
    if (data[i] != 0) return true;
  }
  return false;
}

// Drop key-up / consumer-release packets. Those are often just a report ID
// followed by zeros, and they must not count as a second button.
bool usefulReport(const uint8_t* data, const size_t len) {
  if (data == nullptr || len == 0 || !hasPayload(data, len)) return false;
  size_t start = 0;
  if (len >= 2 && data[0] >= 1 && data[0] <= 8) start = 1;
  return hasPayload(data + start, len - start);
}

std::string lowerCopy(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool isJ06Name(const std::string& name) {
  const std::string n = lowerCopy(name);
  return n.find("j06") != std::string::npos || n.find("yiser") != std::string::npos;
}

std::string shortUuid(const NimBLEUUID& uuid) {
  const std::string s = uuid.toString();
  const std::string base = "-0000-1000-8000-00805f9b34fb";
  if (s.size() == 36 && s.compare(8, base.size(), base) == 0) return s.substr(0, 8);
  return s;
}

bool reportsMatch(const std::vector<uint8_t>& got, const std::vector<uint8_t>& want) {
  if (got.empty() || want.empty()) return false;
  if (got == want) return true;
  if (got.size() == want.size() + 1 && got[0] <= 8 && std::equal(got.begin() + 1, got.end(), want.begin())) {
    return true;
  }
  if (want.size() == got.size() + 1 && want[0] <= 8 && std::equal(want.begin() + 1, want.end(), got.begin())) {
    return true;
  }
  return false;
}

uint16_t u16le(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

// BLE HOGP usually omits the Report ID. USB dumps of this remote include it:
// digitizer is 5 bytes without the ID, or 6 with it. Flags 0x03 must not be
// treated as a report ID on a 5-byte packet.
bool touchAt(const uint8_t* p, const size_t n, int& x, int& y) {
  if (n < 5) return false;
  x = u16le(p + 1);
  y = u16le(p + 3);
  return x <= 1000 && y <= 1000;
}

bool parseTouch(const std::vector<uint8_t>& data, int& x, int& y) {
  if (data.size() >= 6 && data[0] >= 1 && data[0] <= 8 && touchAt(data.data() + 1, data.size() - 1, x, y)) {
    return true;
  }
  return touchAt(data.data(), data.size(), x, y);
}

uint16_t firstKey(const std::vector<uint8_t>& data) {
  const uint8_t* p = data.data();
  size_t n = data.size();
  if (n >= 9 && p[0] > 0 && p[0] <= 8) {
    p += 1;
    n -= 1;
  }
  if (n < 8) return 0;
  for (size_t i = 2; i < 8; ++i) {
    if (p[i] != 0) return p[i];
  }
  return 0;
}

uint32_t consumerBits(const std::vector<uint8_t>& data) {
  int x = 0, y = 0;
  if (parseTouch(data, x, y)) return 0;
  const uint8_t* p = data.data();
  size_t n = data.size();
  if (n >= 3 && n <= 5 && p[0] > 0 && p[0] <= 8) {
    p += 1;
    n -= 1;
  }
  if (n == 0 || n > 4) return 0;
  uint32_t bits = 0;
  for (size_t i = 0; i < n; ++i) bits |= static_cast<uint32_t>(p[i]) << (8 * i);
  return bits;
}

std::vector<uint8_t> signature(const uint8_t kind, const uint16_t code) {
  return {kind, static_cast<uint8_t>(code & 0xFF), static_cast<uint8_t>(code >> 8)};
}

// Short presses on this remote are digitizer swipes. Long presses are consumer
// bits. Map both onto the same swipe kinds so either press of a paired button
// matches. Axis directions come from captured J06 dumps: up increases Y.
std::vector<uint8_t> consumerToAction(const uint32_t bits) {
  if (bits == 0) return {};
  if (bits & (1u << 15)) return signature(kActSwipeUp, 0);
  if (bits & (1u << 16)) return signature(kActSwipeDown, 0);
  if (bits & (1u << 11)) return signature(kActSwipeLeft, 0);
  if (bits & (1u << 12)) return signature(kActSwipeRight, 0);
  if (bits & (1u << 14)) return signature(kActTap, 0);
  return signature(kActConsumer, static_cast<uint16_t>(bits & 0xFFFF));
}

std::vector<uint8_t> classifyBurst(const std::vector<std::vector<uint8_t>>& reports) {
  int firstX = 0, firstY = 0, lastX = 0, lastY = 0;
  int touches = 0;
  uint16_t key = 0;
  uint32_t consumer = 0;

  for (const auto& report : reports) {
    if (!usefulReport(report.data(), report.size())) continue;

    int x = 0, y = 0;
    if (parseTouch(report, x, y)) {
      if (touches == 0) {
        firstX = x;
        firstY = y;
      }
      lastX = x;
      lastY = y;
      ++touches;
      continue;
    }
    if (report.size() >= 8) {
      if (key == 0) key = firstKey(report);
      continue;
    }
    if (consumer == 0) consumer = consumerBits(report);
  }

  if (touches >= 2) {
    const int dx = lastX - firstX;
    const int dy = lastY - firstY;
    if (std::abs(dy) >= std::abs(dx) && std::abs(dy) >= kSwipeMin) {
      return signature(dy > 0 ? kActSwipeUp : kActSwipeDown, 0);
    }
    if (std::abs(dx) >= kSwipeMin) {
      return signature(dx > 0 ? kActSwipeLeft : kActSwipeRight, 0);
    }
  }
  if (touches >= 1) return signature(kActTap, 0);
  if (key != 0) return signature(kActKey, key);
  if (consumer != 0) return consumerToAction(consumer);

  std::vector<uint8_t> raw{kActRaw};
  if (!reports.empty()) raw.insert(raw.end(), reports.front().begin(), reports.front().end());
  return raw;
}

const char* actionNameFor(const std::vector<uint8_t>& data) {
  if (data.empty()) return "";
  switch (data[0]) {
    case kActKey:
      return "key";
    case kActConsumer:
      return "media";
    case kActSwipeUp:
      return "swipe up";
    case kActSwipeDown:
      return "swipe down";
    case kActSwipeLeft:
      return "swipe left";
    case kActSwipeRight:
      return "swipe right";
    case kActTap:
      return "tap";
    case kActRaw:
      return "raw";
    default:
      return "report";
  }
}

std::string hexOf(const std::vector<uint8_t>& data) {
  std::string out;
  char buf[4];
  const size_t n = data.size() < 12 ? data.size() : 12;
  for (size_t i = 0; i < n; ++i) {
    snprintf(buf, sizeof(buf), "%s%02X", i ? " " : "", data[i]);
    out += buf;
  }
  return out;
}

bool packetSeen(const std::vector<std::vector<uint8_t>>& packets, const std::vector<uint8_t>& packet) {
  for (const auto& saved : packets) {
    if (reportsMatch(saved, packet)) return true;
  }
  return false;
}

std::vector<std::vector<uint8_t>> uniquePackets(const std::vector<std::vector<uint8_t>>& reports) {
  std::vector<std::vector<uint8_t>> out;
  for (const auto& report : reports) {
    if (!usefulReport(report.data(), report.size())) continue;
    if (packetSeen(out, report)) continue;
    out.push_back(report);
    if (out.size() >= kMaxStoredPackets) break;
  }
  return out;
}

int packetDistance(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
  const size_t n = a.size() < b.size() ? a.size() : b.size();
  int score = static_cast<int>(a.size() > b.size() ? a.size() - b.size() : b.size() - a.size()) * 8;
  for (size_t i = 0; i < n; ++i) {
    score += a[i] > b[i] ? a[i] - b[i] : b[i] - a[i];
  }
  return score;
}

void burstMarks(const std::vector<std::vector<uint8_t>>& reports, std::vector<uint8_t>& first,
                std::vector<uint8_t>& mark, std::vector<uint8_t>& last) {
  first.clear();
  mark.clear();
  last.clear();
  int best = -1;
  for (const auto& report : reports) {
    if (!usefulReport(report.data(), report.size())) continue;
    if (first.empty()) first = report;
    last = report;
    const int score = packetDistance(first, report);
    if (score > best) {
      best = score;
      mark = report;
    }
  }
}

std::vector<uint8_t> fingerprintBurst(const std::vector<std::vector<uint8_t>>& reports) {
  std::vector<uint8_t> first, mark, last;
  burstMarks(reports, first, mark, last);
  std::vector<uint8_t> out;
  out.push_back(0xB1);
  out.push_back(static_cast<uint8_t>(first.size()));
  out.insert(out.end(), first.begin(), first.end());
  out.push_back(static_cast<uint8_t>(mark.size()));
  out.insert(out.end(), mark.begin(), mark.end());
  return out;
}

std::string burstSummary(const std::vector<std::vector<uint8_t>>& reports) {
  std::vector<uint8_t> first, mark, last;
  burstMarks(reports, first, mark, last);
  char head[16];
  snprintf(head, sizeof(head), "n=%d", static_cast<int>(uniquePackets(reports).size()));
  std::string out = head;
  if (!first.empty()) {
    out += " F:";
    out += hexOf(first);
  }
  if (!mark.empty()) {
    out += " M:";
    out += hexOf(mark);
  }
  if (!last.empty()) {
    out += " L:";
    out += hexOf(last);
  }
  return out;
}

int exclusiveHits(const std::vector<std::vector<uint8_t>>& got, const std::vector<std::vector<uint8_t>>& want,
                  const std::vector<std::vector<uint8_t>>& other) {
  int hits = 0;
  for (const auto& packet : got) {
    if (!packetSeen(want, packet)) continue;
    if (!other.empty() && packetSeen(other, packet)) continue;
    ++hits;
  }
  return hits;
}

// 1 = forward, -1 = back, 0 = unknown. Shared idle packets are ignored so two
// short presses can still be told apart by the packets that actually differ.
int matchBurst(const BleReportCapture& cap, const BleBinding& binding) {
  const auto packets = cap.packets.empty() ? std::vector<std::vector<uint8_t>>{cap.data} : cap.packets;
  const int fwd = exclusiveHits(packets, binding.forwardPackets, binding.backPackets);
  const int back = exclusiveHits(packets, binding.backPackets, binding.forwardPackets);
  if (fwd > back && fwd > 0) return 1;
  if (back > fwd && back > 0) return -1;
  if (fwd > 0 && back == 0) return 1;
  if (back > 0 && fwd == 0) return -1;
  return 0;
}

struct GattWriteWait {
  TaskHandle_t task = nullptr;
  int rc = -1;
};

int onGattWrite(uint16_t, const ble_gatt_error* error, ble_gatt_attr*, void* arg) {
  auto* wait = static_cast<GattWriteWait*>(arg);
  if (wait == nullptr) return 0;
  wait->rc = error != nullptr ? error->status : -1;
  if (wait->task != nullptr) xTaskNotifyGive(wait->task);
  return 0;
}

// CCCD writes must be acknowledged. NimBLE's response=true path waits forever,
// so this uses the same GATT write with a hard timeout.
bool writeHandleTimed(NimBLEClient* client, const uint16_t handle, const uint8_t* data, const size_t len) {
  if (client == nullptr || data == nullptr || len == 0 || !client->isConnected()) return false;
  GattWriteWait wait;
  wait.task = xTaskGetCurrentTaskHandle();
#ifdef ulTaskNotifyValueClear
  ulTaskNotifyValueClear(wait.task, ULONG_MAX);
#endif
  const int rc = ble_gattc_write_flat(client->getConnId(), handle, data, static_cast<uint16_t>(len), onGattWrite, &wait);
  if (rc != 0) return false;
  if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(kGattWriteTimeoutMs)) == pdFALSE) {
    vTaskDelay(pdMS_TO_TICKS(200));
#ifdef ulTaskNotifyValueClear
    ulTaskNotifyValueClear(wait.task, ULONG_MAX);
#endif
    return false;
  }
  return wait.rc == 0 || wait.rc == BLE_HS_EDONE;
}

bool actionsMatch(const std::vector<uint8_t>& got, const std::vector<uint8_t>& want) {
  if (got.size() >= 3 && want.size() >= 3 && got[0] >= kActKey && got[0] <= kActTap && want[0] >= kActKey &&
      want[0] <= kActTap) {
    return got[0] == want[0] && got[1] == want[1] && got[2] == want[2];
  }
  if (got.size() >= 2 && got[0] == kActRaw) {
    return reportsMatch(std::vector<uint8_t>(got.begin() + 1, got.end()), want);
  }
  if (want.size() >= 2 && want[0] == kActRaw) {
    return reportsMatch(got, std::vector<uint8_t>(want.begin() + 1, want.end()));
  }
  return reportsMatch(got, want);
}

void sortScan(std::vector<BlePageTurner::BleScanEntry>& found) {
  std::sort(found.begin(), found.end(), [](const BlePageTurner::BleScanEntry& a, const BlePageTurner::BleScanEntry& b) {
    const bool aJ = isJ06Name(a.name);
    const bool bJ = isJ06Name(b.name);
    if (aJ != bJ) return aJ;
    if (a.advertisesHid != b.advertisesHid) return a.advertisesHid;
    if (a.name.empty() != b.name.empty()) return !a.name.empty();
    return a.rssi > b.rssi;
  });
}

bool keepScanEntry(const BlePageTurner::BleScanEntry& e) {
  return isJ06Name(e.name) || e.advertisesHid || !e.name.empty();
}

BlePageTurner::BleScanEntry entryFromDevice(NimBLEAdvertisedDevice& d) {
  BlePageTurner::BleScanEntry e;
  e.address = d.getAddress().toString();
  e.name = d.haveName() ? d.getName() : std::string();
  e.addrType = d.getAddress().getType();
  e.rssi = d.getRSSI();
  e.advertisesHid = d.haveServiceUUID() && d.isAdvertisingService(NimBLEUUID(kHidService));
  return e;
}

}  // namespace

BlePageTurner& BlePageTurner::instance() {
  static BlePageTurner instance;
  return instance;
}

void BlePageTurner::loadFromFile() {
  if (!Storage.exists(kBleFileJson)) return;
  const String json = Storage.readFile(kBleFileJson);
  if (json.isEmpty()) return;

  JsonDocument doc;
  if (deserializeJson(doc, json.c_str())) {
    LOG_ERR("BLE", "Failed to parse bluetooth.json");
    return;
  }

  BleBinding b;
  b.address = doc["address"] | std::string("");
  b.addrType = doc["addrType"] | static_cast<uint8_t>(1);
  b.name = doc["name"] | std::string("");
  b.serviceUuid = doc["serviceUuid"] | std::string("");
  b.forwardCharUuid = doc["forwardChar"] | std::string("");
  for (JsonVariant v : doc["forwardReport"].as<JsonArray>()) b.forwardReport.push_back(v.as<uint8_t>());
  for (JsonVariant rowVar : doc["forwardPackets"].as<JsonArray>()) {
    std::vector<uint8_t> packet;
    for (JsonVariant v : rowVar.as<JsonArray>()) packet.push_back(v.as<uint8_t>());
    if (!packet.empty()) b.forwardPackets.push_back(std::move(packet));
  }
  b.hasForward = !b.forwardPackets.empty();
  b.backCharUuid = doc["backChar"] | std::string("");
  for (JsonVariant v : doc["backReport"].as<JsonArray>()) b.backReport.push_back(v.as<uint8_t>());
  for (JsonVariant rowVar : doc["backPackets"].as<JsonArray>()) {
    std::vector<uint8_t> packet;
    for (JsonVariant v : rowVar.as<JsonArray>()) packet.push_back(v.as<uint8_t>());
    if (!packet.empty()) b.backPackets.push_back(std::move(packet));
  }
  b.hasBack = !b.backPackets.empty();
  std::lock_guard<std::mutex> lock(bindingMutex_);
  binding_ = std::move(b);
}

bool BlePageTurner::saveToFile() {
  const BleBinding binding = snapshotBinding();
  Storage.mkdir("/.crosspoint");
  JsonDocument doc;
  doc["address"] = binding.address;
  doc["addrType"] = binding.addrType;
  doc["name"] = binding.name;
  doc["serviceUuid"] = binding.serviceUuid;
  doc["forwardChar"] = binding.forwardCharUuid;
  doc["backChar"] = binding.backCharUuid;
  JsonArray fwd = doc["forwardReport"].to<JsonArray>();
  for (uint8_t v : binding.forwardReport) fwd.add(v);
  JsonArray back = doc["backReport"].to<JsonArray>();
  for (uint8_t v : binding.backReport) back.add(v);
  JsonArray fwdPackets = doc["forwardPackets"].to<JsonArray>();
  for (const auto& packet : binding.forwardPackets) {
    JsonArray row = fwdPackets.add<JsonArray>();
    for (uint8_t v : packet) row.add(v);
  }
  JsonArray backPackets = doc["backPackets"].to<JsonArray>();
  for (const auto& packet : binding.backPackets) {
    JsonArray row = backPackets.add<JsonArray>();
    for (uint8_t v : packet) row.add(v);
  }

  String json;
  serializeJson(doc, json);
  return Storage.writeFile(kBleFileJson, json);
}

void BlePageTurner::applyBinding(const BleBinding& b) {
  {
    std::lock_guard<std::mutex> lock(bindingMutex_);
    binding_ = b;
  }
  saveToFile();
}

BleBinding BlePageTurner::snapshotBinding() const {
  std::lock_guard<std::mutex> lock(bindingMutex_);
  return binding_;
}

void BlePageTurner::ensureWorker() {
  if (workerCreated_) return;
  workerCreated_ = true;
  xTaskCreate(&BlePageTurner::workerEntry, "bleHid", kWorkerStack, this, kWorkerPriority,
              static_cast<TaskHandle_t*>(&worker_));
}

void BlePageTurner::ensureHost() {
  if (hostUp_) return;
  NimBLEDevice::init(kHostName);
  NimBLEDevice::setSecurityAuth(true, false, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  hostUp_ = true;
  LOG_DBG("BLE", "HID host ready");
}

void BlePageTurner::deleteBonds() {
  clearBondsRequested_ = true;
  ensureWorker();
  if (worker_) xTaskNotifyGive(static_cast<TaskHandle_t>(worker_));
}

void BlePageTurner::startReader() {
  if (!sessionEnabled_ || snapshotBinding().address.empty()) return;
  if (sessionActive_) {
    sessionMode_ = kModeIdle;
    running_ = true;
    stopRequested_ = false;
    return;
  }
  const BleBinding binding = snapshotBinding();
  targetAddress_ = binding.address;
  targetAddrType_ = binding.addrType;
  sessionMode_ = kModeIdle;
  running_ = true;
  stopRequested_ = false;
  ++sessionGen_;
  sessionActive_ = true;
  ensureWorker();
  if (worker_) xTaskNotifyGive(static_cast<TaskHandle_t>(worker_));
}

void BlePageTurner::ensureReaderLink() {
  if (!sessionEnabled_ || snapshotBinding().address.empty()) return;
  if (sessionActive_) {
    if (sessionMode_ != kModeIdle) sessionMode_ = kModeIdle;
    return;
  }
  startReader();
}

void BlePageTurner::keepAlive() {
  if (!sessionEnabled_ || snapshotBinding().address.empty()) {
    disconnectRemote();
    return;
  }
  startReader();
}

void BlePageTurner::enableUntilSleep() {
  if (snapshotBinding().address.empty()) return;
  sessionEnabled_ = true;
  startReader();
}

void BlePageTurner::disableForSleep() {
  sessionEnabled_ = false;
  stopReader();
  disconnectRemote();
}

bool BlePageTurner::radioOn() const {
  return sessionEnabled_.load() || connected_.load() || sessionActive_.load() || scanState_.load() == 1;
}

void BlePageTurner::stopReader() {
  if (!running_ && !sessionActive_) return;
  running_ = false;
  requestStop();
}

void BlePageTurner::requestStop() {
  stopRequested_ = true;
  scanAbort_ = true;
  connected_ = false;
  if (worker_) xTaskNotifyGive(static_cast<TaskHandle_t>(worker_));
}

bool BlePageTurner::consumeForward() { return forwardFlag_.exchange(false); }
bool BlePageTurner::consumeBack() { return backFlag_.exchange(false); }

void BlePageTurner::clearPending() {
  forwardFlag_ = false;
  backFlag_ = false;
}

bool BlePageTurner::hadActivity() { return activityFlag_.exchange(false); }

void BlePageTurner::workerEntry(void* arg) {
  static_cast<BlePageTurner*>(arg)->workerLoop();
  vTaskDelete(nullptr);
}

void BlePageTurner::workerLoop() {
  for (;;) {
    if (clearBondsRequested_.load()) {
      ensureHost();
      clearBondsRequested_ = false;
      NimBLEDevice::deleteAllBonds();
    }
    if (scanRequested_.exchange(false)) {
      runScan();
      continue;
    }
    if (!sessionActive_) {
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(200));
      continue;
    }
    const uint32_t gen = sessionGen_;
    runSession(gen);
    if (sessionGen_ == gen) sessionActive_ = false;
  }
}

void BlePageTurner::runScan() {
  scanAbort_ = false;
  scanFound_ = 0;
  {
    std::lock_guard<std::mutex> lock(scanMutex_);
    scanResults_.clear();
  }

  ensureHost();
  NimBLEScan* scan = NimBLEDevice::getScan();
  if (scan->isScanning()) scan->stop();
  for (int i = 0; i < 25 && scan->isScanning(); ++i) {
    scan->stop();
    vTaskDelay(pdMS_TO_TICKS(20));
  }

  // No advertised-device callback. Active discovery still fills NimBLE's
  // result list, including devices whose scan response arrives late.
  scan->setAdvertisedDeviceCallbacks(nullptr, false);
  scan->setActiveScan(true);
  scan->setInterval(100);
  scan->setWindow(99);
  scan->setMaxResults(0xFE);

  bool started = scan->start(scanSeconds_, nullptr, false);
  if (!started) {
    vTaskDelay(pdMS_TO_TICKS(150));
    started = scan->start(scanSeconds_, nullptr, false);
  }

  const uint32_t deadline = millis() + scanSeconds_ * 1000UL + 700UL;
  while (!scanAbort_ && millis() < deadline) {
    if (started && !scan->isScanning()) break;
    vTaskDelay(pdMS_TO_TICKS(40));
  }

  scan->stop();
  for (int i = 0; i < 25 && scan->isScanning(); ++i) {
    scan->stop();
    vTaskDelay(pdMS_TO_TICKS(20));
  }

  std::vector<BleScanEntry> found;
  NimBLEScanResults results = scan->getResults();
  for (int i = 0; i < results.getCount(); ++i) {
    NimBLEAdvertisedDevice dev = results.getDevice(static_cast<uint32_t>(i));
    BleScanEntry e = entryFromDevice(dev);
    if (!keepScanEntry(e)) continue;
    auto it = std::find_if(found.begin(), found.end(),
                           [&e](const BleScanEntry& x) { return x.address == e.address; });
    if (it == found.end()) {
      if (static_cast<int>(found.size()) >= kMaxScanDevices) continue;
      found.push_back(std::move(e));
    } else {
      if (e.rssi > it->rssi) it->rssi = e.rssi;
      if (it->name.empty() && !e.name.empty()) it->name = e.name;
      it->advertisesHid = it->advertisesHid || e.advertisesHid;
      it->addrType = e.addrType;
    }
  }
  scan->clearResults();
  publishScanResults(found);

  if (!scanRequested_) scanState_ = 2;
  LOG_DBG("BLE", "Scan done, %d device(s)", scanFound_.load());
}

void BlePageTurner::runSession(const uint32_t gen) {
  static NimBLEClient* client = nullptr;
  ensureHost();
  if (client == nullptr) {
    client = NimBLEDevice::createClient();
    if (client == nullptr) {
      vTaskDelay(pdMS_TO_TICKS(300));
      return;
    }
    client->setConnectTimeout(8);
    client->setConnectionParams(12, 24, 0, 600);
  }

  auto ended = [this, gen]() { return stopRequested_ || sessionGen_ != gen || scanRequested_; };

  auto dropLink = [&]() {
    if (client->isConnected()) client->disconnect();
    for (int i = 0; i < 30 && client->isConnected(); ++i) vTaskDelay(pdMS_TO_TICKS(20));
    connected_ = false;
  };

  auto waitScanIdle = []() {
    NimBLEScan* scan = NimBLEDevice::getScan();
    for (int i = 0; i < 30 && scan->isScanning(); ++i) {
      scan->stop();
      vTaskDelay(pdMS_TO_TICKS(20));
    }
  };

  auto tryConnect = [&](const uint8_t addrType) {
    waitScanIdle();
    if (client->isConnected()) dropLink();
    return client->connect(NimBLEAddress(targetAddress_, addrType));
  };

  auto waitEncrypted = [&](const uint32_t waitMs) {
    const uint32_t deadline = millis() + waitMs;
    while (!ended() && client->isConnected() && millis() < deadline) {
      if (client->getConnInfo().isEncrypted()) {
        encrypted_ = true;
        return true;
      }
      vTaskDelay(pdMS_TO_TICKS(40));
    }
    encrypted_ = client->isConnected() && client->getConnInfo().isEncrypted();
    return encrypted_.load();
  };

  auto bond = [&]() {
    if (!client->isConnected()) return false;
    if (client->getConnInfo().isEncrypted()) {
      encrypted_ = true;
      return true;
    }
    NimBLEDevice::setSecurityAuth(true, false, true);
    NimBLEDevice::startSecurity(client->getConnId());
    if (waitEncrypted(kBondWaitMs)) return true;
    if (ended() || !client->isConnected()) return false;
    // Some JieLi remotes only complete legacy Just Works pairing.
    NimBLEDevice::setSecurityAuth(true, false, false);
    NimBLEDevice::startSecurity(client->getConnId());
    return waitEncrypted(4000);
  };

  burstReports_.clear();
  notifyHead_ = 0;
  notifyTail_ = 0;

  auto onReport = [](NimBLERemoteCharacteristic*, uint8_t* data, size_t len, bool) {
    BLE_PAGE_TURNER.onNotify(data, len);
  };

  auto writeByte = [](NimBLERemoteService* hid, const uint16_t uuid, const uint8_t value) {
    if (hid == nullptr) return;
    NimBLERemoteCharacteristic* chr = hid->getCharacteristic(NimBLEUUID(uuid));
    if (chr == nullptr) return;
    if (!chr->canWrite() && !chr->canWriteNoResponse()) return;
    chr->writeValue(&value, 1, false);
  };

  auto waitPanelIdle = []() {
    for (int i = 0; i < 80 && display.refreshing(); ++i) {
      vTaskDelay(pdMS_TO_TICKS(20));
    }
  };

  auto subscribeChar = [&](NimBLERemoteCharacteristic* chr) {
    if (ended() || chr == nullptr) return false;
    const NimBLEUUID uuid = chr->getUUID();
    const bool hidInput = uuid.equals(NimBLEUUID(kHidReport)) || uuid.equals(NimBLEUUID(kHidBootKeyboard)) ||
                          uuid.equals(NimBLEUUID(kHidBootMouse)) || chr->canNotify() || chr->canIndicate();
    if (!hidInput) return false;
    chr->getDescriptors(false);
    NimBLERemoteDescriptor* cccd = chr->getDescriptor(NimBLEUUID(kCccd));
    if (cccd == nullptr) return false;
    const bool useNotify = chr->canNotify() || !chr->canIndicate();
    // Sets the notify callback. The no-response CCCD write is only a fallback.
    chr->subscribe(useNotify, onReport, false);
    uint8_t cccdValue[2] = {static_cast<uint8_t>(useNotify ? 0x01 : 0x02), 0x00};
    if (chr->canNotify() && chr->canIndicate()) cccdValue[0] = 0x03;
    if (writeHandleTimed(client, cccd->getHandle(), cccdValue, 2)) {
      ++cccdAckCount_;
      return true;
    }
    return cccd->writeValue(cccdValue, 2, false);
  };

  auto subscribeService = [&](NimBLERemoteService* svc) {
    int n = 0;
    if (svc == nullptr) return 0;
    std::vector<NimBLERemoteCharacteristic*>* chars = svc->getCharacteristics(false);
    if (chars == nullptr || chars->empty()) return 0;
    for (NimBLERemoteCharacteristic* chr : *chars) {
      if (subscribeChar(chr)) ++n;
    }
    return n;
  };

  auto subscribeHid = [&]() {
    int n = 0;
    subscribedCount_ = 0;
    cccdAckCount_ = 0;
    if (!client->discoverAttributes()) {
      return 0;
    }

    NimBLERemoteService* hid = nullptr;
    std::vector<NimBLERemoteService*>* services = client->getServices(false);
    if (services != nullptr) {
      for (NimBLERemoteService* svc : *services) {
        if (svc != nullptr && svc->getUUID().equals(NimBLEUUID(kHidService))) {
          hid = svc;
          break;
        }
      }
    }

    if (hid != nullptr) {
      writeByte(hid, kHidProtocolMode, 0x01);
      n = subscribeService(hid);
      writeByte(hid, kHidControlPoint, 0x01);
    }
    subscribedCount_ = n;
    return n;
  };

  while (!ended()) {
    if (sessionMode_ == kModePair && clearBondsRequested_.load() && !client->isConnected()) {
      clearBondsRequested_ = false;
      NimBLEDevice::deleteAllBonds();
    }

    bool linked = tryConnect(targetAddrType_);
    if (!linked && !ended()) {
      const uint8_t other = targetAddrType_ == 0 ? 1 : 0;
      linked = tryConnect(other);
      if (linked) targetAddrType_ = other;
    }
    if (!linked) {
      connected_ = false;
      for (int i = 0; i < 8 && !ended(); ++i) vTaskDelay(pdMS_TO_TICKS(200));
      continue;
    }

    lastAcceptedReportMs_ = 0;
    resetReportStats();
    encrypted_ = false;
    waitPanelIdle();
    bond();
    if (ended()) break;

    waitPanelIdle();
    int subscribed = subscribeHid();
    if ((subscribed == 0 || !encrypted_) && !ended() && client->isConnected()) {
      bond();
      waitPanelIdle();
      subscribed = subscribeHid();
    }
    connected_ = subscribed > 0;
    if (connected_) {
      client->setConnectionParams(12, 24, 0, 600);
      client->updateConnParams(12, 24, 0, 600);
    }
    if (subscribed == 0) {
      dropLink();
      for (int i = 0; i < 8 && !ended(); ++i) vTaskDelay(pdMS_TO_TICKS(200));
      continue;
    }

    while (!ended() && client->isConnected()) {
      drainNotifyQueue();
      flushBurst(false);
      encrypted_ = client->getConnInfo().isEncrypted();
      vTaskDelay(pdMS_TO_TICKS(40));
    }
    drainNotifyQueue();
    flushBurst(true);
    dropLink();
    if (!ended()) vTaskDelay(pdMS_TO_TICKS(400));
  }

  dropLink();
}

void BlePageTurner::onNotify(uint8_t* data, size_t len) {
  ++notifyCount_;
  if (data == nullptr || len == 0) return;
  const uint8_t head = notifyHead_.load(std::memory_order_relaxed);
  const uint8_t next = static_cast<uint8_t>((head + 1) % kNotifySlots);
  if (next == notifyTail_.load(std::memory_order_acquire)) return;
  NotifySlot& slot = notifyQ_[head];
  slot.len = static_cast<uint8_t>(len > kNotifyMax ? kNotifyMax : len);
  memcpy(slot.data, data, slot.len);
  notifyHead_.store(next, std::memory_order_release);
}

void BlePageTurner::drainNotifyQueue() {
  uint8_t tail = notifyTail_.load(std::memory_order_relaxed);
  const uint8_t head = notifyHead_.load(std::memory_order_acquire);
  while (tail != head) {
    const NotifySlot& slot = notifyQ_[tail];
    {
      std::lock_guard<std::mutex> lock(statsMutex_);
      lastReportHex_ = hexOf(std::vector<uint8_t>(slot.data, slot.data + slot.len));
    }
    if (usefulReport(slot.data, slot.len)) {
      activityFlag_ = true;
      ++reportCount_;
      const uint32_t now = millis();
      if (burstReports_.empty()) burstStartMs_ = now;
      burstLastMs_ = now;
      if (burstReports_.size() < kMaxBurstReports) {
        burstReports_.emplace_back(slot.data, slot.data + slot.len);
      }
    }
    tail = static_cast<uint8_t>((tail + 1) % kNotifySlots);
    notifyTail_.store(tail, std::memory_order_release);
  }
}

void BlePageTurner::flushBurst(const bool force) {
  if (burstReports_.empty()) return;
  const uint32_t now = millis();
  if (!force && now - burstLastMs_ < kBurstIdleMs && now - burstStartMs_ < kBurstMaxMs) return;
  std::vector<std::vector<uint8_t>> reports;
  reports.swap(burstReports_);
  BleReportCapture cap;
  cap.packets = uniquePackets(reports);
  cap.data = fingerprintBurst(reports);
  cap.summary = burstSummary(reports);
  if (cap.packets.empty() && cap.data.size() <= 1) return;
  emitAction(cap);
}

void BlePageTurner::emitAction(const BleReportCapture& cap) {
  {
    std::lock_guard<std::mutex> lock(reportMutex_);
    lastReport_ = cap;
  }
  {
    std::lock_guard<std::mutex> lock(statsMutex_);
    lastActionName_ = cap.summary.empty() ? actionNameFor(cap.data) : cap.summary;
  }
  haveReport_ = true;
  if (sessionMode_ == kModePair || sessionMode_ == kModeBind) return;

  const BleBinding binding = snapshotBinding();
  const int side = matchBurst(cap, binding);
  const bool fwd = side > 0;
  const bool back = side < 0;
  if (fwd) forwardFlag_ = true;
  else if (back) backFlag_ = true;

  if (sessionMode_ == kModeTest) {
    std::lock_guard<std::mutex> lock(testMutex_);
    if (fwd) ++testResult_.forwardMatches;
    else if (back) ++testResult_.backMatches;
    else ++testResult_.unknownReports;
  }
}

void BlePageTurner::publishScanResults(const std::vector<BleScanEntry>& devices) {
  std::vector<BleScanEntry> found = devices;
  sortScan(found);
  {
    std::lock_guard<std::mutex> lock(scanMutex_);
    scanResults_ = std::move(found);
  }
  scanFound_ = static_cast<int>(scanResults_.size());
}

void BlePageTurner::startScan(const uint32_t seconds) {
  requestStop();
  sessionActive_ = false;
  scanSeconds_ = seconds == 0 ? 6 : seconds;
  scanFound_ = 0;
  scanState_ = 1;
  scanRequested_ = true;
  {
    std::lock_guard<std::mutex> lock(scanMutex_);
    scanResults_.clear();
  }
  ensureWorker();
  if (worker_) xTaskNotifyGive(static_cast<TaskHandle_t>(worker_));
}

void BlePageTurner::abortScan() {
  scanAbort_ = true;
  if (worker_) xTaskNotifyGive(static_cast<TaskHandle_t>(worker_));
}

bool BlePageTurner::scanDone() const { return scanState_ == 2; }

std::vector<BlePageTurner::BleScanEntry> BlePageTurner::scanResults() const {
  std::lock_guard<std::mutex> lock(scanMutex_);
  return scanResults_;
}

void BlePageTurner::startSession(const std::string& address, const uint8_t addrType, const int mode) {
  requestStop();
  targetAddress_ = address;
  targetAddrType_ = addrType;
  sessionMode_ = mode;
  if (mode == kModeTest) resetTestResult();
  if (mode == kModePair) clearBondsRequested_ = true;
  stopRequested_ = false;
  scanAbort_ = false;
  scanRequested_ = false;
  ++sessionGen_;
  sessionActive_ = true;
  ensureWorker();
  if (worker_) xTaskNotifyGive(static_cast<TaskHandle_t>(worker_));
}

void BlePageTurner::connectRemote(const std::string& address, const uint8_t addrType) {
  startSession(address, addrType, kModePair);
}

void BlePageTurner::connectForTest(const std::string& address, const uint8_t addrType) {
  startSession(address, addrType, kModeTest);
}

void BlePageTurner::beginBindSession() {
  const BleBinding binding = snapshotBinding();
  if (binding.address.empty()) return;
  if (sessionActive_ && connected_) {
    sessionMode_ = kModeBind;
    clearReports();
    resetReportStats();
    return;
  }
  startSession(binding.address, binding.addrType, kModeBind);
}

void BlePageTurner::disconnectRemote() { requestStop(); sessionActive_ = false; sessionMode_ = kModeIdle; }

BlePageTurner::BleTestResult BlePageTurner::testResult() const {
  std::lock_guard<std::mutex> lock(testMutex_);
  return testResult_;
}

void BlePageTurner::resetTestResult() {
  std::lock_guard<std::mutex> lock(testMutex_);
  testResult_ = BleTestResult{};
}

void BlePageTurner::clearReports() { haveReport_ = false; }

bool BlePageTurner::takeReport(BleReportCapture& out) {
  if (!haveReport_.exchange(false)) return false;
  std::lock_guard<std::mutex> lock(reportMutex_);
  out = lastReport_;
  return true;
}

std::string BlePageTurner::lastReportHex() const {
  std::lock_guard<std::mutex> lock(statsMutex_);
  return lastReportHex_;
}

std::string BlePageTurner::lastActionName() const {
  std::lock_guard<std::mutex> lock(statsMutex_);
  return lastActionName_;
}

void BlePageTurner::resetReportStats() {
  reportCount_ = 0;
  notifyCount_ = 0;
  std::lock_guard<std::mutex> lock(statsMutex_);
  lastReportHex_.clear();
  lastActionName_.clear();
}

void BlePageTurner::keepLinkForTest() {
  sessionMode_ = kModeTest;
  resetTestResult();
  resetReportStats();
  clearReports();
}

void BlePageTurner::keepLinkForBind() {
  sessionMode_ = kModeBind;
  resetReportStats();
  clearReports();
}
