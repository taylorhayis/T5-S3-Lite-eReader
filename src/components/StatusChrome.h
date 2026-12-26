#pragma once

#include "components/themes/BaseTheme.h"

class GfxRenderer;

// The home status row: brightness, battery, and the rule under them.
// Settings uses the same row, with a back button in the clock's place.
namespace StatusChrome {

constexpr int kSide = 18;
constexpr int kStatusY = 12;
constexpr int kBlockShadow = 6;

// Solid offset shadow used under home tiles, settings cards, and the side rails.
void drawBlockShadow(GfxRenderer& renderer, int x, int y, int width, int height, int radius);

int statusLine(const GfxRenderer& renderer);
int ruleY(const GfxRenderer& renderer);
int contentTop(const GfxRenderer& renderer);

void drawRightCluster(GfxRenderer& renderer, int pageWidth);
// Bluetooth rune. Returns the width used, or 0 when the radio is off.
int drawBtOnMark(const GfxRenderer& renderer, int rightX, int y);
void drawRule(GfxRenderer& renderer, int pageWidth);
Rect backlightHitRect(const GfxRenderer& renderer, int pageWidth);

struct BrightnessModal {
  Rect card;
  Rect minus;
  Rect plus;
  Rect slider;
  Rect toggle;
};

BrightnessModal brightnessModal(int pageWidth, int pageHeight);
int sliderLevelForTap(const Rect& slider, int x);
void drawBrightnessModal(GfxRenderer& renderer, const BrightnessModal& modal);
// Handles the slider, the + and - buttons, and the on/off switch.
// Returns false when the tap is outside the card.
bool handleBrightnessModalTap(const BrightnessModal& modal, int x, int y);

void setBrightnessPoint(int level);
void toggleBacklightPower();
// Writes the backlight to disk on the main loop, not inside the touch handler.
void persistBacklightIfDirty();

// Pill used on the left of a top bar. x and y are the pill's top-left.
Rect backButtonRect(const GfxRenderer& renderer, int x, int y);
// Back pill in the clock's place on the status row.
Rect statusBackButton(const GfxRenderer& renderer);
void drawBackButton(GfxRenderer& renderer, const Rect& button);

}  // namespace StatusChrome
