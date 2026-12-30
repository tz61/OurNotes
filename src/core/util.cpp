#include "core/util.h"
#include "core/ascii.h"

#include <cctype>
#include <cstdlib>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <optional>
#include <random>
#include <regex>
#include <sstream>

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace on {

static const char kKeyAlphabet[] = "23456789ABCDEFGHIJKLMNPQRSTUVWXYZ";

Json diskSpace(const fs::path& path)
{
    std::error_code ec;
    auto space = fs::space(path, ec);
    if (ec)
        return nullptr;
#ifdef __APPLE__
    // What the system would make room for as well, of what it keeps only as long as nothing else needs
    // the space, as its own settings count it: an iPhone with 102 GB free had 7 by the numbers above
    const auto name = path.string();
    if (auto url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(name.data()), (CFIndex)name.size(), true)) {
        CFNumberRef number = nullptr;
        int64_t bytes = 0;
        if (CFURLCopyResourcePropertyForKey(url, kCFURLVolumeAvailableCapacityForImportantUsageKey, &number, nullptr) && number) {
            CFNumberGetValue(number, kCFNumberSInt64Type, &bytes);
            CFRelease(number);
        }
        CFRelease(url);
        if (bytes > (int64_t)space.available)
            space.available = space.free = (std::uintmax_t)std::min<int64_t>(bytes, (int64_t)space.capacity);
    }
#endif
    return Json{{"capacity", (int64_t)space.capacity}, {"free", (int64_t)space.free}, {"available", (int64_t)space.available}};
}

int64_t fileSizeOr0(const fs::path& path)
{
    std::error_code ec;
    auto size = fs::file_size(path, ec);
    return ec ? 0 : (int64_t)size;
}

std::string newKey()
{
    static thread_local std::mt19937_64 rng{std::random_device{}() ^
                                            (uint64_t)std::chrono::steady_clock::now().time_since_epoch().count()};
    std::uniform_int_distribution<int> dist(0, (int)sizeof(kKeyAlphabet) - 2);
    std::string key(8, ' ');
    for (auto& c : key)
        c = kKeyAlphabet[dist(rng)];
    return key;
}

