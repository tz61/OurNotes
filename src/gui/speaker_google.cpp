#include "gui/speaker_google.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QLocale>

#include <algorithm>
#include <condition_variable>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <thread>

#include "core/util.h"
#include "formats/speech.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/sound.h"
#include "gui/translation.h"
#include "sync/google_access.h"
#include "sync/http_transport.h"

namespace on::gui {

std::function<GoogleSpeaker::Access()> GoogleSpeaker::maker;

namespace {
constexpr int kThreads = 2;
constexpr size_t kKept = 60;  // sentences; some hundred kilobytes each at most
constexpr const char* kVoice = "/readAloud/voice";    // "system", else Google's if there is a key
constexpr const char* kVoices = "/readAloud/voices";  // of Google's: {"en": "en-US-Wavenet-F"}
constexpr const char* kServer = "/readAloud/server";  // {"url", "key"}: whether that one had a key when it was asked last

// The server that is synced with, if it is one that can have a key
std::optional<SyncTarget> serverInUse()
{
    auto* ctx = AppContext::tryGet();
    auto target = ctx ? ctx->config().activeTarget() : std::nullopt;
    return target && target->kind == "remote" ? target : std::nullopt;
}

void remember(const std::string& url, bool key)
{
    auto* ctx = AppContext::tryGet();
    if (!ctx)
        return;
    const Json now = {{"url", url}, {"key", key}};
    if (ctx->config().get(kServer, Json()) == now)
        return;
    ctx->config().set(kServer, now);
    ctx->config().save();
    emit ctx->googleVoicesChanged();
}

GoogleSpeaker::Access accessNow()
{
    if (GoogleSpeaker::maker)
        return GoogleSpeaker::maker();
    auto server = serverInUse();
    if (!server)
        return {};
    auto google = std::make_shared<sync::GoogleAccess>(*server);
    return {[google](int64_t n) { return google->reserve(sync::GoogleUse::Speech, n).value_or(std::string()); },
            [google](int64_t n) { google->giveBack(sync::GoogleUse::Speech, n); }, [google](const std::string& key) { return google->refused(key); }};
}
} // namespace

// Fetches sentences in threads of its own. They may outlive the speaker: one that waits for Google
// does not hold up the end of the program.
struct GoogleSpeaker::Shop : std::enable_shared_from_this<Shop> {
    struct Good {
        bool there = false;
        formats::Speech speech;
        std::string error;
    };
    using Request = formats::SpeechRequest;

    std::mutex mutex;
    std::condition_variable changed;
    GoogleSpeaker* speaker = nullptr;  // null: it is gone
    std::list<std::pair<std::string, Request>> wanted;
    std::set<std::string> fetching;
    std::map<std::string, Good> goods;
    std::deque<std::string> order;  // of the goods, the oldest first
    int threads = 0, idle = 0;
    const Access access = accessNow();
    const std::optional<SyncTarget> server = maker ? std::nullopt : serverInUse();
    const std::string origin = sync::googleAddresses().speech;

    static std::string nameOf(const Request& r) { return r.voice + "|" + std::to_string(r.rate) + "|" + r.text; }

    // (with the mutex)
    void want(const std::string& name, Request request)
    {
        if (auto it = goods.find(name); it != goods.end()) {
            if (it->second.there)
                return;
            goods.erase(it);  // (it failed: once more)
            order.erase(std::remove(order.begin(), order.end(), name), order.end());
        }
        if (fetching.count(name) || std::any_of(wanted.begin(), wanted.end(), [&](auto& w) { return w.first == name; }))
            return;
        wanted.push_back({name, std::move(request)});
        if (idle == 0 && threads < kThreads) {
            ++threads;
            std::thread([self = shared_from_this()] { self->serve(); }).detach();
        }
        changed.notify_one();
    }

