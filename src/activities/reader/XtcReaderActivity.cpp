#include "XtcReaderActivity.h"

#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Memory.h>

#include <algorithm>

#include "CrossPointSettings.h"
#include "EpubReaderPercentSelectionActivity.h"
#include "ProgressFile.h"
#include "ReaderActivity.h"
#include "ReaderUtils.h"
#include "XtcReaderBookmarksActivity.h"
#include "XtcReaderChapterSelectionActivity.h"
#include "XtcReaderMenuActivity.h"
#include "activities/home/SleepPicturesActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/MangaPage.h"
#include "util/SleepPictureStore.h"
#include "util/ScreenshotUtil.h"

bool XtcReaderActivity::loadBook() {
  auto loadedXtc = makeUniqueNoThrow<Xtc>(bookPath, "/.crosspoint");
  if (!loadedXtc) {
    LOG_ERR("XTR", "Failed to allocate XTC object");
    return false;
  }
  if (!loadedXtc->load()) {
    LOG_ERR("XTR", "Failed to load XTC");
    return false;
  }
  xtc = std::move(loadedXtc);
  xtc->setupCacheDir();
  loadProgress();
  bookmarks.load(*xtc);
  return true;
}

void XtcReaderActivity::openChapterSelection() {
  if (xtc && xtc->hasChapters() && !xtc->getChapters().empty()) {
    startActivityForResult(std::make_unique<XtcReaderChapterSelectionActivity>(renderer, mappedInput, xtc, currentPage),
                           [this](const ActivityResult& result) {
                             if (!result.isCancelled) {
                               currentPage = std::get<PageResult>(result.data).page;
                               requestUpdate();
                             }
                           });
  }
}

void XtcReaderActivity::openMenu() {
  using Action = XtcReaderMenuActivity::Action;
  XtcReaderMenuActivity::Page page{};
  page.count = static_cast<int>(xtc->getPageCount());
  page.number = std::min(static_cast<int>(currentPage) + 1, page.count);
  page.isPage = !isAtEndOfBook();
  page.hasChapters = xtc->hasChapters() && !xtc->getChapters().empty();
  page.hasBookmarks = bookmarks.any();
  page.bookmarked = page.isPage && bookmarks.has(currentPage);
  page.sleepSaved = page.isPage && Storage.exists(sleepScreenPath(false).c_str());
  page.sleepSavedLight = page.isPage && Storage.exists(sleepScreenPath(true).c_str());
  startActivityForResult(std::make_unique<XtcReaderMenuActivity>(renderer, mappedInput, xtc->getTitle(), page),
                         [this](const ActivityResult& result) {
                           if (result.isCancelled) return;
                           switch (static_cast<Action>(std::get<MenuResult>(result.data).action)) {
                             case Action::Chapters:
                               openChapterSelection();
                               break;
                             case Action::ToggleBookmark:
                               toggleBookmark();
                               break;
                             case Action::Bookmarks:
                               openBookmarks();
                               break;
                             case Action::SleepScreen:
                               saveSleepScreen(false);
                               break;
                             case Action::SleepScreenLight:
                               saveSleepScreen(true);
                               break;
                             case Action::RemoveSleepScreen:
                               removeSleepScreen();
                               break;
                             case Action::ViewSleepScreens:
                               viewSleepScreens();
                               break;
                             case Action::Screenshot: {
                               char path[256];
                               ScreenshotUtil::buildFilename(getScreenshotInfo(), path, sizeof(path));
                               RenderLock lock;
                               savePageAndNotify(path, "Screenshot saved");
                               break;
                             }
                             case Action::Percent:
                               openPercentSelection();
                               break;
                             case Action::Home:
                               onGoHome();
                               break;
                           }
                         });
}

void XtcReaderActivity::viewSleepScreens() {
  auto pictures = makeUniqueNoThrow<SleepPicturesActivity>(renderer, mappedInput, mangapage::seriesName(xtc->getTitle()));
  if (!pictures) return;
  startActivityForResult(std::move(pictures), [this](const ActivityResult&) { openMenu(); });
}

