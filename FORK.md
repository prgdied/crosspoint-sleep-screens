# What this fork adds

Based on CrossPoint **2.1.0**. Built and used on the **Xteink X4 Classic**; other devices are untested.
This is an unofficial fork: please don't report problems with it to the CrossPoint project.

## Home > Sleep pictures
Chooses what may appear when the reader falls asleep anywhere else. Files are never moved; the choices are in `/.crosspoint/sleep-pictures.txt`.
- **Look at pictures**: everything there is, by series and kind. The arrow buttons go on to the next picture. "View sleep screens" in the menu of a manga or ebook opens the same for that book.
- **Always the same picture**: only there after "Set sleep cover" was used on a picture. Off goes back to the mix, on uses that picture again.
- **Manga**: BMPs in `/sleep` named `<series> <number>.bmp` or `<series> v<number>.bmp`, also with the chapters of the volume (`Harbor Lights 104.bmp`, `Harbor Lights v12 (ch 98-106).bmp`), are grouped
  by series. Hold Select for the latest or first few, a range, or single ones.
- **Ebooks**: the covers of the EPUBs on the card. Hold Select for the same choices.
- **Custom covers**: pages saved from a manga and your own pictures in `/sleep/<series>/`, for manga and ebooks. Each has a switch, here and in the menu of the
  series; hold Select to see or remove one. **All custom covers** is above those switches: off hides all of them everywhere and keeps what you chose.
- **My pictures**: BMPs in `/sleep/My pictures`, each with its own switch. A folder in it is an album with one switch; Select opens it.
- **Hidden files**: pictures whose name, or folder in `/sleep`, starts with a dot, and everything in `/.sleep`. Off (the default), On with the others, or
  Only, which uses nothing else and leaves the other choices as they are. In official CrossPoint `/.sleep` always counts; here turn Hidden files on for that.
  The row is only there while Settings > System > Show Hidden Files is on; what you chose there counts either way.
- **Only ...**: the switch at the top of each kind shows just that kind for a while. Everything else you chose is kept for when you turn it off; one at a time.
- **Change while asleep**: a new picture every 5 seconds to 1 day. Under 5 minutes uses a lot of battery; stops at 15%.

[`sleep-screens/`](sleep-screens) has eight pictures to start with. Your own should be 480x800 BMPs with 1 or 2 bits per pixel. Needs Settings > Display > Sleep Screen = Custom or Cover + Custom.

## Manga (`.xtc` / `.xtch`)
Confirm in a manga opens a menu instead of only the chapter list: chapters, bookmarks, sleep screens, screenshot, Go to %, Go Home.
- **Create sleep screen** saves the page in four grays to `/sleep/<series>/`, zoomed (at most 1.25x) until the white bars are gone. "Lighter" brings up dark art.
- **Screenshots** of a manga page hold the whole page with its grays, in `/screenshots/<title>/`.
- **Sleeping inside a manga** (Sleep Screen = Cover + Custom) shows a custom cover of its series, or the art that belongs to the page you are on: the cover of
  the volume (its file name says which chapters are in it), or of the chapter if that has its own, or the last one before it. Never of a later one. Without any: the cover of the book.
- **Your own pictures for a book**: BMPs in `/sleep/<series>/` are custom covers too, also shown asleep inside an ebook. The folder of an ebook is its
  file name without `.epub`; downloads from Kavita (`⭘ Series - Title.epub`, with or without the author in front) go by series, and `014_little_women.epub` is `Little Women`.

## Also
New books, over Wi-Fi, USB or on the card, are at the top of Library > Recent until you open them.
Falling asleep is quicker with many pictures, and pressing power while it is still falling asleep wakes it again.

## Getting manga onto the reader
[`manga-tool/`](manga-tool) converts a folder of `.cbz` files into books and sleep pictures: choose series and chapters, it copies them to the SD card,
over USB or over Wi-Fi.

## Install
Only for the **Xteink X4 Classic**.
1. Download `crosspoint-2.1.0-sleep-screens-5-x4c.bin` from [Releases](../../releases) and copy it to the SD card.
2. On the reader: Settings > System > SD Card Firmware Update, and choose the file.

Keep an official CrossPoint file (`crosspoint-...-x4c.bin`) on the card for going back. The reader's own update check still looks at the official
CrossPoint releases: installing an update from there replaces this fork.

## Build it yourself
```
git clone --recurse-submodules <this repository>
pio run -e x4c-gh_release
```
The result is `.pio/build/x4c-gh_release/firmware.bin`. The new menus are in English only.

The code is MIT like CrossPoint's; a finished firmware file is GPLv3 as a whole because it contains wolfSSL (see `LICENSE` in the release).
