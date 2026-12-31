#include "util/SleepPictureStore.h"

#include <Arduino.h>
#include <Epub.h>
#include <FsHelpers.h>
#include <HalStorage.h>
#include <LibraryBuilder.h>
#include <LibraryIndexFile.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>

#include "util/MangaPage.h"

namespace {
constexpr const char* ROOTS[] = {"/.sleep", "/sleep"};
constexpr char LIST[] = "/.crosspoint/sleep-list.txt";   // see loadSleepPicturesFromList()
constexpr char LAST[] = "/.crosspoint/sleep-last.txt";   // the path of the picture shown last
constexpr char QUEUE[] = "/.crosspoint/sleep-next.txt";  // one path per line, the last one is next
constexpr size_t QUEUE_LEN = 100;
constexpr size_t NAME_LEN = 256;
constexpr size_t MAX_PICTURES = 8000;
constexpr size_t MAX_FOLDERS = 64;
constexpr size_t MAX_LIST = 2 * 1024 * 1024;

bool isMine(const uint8_t root, const std::string& folder) {
  return root != 0 && strcasecmp(folder.c_str(), sleeppics::MINE) == 0;
}

// "/sleep/My pictures/Trip/one.bmp" to the pool it belongs in. Everything in the first root is hidden, elsewhere what starts with a dot.
void addPicture(sleeppics::All& all, const std::string& path) {
  const uint8_t root = path.compare(0, 8, "/.sleep/") == 0 ? 0 : 1;
  const size_t start = strlen(ROOTS[root]) + 1, slash = path.find('/', start), last = path.rfind('/');
  const bool inFolder = slash != std::string::npos;
  const std::string name = path.substr(last + 1), folder = inFolder ? path.substr(start, slash - start) : "";
  const std::string album = inFolder && last > slash ? path.substr(slash + 1, last - slash - 1) : "";  // a folder in My pictures
  if (root == 0 || name[0] == '.' || folder[0] == '.' || album[0] == '.') {
    all.hidden.addHidden(path, album.empty() ? folder : album);
  } else if (isMine(root, folder)) {
    all.mine.addMine(path, album);
  } else {
    all.manga.add(name, folder, root);
  }
}

void addBooks(sleeppics::Pool& pool) {
  struct Reader {
    library::LibraryIndexFile index;
    library::ClixRecord record;
  };
  auto reader = makeUniqueNoThrow<Reader>();
  if (!reader || !reader->index.open(library::libraryIndexPath())) return;
  auto& index = reader->index;
  for (uint16_t row = 0; row < index.bookCount() && !index.ioFailed(); ++row) {
    std::string path, title;
    if (!index.readRecord(index.ordinalForRow(library::SortOrder::TitleAsc, row), reader->record) ||
        !index.readPath(reader->record, path) || !FsHelpers::hasEpubExtension(path)) {
      continue;
    }
    if (!index.readTitle(reader->record, title) || title.empty()) index.readName(reader->record, title);
    if (!title.empty()) pool.addEpub(path, title, mangapage::bookSeries(path));
  }
}
}  // namespace

static void loadChoicesAndBooks(sleeppics::All& all) {
  all = {};
  all.ebooks.ebooks = true;
  std::string text;
  if (Storage.exists(SLEEP_PICTURE_CHOICES) &&
      Storage.readFileToString("SPIC", SLEEP_PICTURE_CHOICES, 512 * 1024, text)) {
    all.parse(text);
  }
  addBooks(all.ebooks);
  all.ebooks.arrange();
}

sleeppics::Choices loadCoverChoices() {
  sleeppics::All all;
  std::string text;
  if (Storage.exists(SLEEP_PICTURE_CHOICES) &&
      Storage.readFileToString("SPIC", SLEEP_PICTURE_CHOICES, 512 * 1024, text)) {
    all.parse(text);
  }
  return std::move(all.manga.choices);
}

void useSleepPictureList(sleeppics::All& all, const std::string& list) {
  for (auto* pool : {&all.manga, &all.mine, &all.hidden}) {
    auto choices = std::move(pool->choices);
    *pool = {};
    pool->choices = std::move(choices);
  }
  all.mine.ebooks = true;
  for (size_t at = 0; at < list.size();) {
    const size_t end = std::min(list.find('\n', at), list.size());
    if (list.compare(at, 7, "/sleep/") == 0 || list.compare(at, 8, "/.sleep/") == 0) addPicture(all, list.substr(at, end - at));
    at = end + 1;
  }
  all.manga.arrange();
  all.mine.arrange();
  all.hidden.arrange();
}