void XtcReaderActivity::openBookmarks() {
  startActivityForResult(
      std::make_unique<XtcReaderBookmarksActivity>(renderer, mappedInput, bookmarks, currentPage, xtc->getPageCount()),
      [this](const ActivityResult& result) {
        if (result.isCancelled) {
          openMenu();
        } else {
          currentPage = std::get<PageResult>(result.data).page;
          requestUpdate();
        }
      });
}

void XtcReaderActivity::toggleBookmark() {
  RenderLock lock;
  const bool removing = bookmarks.has(currentPage);
  const bool ok = bookmarks.toggle(*xtc, currentPage);
  notify(!ok ? "Could not save the bookmark" : removing ? tr(STR_BOOKMARK_REMOVED) : tr(STR_BOOKMARK_ADDED));
}

void XtcReaderActivity::saveSleepScreen(const bool light) {
  forgetSleepQueue();  // so it can come up right away
  RenderLock lock;
  const std::string path = sleepScreenPath(light);
  savePageAndNotify(path, light ? "Lighter sleep screen saved" : "Sleep screen saved",
                    light ? SaveAs::LighterFullScreen : SaveAs::FullScreen);
  // One picture per page: the new one replaces the other kind, once it is really there.
  const std::string other = sleepScreenPath(!light);
  if (Storage.exists(path.c_str()) && Storage.exists(other.c_str())) Storage.remove(other.c_str());
}

void XtcReaderActivity::removeSleepScreen() {
  RenderLock lock;
  bool ok = true;
  for (const bool light : {false, true}) {
    const std::string path = sleepScreenPath(light);
    if (Storage.exists(path.c_str())) ok = Storage.remove(path.c_str()) && ok;
  }
  notify(ok ? "Sleep screen removed" : "Could not remove it");
}

void XtcReaderActivity::openPercentSelection() {
  const uint32_t pageCount = xtc->getPageCount();
  const int percent = pageCount > 0 ? static_cast<int>(std::min(currentPage, pageCount) * 100 / pageCount) : 0;
  startActivityForResult(std::make_unique<EpubReaderPercentSelectionActivity>(renderer, mappedInput, percent),
                         [this, pageCount](const ActivityResult& result) {
                           if (result.isCancelled) {
                             openMenu();
                           } else if (pageCount > 0) {
                             const uint32_t target = std::get<PercentResult>(result.data).percent * pageCount / 100;
                             currentPage = std::min(target, pageCount - 1);
                             requestUpdate();
                           }
                         });
}

std::string XtcReaderActivity::sleepScreenPath(const bool light) {
  // Named after the page, so it is found again and never saved twice. A whole series in one book gets new chapters,
  // which moves its page numbers: there the page is counted from its chapter.
  const std::string title = mangapage::cleanName(xtc->getTitle());
  const std::string series = mangapage::seriesName(xtc->getTitle());
  const auto* chapter = title == series ? MangaBookmarks::chapterAt(*xtc, currentPage) : nullptr;
  char page[24];
  snprintf(page, sizeof(page), chapter ? " p%03lu%s.bmp" : " p%04lu%s.bmp",
           static_cast<unsigned long>(currentPage - (chapter ? chapter->startPage : 0) + 1), light ? " light" : "");
  return "/sleep/" + series + "/" + title + (chapter ? " " + mangapage::cleanName(chapter->name) : "") + page;
}