    void serve()
    {
        formats::SpeechService service(origin);
        std::unique_lock lock(mutex);
        while (speaker) {
            if (wanted.empty()) {
                ++idle;
                changed.wait(lock, [&] { return !speaker || !wanted.empty(); });
                --idle;
                continue;
            }
            auto [name, request] = std::move(wanted.front());
            wanted.pop_front();
            fetching.insert(name);
            lock.unlock();
            Good good;
            try {
                good.speech = ask(service, request);
                good.there = true;
            } catch (const std::exception& e) {
                good.error = e.what();
            }
            lock.lock();
            fetching.erase(name);
            if (goods.emplace(name, std::move(good)).second)
                order.push_back(name);
            while (order.size() > kKept) {
                goods.erase(order.front());
                order.pop_front();
            }
            if (speaker)
                QMetaObject::invokeMethod(speaker, &GoogleSpeaker::go, Qt::QueuedConnection);
        }
        --threads;
    }

    formats::Speech ask(formats::SpeechService& service, const Request& request)
    {
        const auto n = formats::speechCharacters(request);
        for (bool again = false;; again = true) {
            const auto key = access.reserve ? access.reserve(n) : std::string();
            if (key.empty()) {
                if (server)
                    QMetaObject::invokeMethod(qApp, [url = server->url] { remember(url, false); }, Qt::QueuedConnection);
                throw Error(ss(tr("Your server has no key for Google's voices.")));
            }
            try {
                return service.ask(key, request);
            } catch (const formats::SpeechError& e) {
                access.giveBack(n);
                // (another device may have given the server a new one meanwhile)
                if (again || e.kind != formats::SpeechError::Key || !access.refused(key))
                    throw;
            } catch (...) {
                access.giveBack(n);
                throw;
            }
        }
    }
};

bool GoogleSpeaker::isAvailable()
{
    if (maker)
        return true;
    const auto server = serverInUse();
    if (!server)
        return false;
    const auto known = AppContext::get().config().get(kServer, Json());
    return known.is_object() && jstr(known, "url") == server->url && known.value("key", false);
}

void GoogleSpeaker::look(bool sometimes)
{
    static QElapsedTimer since;
    static std::string asked;
    const auto server = maker ? std::nullopt : serverInUse();
    if (!server || (sometimes && asked == server->url && since.isValid() && since.elapsed() < 10 * 60 * 1000))
        return;
    asked = server->url;
    since.start();
    std::thread([server = *server] {
        try {
            const auto status = sync::HttpTransport(server.url, server.token, server.verifyTls).status();
            const bool key = status && speechAllowance(*status);
            QMetaObject::invokeMethod(qApp, [url = server.url, key] { remember(url, key); }, Qt::QueuedConnection);
        } catch (const std::exception&) {  // (out of reach: as it was)
        }
    }).detach();
}

bool GoogleSpeaker::isWanted()
{
    auto* ctx = AppContext::tryGet();
    return !ctx || ctx->config().get(kVoice, "") != "system";
}

void GoogleSpeaker::setWanted(bool wanted)
{
    auto& ctx = AppContext::get();
    ctx.config().set(kVoice, wanted ? "google" : "system");
    ctx.config().save();
    emit ctx.readAloudVolumeChanged();  // (the one can be louder than the other)
}

namespace {
QString primaryOf(const QString& code) { return code.section('-', 0, 0); }
} // namespace

QString GoogleSpeaker::voiceFor(const QString& language)
{
    const auto code = formats::speechLanguage(ss(language));
    if (code.empty())
        return {};
    const auto primary = primaryOf(qs(code));
    if (auto* ctx = AppContext::tryGet())
        if (const auto chosen = ctx->config().get(std::string(kVoices) + "/" + ss(primary), Json()); chosen.is_string())
            if (auto* v = formats::findSpeechVoice(chosen.get<std::string>()); v && primaryOf(qs(v->language)) == primary)
                return qs(v->name());
    return qs(formats::defaultSpeechVoice(code)->name());
}

void GoogleSpeaker::setVoiceFor(const QString& language, const QString& name)
{
    const auto code = formats::speechLanguage(ss(language));
    if (code.empty())
        return;
    auto& config = AppContext::get().config();
    config.set(std::string(kVoices) + "/" + ss(primaryOf(qs(code))), ss(name));
    config.save();
}

std::vector<GoogleSpeaker::Choice> GoogleSpeaker::languages()
{
    static const QStringList first = {"en", "cmn", "ja", "ko", "fr", "de", "es", "it", "pt", "ru"};
    std::vector<Choice> out;
    for (auto& v : formats::speechVoices()) {
        const auto code = primaryOf(qs(v.language));
        if (std::none_of(out.begin(), out.end(), [&](auto& c) { return c.code == code; }))
            out.push_back({code, code == "cmn" ? tr("Chinese") : QLocale::languageToString(QLocale(code).language())});
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) {
        const auto x = first.indexOf(a.code), y = first.indexOf(b.code);
        if (x != y && (x >= 0 || y >= 0))
            return y < 0 || (x >= 0 && x < y);
        return a.name < b.name;
    });
    return out;
}

