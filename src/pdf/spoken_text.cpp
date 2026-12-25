#include "pdf/spoken_text.h"

#include "core/ascii.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>

namespace on::pdf {

namespace {

// --- letters ---------------------------------------------------------------------------------

bool isBlank(uint32_t c) { return c == ' ' || c == '\t' || c == 0xA0 || (c >= 0x2000 && c <= 0x200B) || c == 0x202F || c == 0x3000; }
bool isDigit(uint32_t c) { return c >= '0' && c <= '9'; }
bool isGreek(uint32_t c) { return (c >= 0x370 && c <= 0x3FF) || c == 0xB5; }
bool isLatin(uint32_t c)
{
    return (c < 0x80 && ascii::isalpha((int)c)) || (c >= 0xC0 && c <= 0x24F && c != 0xD7 && c != 0xF7) || (c >= 0x1E00 && c <= 0x1EFF);
}
bool isKana(uint32_t c) { return (c >= 0x3041 && c <= 0x30FF && c != 0x30FB) || (c >= 0x31F0 && c <= 0x31FF); }
// Written without spaces between its words: each letter is a word here
bool isCjk(uint32_t c)
{
    return isKana(c) || c == 0x3005 || c == 0x3007 || (c >= 0x3400 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0x20000 && c <= 0x3FFFF);
}
bool isLetter(uint32_t c)
{
    return isLatin(c) || isGreek(c) || isCjk(c) || (c >= 0x400 && c < 0x2000) || (c >= 0xAC00 && c <= 0xD7A3);
}
bool isLower(uint32_t c)
{
    if (c < 0x80)
        return ascii::islower((int)c);
    return (c >= 0xDF && c <= 0xFF && c != 0xF7) || (c >= 0x100 && c < 0x180 && c % 2) || (c >= 0x3B1 && c <= 0x3C9) || (c >= 0x430 && c <= 0x45F);
}
bool isUpper(uint32_t c) { return isLatin(c) && !isLower(c); }

bool isBullet(uint32_t c)
{
    return c == 0x2022 || c == 0x2023 || c == 0x2043 || c == 0x25CF || c == 0x25CB || c == 0x25E6 || c == 0x25AA || c == 0x25A0 || c == 0x25B6 ||
           c == 0x2219 || c == 0xB7 || c == 0xF0B7 || c == 0xF0A7;
}
bool isCjkStop(uint32_t c) { return c == 0x3002 || c == 0xFF01 || c == 0xFF1F || c == 0xFF0E; }
bool isCjkMark(uint32_t c) { return (c >= 0x3001 && c <= 0x3002) || (c >= 0x3008 && c <= 0x3011) || (c >= 0xFF01 && c <= 0xFF0F) || (c >= 0xFF1A && c <= 0xFF1F); }
bool isPause(uint32_t c) { return c == '.' || c == ',' || c == ';' || c == ':' || c == '!' || c == '?' || c == 0x2026 || c == 0x3001 || isCjkStop(c) || c == 0xFF0C || c == 0xFF1A || c == 0xFF1B; }
bool isClosing(uint32_t c) { return c == ')' || c == ']' || c == '"' || c == '\'' || c == 0x2019 || c == 0x201D || c == 0xBB || c == 0x300D || c == 0x300F || c == 0xFF09 || c == 0x3011 || c == 0x300B; }
bool isOpening(uint32_t c) { return c == '(' || c == '[' || c == 0x201C || c == 0x2018 || c == 0xAB || c == 0xFF08 || c == 0x3008 || c == 0x300A || c == 0x300C || c == 0x300E || c == 0x3010; }
bool isNoteMark(uint32_t c) { return c == '*' || c == 0x2217 || c == 0x2020 || c == 0x2021 || c == 0xA7 || c == 0xB6; }

// What a formula is written with. Odd: what cannot be said in a word, or stands over or under something
bool isOperator(uint32_t c)
{
    return c == '=' || c == '+' || c == '<' || c == '>' || c == '|' || c == '^' || c == '~' || c == 0xB1 || c == 0xD7 || c == 0xF7 || c == 0xAC ||
           (c >= 0x2190 && c <= 0x22FF && c != 0x2217 && c != 0x2219 && c != 0x22C5) || (c >= 0x27C0 && c <= 0x27FF) || (c >= 0x2900 && c <= 0x2AFF);
}
bool isOdd(uint32_t c)
{
    return c == '{' || c == '}' || c == '\\' || c == '|' || c == 0x2C6 || c == 0x2D9 || c == 0x2DC || c == 0xAF || c == 0xA8 || (c >= 0x300 && c <= 0x36F) ||
           c == 0xFFFD || (c >= 0xE000 && c <= 0xF8FF) || c < 0x20 || (c >= 0x2207 && c <= 0x2207) || c == 0x220F || c == 0x2211 || c == 0x221A ||
           (c >= 0x222B && c <= 0x2233) || c == 0x2225 || c == 0x22A4 || c == 0x2299;
}

const char* const kGreek[] = {"alpha", "beta", "gamma", "delta", "epsilon", "zeta", "eta", "theta", "iota", "kappa", "lambda", "mu", "nu",
                              "xi", "omicron", "pi", "rho", "sigma", "sigma", "tau", "upsilon", "phi", "chi", "psi", "omega"};

std::string greekName(uint32_t c)
{
    if (c >= 0x3B1 && c <= 0x3C9)
        return kGreek[c - 0x3B1];
    if (c >= 0x391 && c <= 0x3A9)
        return kGreek[c - 0x391];
    return c == 0xB5 ? "mu" : c == 0x3F5 || c == 0x3F6 ? "epsilon" : c == 0x3D1 ? "theta" : c == 0x3D5 ? "phi" : c == 0x3D6 ? "pi" : c == 0x3F1 ? "rho" : c == 0x3F0 ? "kappa" : "";
}

enum class Tongue { Other, English, Chinese };

std::string operatorName(uint32_t c, Tongue tongue)
{
    static const std::map<uint32_t, std::pair<const char*, const char*>> names = {
        {'=', {"equals", "等于"}},          {'+', {"plus", "加"}},
        {0x2212, {"minus", "减"}},          {'<', {"is less than", "小于"}},
        {'>', {"is greater than", "大于"}}, {0x2264, {"is at most", "小于等于"}},
        {0x2265, {"is at least", "大于等于"}}, {0xD7, {"times", "乘"}},
        {0xF7, {"divided by", "除以"}},     {0xB1, {"plus or minus", "正负"}},
        {0x2248, {"is about", "约等于"}},   {0x223C, {"about", "约"}},
        {'~', {"about", "约"}},             {0x2243, {"is about", "约等于"}},
        {0x2208, {"in", "属于"}},           {0x2260, {"is not", "不等于"}},
        {0x221E, {"infinity", "无穷"}},     {0x2192, {"to", "到"}},
        {0x2202, {"partial", "偏"}},        {0x221D, {"is proportional to", "正比于"}},
        {0x2205, {"the empty set", "空集"}},
    };
    auto it = names.find(c);
    if (it == names.end())
        return {};
    if (tongue == Tongue::English)
        return it->second.first;
    if (tongue == Tongue::Chinese)
        return it->second.second;
    std::string sign;
    appendUtf8(sign, c);
    return sign;
}

// --- the lines of a page, as they are seen ------------------------------------------------------

struct Row {
    std::vector<int> lines;  // PageText::lines, from left to right
    float x0 = 0, x1 = 0, y0 = 0, y1 = 0;  // of its letters, without what is over and under them
    float size = 0;
    int block = 0;
    int cells = 1;       // apart from each other as a table's are
    int words = 0;       // ordinary ones; letters of Chinese and Japanese count for half of one
    int others = 0;      // numbers, single letters, signs
    int functions = 0;   // words of formulas ("max", "log"), among the words
    bool formula = false;  // nothing but one
    bool sentence() const { return words >= 5 && words > others; }
    float height() const { return y1 - y0; }
};

float sizeOf(const PageText& text, int from, int count)
{
    std::map<int, int> sizes;
    bool capitals = true;
    for (int i = from; i < from + count; ++i)
        if (auto& ch = text.chars[i]; !isBlank(ch.c)) {
            ++sizes[(int)std::lround(ch.size * 4)];
            capitals = capitals && !isLower(ch.c) && !isCjk(ch.c);
        }
    // ("I. INTRODUCTION" in small capitals: as large as its first letters)
    if (capitals && sizes.size() == 2 && sizes.rbegin()->first < 1.4 * sizes.begin()->first && sizes.rbegin()->second >= 2)
        return sizes.rbegin()->first / 4.f;
    int best = 0, most = 0;
    for (auto& [size, n] : sizes)
        if (n >= most) {
            most = n;
            best = size;
        }
    return best / 4.f;
}

float middle(std::vector<float>& v)
{
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

// Written up or down the page
bool isTurned(const PageText& text, const TextLine& line)
{
    if (line.vertical || line.count < 3)
        return false;
    auto& a = text.chars[line.first].box;
    auto& b = text.chars[line.first + line.count - 1].box;
    return std::fabs((a.y0 + a.y1) - (b.y0 + b.y1)) > std::fabs((a.x0 + a.x1) - (b.x0 + b.x1));
}

std::string lettersOf(const PageText& text, const TextLine& line)
{
    std::string out;
    for (int i = line.first; i < line.first + line.count; ++i)
        if (uint32_t c = text.chars[i].c; c < 0x80 ? ascii::isalpha((int)c) : isLetter(c))
            appendUtf8(out, c < 0x80 ? (uint32_t)ascii::tolower((int)c) : c);
    return out;
}

int digitsOf(const PageText& text, const TextLine& line)
{
    int n = 0;
    for (int i = line.first; i < line.first + line.count; ++i)
        n += isDigit(text.chars[i].c);
    return n;
}

constexpr float kMargin = 0.11f;

// At the top or the bottom of a page: -1, 1; 0: neither
int marginOf(const TextLine& line, Size page)
{
    return line.box.y1 < kMargin * page.height ? -1 : line.box.y0 > (1 - kMargin) * page.height ? 1 : 0;
}

// A page's number, running heads and feet: they are on the pages before or after as well
std::vector<char> besideText(Document& doc, int page)
{
    const PageText& text = doc.text(page);
    const auto size = doc.pageSize(page);
    std::vector<char> out(text.lines.size(), 0);
    std::vector<int> margin;
    for (int i = 0; i < (int)text.lines.size(); ++i) {
        auto& line = text.lines[i];
        if (isTurned(text, line)) {
            out[i] = 1;
            continue;
        }
        const int where = marginOf(line, size);
        if (where == 0)
            continue;
        const auto letters = lettersOf(text, line);
        const int digits = digitsOf(text, line);
        static const std::set<std::string> around = {"", "page", "pageof", "of", "p", "pg", "第页", "第页共页", "共页第页", "页"};
        const bool roman = !letters.empty() && letters.size() <= 6 && letters.find_first_not_of("ivxl") == std::string::npos && digits == 0;
        if ((digits > 0 && digits <= 8 && around.count(letters)) || (roman && line.count <= 8)) {
            out[i] = 1;
            continue;
        }
        static const char* const notices[] = {"preprint", "underreview", "conferenceon", "conferencepaper", "proceedingsof", "copyright", "licensedto", "arxiv", "doiorg", "authorizedlicensed", "downloadedfrom"};
        if (std::any_of(std::begin(notices), std::end(notices), [&](auto* n) { return letters.find(n) != std::string::npos; })) {
            out[i] = 1;
            continue;
        }
        if (letters.size() >= 3)
            margin.push_back(i);
    }
    for (int other : {page - 1, page + 1, page - 2, page + 2}) {
        if (margin.empty() || other < 0 || other >= doc.pageCount())
            continue;
        const PageText& there = doc.text(other);
        const auto thereSize = doc.pageSize(other);
        for (auto& line : there.lines) {
            const int where = marginOf(line, thereSize);
            if (where == 0)
                continue;
            const auto letters = lettersOf(there, line);
            const float y = where < 0 ? line.box.y0 : thereSize.height - line.box.y1;
            for (int i : margin) {
                auto& mine = text.lines[i];
                if (!out[i] && marginOf(mine, size) == where && std::fabs((where < 0 ? mine.box.y0 : size.height - mine.box.y1) - y) < 8 &&
                    lettersOf(text, mine) == letters)
                    out[i] = 1;
            }
        }
    }
    // A manuscript's line numbers, under each other at the side
    std::map<int, std::vector<std::pair<int, int>>> columns;  // where they end: number, line
    for (int i = 0; i < (int)text.lines.size(); ++i) {
        auto& line = text.lines[i];
        if (line.count > 5 || digitsOf(text, line) == 0)
            continue;
        int n = 0;
        bool number = true;
        for (int k = line.first; k < line.first + line.count; ++k) {
            const uint32_t c = text.chars[k].c;
            number = number && (isDigit(c) || isBlank(c));
            if (isDigit(c))
                n = n * 10 + int(c - '0');
        }
        if (number)
            columns[(int)std::lround(line.box.x1 / 4)].push_back({n, i});
    }
    for (auto& [x, numbers] : columns) {
        int steps = 0;
        for (size_t k = 1; k < numbers.size(); ++k)
            steps += numbers[k].first == numbers[k - 1].first + 1;
        if (steps >= 10 && steps * 10 >= (int)numbers.size() * 8)
            for (auto& number : numbers)
                out[number.second] = 1;
    }
    return out;
}

const std::set<std::string>& functionNames()
{
    static const std::set<std::string> names = {"log", "ln", "exp", "max", "min", "arg", "argmax", "argmin", "softmax", "sup", "inf", "lim", "det", "tr",
                                                "diag", "sin", "cos", "tan", "tanh", "sign", "clip", "st", "if", "otherwise", "for", "and", "where", "with", "subject", "to"};
    return names;
}

// Counts what a line is made of
void weigh(const PageText& text, Row& row)
{
    int cjk = 0, functions = 0, signs = 0;
    std::string word;
    int letters = 0, digits = 0, odd = 0, marks = 0, small = 0;
    auto done = [&] {
        if (letters + digits + odd + marks > 0) {
            signs += odd;
            if (letters >= 2 && odd == 0 && digits <= letters && small == 0) {
                ++row.words;
                functions += functionNames().count(word);
            } else if (letters + digits + odd > 0) {
                ++row.others;
            }
        }
        word.clear();
        letters = digits = odd = marks = small = 0;
    };
    for (int l : row.lines) {
        auto& line = text.lines[l];
        for (int i = line.first; i < line.first + line.count; ++i) {
            auto& ch = text.chars[i];
            if (isBlank(ch.c)) {
                done();
            } else if (isCjk(ch.c)) {
                done();
                ++cjk;
            } else if (isLetter(ch.c)) {
                if (isGreek(ch.c))
                    ++odd;
                ++letters;
                small += ch.size < 0.82f * row.size && !isUpper(ch.c);
                if (ch.c < 0x80)
                    word += (char)ascii::tolower((int)ch.c);
            } else if (isDigit(ch.c)) {
                ++digits;
            } else if (isOperator(ch.c) || isOdd(ch.c)) {
                ++odd;
            } else {
                ++marks;
            }
        }
        done();
    }
    row.functions = functions;
    row.formula = cjk == 0 && row.words - functions == 0 && signs > 0;
    row.words += cjk / 2;
}

std::vector<Row> rowsOf(const PageText& text, const std::vector<char>& left)
{
    std::vector<Row> rows;
    for (int l = 0; l < (int)text.lines.size(); ++l) {
        auto& line = text.lines[l];
        if (left[l])
            continue;
        Row row;
        row.lines = {l};
        row.block = line.block;
        row.size = sizeOf(text, line.first, line.count);
        if (row.size <= 0)
            continue;
        std::vector<float> tops, bottoms;
        bool any = false;
        for (int i = line.first; i < line.first + line.count; ++i) {
            auto& ch = text.chars[i];
            if (isBlank(ch.c))
                continue;
            row.x0 = any ? std::min(row.x0, ch.box.x0) : ch.box.x0;
            row.x1 = any ? std::max(row.x1, ch.box.x1) : ch.box.x1;
            any = true;
            if (ch.size > 0.9f * row.size) {
                tops.push_back(ch.box.y0);
                bottoms.push_back(ch.box.y1);
            }
        }
        row.y0 = tops.empty() ? line.box.y0 : middle(tops);
        row.y1 = bottoms.empty() ? line.box.y1 : middle(bottoms);
        weigh(text, row);
        if (!rows.empty() && !line.vertical) {
            // a formula within a line is often several to MuPDF, and a table's cells are
            auto& last = rows.back();
            const float em = std::max(last.size, row.size), gap = row.x0 - last.x1;
            const float both = std::min(last.y1, row.y1) - std::max(last.y0, row.y0);
            if (both > 0.4f * std::min(last.height(), row.height()) && gap > -1.6f * em && row.x0 > text.lines[last.lines.back()].box.x0 &&
                !(gap > 1.8f * em && last.words >= 4 && row.words >= 4)) {
                last.lines.push_back(l);
                last.x1 = std::max(last.x1, row.x1);
                last.words += row.words;
                last.others += row.others;
                last.functions += row.functions;
                last.formula = last.formula && (row.formula || row.words == 0);
                if (gap > 1.8f * em)
                    ++last.cells;
                if (row.size > last.size * 1.05f && row.words >= last.words / 2) {
                    last.size = row.size;
                    last.y0 = row.y0;
                    last.y1 = row.y1;
                }
                continue;
            }
        }
        rows.push_back(std::move(row));
    }
    // What stands by itself next to a formula is of it: "max", "subject to", "(3)"
    std::vector<char> parts(rows.size(), 0);
    for (size_t i = 0; i < rows.size(); ++i)
        parts[i] = !rows[i].formula && rows[i].words <= 2 && rows[i].functions >= rows[i].words && !(i > 0 && rows[i - 1].sentence() && rows[i - 1].block == rows[i].block && rows[i].others == 0);
    for (int way : {1, -1})
        for (size_t k = 0; k < rows.size(); ++k) {
            const size_t i = way > 0 ? k : rows.size() - 1 - k;
            const size_t next = i - (size_t)way;
            if (parts[i] && next < rows.size() && rows[next].formula && std::fabs(rows[i].y0 - rows[next].y0) < 3 * std::max(rows[i].size, rows[next].size))
                rows[i].formula = true;
        }
    return rows;
}

std::string startOf(const PageText& text, const Row& row, size_t most)
{
    std::string out;
    for (int l : row.lines)
        for (int i = text.lines[l].first; i < text.lines[l].first + text.lines[l].count && out.size() < most; ++i)
            if (!out.empty() || !isBlank(text.chars[i].c))
                appendUtf8(out, text.chars[i].c);
    return out;
}

const TextChar* firstOf(const PageText& text, const Row& row)
{
    for (int l : row.lines)
        for (int i = text.lines[l].first; i < text.lines[l].first + text.lines[l].count; ++i)
            if (!isBlank(text.chars[i].c))
                return &text.chars[i];
    return nullptr;
}

const TextChar* lastOf(const PageText& text, const Row& row)
{
    for (auto l = row.lines.rbegin(); l != row.lines.rend(); ++l)
        for (int i = text.lines[*l].first + text.lines[*l].count - 1; i >= text.lines[*l].first; --i)
            if (!isBlank(text.chars[i].c))
                return &text.chars[i];
    return nullptr;
}

// "Figure 3:", "Table II", "Algorithm 1", "图 2"
bool isCaption(const PageText& text, const Row& row)
{
    auto s = startOf(text, row, 24);
    static const char* const names[] = {"Figure", "FIGURE", "Fig.", "FIG.", "Table", "TABLE", "Tab.", "Algorithm", "ALGORITHM", "Listing", "Scheme", "Extended Data", "图", "表", "図"};
    for (auto* name : names) {
        if (s.rfind(name, 0) != 0)
            continue;
        size_t i = std::char_traits<char>::length(name);
        while (i < s.size() && (s[i] == ' ' || s[i] == '.' || s[i] == '\xC2' || s[i] == '\xA0'))
            ++i;
        return i < s.size() && (ascii::isdigit((unsigned char)s[i]) || s[i] == 'I' || s[i] == 'V' || s[i] == 'X' || s[i] == 'S' || s[i] == 'A' || s[i] == 'F' || s[i] == 'T');
    }
    return false;
}

// A footnote begins with a mark of its own
bool isNote(const PageText& text, const Row& row)
{
    auto* c = firstOf(text, row);
    return c && (isNoteMark(c->c) || (isDigit(c->c) && c->size < 0.82f * row.size));
}

// "12: end for": of an algorithm written in steps
bool isStep(const PageText& text, const Row& row)
{
    auto s = startOf(text, row, 5);
    const size_t i = s.find_first_not_of("0123456789");
    return i != 0 && i != std::string::npos && i <= 3 && s[i] == ':' && (i + 1 == s.size() || !ascii::isdigit((unsigned char)s[i + 1]));
}

bool isStop(uint32_t c) { return c == '.' || c == '!' || c == '?' || isCjkStop(c); }

// --- the words ------------------------------------------------------------------------------

struct Letter {
    uint32_t c = 0;
    int at = -1;  // PageText::chars; -1: a space put in
    int row = 0;
    bool small = false;   // under or over the line
    bool raised = false;
};

constexpr int kLongest = 5;  // of a formula that is said: letters, numbers and signs

enum class Kind { Word, Number, Formula, Sign };

struct Token {
    std::vector<Letter> letters;
    int row = 0;
    bool first = false;   // of its row
    bool joined = false;  // no space before it
    Kind kind = Kind::Word;
};

class Teller {
public:
    Teller(const PageText& text, const std::vector<Row>& rows, Tongue tongue) : text_(text), rows_(rows), tongue_(tongue) {}

    std::vector<SpokenWord> tell(const std::vector<int>& rows, bool* broken);
    // Where the rest of a word broken at the page's end is
    static bool isBreak(uint32_t c) { return c == '-' || c == 0xAD || c == 0x2010; }

private:
    void collect(const std::vector<int>& rows);
    void dropCitations();
    void dropNoteMarks();
    void split();
    Kind kindOf(const Token& t) const;
    bool newSentence(int a, int b) const;  // between two rows
    int weight(const Token& t) const;      // of a formula's part, for the ear
    std::string say(const Token& t) const;
    std::string plain(const Token& t) const;
    void add(const Token& t, std::string words);
    void close(const std::vector<Letter>& from);  // the punctuation after what is left out
    void ends();

    const PageText& text_;
    const std::vector<Row>& rows_;
    Tongue tongue_;
    std::vector<Letter> letters_;
    std::vector<Token> tokens_;
    std::vector<SpokenWord> out_;
    std::set<std::string> known_;  // the page's words, to tell a compound's hyphen from a broken word's
    friend SpokenPage on::pdf::spokenPage(Document&, int);
};

std::string lowered(const std::string& s)
{
    std::string out;
    for (unsigned char c : s)
        out += c < 0x80 ? (char)ascii::tolower(c) : (char)c;
    return out;
}

void Teller::collect(const std::vector<int>& rows)
{
    letters_.clear();
    for (int r : rows) {
        auto& row = rows_[r];
        if (!letters_.empty())
            letters_.push_back({' ', -1, r});
        const TextChar* previous = nullptr;
        for (int l : row.lines) {
            auto& line = text_.lines[l];
            for (int i = line.first; i < line.first + line.count; ++i) {
                auto& ch = text_.chars[i];
                if (i == line.first && previous && !isBlank(ch.c) && !isBlank(previous->c)) {
                    // (a large first letter is in a line of its own, and its word goes on)
                    const bool initial = previous->size > 1.5f * ch.size && isUpper(previous->c) && isUpper(ch.c);
                    if (!initial && ch.box.x0 - previous->box.x1 > 0.12f * row.size)
                        letters_.push_back({' ', -1, r});
                }
                Letter letter{ch.c, i, r};
                if (ch.size < 0.82f * row.size && !isBlank(ch.c)) {
                    // Small capitals stand on the line, as the letters before them do
                    letter.small = !(isUpper(ch.c) && ch.box.y1 <= row.y1 + 0.02f * row.size && ch.box.y1 > row.y1 - 0.12f * row.size);
                    letter.raised = ch.box.y1 < row.y1 - 0.18f * row.size;
                }
                letters_.push_back(letter);
                previous = &ch;
            }
        }
    }
}

// "[12]", "[3, 4]–[6]", "[Smi20]", "(Smith et al., 2020; Jones and Lee, 2019a)"
void Teller::dropCitations()
{
    const int n = (int)letters_.size();
    std::vector<char> gone(n, 0);
    auto number = [&](int a, int b) {  // "12", "Smi20", "HS+97a"
        int digits = 0, others = 0;
        for (int k = a; k < b; ++k)
            if (isDigit(letters_[k].c))
                ++digits;
            else if (isLatin(letters_[k].c) || letters_[k].c == '+')
                ++others;
            else
                return false;
        return others == 0 ? digits > 0 && digits <= 4 && letters_[a].c != '0' : digits >= 2 && digits <= 4 && isUpper(letters_[a].c);
    };
    for (int i = 0; i < n; ++i) {
        const uint32_t open = letters_[i].c;
        if (open == '[' || open == 0x3010) {
            int j = i + 1, part = j;
            bool cited = true, any = false;
            for (; j < n && j < i + 120; ++j) {
                const uint32_t c = letters_[j].c;
                const bool end = c == ']' || c == 0x3011, dash = c == '-' || c == 0x2013 || c == 0x2014 || c == 0x2212;
                if (end || dash || c == ',' || c == ';' || isBlank(c)) {
                    if (j > part) {
                        cited = cited && number(part, j);
                        any = true;
                    }
                    part = j + 1;
                    if (end || !cited)
                        break;
                }
            }
            if (!any || !cited || j >= n || (letters_[j].c != ']' && letters_[j].c != 0x3011))
                continue;
            int word = 0;  // x[1], a[2, 3]
            for (int k = i - 1; k >= 0 && (isLatin(letters_[k].c) || isDigit(letters_[k].c)); --k)
                word = isDigit(letters_[k].c) && k == i - 1 ? -9 : word + 1;
            int before = i - 1;
            while (before >= 0 && isBlank(letters_[before].c))
                --before;
            if ((word != 0 && word < 3) || (before >= 0 && isOperator(letters_[before].c)))
                continue;
            for (int k = i; k <= j; ++k)
                gone[k] = 1;
            i = j;
        } else if (open == '{') {  // {one,two}@some.where
            int j = i + 1;
            while (j < n && j < i + 200 && letters_[j].c != '}')
                ++j;
            if (j + 1 < n && letters_[j].c == '}' && letters_[j + 1].c == '@') {
                while (j < n && !isBlank(letters_[j].c))
                    ++j;
                for (; i < j; ++i)
                    gone[i] = 1;
                --i;
            }
        } else if (open == '(' || open == 0xFF08) {
            int j = i + 1;
            std::string all;
            for (; j < n && j < i + 500 && letters_[j].c != ')' && letters_[j].c != 0xFF09 && letters_[j].c != '('; ++j)
                appendUtf8(all, letters_[j].c);
            if (j >= n || (letters_[j].c != ')' && letters_[j].c != 0xFF09))
                continue;
            // each of them ends with a year, and has a name
            bool cited = !all.empty();
            for (size_t from = 0; cited && from <= all.size();) {
                size_t to = std::min(all.find(';', from), all.size());
                auto part = trim(all.substr(from, to - from));
                from = to + 1;
                if (part.size() > 1 && ascii::islower((unsigned char)part.back()) && ascii::isdigit((unsigned char)part[part.size() - 2]))
                    part.pop_back();
                const size_t size = part.size();
                cited = size > 6 && size < 140 && std::all_of(part.end() - 4, part.end(), [](unsigned char c) { return ascii::isdigit(c); }) &&
                        (part[size - 4] == '1' || part[size - 4] == '2') && (part[size - 5] == ' ' || part[size - 5] == ',') &&
                        std::any_of(part.begin(), part.end() - 5, [](unsigned char c) { return ascii::isupper(c) || c >= 0x80; }) &&
                        (part.find(',') != std::string::npos || part.find("et al") != std::string::npos);
            }
            if (!cited)
                continue;
            for (int k = i; k <= j; ++k)
                gone[k] = 1;
            i = j;
        }
    }
    std::vector<Letter> kept;
    for (int i = 0; i < n; ++i)
        if (!gone[i])
            kept.push_back(letters_[i]);
        else if (kept.empty() || !isBlank(kept.back().c))
            kept.push_back({' ', -1, letters_[i].row});
    letters_ = std::move(kept);
}

// A small raised number after a word, or a star: a footnote's, or a citation's. Not "m²"
void Teller::dropNoteMarks()
{
    std::vector<Letter> kept;
    for (size_t i = 0; i < letters_.size();) {
        auto mark = [](const Letter& l) { return l.small && l.raised && (isDigit(l.c) || l.c == ',' || l.c == 0x2013 || l.c == '-' || isBlank(l.c)); };
        const bool star = isNoteMark(letters_[i].c) && letters_[i].c != 0xA7;
        if (!star && !(mark(letters_[i]) && isDigit(letters_[i].c))) {
            kept.push_back(letters_[i++]);
            continue;
        }
        size_t end = i + 1;
        while (end < letters_.size() && (mark(letters_[end]) || (letters_[end].raised && isNoteMark(letters_[end].c))))
            ++end;
        int word = 0;
        for (size_t k = kept.size(); k-- > 0 && isLatin(kept[k].c) && !kept[k].small;)
            ++word;
        static const std::set<std::string> units = {"mm", "cm", "km", "kg", "ms", "sec"};
        std::string before;
        for (size_t k = kept.size() - (size_t)word; k < kept.size() && kept[k].c < 0x80; ++k)
            before += (char)kept[k].c;
        const bool after = !kept.empty() && (isPause(kept.back().c) || isClosing(kept.back().c));
        const bool begins = kept.empty() || (isBlank(kept.back().c) && kept.back().at < 0);
        if (star ? (begins || word > 1 || after || letters_[i].small) : begins || after || (word > 1 && !units.count(before))) {
            i = end;
            continue;
        }
        while (i < end)
            kept.push_back(letters_[i++]);
    }
    letters_ = std::move(kept);
}

void Teller::split()
{
    tokens_.clear();
    Token t;
    bool blank = true;
    int row = -1;
    auto done = [&] {
        if (!t.letters.empty())
            tokens_.push_back(std::move(t));
        t = {};
    };
    for (auto& letter : letters_) {
        if (isBlank(letter.c)) {
            done();
            blank = true;
            continue;
        }
        // a letter of Chinese or Japanese is a word of its own; the marks after it are with it
        const bool cjk = isCjk(letter.c);
        const bool mark = !isOpening(letter.c) && (isCjkMark(letter.c) || isPause(letter.c) || isClosing(letter.c));
        if (!t.letters.empty()) {
            const uint32_t last = t.letters.back().c;
            const bool opened = std::all_of(t.letters.begin(), t.letters.end(), [](auto& l) { return isOpening(l.c); });
            if ((cjk && !opened) || (!mark && !cjk && (isCjk(last) || (isCjkMark(last) && !isOpening(last)))))
                done();
        }
        if (t.letters.empty()) {
            t.row = letter.row;
            t.first = letter.row != row;
            const bool beside = !tokens_.empty() && (isCjk(letter.c) || isCjkMark(letter.c) || isCjk(tokens_.back().letters.back().c) || isCjkMark(tokens_.back().letters.back().c));
            t.joined = beside && (!blank || t.first);
            row = letter.row;
        }
        t.letters.push_back(letter);
        blank = false;
    }
    done();
    for (auto& token : tokens_)
        token.kind = kindOf(token);
}

Kind Teller::kindOf(const Token& t) const
{
    int latin = 0, main = 0, digits = 0, small = 0, operators = 0, odd = 0, greek = 0, cjk = 0, others = 0;
    size_t a = 0, b = t.letters.size();
    auto edge = [](uint32_t c) { return !isLetter(c) && !isDigit(c) && !isOperator(c) && !isOdd(c); };
    while (a < b && (edge(t.letters[a].c) || t.letters[a].c == 0x2191 || t.letters[a].c == 0x2193))
        ++a;
    while (b > a && (edge(t.letters[b - 1].c) || t.letters[b - 1].c == 0x2191 || t.letters[b - 1].c == 0x2193))
        --b;
    if (a == b)
        return Kind::Sign;
    int bracket = -1;  // letters before "("
    for (size_t i = a; i < b; ++i) {
        const auto& l = t.letters[i];
        if (isCjk(l.c))
            ++cjk;
        else if (isGreek(l.c))
            ++greek;
        else if (isLetter(l.c)) {
            ++latin;
            main += !l.small;
        } else if (isDigit(l.c))
            ++digits;
        else if (isOdd(l.c))
            ++odd;
        else if (isOperator(l.c))
            ++operators;
        else
            ++others;
        if (l.c == '(' && bracket < 0)
            bracket = latin + greek + digits;
        small += l.small;
    }
    if (cjk)
        return Kind::Word;
    if (bracket > 0 && a < b) {  // exp(x)
        std::string name;
        for (size_t i = a; i < b && t.letters[i].c < 0x80 && ascii::isalpha((int)t.letters[i].c); ++i)
            name += (char)ascii::tolower((int)t.letters[i].c);
        if (functionNames().count(name))
            return Kind::Formula;
    }
    if (greek && latin == 0 && operators + odd == 0 && greek >= 4 && small == 0)
        return Kind::Word;  // (Greek)
    if (greek || operators || odd)
        return (greek == 0 && odd == 0 && latin >= 6 && main >= 6) ? Kind::Word : Kind::Formula;
    if (small)
        return main >= 4 ? Kind::Word : Kind::Formula;
    if (bracket >= 0 && bracket <= 2 && latin <= 4)
        return Kind::Formula;  // f(x)
    if (latin == 0)
        return digits ? Kind::Number : Kind::Sign;
    if (latin == 1 && digits == 0) {
        const uint32_t c = t.letters[a].c;
        // (a list's "B.", and words of one letter)
        if (c == 'a' || c == 'A' || c == 'I' || (tongue_ != Tongue::English && (c == 'y' || c == 'e' || c == 'o' || c >= 0x80)) ||
            (isUpper(c) && t.first && b < t.letters.size() && (t.letters[b].c == '.' || t.letters[b].c == ')')))
            return Kind::Word;
        return Kind::Formula;
    }
    return Kind::Word;
}

int Teller::weight(const Token& t) const
{
    int n = 0, group = 0;  // 1: letters, 2: small, 3: a number
    int letters = 0;
    for (auto& l : t.letters) {
        if (isOdd(l.c)) {
            n += 3;
            group = 0;
        } else if (isOperator(l.c)) {
            ++n;
            group = 0;
        } else if (l.small && (isLetter(l.c) || isDigit(l.c))) {
            n += group != 2;
            group = 2;
        } else if (isDigit(l.c)) {
            n += group != 3;
            group = 3;
        } else if (isGreek(l.c)) {
            ++n;
            group = 0;
        } else if (isLetter(l.c)) {
            letters = group == 1 ? letters + 1 : 1;
            n += letters <= 2 ? 1 : letters == 3 ? -1 : 0;  // ("softmax" is one)
            group = 1;
        } else if (l.c != '.' || group != 3) {
            group = 0;
        }
    }
    return n;
}

// A formula's part in words: "θt" "theta t", "J(q)" "J of q"
std::string Teller::say(const Token& t) const
{
    std::string out;
    int group = 0;
    size_t letters = 0;
    auto space = [&] {
        if (!out.empty() && out.back() != ' ')
            out += ' ';
    };
    for (size_t i = 0; i < t.letters.size(); ++i) {
        const auto& l = t.letters[i];
        if (isGreek(l.c) && !greekName(l.c).empty()) {
            space();
            out += greekName(l.c);
            group = 0;
        } else if (isOperator(l.c)) {
            space();
            if (l.c == 0x2212 && l.small && l.raised && tongue_ == Tongue::English)  // "10⁻⁶"
                out += "to the ";
            out += operatorName(l.c, tongue_);
            group = 0;
        } else if (isLetter(l.c) || isDigit(l.c)) {
            const int now = l.small ? 2 : isDigit(l.c) ? 3 : 1;
            // "x²", "2⁴"
            const bool power = l.small && l.raised && isDigit(l.c) && i > 0 && !t.letters[i - 1].small && tongue_ == Tongue::English;
            if (power && isLetter(t.letters[i - 1].c) && (l.c == '2' || l.c == '3') && (i + 1 == t.letters.size() || !t.letters[i + 1].small)) {
                space();
                out += l.c == '2' ? "squared" : "cubed";
                group = 0;
                continue;
            }
            if (power && isDigit(t.letters[i - 1].c)) {
                out += " to the ";
                group = 2;
            }
            if (now != group) {
                space();
                letters = 0;
                // letters written together are a name when there are three or more of them
                if (now == 1)
                    for (size_t k = i; k < t.letters.size() && isLatin(t.letters[k].c) && !t.letters[k].small; ++k)
                        ++letters;
            } else if (now == 1 && letters < 3) {
                space();
            }
            appendUtf8(out, l.c);
            group = now;
        } else if (l.c == '(' && tongue_ == Tongue::English && i > 0 && (isLatin(t.letters[i - 1].c) || isGreek(t.letters[i - 1].c)) && i + 1 < t.letters.size()) {
            space();
            out += "of ";
            group = 0;
        } else if ((l.c == '.' || l.c == ',' || l.c == '%' || l.c == ':') && !out.empty() && out.back() != ' ') {
            appendUtf8(out, l.c);
            if (group != 3 || l.c == ',')
                group = 0;
        } else {
            space();
            group = 0;
        }
    }
    while (!out.empty() && out.back() == ' ')
        out.pop_back();
    return out;
}

std::string Teller::plain(const Token& t) const
{
    std::string out;
    int main = 0;
    for (auto& l : t.letters)
        main += isLetter(l.c) && !l.small;
    for (auto& l : t.letters) {
        if (l.small && main >= 4 && isDigit(l.c))
            continue;
        if (l.c == '_')
            out += ' ';
        else if (l.c != 0xAD && l.c != 0xFFFD && l.c >= 0x20 && !isBullet(l.c) && !(l.c >= 0xE000 && l.c <= 0xF8FF) && !(l.c >= 0x2190 && l.c <= 0x21FF))
            appendUtf8(out, l.c);
    }
    return trim(out);
}

void Teller::add(const Token& t, std::string words)
{
    SpokenWord w;
    w.text = std::move(words);
    w.joined = t.joined && !out_.empty();
    w.from = w.to = -1;
    // (its letters alone: the brackets and commas about it are not marked)
    for (bool all : {false, true}) {
        for (auto& l : t.letters)
            if (l.at >= 0 && (all || isLetter(l.c) || isDigit(l.c) || isOperator(l.c))) {
                w.from = w.from < 0 ? l.at : std::min(w.from, l.at);
                w.to = std::max(w.to, l.at);
            }
        if (w.from >= 0)
            break;
    }
    out_.push_back(std::move(w));
}

bool endsWithPause(const std::string& s)
{
    static const char* const marks[] = {".", ",", ";", ":", "!", "?", "…", "。", "，", "；", "：", "！", "？", "、"};
    return std::any_of(std::begin(marks), std::end(marks), [&](const std::string& m) { return s.size() >= m.size() && s.compare(s.size() - m.size(), m.size(), m) == 0; });
}

void Teller::close(const std::vector<Letter>& from)
{
    if (out_.empty() || out_.back().ends)
        return;
    uint32_t mark = 0;
    for (auto l = from.rbegin(); l != from.rend() && (isPause(l->c) || isClosing(l->c)); ++l)
        if (isPause(l->c))
            mark = l->c;
    auto& text = out_.back().text;
    if (!mark)
        return;
    if (endsWithPause(text)) {
        const char last = text.back();
        if (!isStop(mark) || (last != ',' && last != ';' && last != ':'))
            return;
        text.pop_back();
    }
    appendUtf8(text, mark);
}

// Whether what is under `a` begins anew: a heading before it or after it, a paragraph, a list's item
bool Teller::newSentence(int ra, int rb) const
{
    auto& a = rows_[ra];
    auto& b = rows_[rb];
    auto* end = lastOf(text_, a);
    auto* start = firstOf(text_, b);
    if (!end || !start)
        return false;
    if (isBullet(start->c))
        return true;
    if (Teller::isBreak(end->c) || end->c == ',' || (isLower(start->c) && std::fabs(a.size - b.size) < 0.15f * a.size))
        return false;
    if (std::fabs(a.size - b.size) > 0.07f * std::max(a.size, b.size) && !a.formula && !b.formula)
        return true;
    if (isLower(start->c))
        return false;
    if (b.formula)
        return false;
    if (a.formula)
        return isUpper(start->c);
    if (isCjk(start->c) && isCjk(end->c) && a.block == b.block)
        return false;
    const float em = std::max(a.size, b.size);
    if (b.y0 >= a.y0 + 0.5f * a.height() && b.x0 < a.x1 && b.x1 > a.x0) {  // in the same column
        if (b.y0 - a.y1 > 0.9f * std::max(a.height(), b.height()))
            return true;
        float right = b.x1;
        for (auto& row : rows_)
            if (row.block == a.block || row.block == b.block)
                right = std::max(right, row.x1);
        return a.x1 < right - 2 * em || (a.block != b.block && b.x0 > a.x0 + 0.8f * em && a.x1 < right - 0.5f * em);
    }
    float right = a.x1;
    for (auto& row : rows_)
        if (row.block == a.block)
            right = std::max(right, row.x1);
    return a.x1 < right - 4 * em;
}

void Teller::ends()
{
    static const std::set<std::string> shortened = {
        "e.g", "i.e", "al", "fig", "figs", "eq", "eqs", "eqn", "sec", "secs", "ref", "refs", "tab", "no", "nos", "vs", "cf", "approx", "resp", "dr", "mr", "mrs",
        "ms", "prof", "st", "vol", "pp", "ch", "app", "viz", "ca", "def", "thm", "lem", "prop", "cor", "alg", "jr", "ed", "eds", "chap", "appx", "w.r.t", "et"};
    for (size_t i = 0; i < out_.size(); ++i) {
        auto& w = out_[i];
        // (a list's "1." goes with what it is before, a heading's "II." as well)
        const bool label = (i == 0 || out_[i - 1].ends) && i + 1 < out_.size() && w.text.size() <= 5 && w.text.back() == '.' &&
                           (std::all_of(w.text.begin(), w.text.end() - 1, [](unsigned char c) { return ascii::isdigit(c) || c == '.'; }) ||
                            w.text.find_first_not_of("IVX") == w.text.size() - 1 || w.text.size() == 2);
        if (label)
            w.ends = false;
        if (w.ends || label)
            continue;
        std::string core = w.text;
        static const char* const closing[] = {")", "]", "\"", "'", "”", "’", "»", "」", "』", "）", "】"};
        for (bool again = true; again;) {
            again = false;
            for (std::string c : closing)
                if (core.size() > c.size() && core.compare(core.size() - c.size(), c.size(), c) == 0) {
                    core.resize(core.size() - c.size());
                    again = true;
                }
        }
        auto has = [&](const std::string& m) { return core.size() >= m.size() && core.compare(core.size() - m.size(), m.size(), m) == 0; };
        if (has("。") || has("！") || has("？")) {
            w.ends = true;
            continue;
        }
        if (!has(".") && !has("!") && !has("?"))
            continue;
        if (i + 1 < out_.size()) {
            auto& next = out_[i + 1].text;
            size_t k = 0;
            while (k < next.size() && !ascii::isalnum((unsigned char)next[k]) && (unsigned char)next[k] < 0x80)
                ++k;
            if (k < next.size() && ascii::islower((unsigned char)next[k]))
                continue;
        }
        if (has(".")) {
            core.pop_back();
            const size_t from = core.find_last_of("([\"'");
            if (from != std::string::npos)
                core = core.substr(from + 1);
            if (shortened.count(lowered(core)) || (i + 1 < out_.size() && !core.empty() && ascii::isupper((unsigned char)core.back()) &&
                 (core.size() == 1 || core[core.size() - 2] == '.' || core[core.size() - 2] == '-')))
                continue;
        }
        w.ends = true;
    }
}

std::vector<SpokenWord> Teller::tell(const std::vector<int>& rows, bool* broken)
{
    out_.clear();
    if (broken)
        *broken = false;
    if (rows.empty())
        return {};
    collect(rows);
    dropCitations();
    dropNoteMarks();
    split();
    known_.clear();
    for (auto& t : tokens_)
        if (t.kind == Kind::Word && !t.letters.empty() && !isBreak(t.letters.back().c)) {
            std::string part;
            for (auto& l : t.letters)
                if (isLetter(l.c)) {
                    appendUtf8(part, l.c);
                } else {
                    known_.insert(lowered(part));
                    part.clear();
                }
            known_.insert(lowered(part));
        }

    // which rows begin a sentence whatever the one before them ends with
    std::set<int> fresh;
    for (size_t i = 1; i < rows.size(); ++i)
        if (newSentence(rows[i - 1], rows[i]))
            fresh.insert(rows[i]);
    auto order = [&](int row) { return std::find(rows.begin(), rows.end(), row) - rows.begin(); };
    int lastRow = rows.front();
    auto arrive = [&](int row) {
        if (row == lastRow)
            return;
        for (auto k = order(lastRow) + 1; k <= order(row); ++k)
            if (fresh.count(rows[(size_t)k]) && !out_.empty())
                out_.back().ends = true;
        lastRow = row;
    };
    auto isMath = [&](const Token& t) { return t.kind == Kind::Formula || (t.kind == Kind::Number && rows_[t.row].formula) || (rows_[t.row].formula); };
    auto hasOperator = [](const Token& t) { return std::any_of(t.letters.begin(), t.letters.end(), [](auto& l) { return isOperator(l.c); }); };
    auto isSingle = [](const Token& t) { return std::count_if(t.letters.begin(), t.letters.end(), [](auto& l) { return isLetter(l.c); }) <= 1; };

    for (size_t i = 0; i < tokens_.size(); ++i) {
        // a formula, with the numbers and single letters in it
        size_t from = i, to = i;
        auto& t = tokens_[i];
        const bool starts = isMath(t) || ((t.kind == Kind::Number || isSingle(t)) && i + 1 < tokens_.size() && isMath(tokens_[i + 1]) && hasOperator(tokens_[i + 1]) && !isCjk(t.letters[0].c));
        if (starts) {
            for (to = i + 1; to < tokens_.size(); ++to) {
                auto& next = tokens_[to];
                if (fresh.count(next.row) && next.first && !rows_[next.row].formula)
                    break;
                if (isMath(next))
                    continue;
                const bool more = to + 1 < tokens_.size() && isMath(tokens_[to + 1]);
                if (next.kind == Kind::Sign && more)
                    continue;
                if (next.kind == Kind::Number && (more || hasOperator(tokens_[to - 1])))
                    continue;
                if (next.kind == Kind::Word && isSingle(next) && !isCjk(next.letters[0].c) && (hasOperator(tokens_[to - 1]) || (more && hasOperator(tokens_[to + 1]))))
                    continue;
                if (next.kind == Kind::Word && more && functionNames().count(lowered(plain(next))) && !next.letters.empty() && plain(next).size() > 2 && plain(next) != "and" && plain(next) != "for" &&
                    plain(next) != "with" && plain(next) != "where")
                    continue;
                break;
            }
            int sum = 0, operands = 0;
            for (size_t k = from; k < to; ++k) {
                sum += weight(tokens_[k]);
                for (auto& l : tokens_[k].letters)
                    operands += isLetter(l.c) || isDigit(l.c);
            }
            arrive(tokens_[from].row);
            // an equation's number at the end of its line is none of it
            size_t end = to;
            auto numbered = [&](const Token& n) {
                return n.letters.size() >= 3 && n.letters.front().c == '(' && n.letters.back().c == ')' &&
                       std::all_of(n.letters.begin() + 1, n.letters.end() - 1, [](auto& l) { return isDigit(l.c) || l.c == '.' || isLatin(l.c); });
            };
            if (rows_[tokens_[from].row].formula && end > from + 1 && numbered(tokens_[end - 1])) {
                sum -= weight(tokens_[end - 1]);
                --end;
            }
            if (sum <= kLongest && (operands > 0 || to == from + 1)) {
                for (size_t k = from; k < end; ++k) {
                    arrive(tokens_[k].row);
                    if (auto words = say(tokens_[k]); !words.empty() && words.find_first_not_of(".,:% ") != std::string::npos)
                        add(tokens_[k], words);
                    close(tokens_[k].letters);
                }
            } else {
                close(tokens_[end - 1].letters);
            }
            arrive(tokens_[to - 1].row);
            i = to - 1;
            continue;
        }
        arrive(t.row);
        if (t.kind == Kind::Sign && t.letters.size() == 1 && t.letters[0].c == '&' && !out_.empty()) {
            add(t, tongue_ == Tongue::Chinese ? "和" : tongue_ == Tongue::English ? "and" : "&");
            continue;
        }
        if (t.kind == Kind::Sign) {
            // the comma after a citation is the word's before it
            close(t.letters);
            continue;
        }
        auto words = plain(t);
        if (words.find("://") != std::string::npos || words.find("www.") != std::string::npos || words.find('@') != std::string::npos ||
            words.size() > 160 || (words.size() > 24 && words.find('/') != std::string::npos && words.find('.') != std::string::npos)) {
            close(t.letters);  // an address
            continue;
        }
        if (words.empty())
            continue;
        // broken at the end of the line before
        if (!out_.empty() && t.first && i > 0 && tokens_[i - 1].letters.size() > 1 && isBreak(tokens_[i - 1].letters.back().c) && isLetter(t.letters[0].c) &&
            tokens_[i - 1].kind == Kind::Word && !out_.back().ends && tokens_[i - 1].row != t.row) {
            auto& before = out_.back();
            const auto joined = joinBroken(before.text, words);
            const auto first = lowered(before.text.substr(0, before.text.find_last_not_of("-\xAD\xC2\x90\x80\xE2") + 1));
            std::string core;
            for (unsigned char c : words) {
                if (!ascii::isalpha(c) && c < 0x80)
                    break;
                core += (char)c;
            }
            const bool compound = !isLower(t.letters[0].c) || (!known_.count(lowered(first + core)) && first.size() > 2 && core.size() > 2 && known_.count(first) && known_.count(lowered(core)));
            before.text = compound ? first.size() == before.text.size() ? before.text + "-" + words : before.text.substr(0, first.size()) + "-" + words : joined;
            for (auto& l : t.letters)
                if (l.at >= 0 && (isLetter(l.c) || isDigit(l.c)))
                    before.to = std::max(before.to, l.at);
            continue;
        }
        add(t, words);
    }
    ends();
    // a sentence too long to be one (a list, a table read as text) in parts
    int count = 0, comma = -1;
    for (size_t i = 0; i < out_.size(); ++i) {
        ++count;
        if (endsWithPause(out_[i].text) && count > 30)
            comma = (int)i;
        const int most = isCjk(text_.chars[std::max(0, out_[i].from)].c) ? 160 : 80;
        if (out_[i].ends) {
            count = 0;
            comma = -1;
        } else if (count >= most) {
            const size_t at = comma >= 0 ? (size_t)comma : i;
            out_[at].ends = true;
            count = (int)(i - at);
            comma = -1;
        }
    }
    for (auto& w : out_)
        w.boxes = text_.rectsOf(w.from, w.to);
    if (broken && !tokens_.empty() && !out_.empty()) {
        auto& last = tokens_.back().letters;
        *broken = last.size() > 1 && isBreak(last.back().c) && isLetter(last[last.size() - 2].c) && !out_.back().ends;
    }
    return std::move(out_);
}

Tongue tongueOf(const PageText& text)
{
    int latin = 0, han = 0, kana = 0, common = 0;
    std::string word;
    static const std::set<std::string> english = {"the", "of", "and", "is", "to", "in", "that", "for", "with", "we", "are", "this"};
    for (auto& ch : text.chars) {
        latin += isLatin(ch.c);
        kana += isKana(ch.c);
        han += isCjk(ch.c) && !isKana(ch.c);
        if (ch.c < 0x80 && ascii::isalpha((int)ch.c)) {
            word += (char)ascii::tolower((int)ch.c);
        } else {
            common += (int)english.count(word);
            word.clear();
        }
    }
    if (han * 3 > latin && kana * 20 < han)
        return Tongue::Chinese;
    return common * 60 > latin / 5 || common >= 12 ? Tongue::English : Tongue::Other;
}

} // namespace

std::string joinBroken(const std::string& hyphened, const std::string& rest)
{
    std::string first = hyphened;
    for (std::string hyphen : {"-", "\xC2\xAD", "\xE2\x80\x90"})
        if (first.size() > hyphen.size() && first.compare(first.size() - hyphen.size(), hyphen.size(), hyphen) == 0) {
            first.resize(first.size() - hyphen.size());
            // a compound of more parts: "peg-in-" "hole"
            return first.find('-') != std::string::npos && hyphen != "\xC2\xAD" ? first + "-" + rest : first + rest;
        }
    return first + rest;
}

SpokenPage spokenPage(Document& doc, int page)
{
    SpokenPage out;
    if (page < 0 || page >= doc.pageCount())
        return out;
    const auto left = besideText(doc, page);
    const PageText& text = doc.text(page);
    const auto rows = rowsOf(text, left);
    if (rows.empty())
        return out;

    // The sizes the page is written in: a fifth of what is in sentences, or more
    std::map<int, int> sizes;
    int all = 0;
    for (bool sentences : {true, false}) {
        for (auto& row : rows)
            if (row.sentence() || !sentences) {
                sizes[(int)std::lround(row.size * 2)] += row.words;
                all += row.words;
            }
        if (all > 0)
            break;
    }
    float body = 0;
    int most = 0;
    for (auto& [size, n] : sizes)
        if (n >= most) {
            most = n;
            body = size / 2.f;
        }
    auto isBody = [&](float size) {
        if (size > 0.93f * body)
            return true;
        for (auto& [s, n] : sizes)
            if (n * 5 >= all && std::fabs(size - s / 2.f) < 0.05f * size)
                return true;
        return false;
    };

    // The blocks: the page's own text, what stands beside it, and what is not read at all
    std::vector<int> main;
    std::vector<std::pair<size_t, std::vector<int>>> asides;  // after so many of main's rows
    for (size_t i = 0; i < rows.size();) {
        size_t end = i + 1;
        while (end < rows.size() && rows[end].block == rows[i].block)
            ++end;
        int sentences = 0, words = 0, others = 0, cells = 0, steps = 0;
        bool formula = true;
        float size = 0;
        for (size_t k = i; k < end; ++k) {
            auto& row = rows[k];
            sentences += row.sentence();
            words += row.words;
            others += row.others;
            cells += row.cells;
            steps += isStep(text, row);
            formula = formula && (row.formula || row.words == 0);
            size = std::max(size, row.size);
        }
        const int count = int(end - i);
        std::vector<int> these;
        for (size_t k = i; k < end; ++k)
            these.push_back((int)k);
        auto* last = lastOf(text, rows[end - 1]);
        const bool closed = last && (isStop(last->c) || (isClosing(last->c) && words > 6));
        const bool mainSize = isBody(size);
        // (a caption, a footnote, that goes on in a block of its own)
        const bool goesOn = !asides.empty() && asides.back().first == main.size() && std::fabs(rows[(size_t)asides.back().second.back()].size - size) < 0.3f &&
                            rows[i].y0 - rows[(size_t)asides.back().second.back()].y1 < size && rows[i].y0 > rows[(size_t)asides.back().second.back()].y0;
        enum { Main, Aside, Skip } what = Skip;
        if (steps > 0 && (steps * 3 >= count || sentences == 0))
            what = Skip;
        else if (isCaption(text, rows[i]) && (sentences || words >= 1))
            what = Aside;
        else if (formula)
            what = (mainSize && (words > 0 || std::any_of(rows.begin() + (long)i, rows.begin() + (long)end, [](auto& r) { return r.formula; }))) ||
                           (!main.empty() && rows[(size_t)main.back()].formula && std::fabs(rows[i].y0 - rows[(size_t)main.back()].y0) < 3 * body)
                       ? Main
                       : Skip;
        else if (mainSize)
            what = sentences || (cells * 2 < count * 3 && words >= others) ? Main : Skip;
        else if (isNote(text, rows[i]) && words >= 2)
            what = Aside;
        else if (sentences ? count >= 3 || closed || goesOn : (closed && words >= 3) || (goesOn && words > others))
            what = Aside;
        if (what == Main && goesOn && size < 0.97f * body && isCaption(text, rows[(size_t)asides.back().second.front()]))
            what = Aside;
        if (what == Main)
            main.insert(main.end(), these.begin(), these.end());
        else if (what == Aside && goesOn && !isCaption(text, rows[i]) && !isNote(text, rows[i]))
            asides.back().second.insert(asides.back().second.end(), these.begin(), these.end());
        else if (what == Aside)
            asides.push_back({main.size(), these});
        i = end;
    }

    Teller teller(text, rows, tongueOf(text));
    std::vector<int> begins;  // the first char of main's rows: where in the words an aside belongs
    out.words = teller.tell(main, &out.broken);
    out.first = 0;
    out.last = (int)out.words.size() - 1;
    if (!main.empty() && !out.words.empty()) {
        auto& firstRow = rows[(size_t)main.front()];
        auto* start = firstOf(text, firstRow);
        const bool heading = firstRow.size > 1.07f * body;
        out.fromBefore = start && !heading && !isBullet(start->c);
        // open: no stop at its end, and its line is as long as the others
        auto& lastRow = rows[(size_t)main.back()];
        float right = lastRow.x1;
        for (int r : main)
            if (rows[(size_t)r].block == lastRow.block)
                right = std::max(right, rows[(size_t)r].x1);
        const bool written = lastRow.formula || std::any_of(main.begin(), main.end(), [&](int r) { return rows[(size_t)r].block == lastRow.block && rows[(size_t)r].sentence(); });
        out.goesOn = !out.words.back().ends && lastRow.size < 1.07f * body && written && (out.broken || lastRow.formula || lastRow.x1 > right - 4 * lastRow.size);
    }
    if (!out.words.empty() && !out.goesOn)
        out.words.back().ends = true;

    // Captions and footnotes go where a sentence ends
    int moved = 0;
    for (auto& [after, these] : asides) {
        bool cut = false;
        auto words = teller.tell(these, &cut);
        if (words.empty())
            continue;
        words.back().ends = true;
        size_t at = out.words.size();
        if (after < main.size()) {
            auto& row = rows[(size_t)main[after]];
            const int char0 = text.lines[(size_t)row.lines.front()].first;
            at = 0;
            while (at < out.words.size() && !(out.words[at].from >= char0 && at >= (size_t)moved))
                ++at;
        }
        const bool open = at == 0 ? out.fromBefore && !main.empty() && firstOf(text, rows[(size_t)main.front()]) && isLower(firstOf(text, rows[(size_t)main.front()])->c)
                                  : !out.words[at - 1].ends;
        if (open) {
            size_t next = at;
            while (next < out.words.size() && !out.words[next].ends)
                ++next;
            if (next < out.words.size()) {
                at = next + 1;
            } else {  // (none after it on this page)
                while (at > 0 && !out.words[at - 1].ends)
                    --at;
            }
        }
        const int n = (int)words.size();
        out.words.insert(out.words.begin() + (long)at, std::make_move_iterator(words.begin()), std::make_move_iterator(words.end()));
        moved = (int)at + n;
        if ((int)at <= out.first)
            out.first += n;
        if ((int)at <= out.last)
            out.last += n;
    }
    return out;
}

} // namespace on::pdf
