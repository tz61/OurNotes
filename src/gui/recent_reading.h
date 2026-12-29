#pragma once

#include <QString>

#include <cstdint>
#include <string>
#include <vector>

#include "core/util.h"

namespace on::gui {

// What was read last in a library, for "Continue Reading": PDFs, and notes filed under no item
// (one under an item is read with its paper). What was read on this device is kept in its
// settings, at `list` ("/reading/recent", a phone's "/mobile/recent"); what was read on the
// others is known by the reading time they sync.
struct RecentRead {
    std::string key;
    bool note = false;
    int64_t time = 0;          // when last, seconds since the epoch
    int page = -1, pages = 0;  // of a PDF: where (from 0), and of how many; -1, 0: not known
    int at = 0;                // of a note: how far down, as it was given to rememberNote
    QString title, by;         // (its item's), its authors in short
    QString words;             // of a note: what follows its title, a sheet of it
    fs::path file;             // of a PDF: where it is, or would be

    double progress() const;  // 0 to 1; -1: not known
};

void rememberPdf(const char* list, int64_t libraryId, const std::string& key, int page, int pages);
void rememberNote(const char* list, int64_t libraryId, const std::string& key, int at);  // (under an item: not)
std::vector<RecentRead> recentlyRead(const char* list, int64_t libraryId);  // the last first, at most 12

} // namespace on::gui
