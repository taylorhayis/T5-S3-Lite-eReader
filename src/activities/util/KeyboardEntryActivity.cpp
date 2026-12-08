#include "KeyboardEntryActivity.h"

#include <HalGPIO.h>
#include <I18n.h>

#include <algorithm>
#include <vector>

#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {

constexpr int kKeyGap = 5;
constexpr int kKeyInset = 6;

constexpr PhoneKey kLetterRow0[] = {
    {"1#", KeyAction::Symbols, 5, false}, {"q", KeyAction::Char, 4, false}, {"w", KeyAction::Char, 4, false},
    {"e", KeyAction::Char, 4, false},     {"r", KeyAction::Char, 4, false}, {"t", KeyAction::Char, 4, false},
    {"y", KeyAction::Char, 4, false},     {"u", KeyAction::Char, 4, false}, {"i", KeyAction::Char, 4, false},
    {"o", KeyAction::Char, 4, false},     {"p", KeyAction::Char, 4, false}, {"", KeyAction::Backspace, 7, true},
};

constexpr PhoneKey kLetterRow1[] = {
    {"ABC", KeyAction::Shift, 6, true}, {"a", KeyAction::Char, 3, false}, {"s", KeyAction::Char, 3, false},
    {"d", KeyAction::Char, 3, false},   {"f", KeyAction::Char, 3, false}, {"g", KeyAction::Char, 3, false},
    {"h", KeyAction::Char, 3, false},   {"j", KeyAction::Char, 3, false}, {"k", KeyAction::Char, 3, false},
    {"l", KeyAction::Char, 3, false},   {"", KeyAction::Enter, 7, true},
};

constexpr PhoneKey kLetterRow2[] = {
    {"_", KeyAction::Char, 1, true},  {"-", KeyAction::Char, 1, true},  {"z", KeyAction::Char, 1, false},
    {"x", KeyAction::Char, 1, false}, {"c", KeyAction::Char, 1, false}, {"v", KeyAction::Char, 1, false},
    {"b", KeyAction::Char, 1, false}, {"n", KeyAction::Char, 1, false}, {"m", KeyAction::Char, 1, false},
    {".", KeyAction::Char, 1, true},  {",", KeyAction::Char, 1, true},  {":", KeyAction::Char, 1, true},
};

constexpr PhoneKey kSymbolRow0[] = {
    {"1", KeyAction::Char, 1, false}, {"2", KeyAction::Char, 1, false}, {"3", KeyAction::Char, 1, false},
    {"4", KeyAction::Char, 1, false}, {"5", KeyAction::Char, 1, false}, {"6", KeyAction::Char, 1, false},
    {"7", KeyAction::Char, 1, false}, {"8", KeyAction::Char, 1, false}, {"9", KeyAction::Char, 1, false},
    {"0", KeyAction::Char, 1, false}, {"", KeyAction::Backspace, 2, true},
};

constexpr PhoneKey kSymbolRow1[] = {
    {"abc", KeyAction::Letters, 2, true}, {"+", KeyAction::Char, 1, false}, {"&", KeyAction::Char, 1, false},
    {"/", KeyAction::Char, 1, false},     {"*", KeyAction::Char, 1, false}, {"=", KeyAction::Char, 1, false},
    {"%", KeyAction::Char, 1, false},     {"!", KeyAction::Char, 1, false}, {"?", KeyAction::Char, 1, false},
    {"#", KeyAction::Char, 1, false},     {"<", KeyAction::Char, 1, false}, {">", KeyAction::Char, 1, false},
};

constexpr PhoneKey kSymbolRow2[] = {
    {"\\", KeyAction::Char, 1, false}, {"@", KeyAction::Char, 1, false}, {"$", KeyAction::Char, 1, false},
    {"(", KeyAction::Char, 1, false},  {")", KeyAction::Char, 1, false}, {"{", KeyAction::Char, 1, false},
    {"}", KeyAction::Char, 1, false},  {"[", KeyAction::Char, 1, false}, {"]", KeyAction::Char, 1, false},
    {";", KeyAction::Char, 1, false},  {"\"", KeyAction::Char, 1, false}, {"'", KeyAction::Char, 1, false},
};

constexpr PhoneKey kBottomRow[] = {
    {"", KeyAction::Cancel, 2, true}, {"", KeyAction::Left, 2, true}, {"", KeyAction::Space, 6, false},
    {"", KeyAction::Right, 2, true},  {"", KeyAction::Ok, 2, true},
};

const PhoneKey* letterRow(const int row, int& count) {
  switch (row) {
    case 0:
      count = 12;
      return kLetterRow0;
    case 1:
      count = 11;
      return kLetterRow1;
    case 2:
      count = 12;
      return kLetterRow2;
    default:
      count = 5;
      return kBottomRow;
  }
}

const PhoneKey* symbolRow(const int row, int& count) {
  switch (row) {
    case 0:
      count = 11;
      return kSymbolRow0;
    case 1:
      count = 13;
      return kSymbolRow1;
    case 2:
      count = 12;
      return kSymbolRow2;
    default:
      count = 5;
      return kBottomRow;
  }
}

