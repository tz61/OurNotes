#pragma once

#include <string>

#include "core/config.h"

namespace on::mobile::accounts {

// Each server's account has a library of its own on this device, in a directory of its own
// ("library", the first; "library-1a2b3c4d"): going from one to another shows that one's, and
// nothing of the one goes to the other. (One library synced with several in turn, as it was
// first made: what was deleted for good since the last turn came back with it, everywhere.)
//
// The one shown, a directory's name beside config.json
std::string libraryDir(const Config& config);
// At the start: the account there is from before 0.3.2 has the library there is
void adopt(Config& config);
// The id the account had here before, so that what was synced with it stays synced ("": none)
std::string idBefore(const Config& config, const SyncTarget& account);
// Shows `account`'s library: the one it has; else the one shown, if no account has that (used
// without a server until now); else a new, empty one. With what is remembered of each: what was
// read last, the last sync. True: it is another than the one shown.
bool show(Config& config, const SyncTarget& account);

// Whether show() would give `account` the library shown now, which no account has had until then
bool takesShown(const Config& config, const SyncTarget& account);

} // namespace on::mobile::accounts
