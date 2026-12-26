#include "FileBrowserActivity.h"

#include <Board.h>
#include <Epub.h>
#include <FontCacheManager.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>

#include <algorithm>
#include <cctype>
#include <functional>

#include "../util/ConfirmationActivity.h"
#include "../util/KeyboardEntryActivity.h"
#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "MappedInputManager.h"
#include "components/StatusChrome.h"
#include "components/icons/book.h"
#include "components/icons/file24.h"
#include "components/icons/folder.h"
#include "components/icons/image24.h"
#include "components/icons/text24.h"
#include "fontIds.h"

namespace {
constexpr unsigned long GO_HOME_MS = 1000;
constexpr char UTF8_ELLIPSIS[] = "\xE2\x80\xA6";
constexpr int kCardGap = 12;
constexpr int kCardRadius = 16;
constexpr int kActionRowGap = 8;

struct FileActionLayout {
  Rect card = Rect(0, 0, 0, 0);
  Rect back = Rect(0, 0, 0, 0);
  Rect rows[3] = {Rect(0, 0, 0, 0), Rect(0, 0, 0, 0), Rect(0, 0, 0, 0)};
  int rowCount = 0;
};

FileActionLayout layoutFileActions(const GfxRenderer& renderer, const int rowCount) {
  FileActionLayout layout;
  layout.rowCount = std::min(rowCount, 3);
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  const int line = renderer.getLineHeight(UI_12_FONT_ID);
  const int rowH = 12 + line + 12;
  const int backH = StatusChrome::statusLine(renderer) + 8;
  const int headerH = 14 + backH + 12;
  const int cardW = pageWidth - 36;
  const int cardX = (pageWidth - cardW) / 2;
  const int cardH = headerH + layout.rowCount * rowH + std::max(0, layout.rowCount - 1) * kActionRowGap + 14;
  int cardY = (pageHeight - cardH) / 2;
  if (cardY < 24) cardY = 24;
  layout.card = Rect{cardX, cardY, cardW, cardH};
  layout.back = StatusChrome::backButtonRect(renderer, cardX + 14, cardY + 14);
  const int rowX = cardX + 14;
  const int rowW = cardW - 28;
  int rowY = layout.back.y + layout.back.height + 12;
  for (int i = 0; i < layout.rowCount; ++i) {
    layout.rows[i] = Rect{rowX, rowY, rowW, rowH};
    rowY += rowH + kActionRowGap;
  }
  return layout;
}

void drawFileActions(GfxRenderer& renderer, const OptionSheet& actions) {
  const FileActionLayout layout = layoutFileActions(renderer, actions.count());
  const int line = renderer.getLineHeight(UI_12_FONT_ID);
  StatusChrome::drawBlockShadow(renderer, layout.card.x, layout.card.y, layout.card.width, layout.card.height, 20);
  renderer.fillRoundedRect(layout.card.x, layout.card.y, layout.card.width, layout.card.height, 20, Color::White);
  renderer.drawRoundedRect(layout.card.x, layout.card.y, layout.card.width, layout.card.height, 3, 20, true);
  StatusChrome::drawBackButton(renderer, layout.back);

  const int titleX = layout.back.x + layout.back.width + 12;
  const int titleMax = std::max(24, layout.card.x + layout.card.width - 14 - titleX);
  const std::string title = renderer.truncatedText(UI_12_FONT_ID, actions.title().c_str(), titleMax, EpdFontFamily::BOLD);
  renderer.drawText(UI_12_FONT_ID, titleX, layout.back.y + (layout.back.height - line) / 2, title.c_str(), true,
                    EpdFontFamily::BOLD);

  for (int i = 0; i < layout.rowCount; ++i) {
    const Rect& row = layout.rows[i];
    const bool focused = i == actions.cursor();
    StatusChrome::drawBlockShadow(renderer, row.x, row.y, row.width, row.height, kCardRadius);
    renderer.fillRoundedRect(row.x, row.y, row.width, row.height, kCardRadius, Color::White);
    renderer.drawRoundedRect(row.x, row.y, row.width, row.height, focused ? 3 : 2, kCardRadius, true);
    const std::string label =
        renderer.truncatedText(UI_12_FONT_ID, actions.choice(i).c_str(), row.width - 28, EpdFontFamily::BOLD);
    renderer.drawText(UI_12_FONT_ID, row.x + 14, row.y + (row.height - line) / 2, label.c_str(), true,
                      EpdFontFamily::BOLD);
  }
}

std::string trimSpaces(std::string name) {
  while (!name.empty() && std::isspace(static_cast<unsigned char>(name.back()))) name.pop_back();
  size_t start = 0;
  while (start < name.size() && std::isspace(static_cast<unsigned char>(name[start]))) ++start;
  return name.substr(start);
}

std::string sanitizeFileName(std::string name) {
  name = trimSpaces(std::move(name));
  std::string out;
  out.reserve(name.size());
  for (const char c : name) {
    const auto u = static_cast<unsigned char>(c);
    if (u < 32 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' ||
        c == '|') {
      continue;
    }
    out.push_back(c);
  }
  if (out == "." || out == "..") return "";
  return out;
}

bool equalIgnoreCase(std::string left, std::string right) {
  std::transform(left.begin(), left.end(), left.begin(), [](unsigned char c) { return std::tolower(c); });
  std::transform(right.begin(), right.end(), right.begin(), [](unsigned char c) { return std::tolower(c); });
  return left == right;
}

std::string cacheDirFor(const std::string& path) {
  const char* prefix = nullptr;
  if (FsHelpers::hasEpubExtension(path)) {
    prefix = "epub_";
  } else if (FsHelpers::hasXtcExtension(path)) {
    prefix = "xtc_";
  } else if (FsHelpers::hasTxtExtension(path) || FsHelpers::hasMarkdownExtension(path)) {
    prefix = "txt_";
  }
  if (prefix == nullptr) return "";
  return std::string("/.crosspoint/") + prefix + std::to_string(std::hash<std::string>{}(path));
}

bool containsPoint(const Rect& rect, const int x, const int y) {
  return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

int cardHeight(const GfxRenderer& renderer) {
  return 16 + renderer.getLineHeight(UI_12_FONT_ID) + 4 + renderer.getLineHeight(UI_10_FONT_ID) + 16;
}

struct BrowserLayout {
  Rect back;
  int titleY = 0;
  int pathY = 0;
  int listTop = 0;
  int cardH = 0;
  int cardX = 0;
  int cardW = 0;
  int fileSlots = 1;
};

Rect backButton(const GfxRenderer& renderer) {
  const int line = StatusChrome::statusLine(renderer);
  const int height = line + 8;
  const int y = StatusChrome::kStatusY + (line - height) / 2;
  return StatusChrome::backButtonRect(renderer, StatusChrome::kSide, y);
}

BrowserLayout layoutBrowser(const GfxRenderer& renderer) {
  BrowserLayout layout;
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  layout.back = backButton(renderer);
  layout.cardH = cardHeight(renderer);
  layout.cardX = StatusChrome::kSide;
  layout.cardW = std::max(40, pageWidth - StatusChrome::kSide * 2);
  layout.titleY = StatusChrome::contentTop(renderer);
  layout.pathY = layout.titleY + renderer.getLineHeight(UI_12_FONT_ID) + 4;
  const int cursor = layout.pathY + renderer.getLineHeight(UI_10_FONT_ID) + 16;
  layout.listTop = cursor;
  const int available = pageHeight - cursor - StatusChrome::kSide - StatusChrome::kBlockShadow;
  const int stride = layout.cardH + kCardGap;
  layout.fileSlots = std::max(1, (available + kCardGap) / std::max(1, stride));
  return layout;
}

Rect fileCardRect(const BrowserLayout& layout, const int row) {
  return Rect{layout.cardX, layout.listTop + row * (layout.cardH + kCardGap), layout.cardW, layout.cardH};
}

const uint8_t* iconForEntry(const std::string& name, int& size) {
  size = 32;
  if (!name.empty() && name.back() == '/') return FolderIcon;
  if (FsHelpers::hasEpubExtension(name) || FsHelpers::hasXtcExtension(name)) return BookIcon;
  size = 24;
  if (FsHelpers::hasTxtExtension(name) || FsHelpers::hasMarkdownExtension(name)) return Text24Icon;
  if (FsHelpers::hasBmpExtension(name)) return Image24Icon;
  return File24Icon;
}
}  // namespace

int FileBrowserActivity::pageItemCount() const {
  return layoutBrowser(renderer).fileSlots;
}

void FileBrowserActivity::navigateUp() {
  if (mode == Mode::PickApp && (basepath == "/apps" || basepath == "/apps/")) {
    ActivityResult res;
    res.isCancelled = true;
    setResult(std::move(res));
    finish();
    return;
  }
  if (basepath != "/") {
    const std::string oldPath = basepath;
    basepath.replace(basepath.find_last_of('/'), std::string::npos, "");
    if (basepath.empty()) basepath = "/";
    loadFiles();

    const auto pos = oldPath.find_last_of('/');
    const std::string dirName = oldPath.substr(pos + 1) + "/";
    selectorIndex = findEntry(dirName);
    requestUpdate();
  } else if (mode == Mode::PickFirmware || mode == Mode::PickApp) {
    ActivityResult res;
    res.isCancelled = true;
    setResult(std::move(res));
    finish();
  } else {
    onGoHome();
  }
}

void FileBrowserActivity::loadFiles() {
  files.clear();

  auto root = Storage.open(basepath.c_str());
  if (!root || !root.isDirectory()) {
    return;
  }

  root.rewindDirectory();

  char name[500];
  for (auto file = root.openNextFile(); file; file = root.openNextFile()) {
    file.getName(name, sizeof(name));
    if ((!SETTINGS.showHiddenFiles && name[0] == '.') || strcmp(name, "System Volume Information") == 0) {
      continue;
    }

    if (file.isDirectory()) {
      files.emplace_back(std::string(name) + "/");
    } else {
      std::string_view filename{name};
      if (mode == Mode::PickFirmware || mode == Mode::PickApp) {
        // Firmware and app pickers only show .bin files.
        if (FsHelpers::checkFileExtension(filename, ".bin")) {
          files.emplace_back(filename);
        }
      } else if (FsHelpers::hasEpubExtension(filename) || FsHelpers::hasXtcExtension(filename) ||
                 FsHelpers::hasTxtExtension(filename) || FsHelpers::hasMarkdownExtension(filename) ||
                 FsHelpers::hasBmpExtension(filename)) {
        files.emplace_back(filename);
      }
    }
  }
  root.close();
  FsHelpers::sortFileList(files);
}

void FileBrowserActivity::onEnter() {
  Activity::onEnter();

  selectorIndex = 0;
  fileActions_.close();
  lastVisibleTextPrewarmKey.clear();

  // If Confirm was held while this activity opened (typical when launched from a menu), ignore
  // its release — otherwise we'd immediately auto-open whatever is at index 0.
  lockNextConfirmRelease = mappedInput.isPressed(MappedInputManager::Button::Confirm);

  auto root = Storage.open(basepath.c_str());
  if (!root) {
    basepath = "/";
    loadFiles();
  } else if (!root.isDirectory()) {
    lockLongPressBack = mappedInput.isPressed(MappedInputManager::Button::Back);

    const std::string oldPath = basepath;
    basepath = FsHelpers::extractFolderPath(basepath);
    loadFiles();

    const auto pos = oldPath.find_last_of('/');
    const std::string fileName = oldPath.substr(pos + 1);
    selectorIndex = findEntry(fileName);
  } else {
    loadFiles();
  }

  requestUpdate();
}

void FileBrowserActivity::onExit() {
  Activity::onExit();
  files.clear();
  lastVisibleTextPrewarmKey.clear();
}

void FileBrowserActivity::clearFileMetadata(const std::string& fullPath) {
  // Only clear cache for .epub files
  if (FsHelpers::hasEpubExtension(fullPath)) {
    Epub(fullPath, "/.crosspoint").clearCache();
    LOG_DBG("FileBrowser", "Cleared metadata cache for: %s", fullPath.c_str());
  }
}

void FileBrowserActivity::openSelectedEntry() {
  if (files.empty() || selectorIndex >= files.size()) return;

  const std::string& entry = files[selectorIndex];
  const bool isDirectory = (entry.back() == '/');

  // Firmware picker: select file -> return path; navigate into directories normally.
  if ((mode == Mode::PickFirmware || mode == Mode::PickApp) && !isDirectory) {
    std::string cleanBasePath = basepath;
    if (cleanBasePath.back() != '/') cleanBasePath += "/";
    ActivityResult res{FilePathResult{cleanBasePath + entry}};
    res.isCancelled = false;
    setResult(std::move(res));
    finish();
    return;
  }

  if (basepath.back() != '/') basepath += "/";

  if (isDirectory) {
    basepath += entry.substr(0, entry.length() - 1);
    loadFiles();
    selectorIndex = 0;
    requestUpdate();
  } else {
    onSelectBook(basepath + entry);
  }
}

void FileBrowserActivity::deleteSelectedFile() {
  if (files.empty() || selectorIndex >= files.size()) return;

  const std::string& entry = files[selectorIndex];
  if (entry.back() == '/') return;

  std::string cleanBasePath = basepath;
  if (cleanBasePath.back() != '/') cleanBasePath += "/";
  const std::string fullPath = cleanBasePath + entry;

  LOG_DBG("FileBrowser", "Attempting to delete: %s", fullPath.c_str());
  clearFileMetadata(fullPath);
  if (!Storage.remove(fullPath.c_str())) {
    LOG_ERR("FileBrowser", "Failed to delete file: %s", fullPath.c_str());
    return;
  }

  RECENT_BOOKS.removeBook(fullPath);
  if (APP_STATE.openEpubPath == fullPath) {
    APP_STATE.openEpubPath.clear();
    APP_STATE.saveToFile();
  }
  loadFiles();
  if (files.empty()) {
    selectorIndex = 0;
  } else if (selectorIndex >= files.size()) {
    selectorIndex = files.size() - 1;
  }
  requestUpdate(true);
}

void FileBrowserActivity::confirmDeleteSelectedFile() {
  if (files.empty() || selectorIndex >= files.size()) return;

  const std::string& entry = files[selectorIndex];
  if (entry.back() == '/') return;

  const std::string heading = tr(STR_DELETE) + std::string("? ");
  startActivityForResult(std::make_unique<ConfirmationActivity>(renderer, mappedInput, heading, entry),
                         [this](const ActivityResult& res) {
                           if (!res.isCancelled) {
                             deleteSelectedFile();
                           } else {
                             LOG_DBG("FileBrowser", "Delete cancelled by user");
                           }
                         });
}

void FileBrowserActivity::openFileActions() {
  if (mode != Mode::Books || files.empty() || selectorIndex >= files.size()) return;
  const std::string& entry = files[selectorIndex];
  if (entry.back() == '/') return;
  fileActions_.open(entry, {"Open", "Rename", "Delete"}, 0);
  requestUpdate();
}

void FileBrowserActivity::applyFileAction(const int index) {
  fileActions_.close();
  if (index == 0) {
    openSelectedEntry();
  } else if (index == 1) {
    beginRenameSelectedFile();
  } else if (index == 2) {
    deleteSelectedFile();
  } else {
    requestUpdate();
  }
}

void FileBrowserActivity::beginRenameSelectedFile() {
  if (files.empty() || selectorIndex >= files.size()) return;
  const std::string entry = files[selectorIndex];
  if (entry.back() == '/') return;

  std::string cleanBasePath = basepath;
  if (cleanBasePath.back() != '/') cleanBasePath += "/";
  const std::string fullPath = cleanBasePath + entry;

  startActivityForResult(
      std::make_unique<KeyboardEntryActivity>(renderer, mappedInput, "Rename", entry, 180),
      [this, fullPath, entry](const ActivityResult& result) {
        if (result.isCancelled) {
          requestUpdate();
          return;
        }
        applyRename(fullPath, entry, std::get<KeyboardResult>(result.data).text);
      });
}

void FileBrowserActivity::applyRename(const std::string& fullPath, const std::string& oldName,
                                      const std::string& typedName) {
  std::string newName = sanitizeFileName(typedName);
  if (newName.empty()) {
    requestUpdate();
    return;
  }

  const auto oldDot = oldName.rfind('.');
  if (newName.find('.') == std::string::npos && oldDot != std::string::npos) {
    newName += oldName.substr(oldDot);
  }
  if (newName == oldName) {
    requestUpdate();
    return;
  }

  std::string parent = fullPath;
  const auto slash = parent.find_last_of('/');
  parent = slash == std::string::npos ? std::string("/") : parent.substr(0, slash + 1);
  const std::string newPath = parent + newName;
  if (Storage.exists(newPath.c_str()) && !equalIgnoreCase(newName, oldName)) {
    LOG_ERR("FileBrowser", "Rename target already exists: %s", newPath.c_str());
    requestUpdate();
    return;
  }

  if (!Storage.rename(fullPath.c_str(), newPath.c_str())) {
    LOG_ERR("FileBrowser", "Failed to rename %s -> %s", fullPath.c_str(), newPath.c_str());
    requestUpdate();
    return;
  }

  const std::string oldCache = cacheDirFor(fullPath);
  const std::string newCache = cacheDirFor(newPath);
  if (!oldCache.empty() && oldCache != newCache && Storage.exists(oldCache.c_str())) {
    Storage.rename(oldCache.c_str(), newCache.c_str());
  }
  RECENT_BOOKS.updatePath(fullPath, newPath, oldCache, newCache);
  if (APP_STATE.openEpubPath == fullPath) {
    APP_STATE.openEpubPath = newPath;
    APP_STATE.saveToFile();
  }

  loadFiles();
  selectorIndex = findEntry(newName);
  requestUpdate();
}

void FileBrowserActivity::loop() {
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

  if (fileActions_.isOpen()) {
    buttonNavigator.onNext([this] {
      fileActions_.move(1);
      requestUpdate();
    });
    buttonNavigator.onPrevious([this] {
      fileActions_.move(-1);
      requestUpdate();
    });
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      applyFileAction(fileActions_.confirm());
    } else if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      fileActions_.close();
      requestUpdate();
    }
    return;
  }

  // Long press BACK (1s+) goes to root folder (Books mode only).
  // In firmware-pick mode we keep navigation simple: short Back = up dir / cancel.
  if (mode == Mode::Books && mappedInput.isPressed(MappedInputManager::Button::Back) &&
      mappedInput.getHeldTime() >= GO_HOME_MS && basepath != "/" && !lockLongPressBack) {
    basepath = "/";
    loadFiles();
    selectorIndex = 0;
    requestUpdate();
    return;
  }

  if (lockLongPressBack && mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    lockLongPressBack = false;
    return;
  }

  const int pageItems = pageItemCount();

  if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
    confirmPressedAt = millis();
    confirmPressStarted = true;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    const unsigned long confirmHeldTime =
        confirmPressStarted ? millis() - confirmPressedAt : mappedInput.getHeldTime();
    confirmPressStarted = false;

    if (lockNextConfirmRelease) {
      lockNextConfirmRelease = false;
      return;
    }
    if (files.empty()) return;

    const bool isDirectory = (files[selectorIndex].back() == '/');
    if (mode == Mode::Books && confirmHeldTime >= GO_HOME_MS && !isDirectory) {
      // --- LONG PRESS ACTION: DELETE FILE ---
      confirmDeleteSelectedFile();
      return;
    } else {
      // --- SHORT PRESS ACTION: OPEN/NAVIGATE ---
      openSelectedEntry();
    }
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    if (mappedInput.getHeldTime() < GO_HOME_MS) {
      navigateUp();
    }
  }

  int listSize = static_cast<int>(files.size());
  buttonNavigator.onNextRelease([this, listSize] {
    selectorIndex = ButtonNavigator::nextIndex(static_cast<int>(selectorIndex), listSize);
    requestUpdate();
  });

  buttonNavigator.onPreviousRelease([this, listSize] {
    selectorIndex = ButtonNavigator::previousIndex(static_cast<int>(selectorIndex), listSize);
    requestUpdate();
  });

  buttonNavigator.onNextContinuous([this, listSize, pageItems] {
    selectorIndex = ButtonNavigator::nextPageIndex(static_cast<int>(selectorIndex), listSize, pageItems);
    requestUpdate();
  });

  buttonNavigator.onPreviousContinuous([this, listSize, pageItems] {
    selectorIndex = ButtonNavigator::previousPageIndex(static_cast<int>(selectorIndex), listSize, pageItems);
    requestUpdate();
  });
}

