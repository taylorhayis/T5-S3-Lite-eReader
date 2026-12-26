#include "HomeActivity.h"

#include <Bitmap.h>
#include <Board.h>
#include <Epub.h>
#include <FontCacheManager.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Utf8.h>
#include <Xtc.h>

#include <esp_heap_caps.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "AppsActivity.h"
#include "NotesActivity.h"
#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "MappedInputManager.h"
#include "RecentBooksStore.h"
#include "components/StatusChrome.h"
#include "components/UITheme.h"
#include "components/icons/cover.h"
#include "components/icons/folder.h"
#include "components/icons/recent.h"
#include "components/icons/settings2.h"
#include "components/icons/text24.h"
#include "fontIds.h"

namespace {
constexpr int kSide = 18;

void paintHomeStatus(GfxRenderer& renderer, const int pageWidth) {
  const int rule = StatusChrome::ruleY(renderer);
  renderer.fillRect(0, 0, pageWidth, rule + 2, false);
  char clockLabel[6] = {};
  if (!SETTINGS.hideClock && halClock.formatTime(clockLabel, sizeof(clockLabel))) {
    renderer.drawText(UI_12_FONT_ID, kSide, StatusChrome::kStatusY, clockLabel, true, EpdFontFamily::REGULAR);
  }
  StatusChrome::drawRightCluster(renderer, pageWidth);
  StatusChrome::drawRule(renderer, pageWidth);
}
constexpr int kCoverW = 148;
constexpr int kCoverH = 228;
constexpr int kButtonH = 52;
constexpr int kCardRadius = 16;
constexpr int kTileRadius = 16;
constexpr int kTileGap = 14;
constexpr int kTileH = 124;
constexpr int kInner = 14;
constexpr int kTextButtonGap = 12;

struct HomeLayout {
  Rect card;
  Rect cover;
  Rect button;
  Rect tiles[5];
};

int textColumnWidth(const int pageWidth) { return pageWidth - kSide * 2 - kInner * 2 - kCoverW - 14; }

HomeLayout layoutHome(const int pageWidth, const int cardY, const int bodyHeight) {
  HomeLayout layout;
  const int cardW = pageWidth - kSide * 2;
  const int cardH = kInner + bodyHeight + kTextButtonGap + kButtonH + kInner;
  layout.card = Rect{kSide, cardY, cardW, cardH};
  layout.cover = Rect{layout.card.x + kInner, layout.card.y + kInner, kCoverW, kCoverH};
  layout.button = Rect{layout.card.x + kInner, layout.card.y + cardH - kInner - kButtonH, cardW - kInner * 2, kButtonH};
  const int tileY = layout.card.y + layout.card.height + 16;
  const int tileW = (cardW - kTileGap) / 2;
  for (int i = 0; i < 5; ++i) {
    const int column = i % 2;
    const int row = i / 2;
    layout.tiles[i] =
        Rect{kSide + column * (tileW + kTileGap), tileY + row * (kTileH + kTileGap), tileW, kTileH};
  }
  return layout;
}

bool isBookFile(const std::string_view name) {
  return FsHelpers::hasEpubExtension(name) || FsHelpers::hasXtcExtension(name) || FsHelpers::hasTxtExtension(name) ||
         FsHelpers::hasMarkdownExtension(name) || FsHelpers::hasBmpExtension(name);
}

int countBooksAt(const std::string& path, const int depth) {
  auto dir = Storage.open(path.c_str());
  if (!dir || !dir.isDirectory()) {
    return 0;
  }
  dir.rewindDirectory();
  int count = 0;
  int seen = 0;
  char name[256];
  for (auto file = dir.openNextFile(); file && seen < 300; file = dir.openNextFile(), ++seen) {
    file.getName(name, sizeof(name));
    if (name[0] == '.' || strcmp(name, "System Volume Information") == 0) {
      continue;
    }
    if (file.isDirectory()) {
      if (depth > 0) {
        std::string child = path;
        if (child.empty() || child.back() != '/') child += '/';
        child += name;
        count += countBooksAt(child, depth - 1);
      }
    } else if (isBookFile(name)) {
      count++;
    }
  }
  dir.close();
  return count;
}

int countNotes() {
  auto dir = Storage.open("/Notes");
  if (!dir || !dir.isDirectory()) {
    return 0;
  }
  dir.rewindDirectory();
  int count = 0;
  char name[256];
  for (auto file = dir.openNextFile(); file; file = dir.openNextFile()) {
    file.getName(name, sizeof(name));
    if (name[0] == '.' || file.isDirectory()) continue;
    count++;
  }
  dir.close();
  return count;
}

std::string countLabel(const int count, const char* singular, const char* plural) {
  if (count == 1) return std::string("1 ") + singular;
  return std::to_string(count) + " " + plural;
}

int wrappedTitleHeight(const GfxRenderer& renderer, const int maxWidth, const std::string& title) {
  const int fontId = NOTOSANS_16_FONT_ID;
  const int lineHeight = renderer.getLineHeight(fontId);
  if (title.empty() || maxWidth <= 0) return 0;
  if (renderer.getTextWidth(fontId, title.c_str(), EpdFontFamily::BOLD) <= maxWidth) return lineHeight;

  size_t split = title.size();
  while (split > 0 &&
         renderer.getTextWidth(fontId, title.substr(0, split).c_str(), EpdFontFamily::BOLD) > maxWidth) {
    const size_t space = title.rfind(' ', split - 1);
    if (space == std::string::npos) break;
    split = space;
  }
  const bool twoLines = split > 0 && split < title.size();
  if (!twoLines) return lineHeight;
  return lineHeight * 2;
}

int readingBodyHeight(const GfxRenderer& renderer, const int pageWidth, const std::string& title, const bool hasAuthor,
                      const bool hasPage, const bool hasBar, const bool hasChapter) {
  if (title.empty()) return kCoverH;
  int height = renderer.getLineHeight(UI_10_FONT_ID) + 6;
  height += wrappedTitleHeight(renderer, textColumnWidth(pageWidth), title) + 4;
  height += hasAuthor ? renderer.getLineHeight(UI_12_FONT_ID) + 18 : 12;
  if (hasPage) height += renderer.getLineHeight(UI_12_FONT_ID) + 8;
  if (hasBar) height += 16;
  if (hasChapter) height += renderer.getLineHeight(UI_10_FONT_ID);
  return std::max(kCoverH, height);
}

int drawWrappedTitle(const GfxRenderer& renderer, const int x, const int y, const int maxWidth, const std::string& title) {
  const int fontId = NOTOSANS_16_FONT_ID;
  const int lineHeight = renderer.getLineHeight(fontId);
  if (title.empty() || maxWidth <= 0) return 0;
  if (renderer.getTextWidth(fontId, title.c_str(), EpdFontFamily::BOLD) <= maxWidth) {
    renderer.drawText(fontId, x, y, title.c_str(), true, EpdFontFamily::BOLD);
    return lineHeight;
  }

  size_t split = title.size();
  while (split > 0 &&
         renderer.getTextWidth(fontId, title.substr(0, split).c_str(), EpdFontFamily::BOLD) > maxWidth) {
    const size_t space = title.rfind(' ', split - 1);
    if (space == std::string::npos) break;
    split = space;
  }

  std::string first = split > 0 && split < title.size() ? title.substr(0, split) : title;
  std::string rest = split > 0 && split < title.size() ? title.substr(split + 1) : std::string();
  if (renderer.getTextWidth(fontId, first.c_str(), EpdFontFamily::BOLD) > maxWidth) {
    first = renderer.truncatedText(fontId, title.c_str(), maxWidth, EpdFontFamily::BOLD);
    rest.clear();
  }
  renderer.drawText(fontId, x, y, first.c_str(), true, EpdFontFamily::BOLD);
  if (rest.empty()) return lineHeight;
  const std::string second = renderer.truncatedText(fontId, rest.c_str(), maxWidth, EpdFontFamily::BOLD);
  renderer.drawText(fontId, x, y + lineHeight, second.c_str(), true, EpdFontFamily::BOLD);
  return lineHeight * 2;
}

bool containsPoint(const Rect& rect, const int x, const int y) {
  return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}
}  // namespace

