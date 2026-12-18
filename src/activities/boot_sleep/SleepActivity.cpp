#include "SleepActivity.h"

#include <Epub.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Txt.h>
#include <Xtc.h>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "images/Logo120.h"

namespace {

bool sleepHintDrawn = false;
bool deepSleepChrome = false;

void drawArrow(GfxRenderer& renderer, int tipX, int tipY, int length, int halfHeight, bool pointRight) {
  for (int i = 0; i <= length; ++i) {
    const int fromTip = pointRight ? (length - i) : i;
    const int half = halfHeight * fromTip / length;
    const int x = pointRight ? (tipX - length + i) : tipX + i;
    if (half > 0) {
      renderer.fillRect(x, tipY - half, 1, half * 2, true);
    }
  }
}

void drawLabeledPill(GfxRenderer& renderer, const char* label, int pillX, int pillY, int pillWidth, int pillHeight) {
  const int textWidth = renderer.getTextWidth(UI_12_FONT_ID, label, EpdFontFamily::BOLD);
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  renderer.fillRoundedRect(pillX, pillY, pillWidth, pillHeight, pillHeight / 2, Color::Black);
  renderer.drawText(UI_12_FONT_ID, pillX + (pillWidth - textWidth) / 2, pillY + (pillHeight - lineHeight) / 2, label,
                    false, EpdFontFamily::BOLD);
}

void measurePill(GfxRenderer& renderer, const char* label, int& pillWidth, int& pillHeight) {
  const int textWidth = renderer.getTextWidth(UI_12_FONT_ID, label, EpdFontFamily::BOLD);
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  pillWidth = textWidth + 32;
  pillHeight = lineHeight + 16;
}

void drawCenterPill(GfxRenderer& renderer, const char* label) {
  int pillWidth = 0;
  int pillHeight = 0;
  measurePill(renderer, label, pillWidth, pillHeight);
  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();
  const int pillX = (screenWidth - pillWidth) / 2;
  const int pillY = (screenHeight - pillHeight) / 2;
  renderer.fillRoundedRect(pillX - 6, pillY - 6, pillWidth + 12, pillHeight + 12, (pillHeight + 12) / 2, Color::White);
  drawLabeledPill(renderer, label, pillX, pillY, pillWidth, pillHeight);
}

// physicalCenterY is the button height on the unflipped panel. The power and reset
// buttons are on the right; a 180° flip mirrors the pill so it stays next to them.
void drawWakePill(GfxRenderer& renderer, int physicalCenterY) {
  const char* label = "Wake up";
  int pillWidth = 0;
  int pillHeight = 0;
  measurePill(renderer, label, pillWidth, pillHeight);
  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();
  const bool flipped = SETTINGS.flipUi != 0;
  const bool pointRight = !flipped;
  const int arrowLength = 16;
  const int margin = 8;
  const int gap = 6;

  int pillY = (flipped ? (screenHeight - physicalCenterY) : physicalCenterY) - pillHeight / 2;
  if (pillY < 8) pillY = 8;
  if (pillY + pillHeight > screenHeight - 8) pillY = screenHeight - 8 - pillHeight;

  const int tipX = pointRight ? (screenWidth - margin) : margin;
  const int pillX = pointRight ? (tipX - arrowLength - gap - pillWidth) : (tipX + arrowLength + gap);
  int plateLeft = pillX < tipX ? pillX : tipX;
  int plateRight = (pillX + pillWidth) > tipX ? (pillX + pillWidth) : tipX;
  plateLeft -= 6;
  plateRight += 6;
  const int plateY = pillY - 6;
  const int plateHeight = pillHeight + 12;
  renderer.fillRoundedRect(plateLeft, plateY, plateRight - plateLeft, plateHeight, plateHeight / 2, Color::White);
  drawLabeledPill(renderer, label, pillX, pillY, pillWidth, pillHeight);
  drawArrow(renderer, tipX, pillY + pillHeight / 2, arrowLength, pillHeight / 3, pointRight);
}

}  // namespace

bool SleepActivity::sleepChromeReady() { return sleepHintDrawn; }

void SleepActivity::useDeepSleepChrome() { deepSleepChrome = true; }

void SleepActivity::presentSleepingHint(GfxRenderer& renderer) {
  renderer.setRenderMode(GfxRenderer::BW);
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  const int height = renderer.getScreenHeight();
  const int powerY = height - height / 4;
  if (deepSleepChrome) {
    drawCenterPill(renderer, "Deep Sleep");
    drawWakePill(renderer, powerY);
  } else {
    // Reset sits on the same side as power, about an eighth of the screen higher.
    drawWakePill(renderer, powerY - height / 8);
  }
  sleepHintDrawn = true;
  deepSleepChrome = false;
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}