bool loadSleepPicturesFromList(sleeppics::All& all) {
  std::string list;
  if (!Storage.exists(LIST) || !Storage.readFileToString("SPIC", LIST, MAX_LIST, list)) return false;
  SleepPictureScan mine;
  mine.start(std::string(ROOTS[1]) + "/" + sleeppics::MINE);
  if (mine.step(1000)) {
    const std::string folder = std::string(ROOTS[1]) + "/" + sleeppics::MINE + "/";
    std::string rest;
    rest.reserve(list.size() + mine.list.size());
    for (size_t at = 0; at < list.size();) {
      const size_t end = std::min(list.find('\n', at), list.size() - 1) + 1;
      if (strncasecmp(list.c_str() + at, folder.c_str(), folder.size()) != 0) rest.append(list, at, end - at);
      at = end;
    }
    list = rest + mine.list;
  }
  loadChoicesAndBooks(all);
  useSleepPictureList(all, list);
  return true;
}

void loadSeriesPictures(sleeppics::All& all, const std::string& series, const std::string& book, const std::string& title) {
  all = {};
  all.ebooks.ebooks = true;
  std::string list;
  SleepPictureScan scan;
  if (!Storage.exists(LIST) || !Storage.readFileToString("SPIC", LIST, MAX_LIST, list)) {
    scan.start();
    while (!scan.step(100)) delay(1);
    scan.save();
    list = std::move(scan.list);
  }
  const std::string root = std::string(ROOTS[1]) + "/";
  // The folder itself is read anew: a page may have been saved a moment ago.
  scan.start(root + series);
  while (!scan.step(100)) delay(1);
  std::string own = std::move(scan.list);
  for (size_t at = 0; at < list.size();) {
    const size_t end = std::min(list.find('\n', at), list.size());
    if (list.compare(at, root.size(), root) == 0 && list.find('/', at + root.size()) >= end &&
        strcasecmp(sleeppics::parseName(list.substr(at + root.size(), end - at - root.size())).group.c_str(), series.c_str()) == 0) {
      own.append(list, at, end - at);
      own += '\n';
    }
    at = end + 1;
  }
  useSleepPictureList(all, own);
  if (book.empty()) return;
  all.ebooks.addEpub(book, title);
  all.ebooks.arrange();
}

std::vector<std::string> sleepArtAt(const std::string& series, const std::string& chapter, const std::string& title) {
  sleeppics::Key place;
  std::string list;
  if (!sleeppics::placeIn(chapter, title, place) || !Storage.exists(LIST) ||
      !Storage.readFileToString("SPIC", LIST, MAX_LIST, list)) {
    return {};
  }
  return sleeppics::artAt(list, series, place);
}

bool loadSleepPictures(sleeppics::All& all, bool (*stop)()) {
  SleepPictureScan scan;
  scan.start();
  while (!scan.step(20)) {
    if (stop && stop()) return false;
  }
  if (stop && stop()) return false;
  scan.save();
  loadChoicesAndBooks(all);
  useSleepPictureList(all, scan.list);
  return true;
}

void SleepPictureScan::start(const std::string& onlyFolder) {
  dir = HalFile();
  folders.clear();
  if (!onlyFolder.empty()) {
    folders.push_back(onlyFolder);
  } else {
    folders.push_back(ROOTS[1]);
    folders.push_back(ROOTS[0]);
  }
  list.clear();
  count = 0;
}

bool SleepPictureScan::step(const uint32_t ms) {
  char name[NAME_LEN];
  const uint32_t began = millis();
  do {
    if (!dir) {
      if (folders.empty()) return true;
      folder = std::move(folders.back());
      folders.pop_back();
      dir = Storage.open(folder.c_str());
      if (dir && !dir.isDirectory()) dir = HalFile();
      continue;
    }
    auto entry = dir.openNextFile();
    if (!entry || count >= MAX_PICTURES) {
      dir = HalFile();
      continue;
    }
    entry.getName(name, NAME_LEN);
    if (name[0] == '\0' || (name[0] == '.' && name[1] == '_')) continue;  // "._x.bmp": left behind by Macs, not a picture
    if (entry.isDirectory()) {
      // Folders in the sleep folders, and albums in My pictures.
      const size_t slash = folder.find('/', 1);
      const bool deeper = slash == std::string::npos || (folder.compare(0, slash, ROOTS[1]) == 0 && isMine(1, folder.substr(slash + 1)));
      if (deeper && folders.size() < MAX_FOLDERS) folders.push_back(folder + "/" + name);
    } else if (FsHelpers::hasBmpExtension(name)) {
      list += folder + "/" + name + "\n";
      ++count;
    }
  } while (millis() - began < ms);
  return false;
}

