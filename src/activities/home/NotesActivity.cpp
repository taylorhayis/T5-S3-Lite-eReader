#include "NotesActivity.h"

#include <HalStorage.h>
#include <I18n.h>

#include <algorithm>
#include <cctype>

#include "MappedInputManager.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/OptionSheet.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {

constexpr size_t kMaxNoteBytes = 48 * 1024;

bool endsWithTxt(const std::string& name) {
  if (name.size() < 4) return false;
  const char dot = name[name.size() - 4];
  const char t1 = name[name.size() - 3];
  const char x = name[name.size() - 2];
  const char t2 = name[name.size() - 1];
  return dot == '.' && (t1 == 't' || t1 == 'T') && (x == 'x' || x == 'X') && (t2 == 't' || t2 == 'T');
}

std::string baseName(const std::string& raw) {
  const auto slash = raw.find_last_of("/\\");
  return slash == std::string::npos ? raw : raw.substr(slash + 1);
}

std::string sanitizeTitle(std::string title) {
  for (char& c : title) {
    const auto u = static_cast<unsigned char>(c);
    if (u < 32 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' ||
        c == '|') {
      c = '-';
    }
  }
  while (!title.empty() && std::isspace(static_cast<unsigned char>(title.front()))) title.erase(title.begin());
  while (!title.empty() && std::isspace(static_cast<unsigned char>(title.back()))) title.pop_back();
  if (title.size() > 60) title.resize(60);
  while (!title.empty() && (title.back() == ' ' || title.back() == '.')) title.pop_back();
  return title;
}

std::string displayName(const std::string& fileName) {
  if (endsWithTxt(fileName)) return fileName.substr(0, fileName.size() - 4);
  return fileName;
}

std::string readNote(const std::string& path) {
  std::vector<char> buffer(kMaxNoteBytes + 1);
  const size_t n = Storage.readFileToBuffer(path.c_str(), buffer.data(), buffer.size(), kMaxNoteBytes);
  return std::string(buffer.data(), n);
}

}  // namespace

void NotesActivity::reload() {
  notes.clear();
  Storage.ensureDirectoryExists(kFolder);
  for (const String& raw : Storage.listFiles(kFolder, 200)) {
    const std::string name = baseName(std::string(raw.c_str()));
    if (name.empty() || name[0] == '.' || !endsWithTxt(name)) continue;
    notes.push_back(name);
  }
  std::sort(notes.begin(), notes.end(), [](const std::string& a, const std::string& b) {
    std::string left = a;
    std::string right = b;
    std::transform(left.begin(), left.end(), left.begin(), [](unsigned char c) { return std::tolower(c); });
    std::transform(right.begin(), right.end(), right.begin(), [](unsigned char c) { return std::tolower(c); });
    return left < right;
  });
  if (selectedIndex >= itemCount()) selectedIndex = itemCount() - 1;
  if (selectedIndex < 0) selectedIndex = 0;
}

void NotesActivity::onEnter() {
  Activity::onEnter();
  selectedIndex = 0;
  reload();
  requestUpdate();
}

void NotesActivity::openEditor(const std::string& path, const std::string& body) {
  editingPath = path;
  const std::string title = displayName(baseName(path));
  startActivityForResult(
      std::make_unique<KeyboardEntryActivity>(renderer, mappedInput, title.empty() ? "Note" : title, body, 0,
                                              InputType::Multiline),
      [this](const ActivityResult& result) {
        if (!result.isCancelled && !editingPath.empty()) {
          const auto& kb = std::get<KeyboardResult>(result.data);
          Storage.writeFile(editingPath.c_str(), String(kb.text.c_str()));
          reload();
          const std::string saved = baseName(editingPath);
          for (int i = 0; i < static_cast<int>(notes.size()); ++i) {
            if (notes[i] == saved) {
              selectedIndex = i + 1;
              break;
            }
          }
        }
        requestUpdate();
      });
}

