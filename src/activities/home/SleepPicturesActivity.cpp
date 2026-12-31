#include "SleepPicturesActivity.h"

#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <LibraryIndexFile.h>
#include <Memory.h>

#include <algorithm>
#include <utility>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "activities/util/BmpViewerActivity.h"
#include "activities/util/ConfirmationActivity.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "util/BookCacheUtils.h"
#include "util/MangaPage.h"
#include "util/SleepPictureStore.h"

namespace fui = freeink::ui;
using sleeppics::Rule;

namespace {
constexpr unsigned long HOLD_MS = 700;
// The first page: the four kinds with a switch each, then these.
constexpr int HIDDEN_ROW = 8, TIMER_ROW = 9, ALL_ON_ROW = 10, ALL_OFF_ROW = 11, BROWSE_ROW = 12, FIXED_ROW = 13;
// "Set sleep cover" in the file browser puts a picture here, and then no other picture is ever shown.
constexpr char FIXED_PICTURE[] = "/sleep.bmp";
constexpr char FIXED_PICTURE_OFF[] = "/sleep-off.bmp";  // where the switch keeps it while it is off
constexpr int HIDDEN_CHOOSE_ROW = 3;  // on the Hidden page, after Off, On and Only
constexpr size_t BLOCK = 25;           // covers per row on the Blocks page
constexpr size_t BLOCKS_FROM = 60;     // more covers than this are shown in blocks first
}  // namespace

void SleepPicturesActivity::onEnter() {
  // The render task must not draw before the pictures are read, and reading needs the card to itself.
  RenderLock lock(*this);
  UiListActivity::onEnter();
  GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
  if (!onlySeries.empty()) {
    loadSeriesPictures(all, onlySeries, book, shelfTitle);
    if (shelfTitle.empty()) shelfTitle = onlySeries;
    purpose = Purpose::See;
    for (size_t g = 0; g < all.ebooks.groups.size(); ++g) addSections(Kind::Ebooks, g);
    for (size_t g = 0; g < all.manga.groups.size(); ++g) addSections(Kind::Manga, g);
    page = Page::Sections;
    if (sections.size() == 1) {
      const Section& only = sections[0];
      kind = only.kind;
      group = only.group;
      begin = only.begin;
      end = only.end;
      sectionLabel = only.label;
      page = end - begin > BLOCKS_FROM ? Page::Blocks : Page::Pictures;
    }
    describePage();
    return;
  }
  bool listed = !library::isLibraryIndexDirty();
  if (listed) {
    auto index = makeUniqueNoThrow<library::LibraryIndexFile>();
    listed = index && index->open(library::libraryIndexPath());
  }
  if (!listed) {
    library::BuildStats stats;
    library::buildLibraryIndex("/", stats, SETTINGS.libraryUseMetadata != 0);
  }
  upToDate = haveSleepQueue();
  if (loadSleepPicturesFromList(all)) {
    scan.start();
    check = Check::Reading;
  } else {
    loadSleepPictures(all);
  }
  if (SETTINGS.sleepScreen != CrossPointSettings::SLEEP_SCREEN_MODE::CUSTOM &&
      SETTINGS.sleepScreen != CrossPointSettings::SLEEP_SCREEN_MODE::COVER_CUSTOM) {
    unused = "Not in use: Settings > Sleep Screen is not Custom";
  }
  fixedRow = fixedOn = Storage.exists(FIXED_PICTURE);
  describePage();
}

void SleepPicturesActivity::loop() {
  UiListActivity::loop();
  if (check == Check::Done) return;
  RenderLock lock(RenderLock::Mode::Try);  // drawing goes first
  if (!lock.ownsLock()) return;
  if (check == Check::Reading && scan.step(25)) check = scan.save() ? Check::Changed : Check::Done;
  if (check == Check::Changed && page == Page::Main) {  // the other pages point into the lists
    useNewList();
    describePage();
    requestUpdate();
  }
  lock.unlock();
  if (check == Check::Reading) delay(1);  // let the screen have its turn
}

void SleepPicturesActivity::useNewList() {
  useSleepPictureList(all, scan.list);
  scan.list = {};
  check = Check::Done;
}

size_t SleepPicturesActivity::blockCount() const { return (end - begin + BLOCK - 1) / BLOCK; }

int SleepPicturesActivity::listCount() const {
  switch (page) {
    case Page::Main: return static_cast<int>(mainRows.size());
    case Page::Browse: return static_cast<int>(shelves.size());
    case Page::Sections: return static_cast<int>(sections.size());
    case Page::SavedPage: return 2;
    case Page::Hidden: return all.hidden.pictures.empty() ? HIDDEN_CHOOSE_ROW : HIDDEN_CHOOSE_ROW + 1;
    case Page::Timer: return static_cast<int>(SLEEP_ROTATE_COUNT);
    case Page::List: return static_cast<int>(listed.size()) + onlyRow();
    case Page::Series: return static_cast<int>(seriesRows.size());
    case Page::Count: return static_cast<int>(counts.size());
    case Page::Blocks: return static_cast<int>(blockCount());
    case Page::Pictures: return static_cast<int>(end - begin);
  }
  return 0;
}

