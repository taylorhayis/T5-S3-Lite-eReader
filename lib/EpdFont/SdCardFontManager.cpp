#include "SdCardFontManager.h"

#include <EpdFontFamily.h>
#include <GfxRenderer.h>
#include <Logging.h>
#include <SdCardFont.h>
#include <SdCardFontRegistry.h>

#include <cstdlib>

namespace {

constexpr uint8_t kUiContentFontRole = 0xFF;

const SdCardFontFileInfo* selectReaderFile(const SdCardFontFamilyInfo& family, uint8_t fontSizeEnum) {
  auto sizes = family.availableSizes();
  if (sizes.empty()) {
    return nullptr;
  }

  uint8_t idx = fontSizeEnum;
  if (idx >= sizes.size()) {
    idx = sizes.size() - 1;
  }
  return family.findFile(sizes[idx]);
}

const SdCardFontFileInfo* selectClosestPointSizeFile(const SdCardFontFamilyInfo& family, uint8_t targetPointSize) {
  auto sizes = family.availableSizes();
  if (sizes.empty()) {
    return nullptr;
  }

  uint8_t bestSize = sizes.front();
  int bestDelta = std::abs(static_cast<int>(bestSize) - static_cast<int>(targetPointSize));
  for (const auto size : sizes) {
    const int delta = std::abs(static_cast<int>(size) - static_cast<int>(targetPointSize));
    if (delta < bestDelta || (delta == bestDelta && size < bestSize)) {
      bestSize = size;
      bestDelta = delta;
    }
  }

  return family.findFile(bestSize);
}

}  // namespace

SdCardFontManager::~SdCardFontManager() {
  for (auto& lf : loaded_) {
    delete lf.font;
  }
}

// FNV-1a continuation: seeds with contentHash, then hashes family name + point size.
// Produces a deterministic ID that is stable across load/unload cycles and reboots,
// and changes when font content changes (different header/TOC = different contentHash).
int SdCardFontManager::computeFontId(uint32_t contentHash, const char* familyName, uint8_t pointSize) {
  static constexpr uint32_t FNV_PRIME = 16777619u;
  uint32_t hash = contentHash;
  while (*familyName) {
    hash ^= static_cast<uint8_t>(*familyName++);
    hash *= FNV_PRIME;
  }
  hash ^= pointSize;
  hash *= FNV_PRIME;
  int id = static_cast<int>(hash);
  return id != 0 ? id : 1;  // 0 is reserved as "not found" sentinel
}

bool SdCardFontManager::loadFontFile(const SdCardFontFamilyInfo& family, const SdCardFontFileInfo& fileInfo,
                                     GfxRenderer& renderer, int& outFontId) {
  auto* font = new (std::nothrow) SdCardFont();
  if (!font) {
    LOG_ERR("SDMGR", "Failed to allocate SdCardFont for %s", fileInfo.path.c_str());
    return false;
  }

  if (!font->load(fileInfo.path.c_str())) {
    LOG_ERR("SDMGR", "Failed to load %s", fileInfo.path.c_str());
    delete font;
    return false;
  }

  const int fontId = computeFontId(font->contentHash(), family.name.c_str(), fileInfo.pointSize);
  if (renderer.getFontMap().count(fontId) != 0) {
    LOG_ERR("SDMGR", "Font ID %d collides with existing font, skipping %s", fontId, fileInfo.path.c_str());
    delete font;
    return false;
  }

  renderer.registerSdCardFont(fontId, font);
  loaded_.push_back({font, fontId, fileInfo.pointSize});

  LOG_DBG("SDMGR", "Loaded %s size=%u id=%d styles=%u", fileInfo.path.c_str(), fileInfo.pointSize, fontId,
          font->styleCount());

  EpdFontFamily fontFamily(font->getEpdFont(0), font->getEpdFont(1), font->getEpdFont(2), font->getEpdFont(3));
  renderer.insertFont(fontId, fontFamily);
  outFontId = fontId;
  return true;
}

