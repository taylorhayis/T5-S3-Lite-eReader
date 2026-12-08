#include "WifiRadio.h"

#include <GfxRenderer.h>
#include <WiFi.h>

#include "fontIds.h"

bool wifiRadioIsOn() { return WiFi.getMode() != WIFI_OFF; }

void wifiRadioEnsureOff() {
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  if (WiFi.getMode() != WIFI_OFF) {
    WiFi.softAPdisconnect(true);
    WiFi.disconnect(false);
    delay(30);
  }
  WiFi.mode(WIFI_OFF);
}

int drawWifiOnMark(const GfxRenderer& renderer, const int rightX, const int y) {
  if (!wifiRadioIsOn()) {
    return 0;
  }
  const char* label = "Wi-Fi";
  const int textWidth = renderer.getTextWidth(SMALL_FONT_ID, label, EpdFontFamily::BOLD);
  renderer.drawText(SMALL_FONT_ID, rightX - textWidth, y, label, true, EpdFontFamily::BOLD);
  return textWidth + 8;
}