bool FileBrowserActivity::onTouchTap(int16_t x, int16_t y) {
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  if (brightnessOpen) {
    const StatusChrome::BrightnessModal modal = StatusChrome::brightnessModal(pageWidth, pageHeight);
    if (!StatusChrome::handleBrightnessModalTap(modal, x, y)) {
      brightnessOpen = false;
    }
    requestUpdate();
    return true;
  }

  if (fileActions_.isOpen()) {
    const FileActionLayout layout = layoutFileActions(renderer, fileActions_.count());
    if (containsPoint(layout.back, x, y)) {
      fileActions_.close();
      requestUpdate();
      return true;
    }
    for (int i = 0; i < layout.rowCount; ++i) {
      if (!containsPoint(layout.rows[i], x, y)) continue;
      applyFileAction(i);
      return true;
    }
    if (!containsPoint(layout.card, x, y)) {
      fileActions_.close();
      requestUpdate();
    }
    return true;
  }

  const BrowserLayout layout = layoutBrowser(renderer);
  if (Board::capabilities().hasBacklight && containsPoint(StatusChrome::backlightHitRect(renderer, pageWidth), x, y)) {
    brightnessOpen = true;
    requestUpdate();
    return true;
  }
  if (containsPoint(layout.back, x, y)) {
    navigateUp();
    return true;
  }

  const int pageItems = layout.fileSlots;
  const size_t pageStartIndex = (selectorIndex / static_cast<size_t>(pageItems)) * static_cast<size_t>(pageItems);
  for (int row = 0; row < pageItems; ++row) {
    const size_t index = pageStartIndex + static_cast<size_t>(row);
    if (index >= files.size()) break;
    if (!containsPoint(fileCardRect(layout, row), x, y)) continue;
    selectorIndex = index;
    confirmPressStarted = false;
    if (mode == Mode::Books && files[index].back() != '/') {
      openFileActions();
    } else {
      openSelectedEntry();
    }
    return true;
  }
  return true;
}