bool XtcReaderActivity::savePageAs(const std::string& path, const SaveAs how) {
  if (!xtc || isAtEndOfBook()) return false;
  const uint16_t width = xtc->getPageWidth();
  const uint16_t height = xtc->getPageHeight();
  const uint8_t bitDepth = xtc->getBitDepth();
  const size_t pageSize = mangapage::pageBytes(width, height, bitDepth);
  auto buffer = makeUniqueNoThrow<uint8_t[]>(pageSize + mangapage::filledScratch(width));
  if (!buffer) {
    LOG_ERR("XTR", "OOM: saving page");
    return false;
  }
  if (xtc->loadPage(currentPage, buffer.get(), pageSize) == 0) return false;

  const std::string dir = path.substr(0, path.find_last_of('/'));
  if (!Storage.exists(dir.c_str()) && !Storage.mkdir(dir.c_str())) return false;
  HalFile file;
  if (!Storage.openFileForWrite("XTR", path, file)) return false;
  uint8_t* scratch = buffer.get() + pageSize;  // pageSize is even, so this is aligned for the 16-bit rows
  bool ok = how == SaveAs::Page ? mangapage::writeBmp(file, buffer.get(), width, height, bitDepth, scratch)
                                : mangapage::writeFilledBmp(file, buffer.get(), width, height, bitDepth, scratch,
                                                            how == SaveAs::LighterFullScreen);
  ok = file.close() && ok;
  if (!ok) Storage.remove(path.c_str());
  return ok;
}

void XtcReaderActivity::savePageAndNotify(const std::string& path, const char* savedMessage, const SaveAs how) {
  const bool ok = savePageAs(path, how);
  if (!ok) LOG_ERR("XTR", "Failed to save page as %s", path.c_str());
  notify(ok ? savedMessage : "Could not save the page");
}

void XtcReaderActivity::notify(const char* text) {
  message = text;
  messageShown.store(false);
  requestUpdate();
}

bool XtcReaderActivity::saveOwnScreenshot(const char* path) {
  // 1-bit pages lose nothing in the ordinary framebuffer copy, which also has the status bar.
  if (!xtc || xtc->getBitDepth() != 2 || isAtEndOfBook()) return false;
  savePageAndNotify(path, "Screenshot saved");
  return true;
}

bool XtcReaderActivity::handleFormatInput() {
  if (!xtc) {
    return false;
  }

  if (messageShown.load() && millis() - messageTime.load() >= ReaderUtils::BOOKMARK_MESSAGE_DURATION_MS) {
    messageShown.store(false);
    requestUpdate();  // the page again, without the popup
  }

  // Open the reader menu on Confirm release or touch menu gesture
  const bool touchMenu = ReaderUtils::isTouchMenuGesture(renderer, mappedInput);
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) || touchMenu) {
    if (touchMenu) haptic_feedback::touchAction();
    openMenu();
    return true;
  }
  return false;
}

void XtcReaderActivity::applyInitialOrientation() { renderer.setOrientation(GfxRenderer::Orientation::Portrait); }

void XtcReaderActivity::renderBook() {
  if (!xtc) {
    return;
  }

  renderPage();
  saveProgress();
  if (message) {
    GUI.drawPopup(renderer, message);
    message = nullptr;
    messageTime.store(millis());
    messageShown.store(true);
  } else {
    messageShown.store(false);
  }
}

XtcReaderActivity::StatusBarInfo XtcReaderActivity::getStatusBarInfo() const {
  const auto sb = SETTINGS.statusBarSpec();
  const int bookPageCount = static_cast<int>(xtc->getPageCount());
  const int bookPage = static_cast<int>(currentPage) + 1;
  std::string title = sb.titleMode == CrossPointSettings::STATUS_BAR_TITLE::BOOK_TITLE ? xtc->getTitle() : "";

  if (!xtc->hasChapters()) {
    return StatusBarInfo{bookPage, bookPageCount, std::move(title)};
  }

  const auto& chapters = xtc->getChapters();
  const auto chapterIt = std::find_if(chapters.begin(), chapters.end(), [this](const xtc::ChapterInfo& chapter) {
    return currentPage >= chapter.startPage && currentPage <= chapter.endPage;
  });

  if (chapterIt == chapters.end() || chapterIt->endPage < chapterIt->startPage) {
    return StatusBarInfo{bookPage, bookPageCount, std::move(title)};
  }

  if (sb.titleMode == CrossPointSettings::STATUS_BAR_TITLE::CHAPTER_TITLE) {
    title = chapterIt->name.empty() ? tr(STR_UNNAMED) : chapterIt->name;
  }

  return StatusBarInfo{static_cast<int>(currentPage - chapterIt->startPage) + 1,
                       static_cast<int>(chapterIt->endPage - chapterIt->startPage) + 1, std::move(title)};
}

