#pragma once
// Local addition: the reader menu for .xtc/.xtch books.

#include <string>

#include "activities/UiListActivity.h"

class XtcReaderMenuActivity final : public UiListActivity {
 public:
  enum class Action : int {
    Chapters,
    ToggleBookmark,
    Bookmarks,
    SleepScreen,
    SleepScreenLight,
    RemoveSleepScreen,
    ViewSleepScreens,
    Screenshot,
    Percent,
    Home
  };
  // What the menu offers depends on the page it opens on.
  struct Page {
    int number;  // 1-based
    int count;
    bool isPage;  // false on the end-of-book screen
    bool hasChapters;
    bool bookmarked;
    bool hasBookmarks;
    bool sleepSaved;
    bool sleepSavedLight;
  };

  XtcReaderMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string title, const Page& page);

 private:
  static constexpr int MAX_ROWS = 9;
  std::string title;
  std::string progress;
  freeink::ui::ListItem rows[MAX_ROWS]{};
  Action actions[MAX_ROWS]{};
  int rowCount = 0;

  void add(Action action, const char* label);
  void cancel();
  int listCount() const override { return rowCount; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  bool handleButtons() override;
  bool handleHomeGesture() override;
  const char* headerTitle() const override { return title.c_str(); }
};