bool FileBrowserActivity::onTouchSwipe(int16_t, int16_t startY, int16_t, int16_t endY) {
  if (brightnessOpen || fileActions_.isOpen()) return true;

  constexpr int kVerticalSwipeMinimum = 70;
  const int verticalDistance = static_cast<int>(endY) - startY;
  if (std::abs(verticalDistance) < kVerticalSwipeMinimum || files.empty()) {
    return false;
  }

  const int pageItems = pageItemCount();
  const int listSize = static_cast<int>(files.size());
  selectorIndex = verticalDistance < 0
                      ? ButtonNavigator::nextPageIndex(static_cast<int>(selectorIndex), listSize, pageItems)
                      : ButtonNavigator::previousPageIndex(static_cast<int>(selectorIndex), listSize, pageItems);
  requestUpdate();
  return true;
}

std::string getFileName(std::string filename) {
  if (filename.empty()) return filename;
  if (filename.back() == '/') {
    filename.pop_back();
    return filename;
  }
  const auto pos = filename.rfind('.');
  if (pos == std::string::npos || pos == 0) return filename;
  return filename.substr(0, pos);
}

std::string entrySubtitle(const std::string& filename) {
  if (!filename.empty() && filename.back() == '/') return "Folder";
  const auto pos = filename.rfind('.');
  if (pos == std::string::npos || pos == 0) return "";
  std::string ext = filename.substr(pos + 1);
  for (char& c : ext) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return ext;
}

