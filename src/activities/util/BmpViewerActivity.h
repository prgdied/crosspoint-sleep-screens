#pragma once

#include <functional>
#include <string>

#include "MappedInputManager.h"
#include "activities/Activity.h"

class BmpViewerActivity final : public Activity {
 public:
  BmpViewerActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string filePath, bool lookOnly = false);
  // Local addition, with lookOnly: gives the picture before (-1) or after (1) the one shown, "" if there is none.
  std::function<std::string(int)> neighbor;

  void onEnter() override;
  void onExit() override;
  void loop() override;

 private:
  void loadSiblingImages();
  void doSetSleepCover();
  bool canSetSleepCover() const;
  bool renderImage();
  bool saveJpegSleepCover();

  std::string filePath;
  std::vector<std::string> siblingImages;
  int currentImageIndex = -1;
  const bool lookOnly;  // local addition: just the picture; other buttons than those for `neighbor` go back to the screen that opened it
};