KeyboardKeyType themeTypeFor(const PhoneKey& key) {
  switch (key.action) {
    case KeyAction::Shift:
    case KeyAction::Letters:
      return KeyboardKeyType::Shift;
    case KeyAction::Backspace:
      return KeyboardKeyType::Del;
    case KeyAction::Enter:
      return KeyboardKeyType::Enter;
    case KeyAction::Left:
      return KeyboardKeyType::Left;
    case KeyAction::Right:
      return KeyboardKeyType::Right;
    case KeyAction::Ok:
      return KeyboardKeyType::Ok;
    case KeyAction::Cancel:
      return KeyboardKeyType::Keyboard;
    case KeyAction::Space:
    case KeyAction::Snippets:
      return KeyboardKeyType::Space;
    case KeyAction::Symbols:
      return KeyboardKeyType::Mode;
    default:
      return key.dark ? KeyboardKeyType::Filled : KeyboardKeyType::Normal;
  }
}

}  // namespace

void KeyboardEntryActivity::onEnter() {
  Activity::onEnter();
  cursorPos = text.length();
  page = Page::Letters;
  cursorMode = false;
  togglePos = false;
  passwordVisible = false;
  shiftState = 0;
  selectedRow = 0;
  selectedCol = 0;
  delPressCount = 0;
  hintVisible = false;
  hintShowTime = 0;
  rightHeld = false;
  rightLongHandled = false;
  savedCursorPos = 0;
  rightStartCursorPos = 0;
  requestUpdate();
}

void KeyboardEntryActivity::onExit() { Activity::onExit(); }

int KeyboardEntryActivity::keyHeightFor(const int pageHeight) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int chrome = textFieldTop() + metrics.buttonHintsHeight + 28;
  const int maxBlock = std::max(160, pageHeight - chrome);
  int height = (std::min(pageHeight * 42 / 100, maxBlock) - 3 * kKeyGap) / kRows;
  if (height < 40) height = 40;
  if (height > 84) height = 84;
  const int fitted = (maxBlock - 3 * kKeyGap) / kRows;
  if (fitted >= 36 && height > fitted) height = fitted;
  return height;
}

int KeyboardEntryActivity::colCount(const int row) const {
  if (row < 0 || row >= kRows) return 0;
  if (page == Page::Snippets) return row == 3 ? 5 : 3;
  int count = 0;
  if (page == Page::Symbols) {
    symbolRow(row, count);
  } else {
    letterRow(row, count);
  }
  return count;
}

PhoneKey KeyboardEntryActivity::keyAt(const int row, const int col) const {
  if (page == Page::Snippets && row < 3) {
    const int index = row * 3 + col;
    if (index >= 0 && index < URL_SNIPPET_COUNT) {
      return PhoneKey{urlSnippets[index], KeyAction::Snippet, 1, false};
    }
    return PhoneKey{"", KeyAction::Char, 1, false};
  }

  int count = 0;
  const PhoneKey* keys = page == Page::Symbols ? symbolRow(row, count) : letterRow(row, count);
  if (col < 0 || col >= count) return PhoneKey{"", KeyAction::Char, 1, false};
  PhoneKey key = keys[col];
  if (row == 3 && col == 0 && page != Page::Letters) {
    key = PhoneKey{"ABC", KeyAction::Letters, 2, true};
  }
  if (row == 3 && col == 2 && inputType == InputType::Url && page == Page::Letters) {
    key = PhoneKey{"URL", KeyAction::Snippets, 6, false};
  }
  if (key.action == KeyAction::Shift) {
    key.label = shiftState ? "abc" : "ABC";
  }
  return key;
}

Rect KeyboardEntryActivity::keyRect(const int pageWidth, const int pageHeight, const int row, const int col) const {
  const int count = colCount(row);
  int weightSum = 0;
  for (int i = 0; i < count; i++) weightSum += keyAt(row, i).weight;
  if (weightSum <= 0) weightSum = 1;

  const int height = keyHeightFor(pageHeight);
  const int y = keyboardKeyOriginY(pageHeight) + row * (height + kKeyGap);
  const int inner = std::max(1, pageWidth - 2 * kKeyInset);
  const int usable = std::max(1, inner - (count - 1) * kKeyGap);
  int x = kKeyInset;
  for (int i = 0; i < col; i++) {
    x += usable * keyAt(row, i).weight / weightSum + kKeyGap;
  }
  int width = usable * std::max(1, static_cast<int>(keyAt(row, col).weight)) / weightSum;
  if (col == count - 1) width = kKeyInset + inner - x;
  if (width < 1) width = 1;
  return Rect{x, y, width, height};
}

void KeyboardEntryActivity::clampSelection() {
  if (selectedRow < 0) selectedRow = 0;
  if (selectedRow >= kRows) selectedRow = kRows - 1;
  const int count = colCount(selectedRow);
  if (count <= 0) {
    selectedCol = 0;
    return;
  }
  if (selectedCol < 0) selectedCol = 0;
  if (selectedCol >= count) selectedCol = count - 1;
}