std::vector<GoogleSpeaker::Choice> GoogleSpeaker::voices(const QString& language)
{
    std::vector<Choice> out;
    std::set<std::string> regions;
    const auto of = primaryOf(qs(formats::speechLanguage(ss(language))));
    for (auto& v : formats::speechVoices())
        if (primaryOf(qs(v.language)) == of)
            regions.insert(v.language);
    static const std::map<std::string, const char*> brief = {{"en-US", QT_TR_NOOP("US")}, {"en-GB", QT_TR_NOOP("UK")}, {"es-US", QT_TR_NOOP("Americas")}, {"cmn-CN", QT_TR_NOOP("Mainland")}};
    for (auto& v : formats::speechVoices()) {
        if (!regions.count(v.language))
            continue;
        auto name = tr("%1, %2").arg(QChar(v.letter), v.female ? tr("female") : tr("male"));
        if (regions.size() > 1) {
            const auto it = brief.find(v.language);
            const auto code = qs(v.language);
            name = (it != brief.end() ? tr(it->second) : QLocale::territoryToString(QLocale::codeToTerritory(code.section('-', 1)))) + " " + name;
        }
        out.push_back({qs(v.name()), name});
    }
    // (the usual one's country first)
    const auto usual = qs(formats::defaultSpeechVoice(ss(of))->language);
    std::stable_partition(out.begin(), out.end(), [&](auto& c) { return c.code.startsWith(usual); });
    return out;
}

QString GoogleSpeaker::sampleOf(const QString& language)
{
    static const std::map<QString, const char*> samples = {
        {"en", "This is how a paper sounds in this voice."},
        {"cmn", "\xE8\xAE\xBA\xE6\x96\x87\xE7\x94\xA8\xE8\xBF\x99\xE4\xB8\xAA\xE5\xA3\xB0\xE9\x9F\xB3\xE8\xAF\xBB\xE8\xB5\xB7\xE6\x9D\xA5\xE6\x98\xAF\xE8\xBF\x99\xE6\xA0\xB7\xE7\x9A\x84\xE3\x80\x82"},
        {"de", "So klingt ein Artikel mit dieser Stimme."},
        {"fr", "Voici un article lu par cette voix."},
        {"es", "As\xC3\xAD suena un art\xC3\xAD" "culo con esta voz."},
    };
    const auto it = samples.find(primaryOf(qs(formats::speechLanguage(ss(language)))));
    return it != samples.end() ? QString::fromUtf8(it->second) : QString("1, 2, 3, 4, 5.");  // (said in any language)
}

bool GoogleSpeaker::isStale() const
{
    if (maker)
        return false;
    const auto now = serverInUse();
    return !now || !shop_->server || now->url != shop_->server->url || now->token != shop_->server->token;
}

GoogleSpeaker::GoogleSpeaker() : shop_(std::make_shared<Shop>()), sound_(Sound::create())
{
    shop_->speaker = this;
    tick_.setInterval(25);
    tick_.setTimerType(Qt::PreciseTimer);
    connect(&tick_, &QTimer::timeout, this, &GoogleSpeaker::tick);
    sound_->setVolume(volume());
    turning_.setSingleShot(true);
    connect(&turning_, &QTimer::timeout, this, [this] { sound_->setVolume(volume()); });
    if (auto* ctx = AppContext::tryGet())
        connect(ctx, &AppContext::readAloudVolumeChanged, this, [this] {
            if (!sound_->glidesTo(volume()))
                turning_.start(150);
            else if (!turning_.isActive())
                turning_.start(30);
        });
#if defined(Q_OS_IOS) || defined(Q_OS_ANDROID)
    systems_ = Speaker::systems();
    connect(systems_.get(), &Speaker::interrupted, this, &Speaker::interrupted);
    connect(systems_.get(), &Speaker::commanded, this, &Speaker::commanded);
#endif
}