void XtcReaderActivity::renderStatusBarOverlay(GfxRenderer& renderer, const StatusBarOverlayPosition position) const {
  const auto sb = SETTINGS.statusBarSpec();
  const bool drawBottom = sb.xtcMode == CrossPointSettings::XTC_STATUS_BAR_MODE::XTC_STATUS_BAR_BOTTOM &&
                          position == StatusBarOverlayPosition::Bottom;
  const bool drawTop = sb.xtcMode == CrossPointSettings::XTC_STATUS_BAR_MODE::XTC_STATUS_BAR_TOP &&
                       position == StatusBarOverlayPosition::Top;
  if (!drawBottom && !drawTop) {
    return;
  }

  const int statusBarHeight = UITheme::getInstance().getStatusBarHeight();
  if (statusBarHeight <= 0) {
    return;
  }

  int orientedMarginTop, orientedMarginRight, orientedMarginBottom, orientedMarginLeft;
  renderer.getOrientedViewableTRBL(&orientedMarginTop, &orientedMarginRight, &orientedMarginBottom,
                                   &orientedMarginLeft);

  int clearY;
  int paddingBottom = 0;
  if (position == StatusBarOverlayPosition::Bottom) {
    clearY = renderer.getScreenHeight() - orientedMarginBottom - statusBarHeight - 4;
    if (clearY < 0) {
      clearY = 0;
    }
  } else {
    clearY = orientedMarginTop;
    paddingBottom = renderer.getScreenHeight() - statusBarHeight - orientedMarginBottom - orientedMarginTop - 4;
  }
  const int clearHeight = position == StatusBarOverlayPosition::Bottom
                              ? renderer.getScreenHeight() - orientedMarginBottom - clearY
                              : statusBarHeight + 4;
  if (clearHeight > 0) {
    renderer.fillRect(0, clearY, renderer.getScreenWidth(), clearHeight, false);
  }

  const int pageCount = static_cast<int>(xtc->getPageCount());
  const int displayPage = static_cast<int>(currentPage) + 1;
  const float progress = pageCount > 0 ? (static_cast<float>(displayPage) * 100.0f) / pageCount : 0.0f;
  const auto pageInfo = getStatusBarInfo();
  GUI.drawStatusBar(renderer, progress, pageInfo.currentPage, pageInfo.pageCount, pageInfo.title, paddingBottom);
}

