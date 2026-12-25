#pragma once

#include <atomic>
#include <memory>

#include "core/sync/protocol.h"

namespace httplib {
class Client;
}

namespace on::sync {

// Client for an ournotesd server. baseUrl is "http://host:port" or, behind a reverse
// proxy, e.g. "https://example.org/ournotes". Not thread-safe: use one instance
// from one thread at a time. Errors are SyncError with the HTTP status, or
// status 0 for network/IO errors and cancellation.
class HttpTransport : public Transport {
public:
    HttpTransport(const std::string& baseUrl, const std::string& token, bool verifyTls = true);
    ~HttpTransport() override;
    HttpTransport(const HttpTransport&) = delete;
    HttpTransport& operator=(const HttpTransport&) = delete;

    // Exchanges credentials for a token (store it; the password is not needed again).
    static std::string login(const std::string& baseUrl, const std::string& username, const std::string& password,
                             const std::string& device, bool verifyTls = true);
    // Signs in with a code that another device has asked for (core/login_link.h), once.
    struct SignedIn {
        std::string token, username;
    };
    static SignedIn loginWithCode(const std::string& baseUrl, const std::string& code, const std::string& device, bool verifyTls = true);
    // Such a code, for another device of this user.
    struct LoginCode {
        std::string code, username;
        int seconds = 0;  // that it is good for
    };
    LoginCode loginCode();
    void logout();   // revokes this transport's token
    Json me();       // {"username", "admin"}

    Json info() override;
    std::vector<RemoteLibrary> libraries() override;
    RemoteLibrary ensureLibrary(const std::string& uid, const std::string& name, const std::string& type) override;
    void deleteLibrary(const std::string& uid) override;
    ChangesPage changes(const std::string& uid, int64_t since, const std::string& cursor, int limit) override;
    PushResult push(const std::string& uid, const std::vector<PushObject>& objects) override;

    std::vector<FileInfo> files(const std::string& uid) override;
    FileInfo download(const std::string& uid, const std::string& key, const fs::path& dest,
                      const ProgressFn& progress = {}) override;
    FileInfo upload(const std::string& uid, const std::string& key, const fs::path& src, const FileInfo& meta,
                    const ProgressFn& progress = {}) override;
    std::optional<LibrariesState> awaitLibraries(const std::string& known, int wait) override;
    void abort() override;  // (the one call that may come from another thread)
    std::optional<Json> status() override;
    struct Translated {
        std::string text;
        std::string source;  // the language it was in
    };
    // The server's key for Google (sync/google_service.h). For those who ask Google themselves:
    // sync/google_access.h.
    struct GoogleKey {
        std::string key, id;
    };
    std::optional<GoogleKey> googleKey();  // nullopt: it has none, or is from before 0.3.8
    // Another in its place, for every device: {since, translate: {works, why}, speech: {works, why}}.
    // SyncError 422: Google does not know it, and the one before stays.
    Json setGoogleKey(const std::string& key);
    void removeGoogleKey();
    // Counts what Google is asked with it: {key: its id, used, limit}; SyncError 429: used up
    std::optional<Json> useGoogleKey(const std::string& use, int64_t characters);
    // By the server with its key; nullopt: it has none, or is from before 0.3.5
    std::optional<Translated> translate(const std::string& text, const std::string& target);

private:
    std::string apiPath(const std::string& path) const;
    std::string libraryPath(const std::string& uid, const std::string& rest = {}) const;
    Json request(const char* method, const std::string& path, const Json* body = nullptr);
    void someoneWaits();  // not as long as for a sync

    std::string baseUrl_;
    std::string prefix_;  // reverse-proxy path prefix without trailing '/', may be empty
    std::unique_ptr<httplib::Client> client_;
    std::atomic<bool> aborted_{false};
};

} // namespace on::sync
