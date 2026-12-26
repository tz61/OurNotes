#include "core/passages.h"

#include <algorithm>

#include "core/ascii.h"
#include "core/util.h"

namespace on {

namespace {

// A text as it is compared: folded, with the place of each of its bytes in the text
struct Folded {
    std::string s;
    std::vector<size_t> at;

    explicit Folded(std::string_view text)
    {
        s.reserve(text.size());
        at.reserve(text.size());
        for (size_t i = 0; i < text.size();) {
            size_t n = 1;
            while (i + n < text.size() && ((unsigned char)text[i + n] & 0xC0) == 0x80)
                ++n;
            auto c = normalize(text.substr(i, n));
            if (c == "\xC2\xAD")  // (a soft hyphen)
                c = "-";
            s += c;
            at.insert(at.end(), c.size(), i);
            i += n;
        }
        at.push_back(text.size());
    }
};

bool isGap(char c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '-'; }
bool isBlank(char c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r'; }
bool isWord(char c) { return ascii::isalnum((unsigned char)c) || ((unsigned char)c & 0x80); }

// Does `needle` begin at `i` of `s`? Where it ends; or npos. A blank or a hyphen of either is any blanks
// and hyphens, or none, of the other; but blanks within a word that has none there are another word's.
size_t endOf(const std::string& s, size_t i, const std::string& needle)
{
    size_t k = 0;
    while (k < needle.size()) {
        if (isGap(needle[k])) {
            while (k < needle.size() && isGap(needle[k]))
                ++k;
            while (i < s.size() && isGap(s[i]))
                ++i;
            continue;
        }
        if (i >= s.size())
            return std::string::npos;
        if (s[i] == needle[k]) {
            ++i, ++k;
            continue;
        }
        if (s[i] == '-' && k > 0) {  // "whole-body" for wholebody; "mod-\nel" for model
            ++i;
            while (i < s.size() && isBlank(s[i]))
                ++i;
            if (i < s.size() && s[i] == needle[k])
                continue;
        }
        return std::string::npos;
    }
    return i;
}

struct Hit {
    size_t from, to;
};

std::vector<Hit> hitsOf(const std::string& s, const std::string& needle)
{
    std::vector<Hit> out;
    size_t skip = 0;
    while (skip < needle.size() && isGap(needle[skip]))
        ++skip;
    if (skip == needle.size())
        return out;
    // (short words only where a word begins: "RL" is not in "world")
    size_t letters = 0;
    for (char c : needle)
        letters += ((unsigned char)c & 0xC0) != 0x80 ? 1 : 0;
    const bool whole = letters <= 3 && (unsigned char)needle[skip] < 0x80 && isWord(needle[skip]);
    for (size_t i = 0; (i = s.find(needle[skip], i)) != std::string::npos; ++i) {
        if (whole && i > 0 && isWord(s[i - 1]))
            continue;
        if (auto to = endOf(s, i, needle); to != std::string::npos) {
            if (whole && to < s.size() && ascii::isalpha((unsigned char)s[to]) && s[to] != 's')
                continue;
            out.push_back({i, to});
            i = std::max(i, to - 1);
        }
    }
    return out;
}

// Where a sentence begins at or before `at`, no more than `most` before; else a word
size_t beginning(std::string_view text, size_t at, size_t most)
{
    const size_t least = at > most ? at - most : 0;
    size_t word = at;
    for (size_t i = at; i > least; --i) {
        const char c = text[i - 1];
        if (!isBlank(c))
            continue;
        word = i;
        if (i < 2)
            continue;
        // ("et al. ", "Fig. 3": no end; nor a digit's)
        const char before = text[i - 2];
        if ((before == '.' || before == '?' || before == '!') && i < text.size() && ascii::isupper((unsigned char)text[i]) && i > 4 &&
            text.substr(i - 4, 2) != "al" && !(ascii::isupper((unsigned char)text[i - 3])))
            return i;
        if (i >= 4 && (text.substr(i - 4, 3) == "\xE3\x80\x82" || text.substr(i - 4, 3) == "\xEF\xBC\x81"))
            return i;
    }
    if (least == 0)
        return 0;
    if (word == at)  // (no blank there, as in Chinese)
        for (word = least; word < at && ((unsigned char)text[word] & 0xC0) == 0x80;)
            ++word;
    return word;
}

size_t ending(std::string_view text, size_t at, size_t most)
{
    const size_t last = std::min(text.size(), at + most);
    size_t word = at;
    for (size_t i = at; i < last; ++i) {
        if (isBlank(text[i])) {
            word = i;
            if (i > 0 && (text[i - 1] == '.' || text[i - 1] == '?' || text[i - 1] == '!') && i > 3 && text.substr(i - 3, 2) != "al" &&
                i + 1 < text.size() && ascii::isupper((unsigned char)text[i + 1]) && i - at > 60)
                return i;
        } else if (i + 3 <= text.size() && text.substr(i, 3) == "\xE3\x80\x82" && i > at) {
            return i + 3;
        }
    }
    if (last == text.size())
        return last;
    if (word == at)
        for (word = last; word > at && ((unsigned char)text[word] & 0xC0) == 0x80;)
            --word;
    return word;
}

} // namespace

std::string joinLines(std::string_view text)
{
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c != '\n' && c != '\r') {
            out += c;
            continue;
        }
        while (i + 1 < text.size() && (text[i + 1] == '\n' || text[i + 1] == '\r'))
            ++i;
        while (!out.empty() && out.back() == ' ')
            out.pop_back();
        const bool lower = i + 1 < text.size() && ascii::islower((unsigned char)text[i + 1]);
        if (lower && out.size() > 1 && out.back() == '-' && ascii::isalpha((unsigned char)out[out.size() - 2]))
            out.pop_back();
        else if (lower && endsWith(out, "\xC2\xAD"))
            out.resize(out.size() - 2);
        else if (!out.empty())
            out += ' ';
    }
    return trim(out);
}

