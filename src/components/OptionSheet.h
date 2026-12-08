#pragma once

#include <GfxRenderer.h>

#include <algorithm>
#include <string>
#include <vector>

#include "components/themes/BaseTheme.h"
#include "fontIds.h"

// Five content rows, always the same height, plus a page-up / page-down row underneath.
constexpr int kBigRowsPerPage = 5;

struct BigPage {
  int top = 0;
  int bottom = 0;
  int gap = 8;
  int buttonH = 0;
  int pagerH = 0;
  int pageStart = 0;
  int pageItems = 0;
  int pageIndex = 0;
  int pageCount = 1;
  int side = 14;
};

inline BigPage layoutBigPage(const int top, const int bottom, const int count, const int selected, const int gap = 8) {
  BigPage page;
  page.top = top;
  page.bottom = bottom;
  page.gap = gap;
  const int rows = kBigRowsPerPage + 1;
  const int available = std::max(0, bottom - top);
  const int equalH = std::max(1, (available - gap * (rows - 1)) / rows);
  page.buttonH = equalH;
  // Page buttons are half a content row. The leftover height is added above the list.
  page.pagerH = std::max(44, equalH / 2);
  const int used = page.buttonH * kBigRowsPerPage + page.pagerH + gap * kBigRowsPerPage;
  page.top += std::max(0, available - used);
  if (count <= 0) {
    return page;
  }
  const int safe = std::clamp(selected, 0, count - 1);
  page.pageCount = (count + kBigRowsPerPage - 1) / kBigRowsPerPage;
  page.pageIndex = safe / kBigRowsPerPage;
  page.pageStart = page.pageIndex * kBigRowsPerPage;
  page.pageItems = std::min(kBigRowsPerPage, count - page.pageStart);
  return page;
}

// Move the selection by one page, keeping the same row when the next page has it.
inline int shiftBigPage(const int selected, const int count, const int delta) {
  if (count <= 0) return selected;
  const int safe = std::clamp(selected, 0, count - 1);
  const int pages = (count + kBigRowsPerPage - 1) / kBigRowsPerPage;
  const int page = std::clamp(safe / kBigRowsPerPage + delta, 0, pages - 1);
  return std::min(page * kBigRowsPerPage + (safe % kBigRowsPerPage), count - 1);
}

inline Rect bigButtonRect(const BigPage& page, const int screenWidth, const int visibleIndex) {
  const int y = page.top + visibleIndex * (page.buttonH + page.gap);
  return Rect{page.side, y, std::max(0, screenWidth - page.side * 2), page.buttonH};
}

inline int bigButtonHit(const GfxRenderer& renderer, const BigPage& page, const int x, const int y) {
  const int screenWidth = renderer.getScreenWidth();
  for (int row = 0; row < page.pageItems; ++row) {
    const Rect rect = bigButtonRect(page, screenWidth, row);
    if (x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height) {
      return page.pageStart + row;
    }
  }
  return -1;
}

inline void pagerButtonRects(const BigPage& page, const int screenWidth, Rect& up, Rect& down) {
  const int y = page.top + kBigRowsPerPage * (page.buttonH + page.gap);
  const int width = std::max(0, screenWidth - page.side * 2);
  const int half = (width - page.gap) / 2;
  const int height = page.pagerH > 0 ? page.pagerH : page.buttonH;
  up = Rect{page.side, y, half, height};
  down = Rect{page.side + half + page.gap, y, width - half - page.gap, height};
}

enum class PagerHit { None, Up, Down };

inline PagerHit pagerHitTest(const GfxRenderer& renderer, const BigPage& page, const int x, const int y) {
  Rect up;
  Rect down;
  pagerButtonRects(page, renderer.getScreenWidth(), up, down);
  if (x >= up.x && x < up.x + up.width && y >= up.y && y < up.y + up.height) return PagerHit::Up;
  if (x >= down.x && x < down.x + down.width && y >= down.y && y < down.y + down.height) return PagerHit::Down;
  return PagerHit::None;
}