char KeyboardEntryActivity::getAlternativeChar() const {
  const PhoneKey key = keyAt(selectedRow, selectedCol);
  if (key.action != KeyAction::Char || key.label == nullptr || key.label[1] != '\0') return '\0';
  const char letter = key.label[0];
  if (letter >= 'a' && letter <= 'z') {
    return shiftState ? letter : static_cast<char>(letter - 'a' + 'A');
  }
  if (letter >= 'A' && letter <= 'Z') return static_cast<char>(letter - 'A' + 'a');
  return '\0';
}

bool KeyboardEntryActivity::insertChar(char c) {
  if (c == '\0') return true;
  if (maxLength != 0 && text.length() >= maxLength) return true;
  if (cursorPos > text.length()) cursorPos = text.length();

  text.insert(cursorPos, 1, c);
  cursorPos++;
  return true;
}

void KeyboardEntryActivity::insertString(const std::string& str) {
  if (str.empty()) return;
  if (maxLength != 0 && text.length() + str.length() > maxLength) return;
  if (cursorPos > text.length()) cursorPos = text.length();

  text.insert(cursorPos, str);
  cursorPos += str.length();
}

bool KeyboardEntryActivity::handleKeyPress() {
  const PhoneKey key = keyAt(selectedRow, selectedCol);
  switch (key.action) {
    case KeyAction::Char: {
      delPressCount = 0;
      hintVisible = false;
      if (key.label == nullptr || key.label[0] == '\0') return true;
      if (key.label[1] == '\0') {
        char letter = key.label[0];
        if (shiftState && letter >= 'a' && letter <= 'z') letter = static_cast<char>(letter - 'a' + 'A');
        return insertChar(letter);
      }
      insertString(key.label);
      return true;
    }
    case KeyAction::Snippet:
      delPressCount = 0;
      hintVisible = false;
      if (key.label != nullptr) insertString(key.label);
      return true;
    case KeyAction::Symbols:
      delPressCount = 0;
      hintVisible = false;
      page = page == Page::Symbols ? Page::Letters : Page::Symbols;
      if (page != Page::Letters) shiftState = 0;
      clampSelection();
      return true;
    case KeyAction::Letters:
      delPressCount = 0;
      hintVisible = false;
      page = Page::Letters;
      clampSelection();
      return true;
    case KeyAction::Snippets:
      delPressCount = 0;
      hintVisible = false;
      page = Page::Snippets;
      shiftState = 0;
      clampSelection();
      return true;
    case KeyAction::Shift:
      delPressCount = 0;
      hintVisible = false;
      if (page == Page::Letters) shiftState = shiftState ? 0 : 1;
      return true;
    case KeyAction::Backspace:
      delPressCount++;
      if (delPressCount >= 2) {
        hintVisible = true;
        hintShowTime = millis();
      }
      if (cursorPos > 0 && !text.empty()) {
        text.erase(cursorPos - 1, 1);
        cursorPos--;
      }
      return true;
    case KeyAction::Enter:
      delPressCount = 0;
      hintVisible = false;
      if (inputType == InputType::Multiline) return insertChar('\n');
      onComplete(text);
      return false;
    case KeyAction::Left:
      delPressCount = 0;
      hintVisible = false;
      if (cursorPos > 0) cursorPos--;
      return true;
    case KeyAction::Right:
      delPressCount = 0;
      hintVisible = false;
      if (cursorPos < text.length()) cursorPos++;
      return true;
    case KeyAction::Space:
      delPressCount = 0;
      hintVisible = false;
      return insertChar(' ');
    case KeyAction::Ok:
      delPressCount = 0;
      hintVisible = false;
      onComplete(text);
      return false;
    case KeyAction::Cancel:
      onCancel();
      return false;
  }
  return true;
}

