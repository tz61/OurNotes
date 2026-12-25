#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <httplib.h>

#include "core/config.h"
#include "sync/google_service.h"
#include "sync/http_transport.h"
#include "sync/server_api.h"
#include "sync/store.h"

// Servers for the apps' tests: an ournotesd in this process, and one that stands in for Google.
namespace on::test {

struct Listener {
    httplib::Server http;
    std::thread thread;
    std::string url;
    void start()
    {
        int port = http.bind_to_any_port("127.0.0.1");
        thread = std::thread([this] { http.listen_after_bind(); });
        http.wait_until_ready();
        url = "http://127.0.0.1:" + std::to_string(port);
    }
    void stop()
    {
        http.stop();
        if (thread.joinable())
            thread.join();
    }
};

// Google, for everything that asks it as long as this is there: no test asks the real one. It takes
// `good` keys, from the devices as `fromHere` says; the server beside it counts as elsewhere, by
// asking with a service of its own (see Ournotesd).
struct FakeGoogle {
    std::atomic<bool> fromHere{true};   // else: the key is restricted to other addresses
    std::atomic<bool> away{false};      // else: no connection
    std::atomic<int> translated{0};
    sync::GoogleAddresses before = sync::googleAddresses();
    Listener web;
    std::mutex mutex;
    std::string good = "good-key-1";

    FakeGoogle()
    {
        auto takes = [this](const httplib::Request& req, httplib::Response& res) {
            std::string key = req.get_header_value("X-goog-api-key"), wanted;
            {
                std::lock_guard lock(mutex);
                wanted = good;
            }
            auto refuse = [&](int status, const std::string& message, const std::string& reason) {
                res.status = status;
                res.set_content(Json{{"error", {{"message", message}, {"details", Json::array({Json{{"reason", reason}}})}}}}.dump(), "application/json");
                return false;
            };
            if (away)
                return refuse(503, "Try again later.", "");
            if (key != wanted)
                return refuse(400, "API key not valid. Please pass a valid API key.", "API_KEY_INVALID");
            if (!fromHere)
                return refuse(403, "The provided API key has an IP address restriction.", "API_KEY_IP_ADDRESS_BLOCKED");
            return true;
        };
        web.http.Post("/language/translate/v2", [this, takes](const httplib::Request& req, httplib::Response& res) {
            if (!takes(req, res))
                return;
            ++translated;
            auto j = Json::parse(req.body, nullptr, false);
            res.set_content(Json{{"data", {{"translations", Json::array({Json{{"translatedText", jstr(j, "target") + " of " + jstr(j, "q")},
                                                                               {"detectedSourceLanguage", "en"}}})}}}}.dump(),
                            "application/json");
        });
        web.http.Get("/v1/voices", [takes](const httplib::Request& req, httplib::Response& res) {
            if (takes(req, res))
                res.set_content("{\"voices\":[]}", "application/json");
        });
        web.start();
        sync::googleAddresses() = {web.url, web.url};
    }
    ~FakeGoogle()
    {
        sync::googleAddresses() = before;
        web.stop();
    }
};

struct Ournotesd {
    fs::path dir;
    sync::Store store;
    std::shared_ptr<sync::GoogleService> google;
    Listener web;
    sync::ApiServer api;
    static sync::ServerOptions with(std::shared_ptr<sync::GoogleService> google)
    {
        sync::ServerOptions o;
        o.google = std::move(google);
        return o;
    }
    // `ask`: how the server itself asks Google
    explicit Ournotesd(const fs::path& where, sync::GoogleService::Ask ask = {}, sync::GoogleService::AskSpeech speech = {})
        : dir(where), store(where / "store"), google(std::make_shared<sync::GoogleService>(where, std::move(ask), std::move(speech))),
          api(store, with(google))
    {
        store.createUser("ada", "secret-word");
        api.mount(web.http);
        web.start();
    }
    ~Ournotesd()
    {
        api.stop();
        web.stop();
    }
    SyncTarget target(const std::string& device = "device")
    {
        SyncTarget t;
        t.id = "t";
        t.kind = "remote";
        t.url = web.url;
        t.name = "127.0.0.1";
        t.username = "ada";
        t.token = store.createToken("ada", device);
        return t;
    }
};

} // namespace on::test