bool isValidKey(std::string_view key)
{
    if (key.empty() || key.size() > 64)
        return false;
    return std::all_of(key.begin(), key.end(), [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
}

static std::tm utcTm(std::time_t t)
{
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    return tm;
}

std::string epochToIso(int64_t seconds)
{
    std::tm tm = utcTm((std::time_t)seconds);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}

std::string nowIso()
{
    return epochToIso(std::chrono::duration_cast<std::chrono::seconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count());
}

int64_t nowMillis()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string sqlToIso(const std::string& s)
{
    if (s.empty())
        return nowIso();
    std::string out = s;
    if (out.find('T') == std::string::npos)
        std::replace(out.begin(), out.end(), ' ', 'T');
    if (!endsWith(out, "Z"))
        out += 'Z';
    return out;
}

static int64_t daysFromCivil(int64_t y, unsigned m, unsigned d)
{
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

int64_t isoToEpoch(const std::string& iso)
{
    int y, mo, d, h = 0, mi = 0, s = 0;
    if (std::sscanf(iso.c_str(), "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s) < 3 &&
        std::sscanf(iso.c_str(), "%d-%d-%d %d:%d:%d", &y, &mo, &d, &h, &mi, &s) < 3)
        return 0;
    return daysFromCivil(y, (unsigned)mo, (unsigned)d) * 86400 + h * 3600 + mi * 60 + s;
}

std::string isoToLocalDisplay(const std::string& iso)
{
    int64_t t = isoToEpoch(iso);
    if (!t)
        return iso;
    std::time_t tt = (std::time_t)t;
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &tt);
#else
    localtime_r(&tt, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M", &tm);
    return buf;
}

std::string yearOf(const std::string& date)
{
    for (size_t i = 0; i + 4 <= date.size(); ++i) {
        bool digits = true;
        for (size_t j = 0; j < 4; ++j)
            digits = digits && ascii::isdigit((unsigned char)date[i + j]);
        bool leftOk = i == 0 || !ascii::isdigit((unsigned char)date[i - 1]);
        bool rightOk = i + 4 == date.size() || !ascii::isdigit((unsigned char)date[i + 4]);
        if (digits && leftOk && rightOk)
            return date.substr(i, 4);
    }
    return {};
}

// --- Unicode folding ----------------------------------------------------------

static const char* const kLatin1Fold[64] = {
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    "d", "n", "o", "o", "o", "o", "o", nullptr, "o", "u", "u", "u", "u", "y", "th", "ss",
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    "d", "n", "o", "o", "o", "o", "o", nullptr, "o", "u", "u", "u", "u", "y", "th", "y"};

static const char* const kLatinExtAFold[128] = {
    "a", "a", "a", "a", "a", "a", "c", "c", "c", "c", "c", "c", "c", "c", "d", "d",
    "d", "d", "e", "e", "e", "e", "e", "e", "e", "e", "e", "e", "g", "g", "g", "g",
    "g", "g", "g", "g", "h", "h", "h", "h", "i", "i", "i", "i", "i", "i", "i", "i",
    "i", "i", "ij", "ij", "j", "j", "k", "k", "k", "l", "l", "l", "l", "l", "l", "l",
    "l", "l", "l", "n", "n", "n", "n", "n", "n", "n", "n", "n", "o", "o", "o", "o",
    "o", "o", "oe", "oe", "r", "r", "r", "r", "r", "r", "s", "s", "s", "s", "s", "s",
    "s", "s", "t", "t", "t", "t", "t", "t", "u", "u", "u", "u", "u", "u", "u", "u",
    "u", "u", "u", "u", "w", "w", "y", "y", "y", "z", "z", "z", "z", "z", "z", "s"};

void appendUtf8(std::string& out, uint32_t cp)
{
    if (cp < 0x80) {
        out += (char)cp;
    } else if (cp < 0x800) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    } else {
        out += (char)(0xF0 | (cp >> 18));
        out += (char)(0x80 | ((cp >> 12) & 0x3F));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
}

static uint32_t decodeUtf8(std::string_view s, size_t& i)
{
    unsigned char c = (unsigned char)s[i++];
    if (c < 0x80)
        return c;
    int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    uint32_t cp = extra == 3 ? (c & 0x07) : extra == 2 ? (c & 0x0F) : (c & 0x1F);
    if (!extra)
        return 0xFFFD;
    for (int k = 0; k < extra; ++k) {
        if (i >= s.size() || ((unsigned char)s[i] & 0xC0) != 0x80)
            return 0xFFFD;
        cp = (cp << 6) | ((unsigned char)s[i++] & 0x3F);
    }
    return cp;
}

std::string normalize(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    size_t i = 0;
    while (i < text.size()) {
        uint32_t cp = decodeUtf8(text, i);
        if (cp >= 'A' && cp <= 'Z') {
            out += (char)(cp + 32);
        } else if (cp < 0x80) {
            out += (char)cp;
        } else if (cp >= 0xC0 && cp <= 0xFF && kLatin1Fold[cp - 0xC0]) {
            out += kLatin1Fold[cp - 0xC0];
        } else if (cp >= 0x100 && cp <= 0x17F) {
            out += kLatinExtAFold[cp - 0x100];
        } else if (cp >= 0x300 && cp <= 0x36F) {
            // combining diacritical marks: drop
        } else if (cp >= 0x391 && cp <= 0x3A9) {
            appendUtf8(out, cp + 0x20);
        } else if (cp >= 0x410 && cp <= 0x42F) {
            appendUtf8(out, cp + 0x20);
        } else if (cp >= 0x400 && cp <= 0x40F) {
            appendUtf8(out, cp + 0x50);
        } else if (cp == 0xA0 || cp == 0x2009 || cp == 0x202F) {
            out += ' ';
        } else if (cp == 0x2010 || cp == 0x2011 || cp == 0x2013 || cp == 0x2014) {
            out += '-';
        } else if (cp == 0x2018 || cp == 0x2019) {
            out += '\'';
        } else if (cp == 0x201C || cp == 0x201D) {
            out += '"';
        } else {
            appendUtf8(out, cp);
        }
    }
    return out;
}

// --- strings --------------------------------------------------------------------

std::string trim(std::string_view s)
{
    size_t b = 0, e = s.size();
    while (b < e && ascii::isspace((unsigned char)s[b]))
        ++b;
    while (e > b && ascii::isspace((unsigned char)s[e - 1]))
        --e;
    return std::string(s.substr(b, e - b));
}

std::string toLower(std::string_view s)
{
    std::string out(s);
    for (auto& c : out)
        c = (char)ascii::tolower((unsigned char)c);
    return out;
}

bool startsWith(std::string_view s, std::string_view p) { return s.substr(0, p.size()) == p; }
bool endsWith(std::string_view s, std::string_view p) { return s.size() >= p.size() && s.substr(s.size() - p.size()) == p; }

bool iequals(std::string_view a, std::string_view b)
{
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return ascii::tolower((unsigned char)x) == ascii::tolower((unsigned char)y);
           });
}

std::vector<std::string> split(std::string_view s, char sep, bool skipEmpty)
{
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= s.size()) {
        size_t pos = s.find(sep, start);
        if (pos == std::string_view::npos)
            pos = s.size();
        auto part = s.substr(start, pos - start);
        if (!skipEmpty || !part.empty())
            out.emplace_back(part);
        start = pos + 1;
    }
    return out;
}

std::string join(const std::vector<std::string>& parts, std::string_view sep)
{
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i)
            out += sep;
        out += parts[i];
    }
    return out;
}

