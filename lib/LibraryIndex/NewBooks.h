#pragma once
// Local addition: books that were added since the last look, so the Library can show them on top until they are opened.

#include <cstddef>
#include <cstdint>

namespace library {

constexpr size_t MAX_NEW_BOOKS = 16;

struct NewBook {
  uint64_t pathHash;  // clixPathHash of the complete path
  uint64_t below;     // how many recently opened books come before it: those opened after it was added
};

// Newest first; `out` has room for MAX_NEW_BOOKS. Returns how many there are.
size_t readNewBooks(NewBook* out);
void addNewBooks(const uint64_t* newestFirst, size_t count);
// A book was opened. `position`: where it was among the recently opened books, or -1. `limit`: how many of those are kept.
void newBookOpened(uint64_t pathHash, int position, size_t limit);

// The top of the Library's Recent list: 0..opened-1 stands for an opened book, opened + i for new book i. Leaves out new
// books with show[i] false. `out` has room for all; returns how many there are.
size_t placeNewBooks(const NewBook* books, const bool* show, size_t count, size_t opened, uint8_t* out);

}  // namespace library
