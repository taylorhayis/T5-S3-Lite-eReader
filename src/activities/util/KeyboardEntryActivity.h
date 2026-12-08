#pragma once
#include <GfxRenderer.h>

#include <cstdint>
#include <functional>
#include <string>
#include <utility>

#include "../Activity.h"
#include "components/themes/BaseTheme.h"
#include "util/ButtonNavigator.h"

enum class InputType { Text, Password, Url, Multiline };

enum class KeyAction : uint8_t {
  Char,
  Symbols,
  Letters,
  Snippets,
  Shift,
  Backspace,
  Enter,
  Left,
  Right,
  Space,
  Ok,
  Cancel,
  Snippet
};

struct PhoneKey {
  const char* label;
  KeyAction action;
  uint8_t weight;
  bool dark;
};

class KeyboardEntryActivity : public Activity {
 public:
  explicit KeyboardEntryActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                 std::string title = "Enter Text", std::string initialText = "",
                                 const size_t maxLength = 0, InputType inputType = InputType::Text)
      : Activity("KeyboardEntry", renderer, mappedInput),
        title(std::move(title)),
        text(std::move(initialText)),
        maxLength(maxLength),
        inputType(inputType) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  bool onTouchTap(int16_t x, int16_t y) override;
  void render(RenderLock&&) override;

 private:
  std::string title;
  std::string text;
  size_t maxLength;
  InputType inputType;
  bool passwordVisible = false;

  ButtonNavigator buttonNavigator;

  enum class Page { Letters, Symbols, Snippets };

  int selectedRow = 0;
  int selectedCol = 0;
  int shiftState = 0;
  Page page = Page::Letters;
  bool confirmHeld = false;
  bool confirmLongHandled = false;

  bool cursorMode = false;
  bool togglePos = false;
  size_t cursorPos = 0;
  bool upHeld = false;
  bool upLongHandled = false;
  bool downHeld = false;
  bool downLongHandled = false;
  bool rightHeld = false;
  bool rightLongHandled = false;
  size_t savedCursorPos = 0;
  size_t rightStartCursorPos = 0;

  static constexpr int URL_SNIPPET_COUNT = 9;
  static constexpr const char* const urlSnippets[URL_SNIPPET_COUNT] = {
      "https://", "www.", ".com", "http://", "192.168.", ".org", "/opds", ":8080", ".net"};

  int delPressCount = 0;
  bool hintVisible = false;
  unsigned long hintShowTime = 0;

  void onComplete(std::string text);
  void onCancel();
  // First key row, always seated on the bottom of the screen.
  int keyboardKeyOriginY(int pageHeight) const;
  void keyboardCloseButton(int pageWidth, int keyOriginY, int& x, int& y, int& size) const;
  int textFieldTop() const;

  static constexpr uint16_t LONG_PRESS_MS = 500;
  static constexpr uint16_t DEL_LONG_PRESS_MS = 1500;

  static constexpr int kRows = 4;

  int keyHeightFor(int pageHeight) const;
  int colCount(int row) const;
  PhoneKey keyAt(int row, int col) const;
  Rect keyRect(int pageWidth, int pageHeight, int row, int col) const;
  void clampSelection();
  char getAlternativeChar() const;
  bool handleKeyPress();
  bool insertChar(char c);
  void insertString(const std::string& str);
};