bool SdCardFontManager::loadSelection(const SdCardFontFamilyInfo* readerFamily, uint8_t readerFontSizeEnum,
                                      const SdCardFontFamilyInfo* systemFamily, GfxRenderer& renderer) {
  struct Request {
    const SdCardFontFamilyInfo* family;
    const SdCardFontFileInfo* file;
    uint8_t readerEnum;
  };
  std::vector<Request> wanted;
  auto addFile = [&](const SdCardFontFamilyInfo* family, const SdCardFontFileInfo* file, uint8_t readerEnum) {
    if (family == nullptr || file == nullptr) return;
    for (auto& existing : wanted) {
      if (existing.family->name == family->name && existing.file->pointSize == file->pointSize) {
        if (existing.readerEnum == 0xFF) existing.readerEnum = readerEnum;
        return;
      }
    }
    wanted.push_back({family, file, readerEnum});
  };

  if (readerFamily != nullptr) {
    addFile(readerFamily, selectReaderFile(*readerFamily, readerFontSizeEnum), readerFontSizeEnum);
  }
  if (systemFamily != nullptr) {
    for (const uint8_t point : {static_cast<uint8_t>(12), static_cast<uint8_t>(14), static_cast<uint8_t>(16),
                                static_cast<uint8_t>(18)}) {
      addFile(systemFamily, selectClosestPointSizeFile(*systemFamily, point), 0xFF);
    }
  }

  unloadAll(renderer);
  if (wanted.empty()) {
    return readerFamily == nullptr && systemFamily == nullptr;
  }

  for (const auto& request : wanted) {
    int fontId = 0;
    if (!loadFontFile(*request.family, *request.file, renderer, fontId)) {
      unloadAll(renderer);
      return false;
    }
    loaded_.back().family = request.family->name;
    loaded_.back().readerEnum = request.readerEnum;
    if (request.readerEnum != 0xFF) {
      readerFontId_ = fontId;
      loadedReaderSizeEnum_ = request.readerEnum;
      loadedReaderPointSize_ = request.file->pointSize;
      loadedFamilyName_ = request.family->name;
    }
  }

  const SdCardFontFamilyInfo* uiFamily = systemFamily != nullptr ? systemFamily : readerFamily;
  if (uiFamily != nullptr) {
    if (const auto* uiFile = selectClosestPointSizeFile(*uiFamily, 12)) {
      loadedUiContentPointSize_ = uiFile->pointSize;
      uiContentFontId_ = fontIdForPointSize(uiFamily->name, 12);
    }
    if (loadedFamilyName_.empty()) loadedFamilyName_ = uiFamily->name;
  }
  return true;
}

void SdCardFontManager::unloadAll(GfxRenderer& renderer) {
  renderer.clearSdCardFonts();
  for (auto& lf : loaded_) {
    renderer.removeFont(lf.fontId);
    delete lf.font;
  }
  loaded_.clear();
  loadedFamilyName_.clear();
  loadedReaderSizeEnum_ = 0;
  loadedReaderPointSize_ = 0;
  loadedUiContentPointSize_ = 0;
  readerFontId_ = 0;
  uiContentFontId_ = 0;
}

int SdCardFontManager::fontIdForPointSize(const std::string& familyName, uint8_t pointSize) const {
  int bestId = 0;
  int bestDelta = 1000;
  uint8_t bestSize = 0;
  for (const auto& loaded : loaded_) {
    if (loaded.family != familyName) continue;
    const int delta = std::abs(static_cast<int>(loaded.size) - static_cast<int>(pointSize));
    if (bestId == 0 || delta < bestDelta || (delta == bestDelta && loaded.size < bestSize)) {
      bestId = loaded.fontId;
      bestDelta = delta;
      bestSize = loaded.size;
    }
  }
  return bestId;
}

int SdCardFontManager::getFontId(const std::string& familyName, uint8_t fontSizeEnum) const {
  if (loaded_.empty()) return 0;
  if (fontSizeEnum == kUiContentFontRole || fontSizeEnum >= 12) {
    const uint8_t point = fontSizeEnum == kUiContentFontRole ? 12 : fontSizeEnum;
    return fontIdForPointSize(familyName, point);
  }
  for (const auto& loaded : loaded_) {
    if (loaded.family == familyName && loaded.readerEnum == fontSizeEnum) return loaded.fontId;
  }
  return 0;
}

int SdCardFontManager::getUiContentFontId(const std::string& familyName) const {
  return fontIdForPointSize(familyName, 12);
}
