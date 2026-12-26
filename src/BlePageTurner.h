#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

// One HID press captured from a BLE remote. `data` is a compact fingerprint of
// the burst; `packets` are the distinct reports that arrived during the press.
struct BleReportCapture {
  std::string serviceUuid;
  std::string charUuid;
  std::vector<uint8_t> data;
  std::vector<std::vector<uint8_t>> packets;
  std::string summary;
};

// Saved remote plus the two button presses captured during binding.
struct BleBinding {
  std::string address;
  uint8_t addrType = 1;
  std::string name;
  std::string serviceUuid;
  std::string forwardCharUuid;
  std::vector<uint8_t> forwardReport;
  std::vector<std::vector<uint8_t>> forwardPackets;
  bool hasForward = false;
  std::string backCharUuid;
  std::vector<uint8_t> backReport;
  std::vector<std::vector<uint8_t>> backPackets;
  bool hasBack = false;

  bool paired() const { return !address.empty(); }
  bool bound() const { return hasForward || hasBack; }
};

// BLE HID page-turner. The reader is the GATT central.
//
// Every NimBLE call runs on one worker task. The UI thread only sets flags.
// Scan never uses advertised-device callbacks: it starts a timed discovery,
// waits for it to finish or hit a deadline, then copies NimBLE's own result
// list. That avoids the active-scan trap where a device is stored internally
// but never reported because the scan response never arrived.
class BlePageTurner {
 public:
  static BlePageTurner& instance();

  void loadFromFile();
  bool saveToFile();

  const BleBinding& binding() const { return binding_; }
  void applyBinding(const BleBinding& b);

  void startReader();
  void stopReader();
  void ensureReaderLink();
  void keepAlive();
  void enableUntilSleep();
  void disableForSleep();
  bool sessionEnabled() const { return sessionEnabled_; }
  bool running() const { return running_; }

  bool consumeForward();
  bool consumeBack();
  bool hasPendingForward() const { return forwardFlag_; }
  bool hasPendingBack() const { return backFlag_; }
  void clearPending();
  bool hadActivity();

  struct BleScanEntry {
    std::string address;
    std::string name;
    uint8_t addrType = 1;
    bool advertisesHid = false;
    int rssi = 0;
  };

  void startScan(uint32_t seconds = 6);
  bool scanDone() const;
  int scanFound() const { return scanFound_; }
  std::vector<BleScanEntry> scanResults() const;

  void connectRemote(const std::string& address, uint8_t addrType);
  void connectForTest(const std::string& address, uint8_t addrType);
  void beginBindSession();
  void deleteBonds();
  void disconnectRemote();
  void abortScan();
  bool connected() const { return connected_; }

  bool takeReport(BleReportCapture& out);
  void clearReports();

  struct BleTestResult {
    int forwardMatches = 0;
    int backMatches = 0;
    int unknownReports = 0;
  };
  BleTestResult testResult() const;
  void resetTestResult();

  // Live HID evidence for the pairing/test screens. Serial is unused.
  int reportCount() const { return reportCount_; }
  int notifyCount() const { return notifyCount_; }
  int subscribedCount() const { return subscribedCount_; }
  int cccdAckCount() const { return cccdAckCount_; }
  bool encrypted() const { return encrypted_; }
  std::string lastReportHex() const;
  std::string lastActionName() const;
  void resetReportStats();
  void keepLinkForTest();
  void keepLinkForBind();

  bool active() const { return sessionActive_; }
  bool radioOn() const;

 private:
  BlePageTurner() = default;

  static void workerEntry(void* arg);
  void workerLoop();
  void ensureWorker();
  void ensureHost();
  void runScan();
  void runSession(uint32_t gen);
  void startSession(const std::string& address, uint8_t addrType, int mode);
  void requestStop();
  void publishScanResults(const std::vector<BleScanEntry>& devices);
  void onNotify(uint8_t* data, size_t len);
  void drainNotifyQueue();
  void flushBurst(bool force);
  void emitAction(const BleReportCapture& cap);
  BleBinding snapshotBinding() const;

  BleBinding binding_;
  mutable std::mutex bindingMutex_;
  std::atomic<bool> sessionEnabled_{false};

  std::atomic<bool> forwardFlag_{false};
  std::atomic<bool> backFlag_{false};
  std::atomic<bool> activityFlag_{false};
  std::atomic<bool> running_{false};
  std::atomic<bool> connected_{false};
  std::atomic<bool> stopRequested_{false};
  std::atomic<bool> sessionActive_{false};
  std::atomic<uint32_t> sessionGen_{0};
  std::atomic<bool> hostUp_{false};
  std::atomic<bool> clearBondsRequested_{false};
  std::atomic<int> sessionMode_{0};

  std::string targetAddress_;
  uint8_t targetAddrType_ = 1;

  std::atomic<int> scanState_{0};
  std::atomic<bool> scanRequested_{false};
  std::atomic<bool> scanAbort_{false};
  std::atomic<int> scanFound_{0};
  uint32_t scanSeconds_ = 6;
  std::vector<BleScanEntry> scanResults_;
  mutable std::mutex scanMutex_;

  std::atomic<bool> haveReport_{false};
  BleReportCapture lastReport_;
  std::mutex reportMutex_;
  std::atomic<uint32_t> lastAcceptedReportMs_{0};
  std::atomic<int> reportCount_{0};
  std::atomic<int> notifyCount_{0};
  std::atomic<int> subscribedCount_{0};
  std::atomic<int> cccdAckCount_{0};
  std::atomic<bool> encrypted_{false};
  std::string lastReportHex_;
  std::string lastActionName_;
  mutable std::mutex statsMutex_;

  BleTestResult testResult_;
  mutable std::mutex testMutex_;

  void* worker_ = nullptr;
  bool workerCreated_ = false;

  static constexpr int kNotifySlots = 48;
  static constexpr int kNotifyMax = 24;
  struct NotifySlot {
    uint8_t len = 0;
    uint8_t data[kNotifyMax] = {};
  };
  NotifySlot notifyQ_[kNotifySlots];
  std::atomic<uint8_t> notifyHead_{0};
  std::atomic<uint8_t> notifyTail_{0};

  std::vector<std::vector<uint8_t>> burstReports_;
  uint32_t burstStartMs_ = 0;
  uint32_t burstLastMs_ = 0;
};

#define BLE_PAGE_TURNER BlePageTurner::instance()
