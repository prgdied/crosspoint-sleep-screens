#pragma once
// Local addition: which pictures the sleep screen may pick ("Sleep pictures" on Home).
// The pictures stay where they are; the choices are a small text file. No Arduino includes, so this builds in a host test.

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace sleeppics {

inline constexpr uint8_t EPUB = 3;  // Picture::root of a book on the card: its name is the path, the cover is inside
inline constexpr uint8_t PATH = 4;  // Picture::root of a hidden picture or one of your own: its name is the whole path
inline constexpr char MINE[] = "My pictures";   // folder in /sleep for your own pictures; folders in it are albums
inline constexpr char OTHER[] = "Other pictures";  // files without a number in their name

// The pictures whose name or folder starts with a dot, and everything in /.sleep.
enum class HiddenMode : uint8_t { Off, On };
// One kind instead of everything that is on, for a while: all choices are kept.
enum class Only : uint8_t { Nothing, Manga, Ebooks, Saved, Mine, Hidden };
inline constexpr const char* ONLY_NAMES[] = {"", "manga", "ebooks", "saved pages", "my pictures", "hidden files"};  // in the choices file
inline constexpr const char* ONLY_LABELS[] = {"", "manga", "ebooks", "custom covers", "my pictures", "hidden files"};  // on the screen

enum class Rule : uint8_t { All, None, Last, First, Range };

struct Key {  // reading order: volumes, then chapters
  uint8_t kind = 0;
  uint32_t number = 0;
  bool operator<(const Key& o) const { return kind != o.kind ? kind < o.kind : number < o.number; }
};

struct Parsed {
  std::string group;
  size_t labelAt = 0;  // where "v01" or "12" starts
  Key key;
};

inline std::string stem(const std::string& file) {
  const size_t dot = file.rfind('.');
  return dot == std::string::npos || dot == 0 ? file : file.substr(0, dot);
}

// "One Piece 1041.bmp", "Berserk v36 (ch 316-324).bmp", "Kagurabachi 12.5.bmp"
inline Parsed parseName(const std::string& file) {
  Parsed out;
  out.group = OTHER;
  std::string name = stem(file);
  if (!name.empty() && name.back() == ')') {
    const size_t chapters = name.rfind(" (ch ");
    if (chapters != std::string::npos) name.resize(chapters);
  }
  const size_t space = name.rfind(' ');
  if (space == std::string::npos || space == 0) return out;
  size_t at = space + 1;
  const bool volume = at < name.size() && name[at] == 'v';
  if (volume) ++at;
  if (at >= name.size() || !isdigit(static_cast<unsigned char>(name[at]))) return out;
  if (name.find_first_not_of("0123456789.-", at) != std::string::npos) return out;
  out.key.kind = volume ? 0 : 1;
  out.key.number = static_cast<uint32_t>(std::min(strtod(name.c_str() + at, nullptr), 1e7) * 100 + 0.5);
  out.labelAt = space + 1;
  out.group = name.substr(0, space);
  return out;
}

// Where a reader is, from the name of the chapter ("Volume 12", "Chapter 47", "Chapter 1 to 4": its first), or else from the
// title of the book ("Berserk v12 (ch 70-79)"). False if neither says.
inline bool placeIn(const std::string& chapter, const std::string& title, Key& out) {
  std::string low;
  for (const char c : chapter) low += static_cast<char>(tolower(static_cast<unsigned char>(c)));
  uint8_t kind = 0;
  for (const char* word : {"volume ", "chapter "}) {
    const size_t at = low.find(word), number = at + strlen(word);
    if (at != std::string::npos && number < low.size() && isdigit(static_cast<unsigned char>(low[number]))) {
      out = {kind, static_cast<uint32_t>(std::min(strtod(low.c_str() + number, nullptr), 1e7) * 100 + 0.5)};
      return true;
    }
    ++kind;
  }
  const Parsed parsed = parseName(title + ".bmp");
  out = parsed.key;
  return parsed.labelAt != 0;
}

// The covers and chapter art that belong to a place in a series: the volume the chapter is in if its picture says so
// ("v12 (ch 70-79)"), else the art of this chapter or the last before it: of a chapter, or a volume. Never of a later one.
// list: the paths of all sleep pictures, one per line.
inline std::vector<std::string> artAt(const std::string& list, const std::string& series, const Key& place) {
  static constexpr char ROOT[] = "/sleep/";
  constexpr size_t ROOT_LEN = sizeof(ROOT) - 1;
  std::vector<std::string> art;
  uint32_t best = 0;
  bool volume = false;  // found the volume of a chapter
  for (size_t at = 0; at < list.size();) {
    const size_t end = std::min(list.find('\n', at), list.size()), from = at;
    at = end + 1;
    // Cheap checks first: there may be thousands.
    if (list.compare(from, ROOT_LEN, ROOT) != 0 || strncasecmp(list.c_str() + from + ROOT_LEN, series.c_str(), series.size()) != 0) continue;
    const std::string file = list.substr(from + ROOT_LEN, end - from - ROOT_LEN);
    if (file.find('/') != std::string::npos) continue;
    const Parsed parsed = parseName(file);
    if (parsed.labelAt == 0 || strcasecmp(parsed.group.c_str(), series.c_str()) != 0) continue;
    bool inVolume = false;
    uint32_t start = parsed.key.number;  // counted like the place: a volume starts at its first chapter
    if (parsed.key.kind != place.kind) {
      const size_t range = file.rfind(" (ch ");
      if (parsed.key.kind != 0 || range == std::string::npos) continue;
      char* rest = nullptr;
      const double first = strtod(file.c_str() + range + 5, &rest);
      const double last = *rest == '-' ? strtod(rest + 1, nullptr) : first;
      start = static_cast<uint32_t>(first * 100 + 0.5);
      inVolume = place.number >= start && place.number < (last + 1) * 100;  // 79.5 is still in "70-79"
    }
    if (place.number < start || (volume && !inVolume)) continue;
    if (art.empty() || (inVolume && !volume) || best < start) {
      art.clear();
      best = start;
    } else if (start < best) {
      continue;
    }
    volume |= inVolume;
    art.push_back(list.substr(from, end - from));
  }
  return art;
}

// Made with "Create sleep screen": "Berserk v01 p0012 light.bmp" in the folder Berserk. Other files there were added.
inline bool madeHere(const std::string& file, const std::string& folder) {
  std::string name = stem(file);
  static constexpr char LIGHT[] = " light";
  constexpr size_t LIGHT_LEN = sizeof(LIGHT) - 1;
  if (name.size() > LIGHT_LEN && name.compare(name.size() - LIGHT_LEN, LIGHT_LEN, LIGHT) == 0) name.resize(name.size() - LIGHT_LEN);
  const size_t page = name.rfind(" p");
  return page != std::string::npos && name.size() - page >= 5 && name.find_first_not_of("0123456789", page + 2) == std::string::npos &&
         strncasecmp(name.c_str(), folder.c_str(), folder.size()) == 0;
}

// What is chosen for one series. Without an entry everything is on.
struct Series {
  std::string name;
  bool off = false;  // the covers; keeps the rule for when it is turned on again
  Rule rule = Rule::All;
  uint32_t count = 0;    // Last, First
  std::string from, to;  // Range: file names, so it still works when one of them is gone
  bool savedOff = false;
  std::vector<std::string> plus, minus;  // single pictures that differ from the rule

  bool isDefault() const { return !off && rule == Rule::All && !savedOff && plus.empty() && minus.empty(); }
};

struct Choices {
  std::vector<Series> series;
  bool customOff = false;  // the switch above all custom covers: off hides them, whatever is chosen per series

  const Series* find(const std::string& name) const {
    for (const auto& s : series) {
      if (s.name == name) return &s;
    }
    return nullptr;
  }
  // The switch of a custom cover: a file in the folder of a series. The same answer as Pool::apply() and All::counts() give.
  bool customOn(const std::string& folder, const std::string& file) const {
    if (customOff) return false;
    for (const auto& s : series) {
      if (strcasecmp(s.name.c_str(), folder.c_str()) != 0) continue;
      const auto& others = s.savedOff ? s.plus : s.minus;
      return s.savedOff == (std::find(others.begin(), others.end(), file) != others.end());
    }
    return true;
  }
  Series& get(const std::string& name) {
    for (auto& s : series) {
      if (s.name == name) return s;
    }
    series.emplace_back();
    series.back().name = name;
    return series.back();
  }

  std::string text() const {
    std::string out;
    for (const auto& s : series) {
      if (s.isDefault()) continue;
      out += "series\t" + s.name + "\t" + (s.off ? "off" : "on") + "\t";
      switch (s.rule) {
        case Rule::All: out += "all"; break;
        case Rule::None: out += "none"; break;
        case Rule::Last: out += "last " + std::to_string(s.count); break;
        case Rule::First: out += "first " + std::to_string(s.count); break;
        case Rule::Range: out += "range"; break;
      }
      out += std::string("\t") + (s.savedOff ? "saved off" : "saved on") + "\n";
      if (s.rule == Rule::Range) out += "range\t" + s.from + "\t" + s.to + "\n";
      for (const auto& f : s.plus) out += "+\t" + f + "\n";
      for (const auto& f : s.minus) out += "-\t" + f + "\n";
    }
    return out;
  }

  void parse(const std::string& in) {
    series.clear();
    Series* current = nullptr;
    for (size_t at = 0; at < in.size();) {
      size_t end = in.find('\n', at);
      if (end == std::string::npos) end = in.size();
      std::string line = in.substr(at, end - at);
      at = end + 1;
      if (!line.empty() && line.back() == '\r') line.pop_back();
      std::vector<std::string> f;
      for (size_t from = 0;;) {
        const size_t tab = line.find('\t', from);
        f.push_back(line.substr(from, tab == std::string::npos ? tab : tab - from));
        if (tab == std::string::npos) break;
        from = tab + 1;
      }
      if (f[0] == "series" && f.size() >= 5) {
        current = &get(f[1]);
        current->off = f[2] == "off";
        current->savedOff = f[4] == "saved off";
        const auto number = [&f](size_t skip) { return static_cast<uint32_t>(strtoul(f[3].c_str() + skip, nullptr, 10)); };
        if (f[3] == "none") {
          current->rule = Rule::None;
        } else if (f[3].compare(0, 5, "last ") == 0) {
          current->rule = Rule::Last;
          current->count = number(5);
        } else if (f[3].compare(0, 6, "first ") == 0) {
          current->rule = Rule::First;
          current->count = number(6);
        }
      } else if (f[0] == "range" && f.size() >= 3 && current) {
        current->rule = Rule::Range;
        current->from = f[1];
        current->to = f[2];
      } else if (f[0] == "+" && f.size() >= 2 && current) {
        current->plus.push_back(f[1]);
      } else if (f[0] == "-" && f.size() >= 2 && current) {
        current->minus.push_back(f[1]);
      }
    }
  }
};

struct Picture {
  uint32_t nameAt;  // in Pool::names
  Key key;
  uint16_t group;
  uint8_t root;  // which folder it is in
  bool saved;    // in a folder named after the series: made with "Create sleep screen", or added from elsewhere
  bool on;
  uint32_t titleAt;  // in Pool::names; 0: the title is in the file name
  bool made;         // saved, with "Create sleep screen"
};

struct Group {
  std::string name;
  size_t begin = 0, saved = 0, end = 0;  // covers: begin..saved, saved pages: saved..end
  size_t made = 0;                       // of the saved pages: added ones saved..made, made here made..end
};

struct Pool {
  bool ebooks = false;
  Choices choices;
  std::string names;  // all file names in one block: a thousand small strings would eat the internal memory
  std::vector<Picture> pictures;
  std::vector<Group> groups;

  const char* name(const Picture& p) const { return names.c_str() + p.nameAt; }

  // folder: "" for a picture right in the sleep folder.
  void add(const std::string& file, const std::string& folder, uint8_t root) {
    put(folder.empty() ? parseName(file) : Parsed{folder, 0, {}}, file, root, !folder.empty(),
        !folder.empty() && madeHere(file, folder));
  }

  // An EPUB on the card. series: see mangapage::bookSeries(); books with the same one are a group.
  void addEpub(const std::string& path, const std::string& title, const std::string& series = "") {
    const size_t before = pictures.size();
    put(Parsed{series.empty() ? title : series, 0, {}}, path, EPUB, false);
    if (pictures.size() == before) return;
    pictures.back().titleAt = static_cast<uint32_t>(names.size());
    names.append(title.c_str(), title.size() + 1);
  }

  // One of your own: each has its own switch, like an ebook, or an album has. album: "" for none.
  void addMine(const std::string& path, const std::string& album) {
    const std::string title = stem(path.substr(path.rfind('/') + 1));
    const size_t before = pictures.size();
    put(Parsed{album.empty() ? title : album, 0, {}}, path, PATH, false);
    if (pictures.size() == before) return;
    pictures.back().titleAt = static_cast<uint32_t>(names.size());
    names.append(title.c_str(), title.size() + 1);
  }

  // folder: the name of the folder inside the sleep folder, "" for none.
  void addHidden(const std::string& path, const std::string& folder) {
    const auto shown = [](const std::string& s) { return s.size() > 1 && s[0] == '.' ? s.substr(1) : s; };
    const std::string file = shown(path.substr(path.rfind('/') + 1));
    Parsed parsed = parseName(file);
    const bool number = parsed.labelAt != 0 && folder.empty();
    if (!folder.empty()) parsed.group = shown(folder);
    const size_t before = pictures.size();
    put(parsed, path, PATH, false);
    if (pictures.size() == before || number) return;  // with a number: "Chapter 12", like the others
    pictures.back().titleAt = static_cast<uint32_t>(names.size());
    names.append(stem(file).c_str(), stem(file).size() + 1);
  }

  void put(const Parsed& parsed, const std::string& file, uint8_t root, bool saved, bool made = false) {
    size_t g = groups.size();
    if (!pictures.empty() && groups[pictures.back().group].name == parsed.group) {
      g = pictures.back().group;
    } else {
      for (g = 0; g < groups.size() && groups[g].name != parsed.group; ++g) {
      }
    }
    if (g == groups.size()) {
      if (g == UINT16_MAX) return;
      groups.emplace_back();
      groups.back().name = parsed.group;
    }
    pictures.push_back({static_cast<uint32_t>(names.size()), parsed.key, static_cast<uint16_t>(g), root, saved, true, 0, made});
    names.append(file.c_str(), file.size() + 1);
  }

  // After the last add(): series by name, their covers in reading order, then their saved pages.
  void arrange() {
    std::vector<uint16_t> order(groups.size()), place(groups.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = static_cast<uint16_t>(i);
    const auto lower = [](const std::string& a, const std::string& b) {
      const int c = strcasecmp(a.c_str(), b.c_str());
      return c != 0 ? c < 0 : a < b;
    };
    std::sort(order.begin(), order.end(), [&](uint16_t a, uint16_t b) {
      const bool otherA = groups[a].name == OTHER, otherB = groups[b].name == OTHER;
      return otherA != otherB ? otherB : lower(groups[a].name, groups[b].name);
    });
    std::vector<Group> sorted;
    for (size_t i = 0; i < order.size(); ++i) {
      place[order[i]] = static_cast<uint16_t>(i);
      sorted.push_back(std::move(groups[order[i]]));
    }
    groups = std::move(sorted);
    for (auto& p : pictures) p.group = place[p.group];
    std::sort(pictures.begin(), pictures.end(), [this](const Picture& a, const Picture& b) {
      if (a.group != b.group) return a.group < b.group;
      if (a.saved != b.saved) return b.saved;
      if (a.made != b.made) return b.made;
      if (a.key < b.key || b.key < a.key) return a.key < b.key;
      const int c = strcmp(name(a), name(b));
      return c != 0 ? c < 0 : a.root < b.root;
    });
    size_t at = 0;
    for (size_t g = 0; g < groups.size(); ++g) {
      groups[g].begin = at;
      while (at < pictures.size() && pictures[at].group == g && !pictures[at].saved) ++at;
      groups[g].saved = at;
      while (at < pictures.size() && pictures[at].group == g && !pictures[at].made) ++at;
      groups[g].made = at;
      while (at < pictures.size() && pictures[at].group == g) ++at;
      groups[g].end = at;
    }
    apply();
  }

  // What the rule alone says about picture i.
  bool byRule(const Group& g, const Series* s, size_t i) const {
    if (!s) return true;
    if (i >= g.saved) return !s->savedOff;
    const size_t at = i - g.begin, count = g.saved - g.begin;
    switch (s->rule) {
      case Rule::None: return false;
      case Rule::Last: return at + s->count >= count;
      case Rule::First: return at < s->count;
      case Rule::Range: {
        const Key from = parseName(s->from).key, to = parseName(s->to).key, key = pictures[i].key;
        return !(key < from) && !(to < key);
      }
      default: return true;
    }
  }

  // Were single covers chosen that differ from the rule? (Custom covers don't count.)
  bool coversDiffer(size_t g) const {
    const Series* s = choices.find(groups[g].name);
    if (!s || s->off) return false;
    for (size_t i = groups[g].begin; i < groups[g].saved; ++i) {
      if (pictures[i].on != byRule(groups[g], s, i)) return true;
    }
    return false;
  }

  void apply(size_t g) {
    const Group& group = groups[g];
    const Series* s = choices.find(group.name);
    const auto has = [](const std::vector<std::string>& list, const char* file) {
      return std::any_of(list.begin(), list.end(), [file](const std::string& f) { return f == file; });
    };
    for (size_t i = group.begin; i < group.end; ++i) {
      Picture& p = pictures[i];
      if (s && s->off && !p.saved) {
        p.on = false;
        continue;
      }
      p.on = byRule(group, s, i);
      if (!s) continue;
      if (p.on ? has(s->minus, name(p)) : has(s->plus, name(p))) p.on = !p.on;
    }
  }
  void apply() {
    for (size_t g = 0; g < groups.size(); ++g) apply(g);
  }

  size_t countOn(size_t from, size_t to) const {
    return static_cast<size_t>(
        std::count_if(pictures.begin() + from, pictures.begin() + to, [](const Picture& p) { return p.on; }));
  }
  size_t picturesOn() const { return countOn(0, pictures.size()); }

  // --- changes; each keeps the pictures' on flags up to date ---

  // saved: forget single choices of saved pages, otherwise of covers.
  void forgetSingles(const Group& g, Series& s, bool saved) {
    const auto drop = [&](std::vector<std::string>& list) {
      list.erase(std::remove_if(list.begin(), list.end(),
                                [&](const std::string& f) {
                                  bool isSaved = false;
                                  for (size_t i = g.saved; i < g.end && !isSaved; ++i) isSaved = f == name(pictures[i]);
                                  return isSaved == saved;
                                }),
                 list.end());
    };
    drop(s.plus);
    drop(s.minus);
  }

  void setRule(size_t g, Rule rule, uint32_t count = 0, const std::string& from = "", const std::string& to = "") {
    Series& s = choices.get(groups[g].name);
    forgetSingles(groups[g], s, false);
    s.off = false;
    s.rule = rule;
    s.count = count;
    s.from = from;
    s.to = to;
    apply(g);
  }

  void setSaved(size_t g, bool on) {
    Series& s = choices.get(groups[g].name);
    forgetSingles(groups[g], s, true);
    s.savedOff = !on;
    apply(g);
  }

  // The switch of a series: its covers, or its saved pages if there is nothing else.
  bool seriesOn(size_t g) const {
    const Group& group = groups[g];
    return group.saved > group.begin ? countOn(group.begin, group.saved) > 0 : countOn(group.saved, group.end) > 0;
  }
  void toggleSeries(size_t g) {
    const Group& group = groups[g];
    if (group.saved == group.begin) return setSaved(g, !seriesOn(g));
    if (seriesOn(g)) {
      choices.get(group.name).off = true;
      return apply(g);
    }
    choices.get(group.name).off = false;
    apply(g);
    if (!seriesOn(g)) setRule(g, Rule::All);  // nothing left to go back to
  }

  void setPicture(size_t i, bool on) {
    const size_t g = pictures[i].group;
    if (pictures[i].on == on) return;
    if (!pictures[i].saved && choices.get(groups[g].name).off) setRule(g, Rule::None);  // off: start from nothing
    Series& s = choices.get(groups[g].name);
    const std::string file = name(pictures[i]);
    for (auto* list : {&s.plus, &s.minus}) list->erase(std::remove(list->begin(), list->end(), file), list->end());
    if (byRule(groups[g], &s, i) != on) (on ? s.plus : s.minus).push_back(file);
    apply(g);
  }

  void setEverything(bool on) {
    choices = {};
    choices.customOff = !on;
    if (!on) {
      for (const auto& g : groups) {
        Series& s = choices.get(g.name);
        s.off = true;
      }
    }
    apply();
  }

  size_t count(bool saved) const {
    return static_cast<size_t>(
        std::count_if(pictures.begin(), pictures.end(), [saved](const Picture& p) { return p.saved == saved; }));
  }
  size_t kindOn(bool saved) const {
    return static_cast<size_t>(
        std::count_if(pictures.begin(), pictures.end(), [saved](const Picture& p) { return p.saved == saved && p.on; }));
  }
  // All covers, or all saved pages; the other kind keeps its choices.
  void setKind(bool saved, bool on) {
    for (size_t g = 0; g < groups.size(); ++g) {
      if (saved && groups[g].end > groups[g].saved) setSaved(g, on);
      if (saved || groups[g].saved == groups[g].begin) continue;
      setRule(g, Rule::All);
      if (on) continue;
      choices.get(groups[g].name).off = true;
      apply(g);
    }
  }

  // The file is gone: forget the picture, and its series if that was the last one.
  void erase(size_t i) {
    const size_t g = pictures[i].group;
    const std::string file = name(pictures[i]);
    Series& s = choices.get(groups[g].name);
    for (auto* list : {&s.plus, &s.minus}) list->erase(std::remove(list->begin(), list->end(), file), list->end());
    const bool saved = pictures[i].saved, made = pictures[i].made;
    pictures.erase(pictures.begin() + i);
    if (!saved) --groups[g].saved;
    if (!made) --groups[g].made;
    --groups[g].end;
    for (size_t k = g + 1; k < groups.size(); ++k) {
      --groups[k].begin;
      --groups[k].saved;
      --groups[k].made;
      --groups[k].end;
    }
    if (groups[g].end > groups[g].begin) return apply(g);
    groups.erase(groups.begin() + g);
    for (auto& p : pictures) {
      if (p.group > g) --p.group;
    }
  }

  // --- words for the menu ---

  // "Chapter 12", "Volume 36 (ch 316-324)", or what the file is called.
  std::string label(size_t i) const {
    const Picture& p = pictures[i];
    const std::string file = name(p), text = stem(file);
    if (p.titleAt != 0) return names.c_str() + p.titleAt;
    if (p.saved) {
      const std::string& series = groups[p.group].name;
      return text.size() > series.size() + 1 && text.compare(0, series.size() + 1, series + " ") == 0
                 ? text.substr(series.size() + 1)
                 : text;
    }
    const Parsed parsed = parseName(file);
    if (parsed.labelAt == 0) return text;
    std::string number = text.substr(parsed.labelAt);
    if (p.key.kind != 0) return "Chapter " + number;
    number.erase(0, 1);
    if (number.size() > 1 && number[0] == '0' && isdigit(static_cast<unsigned char>(number[1]))) number.erase(0, 1);
    return "Volume " + number;
  }

  // A series; an ebook that is the only one of its series goes by its own title.
  std::string groupLabel(size_t g) const {
    return ebooks && groups[g].end - groups[g].begin == 1 ? label(groups[g].begin) : groups[g].name;
  }

  // "From ... to ..." makes no sense without numbers in the names.
  bool numbered(size_t g) const {
    return groups[g].saved > groups[g].begin && pictures[groups[g].begin].key < pictures[groups[g].saved - 1].key;
  }

  std::string describe(size_t g) const {
    const Group& group = groups[g];
    const size_t covers = group.saved - group.begin;
    std::string out;
    if (ebooks && covers == 1) return out;  // the switch says it all
    if (covers > 0) {
      const size_t on = countOn(group.begin, group.saved);
      const Series* s = choices.find(group.name);
      const bool singles = coversDiffer(g);
      if (on == 0) {
        out = "Off";
      } else if (on == covers) {
        out = "All " + std::to_string(covers);
      } else {
        if (s && !singles && s->rule == Rule::Last) out = "Latest ";
        if (s && !singles && s->rule == Rule::First) out = "First ";
        out += std::to_string(on) + " of " + std::to_string(covers);
      }
    }
    return out;
  }
};

struct All {
  Pool manga, ebooks, mine, hidden;
  HiddenMode hiddenMode = HiddenMode::Off;

  Only only = Only::Nothing;

  // Does this kind of picture count now? (Its own switch comes on top of that.)
  bool counts(const Pool& pool, const bool saved) const {
    const Only kind = &pool == &ebooks ? Only::Ebooks : &pool == &mine ? Only::Mine : &pool == &hidden ? Only::Hidden : saved ? Only::Saved : Only::Manga;
    if (kind == Only::Saved && pool.choices.customOff) return false;
    return only == Only::Nothing ? kind != Only::Hidden || hiddenMode == HiddenMode::On : only == kind;
  }
  size_t picturesOn() const {
    size_t on = 0;
    for (const Pool* pool : {&manga, &ebooks, &mine, &hidden}) {
      for (const bool saved : {false, true}) {
        if (counts(*pool, saved)) on += pool->kindOn(saved);
      }
    }
    return on;
  }

  static constexpr const char* EBOOKS_LINE = "[ebooks]\n";
  static constexpr const char* MINE_LINE = "[pictures]\n";
  static constexpr const char* HIDDEN_LINE = "[hidden]\n";
  static constexpr const char* CUSTOM_OFF_LINE = "custom\toff\n";

  std::string text() const {
    std::string out = only == Only::Nothing ? "" : std::string("only\t") + ONLY_NAMES[static_cast<size_t>(only)] + "\n";
    if (manga.choices.customOff) out += CUSTOM_OFF_LINE;
    out += manga.choices.text() + EBOOKS_LINE + ebooks.choices.text() + MINE_LINE + mine.choices.text() + HIDDEN_LINE;
    if (hiddenMode == HiddenMode::On) out += "mode\ton\n";
    return out + hidden.choices.text();
  }
  void parse(const std::string& in) {
    const auto lineAt = [&in](const char* line) {  // only at the start of a line
      size_t at = in.find(line);
      while (at != std::string::npos && at > 0 && in[at - 1] != '\n') at = in.find(line, at + 1);
      return std::min(at, in.size());
    };
    const size_t h = lineAt(HIDDEN_LINE), m = std::min(lineAt(MINE_LINE), h), e = std::min(lineAt(EBOOKS_LINE), m);
    manga.choices.parse(in.substr(0, e));
    manga.choices.customOff = lineAt(CUSTOM_OFF_LINE) < e;
    ebooks.choices.parse(in.substr(e, m - e));
    mine.choices.parse(in.substr(m, h - m));
    const std::string rest = in.substr(h);
    hidden.choices.parse(rest);
    hiddenMode = rest.find("\nmode\ton\n") != std::string::npos ? HiddenMode::On : HiddenMode::Off;
    only = rest.find("\nmode\tonly\n") != std::string::npos ? Only::Hidden : Only::Nothing;  // how it was written at first
    for (size_t i = 1; i < sizeof(ONLY_NAMES) / sizeof(ONLY_NAMES[0]); ++i) {
      if (lineAt((std::string("only\t") + ONLY_NAMES[i] + "\n").c_str()) < e) only = static_cast<Only>(i);
    }
  }

  // One of the pictures that are on; at: 0 to picturesOn() - 1.
  const Picture* onAt(size_t at, const Pool*& from) const {
    for (const Pool* pool : {&manga, &ebooks, &mine, &hidden}) {
      for (const auto& picture : pool->pictures) {
        if (!picture.on || !counts(*pool, picture.saved) || at-- > 0) continue;
        from = pool;
        return &picture;
      }
    }
    return nullptr;
  }
};

}  // namespace sleeppics
