#pragma once
// Local addition: Home > Sleep pictures. Chooses which covers, custom covers and ebook covers the sleep screen picks from.

#include <string>
#include <utility>
#include <vector>

#include "activities/UiListActivity.h"
#include "util/SleepPictureStore.h"
#include "util/SleepPictures.h"

class SleepPicturesActivity final : public UiListActivity {
 public:
  SleepPicturesActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("SleepPictures", renderer, mappedInput, true) {}
  // From a reader's menu: only the pictures of one series, to look at. book, title: an ebook, for its cover.
  SleepPicturesActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string series, std::string book = "",
                        std::string title = "")
      : UiListActivity("SleepPictures", renderer, mappedInput, true),
        onlySeries(std::move(series)),
        book(std::move(book)),
        shelfTitle(std::move(title)) {}
  void onEnter() override;
  void loop() override;
  // Otherwise the X4 slows down to 10 MHz after 3 seconds, and reading the card would take minutes.
  bool skipLoopDelay() override { return check == Check::Reading; }

 private:
  enum class Kind : uint8_t { Manga, Ebooks, Saved, Mine, Hidden };
  enum class Page : uint8_t { Main, List, Series, Count, Blocks, Pictures, Timer, SavedPage, Hidden, Browse, Sections };  // List: the series of one kind. Browse: all series, to look at. Sections: the kinds of pictures of one
  enum class Purpose : uint8_t { Choose, From, To, See };  // what picking a cover is for
  enum class Row : uint8_t { All, None, Latest, First, Range, Choose, Custom, AllCustom, Cover, See };  // Cover, See: of a single ebook
  struct Level {
    Page page;
    int selected;
    size_t begin, end;
    Kind kind;
    size_t group;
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
  void openPictures(size_t begin, size_t end) { openPictures(begin, end, kind, group); }
  void openPictures(size_t begin, size_t end, Kind kind, size_t group);
  int customGroupOf(size_t ebook) const;
  void describePage();
  void changed();
  void pickCover(size_t picture);
  // Shows a picture; the arrow buttons go on to the others from "first" up to "last".
  void openShelf(size_t shelf);
  void addSections(Kind kind, size_t group);
  void openSection(size_t section);
  void lookInList(size_t row);
  void look(size_t picture, size_t first, size_t last);
  std::string picturePath(size_t picture);  // makes an ebook's cover if needed; "" if there is none
  void toggleFixed();
  void confirmEverything(bool on);
  void toggleAll(Kind which);
  void removeSavedPage();
  // Custom covers: what was made or added for a series ("saved" in the code), from the list of all of them or the page of a series.
  bool customOpen() { return purpose == Purpose::Choose && &pool() == &all.manga && begin < end && begin >= pool().groups[group].saved; }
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
  struct Shelf {
    Kind kind;
    size_t group;
    int more;  // an ebook's other pictures: a group in "manga" (all folders are there), or -1
  };
  std::vector<Shelf> shelves;  // the series on the Browse page
  struct Section {
    const char* label;
    Kind kind;
    size_t group, begin, end;
  };
  std::vector<Section> sections;  // of the series that is open
  std::string onlySeries, book;   // set when opened from a reader
  std::string shelfTitle;
  const char* sectionLabel = "";
  std::vector<int> mainRows;   // the rows of the first page
  bool fixedRow = false;       // /sleep.bmp was there when the menu was opened, so there is a switch for it
  bool fixedOn = false;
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
  int customGroup = -1;  // on the Series page: the group in "manga" with its custom covers, or -1
  std::string title, hint;
  std::string rowLabel, rowSubtitle;  // the row being drawn
};