void SleepActivity::onEnter() {
  Activity::onEnter();
  sleepHintDrawn = false;

  // Home sleep already works because it draws in portrait, in black and white.
  // Leaving a book must do the same. Applying the reader orientation here and
  // pushing a popup first updates the panel in the middle of tearing the book
  // down, which resets the board.
  renderer.setRenderMode(GfxRenderer::BW);
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);

  // KEEP_LAST leaves the page in place when nothing is open, then adds the wake hint.
  if (APP_STATE.openEpubPath.empty() && activeScreenMode() == CrossPointSettings::SLEEP_SCREEN_MODE::KEEP_LAST) {
    presentSleepingHint(renderer);
    return;
  }

  if (!APP_STATE.openEpubPath.empty()) {
    return renderCoverSleepScreen();
  }

  const char* popupText = poweringOff ? tr(STR_SHUTTING_DOWN) : tr(STR_ENTERING_SLEEP);
  GUI.drawPopup(renderer, popupText);

  switch (activeScreenMode()) {
    case (CrossPointSettings::SLEEP_SCREEN_MODE::BLANK):
      return renderBlankSleepScreen();
    case (CrossPointSettings::SLEEP_SCREEN_MODE::CUSTOM):
      return renderCustomSleepScreen();
    case (CrossPointSettings::SLEEP_SCREEN_MODE::COVER):
      return renderCoverSleepScreen();
    case (CrossPointSettings::SLEEP_SCREEN_MODE::COVER_CUSTOM):
      if (APP_STATE.lastSleepFromReader) {
        return renderCoverSleepScreen();
      } else {
        return renderCustomSleepScreen();
      }
    default:
      return renderDefaultSleepScreen();
  }
}

uint8_t SleepActivity::activeScreenMode() const { return poweringOff ? SETTINGS.powerOffScreen : SETTINGS.sleepScreen; }

uint8_t SleepActivity::activeCoverMode() const {
  return poweringOff ? SETTINGS.powerOffScreenCoverMode : SETTINGS.sleepScreenCoverMode;
}

uint8_t SleepActivity::activeCoverFilter() const {
  return poweringOff ? SETTINGS.powerOffScreenCoverFilter : SETTINGS.sleepScreenCoverFilter;
}

void SleepActivity::renderCustomSleepScreen() const {
  // Check if we have a /.sleep (preferred) or /sleep directory
  const char* sleepDir = nullptr;
  auto dir = Storage.open("/.sleep");

  // Look for sleep.bmp on the root of the sd card to determine if we should
  // render a custom sleep screen instead of the default.
  // This takes priority over the /sleep folder.
  FsFile file;
  if (Storage.openFileForRead("SLP", "/sleep.bmp", file)) {
    Bitmap bitmap(file, true);
    if (bitmap.parseHeaders() == BmpReaderError::Ok) {
      LOG_DBG("SLP", "Loading: /sleep.bmp");
      renderBitmapSleepScreen(bitmap);
      file.close();
      if (dir) dir.close();
      return;
    }
    file.close();
  }

  if (dir && dir.isDirectory()) {
    sleepDir = "/.sleep";
  } else {
    dir = Storage.open("/sleep");
    if (dir && dir.isDirectory()) {
      sleepDir = "/sleep";
    }
  }

  if (sleepDir) {
    std::vector<std::string> files;
    char name[500];
    // collect all valid BMP files
    for (auto dirFile = dir.openNextFile(); dirFile; dirFile = dir.openNextFile()) {
      if (dirFile.isDirectory()) {
        dirFile.close();
        continue;
      }
      dirFile.getName(name, sizeof(name));
      auto filename = std::string(name);
      if (filename[0] == '.') {
        dirFile.close();
        continue;
      }

      if (!FsHelpers::hasBmpExtension(filename)) {
        LOG_DBG("SLP", "Skipping non-.bmp file name: %s", name);
        dirFile.close();
        continue;
      }
      Bitmap bitmap(dirFile);
      if (bitmap.parseHeaders() != BmpReaderError::Ok) {
        LOG_DBG("SLP", "Skipping invalid BMP file: %s", name);
        dirFile.close();
        continue;
      }
      files.emplace_back(filename);
      dirFile.close();
    }
    const auto numFiles = files.size();
    if (numFiles > 0) {
      // Pick a random wallpaper, excluding recently shown ones.
      // Window: up to SLEEP_RECENT_COUNT entries, capped at numFiles-1.
      const uint16_t fileCount = static_cast<uint16_t>(std::min(numFiles, static_cast<size_t>(UINT16_MAX)));
      const uint8_t window =
          static_cast<uint8_t>(std::min(static_cast<size_t>(APP_STATE.recentSleepFill), numFiles - 1));
      auto randomFileIndex = static_cast<uint16_t>(random(fileCount));
      for (uint8_t attempt = 0; attempt < 20 && APP_STATE.isRecentSleep(randomFileIndex, window); attempt++) {
        randomFileIndex = static_cast<uint16_t>(random(fileCount));
      }
      APP_STATE.pushRecentSleep(randomFileIndex);
      APP_STATE.saveToFile();
      const auto filename = std::string(sleepDir) + "/" + files[randomFileIndex];
      FsFile randFile;
      if (Storage.openFileForRead("SLP", filename, randFile)) {
        LOG_DBG("SLP", "Randomly loading: %s/%s", sleepDir, files[randomFileIndex].c_str());
        delay(100);
        Bitmap bitmap(randFile, true);
        if (bitmap.parseHeaders() == BmpReaderError::Ok) {
          renderBitmapSleepScreen(bitmap);
          randFile.close();
          dir.close();
          return;
        }
        randFile.close();
      }
    }
  }
  if (dir) dir.close();

  renderDefaultSleepScreen();
}

