#pragma once

#include <Xtc.h>

#include <atomic>
#include <memory>
#include <string>

#include "MangaBookmarks.h"
#include "ReaderActivity.h"

class XtcReaderActivity final : public ReaderActivity {
  std::shared_ptr<Xtc> xtc;
  uint32_t currentPage = 0;

  enum class StatusBarOverlayPosition { Bottom, Top };
  struct StatusBarInfo {
    int currentPage;
    int pageCount;
    std::string title;
  };

  void renderPage();
  void openChapterSelection();
  void openMenu();
  void openPercentSelection();
  void openBookmarks();
  void viewSleepScreens();
  void toggleBookmark();
  void saveSleepScreen(bool light);
  void removeSleepScreen();
  // Both need the RenderLock: they read the page through the book file the renderer uses.
  enum class SaveAs { Page, FullScreen, LighterFullScreen };
  bool savePageAs(const std::string& path, SaveAs how);
  void savePageAndNotify(const std::string& path, const char* savedMessage, SaveAs how = SaveAs::Page);
  void notify(const char* text);
  std::string sleepScreenPath(bool light);
  MangaBookmarks bookmarks;
  const char* message = nullptr;  // popup over the page, guarded by the RenderLock
  std::atomic<bool> messageShown{false};
  std::atomic<unsigned long> messageTime{0};
  void renderStatusBarOverlay(GfxRenderer& renderer, StatusBarOverlayPosition position) const;
  StatusBarInfo getStatusBarInfo() const;
  void saveProgress() const;
  void loadProgress();

  bool loadBook() override;
  std::string getBookTitle() const override { return xtc ? xtc->getTitle() : ""; }
  std::string getBookAuthor() const override { return xtc ? xtc->getAuthor() : ""; }
  std::string getBookThumbBmpPath() const override { return xtc ? xtc->getThumbBmpPath() : ""; }
  bool handleFormatInput() override;
  void renderBook() override;
  void applyInitialOrientation() override;

 public:
  explicit XtcReaderActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string bookPath,
                             bool allowFastInitialRefresh)
      : ReaderActivity("XtcReader", renderer, mappedInput, std::move(bookPath), allowFastInitialRefresh) {}
  ~XtcReaderActivity() override = default;

  bool pageTurn(bool isForward) override;
  bool skipPages(int amount) override;
  bool isAtEndOfBook() const override;
  void onReturnFromEndOfBook() override;

  ScreenshotInfo getScreenshotInfo() const override;
  bool saveOwnScreenshot(const char* path) override;
};
