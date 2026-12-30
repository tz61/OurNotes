#include "core/formula_tag.h"

#include <algorithm>

#include "core/ascii.h"
#include "core/util.h"

namespace on {

namespace {

bool isSpace(char c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r'; }

// After the } that closes the { at `at`; npos: none does
size_t afterGroup(std::string_view tex, size_t at)
{
    int open = 0;
    for (size_t i = at; i < tex.size(); ++i) {
        if (tex[i] == '\\')
            ++i;
        else if (tex[i] == '{')
            ++open;
        else if (tex[i] == '}' && --open == 0)
            return i + 1;
    }
    return std::string_view::npos;
}

constexpr std::string_view kName = "\\vphantom{";

// Taken out, what was beside it is still apart ("a \tag{1} b", "\alpha\tag{1}b")
void join(std::string& out, std::string_view rest)
{
    const bool room = !out.empty() && isSpace(out.back());
    while (!rest.empty() && isSpace(rest.front()) && room)
        rest.remove_prefix(1);
    if (!room && !out.empty() && !rest.empty() && ascii::isalpha((unsigned char)out.back()) && ascii::isalpha((unsigned char)rest.front()))
        out += ' ';
    out += rest;
}

} // namespace

FormulaTag readFormulaTag(std::string_view latex)
{
    FormulaTag tag;
    if (latex.find("\\tag") == std::string_view::npos) {
        tag.body = std::string(latex);
        return tag;
    }
    size_t kept = 0;  // what is before it is in the body
    for (size_t i = 0; i < latex.size();) {
        if (latex[i] != '\\') {
            ++i;
            continue;
        }
        size_t end = i + 1;
        while (end < latex.size() && ascii::isalpha((unsigned char)latex[end]))
            ++end;
        if (latex.substr(i, end - i) != "\\tag") {
            i = std::max(end, i + 2);  // (\\ and \{ are two characters)
            continue;
        }
        bool bare = false;
        for (; end < latex.size() && (isSpace(latex[end]) || (latex[end] == '*' && !bare)); ++end)
            bare = bare || latex[end] == '*';
        const size_t after = end < latex.size() && latex[end] == '{' ? afterGroup(latex, end) : std::string_view::npos;
        if (after == std::string_view::npos) {  // (still being typed)
            i = end;
            continue;
        }
        auto number = trim(std::string(latex.substr(end + 1, after - end - 2)));
        tag.tagged = true;
        tag.bare = bare;
        tag.name.clear();
        if (const auto at = number.rfind(kName); at != std::string::npos && number.back() == '}') {
            const auto name = number.substr(at + kName.size(), number.size() - at - kName.size() - 1);
            if (!name.empty() && std::all_of(name.begin(), name.end(), [](char c) { return ascii::isalnum((unsigned char)c) || c == '-'; })) {
                tag.name = name;
                number = trim(number.substr(0, at));
            }
        }
        tag.counted = number.empty();
        if (number.size() >= 2 && number.compare(number.size() - 2, 2, "{}") == 0) {
            auto digits = trim(number.substr(0, number.size() - 2));
            tag.counted = std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; });
            if (tag.counted)
                number = digits;
        }
        tag.number = number;
        join(tag.body, latex.substr(kept, i - kept));
        kept = i = after;
    }
    join(tag.body, latex.substr(kept));
    if (tag.tagged)
        tag.body = trim(tag.body);
    return tag;
}

std::string withFormulaTag(const FormulaTag& tag)
{
    if (!tag.tagged)
        return tag.body;
    return tag.body + (tag.body.empty() ? "" : " ") + (tag.bare ? "\\tag*{" : "\\tag{") + tag.number + (tag.counted && !tag.number.empty() ? "{}" : "") +
           (tag.name.empty() ? "" : std::string(kName) + tag.name + "}") + "}";
}

std::string withCountedTag(std::string_view latex, int number)
{
    auto tag = readFormulaTag(latex);
    if (!tag.counted)
        tag.bare = false;
    tag.tagged = tag.counted = true;
    tag.number = std::to_string(number);
    tag.body = trim(tag.body);
    return withFormulaTag(tag);
}

std::string withoutFormulaTag(std::string_view latex) { return readFormulaTag(latex).body; }

std::string shownFormulaNumber(const FormulaTag& tag)
{
    if (!tag.tagged || tag.number.empty())
        return {};
    return tag.bare ? tag.number : "(" + tag.number + ")";
}

std::string referenceWords(std::string_view said, const std::string& number)
{
    std::string out;
    while (!said.empty()) {
        const auto close = said.find(')'), open = close == std::string_view::npos ? close : said.rfind('(', close);
        if (open == std::string_view::npos)
            return out + std::string(said);
        out += std::string(said.substr(0, open)) + number;
        said.remove_prefix(close + 1);
    }
    return out;
}

std::string newFormulaName()
{
    // (letters and digits no higher or lower than a bracket: they make its line no higher)
    static const std::string signs = "acemnorsuvwxz0123456789";
    std::string out;
    for (const auto& key = newKey() + newKey(); out.size() < 5;)
        out += signs[((unsigned char)key[2 * out.size()] * 31 + (unsigned char)key[2 * out.size() + 1]) % signs.size()];
    return out;
}

} // namespace on