void SleepActivity::renderDefaultSleepScreen() const {
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();

  renderer.clearScreen();
  renderer.drawImage(Logo120, (pageWidth - 120) / 2, (pageHeight - 120) / 2, 120, 120);
  renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 + 70, tr(STR_CROSSPOINT), true, EpdFontFamily::BOLD);

#ifdef ENABLE_SERIAL_LOG
  // Debug-only: surface why a Cover sleep screen fell back to the default logo,
  // so this is visible on-device without needing a serial connection.
  if (!coverFallbackReason.empty()) {
    renderer.drawCenteredText(SMALL_FONT_ID, pageHeight / 2 + 145, coverFallbackReason.c_str());
  }
#endif

  // Make sleep screen dark unless light is selected in settings
  if (activeScreenMode() != CrossPointSettings::SLEEP_SCREEN_MODE::LIGHT) {
    renderer.invertScreen();
  }

  presentSleepingHint(renderer);
}

void SleepActivity::renderBitmapSleepScreen(const Bitmap& bitmap) const {
  int x, y;
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  float cropX = 0, cropY = 0;

  LOG_DBG("SLP", "bitmap %d x %d, screen %d x %d", bitmap.getWidth(), bitmap.getHeight(), pageWidth, pageHeight);
  if (bitmap.getWidth() > pageWidth || bitmap.getHeight() > pageHeight) {
    // image will scale, make sure placement is right
    float ratio = static_cast<float>(bitmap.getWidth()) / static_cast<float>(bitmap.getHeight());
    const float screenRatio = static_cast<float>(pageWidth) / static_cast<float>(pageHeight);

    LOG_DBG("SLP", "bitmap ratio: %f, screen ratio: %f", ratio, screenRatio);
    if (ratio > screenRatio) {
      // image wider than viewport ratio, scaled down image needs to be centered vertically
      if (activeCoverMode() == CrossPointSettings::SLEEP_SCREEN_COVER_MODE::CROP) {
        cropX = 1.0f - (screenRatio / ratio);
        LOG_DBG("SLP", "Cropping bitmap x: %f", cropX);
        ratio = (1.0f - cropX) * static_cast<float>(bitmap.getWidth()) / static_cast<float>(bitmap.getHeight());
      }
      x = 0;
      y = std::round((static_cast<float>(pageHeight) - static_cast<float>(pageWidth) / ratio) / 2);
      LOG_DBG("SLP", "Centering with ratio %f to y=%d", ratio, y);
    } else {
      // image taller than viewport ratio, scaled down image needs to be centered horizontally
      if (activeCoverMode() == CrossPointSettings::SLEEP_SCREEN_COVER_MODE::CROP) {
        cropY = 1.0f - (ratio / screenRatio);
        LOG_DBG("SLP", "Cropping bitmap y: %f", cropY);
        ratio = static_cast<float>(bitmap.getWidth()) / ((1.0f - cropY) * static_cast<float>(bitmap.getHeight()));
      }
      x = std::round((static_cast<float>(pageWidth) - static_cast<float>(pageHeight) * ratio) / 2);
      y = 0;
      LOG_DBG("SLP", "Centering with ratio %f to x=%d", ratio, x);
    }
  } else {
    // center the image
    x = (pageWidth - bitmap.getWidth()) / 2;
    y = (pageHeight - bitmap.getHeight()) / 2;
  }

  LOG_DBG("SLP", "drawing to %d x %d", x, y);
  renderer.clearScreen();

  const bool hasGreyscale = bitmap.hasGreyscale() &&
                            activeCoverFilter() == CrossPointSettings::SLEEP_SCREEN_COVER_FILTER::NO_FILTER;

  renderer.drawBitmap(bitmap, x, y, pageWidth, pageHeight, cropX, cropY);

  if (activeCoverFilter() == CrossPointSettings::SLEEP_SCREEN_COVER_FILTER::INVERTED_BLACK_AND_WHITE) {
    renderer.invertScreen();
  }

  // The wake hint is drawn on the black-and-white cover. A grayscale refresh
  // would replace that frame and take the hint with it.
  (void)hasGreyscale;
  presentSleepingHint(renderer);
}

