#pragma once
#include <Epub.h>
#include <I18n.h>

#include <string>
#include <vector>

#include "../Activity.h"
#include "SettingsList.h"
#include "components/OptionSheet.h"
#include "util/ButtonNavigator.h"

class EpubReaderMenuActivity final : public Activity {
 public:
  // Menu actions available from the reader menu.
  enum class MenuAction {
    BACKLIGHT,
    SELECT_CHAPTER,
    FOOTNOTES,
    BOOKMARKS,
    TOGGLE_BOOKMARK,
    GO_TO_PERCENT,
    AUTO_PAGE_TURN,
    ROTATE_SCREEN,
    SCREENSHOT,
    DISPLAY_QR,
    GO_HOME,
    SYNC,
    DELETE_CACHE
  };

  explicit EpubReaderMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const std::string& title,
                                  const int currentPage, const int totalPages, const int bookProgressPercent,
                                  const uint8_t currentOrientation, const bool hasFootnotes,
                                  const bool hasBookmarks);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  bool onTouchTap(int16_t x, int16_t y) override;
  void render(RenderLock&&) override;
  bool isReaderActivity() const override { return true; }

 private:
  struct MenuItem {
    MenuAction action;
    StrId labelId;
  };

  static std::vector<MenuItem> buildMenuItems(bool hasFootnotes, bool hasBookmarks);
  enum class PickerTarget { None, Setting, Orientation, PageTurn, Backlight };

  void confirmBookSelection();
  void openPickerForSelection();
  void applyPickerChoice(int index);
  void closeMenu(bool cancelled);
  std::string settingValue(const SettingInfo& setting) const;
  int listTop() const;
  int listBottom() const;
  int itemCount() const;

  // Fixed menu layout
  const std::vector<MenuItem> menuItems;

  int selectedIndex = 0;
  int tabIndex = 0;
  bool settingsChanged = false;
  PickerTarget pickerTarget = PickerTarget::None;
  std::vector<SettingInfo> readerSettings;
  OptionSheet picker_;

  ButtonNavigator buttonNavigator;
  std::string title = "Reader Menu";
  uint8_t pendingOrientation = 0;
  uint8_t selectedPageTurnOption = 0;
  const std::vector<StrId> orientationLabels = {StrId::STR_PORTRAIT, StrId::STR_LANDSCAPE_CW, StrId::STR_INVERTED,
                                                StrId::STR_LANDSCAPE_CCW};
  const std::vector<const char*> pageTurnLabels = {I18N.get(StrId::STR_STATE_OFF), "1", "3", "6", "12"};
  int currentPage = 0;
  int totalPages = 0;
  int bookProgressPercent = 0;
};
