#include "formats/updates.h"

#include <algorithm>
#include <vector>

#include "core/json.h"
#include "core/util.h"
#include "formats/http.h"
#include "formats/metadata.h"

namespace on::formats {

namespace {

constexpr time_t kTimeoutSeconds = 15;
constexpr const char* kReleases = "https://github.com/tz61/OurNotes/releases";

// The numbers of a version; empty if it is none.
std::vector<int> numbers(const std::string& version)
{
    std::vector<int> out;
    size_t i = !version.empty() && version[0] == 'v' ? 1 : 0;
    while (true) {
        size_t start = i;
        int n = 0;
        for (; i < version.size() && version[i] >= '0' && version[i] <= '9' && i - start < 9; ++i)
            n = n * 10 + (version[i] - '0');
        if (i == start)
            return {};
        out.push_back(n);
        if (i == version.size())
            return out;
        if (version[i++] != '.')
            return {};
    }
}

} // namespace

bool isNewerVersion(const std::string& a, const std::string& b)
{
    auto x = numbers(a), y = numbers(b);
    if (x.empty() || y.empty())
        return false;
    auto size = std::max(x.size(), y.size());
    x.resize(size);
    y.resize(size);
    return x > y;
}

Release parseLatestRelease(const std::string& body)
{
    auto j = Json::parse(body, nullptr, false);
    auto tag = j.is_object() ? jstr(j, "tag_name") : std::string();
    if (numbers(tag).empty())
        throw MetadataError("GitHub named no release of OurNotes.");
    if (auto files = j.find("assets"); files == j.end() || !files->is_array() || files->empty())
        throw MetadataError("The latest release of OurNotes has no files yet.");
    Release r;
    r.version = tag[0] == 'v' ? tag.substr(1) : tag;
    r.page = std::string(kReleases) + "/tag/" + tag;
    return r;
}

Release latestRelease()
{
#ifndef CPPHTTPLIB_OPENSSL_SUPPORT
    throw MetadataError("HTTPS is unavailable: this build of OurNotes was compiled without OpenSSL, so it cannot "
                        "look for updates.");
#else
    httplib::Client cli("https://api.github.com");
    cli.set_connection_timeout(kTimeoutSeconds);
    cli.set_read_timeout(kTimeoutSeconds);
    cli.set_write_timeout(kTimeoutSeconds);
    cli.set_follow_location(true);  // (a repository renamed)
    httplib::Headers headers = {{"User-Agent", userAgent()}, {"Accept", "application/vnd.github+json"}};
    auto res = cli.Get("/repos/tz61/OurNotes/releases/latest", headers);
    if (!res)
        throwNetworkError(res.error(), "api.github.com");
    if (res->status != 200)
        throw MetadataError("GitHub returned an error (HTTP " + std::to_string(res->status) + ").");
    return parseLatestRelease(res->body);
#endif
}

} // namespace on::formats
