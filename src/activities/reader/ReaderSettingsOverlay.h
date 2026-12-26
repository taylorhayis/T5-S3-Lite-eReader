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
  enum class Command : uint8_t { None, SelectChapter, GoToPercent, SaveNote, Sleep, ConnectRemote };

  void prepare();
  bool loop(MappedInputManager& input);
  bool onTap(const GfxRenderer& renderer, int x, int y);
  void draw(GfxRenderer& renderer);
  bool consumeClose();
  Command consumeCommand();
  bool readerSettingsChanged() const { return changed_; }

 private:
  enum class RowKind : uint8_t { Setting, Chapter, Percent, Note, Sleep, ConnectRemote };

  struct Row {
    int settingIndex = -1;
    bool backlight = false;
    RowKind kind = RowKind::Setting;
  };

  std::vector<SettingInfo> settings_;
  std::vector<Row> rows_;
  ButtonNavigator buttonNavigator_;
  OptionSheet picker_;
  int category_ = 0;
  int row_ = 0;
  int pickerIndex_ = -1;
  Command command_ = Command::None;
  bool changed_ = false;
  bool close_ = false;
  bool brightnessOpen_ = false;

  void rebuildRows();
  const char* bookActionLabel(RowKind kind) const;
  void activateRow();
  void openPicker();
  void applyPickerChoice(int index);
  const SettingInfo* settingFor(const Row& row) const;
  std::string valueFor(const Row& row) const;
};
