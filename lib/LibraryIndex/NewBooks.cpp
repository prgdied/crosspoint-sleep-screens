#include "NewBooks.h"

#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>

namespace library {
namespace {
constexpr char NEW_BOOKS_PATH[] = "/.crosspoint/library-new.bin";

void write(const NewBook* books, const size_t count) {
  if (count == 0) {
    Storage.remove(NEW_BOOKS_PATH);
    return;
  }
  HalFile file;
  const size_t bytes = count * sizeof(NewBook);
  if (!Storage.openFileForWrite("LIBNEW", NEW_BOOKS_PATH, file)) return;
  if (file.write(reinterpret_cast<const uint8_t*>(books), bytes) != bytes) LOG_ERR("LIBNEW", "cannot write new books");
  file.close();
}
}  // namespace

size_t readNewBooks(NewBook* out) {
  if (!Storage.exists(NEW_BOOKS_PATH)) return 0;
  HalFile file;
  if (!Storage.openFileForRead("LIBNEW", NEW_BOOKS_PATH, file)) return 0;
  const int bytes = file.read(reinterpret_cast<uint8_t*>(out), MAX_NEW_BOOKS * sizeof(NewBook));
  file.close();
  return bytes > 0 ? static_cast<size_t>(bytes) / sizeof(NewBook) : 0;
}

void addNewBooks(const uint64_t* newestFirst, const size_t count) {
  if (count == 0) return;
  NewBook before[MAX_NEW_BOOKS], now[MAX_NEW_BOOKS];
  const size_t beforeCount = readNewBooks(before);
  size_t n = 0;
  for (size_t i = 0; i < count && n < MAX_NEW_BOOKS; ++i) now[n++] = {newestFirst[i], 0};
  const size_t added = n;
  for (size_t i = 0; i < beforeCount && n < MAX_NEW_BOOKS; ++i) {
    const bool again = std::any_of(now, now + added, [&](const NewBook& b) { return b.pathHash == before[i].pathHash; });
    if (!again) now[n++] = before[i];
  }
  write(now, n);
}

void newBookOpened(const uint64_t pathHash, const int position, const size_t limit) {
  NewBook books[MAX_NEW_BOOKS];
  const size_t count = readNewBooks(books);
  size_t n = 0;
  bool changed = false;
  for (size_t i = 0; i < count; ++i) {
    NewBook book = books[i];
    if (book.pathHash == pathHash) {
      changed = true;
      continue;
    }
    if (position < 0 || static_cast<uint64_t>(position) >= book.below) {
      ++book.below;
      changed = true;
      if (book.below >= limit) continue;
    }
    books[n++] = book;
  }
  if (changed) write(books, n);
}

size_t placeNewBooks(const NewBook* books, const bool* show, const size_t count, const size_t opened, uint8_t* out) {
  size_t n = 0, next = 0;
  for (size_t above = 0; above <= opened; ++above) {
    for (; next < count && (above == opened || books[next].below <= above); ++next) {
      if (show[next]) out[n++] = static_cast<uint8_t>(opened + next);
    }
    if (above < opened) out[n++] = static_cast<uint8_t>(above);
  }
  return n;
}

}  // namespace library
