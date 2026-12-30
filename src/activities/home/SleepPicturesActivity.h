#pragma once
// Local addition: Home > Sleep pictures. Chooses which covers, saved pages and ebook covers the sleep screen picks from.

#include <string>
#include <vector>

#include "activities/UiListActivity.h"
#include "util/SleepPictureStore.h"
#include "util/SleepPictures.h"

class SleepPicturesActivity final : public UiListActivity {
 public:
  SleepPicturesActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("SleepPictures", renderer, mappedInput, true) {}
  void onEnter() override;
  void loop() override;
  // Otherwise the X4 slows down to 10 MHz after 3 seconds, and reading the card would take minutes.
  bool skipLoopDelay() override { return check == Check::Reading; }

 private:
  enum class Kind : uint8_t { Manga, Ebooks, Saved, Mine, Hidden };
  enum class Page : uint8_t { Main, List, Series, Count, Blocks, Pictures, Timer, SavedPage, Hidden };  // List: the series of one kind
  enum class Purpose : uint8_t { Choose, From, To };  // what picking a cover is for
  enum class Row : uint8_t { All, None, Latest, First, Range, Choose };
  struct Level {
    Page page;
    int selected;
    size_t begin, end;
  };

  int listCount() const override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onRowLongPress(int index) override;
  bool handleButtons() override;
  void onBackButton() override;
  const char* headerTitle() const override { return title.c_str(); }
  void drawFooter() override;

  void row(int index, freeink::ui::ListItem& item);
  void open(Page page, int selected = 0);
  void openPictures(size_t begin, size_t end);
  void describePage();
  void changed();
  void pickCover(size_t picture);
  void look(size_t picture);
  void confirmEverything(bool on);
  void toggleAll(Kind which);
  void removeSavedPage();
  size_t blockCount() const;

  sleeppics::All all;
  static sleeppics::Pool& poolOf(sleeppics::All& all, const Kind kind) {
    return kind == Kind::Ebooks ? all.ebooks : kind == Kind::Mine ? all.mine : kind == Kind::Hidden ? all.hidden : all.manga;
  }
  sleeppics::Pool& pool() { return poolOf(all, kind); }
  // The list of last time is shown at once; the card is read again meanwhile.
  enum class Check : uint8_t { Reading, Changed, Done };
  void useNewList();
  SleepPictureScan scan;
  Check check = Check::Done;
  bool upToDate = false;  // nothing was sent to the card since the last visit
  Kind kind = Kind::Manga;
  static sleeppics::Only onlyOf(const Kind kind) { return static_cast<sleeppics::Only>(static_cast<int>(kind) + 1); }
  // The "Only ..." switch above a list; Hidden files has it on its own page.
  int onlyRow() const { return kind != Kind::Hidden && (!listed.empty() || all.only == onlyOf(kind)) ? 1 : 0; }
  std::vector<size_t> listed;  // the groups on the List page
  size_t savedPage = 0;        // the picture on the SavedPage page
  std::string unused;  // why the choices have no effect, if so
  Page page = Page::Main;
  std::vector<Level> back;
  size_t group = 0;
  size_t begin = 0, end = 0;  // pictures shown on the Blocks and Pictures pages
  Purpose purpose = Purpose::Choose;
  size_t from = 0;
  sleeppics::Rule countRule = sleeppics::Rule::Last;
  std::vector<uint32_t> counts;
  std::vector<Row> seriesRows;
  std::string title, hint;
  std::string rowLabel, rowSubtitle;  // the row being drawn
};
