#include "SdCardFontSystem.h"

#include <GfxRenderer.h>
#include <Logging.h>

#include <cstdlib>
#include <string>

#include "CrossPointSettings.h"

namespace {

uint8_t fontSizeEnumFromSettings() {
  uint8_t e = SETTINGS.fontSize;
  if (e >= CrossPointSettings::FONT_SIZE_COUNT) e = 1;  // default to MEDIUM
  return e;
}

}  // namespace

void SdCardFontSystem::begin(GfxRenderer& renderer) {
  registry_.discover();

  SETTINGS.sdFontIdResolver = [](void* ctx, const char* familyName, uint8_t fontSizeEnum) -> int {
    return static_cast<SdCardFontSystem*>(ctx)->resolveFontId(familyName, fontSizeEnum);
  };
  SETTINGS.sdFontResolverCtx = this;
  renderer.setFontIdMap([](int fontId) { return SETTINGS.mapUiFont(fontId); });

  ensureLoaded(renderer);
  LOG_DBG("SDFS", "SD font system ready (%d families discovered)", registry_.getFamilyCount());
}

void SdCardFontSystem::ensureLoaded(GfxRenderer& renderer) {
  const bool registryWasDirty = registryDirty_.exchange(false, std::memory_order_acquire);
  if (registryWasDirty) {
    LOG_DBG("SDFS", "Registry dirty - re-discovering fonts");
    registry_.discover();
  }

  auto resolve = [&](char* name) -> const SdCardFontFamilyInfo* {
    if (name[0] == '\0') return nullptr;
    const auto* family = registry_.findFamily(name);
    if (family == nullptr) {
      LOG_DBG("SDFS", "SD font family not found: %s (clearing)", name);
      name[0] = '\0';
    }
    return family;
  };

  const auto* readerFamily = resolve(SETTINGS.sdFontFamilyName);
  const auto* systemFamily = resolve(SETTINGS.sdSystemFontFamilyName);
  const uint8_t sizeEnum = fontSizeEnumFromSettings();

  std::string signature;
  if (readerFamily != nullptr) signature += "r:" + readerFamily->name + ":" + std::to_string(sizeEnum);
  if (systemFamily != nullptr) signature += "|s:" + systemFamily->name;
  if (!registryWasDirty && signature == loadedSignature_) return;

  if (!manager_.loadSelection(readerFamily, sizeEnum, systemFamily, renderer)) {
    LOG_ERR("SDFS", "Failed to load SD fonts (clearing reader and system selections)");
    SETTINGS.sdFontFamilyName[0] = '\0';
    SETTINGS.sdSystemFontFamilyName[0] = '\0';
    manager_.loadSelection(nullptr, sizeEnum, nullptr, renderer);
    loadedSignature_.clear();
    return;
  }

  loadedSignature_ = signature;
  LOG_DBG("SDFS", "SD fonts ready: %s", signature.empty() ? "(built-in only)" : signature.c_str());
}

int SdCardFontSystem::resolveFontId(const char* familyName, uint8_t fontSizeEnum) const {
  return manager_.getFontId(familyName ? familyName : "", fontSizeEnum);
}

int SdCardFontSystem::getUserContentFontId() const {
  if (SETTINGS.sdSystemFontFamilyName[0] == '\0') {
    return 0;
  }
  return manager_.getUiContentFontId(SETTINGS.sdSystemFontFamilyName);
}
