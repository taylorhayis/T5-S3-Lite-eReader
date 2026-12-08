#pragma once

#include <cstdint>
#include <string>
#include <vector>

class GfxRenderer;
class SdCardFont;
struct SdCardFontFileInfo;
struct SdCardFontFamilyInfo;

class SdCardFontManager {
 public:
  SdCardFontManager() = default;
  ~SdCardFontManager();
  SdCardFontManager(const SdCardFontManager&) = delete;
  SdCardFontManager& operator=(const SdCardFontManager&) = delete;

  // Load the reader face at the current size enum, and the system face at
  // 12/14/16/18 (closest file for each). The same family is not loaded twice
  // for one point size. Either family pointer may be null.
  bool loadSelection(const SdCardFontFamilyInfo* readerFamily, uint8_t readerFontSizeEnum,
                     const SdCardFontFamilyInfo* systemFamily, GfxRenderer& renderer);

  // Unload everything, unregister from renderer.
  void unloadAll(GfxRenderer& renderer);

  // Look up the font ID for the loaded family and role. Returns 0 if nothing
  // loaded, familyName doesn't match, or the requested role is unavailable.
  int getFontId(const std::string& familyName, uint8_t fontSizeEnum) const;
  int getUiContentFontId(const std::string& familyName) const;

  // Get name of currently loaded family (empty if none).
  const std::string& currentFamilyName() const { return loadedFamilyName_; };

  uint8_t currentReaderPointSize() const { return loadedReaderPointSize_; }
  uint8_t currentUiContentPointSize() const { return loadedUiContentPointSize_; }

 private:
  struct LoadedFont {
    SdCardFont* font;  // heap-allocated, owned
    int fontId;
    uint8_t size;
    std::string family;
    uint8_t readerEnum = 0xFF;
  };
  int fontIdForPointSize(const std::string& familyName, uint8_t pointSize) const;
  static int computeFontId(uint32_t contentHash, const char* familyName, uint8_t pointSize);
  bool loadFontFile(const SdCardFontFamilyInfo& family, const SdCardFontFileInfo& fileInfo, GfxRenderer& renderer,
                    int& outFontId);

  std::string loadedFamilyName_;
  uint8_t loadedReaderSizeEnum_ = 0;
  uint8_t loadedReaderPointSize_ = 0;
  uint8_t loadedUiContentPointSize_ = 0;
  int readerFontId_ = 0;
  int uiContentFontId_ = 0;
  std::vector<LoadedFont> loaded_;
};