int HomeActivity::getMenuItemCount() const { return 5 + static_cast<int>(recentBooks.size()); }

void HomeActivity::loadHomeDetails() {
  pageLabel.clear();
  percentLabel.clear();
  chapterLabel.clear();
  progressPercent = -1;
  bookCount = countBooksAt("/", 1);
  noteCount = countNotes();
  recentCount = 0;
  for (const RecentBook& book : RECENT_BOOKS.getBooks()) {
    if (Storage.exists(book.path.c_str())) recentCount++;
  }
  if (recentBooks.empty()) return;

  const std::string& path = recentBooks[0].path;
  if (FsHelpers::hasEpubExtension(path)) {
    Epub epub(path, "/.crosspoint");
    if (!epub.load(false, true)) return;
    FsFile file;
    if (!Storage.openFileForRead("HOME", epub.getCachePath() + "/progress.bin", file)) return;
    uint8_t data[6] = {};
    const int dataSize = file.read(data, 6);
    file.close();
    if (dataSize < 4) return;
    const int spine = data[0] + (data[1] << 8);
    int page = data[2] + (data[3] << 8);
    int pageCount = dataSize == 6 ? data[4] + (data[5] << 8) : 0;
    if (page == UINT16_MAX) return;
    if (pageCount > 0) {
      pageLabel = "Page " + std::to_string(page + 1) + " / " + std::to_string(pageCount);
      const float through = static_cast<float>(page + 1) / static_cast<float>(pageCount);
      progressPercent = std::clamp(static_cast<int>(epub.calculateProgress(spine, through) * 100.0f + 0.5f), 0, 100);
      percentLabel = std::to_string(progressPercent) + "%";
    }
    const int tocIndex = epub.getTocIndexForSpineIndex(spine);
    if (tocIndex >= 0) {
      const auto item = epub.getTocItem(tocIndex);
      if (!item.title.empty()) {
        chapterLabel = "Ch. " + std::to_string(tocIndex + 1) + " · " + item.title;
      }
    }
    return;
  }

  if (FsHelpers::hasXtcExtension(path)) {
    Xtc xtc(path, "/.crosspoint");
    if (!xtc.load()) return;
    FsFile file;
    uint32_t page = 0;
    if (Storage.openFileForRead("HOME", xtc.getCachePath() + "/progress.bin", file)) {
      uint8_t data[4] = {};
      if (file.read(data, 4) == 4) {
        page = data[0] | (data[1] << 8) | (data[2] << 16) | (data[3] << 24);
      }
      file.close();
    }
    const uint32_t pageCount = xtc.getPageCount();
    if (pageCount == 0 || page >= pageCount) return;
    pageLabel = "Page " + std::to_string(page + 1) + " / " + std::to_string(pageCount);
    progressPercent = std::clamp(static_cast<int>((page + 1) * 100 / pageCount), 0, 100);
    percentLabel = std::to_string(progressPercent) + "%";
    if (xtc.hasChapters()) {
      for (const auto& chapter : xtc.getChapters()) {
        if (page >= chapter.startPage && page <= chapter.endPage && !chapter.name.empty()) {
          chapterLabel = chapter.name;
          break;
        }
      }
    }
  }
}