void KeyboardEntryActivity::loop() {
  const int totalRows = kRows;

  auto moveRow = [this](const int delta) {
    const int fromCols = std::max(1, colCount(selectedRow));
    const int fromCol = selectedCol;
    selectedRow = delta < 0 ? ButtonNavigator::previousIndex(selectedRow, totalRows)
                            : ButtonNavigator::nextIndex(selectedRow, totalRows);
    const int toCols = std::max(1, colCount(selectedRow));
    selectedCol = fromCol * toCols / fromCols;
    clampSelection();
  };

  if (!cursorMode && mappedInput.wasPressed(MappedInputManager::Button::Up)) {
    upHeld = true;
    upLongHandled = false;
  }

  if (upHeld && !upLongHandled && mappedInput.isPressed(MappedInputManager::Button::Up) &&
      mappedInput.getHeldTime() > LONG_PRESS_MS) {
    cursorMode = true;
    upLongHandled = true;
    hintVisible = true;
    hintShowTime = millis();
    requestUpdate();
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Up)) {
    if (upHeld && !upLongHandled && !cursorMode) {
      moveRow(-1);
      requestUpdate();
    }
    upHeld = false;
    upLongHandled = false;
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Down)) {
    downHeld = true;
    if (cursorMode) {
      togglePos = false;
      passwordVisible = false;
      cursorMode = false;
      hintVisible = false;
      downLongHandled = true;
      requestUpdate();
    } else {
      downLongHandled = false;
    }
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Down)) {
    if (downHeld && !downLongHandled && !cursorMode) {
      moveRow(1);
      requestUpdate();
    }
    downHeld = false;
    downLongHandled = false;
  }

  buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Left}, [this] {
    if (cursorMode) return;
    selectedCol = ButtonNavigator::previousIndex(selectedCol, std::max(1, colCount(selectedRow)));
    requestUpdate();
  });

  if (mappedInput.wasReleased(MappedInputManager::Button::Left)) {
    if (cursorMode) {
      if (togglePos) {
        cursorPos = savedCursorPos;
        togglePos = false;
        requestUpdate();
      } else if (cursorPos > 0) {
        cursorPos--;
        requestUpdate();
      }
    }
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Right)) {
    if (cursorMode && inputType == InputType::Password && !togglePos) {
      rightHeld = true;
      rightLongHandled = false;
      rightStartCursorPos = cursorPos;
    }
  }

  buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Right}, [this] {
    if (cursorMode) return;
    selectedCol = ButtonNavigator::nextIndex(selectedCol, std::max(1, colCount(selectedRow)));
    requestUpdate();
  });

  if (rightHeld && !rightLongHandled && mappedInput.isPressed(MappedInputManager::Button::Right) &&
      mappedInput.getHeldTime() > LONG_PRESS_MS) {
    if (cursorMode && inputType == InputType::Password && !togglePos) {
      savedCursorPos = rightStartCursorPos;
      togglePos = true;
      rightLongHandled = true;
      requestUpdate();
    }
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Right)) {
    if (cursorMode && inputType == InputType::Password) {
      rightHeld = false;
      rightLongHandled = false;
    }
    if (cursorMode && !togglePos && cursorPos < text.length()) {
      cursorPos++;
      requestUpdate();
    }
    if (cursorMode) return;
    rightHeld = false;
    rightLongHandled = false;
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
    confirmHeld = true;
    confirmLongHandled = false;
  }

  if (confirmHeld && !confirmLongHandled && mappedInput.isPressed(MappedInputManager::Button::Confirm) &&
      mappedInput.getHeldTime() > DEL_LONG_PRESS_MS &&
      keyAt(selectedRow, selectedCol).action == KeyAction::Backspace) {
    text.clear();
    cursorPos = 0;
    confirmLongHandled = true;
    requestUpdate();
  }

  if (confirmHeld && !confirmLongHandled && mappedInput.isPressed(MappedInputManager::Button::Confirm) &&
      mappedInput.getHeldTime() > LONG_PRESS_MS) {
    char alt = getAlternativeChar();
    if (alt != '\0') {
      insertChar(alt);
      requestUpdate();
      confirmLongHandled = true;
    }
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    if (confirmHeld && !confirmLongHandled && !cursorMode) {
      if (handleKeyPress()) {
        requestUpdate();
      }
    } else if (confirmHeld && !confirmLongHandled && cursorMode && inputType == InputType::Password && togglePos) {
      passwordVisible = !passwordVisible;
      requestUpdate();
    }
    confirmHeld = false;
    confirmLongHandled = false;
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
    if (page != Page::Letters) {
      page = Page::Letters;
      clampSelection();
      requestUpdate();
    } else {
      onCancel();
    }
  }

  if (hintVisible && !cursorMode && millis() - hintShowTime > 4000) {
    hintVisible = false;
    requestUpdate();
  }
}