inline void drawBigButton(const GfxRenderer& renderer, const Rect rect, const std::string& label, const std::string& value,
                          const bool selected, const bool enabled = true) {
  constexpr int fontId = NOTOSANS_16_FONT_ID;
  constexpr int radius = 12;
  const Color fill = !enabled ? Color::LightGray : (selected ? Color::Black : Color::White);
  renderer.fillRoundedRect(rect.x, rect.y, rect.width, rect.height, radius, fill);
  if (!selected) {
    renderer.drawRoundedRect(rect.x, rect.y, rect.width, rect.height, enabled ? 3 : 1, radius, true);
  }

  const int lineHeight = renderer.getLineHeight(fontId);
  const int textY = rect.y + std::max(0, (rect.height - lineHeight) / 2);
  int valueWidth = 0;
  if (!value.empty()) {
    valueWidth = renderer.getTextWidth(fontId, value.c_str(), EpdFontFamily::BOLD);
    renderer.drawText(fontId, rect.x + rect.width - 16 - valueWidth, textY, value.c_str(), !selected, EpdFontFamily::BOLD);
  }
  const int labelMax = std::max(20, rect.width - 32 - (valueWidth > 0 ? valueWidth + 16 : 0));
  const std::string shown = renderer.truncatedText(fontId, label.c_str(), labelMax, EpdFontFamily::BOLD);
  renderer.drawText(fontId, rect.x + 16, textY, shown.c_str(), !selected, EpdFontFamily::BOLD);
}

inline void drawPager(const GfxRenderer& renderer, const BigPage& page) {
  Rect up;
  Rect down;
  pagerButtonRects(page, renderer.getScreenWidth(), up, down);
  drawBigButton(renderer, up, "Page Up", "", false, page.pageIndex > 0);
  drawBigButton(renderer, down, "Page Down", "", false, page.pageIndex + 1 < page.pageCount);
}

// Full-screen list of choices. Tap one to select it. Tap the title band to dismiss.
class OptionSheet {
 public:
  bool isOpen() const { return open_; }
  const std::string& title() const { return title_; }
  int count() const { return static_cast<int>(choices_.size()); }
  const std::string& choice(const int index) const { return choices_[static_cast<size_t>(index)]; }
  int cursor() const { return cursor_; }

  void open(std::string title, std::vector<std::string> choices, const int current) {
    title_ = std::move(title);
    choices_ = std::move(choices);
    cursor_ = choices_.empty() ? 0 : std::clamp(current, 0, static_cast<int>(choices_.size()) - 1);
    open_ = !choices_.empty();
  }

  void close() { open_ = false; }

  void move(const int delta) {
    if (choices_.empty()) return;
    const int count = static_cast<int>(choices_.size());
    cursor_ = (cursor_ + delta + count) % count;
  }

  void page(const int delta) { cursor_ = shiftBigPage(cursor_, static_cast<int>(choices_.size()), delta); }

  int confirm() const { return open_ ? cursor_ : -1; }

  // -1 no hit, -2 dismiss, -3 page up, -4 page down, otherwise the chosen index.
  int tap(const GfxRenderer& renderer, const int x, const int y, const int bottomInset) const {
    if (!open_) return -1;
    if (y < titleHeight()) return -2;
    const BigPage page = layout(renderer, bottomInset);
    const PagerHit pager = pagerHitTest(renderer, page, x, y);
    if (pager == PagerHit::Up) return page.pageIndex > 0 ? -3 : -1;
    if (pager == PagerHit::Down) return page.pageIndex + 1 < page.pageCount ? -4 : -1;
    return bigButtonHit(renderer, page, x, y);
  }

  void draw(const GfxRenderer& renderer, const int bottomInset) const {
    if (!open_) return;
    const int pageWidth = renderer.getScreenWidth();
    const int pageHeight = renderer.getScreenHeight();
    renderer.fillRect(0, 0, pageWidth, pageHeight, false);

    const std::string title =
        renderer.truncatedText(NOTOSANS_18_FONT_ID, title_.c_str(), pageWidth - 32, EpdFontFamily::BOLD);
    const int titleWidth = renderer.getTextWidth(NOTOSANS_18_FONT_ID, title.c_str(), EpdFontFamily::BOLD);
    const int titleY = (titleHeight() - renderer.getLineHeight(NOTOSANS_18_FONT_ID)) / 2;
    renderer.drawText(NOTOSANS_18_FONT_ID, (pageWidth - titleWidth) / 2, titleY, title.c_str(), true, EpdFontFamily::BOLD);
    renderer.fillRect(0, titleHeight() - 3, pageWidth, 3, true);

    const BigPage page = layout(renderer, bottomInset);
    for (int row = 0; row < page.pageItems; ++row) {
      const int index = page.pageStart + row;
      drawBigButton(renderer, bigButtonRect(page, pageWidth, row), choices_[index], "", index == cursor_);
    }
    drawPager(renderer, page);
  }

 private:
  static int titleHeight() { return 78; }

  BigPage layout(const GfxRenderer& renderer, const int bottomInset) const {
    const int top = titleHeight() + 12;
    const int bottom = renderer.getScreenHeight() - bottomInset;
    return layoutBigPage(top, bottom, static_cast<int>(choices_.size()), cursor_);
  }

  bool open_ = false;
  std::string title_;
  std::vector<std::string> choices_;
  int cursor_ = 0;
};
