#pragma once

class GfxRenderer;

// True while the radio is in station or access-point mode.
bool wifiRadioIsOn();

// Drop any connection and power the radio down. Safe to call when it is already off.
void wifiRadioEnsureOff();

// Draws "Wi-Fi" ending at rightX when the radio is on. Returns the width reserved, including a gap.
int drawWifiOnMark(const GfxRenderer& renderer, int rightX, int y);
