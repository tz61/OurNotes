#include "gui/speaker.h"

#include "gui/speaker_google.h"

namespace on::gui {

std::function<std::unique_ptr<Speaker>()> Speaker::maker, Speaker::systemsMaker;

namespace {
std::weak_ptr<Speaker> g_shared, g_systems;
}

std::shared_ptr<Speaker> Speaker::shared()
{
    const bool google = !maker && GoogleSpeaker::isWanted() && GoogleSpeaker::isAvailable();
    if (!maker && !google)
        return systems();
    auto speaker = g_shared.lock();
    if (!speaker || speaker->isStale())
        g_shared = speaker = maker ? maker() : std::make_unique<GoogleSpeaker>();
    return speaker;
}

std::shared_ptr<Speaker> Speaker::systems()
{
    auto speaker = g_systems.lock();
    if (!speaker)
        g_systems = speaker = systemsMaker ? systemsMaker() : create();
    return speaker;
}

bool Speaker::isQuiet() { return qEnvironmentVariableIsSet("OURNOTES_QUIET_SPEECH"); }

std::vector<std::pair<int, int>> Speaker::words(const QString& text)
{
    std::vector<std::pair<int, int>> out;
    auto unspaced = [](QChar c) {
        const auto s = c.script();
        return s == QChar::Script_Han || s == QChar::Script_Hiragana || s == QChar::Script_Katakana || c == QChar(0x30FC);
    };
    int from = -1, letters = 0;
    auto end = [&](int at) {
        if (from >= 0 && at > from)
            out.push_back({from, at - from});
        from = -1;
        letters = 0;
    };
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (c.isSpace()) {
            end(i);
            continue;
        }
        const bool here = unspaced(c);
        if (from >= 0 && c.isLetterOrNumber() && (here ? letters == 0 || letters >= 3 : letters > 0 || !text[i - 1].isLetterOrNumber()) &&
            (here || unspaced(text[i - 1]) || text[i - 1].unicode() >= 0x3000))
            end(i);
        if (from < 0)
            from = i;
        letters += here;
    }
    end((int)text.size());
    return out;
}

} // namespace on::gui
