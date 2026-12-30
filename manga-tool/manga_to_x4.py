#!/usr/bin/env python3
"""Turns manga (.cbz, .zip) into books and sleep pictures for the Xteink X4 Classic and copies them onto it.

  python manga_to_x4.py                          asks for your manga folder, then what to send
  python manga_to_x4.py ~/Manga                  lists the series in it and asks what to send (each folder is a series)
  python manga_to_x4.py --all "Harbor Lights/"   sends everything in it without asking; single files work too
  python manga_to_x4.py --all --covers ~/Manga   only sleep pictures, no books

Where it goes, the first that is there:
  - the SD card in this computer (fastest)
  - the reader on a USB cable, with File Transfer > USB Drive open on it
  - --to FOLDER       any folder, for copying by hand
  - --wifi ADDRESS    over Wi-Fi, with File Transfer > Join a Network open; the address is on its screen
Volumes stay one book each. Chapters are joined into one book per series with a chapter list. Nothing on the reader is deleted.
Needs Python 3.9 or newer and Pillow:  python -m pip install pillow
"""
import argparse, concurrent.futures, hashlib, io, json, os, re, shutil, string, struct, subprocess, sys, tempfile, zipfile, zlib
from pathlib import Path
from urllib.parse import quote
try: from PIL import Image, ImageChops, ImageOps
except ImportError: sys.exit("Pillow is missing:  python -m pip install pillow")

W, H = 480, 800
IMAGES = (".jpg", ".jpeg", ".png", ".webp", ".gif", ".bmp", ".avif")
PAL = Image.new("P", (1, 1)); PAL.putpalette([v for g in (0, 85, 170, 255) for v in (g, g, g)] + [0] * 756)
VERSION = 1                                          # raise when the converting changes: makes everything again

def natural(s): return [(0, int(p), "") if p.isdigit() else (1, 0, p.lower()) for p in re.split(r"(\d+)", s) if p]

# ---- pictures -------------------------------------------------------------------------------------------------------

def trim(im):
    """Cut blank white margins, keep a few pixels."""
    box = ImageChops.invert(im).point(lambda v: 255 if v > 40 else 0).getbbox()
    if not box or (box[2]-box[0]) * (box[3]-box[1]) < im.width * im.height * .4: return im
    p = im.width // 100
    return im.crop((max(0, box[0]-p), max(0, box[1]-p), min(im.width, box[2]+p), min(im.height, box[3]+p)))