void SleepActivity::renderCoverSleepScreen() const {
  void (SleepActivity::*renderNoCoverSleepScreen)() const;
  switch (activeScreenMode()) {
    case (CrossPointSettings::SLEEP_SCREEN_MODE::COVER_CUSTOM):
      renderNoCoverSleepScreen = &SleepActivity::renderCustomSleepScreen;
      break;
    default:
      renderNoCoverSleepScreen = &SleepActivity::renderDefaultSleepScreen;
      break;
  }

  if (APP_STATE.openEpubPath.empty()) {
    LOG_ERR("SLP", "Cover sleep screen: no book has been opened yet");
    coverFallbackReason = "No book open";
    return (this->*renderNoCoverSleepScreen)();
  }

  std::string coverBmpPath;
  bool cropped = activeCoverMode() == CrossPointSettings::SLEEP_SCREEN_COVER_MODE::CROP;

  // Check if the current book is XTC, TXT, or EPUB
  if (FsHelpers::hasXtcExtension(APP_STATE.openEpubPath)) {
    // Handle XTC file
    Xtc lastXtc(APP_STATE.openEpubPath, "/.crosspoint");
    if (!lastXtc.load()) {
      LOG_ERR("SLP", "Failed to load last XTC");
      coverFallbackReason = "Cover: XTC load failed";
      return (this->*renderNoCoverSleepScreen)();
    }

    if (!lastXtc.generateCoverBmp()) {
      LOG_ERR("SLP", "Failed to generate XTC cover bmp");
      coverFallbackReason = "Cover: XTC bmp gen failed";
      return (this->*renderNoCoverSleepScreen)();
    }

    coverBmpPath = lastXtc.getCoverBmpPath();
  } else if (FsHelpers::hasTxtExtension(APP_STATE.openEpubPath)) {
    // Handle TXT file - looks for cover image in the same folder
    Txt lastTxt(APP_STATE.openEpubPath, "/.crosspoint");
    if (!lastTxt.load()) {
      LOG_ERR("SLP", "Failed to load last TXT");
      coverFallbackReason = "Cover: TXT load failed";
      return (this->*renderNoCoverSleepScreen)();
    }

    if (!lastTxt.generateCoverBmp()) {
      LOG_ERR("SLP", "No cover image found for TXT file");
      coverFallbackReason = "Cover: no TXT cover image";
      return (this->*renderNoCoverSleepScreen)();
    }

    coverBmpPath = lastTxt.getCoverBmpPath();
  } else if (FsHelpers::hasEpubExtension(APP_STATE.openEpubPath)) {
    // Handle EPUB file
    Epub lastEpub(APP_STATE.openEpubPath, "/.crosspoint");
    // Skip loading css since we only need metadata here
    if (!lastEpub.load(true, true)) {
      LOG_ERR("SLP", "Failed to load last epub");
      coverFallbackReason = "Cover: epub load failed";
      return (this->*renderNoCoverSleepScreen)();
    }

    if (!lastEpub.generateCoverBmp(cropped)) {
      LOG_ERR("SLP", "Failed to generate cover bmp");
      coverFallbackReason = "Cover: bmp gen failed";
      return (this->*renderNoCoverSleepScreen)();
    }

    coverBmpPath = lastEpub.getCoverBmpPath(cropped);
  } else {
    LOG_ERR("SLP", "Cover sleep screen: unsupported book type: %s", APP_STATE.openEpubPath.c_str());
    coverFallbackReason = "Cover: unsupported book type";
    return (this->*renderNoCoverSleepScreen)();
  }

  FsFile file;
  if (Storage.openFileForRead("SLP", coverBmpPath, file)) {
    Bitmap bitmap(file);
    if (bitmap.parseHeaders() == BmpReaderError::Ok) {
      LOG_DBG("SLP", "Rendering sleep cover: %s", coverBmpPath.c_str());
      renderBitmapSleepScreen(bitmap);
      return;
    }
    LOG_ERR("SLP", "Cover bmp failed to parse: %s", coverBmpPath.c_str());
    coverFallbackReason = "Cover: bmp parse failed";
  } else {
    LOG_ERR("SLP", "Cover bmp failed to open: %s", coverBmpPath.c_str());
    coverFallbackReason = "Cover: bmp open failed";
  }

  return (this->*renderNoCoverSleepScreen)();
}

void SleepActivity::renderBlankSleepScreen() const {
  renderer.clearScreen();
  presentSleepingHint(renderer);
}