bool KeyboardEntryActivity::onTouchTap(int16_t x, int16_t y) {
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  const auto& metrics = UITheme::getInstance().getMetrics();

  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int inputStartY = textFieldTop();

  std::string displayText;
  if (inputType == InputType::Password && !passwordVisible) {
    const size_t revealPos = (text.length() > 0 && cursorPos > 0) ? cursorPos - 1 : std::string::npos;
    displayText = text;
    for (size_t i = 0; i < displayText.length(); i++) {
      if (i != revealPos) {
        displayText[i] = '*';
      }
    }
  } else {
    displayText = text;
  }

  int availableWidth = pageWidth;
  if (gpio.deviceIsX3()) {
    availableWidth -= 2 * metrics.sideButtonHintsWidth;
  }
  const bool isPassword = (inputType == InputType::Password);
  const int effectiveMargin = (pageWidth - availableWidth * metrics.keyboardTextFieldWidthPercent / 100) / 2;
  const int toggleGap = isPassword ? 4 : 0;
  const int toggleReserve =
      isPassword
          ? std::max(renderer.getTextWidth(UI_12_FONT_ID, "[abc]"), renderer.getTextWidth(UI_12_FONT_ID, "[***]")) +
                toggleGap
          : 0;
  const int textAreaWidth = pageWidth - 2 * effectiveMargin - toggleReserve;
  const int maxLineWidth = textAreaWidth;

  int inputHeight = 0;
  int lineStartIdx = 0;
  int lineEndIdx = static_cast<int>(displayText.length());
  int textWidth = 0;
  while (lineStartIdx <= static_cast<int>(displayText.length())) {
    const auto hardBreak = displayText.find('\n', static_cast<size_t>(lineStartIdx));
    if (hardBreak != std::string::npos && static_cast<int>(hardBreak) < lineEndIdx) {
      lineEndIdx = static_cast<int>(hardBreak);
    }
    std::string lineText = displayText.substr(lineStartIdx, std::max(0, lineEndIdx - lineStartIdx));
    textWidth = renderer.getTextAdvanceX(UI_12_FONT_ID, lineText.c_str(), EpdFontFamily::REGULAR);
    if (textWidth <= maxLineWidth || lineEndIdx <= lineStartIdx + 1) {
      if (lineEndIdx >= static_cast<int>(displayText.length())) {
        break;
      }
      inputHeight += lineHeight;
      lineStartIdx = lineEndIdx < static_cast<int>(displayText.length()) && displayText[lineEndIdx] == '\n'
                         ? lineEndIdx + 1
                         : std::max(lineEndIdx, lineStartIdx + 1);
      lineEndIdx = static_cast<int>(displayText.length());
    } else {
      lineEndIdx -= 1;
    }
  }

  if (isPassword) {
    const char* toggleLabel = passwordVisible ? "[***]" : "[abc]";
    const int toggleWidth = renderer.getTextWidth(UI_12_FONT_ID, toggleLabel);
    const int toggleX = pageWidth - effectiveMargin - toggleWidth;
    const int toggleY = inputStartY + inputHeight;
    if (x >= toggleX - 4 && x <= toggleX + toggleWidth + 4 && y >= toggleY - 4 && y <= toggleY + lineHeight + 4) {
      passwordVisible = !passwordVisible;
      requestUpdate();
      return true;
    }
  }

  const int keyboardStartY = keyboardKeyOriginY(pageHeight);
  for (int row = 0; row < kRows; row++) {
    const int cols = colCount(row);
    for (int col = 0; col < cols; col++) {
      const Rect key = keyRect(pageWidth, pageHeight, row, col);
      if (x >= key.x && x < key.x + key.width && y >= key.y && y < key.y + key.height) {
        selectedRow = row;
        selectedCol = col;
        cursorMode = false;
        togglePos = false;
        if (handleKeyPress()) {
          requestUpdate();
        }
        return true;
      }
    }
  }

  const int inputFieldBottom = inputType == InputType::Multiline
                                  ? keyboardStartY
                                  : inputStartY + inputHeight + lineHeight + metrics.verticalSpacing;
  if (y >= inputStartY - 8 && y <= inputFieldBottom) {
    cursorMode = true;
    togglePos = false;
    cursorPos = text.length();
    hintVisible = true;
    hintShowTime = millis();
    requestUpdate();
    return true;
  }

  return false;
}

