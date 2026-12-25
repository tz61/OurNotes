#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "core/config.h"
#include "sync/google_service.h"

namespace on::sync {

class HttpTransport;

// For a client that asks Google itself, with the key of the ournotesd server it is signed in to:
//
//   GoogleAccess google(target);
//   auto key = google.reserve(GoogleUse::Speech, googleCharacters(text));   // nullopt: no key there
//   ... ask Google with *key ...
//   when nothing came of it:                google.giveBack(GoogleUse::Speech, n);
//   when Google does not take the key:      if (google.refused(*key)) reserve and ask once more
//
// The server counts for every device before Google is asked, so none goes over the month's limit.
// The key is fetched when it is first needed, and again when the server has another one by then. It
// is kept in memory only: a device that is signed out has it no longer once the app has ended.
//
// Every call goes to the server: from a worker thread. One object may be used by several.
class GoogleAccess {
public:
    explicit GoogleAccess(SyncTarget server);  // one of kind "remote"
    ~GoogleAccess();

    // The key to ask Google with, `characters` (googleCharacters) counted. nullopt: the server has
    // none, or is from before 0.3.8. SyncError 429: the month's are used up; 0: out of reach.
    std::optional<std::string> reserve(GoogleUse use, int64_t characters);
    void giveBack(GoogleUse use, int64_t characters);  // (never throws)
    // Google did not take this one. True: the server has another by now, worth a try.
    bool refused(const std::string& key);

    struct Usage {
        int64_t used = 0, limit = 0;
    };
    Usage usage() const;  // as the server said with the last reserve()

private:
    HttpTransport& server();
    std::optional<std::string> key(const std::string& id);
    const SyncTarget target_;
    std::unique_ptr<HttpTransport> server_;
    Usage usage_;
    mutable std::mutex mutex_;
};

} // namespace on::sync
