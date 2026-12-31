#pragma once
// Local addition: reads the sleep folders, the ebooks and the choices from the card for "Sleep pictures".

#include <HalStorage.h>

#include <string>
#include <vector>

#include "util/SleepPictures.h"

inline constexpr char SLEEP_PICTURE_CHOICES[] = "/.crosspoint/sleep-pictures.txt";

// Ebook covers come from the EPUBs in the Library's list as it is; nothing is rebuilt here.
// Reads every file name on the card. stop: asked now and then; true gives up, and the result is false.
bool loadSleepPictures(sleeppics::All& all, bool (*stop)() = nullptr);
// The same from the list kept since the last time, which takes a moment instead of seconds; false if there is none.
// My pictures is read anew if that is quick. Follow it up with a SleepPictureScan: other files may have come or gone.
bool loadSleepPicturesFromList(sleeppics::All& all);
// Only the pictures of one series (the name of its folder), and the cover of an ebook if one is given. Without the choices.
// What is chosen for manga covers and for the custom covers of all series, without the pictures.
sleeppics::Choices loadCoverChoices();
void loadSeriesPictures(sleeppics::All& all, const std::string& series, const std::string& book, const std::string& title);
// The covers and chapter art for a place in a series, see sleeppics::artAt(). From the list, so new files may be missing.
std::vector<std::string> sleepArtAt(const std::string& series, const std::string& chapter, const std::string& title);
// The pictures in a list, with the choices and ebooks that "all" has already.
void useSleepPictureList(sleeppics::All& all, const std::string& list);

// Reads the file names bit by bit, so a menu can stay usable meanwhile.
class SleepPictureScan {
 public:
  void start(const std::string& onlyFolder = "");
  bool step(uint32_t ms);  // goes on for about that long; true when everything is read
  bool save() const;       // keeps the list for next time. True if it differs from the one before
  std::string list;        // the path of every picture, one per line

 private:
  std::vector<std::string> folders;  // still to read
  std::string folder;
  HalFile dir;
  size_t count = 0;
};
bool saveSleepPictures(const sleeppics::All& all);
// One of the pictures that are on, all equally likely; an EPUB stands for its cover. "" if nothing is on.
// notThis: not this one, unless it is the only one.
std::string pickSleepPicture(const sleeppics::All& all, const std::string& notThis = "");
// The one on the screen now, so the next one is another.
void rememberSleepPicture(const std::string& path);
std::string lastSleepPicture();
// Reading a thousand file names takes seconds, so the pictures for the next 100 sleeps are picked at once and kept in a file.
void fillSleepQueue(const sleeppics::All& all);
std::string takeFromSleepQueue(size_t& left);  // "" if it is empty
bool haveSleepQueue();
void forgetSleepQueue();                       // the choices or the pictures changed

// "Change while asleep": seconds between pictures, 0 = off. SETTINGS.sleepRotate is the place in this list.
inline constexpr uint32_t SLEEP_ROTATE_SECONDS[] = {0, 5, 10, 30, 60, 300, 900, 1800, 3600, 10800, 86400};
inline constexpr const char* SLEEP_ROTATE_NAMES[] = {"Off",        "5 seconds",  "10 seconds", "30 seconds", "1 minute", "5 minutes",
                                                     "15 minutes", "30 minutes", "1 hour",     "3 hours",    "1 day"};
inline constexpr size_t SLEEP_ROTATE_COUNT = sizeof(SLEEP_ROTATE_SECONDS) / sizeof(SLEEP_ROTATE_SECONDS[0]);
// Not for EPUBs (root == sleeppics::EPUB): sleepBookCover() has theirs.
std::string sleepPicturePath(const sleeppics::Pool& pool, const sleeppics::Picture& picture);
// The ebook's cover as a screen-sized BMP, made the first time it is needed. "" if it has none.
std::string sleepBookCover(const std::string& path, bool cropped, bool originalThresholds);
