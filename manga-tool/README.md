# Manga to the X4

`manga_to_x4.py` turns a folder of manga into books and sleep pictures for the Xteink X4 Classic and copies them onto it.
Point it at your folder, choose series and chapters, done. No server and no library app needed.

## Use it
1. Install [Python](https://www.python.org/downloads/) 3.9 or newer, then `python -m pip install pillow`.
2. Put the reader's SD card in the computer (fastest), or connect the reader by USB and open File Transfer > USB Drive on it.
3. `python manga_to_x4.py ~/Manga`

```
   1  Harbor Lights            2 volumes (1-2)
   2  The Paper Fox            112 chapters (1-112)

Which series? Numbers like "1, 3-5", or "all": 2
How much of it? Enter = all, or "latest 10", "first 5", or numbers like "1-20, 45, 100-"
  The Paper Fox: latest 20
```

## What it expects
One folder per series with `.cbz` or `.zip` files in it. The number comes from the file name: `v03`, `Vol. 3`, `c104`, `Chapter 104` or just `104`.
`.cbr`, `.cb7` and `.pdf` are skipped.

## What it makes
- **Books** in `/Manga`: 480x800, four grays, margins trimmed, double pages turned sideways, webtoon strips cut at gaps. Volumes stay one book each.
  Chapters are joined into one book per series with a chapter list. Sending a series again replaces that book, so include the chapters you want to
  keep, or use `--separate` for one book per chapter.
- **Sleep pictures** in `/sleep`: the first page of every volume, and of chapters that open in color, named so that Sleep pictures groups them by series.
  `--all-covers` takes every chapter.

Nothing is deleted from the reader, what is already there is skipped, and your own files are only read.

## Options
| | |
|---|---|
| `--all` | send everything without asking |
| `--covers`, `--no-covers` | only sleep pictures, or only books |
| `--wifi ADDRESS` | over Wi-Fi: open File Transfer > Join a Network, the address is on its screen. Much slower than the card |
| `--to FOLDER` | into any folder, for copying by hand |
| `--author NAME` | written into the books |
| `--work FOLDER` | where converted files are kept, so the next time is quick |

Only convert manga you own or are allowed to copy.