def fit(im, w, h):
    s = min(w / im.width, h / im.height)
    r = im.resize((max(1, round(im.width*s)), max(1, round(im.height*s))), Image.LANCZOS)
    c = Image.new("L", (w, h), 255); c.paste(r, ((w-r.width)//2, (h-r.height)//2)); return c

def pieces(w, h):
    """About how many screens an image takes: 1, or more for long webtoon strips."""
    return 1 if h <= w * 2.5 else max(1, round(h / (w * H / W * .92)))

def blank_row(im, lo, hi):
    """Lowest row in lo..hi inside a plain strip (any single shade), so a cut doesn't go through art or text."""
    px = im.crop((0, lo, im.width, hi)).resize((100, hi - lo), Image.BOX).tobytes(); run = 0
    for y in range(hi - lo - 1, -1, -1):
        r = px[y*100:(y+1)*100]; run = run + 1 if max(r) - min(r) < 12 else 0
        if run >= max(4, im.width // 100): return lo + y + run // 2
    return None

def screens(im, webtoon=False):
    im = trim(ImageOps.autocontrast(im.convert("L"), cutoff=(1, 1)))
    if pieces(*im.size) == 1 and not webtoon:
        # double-page spreads are turned sideways to use the whole screen
        return [fit(im, H, W).transpose(Image.ROTATE_90) if im.width > im.height else fit(im, W, H)]
    out, y, full = [], 0, im.width * H // W          # webtoon strip: full-width screens, cut at blank gaps where possible
    while im.height - y > full:
        cut_at = blank_row(im, y + full * 6 // 10, y + full)
        out.append(im.crop((0, y, im.width, cut_at or y + full))); y = cut_at or y + full * 92 // 100
    if im.height - y > im.width // 20 or not out: out.append(im.crop((0, y, im.width, im.height)))
    inked = [p for p in out if (lambda e: e[1] - e[0] > 40)(p.getextrema())]     # drop empty gaps
    return [fit(p, W, H) for p in inked or out[:1]]

def xth(im):
    """2 bit planes, columns right to left, 8 vertical pixels per byte."""
    q = im.convert("RGB").quantize(palette=PAL, dither=Image.FLOYDSTEINBERG).transpose(Image.ROTATE_90)
    plane = lambda on: q.point([255 if i in on else 0 for i in range(256)], "L").convert("1", dither=Image.NONE).tobytes()
    d = plane((2, 0)) + plane((1, 0))               # black=11 dark=01 light=10 white=00
    return struct.pack("<4sHHBBIQ", b"XTH\0", W, H, 0, 0, len(d), 0) + d

def cut(s, n): return s.encode()[:n - 1].decode(errors="ignore").encode()

def convert(src, dst, title):
    """Returns the page count. Writes to a temp file first, so dst is never half written."""
    pages, chapters = [], []
    with zipfile.ZipFile(src) as z:
        names = sorted((n for n in z.namelist() if n.lower().endswith(IMAGES) and "__MACOSX" not in n), key=natural)
        sizes = []
        for n in names:
            with Image.open(io.BytesIO(z.read(n))) as im: sizes.append(pieces(*im.size))
        webtoon = sum(sizes) > 1.3 * len(sizes)      # then short leftovers stay upright too
        for n in names:
            m = re.search(r"\bc(\d{3,4})\b", n.rsplit("/", 1)[-1])      # "... c017 ..." in the page name = chapter
            if m and (not chapters or chapters[-1][0] != int(m[1])): chapters.append((int(m[1]), len(pages)))
            with Image.open(io.BytesIO(z.read(n))) as im: pages += [xth(p) for p in screens(im, webtoon)]
    if not pages: raise ValueError("no images inside")
    if len(chapters) < 2: chapters = []
    chap_at = 56 + 256; table = chap_at + 96*len(chapters); data = off = table + 16*len(pages)
    tmp = dst + ".tmp"
    with open(tmp, "wb") as f:
        f.write(struct.pack("<4sHHBBBBIQQQQQ", b"XTCH", 1, len(pages), 0, 1, 0, bool(chapters), 1, 56, table, data, 0, chap_at if chapters else 0))
        f.write(struct.pack("<128s64s32s16sIHHQ", cut(title, 128), b"", b"", b"en-US", 0, 0, len(chapters), 0))
        for i, (c, start) in enumerate(chapters):    # CrossPoint reads these page numbers as 1-based
            end = chapters[i+1][1] if i + 1 < len(chapters) else len(pages)
            f.write(struct.pack("<80sHH12x", f"Chapter {c}".encode(), start + 1, end))
        for p in pages: f.write(struct.pack("<QIHH", off, len(p), W, H)); off += len(p)
        f.writelines(pages)
    os.replace(tmp, dst)
    return len(pages)

def join(parts, dst, title, author):
    """parts: [(chapter name, .xtch file)]. One part = plain copy with title and author filled in."""
    info = []                                        # name, path, pages, sizes, data offset, own chapter table
    for name, path in parts:
        with open(path, "rb") as f:
            h = f.read(56); n = struct.unpack_from("<H", h, 6)[0]; table, data = struct.unpack_from("<QQ", h, 24); own = b""
            if len(parts) == 1 and h[11]: at = struct.unpack_from("<Q", h, 48)[0]; f.seek(at); own = f.read(table - at)
            f.seek(table); raw = f.read(16 * n); info.append((name, path, n, [struct.unpack_from("<I", raw, 16*k+8)[0] for k in range(n)], data, own))
    total = sum(i[2] for i in info); marks = info[0][5]
    if len(info) > 1:
        at = 0; step = -(-len(info) // 400)          # the X4 keeps the list in its small memory: very long series get "Chapter 1 to 4"
        for k in range(0, len(info), step):
            g = info[k:k+step]; n = sum(i[2] for i in g); name = g[0][0] + (f" to {g[-1][0].split()[-1]}" if len(g) > 1 else "")
            marks += struct.pack("<80sHH12x", cut(name, 80), at + 1, at + n); at += n
    if total > 65535: raise ValueError(f"{total} screens is too many for one file")
    table = 312 + len(marks); off = data = table + 16 * total
    with open(dst + ".tmp", "wb") as f:
        f.write(struct.pack("<4sHHBBBBIQQQQQ", b"XTCH", 1, total, 0, 1, 0, bool(marks), 1, 56, table, data, 0, 312 if marks else 0))
        f.write(struct.pack("<128s64s32s16sIHHQ", cut(title, 128), cut(author, 64), b"", b"en-US", 0, 0, len(marks) // 96, 0)); f.write(marks)
        for i in info:
            for size in i[3]: f.write(struct.pack("<QIHH", off, size, W, H)); off += size
        for i in info:
            with open(i[1], "rb") as src:
                src.seek(i[4])
                while chunk := src.read(1 << 20): f.write(chunk)
    os.replace(dst + ".tmp", dst)

def middle(im, fits):
    """Where the middle of the art is, 0 (left edge) to 1 (right edge): scans often have a wider blank margin on one side.
    .5 (no change) when the art is wider than "fits", the part of the page that stays."""
    g = ImageOps.autocontrast(im.convert("L"), cutoff=(1, 1)).resize((200, 300), Image.BOX)
    px = g.tobytes(); inked = [sum(v < 200 for v in px[x::200]) > 6 for x in range(200)]
    if True not in inked: return .5
    left, right = inked.index(True), inked[::-1].index(True)
    if max(left, right) > 40 or 200 - left - right > fits * 200 + 2: return .5     # > 40: mostly blank page
    return (left + 200 - right) / 400

def sleep_image(src, dst, always):
    """A page, cropped to fill the screen, as a 4-gray BMP the X4 draws as is. False if it isn't cover art."""
    with zipfile.ZipFile(src) as z:
        names = sorted((n for n in z.namelist() if n.lower().endswith(IMAGES) and "__MACOSX" not in n), key=natural)
        with Image.open(io.BytesIO(z.read(names[0]))) as im: im = im.convert("RGB")
    if im.width > im.height: return False
    if not always:                                   # black-and-white first page = usually just page 1 of the story
        r, g, b = im.resize((60, 90)).split(); d = ImageChops.lighter(ImageChops.difference(r, g), ImageChops.difference(g, b))
        if sum(d.getdata()) / 5400 < 8: return False
    at = .5
    if im.width * H > im.height * W:   # the sides get cut: keep the art in the middle
        spare = im.width - im.height * W / H             # position of the cut-out inside the page, 0 to 1
        at = min(1, max(0, .5 + (middle(im, im.height * W / H / im.width) - .5) * im.width / spare))
        if abs(at - .5) * spare < im.width * .005: at = .5
    screen_bmp(ImageOps.fit(im, (W, H), Image.LANCZOS, centering=(at, .5)), dst, moved=at != .5); return True

def screen_bmp(im, dst, moved=False):
    """A screen-sized picture as a 4-gray BMP the X4 draws as is."""
    im = ImageOps.autocontrast(im.convert("L"), cutoff=(1, 1))
    px = im.convert("RGB").quantize(palette=PAL, dither=Image.FLOYDSTEINBERG).tobytes(); rows = []
    for y in range(H - 1, -1, -1):
        r = px[y*W:(y+1)*W]; rows.append(bytes(r[x] << 6 | r[x+1] << 4 | r[x+2] << 2 | r[x+3] for x in range(0, W, 4)))
    body = b"".join(rows); pal = b"".join(bytes((v, v, v, 0)) for v in (0, 85, 170, 255))
    # Covers are compared by size when copying to the X4: some unused bytes at the end make a moved cut-out count as new.
    extra = bytes(4 * (1 + zlib.crc32(body) % 64)) if moved else b""
    with open(dst + ".tmp", "wb") as f:
        f.write(struct.pack("<2sIHHI", b"BM", 70 + len(body), 0, 0, 70) + struct.pack("<IiiHHIIiiII", 40, W, H, 1, 2, 0, len(body), 0, 0, 4, 4) + pal + body + extra)
    os.replace(dst + ".tmp", dst)

# ---- names ----------------------------------------------------------------------------------------------------------

def clean(s): return re.sub(r"\s+", " ", re.sub(r'[<>:"/\\|?*\x00-\x1f]', " ", s)).strip(" .-_")

def number(s): return f"{int(float(s))}" if float(s) == int(float(s)) else f"{float(s):g}"

def parse(path, series=None):
    """File name -> (series, kind, number): kind "v" volume, "c" chapter, "x" neither."""
    name = path.stem.replace("_", " ")
    name = re.sub(r"\[[^\]]*\]|\([^)]*\)|\{[^}]*\}", " ", name)      # [group] (2020) {tags}
    ch = re.search(r"(?:^|[\s.-])(?:c|ch|chap|chapter)[\s.]*(\d+(?:\.\d+)?)(?![\d])", name, re.I)
    vol = re.search(r"(?:^|[\s.-])(?:v|vol|volume)[\s.]*(\d+(?:\.\d+)?)(?![\d])", name, re.I)
    last = re.search(r"(?:^|\s)#?(\d+(?:\.\d+)?)\s*$", name)
    m, kind = (ch, "c") if ch else (vol, "v") if vol else (last, "c") if last else (None, "x")
    first = min((x.start() for x in (ch, vol) if x), default=m.start() if m else len(name))
    return series or clean(name[:first]) or clean(path.parent.name) or "Manga", kind, number(m[1]) if m else ""

def find(paths):
    """{series: [(kind, number, path)]} in reading order."""
    found = {}
    def add(p, series=None):
        s, kind, n = parse(p, series); found.setdefault(s, []).append((kind, n, p))
    def folder(d):
        entries = sorted(d.iterdir(), key=lambda p: natural(p.name))
        for p in entries:
            if p.name.startswith("."): continue
            if p.is_dir(): folder(p)
            elif p.suffix.lower() in (".cbz", ".zip"): add(p, clean(d.name))
            elif p.suffix.lower() in (".cbr", ".rar", ".cb7", ".7z", ".pdf"): print(f"  skipped, only .cbz and .zip work: {p.name}")
    for p in map(Path, paths):
        p = p.expanduser().resolve()
        if p.is_dir(): folder(p)
        elif p.is_file() and zipfile.is_zipfile(p): add(p)
        else: sys.exit(f"Not a folder or .cbz file: {p}")
    for items in found.values(): items.sort(key=lambda i: ("vcx".index(i[0]), float(i[1] or 0), natural(i[2].name)))
    return found

def label(series, kind, n, path):
    """The names Sleep pictures groups by: "Series v03", "Series 104"."""
    return clean(path.stem) if kind == "x" else f"{series} v{int(float(n)):02d}" if kind == "v" and "." not in n else f"{series} v{n}" if kind == "v" else f"{series} {n}"

# ---- choosing -------------------------------------------------------------------------------------------------------

def numbers(text):
    """"1-20, 45, 100-" -> [(1, 20), (45, 45), (100, inf)]"""
    out = []
    for part in re.split(r"[,\s]+", re.sub(r"\s*-\s*", "-", text.strip())):
        m = re.fullmatch(r"(\d+(?:\.\d+)?)(-(\d+(?:\.\d+)?)?)?", part)
        if not m: raise ValueError(f"don't understand: {part or 'nothing'}")
        out.append((float(m[1]), float(m[3]) if m[3] else float("inf") if m[2] else float(m[1])))
    return out

def apply(rule, items):
    """all, latest N, first N, or numbers."""
    rule = rule.strip().lower() or "all"; m = re.fullmatch(r"(latest|last|first)\s*(\d+)", rule)
    if rule == "all": return items
    if m: return (items[:int(m[2])] if m[1] == "first" else items[-int(m[2]):]) if int(m[2]) else []
    spans = numbers(rule); return [i for i in items if i[1] and any(a <= float(i[1]) <= b for a, b in spans)]

def no_folder(): raise ValueError("no such folder")

def ask(question, check):
    while True:
        try: return check(input(question).strip())
        except ValueError as e: print(f"  {e}")

def describe(items):
    out = []
    for kind, one, many in (("v", "volume", "volumes"), ("c", "chapter", "chapters"), ("x", "other", "others")):
        n = [i[1] for i in items if i[0] == kind]
        if n: out.append(f"{len(n)} {one if len(n) == 1 else many}" + (f" ({n[0]}-{n[-1]})" if kind != "x" and len(n) > 1 else ""))
    return ", ".join(out)

def choose(found):
    """The same as find() returns, with only what was picked."""
    names = sorted(found, key=natural); width = min(44, max(map(len, names)))
    print(); print(*(f"{k:4}  {n[:width]:{width}}  {describe(found[n])}" for k, n in enumerate(names, 1)), sep="\n")
    def series(text):
        if text.lower() == "all": return names
        got = [n for k, n in enumerate(names, 1) if any(a <= k <= b for a, b in numbers(text))]
        if not got: raise ValueError("no series with that number")
        return got
    def part(items):
        def check(text):
            got = apply(text, items)
            if not got: raise ValueError("nothing matches")
            return got
        return check
    picked = names if len(names) == 1 else ask('\nWhich series? Numbers like "1, 3-5", or "all": ', series)
    print('\nHow much of it? Enter = all, or "latest 10", "first 5", or numbers like "1-20, 45, 100-"')
    if any(i[0] == "c" for n in picked for i in found[n]): print("Chapters become one book per series. It replaces the one on the reader, so include the chapters you want to keep.")
    out = {n: ask(f"  {n}: ", part(found[n])) for n in picked}
    print(f"\n{sum(map(len, out.values()))} files chosen."); return out

def what_to_make(o):
    def check(text):
        if text not in ("", "1", "2", "3"): raise ValueError("1, 2 or 3")
        o.covers, o.no_covers = text == "2", text == "3"
    if not o.covers and not o.no_covers: ask("Make what? 1 = books and sleep pictures (Enter), 2 = only sleep pictures, 3 = only books: ", check)

# ---- where it goes --------------------------------------------------------------------------------------------------

def find_card():
    """The card or the reader on a cable: a drive with CrossPoint's .crosspoint folder."""
    if os.name == "nt": roots = [Path(f"{d}:/") for d in string.ascii_uppercase[3:]]
    else: roots = [p for base in ("/Volumes/*", "/run/media/*/*", "/media/*/*", "/media/*", "/mnt/*") for p in Path("/").glob(base[1:])]
    hits = []
    for r in roots:
        try:
            if (r / ".crosspoint").is_dir(): hits.append(r)
        except OSError: pass
    if len(hits) > 1: sys.exit("More than one reader found, choose with --to: " + ", ".join(map(str, hits)))
    return hits[0] if hits else None

class Drive:
    def __init__(self, root): self.root = Path(root); self.name = str(root)
    def has(self, folder, name, size):
        p = self.root / folder / name
        return p.is_file() and p.stat().st_size == size
    def send(self, src, folder, name):
        d = self.root / folder; d.mkdir(parents=True, exist_ok=True); size = os.path.getsize(src)
        old = (d / name).stat().st_size if (d / name).exists() else 0
        if shutil.disk_usage(d).free < size + 1_000_000: raise OSError(f"not enough space on {self.name}" + (" (the old version stays until the new one is complete)" if old else ""))
        tmp = d / f".{hashlib.md5(name.encode()).hexdigest()[:8]}.tmp"
        try:
            with open(src, "rb") as f, open(tmp, "wb") as out: shutil.copyfileobj(f, out, 1 << 20); out.flush(); os.fsync(out.fileno())
            os.replace(tmp, d / name)
        finally: tmp.unlink(missing_ok=True)

class Wifi:
    RETRY = ["--connect-timeout", "8", "--retry", "4", "--retry-delay", "1", "--retry-connrefused"]
    def __init__(self, address):
        if not shutil.which("curl"): sys.exit("--wifi needs curl")
        self.name = address; self.url = "http://" + address.removeprefix("http://").strip("/"); self.lists = {}
        if self.get("/api/status") is None: sys.exit(f"No answer from {self.url}. Is File Transfer > Join a Network open on the reader?")
    def get(self, path):
        p = subprocess.run(["curl", "-sS", "-f", "-m", "20", *self.RETRY, self.url + path], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        try: return json.loads(p.stdout)
        except ValueError: return None
    def has(self, folder, name, size):
        if folder not in self.lists: self.lists[folder] = {f["name"]: f.get("size") for f in self.get("/api/files?path=" + quote("/" + folder)) or []}
        return self.lists[folder].get(name) == size
    def send(self, src, folder, name):
        subprocess.run(["curl", "-sS", "-m", "10", *self.RETRY, "-o", os.devnull, "--data-urlencode", f"name={folder}", "-d", "path=/", self.url + "/mkdir"], stderr=subprocess.DEVNULL)
        with open(src, "rb") as f:                   # from standard input: file names with commas or quotes would confuse curl
            p = subprocess.run(["curl", "-sS", "--connect-timeout", "8", "--speed-limit", "500", "--speed-time", "60", "-o", os.devnull, "-w", "%{http_code}",
                                "-F", 'file=@-;filename="' + name.replace("\\", "").replace('"', "") + '"', f"{self.url}/upload?path={quote('/' + folder)}&overwrite=1"], stdin=f, stdout=subprocess.PIPE, text=True)
        if p.stdout != "200": raise OSError(f"the reader answered {p.stdout or 'nothing'}")

# ---- the work -------------------------------------------------------------------------------------------------------

def cached(work, path, suffix):
    s = path.stat(); key = hashlib.md5(f"{VERSION}|{path}|{s.st_size}|{s.st_mtime_ns}".encode()).hexdigest()
    return work / (key + suffix)

def make(job):
    """In its own process. (kind of result, error)"""
    what, src, dst, title, always = job
    try:
        if what == "book": convert(src, dst, title)
        elif not sleep_image(src, dst, always): Path(dst).touch()      # empty = no cover art
        return None
    except Exception as e: return f"{Path(src).name}: {e}"

def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("paths", nargs="*", metavar="FOLDER_OR_FILE"); a.add_argument("--to", metavar="FOLDER"); a.add_argument("--wifi", metavar="ADDRESS")
    a.add_argument("--all", action="store_true", help="don't ask, send everything")
    a.add_argument("--covers", action="store_true", help="only sleep pictures"); a.add_argument("--no-covers", action="store_true", help="only books")
    a.add_argument("--all-covers", action="store_true", help="a sleep picture for every chapter, not only for those that open in color")
    a.add_argument("--separate", action="store_true", help="every chapter as its own book"); a.add_argument("--author", default="")
    a.add_argument("--work", metavar="FOLDER", help="where converted files are kept, so the next time is quick (default: a folder in the system's temporary folder)")
    o = a.parse_args()
    if o.covers and o.no_covers: a.error("--covers and --no-covers together leave nothing to do")
    if o.to and o.wifi: a.error("--to or --wifi, not both")
    if o.to and not Path(o.to).is_dir(): sys.exit(f"No such folder: {o.to}")
    asking = not o.all and sys.stdin.isatty()
    if not o.paths:
        if not asking: a.error("which folder?")
        o.paths = [ask("Folder with your manga: ", lambda t: t.strip("\"'") if Path(t.strip("\"'")).expanduser().is_dir() and t else no_folder())]
    found = find(o.paths)
    if not found: sys.exit("No .cbz or .zip files found.")
    if asking: found = choose(found); what_to_make(o)
    root = o.to or (None if o.wifi else find_card())
    while not root and not o.wifi:
        print("\nNo reader found. Put its SD card in this computer, or connect it by USB and open File Transfer > USB Drive on it.\nOr choose a folder with --to, or Wi-Fi with --wifi ADDRESS.")
        if not asking: sys.exit(1)
        input("Enter = look again, Ctrl-C = stop "); root = find_card()
    target = Wifi(o.wifi) if o.wifi else Drive(root); print(f"Sending to {target.name}")
    work = Path(o.work or Path(tempfile.gettempdir()) / "manga-to-x4"); work.mkdir(parents=True, exist_ok=True)
    jobs = []
    for series, items in found.items():
        for kind, n, p in items:
            title = label(series, kind, n, p); always = kind == "v" or o.all_covers
            if not o.covers: jobs.append(("book", str(p), str(cached(work, p, ".xtch")), title, False))
            if not o.no_covers: jobs.append(("cover", str(p), str(cached(work, p, ".all.bmp" if always else ".bmp")), title, always))
    todo = [j for j in jobs if not os.path.exists(j[2])]; errors = []
    with concurrent.futures.ProcessPoolExecutor() as pool:
        for k, (job, error) in enumerate(zip(todo, pool.map(make, todo)), 1):
            print(f"  converting {k}/{len(todo)}  {job[3]}" + (" (cover)" if job[0] == "cover" else ""), flush=True)
            if error and error not in errors: errors.append(error)
    send = []
    for series, items in found.items():
        books = [(label(series, k, n, p), [("", cached(work, p, ".xtch"))]) for k, n, p in items if k != "c" or o.separate]
        parts, size = [[]], 0                        # a file on the card can't pass 4 GB
        for k, n, p in items:
            f = cached(work, p, ".xtch")
            if k != "c" or o.separate or not f.exists(): continue
            if size + f.stat().st_size > 3.9e9: parts.append([]); size = 0
            parts[-1].append((f"Chapter {n}", f)); size += f.stat().st_size
        books += [(series + (f" part {i}" if len(parts) > 1 else ""), g) for i, g in enumerate(parts, 1) if g]
        if not o.covers: send += [("Manga", clean(t + (f" - {o.author}" if o.author else "")) + ".xtch", t, [x for x in g if x[1].exists()]) for t, g in books]
        if not o.no_covers:
            for k, n, p in items:
                f = cached(work, p, ".all.bmp" if k == "v" or o.all_covers else ".bmp")
                if f.exists() and f.stat().st_size: send.append(("sleep", label(series, k, n, p) + ".bmp", "", [("", f)]))
    names = set(); new = 0
    for folder, name, title, parts in send:
        if not parts: continue
        if (folder, name.lower()) in names: errors.append(f"{name}: two files with this name, only the first was sent"); continue
        names.add((folder, name.lower())); joined = None
        try:
            src = parts[0][1]
            if folder == "Manga":
                src = joined = work / "joined.xtch"; join(parts, str(src), title, o.author)
            size = src.stat().st_size
            if target.has(folder, name, size): continue
            print(f"  sending {folder}/{name}  {max(size / 1e6, .1):.1f} MB", flush=True); target.send(src, folder, name); new += 1
        except (OSError, ValueError) as e: errors.append(f"{name}: {e}")
        finally:
            if joined: joined.unlink(missing_ok=True)
    print(f"\nDone: {new} new, {len(names) - new} already there or failed." if errors else f"\nDone: {new} new, {len(names) - new} already there.")
    if errors: print("Did not work:"); print(*(f"  {e}" for e in errors), sep="\n"); sys.exit(1)
    if new and not o.wifi: print("Eject the card or the reader before unplugging it. New books missing? Refresh Library on the reader.")

if __name__ == "__main__":
    try: main()
    except KeyboardInterrupt: sys.exit("\nStopped. What was finished stays; run it again to go on.")