void HomeActivity::loadRecentBooks(int maxBooks) {
  recentBooks.clear();
  const auto& books = RECENT_BOOKS.getBooks();
  recentBooks.reserve(std::min(static_cast<int>(books.size()), maxBooks));

  for (const RecentBook& book : books) {
    // Limit to maximum number of recent books
    if (recentBooks.size() >= maxBooks) {
      break;
    }

    // Skip if file no longer exists
    if (!Storage.exists(book.path.c_str())) {
      continue;
    }

    recentBooks.push_back(book);
  }
}

bool HomeActivity::needsRecentCovers(int coverHeight) const {
  for (const RecentBook& book : recentBooks) {
    if (book.coverBmpPath.empty()) {
      continue;
    }

    const std::string coverPath = UITheme::getCoverThumbPath(book.coverBmpPath, coverHeight);
    if (Storage.exists(coverPath.c_str())) {
      continue;
    }

    if (FsHelpers::hasEpubExtension(book.path) || FsHelpers::hasXtcExtension(book.path)) {
      return true;
    }
  }

  return false;
}

void HomeActivity::loadRecentCovers(int coverHeight) {
  recentsLoading = true;
  bool showingLoading = false;
  Rect popupRect;

  int progress = 0;
  for (RecentBook& book : recentBooks) {
    if (!book.coverBmpPath.empty()) {
      std::string coverPath = UITheme::getCoverThumbPath(book.coverBmpPath, coverHeight);
      if (!Storage.exists(coverPath.c_str())) {
        // If epub, try to load the metadata for title/author and cover
        if (FsHelpers::hasEpubExtension(book.path)) {
          Epub epub(book.path, "/.crosspoint");
          // Skip loading css since we only need metadata here
          epub.load(false, true);

          // Try to generate thumbnail image for Continue Reading card
          if (!showingLoading) {
            showingLoading = true;
            popupRect = GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
          }
          GUI.fillPopupProgress(renderer, popupRect, 10 + progress * (90 / recentBooks.size()));
          bool success = epub.generateThumbBmp(coverHeight);
          if (!success) {
            RECENT_BOOKS.updateBook(book.path, book.title, book.author, "");
            book.coverBmpPath = "";
          }
          coverRendered = false;
          requestUpdate();
        } else if (FsHelpers::hasXtcExtension(book.path)) {
          // Handle XTC file
          Xtc xtc(book.path, "/.crosspoint");
          if (xtc.load()) {
            // Try to generate thumbnail image for Continue Reading card
            if (!showingLoading) {
              showingLoading = true;
              popupRect = GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
            }
            GUI.fillPopupProgress(renderer, popupRect, 10 + progress * (90 / recentBooks.size()));
            bool success = xtc.generateThumbBmp(coverHeight);
            if (!success) {
              RECENT_BOOKS.updateBook(book.path, book.title, book.author, "");
              book.coverBmpPath = "";
            }
            coverRendered = false;
            requestUpdate();
          }
        }
      }
    }
    progress++;
  }

  recentsLoaded = true;
  recentsLoading = false;
}