GoogleSpeaker::~GoogleSpeaker()
{
    std::lock_guard lock(shop_->mutex);
    shop_->speaker = nullptr;
    shop_->wanted.clear();
    shop_->changed.notify_all();
}

void GoogleSpeaker::setUse(Use use)
{
    if (systems_)
        systems_->setUse(use);
}

void GoogleSpeaker::setTitle(const QString& title)
{
    if (systems_)
        systems_->setTitle(title);
}

void GoogleSpeaker::say(int id, const QString& text, const QString& language, double rate)
{
    Text now;
    now.id = id;
    now.words = words(text);
    Shop::Request request;
    request.text = ss(text);
    request.voice = ss(voiceFor(language));
    request.rate = rate;
    request.compressed = sound_->takesMp3();
    int at = 0;
    size_t bytes = 0;
    for (auto [offset, length] : now.words) {  // (letters of the text, bytes of UTF-8)
        bytes += (size_t)QStringView(text).mid(at, offset - at).toUtf8().size();
        const auto size = (size_t)QStringView(text).mid(offset, length).toUtf8().size();
        request.words.push_back({bytes, size});
        bytes += size;
        at = offset + length;
    }
    now.wanted = Shop::nameOf(request);
    {
        std::lock_guard lock(shop_->mutex);
        if (request.voice.empty())
            shop_->goods[now.wanted] = {false, {}, ss(tr("Google has no voice for this language."))};
        else
            shop_->want(now.wanted, std::move(request));
    }
    texts_.push_back(std::move(now));
    if (texts_.size() == 1)
        later();
}

void GoogleSpeaker::later()
{
    QTimer::singleShot(0, this, &GoogleSpeaker::go);
}

// Begins the first text, if it has come
void GoogleSpeaker::go()
{
    if (playing_ || paused_ || texts_.empty())
        return;
    const auto now = texts_.front();
    formats::Speech speech;
    std::string error;
    {
        std::lock_guard lock(shop_->mutex);
        auto it = shop_->goods.find(now.wanted);
        if (it == shop_->goods.end())
            return;  // (it is told when it is there)
        if (it->second.there)
            speech = it->second.speech;
        else
            error = it->second.error;
    }
    if (error.empty() && !sound_->play(speech.sound))
        error = ss(tr("The sound cannot be played."));
    if (!error.empty()) {
        stop();
        emit failed(qs(error));
        return;
    }
    playing_ = true;
    times_ = std::move(speech.words);
    next_ = 0;
    tick_.start();
    const int turn = turn_;
    emit started(now.id);
    if (turn == turn_)
        tick();
}

void GoogleSpeaker::tick()
{
    if (!playing_ || paused_)
        return;
    const int turn = turn_;
    const auto now = texts_.front();
    const auto state = sound_->state();
    const double at = sound_->position();
    // The last of those that have begun: the ones before it were too short to be seen
    size_t last = times_.size();
    while (next_ < times_.size() && (times_[next_].second <= at + 0.02))
        last = next_++;
    if (last < times_.size() && times_[last].first < now.words.size()) {
        const auto [offset, length] = now.words[times_[last].first];
        emit word(now.id, offset, length);
        if (turn != turn_)
            return;
    }
    if (state == Sound::Playing)
        return;
    playing_ = false;
    tick_.stop();
    if (state == Sound::Broken) {
        stop();
        emit failed(tr("The sound cannot be played."));
        return;
    }
    texts_.pop_front();
    emit finished(now.id);
    if (turn == turn_)
        go();
}

void GoogleSpeaker::stop()
{
    ++turn_;
    texts_.clear();
    playing_ = paused_ = false;
    tick_.stop();
    sound_->stop();
    std::lock_guard lock(shop_->mutex);
    shop_->wanted.clear();  // (what is being fetched is kept: it is paid for)
}

bool GoogleSpeaker::pause()
{
    if (!playing_)
        return false;
    paused_ = true;
    tick_.stop();
    sound_->pause();
    return true;
}

void GoogleSpeaker::resume()
{
    if (!paused_)
        return;
    paused_ = false;
    sound_->resume();
    tick_.start();
}

} // namespace on::gui
