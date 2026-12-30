# What this fork adds

Based on CrossPoint **2.1.0**. Built and used on the **Xteink X4 Classic**; other devices are untested.
This is an unofficial fork: please don't report problems with it to the CrossPoint project.

## Manga (`.xtc` / `.xtch`)
Confirm in a manga opens a menu instead of only the chapter list: chapters, bookmarks, sleep screens, screenshot, Go to %, Go Home.
- **Create sleep screen** saves the page in four grays to `/sleep/<series>/`, zoomed (at most 1.25x) until the white bars are gone. "Lighter" brings up dark art.
- **Screenshots** of a manga page hold the whole page with its grays, in `/screenshots/<title>/`.
- **Sleeping inside a manga** (Sleep Screen = Cover + Custom) shows its cover or a saved page of its series.

## Home > Sleep pictures
Chooses what may appear when the reader falls asleep anywhere else. Files are never moved; the choices are in `/.crosspoint/sleep-pictures.txt`.
- **Manga**: BMPs in `/sleep` named `<series> <number>.bmp` or `<series> v<number>.bmp` (`Harbor Lights 104.bmp`, `Harbor Lights v12.bmp`) are grouped
  by series. Hold Select for the latest or first few, a range, or single ones.
- **Ebooks**: the covers of the EPUBs on the card. **Saved pages**: see or remove what was saved from a manga.
- **Change while asleep**: a new picture every 5 seconds to 1 day. Under 5 minutes uses a lot of battery; stops at 15%.

Pictures should be 480x800 BMPs with 1 or 2 bits per pixel. Needs Settings > Display > Sleep Screen = Custom or Cover + Custom.

## Also
Falling asleep is quicker with many pictures, and pressing power while it is still falling asleep wakes it again.

## Build and install
```
git clone --recurse-submodules <this repository>
pio run -e x4c-gh_release
```
Copy `.pio/build/x4c-gh_release/firmware.bin` to the SD card, then Settings > System > SD Card Firmware Update. Keep an official CrossPoint
file on the card for going back. The new menus are in English only.