void HomeActivity::onEnter() {
  Activity::onEnter();

  selectorIndex = 0;
  recentsLoading = false;
  firstRenderDone = false;
  coverRendered = false;
  coverBufferStored = false;
  lastVisibleTextPrewarmKey.clear();

  loadRecentBooks(1);
  loadHomeDetails();
  recentsLoaded = !needsRecentCovers(kCoverH);

  // Trigger first update
  requestUpdate();
}

void HomeActivity::onExit() {
  Activity::onExit();

  // Free the stored cover buffer if any
  freeCoverBuffer();
  lastVisibleTextPrewarmKey.clear();
}

bool HomeActivity::storeCoverBuffer() {
  uint8_t* frameBuffer = renderer.getFrameBuffer();
  if (!frameBuffer) {
    return false;
  }

  // Free any existing buffer first
  freeCoverBuffer();

  const size_t bufferSize = renderer.getBufferSize();
  coverBuffer = static_cast<uint8_t*>(heap_caps_malloc(bufferSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!coverBuffer) {
    coverBuffer = static_cast<uint8_t*>(malloc(bufferSize));
  }
  if (!coverBuffer) {
    return false;
  }

  memcpy(coverBuffer, frameBuffer, bufferSize);
  return true;
}

bool HomeActivity::restoreCoverBuffer() {
  if (!coverBuffer) {
    return false;
  }

  uint8_t* frameBuffer = renderer.getFrameBuffer();
  if (!frameBuffer) {
    return false;
  }

  const size_t bufferSize = renderer.getBufferSize();
  memcpy(frameBuffer, coverBuffer, bufferSize);
  return true;
}

void HomeActivity::freeCoverBuffer() {
  if (coverBuffer) {
    heap_caps_free(coverBuffer);
    coverBuffer = nullptr;
  }
  coverBufferStored = false;
}

void HomeActivity::setBrightnessPoint(const int level) {
  StatusChrome::setBrightnessPoint(level);
  requestUpdate();
}

void HomeActivity::toggleBacklightPower() {
  StatusChrome::toggleBacklightPower();
  requestUpdate();
}

void HomeActivity::loop() {
  if (brightnessOpen) {
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Right},
                                         [this] { setBrightnessPoint(SETTINGS.backlightLevel + 1); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Left},
                                         [this] { setBrightnessPoint(SETTINGS.backlightLevel - 1); });
    if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      brightnessOpen = false;
      requestUpdate();
    } else if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      toggleBacklightPower();
    }
    return;
  }

  // Keep the home clock event-driven. Idle RTC polling here caused periodic
  // redraws and repeated I2C traffic while the device sat on the home screen.
  // Keep SD/EPUB thumbnail work out of the render task; it can be slow enough to stress the render mutex/stack.
  if (firstRenderDone && !recentsLoaded && !recentsLoading) {
    loadRecentCovers(kCoverH);
    requestUpdate();
    return;
  }

  const int menuCount = getMenuItemCount();

  buttonNavigator.onNext([this, menuCount] {
    selectorIndex = ButtonNavigator::nextIndex(selectorIndex, menuCount);
    requestUpdate();
  });

  buttonNavigator.onPrevious([this, menuCount] {
    selectorIndex = ButtonNavigator::previousIndex(selectorIndex, menuCount);
    requestUpdate();
  });

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    activateSelection(selectorIndex);
  }
}

