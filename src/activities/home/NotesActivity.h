#pragma once

#include <string>
#include <vector>

#include "../Activity.h"
#include "util/ButtonNavigator.h"

class NotesActivity final : public Activity {
  static constexpr const char* kFolder = "/Notes";

  ButtonNavigator buttonNavigator;
  std::vector<std::string> notes;
  int selectedIndex = 0;
  std::string editingPath;

  int itemCount() const { return static_cast<int>(notes.size()) + 1; }
  void reload();
  void openNameKeyboard();
  void openEditor(const std::string& path, const std::string& body);
  void openSelection();

 public:
  explicit NotesActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("Notes", renderer, mappedInput) {}
  void onEnter() override;
  void loop() override;
  bool onTouchTap(int16_t x, int16_t y) override;
  void render(RenderLock&&) override;
};