// Title, hint line and rows of the current page. Call with the render lock held.
void SleepPicturesActivity::describePage() {
  const char* const pick = purpose == Purpose::From ? "Select the first one" : "Select the last one";
  hint.clear();
  if (purpose == Purpose::See) {
    title = shelfTitle;
  } else if (page != Page::Main && page != Page::List && page != Page::Timer && page != Page::Hidden) {
    title = pool().groups[group].name;
  }
  switch (page) {
    case Page::Main: {
      title = "Sleep pictures";
      mainRows.clear();
      if (fixedRow) mainRows.push_back(FIXED_ROW);
      for (int row = 0; row < HIDDEN_ROW; ++row) mainRows.push_back(row);
      // Hidden files has a row only while Settings > Show Hidden Files is on. What is chosen there counts either way.
      if (SETTINGS.showHiddenFiles) mainRows.push_back(HIDDEN_ROW);
      mainRows.insert(mainRows.end(), {TIMER_ROW, ALL_ON_ROW, ALL_OFF_ROW});
      mainRows.insert(mainRows.begin() + (fixedRow ? 1 : 0), BROWSE_ROW);
      const size_t on = all.picturesOn();
      const bool only = all.only != sleeppics::Only::Nothing && (SETTINGS.showHiddenFiles || all.only != sleeppics::Only::Hidden);
      hint = !unused.empty() ? unused : fixedOn ? std::string("Not in use: one picture is always shown") : (only ? std::string("Only ") + sleeppics::ONLY_LABELS[static_cast<size_t>(all.only)] + ": " : "") + std::to_string(on) + (on == 1 ? " picture" : " pictures") + (only ? "" : " in the mix");
      break;
    }
    case Page::Browse:
      title = "Look at pictures";
      shelves.clear();
      for (size_t g = 0; g < all.manga.groups.size(); ++g) shelves.push_back({Kind::Manga, g, -1});
      for (size_t g = 0; g < all.ebooks.groups.size(); ++g) {
        shelves.push_back({Kind::Ebooks, g, customGroupOf(g)});
      }
      // Those need no row of their own.
      shelves.erase(std::remove_if(shelves.begin(), shelves.end(),
                                   [this](const Shelf& s) {
                                     if (s.kind != Kind::Manga || all.manga.groups[s.group].saved > all.manga.groups[s.group].begin) return false;
                                     return std::any_of(shelves.begin(), shelves.end(), [&s](const Shelf& o) { return o.more == static_cast<int>(s.group); });
                                   }),
                    shelves.end());
      for (const Kind k : {Kind::Mine, Kind::Hidden}) {
        if (k == Kind::Hidden && !SETTINGS.showHiddenFiles) continue;
        for (size_t g = 0; g < poolOf(all, k).groups.size(); ++g) shelves.push_back({k, g, -1});
      }
      hint = shelves.empty() ? "Nothing here yet" : "Every series that has pictures";
      break;
    case Page::Sections:
      hint = sections.empty() ? "No sleep screens yet" : "What do you want to see?";
      break;
    case Page::Hidden:
      title = "Hidden files";
      hint = all.hidden.pictures.empty() ? "None yet: names starting with a dot, in /sleep" : "Names starting with a dot, and /.sleep";
      break;
    case Page::Timer:
      title = "Change while asleep";
      hint = "Under 5 minutes uses a lot of battery";
      break;
    case Page::List:
      title = kind == Kind::Ebooks ? "Ebooks" : kind == Kind::Saved ? "Custom covers" : kind == Kind::Mine ? "My pictures" : kind == Kind::Hidden ? "Hidden files" : "Manga";
      listed.clear();
      for (size_t g = 0; g < pool().groups.size(); ++g) {
        const auto& series = pool().groups[g];
        if (kind == Kind::Saved ? series.end > series.saved : series.saved > series.begin) listed.push_back(g);
      }
      if (listed.empty()) {
        hint = kind == Kind::Saved ? "Put them in /sleep/<series>" : kind == Kind::Mine ? "Put them in /sleep/My pictures" : "Nothing here yet";
      } else if (kind == Kind::Saved) {
        hint = all.manga.choices.customOff ? "Off: All custom covers, one page back" : "Hold Select: whole series on/off";
      } else {
        hint = kind == Kind::Mine ? "Hold Select to see it" : "Hold Select for more choices";
      }
      break;
    case Page::SavedPage:
      title = pool().label(savedPage);
      hint = pool().groups[group].name;
      break;
    case Page::Series: {
      const auto& g = pool().groups[group];
      hint = pool().describe(group);
      seriesRows.clear();
      const bool one = kind == Kind::Ebooks && g.end - g.begin == 1;
      if (one) title = pool().groupLabel(group);
      if (g.saved > g.begin) {
        seriesRows = {Row::All, Row::None, Row::Latest, Row::First, Row::Range, Row::Choose};
        if (!pool().numbered(group)) seriesRows = {Row::All, Row::None, Row::Choose};
      }
      if (one) seriesRows = {Row::Cover, Row::See};
      customGroup = kind == Kind::Manga ? static_cast<int>(group) : kind == Kind::Ebooks ? customGroupOf(group) : -1;
      if (kind != Kind::Hidden) {
        seriesRows.push_back(Row::Custom);
        if (customGroup >= 0 && all.manga.groups[customGroup].end > all.manga.groups[customGroup].saved) seriesRows.push_back(Row::AllCustom);
      }
      break;
    }
    case Page::Count: hint = countRule == Rule::Last ? "How many of the latest?" : "How many from the start?"; break;
    case Page::Blocks: hint = purpose == Purpose::See ? sectionLabel : purpose == Purpose::Choose ? "Hold Select: whole block on/off" : pick; break;
    case Page::Pictures: hint = purpose == Purpose::See ? sectionLabel : purpose != Purpose::Choose ? pick : customOpen() ? all.manga.choices.customOff ? "All custom covers are off now" : "Hold Select to see or remove it" : "Hold Select to see it"; break;
  }
}