bool HomeActivity::onTouchTap(int16_t x, int16_t y) {
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  const int statusLine = renderer.getLineHeight(UI_12_FONT_ID);
  if (brightnessOpen) {
    const StatusChrome::BrightnessModal modal = StatusChrome::brightnessModal(pageWidth, pageHeight);
    if (!StatusChrome::handleBrightnessModalTap(modal, x, y)) {
      brightnessOpen = false;
    }
    requestUpdate();
    return true;
  }

  if (Board::capabilities().hasBacklight && containsPoint(StatusChrome::backlightHitRect(renderer, pageWidth), x, y)) {
    brightnessOpen = true;
    requestUpdate();
    return true;
  }

  const int cardY = StatusChrome::contentTop(renderer);
  const int bodyHeight =
      recentBooks.empty()
          ? kCoverH
          : readingBodyHeight(renderer, pageWidth, recentBooks[0].title, !recentBooks[0].author.empty(),
                              !pageLabel.empty(), progressPercent >= 0, !chapterLabel.empty());
  const HomeLayout layout = layoutHome(pageWidth, cardY, bodyHeight);
  if (!recentBooks.empty() && containsPoint(layout.card, x, y)) {
    selectorIndex = 0;
    onSelectBook(recentBooks[0].path);
    return true;
  }

  for (int i = 0; i < 5; ++i) {
    if (!containsPoint(layout.tiles[i], x, y)) continue;
    selectorIndex = static_cast<int>(recentBooks.size()) + i;
    activateSelection(selectorIndex);
    return true;
  }
  return false;
}