std::string leftTruncate(const GfxRenderer& renderer, const int fontId, const std::string& text, const int maxWidth) {
  if (renderer.getTextWidth(fontId, text.c_str()) <= maxWidth) return text;
  const int available = maxWidth - renderer.getTextWidth(fontId, UTF8_ELLIPSIS);
  const char* p = text.c_str();
  while (*p) {
    if (renderer.getTextWidth(fontId, p) <= available) break;
    ++p;
    while (*p && (static_cast<unsigned char>(*p) & 0xC0) == 0x80) ++p;
  }
  return std::string(UTF8_ELLIPSIS) + p;
}

void drawBrowserCard(GfxRenderer& renderer, const Rect& card, const bool focused, const uint8_t* icon, const int iconSize,
                     const std::string& title, const std::string& subtitle) {
  StatusChrome::drawBlockShadow(renderer, card.x, card.y, card.width, card.height, kCardRadius);
  renderer.fillRoundedRect(card.x, card.y, card.width, card.height, kCardRadius, Color::White);
  renderer.drawRoundedRect(card.x, card.y, card.width, card.height, focused ? 3 : 2, kCardRadius, true);

  const int iconX = card.x + 16 + (32 - iconSize) / 2;
  const int iconY = card.y + (card.height - iconSize) / 2;
  if (icon != nullptr) renderer.drawIcon(icon, iconX, iconY, iconSize, iconSize);

  const int textX = card.x + 16 + 32 + 12;
  const int textW = std::max(24, card.x + card.width - 16 - textX);
  const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
  const int subtitleH = renderer.getLineHeight(UI_10_FONT_ID);
  const int blockH = subtitle.empty() ? titleH : titleH + 4 + subtitleH;
  int textY = card.y + (card.height - blockH) / 2;
  const std::string shown = renderer.truncatedText(UI_12_FONT_ID, title.c_str(), textW, EpdFontFamily::BOLD);
  renderer.drawText(UI_12_FONT_ID, textX, textY, shown.c_str(), true, EpdFontFamily::BOLD);
  if (!subtitle.empty()) {
    textY += titleH + 4;
    const std::string detail = renderer.truncatedText(UI_10_FONT_ID, subtitle.c_str(), textW);
    renderer.drawText(UI_10_FONT_ID, textX, textY, detail.c_str());
  }
}