void NotesActivity::openNameKeyboard() {
  startActivityForResult(
      std::make_unique<KeyboardEntryActivity>(renderer, mappedInput, "New note", "", 60, InputType::Text),
      [this](const ActivityResult& result) {
        if (result.isCancelled) {
          requestUpdate();
          return;
        }
        const auto& kb = std::get<KeyboardResult>(result.data);
        std::string title = sanitizeTitle(kb.text);
        const bool blank = title.empty();
        if (blank) title = "Note";
        if (!endsWithTxt(title)) title += ".txt";

        if (blank) {
          std::string candidate = title;
          int suffix = 2;
          while (Storage.exists((std::string(kFolder) + "/" + candidate).c_str())) {
            candidate = "Note " + std::to_string(suffix++) + ".txt";
          }
          title = candidate;
        }

        const std::string path = std::string(kFolder) + "/" + title;
        const std::string body = Storage.exists(path.c_str()) ? readNote(path) : std::string();
        openEditor(path, body);
      });
}

void NotesActivity::openSelection() {
  if (selectedIndex <= 0) {
    openNameKeyboard();
    return;
  }
  const int noteIndex = selectedIndex - 1;
  if (noteIndex < 0 || noteIndex >= static_cast<int>(notes.size())) return;
  const std::string path = std::string(kFolder) + "/" + notes[noteIndex];
  openEditor(path, readNote(path));
}

void NotesActivity::loop() {
  const int count = itemCount();
  buttonNavigator.onNext([this, count] {
    selectedIndex = ButtonNavigator::nextIndex(selectedIndex, count);
    requestUpdate();
  });
  buttonNavigator.onPrevious([this, count] {
    selectedIndex = ButtonNavigator::previousIndex(selectedIndex, count);
    requestUpdate();
  });
  buttonNavigator.onNextContinuous([this, count] {
    selectedIndex = shiftBigPage(selectedIndex, count, 1);
    requestUpdate();
  });
  buttonNavigator.onPreviousContinuous([this, count] {
    selectedIndex = shiftBigPage(selectedIndex, count, -1);
    requestUpdate();
  });

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    openSelection();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    finish();
  }
}

bool NotesActivity::onTouchTap(const int16_t x, const int16_t y) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int top = metrics.topPadding + metrics.headerHeight + 12;
  const int bottom = renderer.getScreenHeight() - metrics.buttonHintsHeight - 6;
  const BigPage page = layoutBigPage(top, bottom, itemCount(), selectedIndex);
  const PagerHit pager = pagerHitTest(renderer, page, x, y);
  if (pager == PagerHit::Up && page.pageIndex > 0) {
    selectedIndex = shiftBigPage(selectedIndex, itemCount(), -1);
    requestUpdate();
    return true;
  }
  if (pager == PagerHit::Down && page.pageIndex + 1 < page.pageCount) {
    selectedIndex = shiftBigPage(selectedIndex, itemCount(), 1);
    requestUpdate();
    return true;
  }
  const int hit = bigButtonHit(renderer, page, x, y);
  if (hit < 0) return false;
  selectedIndex = hit;
  openSelection();
  return true;
}

void NotesActivity::render(RenderLock&&) {
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  const auto& metrics = UITheme::getInstance().getMetrics();

  renderer.clearScreen();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, "Notes");

  const int top = metrics.topPadding + metrics.headerHeight + 12;
  const int bottom = pageHeight - metrics.buttonHintsHeight - 6;
  const BigPage page = layoutBigPage(top, bottom, itemCount(), selectedIndex);
  for (int row = 0; row < page.pageItems; ++row) {
    const int index = page.pageStart + row;
    const std::string label = index == 0 ? "New note" : displayName(notes[index - 1]);
    drawBigButton(renderer, bigButtonRect(page, pageWidth, row), label, "", index == selectedIndex);
  }
  drawPager(renderer, page);

  const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