void HomeActivity::render(RenderLock&&) {
  const int pageWidth = renderer.getScreenWidth();

  // Brightness changes used to rebuild the whole home screen, including cover
  // decoding. Keep the page that was on screen and only repaint the modal.
  if (coverBufferStored) {
    restoreCoverBuffer();
    paintHomeStatus(renderer, pageWidth);
    if (brightnessOpen) {
      StatusChrome::drawBrightnessModal(renderer,
                                        StatusChrome::brightnessModal(pageWidth, renderer.getScreenHeight()));
    } else {
      freeCoverBuffer();
    }
    renderer.displayBuffer();
    if (!firstRenderDone) firstRenderDone = true;
    return;
  }

  const bool hasBook = !recentBooks.empty();
  const bool bookSelected = hasBook && selectorIndex == 0;
  const int statusLine = renderer.getLineHeight(UI_12_FONT_ID);
  const int cardY = StatusChrome::contentTop(renderer);
  const int bodyHeight =
      hasBook ? readingBodyHeight(renderer, pageWidth, recentBooks[0].title, !recentBooks[0].author.empty(),
                                  !pageLabel.empty(), progressPercent >= 0, !chapterLabel.empty())
              : kCoverH;
  const HomeLayout layout = layoutHome(pageWidth, cardY, bodyHeight);

  renderer.clearScreen();

  if (auto* fcm = renderer.getFontCacheManager()) {
    std::string visibleTextKey = pageLabel + "\n" + chapterLabel;
    if (hasBook) {
      visibleTextKey += "\n" + recentBooks[0].title + "\n" + recentBooks[0].author;
    }
    if (visibleTextKey != lastVisibleTextPrewarmKey) {
      fcm->resetRecordedText();
      if (hasBook) {
        fcm->recordText(recentBooks[0].title.c_str(), NOTOSANS_16_FONT_ID, EpdFontFamily::BOLD);
        fcm->recordText(recentBooks[0].author.c_str(), UI_12_FONT_ID, EpdFontFamily::REGULAR);
      }
      if (!chapterLabel.empty()) {
        fcm->recordText(chapterLabel.c_str(), UI_10_FONT_ID, EpdFontFamily::REGULAR);
      }
      fcm->prewarmRecordedText();
      lastVisibleTextPrewarmKey = visibleTextKey;
    }
  }

  paintHomeStatus(renderer, pageWidth);

  StatusChrome::drawBlockShadow(renderer, layout.card.x, layout.card.y, layout.card.width, layout.card.height,
                                kCardRadius);
  renderer.fillRoundedRect(layout.card.x, layout.card.y, layout.card.width, layout.card.height, kCardRadius,
                           Color::White);
  renderer.drawRoundedRect(layout.card.x, layout.card.y, layout.card.width, layout.card.height, bookSelected ? 3 : 2,
                           kCardRadius, true);

  if (!hasBook) {
    renderer.drawCenteredText(UI_12_FONT_ID, layout.card.y + layout.card.height / 2 - statusLine / 2,
                              tr(STR_NO_OPEN_BOOK));
  } else {
    const RecentBook& book = recentBooks[0];
    bool drewCover = false;
    if (!book.coverBmpPath.empty()) {
      const std::string coverPath = UITheme::getCoverThumbPath(book.coverBmpPath, kCoverH);
      FsFile file;
      if (Storage.openFileForRead("HOME", coverPath, file)) {
        Bitmap bitmap(file);
        if (bitmap.parseHeaders() == BmpReaderError::Ok && bitmap.getWidth() > 0 && bitmap.getHeight() > 0) {
          const float fit = std::min(static_cast<float>(layout.cover.width) / bitmap.getWidth(),
                                     static_cast<float>(layout.cover.height) / bitmap.getHeight());
          const int drawnW = std::max(1, static_cast<int>(bitmap.getWidth() * std::min(fit, 1.0f)));
          const int drawnH = std::max(1, static_cast<int>(bitmap.getHeight() * std::min(fit, 1.0f)));
          const int drawnX = layout.cover.x + (layout.cover.width - drawnW) / 2;
          const int drawnY = layout.cover.y + (layout.cover.height - drawnH) / 2;
          renderer.drawBitmap(bitmap, drawnX, drawnY, drawnW, drawnH);
          renderer.maskRoundedRectOutsideCorners(drawnX, drawnY, drawnW, drawnH, 8, Color::White);
          renderer.drawRoundedRect(drawnX, drawnY, drawnW, drawnH, 2, 8, true);
          drewCover = true;
        }
        file.close();
      }
    }
    if (!drewCover) {
      renderer.drawRoundedRect(layout.cover.x, layout.cover.y, layout.cover.width, layout.cover.height, 2, 8, true);
      renderer.drawIcon(CoverIcon, layout.cover.x + (layout.cover.width - 32) / 2,
                        layout.cover.y + (layout.cover.height - 32) / 2, 32, 32);
    }

    const int textX = layout.cover.x + layout.cover.width + 14;
    const int textW = layout.card.x + layout.card.width - kInner - textX;
    int textY = layout.cover.y;
    renderer.drawText(UI_10_FONT_ID, textX, textY, "NOW READING", true, EpdFontFamily::BOLD);
    textY += renderer.getLineHeight(UI_10_FONT_ID) + 6;
    textY += drawWrappedTitle(renderer, textX, textY, textW, book.title) + 4;
    if (!book.author.empty()) {
      const std::string author = renderer.truncatedText(UI_12_FONT_ID, book.author.c_str(), textW);
      renderer.drawText(UI_12_FONT_ID, textX, textY, author.c_str());
      textY += renderer.getLineHeight(UI_12_FONT_ID) + 18;
    } else {
      textY += 12;
    }
    if (!pageLabel.empty()) {
      renderer.drawText(UI_12_FONT_ID, textX, textY, pageLabel.c_str());
      if (!percentLabel.empty()) {
        const int percentW = renderer.getTextWidth(UI_12_FONT_ID, percentLabel.c_str());
        renderer.drawText(UI_12_FONT_ID, textX + textW - percentW, textY, percentLabel.c_str());
      }
      textY += renderer.getLineHeight(UI_12_FONT_ID) + 8;
    }
    if (progressPercent >= 0 && textW > 4) {
      renderer.fillRoundedRect(textX, textY, textW, 8, 4, Color::LightGray);
      const int fillW = std::max(progressPercent > 0 ? 8 : 0, textW * progressPercent / 100);
      if (fillW > 0) {
        renderer.fillRoundedRect(textX, textY, std::min(textW, fillW), 8, 4, Color::Black);
      }
      textY += 16;
    }
    if (!chapterLabel.empty()) {
      const std::string chapter = renderer.truncatedText(UI_10_FONT_ID, chapterLabel.c_str(), textW);
      renderer.drawText(UI_10_FONT_ID, textX, textY, chapter.c_str());
    }

    renderer.fillRoundedRect(layout.button.x, layout.button.y, layout.button.width, layout.button.height, 14,
                             Color::Black);
    const char* continueText = tr(STR_CONTINUE_READING);
    const int continueW = renderer.getTextWidth(UI_12_FONT_ID, continueText, EpdFontFamily::BOLD);
    constexpr int bookGlyphW = 18;
    const int groupW = bookGlyphW + 10 + continueW;
    const int groupX = layout.button.x + (layout.button.width - groupW) / 2;
    const int glyphY = layout.button.y + (layout.button.height - 14) / 2;
    renderer.drawRect(groupX, glyphY, bookGlyphW, 14, false);
    renderer.drawLine(groupX + 9, glyphY, groupX + 9, glyphY + 13, 1, false);
    const int continueY = layout.button.y + (layout.button.height - renderer.getLineHeight(UI_12_FONT_ID)) / 2;
    renderer.drawText(UI_12_FONT_ID, groupX + bookGlyphW + 10, continueY, continueText, false, EpdFontFamily::BOLD);
  }

  const char* titles[5] = {tr(STR_BROWSE_FILES), tr(STR_MENU_RECENT_BOOKS), "Notes", tr(STR_SETTINGS_TITLE), "Apps"};
  const std::string subtitles[5] = {
      countLabel(bookCount, "book", "books"),
      recentCount > 0 ? countLabel(recentCount, "book in progress", "books in progress") : "None in progress",
      countLabel(noteCount, "note", "notes"),
      "Backlight, Wi-Fi & Font",
      "Load and boot slot 1",
  };
  const uint8_t* icons[5] = {FolderIcon, RecentIcon, Text24Icon, Settings2Icon, FolderIcon};
  const int iconSizes[5] = {32, 32, 24, 32, 32};

  for (int i = 0; i < 5; ++i) {
    const Rect& tile = layout.tiles[i];
    const bool selected = selectorIndex == static_cast<int>(recentBooks.size()) + i;
    StatusChrome::drawBlockShadow(renderer, tile.x, tile.y, tile.width, tile.height, kTileRadius);
    renderer.fillRoundedRect(tile.x, tile.y, tile.width, tile.height, kTileRadius,
                             selected ? Color::Black : Color::White);
    if (!selected) {
      renderer.drawRoundedRect(tile.x, tile.y, tile.width, tile.height, 2, kTileRadius, true);
    }
    const int contentX = tile.x + 16;
    const int iconY = tile.y + 16;
    if (!selected) {
      const int iconX = contentX + (32 - iconSizes[i]) / 2;
      renderer.drawIcon(icons[i], iconX, iconY + (32 - iconSizes[i]) / 2, iconSizes[i], iconSizes[i]);
    }
    const int titleY = iconY + 32 + 10;
    const int textW = tile.width - 32;
    const std::string title = renderer.truncatedText(UI_12_FONT_ID, titles[i], textW, EpdFontFamily::BOLD);
    renderer.drawText(UI_12_FONT_ID, contentX, titleY, title.c_str(), !selected, EpdFontFamily::BOLD);
    const std::string subtitle =
        renderer.truncatedText(UI_10_FONT_ID, subtitles[i].c_str(), textW, EpdFontFamily::REGULAR);
    renderer.drawText(UI_10_FONT_ID, contentX, titleY + renderer.getLineHeight(UI_12_FONT_ID) + 2, subtitle.c_str(),
                      !selected);
  }

  if (brightnessOpen) {
    coverBufferStored = storeCoverBuffer();
    StatusChrome::drawBrightnessModal(renderer, StatusChrome::brightnessModal(pageWidth, renderer.getScreenHeight()));
  }

  renderer.displayBuffer();

  if (!firstRenderDone) {
    firstRenderDone = true;
  }
}