Passages findPassages(const std::vector<std::string>& pages, std::string_view words, size_t around)
{
    Passages out;
    std::vector<std::string> each;  // the words, and phrases in quotes
    for (auto& t : searchTokens(words))
        if (!trim(t).empty())
            each.push_back(trim(t));
    if (each.empty())
        return out;
    const auto phrase = replaceAll(join(each, " "), "\"", "");

    struct Page {
        Folded folded;
        std::vector<Hit> hits;
    };
    std::vector<Page> read;
    read.reserve(pages.size());
    bool any = false;
    for (auto& p : pages) {
        read.push_back({Folded(p), {}});
        read.back().hits = hitsOf(read.back().folded.s, phrase);
        any = any || !read.back().hits.empty();
    }
    if (!any && each.size() > 1) {
        out.together = false;
        for (auto& p : read) {
            // places that have them all: from one of a word on, as far as the last of the others
            std::vector<std::vector<Hit>> all;
            for (auto& w : each) {
                all.push_back(hitsOf(p.folded.s, w));
                out.alone[w] += (int)all.back().size();
            }
            size_t end = 0;
            for (size_t i = 0;; ++i) {
                size_t from = std::string::npos;
                for (auto& hits : all)  // the next one of any word
                    for (auto& h : hits)
                        if (h.from >= end) {
                            from = std::min(from, h.from);
                            break;
                        }
                if (from == std::string::npos)
                    break;
                size_t to = from;
                bool every = true;
                for (auto& hits : all) {
                    auto h = std::find_if(hits.begin(), hits.end(), [&](const Hit& x) { return x.from >= from; });
                    if (h == hits.end() || h->to > from + around) {
                        every = false;
                        break;
                    }
                    to = std::max(to, h->to);
                }
                if (every) {
                    p.hits.push_back({from, to});
                    any = true;
                }
                end = every ? to : from + 1;
            }
        }
        if (any)
            out.alone.clear();
    } else if (!any) {
        out.alone[each[0]] = 0;
    }

    for (size_t n = 0; n < pages.size(); ++n) {
        std::string_view text = pages[n];
        size_t from = 0, to = 0;
        bool open = false;
        auto add = [&] {
            if (open)
                out.found.push_back({(int)n, joinLines(text.substr(from, to - from))});
            open = false;
        };
        for (auto& h : read[n].hits) {
            const size_t first = read[n].folded.at[h.from], last = read[n].folded.at[h.to];
            const size_t room = around > last - first ? (around - (last - first)) / 2 : 0;
            if (open && last <= to)
                continue;
            auto a = beginning(text, first, room), b = ending(text, last, room);
            if (open && a < to && b - from <= around * 2) {
                to = b;
                continue;
            }
            add();
            from = std::max(a, std::min(to, first));
            to = b;
            open = true;
        }
        add();
    }
    return out;
}

} // namespace on