std::string replaceAll(std::string s, std::string_view from, std::string_view to)
{
    if (from.empty())
        return s;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

std::vector<std::string> searchTokens(std::string_view q, bool fold)
{
    std::vector<std::string> out;
    auto add = [&](std::string_view token) { out.push_back(fold ? normalize(token) : std::string(token)); };
    std::string cur;
    bool quoted = false;
    for (char c : q) {
        if (c == '"') {
            if (!cur.empty())
                add(cur);
            cur.clear();
            quoted = !quoted;
        } else if (!quoted && ascii::isspace((unsigned char)c)) {
            if (!cur.empty())
                add(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!trim(cur).empty())
        add(trim(cur));
    return out;
}

// --- HTML -----------------------------------------------------------------------

std::string htmlEscape(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out += c;
        }
    }
    return out;
}

std::string htmlUnescape(std::string_view s)
{
    static const std::pair<const char*, const char*> named[] = {
        {"amp", "&"}, {"lt", "<"}, {"gt", ">"}, {"quot", "\""}, {"apos", "'"}, {"nbsp", " "},
        {"ndash", "\xE2\x80\x93"}, {"mdash", "\xE2\x80\x94"}, {"hellip", "\xE2\x80\xA6"},
        {"lsquo", "\xE2\x80\x98"}, {"rsquo", "\xE2\x80\x99"}, {"ldquo", "\xE2\x80\x9C"}, {"rdquo", "\xE2\x80\x9D"}};
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') {
            out += s[i];
            continue;
        }
        size_t semi = s.find(';', i);
        if (semi == std::string_view::npos || semi - i > 10) {
            out += s[i];
            continue;
        }
        auto ent = s.substr(i + 1, semi - i - 1);
        bool done = false;
        if (!ent.empty() && ent[0] == '#') {
            uint32_t cp = 0;
            try {
                cp = (ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X'))
                         ? (uint32_t)std::stoul(std::string(ent.substr(2)), nullptr, 16)
                         : (uint32_t)std::stoul(std::string(ent.substr(1)));
            } catch (...) {
                cp = 0;
            }
            if (cp) {
                if ((cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF)
                    cp = 0xFFFD;  // no such character: a browser shows this
                appendUtf8(out, cp);
                done = true;
            }
        } else {
            for (auto& [name, val] : named) {
                if (ent == name) {
                    out += val;
                    done = true;
                    break;
                }
            }
        }
        if (done)
            i = semi;
        else
            out += s[i];
    }
    return out;
}

std::string htmlToText(std::string_view html)
{
    static const char* blockTags[] = {"p", "div", "br", "li", "tr", "h1", "h2", "h3", "h4", "h5", "h6",
                                      "blockquote", "pre", "ul", "ol", "table"};
    std::string out;
    out.reserve(html.size());
    size_t i = 0;
    while (i < html.size()) {
        if (html[i] == '<') {
            size_t end = html.find('>', i);
            if (end == std::string_view::npos)
                break;
            auto tag = html.substr(i + 1, end - i - 1);
            if (!tag.empty() && tag[0] == '/')
                tag.remove_prefix(1);
            size_t nameEnd = 0;
            while (nameEnd < tag.size() && ascii::isalnum((unsigned char)tag[nameEnd]))
                ++nameEnd;
            std::string name = toLower(tag.substr(0, nameEnd));
            if ((name == "td" || name == "th") && html[i + 1] == '/')
                out += '\t';  // a row's cells apart
            for (auto* b : blockTags) {
                if (name == b) {
                    out += '\n';
                    break;
                }
            }
            if (name == "style" || name == "script") {
                size_t close = html.find("</", end);
                end = close == std::string_view::npos ? html.size() - 1 : html.find('>', close);
                if (end == std::string_view::npos)
                    end = html.size() - 1;
            }
            i = end + 1;
        } else {
            out += html[i++];
        }
    }
    out = htmlUnescape(out);
    // collapse blank lines and trailing spaces
    std::string result;
    for (auto& line : split(out, '\n', true)) {
        auto t = trim(line);
        if (!t.empty()) {
            if (!result.empty())
                result += '\n';
            result += t;
        }
    }
    return result;
}

std::string noteTitle(std::string_view html)
{
    auto text = htmlToText(html);
    auto nl = text.find('\n');
    auto title = text.substr(0, nl);
    if (title.size() > 120) {
        size_t cut = 120;
        while (cut > 0 && ((unsigned char)title[cut] & 0xC0) == 0x80)
            --cut;
        title = title.substr(0, cut) + "\xE2\x80\xA6";
    }
    return title;
}

std::string textToNoteHtml(std::string_view text)
{
    std::string out = "<div data-schema-version=\"9\">";
    for (auto& para : split(text, '\n', true))
        out += "<p>" + htmlEscape(para) + "</p>";
    out += "</div>";
    return out;
}

namespace {

std::string inlineMarkdown(std::string_view line);

bool isCssColor(std::string_view v)
{
    if (v.size() == 4 || v.size() == 7)
        if (v[0] == '#' && std::all_of(v.begin() + 1, v.end(), [](char c) { return ascii::isxdigit((unsigned char)c); }))
            return true;
    return !v.empty() && v.size() <= 20 && std::all_of(v.begin(), v.end(), [](char c) { return ascii::isalpha((unsigned char)c); });
}

// `<span style="color: …; background-color: …">` as the app writes it: the style kept (only
// those two, with a colour as #rgb, #rrggbb or a name), or empty when it is not such a tag.
std::string spanStyle(std::string_view tag)
{
    static const std::regex re(R"re(^<span\s+style\s*=\s*(?:"([^"<>]*)"|'([^'<>]*)')\s*>$)re", std::regex::icase);
    std::match_results<std::string_view::const_iterator> m;
    if (!std::regex_match(tag.begin(), tag.end(), m, re))
        return {};
    std::vector<std::string> kept;
    for (auto& decl : split(m[1].matched ? m[1].str() : m[2].str(), ';', false)) {
        if (trim(decl).empty())
            continue;
        auto colon = decl.find(':');
        if (colon == std::string::npos)
            return {};
        auto name = toLower(trim(decl.substr(0, colon)));
        auto value = trim(decl.substr(colon + 1));
        if ((name != "color" && name != "background-color") || !isCssColor(value))
            return {};
        kept.push_back(name + ": " + toLower(value));
    }
    return join(kept, "; ");
}

// <img data-attachment-key="KEY" width="300" height="200" alt="...">, one of a note's own pictures as
// the app writes it: with those attributes only; empty when it is not such a tag.
std::string ownPicture(std::string_view tag)
{
    static const std::regex re(R"re(^<img((?:\s+(?:data-attachment-key|width|height|alt)="[^"<>]*")+)\s*/?>$)re");
    static const std::regex key(R"re(\sdata-attachment-key="[A-Z0-9]{8}")re");
    std::match_results<std::string_view::const_iterator> m;
    if (tag.size() > 600 || !std::regex_match(tag.begin(), tag.end(), m, re) || !std::regex_search(tag.begin(), tag.end(), key))
        return {};
    return "<img" + m[1].str() + ">";
}

// Inline HTML a note keeps (as the app writes it), at `at` in `line`: <span style="color: …">,
// <u>, <s>, <sub>, <sup>, <strong>, <em>, <a href="…">, each with its closing tag (what is between is
// Markdown too), <br> and the note's own pictures. The HTML and where it ends; or nothing, when the
// tag is another one or is not closed (it is then text).
std::optional<std::pair<std::string, size_t>> inlineHtml(std::string_view line, size_t at)
{
    constexpr auto npos = std::string_view::npos;
    auto gt = line.find('>', at);
    if (gt == npos)
        return std::nullopt;
    auto tag = line.substr(at, gt - at + 1);
    auto lowerTag = toLower(tag);
    if (lowerTag == "<br>" || lowerTag == "<br/>" || lowerTag == "<br />")
        return std::make_pair(std::string("<br>"), gt + 1);
    if (startsWith(tag, "<img")) {
        auto picture = ownPicture(tag);
        return picture.empty() ? std::nullopt : std::make_optional(std::make_pair(picture, gt + 1));
    }
    std::string name, open;
    for (const char* simple : {"u", "s", "sub", "sup", "strong", "em"})
        if (lowerTag == std::string("<") + simple + ">")
            name = simple, open = lowerTag;
    if (startsWith(tag, "<a href=\"") && endsWith(tag, "\">") && std::count(tag.begin(), tag.end(), '"') == 2)
        name = "a", open = std::string(tag);
    if (name.empty() && startsWith(lowerTag, "<span")) {
        auto style = spanStyle(tag);
        if (style.empty())
            return std::nullopt;
        name = "span";
        open = "<span style=\"" + style + "\">";
    }
    if (name.empty())
        return std::nullopt;
    // its closing tag, past those of the same name opened inside it
    int depth = 1;
    for (size_t j = gt + 1; j < line.size(); ++j) {
        if (line[j] != '<')
            continue;
        auto rest = toLower(line.substr(j, name.size() + 3));
        if (rest == "</" + name + ">") {
            if (--depth == 0)
                return std::make_pair(open + inlineMarkdown(line.substr(gt + 1, j - gt - 1)) + "</" + name + ">",
                                      j + name.size() + 3);
        } else if (startsWith(rest, "<" + name) && rest.size() > name.size() + 1 &&
                   (rest[name.size() + 1] == '>' || rest[name.size() + 1] == ' ')) {
            ++depth;
        }
    }
    return std::nullopt;
}

// One line's inline Markdown, escaped for HTML.
std::string inlineMarkdown(std::string_view line)
{
    constexpr auto npos = std::string_view::npos;
    std::string out;
    size_t i = 0;
    while (i < line.size()) {
        char c = line[i];
        if (c == '<') {
            if (auto html = inlineHtml(line, i)) {
                out += html->first;
                i = html->second;
                continue;
            }
        }
        // (\- and the like, and 1\. : at a line's beginning they keep it from being a list)
        if (c == '\\' && i + 1 < line.size() &&
            (std::string_view("\\`*_[]$#<-+>|!").find(line[i + 1]) != npos ||
             (i > 0 && (line[i + 1] == '.' || line[i + 1] == ')') &&
              std::all_of(line.begin(), line.begin() + (long)i, [](char d) { return ascii::isdigit((unsigned char)d); })))) {
            out += htmlEscape(line.substr(i + 1, 1));
            i += 2;
            continue;
        }
        if (c == '`') {
            auto end = line.find('`', i + 1);
            if (end != npos) {
                out += "<code>" + htmlEscape(line.substr(i + 1, end - i - 1)) + "</code>";
                i = end + 1;
                continue;
            }
        }
        if (c == '$' && i + 1 < line.size() && line[i + 1] != ' ' && line[i + 1] != '$') {
            auto end = line.find('$', i + 1);
            if (end != npos && line[end - 1] != ' ') {
                out += "<span class=\"math\">$" + htmlEscape(line.substr(i + 1, end - i - 1)) + "$</span>";
                i = end + 1;
                continue;
            }
        }
        if ((c == '*' || c == '_') && i + 1 < line.size() && line[i + 1] == c) {
            auto end = line.find(line.substr(i, 2), i + 2);
            if (end != npos && end > i + 2) {
                out += "<strong>" + inlineMarkdown(line.substr(i + 2, end - i - 2)) + "</strong>";
                i = end + 2;
                continue;
            }
        }
        // (an _ inside a word, as in snake_case, is not emphasis; nor is nothing: the ** of n**2)
        if ((c == '*' || c == '_') && i + 1 < line.size() && line[i + 1] != ' ' &&
            (c == '*' || i == 0 || !ascii::isalnum((unsigned char)line[i - 1]))) {
            auto end = line.find(c, i + 1);
            if (end != npos && end > i + 1 && line[end - 1] != ' ') {
                out += "<em>" + inlineMarkdown(line.substr(i + 1, end - i - 1)) + "</em>";
                i = end + 1;
                continue;
            }
        }
        if (c == '!' && i + 1 < line.size() && line[i + 1] == '[') {  // an image: ![what it shows](where)
            auto close = line.find("](", i + 2);
            auto end = close == npos ? npos : line.find(')', close + 2);
            if (end != npos) {
                out += "<img src=\"" + htmlEscape(line.substr(close + 2, end - close - 2)) + "\" alt=\"" +
                       htmlEscape(line.substr(i + 2, close - i - 2)) + "\">";
                i = end + 1;
                continue;
            }
        }
        if (c == '[') {
            auto close = line.find("](", i + 1);
            auto end = close == npos ? npos : line.find(')', close + 2);
            if (end != npos) {
                out += "<a href=\"" + htmlEscape(line.substr(close + 2, end - close - 2)) + "\">" +
                       inlineMarkdown(line.substr(i + 1, close - i - 1)) + "</a>";
                i = end + 1;
                continue;
            }
        }
        out += htmlEscape(line.substr(i, 1));
        ++i;
    }
    return out;
}

// "- ", "* ", "+ " ("ul") or "1. ", "1) " ("ol"): the list and where its text begins.
std::pair<std::string, size_t> listItem(std::string_view t)
{
    if (t.size() > 1 && (t[0] == '-' || t[0] == '*' || t[0] == '+') && t[1] == ' ')
        return {"ul", 2};
    size_t d = 0;
    while (d < t.size() && ascii::isdigit((unsigned char)t[d]))
        ++d;
    if (d > 0 && d + 1 < t.size() && (t[d] == '.' || t[d] == ')') && t[d + 1] == ' ')
        return {"ol", d + 2};
    return {"", 0};
}

} // namespace

std::vector<std::string> markdownTableCells(std::string_view line)
{
    auto t = trim(line);
    if (t.find('|') == std::string::npos)
        return {};
    if (startsWith(t, "|"))
        t.erase(0, 1);
    if (endsWith(t, "|") && !endsWith(t, "\\|"))
        t.pop_back();
    std::vector<std::string> cells(1);
    for (size_t i = 0; i < t.size(); ++i) {
        if (t[i] == '\\' && i + 1 < t.size() && t[i + 1] == '|') {
            cells.back() += '|';
            ++i;
        } else if (t[i] == '|') {
            cells.emplace_back();
        } else {
            cells.back() += t[i];
        }
    }
    for (auto& c : cells)
        c = trim(c);
    return cells;
}

std::string markdownTableAlignments(std::string_view line)
{
    if (trim(line).find('-') == std::string::npos)
        return {};
    std::string out;
    for (auto& cell : markdownTableCells(line)) {
        bool left = startsWith(cell, ":"), right = endsWith(cell, ":");
        auto dashes = cell.substr(left ? 1 : 0, cell.size() - (left ? 1 : 0) - (right && cell.size() > 1 ? 1 : 0));
        if (dashes.empty() || dashes.find_first_not_of('-') != std::string::npos)
            return {};
        out += left && right ? 'c' : right ? 'r' : 'l';
    }
    return out;
}

std::string markdownToNoteHtml(std::string_view markdown)
{
    std::string out = "<div data-schema-version=\"9\">";
    std::vector<std::string> lines;
    for (auto& l : split(markdown, '\n', false))
        lines.push_back(!l.empty() && l.back() == '\r' ? l.substr(0, l.size() - 1) : l);
    std::string para;
    struct List {
        std::string kind;
        size_t indent;
    };
    std::vector<List> lists;  // open, each in the last entry of the one before it
    auto flushPara = [&] {
        // ($…$ that is all of a paragraph is a formula on a line of its own, as in the app)
        auto tex = trim(para);
        const bool alone = tex.size() > 2 && tex[0] == '$' && tex.back() == '$' && tex[1] != '$' && tex[tex.size() - 2] != '\\' &&
                           tex.find('$', 1) == tex.size() - 1 && tex[1] != ' ' && tex[tex.size() - 2] != ' ';
        if (alone) {
            tex = tex.substr(1, tex.size() - 2);
            if (startsWith(tex, "\\displaystyle") && !ascii::isalpha((unsigned char)(tex.size() > 13 ? tex[13] : ' ')))
                tex = tex.substr(13);
            out += "<pre class=\"math\">$$" + htmlEscape(trim(tex)) + "$$</pre>";
        } else if (!para.empty()) {
            out += "<p>" + inlineMarkdown(para) + "</p>";
        }
        para.clear();
    };
    auto closeOne = [&] {
        out += "</li></" + lists.back().kind + ">";
        lists.pop_back();
    };
    auto closeList = [&] {
        while (!lists.empty())
            closeOne();
    };
    auto indentOf = [](const std::string& line) {
        size_t n = 0;
        for (char c : line) {
            if (c != ' ' && c != '\t')
                break;
            n += c == '\t' ? 4 : 1;
        }
        return n;
    };
    for (size_t i = 0; i < lines.size(); ++i) {
        auto t = trim(lines[i]);
        if (t.empty()) {
            flushPara();
            // (a list with blank lines between its entries is one all the same, numbered on)
            size_t next = i + 1;
            while (next < lines.size() && trim(lines[next]).empty())
                ++next;
            auto after = next < lines.size() ? listItem(trim(lines[next])).first : std::string();
            if (!lists.empty() && (after.empty() || (after != lists.back().kind && indentOf(lines[next]) <= lists.back().indent)))
                closeList();
            continue;
        }
        if (startsWith(t, "```")) {  // to the closing fence
            flushPara();
            closeList();
            std::string code;
            while (++i < lines.size() && !startsWith(trim(lines[i]), "```"))
                code += (code.empty() ? "" : "\n") + lines[i];
            out += "<pre>" + htmlEscape(code) + "</pre>";
            continue;
        }
        if (startsWith(t, "$$")) {  // a formula on its own lines
            flushPara();
            closeList();
            std::string tex = t.substr(2);
            while ((tex.size() < 2 || !endsWith(trim(tex), "$$")) && i + 1 < lines.size())
                tex += "\n" + lines[++i];
            tex = trim(tex);
            if (endsWith(tex, "$$"))
                tex.resize(tex.size() - 2);
            out += "<pre class=\"math\">$$" + htmlEscape(trim(tex)) + "$$</pre>";
            continue;
        }
        size_t hashes = 0;
        while (hashes < t.size() && t[hashes] == '#')
            ++hashes;
        if (hashes > 0 && hashes <= 6 && hashes < t.size() && t[hashes] == ' ') {
            flushPara();
            closeList();
            auto h = std::to_string(std::min<size_t>(hashes, 3));
            out += "<h" + h + ">" + inlineMarkdown(trim(t.substr(hashes))) + "</h" + h + ">";
            continue;
        }
        if (t == "---" || t == "***" || t == "___") {
            flushPara();
            closeList();
            out += "<hr>";
            continue;
        }
        if (startsWith(t, ">")) {
            flushPara();
            closeList();
            out += "<blockquote>";
            for (;;) {
                if (auto words = trim(t.substr(1)); !words.empty())
                    out += "<p>" + inlineMarkdown(words) + "</p>";
                if (i + 1 >= lines.size() || !startsWith(trim(lines[i + 1]), ">"))
                    break;
                t = trim(lines[++i]);
            }
            out += "</blockquote>";
            continue;
        }
        // a table: a header row, a delimiter row as many columns wide, then rows of cells
        if (auto header = markdownTableCells(t); !header.empty() && i + 1 < lines.size()) {
            auto aligns = markdownTableAlignments(lines[i + 1]);
            if (!aligns.empty() && aligns.size() == header.size()) {
                flushPara();
                closeList();
                auto row = [&](const std::vector<std::string>& cells, const char* tag) {
                    out += "<tr>";
                    for (size_t c = 0; c < aligns.size(); ++c) {
                        std::string align = aligns[c] == 'c' ? " align=\"center\"" : aligns[c] == 'r' ? " align=\"right\"" : "";
                        if (std::string(tag) == "th" && align.empty())
                            align = " align=\"left\"";
                        out += std::string("<") + tag + align + ">" + (c < cells.size() ? inlineMarkdown(cells[c]) : "") +
                               "</" + tag + ">";
                    }
                    out += "</tr>";
                };
                out += "<table>";
                row(header, "th");
                for (i += 2; i < lines.size(); ++i) {
                    auto cells = markdownTableCells(lines[i]);
                    if (cells.empty() || trim(lines[i]).empty())
                        break;
                    row(cells, "td");
                }
                --i;
                out += "</table>";
                continue;
            }
        }
        if (auto [kind, at] = listItem(t); !kind.empty()) {
            flushPara();
            const auto indent = indentOf(lines[i]);
            while (lists.size() > 1 && indent < lists.back().indent)
                closeOne();
            if (!lists.empty() && indent < lists.back().indent + 2) {  // the next one of this list
                if (lists.back().kind != kind) {
                    closeOne();
                    out += "<" + kind + ">";
                    lists.push_back({kind, indent});
                } else {
                    out += "</li>";
                }
            } else {
                out += "<" + kind + ">";
                lists.push_back({kind, indent});
            }
            out += "<li>" + inlineMarkdown(trim(t.substr(at)));
            continue;
        }
        closeList();
        para += (para.empty() ? "" : " ") + t;  // lines of a paragraph run on
    }
    flushPara();
    closeList();
    return out + "</div>";
}

std::string safeFilename(std::string_view name, std::string_view fallback)
{
    std::string out;
    for (char c : name) {
        unsigned char u = (unsigned char)c;
        if (u < 0x20 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' ||
            c == '>' || c == '|')
            out += '_';
        else
            out += c;
    }
    out = trim(out);
    while (!out.empty() && (out.back() == '.' || out.back() == ' '))
        out.pop_back();
    while (!out.empty() && out.front() == '.')
        out.erase(out.begin());
    if (out.size() > 200) {
        auto ext = fs::path(out).extension().string();
        // a name with a dot in it, not an extension, when what follows the dot is longer than all
        // that is kept (200 - its size wrapped round). (Not sooner: a name made from a shorter
        // one, as before, is where its file is kept.)
        if (ext.size() > 200)
            ext.clear();
        size_t cut = 200 - ext.size();
        while (cut > 0 && ((unsigned char)out[cut] & 0xC0) == 0x80)
            --cut;
        out = out.substr(0, cut) + ext;
    }
    return out.empty() ? std::string(fallback) : out;
}

std::string humanSize(uint64_t n)
{
    const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    double v = (double)n;
    int u = 0;
    while (v >= 1024 && u < 4) {
        v /= 1024;
        ++u;
    }
    std::ostringstream os;
    os << std::fixed << std::setprecision(u ? 1 : 0) << v << ' ' << units[u];
    return os.str();
}

std::string urlEncode(std::string_view s)
{
    static const char hex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (ascii::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += (char)c;
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

std::string urlDecode(std::string_view s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && ascii::isxdigit((unsigned char)s[i + 1]) &&
            ascii::isxdigit((unsigned char)s[i + 2])) {
            out += (char)std::stoi(std::string(s.substr(i + 1, 2)), nullptr, 16);
            i += 2;
        } else if (s[i] == '+') {
            out += ' ';
        } else {
            out += s[i];
        }
    }
    return out;
}

// --- creators -------------------------------------------------------------------

std::string creatorName(const Json& c)
{
    if (c.contains("name"))
        return jstr(c, "name");
    auto last = jstr(c, "lastName");
    return last.empty() ? jstr(c, "firstName") : last;
}

std::string creatorSummary(const Json& creators, const std::string& primaryType)
{
    if (!creators.is_array() || creators.empty())
        return {};
    std::vector<std::string> names;
    for (const char* type : {primaryType.c_str(), "editor", "contributor"}) {
        for (auto& c : creators)
            if (jstr(c, "creatorType") == type)
                names.push_back(creatorName(c));
        if (!names.empty())
            break;
    }
    if (names.empty())
        for (auto& c : creators)
            names.push_back(creatorName(c));
    if (names.size() == 1)
        return names[0];
    if (names.size() == 2)
        return names[0] + " and " + names[1];
    return names[0] + " et al.";
}

// --- files ----------------------------------------------------------------------

fs::path u8path(const std::string& utf8)
{
#if defined(__cpp_char8_t)
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
#else
    return fs::u8path(utf8);
#endif
}

std::string pathString(const fs::path& p)
{
#if defined(__cpp_char8_t)
    auto s = p.u8string();
    return std::string(s.begin(), s.end());
#else
    return p.u8string();
#endif
}

std::string readFile(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw Error("cannot read " + pathString(path));
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void writeFileAtomic(const fs::path& path, std::string_view data)
{
    if (path.has_parent_path())
        fs::create_directories(path.parent_path());
    auto tmp = path;
    tmp += ".tmp" + std::to_string(nowMillis() % 100000);
    std::error_code ec;
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out)
            throw Error("cannot write " + pathString(tmp));
        out.write(data.data(), (std::streamsize)data.size());
        out.close();  // flushes: a full disk shows here, and must not replace the file with a part of it
        if (!out) {
            fs::remove(tmp, ec);
            throw Error("write failed: " + pathString(tmp));
        }
    }
    fs::rename(tmp, path, ec);
    if (ec) {
        fs::remove(path, ec);
        fs::rename(tmp, path);
    }
}

