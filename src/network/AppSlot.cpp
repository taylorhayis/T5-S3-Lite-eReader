#include "AppSlot.h"

#include <Arduino.h>
#include <Logging.h>
#include <esp_partition.h>

#include "OtaBootSwitch.h"

namespace app_slot {

bool boot(const int slot) {
  if (slot != 0 && slot != 1) return false;
  const auto subtype = slot == 0 ? ESP_PARTITION_SUBTYPE_APP_OTA_0 : ESP_PARTITION_SUBTYPE_APP_OTA_1;
  const esp_partition_t* dest = esp_partition_find_first(ESP_PARTITION_TYPE_APP, subtype, nullptr);
  if (!dest) {
    LOG_ERR("APP", "slot %d partition missing", slot);
    return false;
  }
  if (!ota_boot::switchTo(dest)) {
    LOG_ERR("APP", "could not select slot %d", slot);
    return false;
  }
  LOG_INF("APP", "rebooting into slot %d", slot);
  delay(50);
  ESP.restart();
  return true;
}

}  // namespace app_slot