void KeyboardEntryActivity::render(RenderLock&&) {
  renderer.clearScreen();

  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  const auto& metrics = UITheme::getInstance().getMetrics();

  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, title.c_str());

  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int inputStartY = textFieldTop();
  int inputHeight = 0;

  std::string displayText;
  if (inputType == InputType::Password && !passwordVisible) {
    size_t revealPos;
    if (cursorMode) {
      revealPos = text.length();  // no reveal in displayText; block draws actual char directly
    } else {
      revealPos = (text.length() > 0 && cursorPos > 0) ? cursorPos - 1 : std::string::npos;
    }
    displayText = text;
    for (size_t i = 0; i < displayText.length(); i++) {
      if (i != revealPos) {
        displayText[i] = '*';
      }
    }
  } else {
    displayText = text;
  }

  const bool isPassword = (inputType == InputType::Password);
  int availableWidth = pageWidth;
  if (gpio.deviceIsX3()) {
    availableWidth -= 2 * metrics.sideButtonHintsWidth;
  }
  const int effectiveMargin = (pageWidth - availableWidth * metrics.keyboardTextFieldWidthPercent / 100) / 2;
  const int toggleGap = isPassword ? 4 : 0;
  const int toggleReserve = isPassword ? std::max(renderer.getTextWidth(UI_12_FONT_ID, "[abc]"),
                                                  renderer.getTextWidth(UI_12_FONT_ID, "[***]")) +
                                             toggleGap
                                       : 0;
  const int textAreaWidth = pageWidth - 2 * effectiveMargin - toggleReserve;
  const int maxLineWidth = textAreaWidth;
  const bool centerText = metrics.keyboardCenteredText;

  int cursorCharWidth = 6;
  if (cursorPos < text.length()) {
    int w = renderer.getTextWidth(UI_12_FONT_ID, text.substr(cursorPos, 1).c_str());
    if (w > cursorCharWidth) cursorCharWidth = w;
  }

  int lineStartIdx = 0;
  int lineEndIdx = displayText.length();
  int textWidth = 0;
  int cursorPixelX = effectiveMargin;
  int cursorLineY = inputStartY;
  bool cursorDrawn = false;
  const bool multiline = inputType == InputType::Multiline;
  struct NoteLine {
    int start;
    int end;
    bool ownsEnd;
    int width;
  };
  std::vector<NoteLine> noteLines;
  const int pinnedKeyboardY = keyboardKeyOriginY(pageHeight);
  int closeX = 0;
  int closeY = 0;
  int closeSize = 0;
  keyboardCloseButton(pageWidth, pinnedKeyboardY, closeX, closeY, closeSize);

  while (lineStartIdx <= static_cast<int>(displayText.length())) {
    const auto hardBreak = displayText.find('\n', static_cast<size_t>(lineStartIdx));
    if (hardBreak != std::string::npos && static_cast<int>(hardBreak) < lineEndIdx) {
      lineEndIdx = static_cast<int>(hardBreak);
    }
    std::string lineText = displayText.substr(lineStartIdx, std::max(0, lineEndIdx - lineStartIdx));
    textWidth = renderer.getTextAdvanceX(UI_12_FONT_ID, lineText.c_str(), EpdFontFamily::REGULAR);
    if (textWidth <= maxLineWidth || lineEndIdx <= lineStartIdx + 1) {
      const bool isLastLine = (lineEndIdx >= static_cast<int>(displayText.length()));
      const bool endsAtNewline =
          lineEndIdx < static_cast<int>(displayText.length()) && displayText[lineEndIdx] == '\n';
      if (multiline) {
        noteLines.push_back(NoteLine{lineStartIdx, lineEndIdx, isLastLine || endsAtNewline, textWidth});
      }
      bool isCursorLine = false;
      if (!multiline && !cursorDrawn && cursorPos >= lineStartIdx &&
          (isLastLine || endsAtNewline ? cursorPos <= lineEndIdx : cursorPos < lineEndIdx)) {
        std::string beforeCursor;
        if (isPassword && !passwordVisible && cursorMode) {
          beforeCursor = std::string(cursorPos - lineStartIdx, '*');
        } else {
          beforeCursor = displayText.substr(lineStartIdx, cursorPos - lineStartIdx);
        }
        int beforeWidth = renderer.getTextAdvanceX(UI_12_FONT_ID, beforeCursor.c_str(), EpdFontFamily::REGULAR);
        int kernOffset = 0;
        if (cursorPos < displayText.length()) {
          std::string beforeAndCursor = beforeCursor + displayText.substr(cursorPos, 1);
          int beforeAndCursorWidth =
              renderer.getTextAdvanceX(UI_12_FONT_ID, beforeAndCursor.c_str(), EpdFontFamily::REGULAR);
          int charAdvance =
              renderer.getTextAdvanceX(UI_12_FONT_ID, displayText.substr(cursorPos, 1).c_str(), EpdFontFamily::REGULAR);
          kernOffset = beforeAndCursorWidth - beforeWidth - charAdvance;
        }
        if (centerText) {
          cursorPixelX = effectiveMargin + (maxLineWidth - textWidth) / 2 + beforeWidth + kernOffset;
        } else {
          cursorPixelX = effectiveMargin + beforeWidth + kernOffset;
        }
        cursorLineY = inputStartY + inputHeight;
        cursorDrawn = true;
        isCursorLine = true;
      }

      const int lineStartX = centerText ? effectiveMargin + (maxLineWidth - textWidth) / 2 : effectiveMargin;
      if (multiline) {
        // Drawn after the wrap pass so a long note stays above the keyboard.
      } else if (isCursorLine && cursorMode && isPassword && !passwordVisible && !togglePos) {
        // Draw text in 3 parts to avoid block cursor overflowing onto next char.
        // displayText uses '*' for all chars; actual char may be wider than '*'.
        // Part 1: chars before cursor position
        const std::string part1 = displayText.substr(lineStartIdx, cursorPos - lineStartIdx);
        renderer.drawText(UI_12_FONT_ID, lineStartX, inputStartY + inputHeight, part1.c_str());
        // Part 2: skip cursor slot (block + actual char drawn later)
        // Part 3: chars after cursor position (skip char under cursor), starting at cursorPixelX + cursorCharWidth
        const int afterStart = static_cast<int>(cursorPos) + (cursorPos < text.length() ? 1 : 0);
        const int afterEnd = lineEndIdx;
        if (afterStart < afterEnd) {
          const std::string part3 = displayText.substr(afterStart, afterEnd - afterStart);
          renderer.drawText(UI_12_FONT_ID, cursorPixelX + cursorCharWidth, inputStartY + inputHeight, part3.c_str());
        }
      } else {
        renderer.drawText(UI_12_FONT_ID, lineStartX, inputStartY + inputHeight, lineText.c_str());
      }
      if (lineEndIdx == displayText.length()) {
        break;
      }

      inputHeight += lineHeight;
      lineStartIdx = endsAtNewline ? lineEndIdx + 1 : lineEndIdx;
      lineEndIdx = displayText.length();
    } else {
      lineEndIdx -= 1;
    }
  }

  if (multiline) {
    if (noteLines.empty()) {
      noteLines.push_back(NoteLine{0, static_cast<int>(displayText.length()), true, 0});
    }
    int cursorLine = static_cast<int>(noteLines.size()) - 1;
    for (int i = 0; i < static_cast<int>(noteLines.size()); ++i) {
      const NoteLine& line = noteLines[i];
      const int cursor = static_cast<int>(cursorPos);
      if (cursor >= line.start && (line.ownsEnd ? cursor <= line.end : cursor < line.end)) {
        cursorLine = i;
        break;
      }
    }
    const int maxLines =
        std::max(1, (closeY - inputStartY - lineHeight - metrics.verticalSpacing) / std::max(1, lineHeight));
    const int visible = std::min(maxLines, static_cast<int>(noteLines.size()));
    int first = cursorLine - visible + 1;
    if (first < 0) {
      first = 0;
    }
    if (first + visible > static_cast<int>(noteLines.size())) {
      first = static_cast<int>(noteLines.size()) - visible;
    }
    inputHeight = 0;
    for (int i = 0; i < visible; ++i) {
      const NoteLine& line = noteLines[first + i];
      const int lineY = inputStartY + inputHeight;
      const int length = std::max(0, line.end - line.start);
      const std::string lineText = displayText.substr(line.start, static_cast<size_t>(length));
      const int lineStartX = centerText ? effectiveMargin + (maxLineWidth - line.width) / 2 : effectiveMargin;
      renderer.drawText(UI_12_FONT_ID, lineStartX, lineY, lineText.c_str());
      if (first + i == cursorLine) {
        const int cursor = static_cast<int>(cursorPos);
        const int beforeCount = std::max(0, std::min(cursor, line.end) - line.start);
        const std::string beforeCursor = displayText.substr(line.start, static_cast<size_t>(beforeCount));
        const int beforeWidth =
            renderer.getTextAdvanceX(UI_12_FONT_ID, beforeCursor.c_str(), EpdFontFamily::REGULAR);
        cursorPixelX = lineStartX + beforeWidth;
        cursorLineY = lineY;
        cursorDrawn = true;
      }
      if (i + 1 < visible) {
        inputHeight += lineHeight;
      }
    }
  }

  const int fieldWidth = (inputHeight > 0) ? maxLineWidth : textWidth;
  const int lineMargin = effectiveMargin;
  GUI.drawTextField(renderer, Rect{0, inputStartY, pageWidth, inputHeight}, fieldWidth, cursorMode, lineMargin,
                    pageWidth - 2 * lineMargin);

  if (cursorMode && !togglePos && cursorPos <= displayText.length()) {
    static constexpr int blockPadding = 1;
    renderer.fillRect(cursorPixelX - blockPadding, cursorLineY, cursorCharWidth + blockPadding * 2, lineHeight, true);
    if (cursorPos < text.length()) {
      const char buf[2] = {text[cursorPos], '\0'};
      renderer.drawText(UI_12_FONT_ID, cursorPixelX, cursorLineY, buf, false);
    }
  } else if (cursorPos <= displayText.length()) {
    static constexpr int serifW = 3;
    const int cX = cursorPixelX;
    const int cY = cursorLineY;
    const int cBottom = cursorLineY + lineHeight - 1;
    renderer.fillRect(cX, cY, 2, lineHeight, true);
    renderer.drawLine(cX - serifW, cY, cX - 1, cY, 2, true);
    renderer.drawLine(cX + 1, cY, cX + serifW, cY, 2, true);
    renderer.drawLine(cX - serifW, cBottom, cX - 1, cBottom, 2, true);
    renderer.drawLine(cX + 1, cBottom, cX + serifW, cBottom, 2, true);
  }

  if (isPassword) {
    const char* toggleLabel = passwordVisible ? "[***]" : "[abc]";
    const int toggleWidth = renderer.getTextWidth(UI_12_FONT_ID, toggleLabel);
    const int toggleX = pageWidth - effectiveMargin - toggleWidth;
    const int toggleY = inputStartY + inputHeight;
    const bool toggleSelected = cursorMode && togglePos;

    if (toggleSelected) {
      renderer.fillRect(toggleX - 2, toggleY, toggleWidth + 5, lineHeight + 3, true);
      renderer.drawText(UI_12_FONT_ID, toggleX, toggleY, toggleLabel, false);
    } else {
      renderer.drawText(UI_12_FONT_ID, toggleX, toggleY, toggleLabel, true);
    }
  }

  if (hintVisible && !text.empty()) {
    const int hintLh = renderer.getLineHeight(SMALL_FONT_ID);
    const int underlineY = inputStartY + inputHeight + lineHeight + metrics.verticalSpacing;
    const int hintY = underlineY + 4;
    if (cursorMode) {
      int hintLineY = hintY;
      if (inputType == InputType::Password && togglePos) {
        renderer.drawCenteredText(
            SMALL_FONT_ID, hintLineY,
            passwordVisible ? tr(STR_KB_HINT_TOGGLE_HIDE_PASSWORD) : tr(STR_KB_HINT_TOGGLE_SHOW_PASSWORD), true);
        hintLineY += hintLh;
        renderer.drawCenteredText(SMALL_FONT_ID, hintLineY, tr(STR_KB_HINT_RETURN_CURSOR), true);
      } else {
        renderer.drawCenteredText(SMALL_FONT_ID, hintLineY, tr(STR_KB_HINT_MOVE_CURSOR), true);
        hintLineY += hintLh;
        if (inputType == InputType::Password) {
          const char* passTip = passwordVisible ? tr(STR_KB_HINT_HIDE_PASSWORD) : tr(STR_KB_HINT_SHOW_PASSWORD);
          renderer.drawCenteredText(SMALL_FONT_ID, hintLineY, passTip, true);
        }
      }
    } else {
      renderer.drawCenteredText(SMALL_FONT_ID, hintY, tr(STR_KB_HINT_EDIT_ENTRY), true);
    }
  }

  const int tipsLh = renderer.getLineHeight(SMALL_FONT_ID);
  const int underlineBottom = inputStartY + inputHeight + lineHeight + metrics.verticalSpacing + 4;
  auto drawTip = [&](const char* tip, int y) { renderer.drawCenteredText(SMALL_FONT_ID, y, tip, true); };

  int tipCount = 0;
  if (cursorMode) {
    tipCount = 1;
  } else if (page == Page::Snippets) {
    tipCount = 1 + (!text.empty() ? 1 : 0);
  } else if (page == Page::Symbols) {
    tipCount = !text.empty() ? 1 : 0;
  } else {
    tipCount = 1 + (inputType == InputType::Url ? 1 : 0) + (!text.empty() ? 1 : 0);
  }

  if (tipCount > 0 && underlineBottom + 4 + (tipCount + 1) * tipsLh < closeY) {
    int y = underlineBottom + 4;
    drawTip(tr(STR_KB_TIPS), y);
    y += tipsLh;
    if (cursorMode) {
      drawTip(tr(STR_KB_HINT_RETURN_KEYBOARD), y);
    } else if (page == Page::Snippets) {
      drawTip(tr(STR_KB_HINT_EXIT_URL_MODE), y);
      y += tipsLh;
      if (!text.empty()) {
        drawTip(tr(STR_KB_HINT_CLEAR_TEXT), y);
      }
    } else if (page == Page::Symbols) {
      if (!text.empty()) {
        drawTip(tr(STR_KB_HINT_CLEAR_TEXT), y);
      }
    } else {
      const char* altCharTip = shiftState > 0 ? tr(STR_KB_HINT_LOWER_SECONDARY) : tr(STR_KB_HINT_UPPER_SECONDARY);
      drawTip(altCharTip, y);
      y += tipsLh;
      if (inputType == InputType::Url) {
        drawTip(tr(STR_KB_HINT_URL_SNIPPETS), y);
        y += tipsLh;
      }
      if (!text.empty()) {
        drawTip(tr(STR_KB_HINT_CLEAR_TEXT), y);
      }
    }
  }

  for (int row = 0; row < kRows; row++) {
    const int cols = colCount(row);
    for (int col = 0; col < cols; col++) {
      const PhoneKey key = keyAt(row, col);
      char shifted[2] = {0, 0};
      const char* label = key.label;
      if (shiftState && key.action == KeyAction::Char && label != nullptr && label[1] == '\0' && label[0] >= 'a' &&
          label[0] <= 'z') {
        shifted[0] = static_cast<char>(label[0] - 'a' + 'A');
        label = shifted;
      }
      const bool selected = !cursorMode && row == selectedRow && col == selectedCol;
      GUI.drawKeyboardKey(renderer, keyRect(pageWidth, pageHeight, row, col), label, selected, nullptr,
                          themeTypeFor(key));
    }
  }

  const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

  GUI.drawSideButtonHints(renderer, ">", "<");

  renderer.displayBuffer();
}

void KeyboardEntryActivity::onComplete(std::string text) {
  setResult(KeyboardResult{std::move(text)});
  finish();
}

void KeyboardEntryActivity::onCancel() {
  ActivityResult result;
  result.isCancelled = true;
  setResult(std::move(result));
  finish();
}

int KeyboardEntryActivity::textFieldTop() const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  return metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
}

int KeyboardEntryActivity::keyboardKeyOriginY(int pageHeight) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int height = keyHeightFor(pageHeight);
  const int block = kRows * height + (kRows - 1) * kKeyGap;
  return pageHeight - metrics.buttonHintsHeight - 8 - block;
}

void KeyboardEntryActivity::keyboardCloseButton(int pageWidth, int keyOriginY, int& x, int& y, int& size) const {
  size = 0;
  x = pageWidth;
  y = keyOriginY;
}
