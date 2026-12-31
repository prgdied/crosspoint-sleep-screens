#include "XtcReaderMenuActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <utility>

#include "MappedInputManager.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

XtcReaderMenuActivity::XtcReaderMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string title,
                                             const Page& page)
    : UiListActivity("XtcReaderMenu", renderer, mappedInput), title(std::move(title)) {
  progress = std::string(tr(STR_BOOK_PREFIX)) + std::to_string(page.number) + "/" + std::to_string(page.count);
  if (page.count > 0) progress += "  (" + std::to_string(page.number * 100 / page.count) + "%)";
  if (page.hasChapters) add(Action::Chapters, tr(STR_SELECT_CHAPTER));
  if (page.isPage) add(Action::ToggleBookmark, page.bookmarked ? "Remove bookmark" : "Add bookmark");
  if (page.hasBookmarks) add(Action::Bookmarks, tr(STR_BOOKMARKS));
  if (page.isPage) {
    const bool saved = page.sleepSaved || page.sleepSavedLight;
    if (saved) add(Action::RemoveSleepScreen, "Remove sleep screen");
    if (!page.sleepSaved) add(Action::SleepScreen, saved ? "Change to normal sleep screen" : "Create sleep screen");
    if (!page.sleepSavedLight) {
      add(Action::SleepScreenLight, saved ? "Change to lighter sleep screen" : "Create lighter sleep screen");
    }
  }
  add(Action::ViewSleepScreens, tr(STR_VIEW_SLEEP_SCREENS));
  if (page.isPage) add(Action::Screenshot, tr(STR_SCREENSHOT_BUTTON));
  add(Action::Percent, tr(STR_GO_TO_PERCENT));
  add(Action::Home, tr(STR_GO_HOME_BUTTON));
}

void XtcReaderMenuActivity::add(const Action action, const char* label) {
  rows[rowCount].label = label;
  rows[rowCount].actionValue = static_cast<int16_t>(rowCount);
  actions[rowCount++] = action;
}

void XtcReaderMenuActivity::cancel() {
  ActivityResult result;
  result.isCancelled = true;
  setResult(std::move(result));
  finish();
}

bool XtcReaderMenuActivity::handleHomeGesture() {
  cancel();
  return true;
}

void XtcReaderMenuActivity::activateIndex(const int index) {
  if (index < 0 || index >= rowCount) return;
  app.clearTapFlash();
  nav.selected = index;
  setResult(MenuResult{static_cast<int>(actions[index]), 0, 0});
  finish();
}

bool XtcReaderMenuActivity::handleButtons() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    cancel();
    return true;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    activateIndex(nav.selected);
    return true;
  }
  return false;
}

void XtcReaderMenuActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  const fui::Rect band = screen.takeTop(static_cast<int16_t>(metrics.tabBarHeight));
  const int16_t pad = screen.theme().headerSidePadding;
  screen.target().text(band.inset(fui::Insets{0, pad, 0, pad}), progress.c_str(), screen.theme().smallText);
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  fui::ListProps props;
  props.items = rows;
  props.count = static_cast<uint16_t>(rowCount);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  syncListViewport(screen, props);
  screen.list(props);
}