void SleepPicturesActivity::open(const Page next, const int selected) {
  RenderLock lock(*this);
  app.clearTapFlash();
  back.push_back({page, nav.selected.load(), begin, end, kind, group});
  page = next;
  nav.reset(selected);
  describePage();
  requestUpdate();
}

// What was added for an ebook is in the folder named after it. That group in "manga", or -1.
int SleepPicturesActivity::customGroupOf(const size_t ebook) const {
  const std::string folder = mangapage::bookSeries(all.ebooks.name(all.ebooks.pictures[all.ebooks.groups[ebook].begin]));
  for (size_t m = 0; m < all.manga.groups.size(); ++m) {
    if (strcasecmp(all.manga.groups[m].name.c_str(), folder.c_str()) == 0) return static_cast<int>(m);
  }
  return -1;
}

void SleepPicturesActivity::openPictures(const size_t from, const size_t to, const Kind which, const size_t series) {
  {
    RenderLock lock(*this);
    back.push_back({page, nav.selected.load(), begin, end, kind, group});
    begin = from;
    end = to;
    kind = which;
    group = series;
    page = page != Page::Blocks && to - from > BLOCKS_FROM ? Page::Blocks : Page::Pictures;
    app.clearTapFlash();
    nav.reset(0);
    describePage();
  }
  requestUpdate();
}

void SleepPicturesActivity::onBackButton() {
  if (back.empty()) {
    if (!onlySeries.empty()) return finish();
    if (check == Check::Changed) {
      RenderLock lock(*this);
      useNewList();
    }
    if (check == Check::Done || upToDate) {
      fillSleepQueue(all);
    } else {
      forgetSleepQueue();  // left before all of the card was read: it is read when the X4 falls asleep
    }
    activityManager.goHome();
    return;
  }
  RenderLock lock(*this);
  app.clearTapFlash();
  const Level level = back.back();
  back.pop_back();
  page = level.page;
  begin = level.begin;
  end = level.end;
  kind = level.kind;
  group = level.group;
  if (page == Page::Series || page == Page::Main) purpose = Purpose::Choose;
  nav.reset(level.selected);
  describePage();
  requestUpdate();
}

// After a choice: keep it even if the X4 goes to sleep right now. Call with the render lock held.
void SleepPicturesActivity::changed() {
  saveSleepPictures(all);
  describePage();
  requestUpdate();
}

void SleepPicturesActivity::confirmEverything(const bool on) {
  auto ask = makeUniqueNoThrow<ConfirmationActivity>(
      renderer, mappedInput, on ? "Turn everything on?" : "Turn everything off?",
      on ? !SETTINGS.showHiddenFiles ? "This forgets what you chose before."
                                     : "This forgets what you chose before. Hidden files stay as they are."
         : "This forgets what you chose before. With nothing on, the X4 shows its logo.");
  if (!ask) return;
  startActivityForResult(std::move(ask), [this, on](const ActivityResult& result) {
    if (result.isCancelled) return;
    RenderLock lock(*this);
    all.manga.setEverything(on);
    all.ebooks.setEverything(on);
    all.mine.setEverything(on);
    if (!on) all.hiddenMode = sleeppics::HiddenMode::Off;
    all.only = sleeppics::Only::Nothing;
    changed();
  });
}