void XtcReaderActivity::renderPage() {
  const ReaderUtils::ReaderRefreshScope readerRefresh;
  const uint16_t pageWidth = xtc->getPageWidth();
  const uint16_t pageHeight = xtc->getPageHeight();
  const uint8_t bitDepth = xtc->getBitDepth();

  size_t pageBufferSize;
  if (bitDepth == 2) {
    pageBufferSize = static_cast<size_t>(pageWidth) * ((static_cast<size_t>(pageHeight) + 7) / 8) * 2;
  } else {
    pageBufferSize = ((pageWidth + 7) / 8) * pageHeight;
  }

  uint8_t* pageBuffer = static_cast<uint8_t*>(malloc(pageBufferSize));
  if (!pageBuffer) {
    LOG_ERR("XTR", "Failed to allocate page buffer (%lu bytes)", pageBufferSize);
    renderer.clearScreen();
    renderer.drawCenteredText(UI_12_FONT_ID, 300, tr(STR_MEMORY_ERROR), true, EpdFontFamily::BOLD);
    renderer.displayBuffer();
    return;
  }

  size_t bytesRead = xtc->loadPage(currentPage, pageBuffer, pageBufferSize);
  if (bytesRead == 0) {
    LOG_ERR("XTR", "Failed to load page %lu: bufferSize=%lu bitDepth=%u error=%s", currentPage, pageBufferSize,
            bitDepth, xtc::errorToString(xtc->getLastError()));
    free(pageBuffer);
    renderer.clearScreen();
    renderer.drawCenteredText(UI_12_FONT_ID, 300, tr(STR_PAGE_LOAD_ERROR), true, EpdFontFamily::BOLD);
    renderer.displayBuffer();
    return;
  }

  renderer.clearScreen();

  const uint16_t maxSrcY = pageHeight;

  if (bitDepth == 2) {
    const size_t planeSize = static_cast<size_t>(pageWidth) * ((static_cast<size_t>(pageHeight) + 7) / 8);
    const uint8_t* plane1 = pageBuffer;
    const uint8_t* plane2 = pageBuffer + planeSize;
    const size_t colBytes = (pageHeight + 7) / 8;

    auto getPixelValue = [&](uint16_t x, uint16_t y) -> uint8_t {
      const size_t colIndex = pageWidth - 1 - x;
      const size_t byteInCol = y / 8;
      const size_t bitInByte = 7 - (y % 8);
      const size_t byteOffset = colIndex * colBytes + byteInCol;
      const uint8_t bit1 = (plane1[byteOffset] >> bitInByte) & 1;
      const uint8_t bit2 = (plane2[byteOffset] >> bitInByte) & 1;
      return (bit1 << 1) | bit2;
    };

    for (uint16_t y = 0; y < pageHeight; y++) {
      for (uint16_t x = 0; x < pageWidth; x++) {
        if (getPixelValue(x, y) >= 1) {
          renderer.drawPixel(x, y, true);
        }
      }
    }

    if (pagesUntilFullRefresh <= 1) {
      // Periodic ghost cleanup: scrub via the normal path, then run the
      // settle flavor of the grayscale base pass (DTM planes are equal after
      // the display sync, so only the gentle reinforcement cells fire).
      // Combined-base panels (Paper Mono) instead defer the base so the gray
      // planes below join it in one waveform.
      if (renderer.grayscaleCapabilities().base == HalDisplay::GrayscaleBase::Combined) {
        renderer.displayGrayscaleBase(HalDisplay::HALF_REFRESH);
      } else {
        renderer.displayBuffer(HalDisplay::HALF_REFRESH);
        renderer.preconditionGrayscale();
      }
      pagesUntilFullRefresh = SETTINGS.getRefreshFrequency();
    } else {
      renderer.displayGrayscaleBase(HalDisplay::FAST_REFRESH);
      pagesUntilFullRefresh--;
    }

    renderer.clearScreen(0x00);
    for (uint16_t y = 0; y < pageHeight; y++) {
      for (uint16_t x = 0; x < pageWidth; x++) {
        if (getPixelValue(x, y) == 1) {
          renderer.drawPixel(x, y, false);
        }
      }
    }
    renderer.copyGrayscaleLsbBuffers();

    renderer.clearScreen(0x00);
    for (uint16_t y = 0; y < pageHeight; y++) {
      for (uint16_t x = 0; x < pageWidth; x++) {
        const uint8_t pv = getPixelValue(x, y);
        if (pv == 1 || pv == 2) {
          renderer.drawPixel(x, y, false);
        }
      }
    }
    renderer.copyGrayscaleMsbBuffers();

    renderer.displayGrayBuffer();

    renderer.clearScreen();
    for (uint16_t y = 0; y < pageHeight; y++) {
      for (uint16_t x = 0; x < pageWidth; x++) {
        if (getPixelValue(x, y) >= 1) {
          renderer.drawPixel(x, y, true);
        }
      }
    }

    renderer.cleanupGrayscaleWithFrameBuffer();

    free(pageBuffer);

    LOG_DBG("XTR", "Rendered page %lu/%lu (2-bit grayscale)", currentPage + 1, xtc->getPageCount());
    markPageRendered();
    return;
  } else {
    const size_t srcRowBytes = (pageWidth + 7) / 8;

    for (uint16_t srcY = 0; srcY < maxSrcY; srcY++) {
      const size_t srcRowStart = srcY * srcRowBytes;

      for (uint16_t srcX = 0; srcX < pageWidth; srcX++) {
        const size_t srcByte = srcRowStart + srcX / 8;
        const size_t srcBit = 7 - (srcX % 8);
        const bool isBlack = !((pageBuffer[srcByte] >> srcBit) & 1);

        if (isBlack) {
          renderer.drawPixel(srcX, srcY, true);
        }
      }
    }
  }

  free(pageBuffer);

  if (SETTINGS.statusBarSpec().xtcMode == CrossPointSettings::XTC_STATUS_BAR_MODE::XTC_STATUS_BAR_TOP) {
    renderStatusBarOverlay(renderer, StatusBarOverlayPosition::Top);
  } else {
    renderStatusBarOverlay(renderer, StatusBarOverlayPosition::Bottom);
  }

  ReaderUtils::displayWithRefreshCycle(renderer, pagesUntilFullRefresh);

  LOG_DBG("XTR", "Rendered page %lu/%lu (%u-bit)", currentPage + 1, xtc->getPageCount(), bitDepth);
  markPageRendered();
}

