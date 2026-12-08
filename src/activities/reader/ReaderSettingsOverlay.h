#pragma once

#include <string>
#include <vector>

#include "SettingsList.h"
#include "components/OptionSheet.h"
#include "util/ButtonNavigator.h"

class GfxRenderer;
class MappedInputManager;

// The reader settings card drawn over the current page.
class ReaderSettingsOverlay {
 public:
  void prepare();
  bool loop(MappedInputManager& input);
  bool onTap(const GfxRenderer& renderer, int x, int y);
  void draw(GfxRenderer& renderer);
  bool consumeClose();
  bool readerSettingsChanged() const { return changed_; }

 private:
  struct Row {
    int settingIndex = -1;
    bool backlight = false;
  };

  std::vector<SettingInfo> settings_;
  std::vector<Row> rows_;
  ButtonNavigator buttonNavigator_;
  OptionSheet picker_;
  int category_ = 0;
  int row_ = 0;
  int pickerIndex_ = -1;
  bool changed_ = false;
  bool close_ = false;
  bool brightnessOpen_ = false;

  void rebuildRows();
  void activateRow();
  void openPicker();
  void applyPickerChoice(int index);
  const SettingInfo* settingFor(const Row& row) const;
  std::string valueFor(const Row& row) const;
};
