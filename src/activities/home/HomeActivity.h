#pragma once
#include <functional>
#include <string>
#include <vector>

#include "../Activity.h"
#include "./FileBrowserActivity.h"
#include "util/ButtonNavigator.h"

struct RecentBook;
struct Rect;

class HomeActivity final : public Activity {
  ButtonNavigator buttonNavigator;
  int selectorIndex = 0;
  bool recentsLoading = false;
  bool recentsLoaded = false;
  bool firstRenderDone = false;
  bool coverRendered = false;      // Track if cover has been rendered once
  bool coverBufferStored = false;  // Track if cover buffer is stored
  uint8_t* coverBuffer = nullptr;  // HomeActivity's own buffer for cover image
  std::vector<RecentBook> recentBooks;
  std::string lastVisibleTextPrewarmKey;
  std::string pageLabel;
  std::string percentLabel;
  std::string chapterLabel;
  int progressPercent = -1;
  int bookCount = 0;
  int recentCount = 0;
  int noteCount = 0;
  bool brightnessOpen = false;
  void loadHomeDetails();
  void setBrightnessPoint(int level);
  void toggleBacklightPower();
  void onSelectBook(const std::string& path);
  void onFileBrowserOpen();
  void onRecentsOpen();
  void onSettingsOpen();
  void onNotesOpen();
  void onAppsOpen();
  void onOpdsBrowserOpen();
  void activateSelection(int index);

  int getMenuItemCount() const;
  bool storeCoverBuffer();    // Store frame buffer for cover image
  bool restoreCoverBuffer();  // Restore frame buffer from stored cover
  void freeCoverBuffer();     // Free the stored cover buffer
  void loadRecentBooks(int maxBooks);
  void loadRecentCovers(int coverHeight);
  bool needsRecentCovers(int coverHeight) const;

 public:
  explicit HomeActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("Home", renderer, mappedInput) {}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  bool onTouchTap(int16_t x, int16_t y) override;
  bool showsHomeTouchButton() const override { return false; }
  void render(RenderLock&&) override;
};