void FileBrowserActivity::render(RenderLock&&) {
  const int pageWidth = renderer.getScreenWidth();
  const BrowserLayout layout = layoutBrowser(renderer);
  const int pageItems = layout.fileSlots;
  const size_t pageStartIndex =
      files.empty() ? 0 : (selectorIndex / static_cast<size_t>(pageItems)) * static_cast<size_t>(pageItems);
  const size_t pageEndIndex = std::min(files.size(), pageStartIndex + static_cast<size_t>(pageItems));

  std::string folderName = (mode == Mode::PickFirmware)
                               ? std::string(tr(STR_SELECT_FIRMWARE_FILE))
                               : (mode == Mode::PickApp)
                                     ? std::string("Apps")
                                     : ((basepath == "/") ? std::string(tr(STR_SD_CARD)) : basepath.substr(basepath.rfind('/') + 1));
  const int pages = files.empty() ? 1 : (static_cast<int>(files.size()) + pageItems - 1) / pageItems;
  const int page = files.empty() ? 1 : static_cast<int>(selectorIndex / static_cast<size_t>(pageItems)) + 1;
  const std::string pageLabel = pages > 1 ? std::to_string(page) + " / " + std::to_string(pages) : std::string();
  const int pageLabelW = pageLabel.empty() ? 0 : renderer.getTextWidth(UI_12_FONT_ID, pageLabel.c_str());
  const int titleMaxW = std::max(40, pageWidth - StatusChrome::kSide * 2 - (pageLabelW > 0 ? pageLabelW + 12 : 0));
  const std::string pathShown = leftTruncate(renderer, UI_10_FONT_ID, basepath, pageWidth - StatusChrome::kSide * 2);

  renderer.clearScreen();
  StatusChrome::drawBackButton(renderer, layout.back);
  StatusChrome::drawRightCluster(renderer, pageWidth);
  StatusChrome::drawRule(renderer, pageWidth);

  const std::string title = renderer.truncatedText(UI_12_FONT_ID, folderName.c_str(), titleMaxW, EpdFontFamily::BOLD);
  renderer.drawText(UI_12_FONT_ID, StatusChrome::kSide, layout.titleY, title.c_str(), true, EpdFontFamily::BOLD);
  if (!pageLabel.empty()) {
    renderer.drawText(UI_12_FONT_ID, pageWidth - StatusChrome::kSide - pageLabelW, layout.titleY, pageLabel.c_str());
  }
  renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, layout.pathY, pathShown.c_str());

  if (auto* fcm = renderer.getFontCacheManager()) {
    std::string visibleTextKey = folderName + "\n" + pathShown;
    for (size_t i = pageStartIndex; i < pageEndIndex; ++i) {
      visibleTextKey += "\n" + getFileName(files[i]) + "\n" + entrySubtitle(files[i]);
    }
    if (visibleTextKey != lastVisibleTextPrewarmKey) {
      fcm->resetRecordedText();
      fcm->recordText(title.c_str(), UI_12_FONT_ID, EpdFontFamily::BOLD);
      fcm->recordText(pathShown.c_str(), UI_10_FONT_ID, EpdFontFamily::REGULAR);
      for (size_t i = pageStartIndex; i < pageEndIndex; ++i) {
        fcm->recordText(getFileName(files[i]).c_str(), UI_12_FONT_ID, EpdFontFamily::BOLD);
        const std::string subtitle = entrySubtitle(files[i]);
        if (!subtitle.empty()) fcm->recordText(subtitle.c_str(), UI_10_FONT_ID, EpdFontFamily::REGULAR);
      }
      fcm->prewarmRecordedText();
      lastVisibleTextPrewarmKey = visibleTextKey;
    }
  }

  if (files.empty()) {
    const char* emptyMsg = (mode == Mode::PickFirmware || mode == Mode::PickApp) ? tr(STR_NO_BIN_FILES) : tr(STR_NO_FILES_FOUND);
    renderer.drawText(UI_10_FONT_ID, StatusChrome::kSide, layout.listTop, emptyMsg);
  } else {
    for (size_t i = pageStartIndex; i < pageEndIndex; ++i) {
      const int row = static_cast<int>(i - pageStartIndex);
      int iconSize = 32;
      const uint8_t* icon = iconForEntry(files[i], iconSize);
      const std::string shownName = mode == Mode::PickApp ? files[i] : getFileName(files[i]);
      drawBrowserCard(renderer, fileCardRect(layout, row), i == selectorIndex, icon, iconSize, shownName,
                      entrySubtitle(files[i]));
    }
  }

  if (fileActions_.isOpen()) {
    drawFileActions(renderer, fileActions_);
  } else if (brightnessOpen) {
    StatusChrome::drawBrightnessModal(renderer, StatusChrome::brightnessModal(pageWidth, renderer.getScreenHeight()));
  }
  renderer.displayBuffer();
}

size_t FileBrowserActivity::findEntry(const std::string& name) const {
  for (size_t i = 0; i < files.size(); i++)
    if (files[i] == name) return i;
  return 0;
}