// All on if something was off, otherwise all off. Asks first when that would forget a choice.
void SleepPicturesActivity::toggleAll(const Kind which) {
  if (which == Kind::Saved) {  // a switch above the choices per series: those are kept
    RenderLock lock(*this);
    all.manga.choices.customOff = !all.manga.choices.customOff;
    if (all.manga.choices.customOff && all.only == sleeppics::Only::Saved) all.only = sleeppics::Only::Nothing;
    return changed();
  }
  const auto& chosen = poolOf(all, which);
  const size_t count = chosen.count(false), now = chosen.kindOn(false);
  if (count == 0) return;
  const bool on = now < count;
  const auto apply = [this, which, on] {
    RenderLock lock(*this);
    poolOf(all, which).setKind(false, on);
    changed();
  };
  if (now == 0 || now == count) return apply();
  const char* const question = which == Kind::Ebooks ? "Turn on all ebooks?" : which == Kind::Mine ? "Turn on all your pictures?" : "Turn on all manga?";
  auto ask = makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, question, "This forgets which ones you chose before.");
  if (!ask) return;
  startActivityForResult(std::move(ask), [apply](const ActivityResult& result) {
    if (!result.isCancelled) apply();
  });
}

// Deletes the page that is open on the SavedPage page from the card.
void SleepPicturesActivity::removeSavedPage() {
  auto ask = makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, "Remove this picture?",
                                                     pool().groups[group].name + ", " + pool().label(savedPage));
  if (!ask) return;
  startActivityForResult(std::move(ask), [this](const ActivityResult& result) {
    if (result.isCancelled) return;
    const std::string path = sleepPicturePath(pool(), pool().pictures[savedPage]);
    const Kind was = kind;  // going back may lead to the page of an ebook, which is about another group
    const size_t series = group;
    while (page != Page::List && page != Page::Series && !back.empty()) onBackButton();
    size_t from = 0, to = 0;
    {
      RenderLock lock(*this);
      if (Storage.exists(path.c_str()) && !Storage.remove(path.c_str())) {
        hint = "Could not remove it";
        requestUpdate();
        return;
      }
      const std::string name = all.manga.groups[series].name;
      all.manga.erase(savedPage);
      scan.start();
      check = Check::Reading;
      if (series < all.manga.groups.size() && all.manga.groups[series].name == name) {
        from = all.manga.groups[series].saved;
        to = all.manga.groups[series].end;
      }
      if (from == to) {
        Storage.rmdir(path.substr(0, path.rfind('/')).c_str());  // only works when it is empty
        nav.reset(0);
      }
      changed();
    }
    if (to > from) openPictures(from, to, was, series);
  });
}

void SleepPicturesActivity::addSections(const Kind which, const size_t g) {
  const auto& series = poolOf(all, which).groups[g];
  const auto add = [&](const char* label, const size_t from, const size_t to) {
    if (to > from) sections.push_back({label, which, g, from, to});
  };
  if (which == Kind::Manga) {
    add("Covers and chapter art", series.begin, series.saved);
    add("Added pictures", series.saved, series.made);
    add("Created sleep screens", series.made, series.end);
  } else {
    add(which == Kind::Ebooks ? "Book covers" : which == Kind::Mine ? "My pictures" : "Hidden files", series.begin, series.end);
  }
}

// A series was picked on the Browse page. With pictures of one kind only, that is opened right away.
void SleepPicturesActivity::openShelf(const size_t at) {
  {
    RenderLock lock(*this);
    const Shelf shelf = shelves[at];
    shelfTitle = poolOf(all, shelf.kind).groupLabel(shelf.group);
    sections.clear();
    addSections(shelf.kind, shelf.group);
    if (shelf.more >= 0) addSections(Kind::Manga, static_cast<size_t>(shelf.more));
  }
  if (sections.size() == 1) return openSection(0);
  open(Page::Sections);
}

void SleepPicturesActivity::openSection(const size_t at) {
  const Section section = sections[at];
  {
    RenderLock lock(*this);
    kind = section.kind;
    group = section.group;
    sectionLabel = section.label;
  }
  if (section.end - section.begin == 1) return look(section.begin, section.begin, section.end);
  openPictures(section.begin, section.end);
}

std::string SleepPicturesActivity::picturePath(const size_t picture) {
  if (pool().pictures[picture].root != sleeppics::EPUB) return sleepPicturePath(pool(), pool().pictures[picture]);
  RenderLock lock(*this);
  GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
  // The same picture the sleep screen would show, so looking at it once makes it ready.
  return sleepBookCover(pool().name(pool().pictures[picture]),
                        SETTINGS.sleepScreenCoverMode == CrossPointSettings::SLEEP_SCREEN_COVER_MODE::CROP,
                        (renderer.grayscaleCapabilities(HalDisplay::GrayscaleMode::Direct).supported() ||
                         renderer.grayscaleCapabilities(HalDisplay::GrayscaleMode::Absolute).supported()) &&
                            SETTINGS.sleepScreenCoverFilter ==
                                CrossPointSettings::SLEEP_SCREEN_COVER_FILTER::NO_FILTER);
}

