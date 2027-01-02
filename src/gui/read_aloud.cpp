#include "gui/read_aloud.h"

#include <QLocale>

#include <algorithm>
#include <cmath>
#include <set>
#include <tuple>

#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/speaker.h"

namespace on::gui {

namespace {

ReadAloud* g_reading = nullptr;  // the one that has the voice
int g_id = 0;

QRectF boxOf(const pdf::Rect& r) { return {r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0}; }

bool isUnspaced(QChar c)
{
    const auto s = c.script();
    return s == QChar::Script_Han || s == QChar::Script_Hiragana || s == QChar::Script_Katakana;
}

// "en-GB" when that is one of the system's own languages, else `common`
QString asTheSystem(const QString& language, const QString& common)
{
    for (auto& name : QLocale::system().uiLanguages())
        if (name.startsWith(language + "-")) {
            const auto parts = name.split('-');  // "zh-Hans-CN": without the script
            if (parts.last().size() == 2)
                return language + "-" + parts.last();
        }
    return common;
}

} // namespace

int ReadAloud::patience = 8000;

ReadAloud::ReadAloud(QObject* parent) : QObject(parent)
{
    respeak_.setSingleShot(true);
    respeak_.setInterval(180);
    connect(&respeak_, &QTimer::timeout, this, [this] {
        if (state_ == Reading)
            say(spot_);
    });
    stuck_.setSingleShot(true);
    connect(&stuck_, &QTimer::timeout, this, [this] {
        if (state_ != Reading)
            return;
        if (asked_) {
            onFailed(tr("The voice does not answer."));
            return;
        }
        say(spot_);
        asked_ = true;
    });
    readyTimer_.setSingleShot(true);
    readyTimer_.setInterval(400);
    connect(&readyTimer_, &QTimer::timeout, this, [this] { setGettingReady(true); });
    guess_.setInterval(80);
    connect(&guess_, &QTimer::timeout, this, &ReadAloud::guess);
    if (auto* ctx = AppContext::tryGet())
        connect(ctx, &AppContext::readAloudSpeedChanged, this, [this] {
            if (own_)
                return;
            if (state_ == Reading)
                respeak_.start();
            else if (held_)
                hush();
            emit speedChanged();
        });
    if (auto* ctx = AppContext::tryGet())
        connect(ctx, &AppContext::readAloudVolumeChanged, this, [this] {
            if (state_ == Off || speaker_->followsVolume())
                return;
            if (state_ == Reading)
                respeak_.start();
            else if (held_)
                hush();
        });
}

ReadAloud::~ReadAloud()
{
    if (g_reading == this)
        g_reading = nullptr;
    if (speaker_ && state_ != Off) {
        speaker_->stop();
        speaker_->setUse(Speaker::Use::None);
    }
}

void ReadAloud::setDocument(pdf::Document* doc)
{
    stop();
    doc_ = doc;
    column_ = {-1, {}};
    ended_.reset();
    spoken_.clear();
    sentences_.clear();
    tongues_.clear();
}

// --- the text --------------------------------------------------------------------------------

const pdf::SpokenPage& ReadAloud::spoken(int page)
{
    auto it = spoken_.find(page);
    if (it != spoken_.end())
        return it->second;
    while (spoken_.size() > 8)  // (the one farthest away)
        spoken_.erase(std::abs(spoken_.begin()->first - page) > std::abs(spoken_.rbegin()->first - page) ? spoken_.begin() : std::prev(spoken_.end()));
    pdf::SpokenPage words;
    try {
        if (doc_)
            words = pdf::spokenPage(*doc_, page);
    } catch (const std::exception&) {  // (a damaged page: as if it were empty)
    }
    static const std::set<std::string> english = {"the", "of", "and", "is", "to", "in", "that", "for", "with", "we", "are", "this", "The", "We", "In", "This"};
    int common = 0, kana = 0, han = 0;
    for (auto& w : words.words) {
        common += (int)english.count(w.text);
        if ((unsigned char)w.text[0] >= 0xE0)
            for (QChar c : qs(w.text)) {
                kana += isUnspaced(c) && c.script() != QChar::Script_Han;
                han += c.script() == QChar::Script_Han;
            }
    }
    tongues_[page] = {common * 25 > (int)words.words.size(), kana * 10 > han};
    return spoken_.emplace(page, std::move(words)).first->second;
}

bool ReadAloud::goesOnFrom(int page)
{
    if (page < 1 || !doc_ || page >= doc_->pageCount())
        return false;
    const auto &a = spoken(page - 1), &b = spoken(page);
    return a.goesOn && b.fromBefore && a.last >= 0 && b.last >= b.first && !b.words.empty();
}

QString ReadAloud::languageOf(const QString& text, bool english, bool japanese)
{
    std::map<QChar::Script, int> of;
    for (QChar c : text)
        ++of[c.script()];
    const int latin = of[QChar::Script_Latin], han = of[QChar::Script_Han], kana = of[QChar::Script_Hiragana] + of[QChar::Script_Katakana];
    // (a letter of Chinese says as much as some of the others)
    if (han + kana > 0 && (han + kana) * 4 > latin)
        return kana > 0 || japanese ? QString("ja-JP") : asTheSystem("zh", "zh-CN");
    if (of[QChar::Script_Hangul] * 3 > latin)
        return "ko-KR";
    if (of[QChar::Script_Cyrillic] > latin)
        return asTheSystem("uk", "ru-RU");
    if (of[QChar::Script_Greek] > latin)
        return "el-GR";
    if (of[QChar::Script_Arabic] > latin)
        return "ar-SA";
    if (of[QChar::Script_Hebrew] > latin)
        return "he-IL";
    if (!english) {
        const auto system = QLocale::system();
        if (system.script() == QLocale::LatinScript && system.language() != QLocale::English && system.language() != QLocale::C)
            return system.name().replace('_', '-');
    }
    return asTheSystem("en", "en-US");
}

const std::vector<ReadAloud::Sentence>& ReadAloud::sentences(int page)
{
    auto it = sentences_.find(page);
    if (it != sentences_.end())
        return it->second;
    while (sentences_.size() > 6)
        sentences_.erase(std::abs(sentences_.begin()->first - page) > std::abs(sentences_.rbegin()->first - page) ? sentences_.begin() : std::prev(sentences_.end()));
    std::vector<Sentence> out;
    Sentence now;
    int bytes = 0;
    const bool begun = goesOnFrom(page), open = goesOnFrom(page + 1);
    const auto here = spoken(page);  // (a copy: the page after it is looked at as well)
    const auto [english, japanese] = tongues_[page];
    auto end = [&, english = english, japanese = japanese] {
        if (!now.words.empty()) {
            now.language = languageOf(now.text, english, japanese);
            out.push_back(std::move(now));
        }
        now = {};
        bytes = 0;
    };
    auto add = [&](const pdf::SpokenWord& w, int of) {
        if (bytes + (int)w.text.size() + 1 > kMostBytes)
            end();
        bytes += (int)w.text.size() + 1;
        Word word;
        const auto text = qs(w.text);
        if (!now.text.isEmpty() && !w.joined)
            now.text += ' ';
        word.offset = (int)now.text.size();
        word.length = (int)text.size();
        word.page = of;
        word.from = w.from;
        word.to = w.to;
        for (auto& box : w.boxes)
            word.places.push_back({of, boxOf(box)});
        now.text += text;
        now.words.push_back(std::move(word));
    };
    auto firstEnd = [](const pdf::SpokenPage& s) {  // of the text that goes on from the page before
        int i = s.first;
        while (i < s.last && !s.words[(size_t)i].ends)
            ++i;
        return i;
    };
    const int skipTo = begun ? firstEnd(here) : -1;
    for (int i = 0; i < (int)here.words.size(); ++i) {
        if (begun && i >= here.first && i <= skipTo)
            continue;  // (the page before has it)
        add(here.words[(size_t)i], page);
        if (here.words[(size_t)i].ends)
            end();
    }
    if (open && !now.words.empty()) {
        const auto& next = spoken(page + 1);
        for (int i = next.first, last = firstEnd(next); i <= last; ++i) {
            auto& w = next.words[(size_t)i];
            if (i > next.first || !here.broken) {
                add(w, page + 1);
                continue;
            }
            auto& half = now.words.back();
            const auto whole = qs(pdf::joinBroken(ss(now.text.mid(half.offset)), w.text));
            now.text = now.text.left(half.offset) + whole;
            half.length = (int)whole.size();
            half.restPage = page + 1;
            half.restTo = w.to;
            for (auto& box : w.boxes)
                half.places.push_back({page + 1, boxOf(box)});
        }
    }
    end();
    return sentences_.emplace(page, std::move(out)).first->second;
}

const ReadAloud::Sentence* ReadAloud::at(const Spot& s) const
{
    auto it = sentences_.find(s.page);
    return it != sentences_.end() && s.sentence >= 0 && s.sentence < (int)it->second.size() ? &it->second[(size_t)s.sentence] : nullptr;
}

std::optional<ReadAloud::Spot> ReadAloud::find(int page, int character)
{
    if (!doc_ || page < 0 || page >= doc_->pageCount())
        return std::nullopt;
    std::optional<Spot> best;
    int nearest = 0;
    for (int p : {page, page - 1}) {
        if (p < 0 || (p < page && !goesOnFrom(page)))
            continue;
        auto& all = sentences(p);
        // (of the page before, its end alone comes to this one)
        for (int s = p < page ? std::max(0, (int)all.size() - 2) : 0; s < (int)all.size(); ++s)
            for (int w = 0; w < (int)all[(size_t)s].words.size(); ++w) {
                auto& word = all[(size_t)s].words[(size_t)w];
                if (word.restPage == page && character <= word.restTo)
                    return Spot{p, s, w};
                if (word.page != page || word.to < character)
                    continue;
                if (word.from <= character)
                    return Spot{p, s, w};
                if (!best || word.from < nearest) {
                    best = Spot{p, s, w};
                    nearest = word.from;
                }
            }
    }
    if (best)
        return best;
    for (int p = page + 1; p < doc_->pageCount(); ++p)
        if (!sentences(p).empty())
            return Spot{p, 0, 0};
    return std::nullopt;
}

std::optional<ReadAloud::Spot> ReadAloud::after(Spot s)
{
    if (!doc_)
        return std::nullopt;
    if (s.sentence + 1 < (int)sentences(s.page).size())
        return Spot{s.page, s.sentence + 1, 0};
    for (int p = s.page + 1; p < doc_->pageCount(); ++p)
        if (!sentences(p).empty())
            return Spot{p, 0, 0};
    return std::nullopt;
}

std::optional<ReadAloud::Spot> ReadAloud::before(Spot s)
{
    if (s.sentence > 0)
        return Spot{s.page, s.sentence - 1, 0};
    for (int p = s.page - 1; p >= 0; --p)
        if (auto& all = sentences(p); !all.empty())
            return Spot{p, (int)all.size() - 1, 0};
    return std::nullopt;
}

// --- reading -----------------------------------------------------------------------------------

bool ReadAloud::start(int page, int character) { return begin(find(page, character)); }

bool ReadAloud::startAt(int page, QPointF at)
{
    if (!doc_ || page < 0 || page >= doc_->pageCount())
        return false;
    const int from = doc_->text(page).wordNear({(float)at.x(), (float)at.y()}).first;
    return from >= 0 && start(page, from);
}

bool ReadAloud::startIn(int page, const QRectF& sight)
{
    if (!doc_)
        return false;
    auto inSight = [&](const Word& w) { return !w.places.empty() && w.places[0].page == page && sight.contains(w.places[0].box.center()); };
    if (ended_ && ended_->first == page)
        if (auto spot = find(ended_->first, ended_->second); spot && inSight(at(*spot)->words[(size_t)spot->word]))
            return begin(spot);
    std::optional<Spot> word;
    if (page >= 0 && page < doc_->pageCount()) {
        auto& all = sentences(page);
        for (int s = 0; s < (int)all.size(); ++s)
            for (int w = 0; w < (int)all[(size_t)s].words.size(); ++w) {
                if (!inSight(all[(size_t)s].words[(size_t)w]))
                    continue;
                if (w == 0)
                    return begin(Spot{page, s, 0});
                if (!word)
                    word = Spot{page, s, w};
            }
    }
    if (word)
        return begin(word);
    return start(page, 0);
}

void ReadAloud::use(std::shared_ptr<Speaker> speaker)
{
    if (speaker_)
        speaker_->disconnect(this);
    speaker_ = std::move(speaker);
    auto* s = speaker_.get();
    connect(s, &Speaker::started, this, &ReadAloud::onStarted);
    connect(s, &Speaker::word, this, &ReadAloud::onWord);
    connect(s, &Speaker::finished, this, &ReadAloud::onFinished);
    connect(s, &Speaker::failed, this, &ReadAloud::onFailed);
    connect(s, &Speaker::interrupted, this, &ReadAloud::pause);
    connect(s, &Speaker::commanded, this, [this](bool play) {
        if (state_ != Off)
            play ? resume() : pause();
    });
    s->setTitle(title_);
}

bool ReadAloud::begin(std::optional<Spot> spot)
{
    if (!spot) {
        emit failed(tr("There is no text here to read aloud."));
        return false;
    }
    if (g_reading && g_reading != this)
        g_reading->stop();
    g_reading = this;
    if (state_ == Off)
        use(Speaker::shared());  // (the settings' one may be another by now)
    setState(Reading);
    say(*spot);
    return true;
}

void ReadAloud::setState(State state)
{
    if (state == state_)
        return;
    state_ = state;
    if (state != Reading) {
        readyTimer_.stop();
        stuck_.stop();
        gettingReady_ = false;
    }
    speaker_->setUse(state == Reading ? Speaker::Use::Reading : state == Paused ? Speaker::Use::Paused : Speaker::Use::None);
    emit stateChanged();
}

void ReadAloud::setGettingReady(bool on)
{
    readyTimer_.stop();
    if (on == gettingReady_)
        return;
    gettingReady_ = on;
    emit stateChanged();
}

void ReadAloud::put(const Spot& s, int length)
{
    if (s == spot_ && length == length_)
        return;
    spot_ = s;
    length_ = length;
    emit moved();
}

void ReadAloud::hush()
{
    respeak_.stop();
    guess_.stop();
    stuck_.stop();
    asked_ = false;
    held_ = false;
    said_.clear();
    if (speaker_)
        speaker_->stop();
}

void ReadAloud::say(const Spot& from)
{
    hush();
    spot_ = from;
    length_ = 1;
    sentences(from.page);
    if (auto* sentence = at(from)) {
        const int offset = sentence->words[(size_t)from.word].offset;
        said_.push_back({++g_id, from, offset});
        if (!gettingReady_)
            readyTimer_.start();
        speaker_->say(g_id, sentence->text.mid(offset), sentence->language, speed());
        await();
        fill();
    }
    emit moved();
}

// Some of what comes next is given to the voice ahead, so that it does not wait between sentences
void ReadAloud::fill()
{
    while (!said_.empty() && said_.size() < 8) {
        int ahead = 0;
        for (size_t i = 1; i < said_.size(); ++i) {
            sentences(said_[i].from.page);
            ahead += (int)at(said_[i].from)->text.size();
        }
        if (ahead >= speaker_->lettersAhead())
            return;
        auto next = after(said_.back().from);
        if (!next)
            return;
        auto& sentence = *at(*next);
        said_.push_back({++g_id, *next, 0});
        speaker_->say(g_id, sentence.text, sentence.language, speed());
    }
}

void ReadAloud::await()
{
    double ms = patience;
    if (!tells_ && !said_.empty() && since_.isValid())  // (one that does not tell its words has a whole sentence to say)
        if (auto* s = at(said_.front().from))
            ms += double(s->text.size() - said_.front().offset) * 150 / speed();
    stuck_.start((int)ms);
}

void ReadAloud::onStarted(int id)
{
    auto it = std::find_if(said_.begin(), said_.end(), [&](auto& s) { return s.id == id; });
    if (it == said_.end())
        return;
    said_.erase(said_.begin(), it);
    since_.start();
    tells_ = false;
    asked_ = false;
    guess_.start();
    sentences(said_.front().from.page);
    await();
    setGettingReady(false);
    put(said_.front().from);
    fill();
}

void ReadAloud::onWord(int id, int offset, int length)
{
    if (said_.empty() || said_.front().id != id)
        return;
    tells_ = true;
    guess_.stop();
    await();
    auto& now = said_.front();
    sentences(now.from.page);
    auto* sentence = at(now.from);
    if (!sentence)
        return;
    const int from = now.offset + offset, to = from + std::max(1, length);
    int first = -1, last = -1;
    for (int i = now.from.word; i < (int)sentence->words.size(); ++i) {
        auto& w = sentence->words[(size_t)i];
        if (w.offset + w.length <= from)
            continue;
        if (w.offset >= to)
            break;
        if (first < 0)
            first = i;
        last = i;
    }
    if (first >= 0)
        put({now.from.page, now.from.sentence, first}, last - first + 1);
}

void ReadAloud::onFinished(int id)
{
    auto it = std::find_if(said_.begin(), said_.end(), [&](auto& s) { return s.id == id; });
    if (it == said_.end())
        return;
    if (since_.isValid() && it == said_.begin() && since_.elapsed() > 1500) {
        sentences(it->from.page);
        if (auto* s = at(it->from))
            pace_ = double(s->text.size() - it->offset) / (double(since_.elapsed()) / 1000) / speed();
    }
    guess_.stop();
    said_.erase(said_.begin(), it + 1);
    await();
    if (said_.empty())
        stop();  // the end of the document
    else if (!gettingReady_)
        readyTimer_.start();  // (until the next one starts)
}

void ReadAloud::onFailed(const QString& message)
{
    if (state_ == Off)
        return;
    if (!speaker_->isSystems()) {  // (the voice that was chosen: the system's own goes on)
        const bool reading = state_ == Reading;
        hush();
        use(Speaker::systems());
        speaker_->setUse(reading ? Speaker::Use::Reading : Speaker::Use::Paused);
        if (reading)
            say(spot_);
        emit switched(tr("The system's voice reads on: %1").arg(message));
        return;
    }
    stop();
    emit failed(message);
}

void ReadAloud::guess()
{
    if (tells_ || said_.empty() || state_ != Reading || since_.elapsed() < 700)
        return;
    auto& now = said_.front();
    sentences(now.from.page);
    auto* sentence = at(now.from);
    if (!sentence)
        return;
    const double pace = pace_ > 0 ? pace_ : isUnspaced(sentence->text[0]) ? 4.2 : 14.5;
    const int offset = now.offset + int(double(since_.elapsed() - 150) / 1000 * pace * speed());
    int word = now.from.word;
    while (word + 1 < (int)sentence->words.size() && sentence->words[(size_t)word + 1].offset <= offset)
        ++word;
    if (word > spot_.word)
        put({now.from.page, now.from.sentence, word});
}

void ReadAloud::pause()
{
    if (state_ != Reading)
        return;
    const bool begun = !gettingReady_ && !readyTimer_.isActive() && !respeak_.isActive();
    if (begun && speaker_->pause()) {
        guess_.stop();
        held_ = true;
    } else {
        hush();
    }
    setState(Paused);
}

void ReadAloud::pauseAll()
{
    if (g_reading)
        g_reading->pause();
}

void ReadAloud::resume()
{
    if (state_ != Paused)
        return;
    setState(Reading);
    if (held_) {
        held_ = false;
        speaker_->resume();
        await();
    } else {
        say(spot_);
    }
}

void ReadAloud::stop()
{
    if (state_ == Off)
        return;
    if (auto* s = at(spot_); s && spot_.word < (int)s->words.size())
        ended_ = {s->words[(size_t)spot_.word].page, s->words[(size_t)spot_.word].from};
    hush();
    if (g_reading == this)
        g_reading = nullptr;
    setState(Off);
    emit moved();
}

void ReadAloud::step(int by)
{
    if (state_ == Off)
        return;
    std::optional<Spot> to = Spot{spot_.page, spot_.sentence, 0};
    sentences(spot_.page);
    if (by > 0)
        to = after(spot_);
    else if (spot_.word < 4)
        if (auto previous = before(spot_))
            to = previous;
    if (!to)
        return;
    if (state_ == Reading) {
        say(*to);
        return;
    }
    if (held_)
        hush();
    put(*to);
}

ReadAloud::Place ReadAloud::column() const
{
    const auto now = word();
    if (now.empty() || !doc_)
        return {-1, {}};
    const auto& at = now.front();
    if (column_.page == at.page && column_.box.contains(at.box.center()))
        return column_;
    const auto c = at.box.center();
    column_ = {-1, {}};
    if (const auto r = doc_->text(at.page).column({(float)c.x(), (float)c.y()}); r.width() > 0)
        column_ = {at.page, boxOf(r).united(at.box)};
    return column_;
}

std::vector<ReadAloud::Place> ReadAloud::word() const
{
    std::vector<Place> out;
    auto* s = state_ == Off ? nullptr : at(spot_);
    for (int i = spot_.word; s && i < std::min(spot_.word + length_, (int)s->words.size()); ++i)
        for (auto& place : s->words[(size_t)i].places) {
            // (letters of Chinese that are said together are marked as one)
            if (i > spot_.word && !out.empty() && out.back().page == place.page &&
                std::fabs(out.back().box.center().y() - place.box.center().y()) < place.box.height() / 2)
                out.back().box |= place.box;
            else
                out.push_back(place);
        }
    return out;
}

std::vector<ReadAloud::Place> ReadAloud::sentence() const
{
    std::vector<Place> out;
    auto* s = state_ == Off ? nullptr : at(spot_);
    if (!s)
        return out;
    for (auto& w : s->words)
        for (auto& place : w.places) {
            if (!out.empty()) {
                auto& last = out.back();
                if (last.page == place.page && std::fabs(last.box.center().y() - place.box.center().y()) < place.box.height() * 0.6 && place.box.left() > last.box.left()) {
                    last.box |= place.box;
                    continue;
                }
            }
            out.push_back(place);
        }
    // (a line's letters have room over and under them that is the next line's as well)
    for (size_t i = 1; i < out.size(); ++i) {
        auto &a = out[i - 1].box, &b = out[i].box;
        if (out[i - 1].page == out[i].page && b.top() < a.bottom() && b.center().y() > a.bottom() - b.height() / 2 && b.left() < a.right() && b.right() > a.left()) {
            const double middle = (a.bottom() + b.top()) / 2;
            a.setBottom(middle);
            b.setTop(middle);
        }
    }
    return out;
}

QString ReadAloud::text() const
{
    auto* s = state_ == Off ? nullptr : at(spot_);
    if (!s || spot_.word >= (int)s->words.size())
        return {};
    auto& first = s->words[(size_t)spot_.word];
    auto& last = s->words[(size_t)std::min(spot_.word + length_, (int)s->words.size()) - 1];
    return s->text.mid(first.offset, last.offset + last.length - first.offset);
}

// --- how fast ------------------------------------------------------------------------------------

const std::vector<double>& ReadAloud::speeds()
{
    static const std::vector<double> all = {0.5, 0.75, 1, 1.25, 1.5, 1.75, 2, 2.5, 3};
    return all;
}

QString ReadAloud::speedName(double speed) { return QString::number(speed, 'g', 3) + QChar(0xD7); }

double ReadAloud::defaultSpeed()
{
    auto* ctx = AppContext::tryGet();
    const auto speed = ctx ? ctx->config().get("/readAloud/speed", 1.0) : Json(1.0);
    return speed.is_number() ? std::clamp(speed.get<double>(), 0.5, 3.0) : 1;
}

void ReadAloud::setDefaultSpeed(double speed)
{
    auto& ctx = AppContext::get();
    speed = std::clamp(speed, 0.5, 3.0);
    if (speed == defaultSpeed())
        return;
    ctx.config().set("/readAloud/speed", speed);
    ctx.config().save();
    emit ctx.readAloudSpeedChanged();
}

void ReadAloud::setSpeed(double speed)
{
    if (own_)
        setOwnSpeed(speed);
    else
        setDefaultSpeed(speed);
}

void ReadAloud::setOwnSpeed(std::optional<double> speed)
{
    if (speed)
        speed = std::clamp(*speed, 0.5, 3.0);
    if (speed == own_)
        return;
    const double was = this->speed();
    own_ = speed;
    if (was != this->speed()) {
        if (state_ == Reading)
            respeak_.start();
        else if (held_)  // (said anew when it goes on)
            hush();
    }
    emit speedChanged();
}

ReadAloud::Colors ReadAloud::colors(bool darkPages)
{
    return darkPages ? Colors{QColor(70, 160, 255, 105), QColor(125, 190, 255), QColor(70, 150, 255, 46)}
                     : Colors{QColor(20, 120, 255, 80), QColor(20, 105, 230), QColor(20, 120, 255, 28)};
}

} // namespace on::gui