std::string guessContentType(const fs::path& path)
{
    static const std::pair<const char*, const char*> types[] = {
        {".pdf", "application/pdf"}, {".epub", "application/epub+zip"}, {".html", "text/html"},
        {".htm", "text/html"}, {".txt", "text/plain"}, {".md", "text/markdown"}, {".png", "image/png"},
        {".jpg", "image/jpeg"}, {".jpeg", "image/jpeg"}, {".gif", "image/gif"}, {".webp", "image/webp"},
        {".svg", "image/svg+xml"}, {".djvu", "image/vnd.djvu"}, {".doc", "application/msword"},
        {".docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"},
        {".odt", "application/vnd.oasis.opendocument.text"}, {".ppt", "application/vnd.ms-powerpoint"},
        {".pptx", "application/vnd.openxmlformats-officedocument.presentationml.presentation"},
        {".xls", "application/vnd.ms-excel"}, {".csv", "text/csv"}, {".json", "application/json"},
        {".zip", "application/zip"}, {".mp4", "video/mp4"}, {".mp3", "audio/mpeg"}, {".bib", "application/x-bibtex"},
        {".ris", "application/x-research-info-systems"}, {".xml", "application/xml"}};
    auto ext = toLower(pathString(path.extension()));
    for (auto& [e, t] : types)
        if (ext == e)
            return t;
    return "application/octet-stream";
}

} // namespace on