bool XtcReaderActivity::pageTurn(bool isForward) {
  if (!xtc) return false;
  if (isForward) {
    if (currentPage < xtc->getPageCount()) {
      currentPage++;
      return true;
    }
  } else {
    if (currentPage > 0) {
      currentPage--;
      return true;
    }
  }
  return false;
}

bool XtcReaderActivity::skipPages(int amount) {
  if (!xtc) return false;
  int newPage = static_cast<int>(currentPage) + amount;
  if (newPage < 0) newPage = 0;
  if (newPage > static_cast<int>(xtc->getPageCount())) newPage = static_cast<int>(xtc->getPageCount());
  if (newPage != static_cast<int>(currentPage)) {
    currentPage = static_cast<uint32_t>(newPage);
    return true;
  }
  return false;
}

bool XtcReaderActivity::isAtEndOfBook() const { return xtc && currentPage >= xtc->getPageCount(); }

void XtcReaderActivity::onReturnFromEndOfBook() {
  if (xtc && xtc->getPageCount() > 0) {
    currentPage = xtc->getPageCount() - 1;
  } else {
    currentPage = 0;
  }
}

void XtcReaderActivity::saveProgress() const {
  if (!xtc) return;
  uint8_t data[4];
  data[0] = currentPage & 0xFF;
  data[1] = (currentPage >> 8) & 0xFF;
  data[2] = (currentPage >> 16) & 0xFF;
  data[3] = (currentPage >> 24) & 0xFF;
  if (!ProgressFile::writeAtomic(xtc->getCachePath(), data, sizeof(data))) {
    LOG_ERR("XTC", "Failed to save progress: page %lu", currentPage);
  }
}

void XtcReaderActivity::loadProgress() {
  if (!xtc) return;
  HalFile f;
  if (Storage.openFileForRead("XTC", xtc->getCachePath() + "/progress.bin", f)) {
    uint8_t data[4];
    if (f.read(data, 4) == 4) {
      currentPage = data[0] | (data[1] << 8) | (data[2] << 16) | (data[3] << 24);
      if (currentPage >= xtc->getPageCount() && xtc->getPageCount() > 0) {
        currentPage = xtc->getPageCount() - 1;
      }
      LOG_DBG("XTC", "Loaded progress: page %lu/%lu", currentPage + 1, xtc->getPageCount());
    }
  }
}

ScreenshotInfo XtcReaderActivity::getScreenshotInfo() const {
  ScreenshotInfo info;
  info.readerType = ScreenshotInfo::ReaderType::Xtc;
  if (xtc) {
    const std::string t = xtc->getTitle();
    snprintf(info.title, sizeof(info.title), "%s", t.c_str());
    const uint32_t pageCount = xtc->getPageCount();
    info.totalPages = pageCount;
    uint32_t clampedPage = (pageCount > 0 && currentPage >= pageCount) ? pageCount - 1 : currentPage;
    info.progressPercent = pageCount > 0 ? xtc->calculateProgress(clampedPage) : 0;
    // XTC progress already counts the visible page as read.
    info.endProgressPercent = info.progressPercent;
    info.currentPage = static_cast<int>(clampedPage) + 1;
  } else {
    info.currentPage = currentPage + 1;
  }
  return info;
}