bool SleepPictureScan::save() const {
  std::string before;
  const bool had = Storage.exists(LIST);
  if (had) Storage.readFileToString("SPIC", LIST, MAX_LIST, before);  // an empty list reads as an error, and is ""
  if (had && before == list) return false;
  const std::string tmp = std::string(LIST) + ".tmp";
  HalFile file;
  bool ok = Storage.openFileForWrite("SPIC", tmp, file) && file.write(list.data(), list.size()) == list.size();
  if (file.isOpen()) ok = file.close() && ok;
  if (!ok || !Storage.replaceFile(tmp.c_str(), LIST)) {
    LOG_ERR("SPIC", "Could not save the list of sleep pictures");
    if (had) Storage.remove(LIST);  // rather none than an old one
  }
  return true;
}

bool saveSleepPictures(const sleeppics::All& all) {
  const std::string text = "# Sleep pictures: what is not listed here is on\n" + all.text();
  forgetSleepQueue();
  const std::string tmp = std::string(SLEEP_PICTURE_CHOICES) + ".tmp";
  HalFile file;
  bool ok = Storage.openFileForWrite("SPIC", tmp, file) && file.write(text.data(), text.size()) == text.size();
  if (file.isOpen()) ok = file.close() && ok;
  ok = ok && Storage.replaceFile(tmp.c_str(), SLEEP_PICTURE_CHOICES);
  if (!ok) LOG_ERR("SPIC", "Could not save the sleep picture choices");
  return ok;
}

std::string sleepPicturePath(const sleeppics::Pool& pool, const sleeppics::Picture& picture) {
  if (picture.root == sleeppics::PATH) return pool.name(picture);
  std::string path = std::string(ROOTS[picture.root]) + "/";
  if (picture.saved) path += pool.groups[picture.group].name + "/";
  return path + pool.name(picture);
}

std::string pickSleepPicture(const sleeppics::All& all, const std::string& notThis) {
  const size_t total = all.picturesOn();
  if (total == 0) return "";
  const auto pathAt = [&all](const size_t at) -> std::string {
    const sleeppics::Pool* pool = nullptr;
    const auto* picture = all.onAt(at, pool);
    if (!picture) return "";
    return picture->root == sleeppics::EPUB ? std::string(pool->name(*picture)) : sleepPicturePath(*pool, *picture);
  };
  const size_t at = static_cast<size_t>(random(static_cast<long>(total)));
  std::string path = pathAt(at);
  // Any of the others, again all equally likely.
  if (path == notThis && total > 1) path = pathAt((at + 1 + static_cast<size_t>(random(static_cast<long>(total - 1)))) % total);
  return path;
}

std::string lastSleepPicture() {
  std::string path;
  if (Storage.exists(LAST)) Storage.readFileToString("SPIC", LAST, 1024, path);
  return path;
}

void rememberSleepPicture(const std::string& path) {
  if (path == lastSleepPicture()) return;
  HalFile file;
  if (!Storage.openFileForWrite("SPIC", LAST, file)) return;
  file.write(path.data(), path.size());
  file.close();
}

static void writeQueue(const std::string& text) {
  if (text.empty()) return forgetSleepQueue();
  HalFile file;
  if (!Storage.openFileForWrite("SPIC", QUEUE, file)) return;
  file.write(text.data(), text.size());
  file.close();
}

bool haveSleepQueue() { return Storage.exists(QUEUE); }

void forgetSleepQueue() {
  if (Storage.exists(QUEUE)) Storage.remove(QUEUE);
}

void fillSleepQueue(const sleeppics::All& all) {
  std::string text, path;
  for (size_t i = 0; i < QUEUE_LEN; ++i) {
    path = pickSleepPicture(all, path);
    if (path.empty()) break;
    text += path + "\n";
  }
  writeQueue(text);
}

std::string takeFromSleepQueue(size_t& left) {
  left = 0;
  std::string text;
  if (!Storage.exists(QUEUE) || !Storage.readFileToString("SPIC", QUEUE, QUEUE_LEN * 600, text)) return "";
  while (!text.empty() && text.back() == '\n') text.pop_back();
  const auto lastLine = [&text] {
    const size_t line = text.rfind('\n');
    return line == std::string::npos ? 0 : line + 1;
  };
  size_t at = lastLine();
  std::string path = text.substr(at);
  text.resize(at);
  if (at > 0 && path == lastSleepPicture()) {  // this list was made before that one was shown: take the next
    text.pop_back();
    at = lastLine();
    path = text.substr(at);
    text.resize(at);
  }
  left = static_cast<size_t>(std::count(text.begin(), text.end(), '\n'));
  writeQueue(text);
  return path;
}

std::string sleepBookCover(const std::string& path, const bool cropped, const bool originalThresholds) {
  if (!Storage.exists(path.c_str())) return "";
  auto epub = makeUniqueNoThrow<Epub>(path, "/.crosspoint");
  if (!epub || !epub->generateCoverBmpFromSource(cropped, originalThresholds)) return "";
  return epub->getCoverBmpPath(cropped, originalThresholds);
}