void SleepPicturesActivity::look(const size_t picture, const size_t first, const size_t last) {
  // An ebook without a cover is passed over when looking through many, not when it was picked itself.
  size_t shown = picture;
  std::string path = picturePath(shown);
  while (path.empty() && purpose == Purpose::See && shown + 1 < last) path = picturePath(++shown);
  auto viewer = path.empty() ? nullptr : makeUniqueNoThrow<BmpViewerActivity>(renderer, mappedInput, path, true);
  if (!viewer) {
    RenderLock lock(*this);
    hint = "This one can't be shown";
    requestUpdate();
    return;
  }
  viewer->neighbor = [this, shown, first, last](const int step) mutable {
    for (size_t at = shown; step > 0 ? at + 1 < last : at > first;) {
      at = step > 0 ? at + 1 : at - 1;
      std::string path = picturePath(at);
      if (path.empty()) continue;
      shown = at;
      // Come back to the picture seen last.
      RenderLock lock(*this);
      if (page == Page::Pictures && at >= begin && at < end) nav.reset(static_cast<int>(at - begin));
      if (page == Page::SavedPage) {
        savedPage = at;
        describePage();
      }
      return path;
    }
    return std::string();
  };
  startActivityForResult(std::move(viewer), [](const ActivityResult&) {});
}

// The arrow buttons go on past the block of 25 that is open.
void SleepPicturesActivity::lookInList(const size_t row) {
  const bool block = !back.empty() && back.back().page == Page::Blocks;
  look(begin + row, block ? back.back().begin : begin, block ? back.back().end : end);
}

// The switch for the picture that hides all others. It is moved, not deleted.
void SleepPicturesActivity::toggleFixed() {
  RenderLock lock(*this);
  const char* const from = fixedOn ? FIXED_PICTURE : FIXED_PICTURE_OFF;
  const char* const to = fixedOn ? FIXED_PICTURE_OFF : FIXED_PICTURE;
  if (!Storage.replaceFile(from, to)) {
    hint = "Could not change it";
    requestUpdate();
    return;
  }
  sleepImageChanged(FIXED_PICTURE);
  fixedOn = !fixedOn;
  describePage();
  requestUpdate();
}

// A cover was selected as the start or end of a range.
void SleepPicturesActivity::pickCover(const size_t picture) {
  const bool first = purpose == Purpose::From;
  if (first) {
    from = picture;
  } else {
    RenderLock lock(*this);
    const std::string a = pool().name(pool().pictures[std::min(from, picture)]);
    const std::string b = pool().name(pool().pictures[std::max(from, picture)]);
    pool().setRule(group, Rule::Range, 0, a, b);
    saveSleepPictures(all);
  }
  while (page != Page::Series) onBackButton();
  if (first) {
    purpose = Purpose::To;
    openPictures(pool().groups[group].begin, pool().groups[group].saved);
  }
}

void SleepPicturesActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  nav.selected = index;
  const size_t at = static_cast<size_t>(index);
  switch (page) {
    case Page::Main: {
      const int row = mainRows[at];
      if (row == FIXED_ROW) return toggleFixed();
      if (row == BROWSE_ROW) {
        purpose = Purpose::See;
        return open(Page::Browse);
      }
      if (row < HIDDEN_ROW) {
        const Kind which = static_cast<Kind>(row / 2);
        if (row % 2 == 1) return toggleAll(which);
        {
          RenderLock lock(*this);
          kind = which;
        }
        return open(Page::List);
      }
      if (row == HIDDEN_ROW) return open(Page::Hidden, all.only == sleeppics::Only::Hidden ? 2 : static_cast<int>(all.hiddenMode));
      if (row == TIMER_ROW) return open(Page::Timer, std::min<int>(SETTINGS.sleepRotate, SLEEP_ROTATE_COUNT - 1));
      return confirmEverything(row == ALL_ON_ROW);
    }
    case Page::Browse:
      return openShelf(at);
    case Page::Sections:
      return openSection(at);
    case Page::Hidden: {
      if (index == HIDDEN_CHOOSE_ROW) {
        {
          RenderLock lock(*this);
          kind = Kind::Hidden;
        }
        return open(Page::List);
      }
      RenderLock lock(*this);
      if (index == 2) {
        all.only = sleeppics::Only::Hidden;
      } else {
        all.hiddenMode = static_cast<sleeppics::HiddenMode>(index);
        if (all.only == sleeppics::Only::Hidden) all.only = sleeppics::Only::Nothing;
      }
      return changed();
    }
    case Page::SavedPage:
      return index == 0 ? look(savedPage, begin, end) : removeSavedPage();
    case Page::Timer:
      SETTINGS.sleepRotate = static_cast<uint8_t>(index);
      SETTINGS.saveToFile();
      return onBackButton();
    case Page::List: {
      if (index < onlyRow()) {
        RenderLock lock(*this);
        all.only = all.only == onlyOf(kind) ? sleeppics::Only::Nothing : onlyOf(kind);
        if (all.only == sleeppics::Only::Saved) all.manga.choices.customOff = false;
        return changed();
      }
      const size_t chosen = listed[at - onlyRow()];
      const auto& g = pool().groups[chosen];
      if (kind == Kind::Saved || (kind == Kind::Mine && g.end - g.begin > 1)) {
        group = chosen;
        purpose = Purpose::Choose;
        return kind == Kind::Saved ? openPictures(g.saved, g.end) : openPictures(g.begin, g.end);
      }
      RenderLock lock(*this);
      pool().toggleSeries(chosen);
      return changed();
    }
    case Page::Series: {
      const auto& g = pool().groups[group];
      switch (seriesRows[at]) {
        case Row::Latest:
        case Row::First: {
          countRule = seriesRows[at] == Row::Latest ? Rule::Last : Rule::First;
          counts.clear();
          for (const uint32_t n : {1, 2, 3, 5, 10, 15, 20, 30, 40, 50, 75, 100, 150, 200, 300, 400, 500, 750, 1000}) {
            if (n < g.saved - g.begin) counts.push_back(n);
          }
          if (counts.empty()) counts.push_back(1);
          const auto* s = pool().choices.find(g.name);
          const auto now = s && s->rule == countRule ? std::find(counts.begin(), counts.end(), s->count) : counts.end();
          return open(Page::Count, now == counts.end() ? 0 : static_cast<int>(now - counts.begin()));
        }
        case Row::Range:
          purpose = Purpose::From;
          return openPictures(g.begin, g.saved);
        case Row::Choose:
          purpose = Purpose::Choose;
          return openPictures(g.begin, g.saved);
        case Row::Cover: {
          RenderLock lock(*this);
          pool().toggleSeries(group);
          return changed();
        }
        case Row::See:
          return look(g.begin, g.begin, g.end);
        case Row::Custom:
          if (at + 1 == seriesRows.size()) {  // no "All custom covers" below it: there are none
            RenderLock lock(*this);
            hint = "Put them in /sleep/" + (kind == Kind::Ebooks ? mangapage::bookSeries(pool().name(pool().pictures[g.begin])) : g.name);
            return requestUpdate();
          }
          purpose = Purpose::Choose;
          return openPictures(all.manga.groups[customGroup].saved, all.manga.groups[customGroup].end,
                              kind == Kind::Manga ? Kind::Manga : Kind::Saved, static_cast<size_t>(customGroup));
        case Row::AllCustom: {
          RenderLock lock(*this);
          const auto& c = all.manga.groups[customGroup];
          all.manga.setSaved(customGroup, all.manga.countOn(c.saved, c.end) < c.end - c.saved);
          return changed();
        }
        case Row::All:
        case Row::None: {
          RenderLock lock(*this);
          pool().setRule(group, seriesRows[at] == Row::All ? Rule::All : Rule::None);
          return changed();
        }
      }
      return;
    }
    case Page::Count: {
      {
        RenderLock lock(*this);
        pool().setRule(group, countRule, counts[at]);
        saveSleepPictures(all);
      }
      return onBackButton();
    }
    case Page::Blocks:
      return openPictures(begin + at * BLOCK, std::min(end, begin + (at + 1) * BLOCK));
    case Page::Pictures: {
      if (purpose == Purpose::See) return lookInList(at);
      if (purpose != Purpose::Choose) return pickCover(begin + at);
      RenderLock lock(*this);
      pool().setPicture(begin + at, !pool().pictures[begin + at].on);
      return changed();
    }
  }
}

void SleepPicturesActivity::onRowLongPress(const int index) {
  if (index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  nav.selected = index;
  const size_t at = static_cast<size_t>(index);
  switch (page) {
    case Page::List: {
      if (index < onlyRow()) return activateIndex(index);
      group = listed[at - onlyRow()];
      const auto& g = pool().groups[group];
      if (kind == Kind::Manga || kind == Kind::Ebooks || kind == Kind::Hidden) return open(Page::Series);
      if (kind == Kind::Mine && g.end - g.begin == 1) return look(g.begin, g.begin, g.end);
      RenderLock lock(*this);
      if (kind == Kind::Saved) {
        pool().setSaved(group, pool().countOn(g.saved, g.end) == 0);
      } else {
        pool().toggleSeries(group);
      }
      return changed();
    }
    case Page::Blocks: {
      if (purpose != Purpose::Choose) return activateIndex(index);
      RenderLock lock(*this);
      const size_t a = begin + at * BLOCK, b = std::min(end, a + BLOCK);
      const bool on = pool().countOn(a, b) < b - a;
      for (size_t i = a; i < b; ++i) pool().setPicture(i, on);
      return changed();
    }
    case Page::Pictures:
      if (!customOpen()) return lookInList(at);
      savedPage = begin + at;
      return open(Page::SavedPage);
    default: return activateIndex(index);
  }
}

bool SleepPicturesActivity::handleButtons() {
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Confirm, HOLD_MS)) {
    onRowLongPress(nav.selected);  // letting go afterwards does nothing: wasLongPressed() takes care of it
    return true;
  }
  return UiListActivity::handleButtons();
}

