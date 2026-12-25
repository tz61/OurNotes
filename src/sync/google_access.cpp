#include "sync/google_access.h"

#include <map>

#include "sync/http_transport.h"

namespace on::sync {

namespace {

// The servers' keys, by their address and the account
struct Known {
    std::mutex mutex;
    std::map<std::string, HttpTransport::GoogleKey> keys;
};
Known& known()
{
    static Known k;
    return k;
}

std::string accountOf(const SyncTarget& t) { return t.url + "\n" + t.username + "\n" + t.token; }

} // namespace

GoogleAccess::GoogleAccess(SyncTarget server) : target_(std::move(server)) {}

GoogleAccess::~GoogleAccess() = default;

HttpTransport& GoogleAccess::server()
{
    if (!server_)
        server_ = std::make_unique<HttpTransport>(target_.url, target_.token, target_.verifyTls);
    return *server_;
}

// The one the server has, called `id` (empty: whichever it is)
std::optional<std::string> GoogleAccess::key(const std::string& id)
{
    auto& k = known();
    if (!id.empty()) {
        std::lock_guard lock(k.mutex);
        if (auto it = k.keys.find(accountOf(target_)); it != k.keys.end() && it->second.id == id)
            return it->second.key;
    }
    auto fetched = server().googleKey();
    std::lock_guard lock(k.mutex);
    if (!fetched) {
        k.keys.erase(accountOf(target_));
        return std::nullopt;
    }
    k.keys[accountOf(target_)] = *fetched;
    return fetched->key;
}

std::optional<std::string> GoogleAccess::reserve(GoogleUse use, int64_t characters)
{
    std::lock_guard lock(mutex_);
    auto said = server().useGoogleKey(googleUseName(use), characters);
    if (!said)
        return std::nullopt;
    usage_ = {jint(*said, "used"), jint(*said, "limit")};
    try {
        if (auto k = key(jstr(*said, "key")))
            return k;
    } catch (const SyncError&) {
        try {
            server().useGoogleKey(googleUseName(use), -characters);
        } catch (const SyncError&) {
        }
        throw;
    }
    return std::nullopt;
}

void GoogleAccess::giveBack(GoogleUse use, int64_t characters)
{
    std::lock_guard lock(mutex_);
    try {
        if (auto said = server().useGoogleKey(googleUseName(use), -characters))
            usage_ = {jint(*said, "used"), jint(*said, "limit")};
    } catch (const std::exception&) {  // (counted for nothing: no harm)
    }
}

bool GoogleAccess::refused(const std::string& key)
{
    std::lock_guard lock(mutex_);
    try {
        auto now = this->key({});
        return now && *now != key;
    } catch (const std::exception&) {
        return false;
    }
}

GoogleAccess::Usage GoogleAccess::usage() const
{
    std::lock_guard lock(mutex_);
    return usage_;
}

} // namespace on::sync
