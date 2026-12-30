#pragma once
// Local addition: reads the sleep folders, the ebooks and the choices from the card for "Sleep pictures".

#include <string>

#include "util/SleepPictures.h"

inline constexpr char SLEEP_PICTURE_CHOICES[] = "/.crosspoint/sleep-pictures.txt";

// Ebook covers come from the EPUBs in the Library's list as it is; nothing is rebuilt here.
// stop: asked now and then; true gives up, and the result is false.
bool loadSleepPictures(sleeppics::All& all, bool (*stop)() = nullptr);
bool saveSleepPictures(const sleeppics::All& all);
// One of the pictures that are on, all equally likely; an EPUB stands for its cover. "" if nothing is on.
std::string pickSleepPicture(const sleeppics::All& all);
// Reading a thousand file names takes seconds, so the pictures for the next 100 sleeps are picked at once and kept in a file.
void fillSleepQueue(const sleeppics::All& all);
std::string takeFromSleepQueue(size_t& left);  // "" if it is empty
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