void SleepPicturesActivity::drawFooter() {
  const bool onOff = (page == Page::List && (kind == Kind::Manga || kind == Kind::Ebooks || kind == Kind::Hidden)) || (page == Page::Pictures && purpose == Purpose::Choose);
  const auto labels =
      mappedInput.mapLabels(tr(STR_BACK), onOff ? "On/Off" : tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void SleepPicturesActivity::row(const int index, fui::ListItem& item) {
  const size_t at = static_cast<size_t>(index);
  rowSubtitle.clear();
  const auto toggle = [&item](const bool on) {
    item.toggle = true;
    item.toggleChecked = on;
  };
  const auto onOf = [](const size_t on, const size_t all) { return std::to_string(on) + " of " + std::to_string(all) + " on"; };
  switch (page) {
    case Page::Main:
    {
      static constexpr const char* ROWS[] = {"Manga",       "All manga",       "Ebooks",
                                             "All ebooks",  "Custom covers",   "All custom covers",
                                             "My pictures", "All my pictures", "Hidden files", "Change while asleep", "Turn everything on", "Turn everything off",
                                             "Look at pictures", "Always the same picture"};
      const int row = mainRows[at];
      rowLabel = ROWS[row];
      if (row == BROWSE_ROW) rowSubtitle = "Every series, also those with only covers";
      if (row == FIXED_ROW) {
        rowSubtitle = fixedOn ? "Set as sleep cover; turn off for the mix" : "Off: the mix is used again";
        toggle(fixedOn);
      }
      if (row < HIDDEN_ROW) {
        const Kind which = static_cast<Kind>(row / 2);
        const bool saved = which == Kind::Saved;
        const auto& chosen = poolOf(all, which);
        const size_t on = chosen.kindOn(saved), count = chosen.count(saved);
        if (row % 2 == 1) {
          toggle(saved ? !all.manga.choices.customOff : count > 0 && on == count);
          if (saved && all.manga.choices.customOff) rowSubtitle = "Off everywhere; choices are kept";
        } else {
          rowSubtitle = (all.only == onlyOf(which) ? "Only these, " : "") + onOf(on, count);
          if (saved && all.manga.choices.customOff) rowSubtitle = "Off";
        }
      }
      if (row == HIDDEN_ROW) {
        const std::string count = onOf(all.hidden.picturesOn(), all.hidden.pictures.size());
        rowSubtitle = all.only == sleeppics::Only::Hidden ? "Only these, " + count : all.hiddenMode == sleeppics::HiddenMode::Off ? "Off" : count;
      }
      if (row == TIMER_ROW) rowSubtitle = SLEEP_ROTATE_NAMES[std::min<size_t>(SETTINGS.sleepRotate, SLEEP_ROTATE_COUNT - 1)];
      break;
    }
    case Page::Hidden: {
      static constexpr const char* ROWS[] = {"Off", "On, with the others", "Only hidden files", "Choose hidden files"};
      rowLabel = ROWS[at];
      if (index < HIDDEN_CHOOSE_ROW) {
        toggle((all.only == sleeppics::Only::Hidden ? 2 : static_cast<int>(all.hiddenMode)) == index);
      } else {
        rowSubtitle = onOf(all.hidden.picturesOn(), all.hidden.pictures.size());
      }
      break;
    }
    case Page::Browse: {
      const auto& p = poolOf(all, shelves[at].kind);
      const auto& g = p.groups[shelves[at].group];
      const int more = shelves[at].more;
      const size_t count = g.end - g.begin + (more < 0 ? 0 : all.manga.groups[static_cast<size_t>(more)].end - all.manga.groups[static_cast<size_t>(more)].begin);
      rowLabel = p.groupLabel(shelves[at].group);
      if (count > 1) rowSubtitle = std::to_string(count) + " pictures";
      break;
    }
    case Page::Sections: {
      const size_t count = sections[at].end - sections[at].begin;
      rowLabel = sections[at].label;
      rowSubtitle = std::to_string(count) + (count == 1 ? " picture" : " pictures");
      break;
    }
    case Page::SavedPage:
      rowLabel = index == 0 ? "See it" : "Remove it";
      break;
    case Page::Timer:
      rowLabel = SLEEP_ROTATE_NAMES[at];
      toggle(SETTINGS.sleepRotate == at);
      break;
    case Page::List: {
      if (index < onlyRow()) {
        rowLabel = std::string("Only ") + sleeppics::ONLY_LABELS[static_cast<size_t>(onlyOf(kind))];
        rowSubtitle = "For now; all other choices are kept";
        toggle(all.only == onlyOf(kind));
        break;
      }
      const size_t g = listed[at - onlyRow()];
      if (kind == Kind::Saved) {
        const auto& series = pool().groups[g];
        const size_t on = pool().countOn(series.saved, series.end);
        rowLabel = series.name;
        rowSubtitle = onOf(on, series.end - series.saved);
        toggle(on > 0);
      } else {
        rowLabel = pool().groupLabel(g);
        rowSubtitle = pool().describe(g);
        const int c = kind == Kind::Manga ? static_cast<int>(g) : kind == Kind::Ebooks ? customGroupOf(g) : -1;
        if (c >= 0 && all.manga.groups[c].end > all.manga.groups[c].saved) {
          const auto& custom = all.manga.groups[c];
          rowSubtitle += (rowSubtitle.empty() ? "" : ", ") + std::to_string(all.manga.countOn(custom.saved, custom.end)) + " of " + std::to_string(custom.end - custom.saved) + " custom";
          if (all.manga.choices.customOff) rowSubtitle += " (off)";
        }
        toggle(pool().seriesOn(g));
      }
      break;
    }
    case Page::Series: {
      const auto& g = pool().groups[group];
      const auto* s = pool().choices.find(g.name);
      const Rule rule = !s ? Rule::All : s->off ? Rule::None : s->rule;
      const bool singles = pool().coversDiffer(group);
      switch (seriesRows[at]) {
        case Row::All:
          rowLabel = kind == Kind::Hidden ? "All pictures" : "All covers";
          toggle(rule == Rule::All && pool().countOn(g.begin, g.saved) == g.saved - g.begin);
          break;
        case Row::None:
          rowLabel = kind == Kind::Hidden ? "No pictures" : "No covers";
          toggle(pool().countOn(g.begin, g.saved) == 0);
          break;
        case Row::Latest:
          rowLabel = "Latest...";
          if (rule == Rule::Last) rowSubtitle = "Latest " + std::to_string(s->count);
          break;
        case Row::First:
          rowLabel = "First...";
          if (rule == Rule::First) rowSubtitle = "First " + std::to_string(s->count);
          break;
        case Row::Range:
          rowLabel = "From ... to ...";
          if (rule == Rule::Range) {
            rowSubtitle = sleeppics::stem(s->from).substr(sleeppics::parseName(s->from).labelAt) + " to " +
                          sleeppics::stem(s->to).substr(sleeppics::parseName(s->to).labelAt);
          }
          break;
        case Row::Choose:
          rowLabel = kind == Kind::Hidden ? "Choose one by one" : "Choose covers one by one";
          if (singles) rowSubtitle = onOf(pool().countOn(g.begin, g.saved), g.saved - g.begin);
          break;
        case Row::Custom:
          rowLabel = "Custom covers";
          rowSubtitle = "None yet";
          if (at + 1 < seriesRows.size()) {
            const auto& c = all.manga.groups[customGroup];
            rowSubtitle = onOf(all.manga.countOn(c.saved, c.end), c.end - c.saved);
            if (all.manga.choices.customOff) rowSubtitle += ", but off for all series";
          }
          break;
        case Row::AllCustom:
          rowLabel = "All custom covers here";
          toggle(all.manga.countOn(all.manga.groups[customGroup].saved, all.manga.groups[customGroup].end) == all.manga.groups[customGroup].end - all.manga.groups[customGroup].saved);
          break;
        case Row::Cover:
          rowLabel = "Book cover";
          toggle(pool().seriesOn(group));
          break;
        case Row::See:
          rowLabel = "See the cover";
          break;
      }
      break;
    }
    case Page::Count:
      rowLabel = std::to_string(counts[at]);
      break;
    case Page::Blocks: {
      const size_t a = begin + at * BLOCK, b = std::min(end, a + BLOCK);
      rowLabel = pool().label(a) + " - " + pool().label(b - 1);
      if (purpose != Purpose::See) rowSubtitle = onOf(pool().countOn(a, b), b - a);
      break;
    }
    case Page::Pictures:
      rowLabel = pool().label(begin + at);
      if (purpose == Purpose::Choose) toggle(pool().pictures[begin + at].on);
      if (customOpen()) rowSubtitle = pool().pictures[begin + at].made ? "Created from a page" : "Added picture";
      break;
  }
  item.label = rowLabel.c_str();
  if (!rowSubtitle.empty()) item.subtitle = rowSubtitle.c_str();
  item.actionValue = static_cast<int16_t>(index);
}

void SleepPicturesActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  const fui::Rect band = screen.takeTop(static_cast<int16_t>(metrics.tabBarHeight));
  const int16_t pad = screen.theme().headerSidePadding;
  screen.target().text(band.inset(fui::Insets{0, pad, 0, pad}), hint.c_str(), screen.theme().smallText);
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  fui::ListProps props;
  props.count = static_cast<uint16_t>(listCount());
  props.rowProvider = [](void* self, const uint16_t index, fui::ListItem& item) {
    static_cast<SleepPicturesActivity*>(self)->row(index, item);
  };
  props.rowProviderCtx = this;
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch | fui::InputLongPress;  // physical buttons stay in loop()
  syncListViewport(screen, props);
  screen.list(props);
}