void HomeActivity::onSelectBook(const std::string& path) { activityManager.goToReader(path); }

void HomeActivity::activateSelection(int index) {
  if (index < static_cast<int>(recentBooks.size())) {
    onSelectBook(recentBooks[index].path);
    return;
  }
  switch (index - static_cast<int>(recentBooks.size())) {
    case 0:
      onFileBrowserOpen();
      break;
    case 1:
      onRecentsOpen();
      break;
    case 2:
      onNotesOpen();
      break;
    case 3:
      onSettingsOpen();
      break;
    case 4:
      onAppsOpen();
      break;
    default:
      break;
  }
}

void HomeActivity::onFileBrowserOpen() { activityManager.goToFileBrowser(); }

void HomeActivity::onRecentsOpen() { activityManager.goToRecentBooks(); }

void HomeActivity::onSettingsOpen() { activityManager.goToSettings(); }

void HomeActivity::onNotesOpen() {
  startActivityForResult(std::make_unique<NotesActivity>(renderer, mappedInput), [](const ActivityResult&) {});
}

void HomeActivity::onAppsOpen() {
  startActivityForResult(std::make_unique<AppsActivity>(renderer, mappedInput), [](const ActivityResult&) {});
}

void HomeActivity::onOpdsBrowserOpen() { activityManager.goToBrowser(); }
