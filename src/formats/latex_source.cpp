#include "formats/latex_source.h"

#include <algorithm>
#include <chrono>
#include <functional>
#include <mutex>
#include <optional>
#include <regex>
#include <set>
#include <thread>

#include "core/ascii.h"
#include "core/hash.h"
#include "core/json.h"
#include "formats/metadata.h"
#include "pdf/packed_text.h"

namespace on::formats {

namespace {

constexpr size_t kMostText = 24u << 20;  // of one paper's files
constexpr size_t kMostWhole = 12u << 20;  // of it as one file
constexpr auto npos = std::string::npos;

bool isLetter(char c) { return ascii::isalpha((unsigned char)c) || c == '@'; }

// Is what stands at `at` escaped by a backslash before it?
bool isEscaped(const std::string& s, size_t at)
{
    size_t n = 0;
    while (at > n && s[at - 1 - n] == '\\')
        ++n;
    return n % 2 == 1;
}

// The command that begins at `at` (a backslash): "\\section"; "\\{" for others
std::string commandAt(const std::string& s, size_t at)
{
    size_t i = at + 1;
    while (i < s.size() && isLetter(s[i]))
        ++i;
    return s.substr(at, std::max(i, std::min(at + 2, s.size())) - at);
}

size_t pastBlanks(const std::string& s, size_t i)
{
    while (i < s.size() && ascii::isspace((unsigned char)s[i]))
        ++i;
    return i;
}

// After the group that opens at `at` ("{" or "["); npos when it is not closed
size_t pastGroup(const std::string& s, size_t at)
{
    const char open = s[at], close = open == '{' ? '}' : ']';
    int depth = 0, braces = 0;
    for (size_t i = at; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '\\') {
            ++i;
            continue;
        }
        if (open == '[') {  // (a "]" within braces is not its end)
            braces += c == '{' ? 1 : c == '}' ? -1 : 0;
            if (braces < 0)
                return npos;
            if (braces > 0)
                continue;
        }
        if (c == open)
            ++depth;
        else if (c == close && --depth == 0)
            return i + 1;
    }
    return npos;
}

// What is in the next group from `i` on, past blanks and a "*"; `i` goes after it. Nothing: none there
std::optional<std::string> argument(const std::string& s, size_t& i, char open = '{')
{
    auto at = pastBlanks(s, i);
    if (at >= s.size() || s[at] != open)
        return std::nullopt;
    auto end = pastGroup(s, at);
    if (end == npos)
        return std::nullopt;
    i = end;
    return s.substr(at + 1, end - at - 2);
}

// --- one file of many ----------------------------------------------------------------------------

std::string withoutComments(const std::string& s)
{
    static const std::set<std::string> asWritten = {"verbatim", "verbatim*", "lstlisting", "Verbatim", "minted"};
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\r')
            continue;
        if (s[i] == '\\') {
            if (s.compare(i, 7, "\\begin{") == 0) {
                auto end = s.find('}', i);
                auto name = end == npos ? std::string() : s.substr(i + 7, end - i - 7);
                if (asWritten.count(name)) {
                    auto close = s.find("\\end{" + name + "}", end);
                    close = close == npos ? s.size() : close;
                    out += s.substr(i, close - i);
                    i = close - 1;
                    continue;
                }
                if (name == "comment") {
                    auto close = s.find("\\end{comment}", end);
                    i = close == npos ? s.size() : close + 12;
                    continue;
                }
            }
            if (s.compare(i, 5, "\\verb") == 0 && i + 6 < s.size() && !isLetter(s[i + 5])) {
                auto close = s.find(s[i + 5] == '*' ? s[i + 6] : s[i + 5], i + (s[i + 5] == '*' ? 7 : 6));
                if (close != npos && close - i < 300) {
                    out += s.substr(i, close + 1 - i);
                    i = close;
                    continue;
                }
            }
            out += s[i];
            if (i + 1 < s.size())
                out += s[++i];
            continue;
        }
        if (s[i] != '%') {
            out += s[i];
            continue;
        }
        const auto end = s.find('\n', i);
        const auto line = out.rfind('\n');
        const bool whole = trim(line == npos ? out : out.substr(line + 1)).empty();
        if (end == npos)
            break;
        i = end;
        if (whole)  // (nothing else on that line: no line)
            out.resize(line == npos ? 0 : line + 1);
        else  // (the line goes on in the next one)
            while (i + 1 < s.size() && (s[i + 1] == ' ' || s[i + 1] == '\t'))
                ++i;
    }
    return out;
}

// \iffalse ... \fi, with the \if... \fi in it
std::string withoutIffalse(std::string s)
{
    for (size_t at = 0; (at = s.find("\\iffalse", at)) != npos;) {
        int depth = 1;
        size_t i = at + 8, end = npos, otherwise = npos;
        while (i < s.size() && end == npos) {
            if (s[i] != '\\') {
                ++i;
                continue;
            }
            auto c = commandAt(s, i);
            if (startsWith(c, "\\if") && c != "\\iff")
                ++depth;
            else if (c == "\\else" && depth == 1)
                otherwise = i + c.size();
            else if (c == "\\fi" && --depth == 0)
                end = i;
            i += c.size();
        }
        if (end == npos)
            break;
        s.replace(at, end + 3 - at, otherwise == npos ? std::string() : s.substr(otherwise, end - otherwise));
    }
    return s;
}

const std::string* fileCalled(const std::map<std::string, std::string>& files, std::string name, const std::string& folder)
{
    name = trim(name);
    while (startsWith(name, "./"))
        name.erase(0, 2);
    for (auto& tried : {name, name + ".tex", folder + name, folder + name + ".tex"})
        if (auto it = files.find(tried); it != files.end())
            return &it->second;
    return nullptr;
}

std::string folderOf(const std::string& name)
{
    auto slash = name.rfind('/');
    return slash == npos ? std::string() : name.substr(0, slash + 1);
}

// \input, \include, \subfile and \import, written out. (Files without their comments.)
void writeOut(const std::map<std::string, std::string>& files, const std::string& text, const std::string& folder, int depth, std::string& out)
{
    static const std::set<std::string> names = {"\\input", "\\include", "\\subfile", "\\subfileinclude", "\\import", "\\subimport", "\\@input"};
    size_t last = 0;
    for (size_t i = 0; (i = text.find('\\', i)) != npos;) {
        auto c = commandAt(text, i);
        size_t after = i + c.size();
        if (!names.count(c)) {
            i = after;
            continue;
        }
        std::string dir = folder;
        std::optional<std::string> name = argument(text, after);
        if (c == "\\import" || c == "\\subimport") {
            if (name) {
                dir = *name + (name->empty() || name->back() == '/' ? "" : "/");
                name = argument(text, after);
            }
        } else if (!name && c == "\\input") {  // (\input file)
            auto from = pastBlanks(text, after);
            auto to = from;
            while (to < text.size() && !ascii::isspace((unsigned char)text[to]) && text[to] != '\\' && text[to] != '}')
                ++to;
            name = text.substr(from, to - from);
            after = to;
        }
        auto* file = name && depth < 12 && out.size() < kMostWhole ? fileCalled(files, *name, dir) : nullptr;
        if (file) {
            out += text.substr(last, i - last);
            auto inside = *file;
            if (auto begin = inside.find("\\begin{document}"); c != "\\input" && begin != npos) {  // (a subfile is a document too)
                auto end = inside.find("\\end{document}", begin);
                inside = inside.substr(begin + 16, end == npos ? npos : end - begin - 16);
            }
            writeOut(files, inside, folderOf(startsWith(trim(*name), "./") ? trim(*name).substr(2) : dir == folder ? trim(*name) : dir + trim(*name)), depth + 1, out);
            out += "\n";
            last = after;
        }
        i = after;
    }
    out += text.substr(last);
}

// --- its own commands ----------------------------------------------------------------------------

void collectMacros(const std::string& s, std::map<std::string, std::string>& macros)
{
    static const std::set<std::string> names = {"\\newcommand", "\\renewcommand", "\\providecommand", "\\DeclareMathOperator", "\\def", "\\gdef", "\\edef",
                                                "\\let", "\\DeclarePairedDelimiter", "\\DeclareRobustCommand", "\\newcommandx", "\\DeclarePairedDelimiterX",
                                                "\\NewDocumentCommand", "\\RenewDocumentCommand"};
    for (size_t i = 0; (i = s.find('\\', i)) != npos;) {
        const auto c = commandAt(s, i);
        const size_t from = i;
        i += std::max<size_t>(c.size(), 1);
        if (!names.count(c))
            continue;
        size_t at = i;
        if (at < s.size() && s[at] == '*')
            ++at;
        at = pastBlanks(s, at);
        std::string name;
        if (at < s.size() && s[at] == '{') {
            if (auto a = argument(s, at))
                name = trim(*a);
        } else if (at < s.size() && s[at] == '\\') {
            name = commandAt(s, at);
            at += name.size();
        }
        if (name.size() < 2 || name[0] != '\\')
            continue;
        if (c == "\\let") {
            at = pastBlanks(s, at);
            if (at < s.size() && s[at] == '=')
                at = pastBlanks(s, at + 1);
            if (at >= s.size() || s[at] != '\\')
                continue;
            at += commandAt(s, at).size();
        } else if (c == "\\def" || c == "\\gdef" || c == "\\edef") {
            auto open = s.find('{', at);
            if (open == npos || open - at > 60 || (at = pastGroup(s, open)) == npos)
                continue;
        } else {
            while (argument(s, at, '['))
                ;
            const bool pairs = startsWith(c, "\\DeclarePaired");
            const bool two = pairs || c == "\\NewDocumentCommand" || c == "\\RenewDocumentCommand";
            if (!argument(s, at))
                continue;
            if (two && !argument(s, at) && !pairs)
                continue;
            if (c == "\\DeclarePairedDelimiterX")
                argument(s, at);
        }
        if (at == npos || at - from > 4000)
            continue;
        auto text = s.substr(from, at - from);
        if (c == "\\providecommand" && macros.count(name))
            continue;
        macros[name] = text;  // (the last one is the one that holds)
        i = at;
    }
}

std::set<std::string> commandsIn(const std::string& s)
{
    std::set<std::string> out;
    for (size_t i = 0; (i = s.find('\\', i)) != npos;) {
        auto c = commandAt(s, i);
        i += std::max<size_t>(c.size(), 1);
        if (c.size() > 1)
            out.insert(c);
    }
    return out;
}

// --- what is left out ----------------------------------------------------------------------------

// Environments taken out, `instead` in their place
void withoutEnvironment(std::string& s, const std::string& name, const std::string& instead)
{
    const auto open = "\\begin{" + name + "}", close = "\\end{" + name + "}";
    for (size_t at = 0; (at = s.find(open, at)) != npos;) {
        size_t end = at + open.size();
        for (int depth = 1; depth > 0;) {
            auto next = s.find(close, end), inner = s.find(open, end);
            if (next == npos) {
                end = npos;
                break;
            }
            if (inner < next) {
                ++depth;
                end = inner + open.size();
            } else {
                --depth;
                end = next + close.size();
            }
        }
        if (end == npos)
            break;
        s.replace(at, end - at, instead);
        at += instead.size();
    }
}

// \caption{...} (its first of [...] too), \label{...}: from a figure
std::string captionsOf(const std::string& s)
{
    std::string out;
    for (size_t i = 0; (i = s.find('\\', i)) != npos;) {
        auto c = commandAt(s, i);
        size_t at = i + c.size();
        if (c == "\\caption" || c == "\\label" || c == "\\subcaption" || c == "\\captionof" || c == "\\subfloat" || c == "\\subfigure") {
            if (at < s.size() && s[at] == '*')
                ++at;
            auto option = argument(s, at, '[');
            if (c == "\\subfloat" || c == "\\subfigure") {  // (its caption is the option)
                if (option && !trim(*option).empty())
                    out += "\\subcaption{" + *option + "}\n";
                i = at;
                continue;
            }
            if (c == "\\captionof")
                argument(s, at);
            if (auto a = argument(s, at)) {
                out += c + "{" + trim(*a) + "}\n";
                i = at;
                continue;
            }
        }
        i += std::max<size_t>(c.size(), 1);
    }
    return out;
}

void figuresAsCaptions(std::string& s)
{
    for (const char* name : {"figure*", "figure", "wrapfigure", "SCfigure", "teaserfigure", "floatingfigure"}) {
        const auto open = "\\begin{" + std::string(name) + "}", close = "\\end{" + std::string(name) + "}";
        for (size_t at = 0; (at = s.find(open, at)) != npos;) {
            auto end = s.find(close, at);
            if (end == npos)
                break;
            auto inside = s.substr(at + open.size(), end - at - open.size());
            std::string kept = "\\begin{figure}\n" + captionsOf(inside) + "\\end{figure}";
            if (inside.find("\\begin{tabular") != npos || inside.find("\\begin{algorithm") != npos)  // (a table called a figure)
                kept = open + inside + close;
            s.replace(at, end + close.size() - at, kept);
            at += kept.size();
        }
    }
}

// Commands about the page only: taken out with their arguments
void withoutLayout(std::string& s)
{
    static const std::map<std::string, int> names = {
        {"\\vspace", 1}, {"\\hspace", 1}, {"\\clearpage", 0}, {"\\newpage", 0}, {"\\cleardoublepage", 0}, {"\\FloatBarrier", 0}, {"\\noindent", 0},
        {"\\centering", 0}, {"\\vskip", 0}, {"\\vfill", 0}, {"\\hfill", 0}, {"\\smallskip", 0}, {"\\medskip", 0}, {"\\bigskip", 0}, {"\\setlength", 2},
        {"\\addtolength", 2}, {"\\captionsetup", 1}, {"\\bibliographystyle", 1}, {"\\bibliography", 1}, {"\\printbibliography", 0}, {"\\pagestyle", 1},
        {"\\thispagestyle", 1}, {"\\maketitle", 0}, {"\\tableofcontents", 0}, {"\\looseness", 0}, {"\\balance", 0}, {"\\flushbottom", 0},
        {"\\resizebox", 2}, {"\\addcontentsline", 3}, {"\\pagebreak", 0}, {"\\linebreak", 0}, {"\\sloppy", 0}, {"\\newlength", 1}, {"\\definecolor", 3},
        {"\\raggedbottom", 0}, {"\\enlargethispage", 1}, {"\\phantomsection", 0}, {"\\setcounter", 2}, {"\\nocite", 1}, {"\\pgfplotstableread", 1}, {"\\pgfplotsset", 1},
        {"\\tikzset", 1}, {"\\usetikzlibrary", 1}, {"\\doparttoc", 0}, {"\\faketableofcontents", 0}};
    std::string out;
    out.reserve(s.size());
    size_t last = 0;
    for (size_t i = 0; (i = s.find('\\', i)) != npos;) {
        auto c = commandAt(s, i);
        size_t at = i + std::max<size_t>(c.size(), 1);
        auto it = names.find(c);
        const bool drawing = c == "\\tikz";
        if (it == names.end() && !drawing) {
            i = at;
            continue;
        }
        if (at < s.size() && s[at] == '*')
            ++at;
        while (at < s.size() && s[at] == '[') {
            auto end = pastGroup(s, at);
            if (end == npos)
                break;
            at = end;
        }
        if (drawing) {
            if (!argument(s, at)) {
                i = at;
                continue;
            }
        } else {
            for (int n = 0; n < it->second; ++n)
                if (!argument(s, at))
                    break;
        }
        out += s.substr(last, i - last);
        last = i = at;
    }
    out += s.substr(last);
    s.swap(out);
}

void tidyBlanks(std::string& s)
{
    std::string out;
    int empty = 0;
    for (auto& raw : split(s, '\n', false)) {
        auto line = raw;
        while (!line.empty() && (line.back() == ' ' || line.back() == '\t'))
            line.pop_back();
        size_t indent = 0;
        while (indent < line.size() && (line[indent] == ' ' || line[indent] == '\t'))
            ++indent;
        line.erase(0, indent);
        if (line.empty()) {
            ++empty;
            continue;
        }
        if (!out.empty())
            out += empty ? "\n\n" : "\n";
        empty = 0;
        out += line;
    }
    s.swap(out);
}

// A title as it is read: "Learning $z$ with \skill{}" without its commands
std::string plainTitle(const std::string& s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '\\') {
            auto command = commandAt(s, i);
            i += command.size() - 1;
            if (command == "\\texorpdfstring") {
                size_t at = i + 1;
                argument(s, at);
                if (auto plain = argument(s, at)) {
                    out += *plain;
                    i = at - 1;
                }
            } else if (command == "\\label" || command == "\\footnote" || command == "\\thanks" || command == "\\vspace") {
                size_t at = i + 1;
                argument(s, at);
                i = at - 1;
            } else if (command.size() == 2 && !isLetter(command[1])) {
                out += command[1] == '\\' || command[1] == ',' ? ' ' : command[1];
            }
        } else if (c == '~' || c == '\n') {
            out += ' ';
        } else if (c != '{' && c != '}' && c != '$') {
            out += c;
        }
    }
    std::string one;
    for (char c : out)
        if (c != ' ' || (!one.empty() && one.back() != ' '))
            one += c;
    return trim(one);
}

std::string lettersOnly(const std::string& s)
{
    std::string out;
    for (char c : normalize(s))
        if (ascii::isalnum((unsigned char)c) || ((unsigned char)c & 0x80))
            out += c;
    return out;
}

} // namespace

LatexPaper readLatex(const std::map<std::string, std::string>& given)
{
    std::map<std::string, std::string> files;
    for (auto& [name, text] : given)
        files[name] = withoutIffalse(withoutComments(text));
    // the file it begins with: a document; of several the longest, a supplement being shorter
    std::string whole, folder;
    for (auto& [name, text] : files) {
        if (!endsWith(toLower(name), ".tex") && !endsWith(toLower(name), ".ltx"))
            continue;
        const bool document = text.find("\\documentclass") != npos || text.find("\\documentstyle") != npos;
        if (!document && !(files.size() == 1))
            continue;
        std::string out;
        writeOut(files, text, folderOf(name), 0, out);
        auto rank = [](const std::string& s) { return s.find("\\begin{document}") != npos ? s.size() : s.size() / 100; };
        if (rank(out) > rank(whole)) {
            whole.swap(out);
            folder = folderOf(name);
        }
    }
    if (whole.empty())
        throw Error("no LaTeX document in it");
    LatexPaper paper;
    auto begin = whole.find("\\begin{document}");
    auto end = whole.rfind("\\end{document}");
    auto preamble = begin == npos ? std::string() : whole.substr(0, begin);
    // the paper's own packages, then its preamble over them
    for (size_t i = 0; (i = preamble.find("\\usepackage", i)) != npos;) {
        i += 11;
        argument(preamble, i, '[');
        auto names = argument(preamble, i);
        for (auto& name : split(names.value_or(""), ','))
            for (auto& at : {folder + trim(name) + ".sty", trim(name) + ".sty"})
                if (auto f = files.find(at); f != files.end()) {
                    collectMacros(f->second, paper.macros);
                    break;
                }
    }
    collectMacros(preamble, paper.macros);
    auto body = begin == npos ? whole : whole.substr(begin + 16, end == npos || end < begin ? npos : end - begin - 16);
    collectMacros(body, paper.macros);

    for (const char* name : {"tikzpicture", "axis", "pgfpicture", "circuitikz", "forest", "filecontents", "filecontents*", "comment"})
        withoutEnvironment(body, name, std::string(name) == "comment" ? "" : "[a drawing, left out]");
    withoutEnvironment(body, "thebibliography", "");
    withoutEnvironment(body, "CCSXML", "");
    figuresAsCaptions(body);
    withoutLayout(body);
    // its title, if it stands in the preamble
    if (size_t at = preamble.rfind("\\title{"); at != npos) {
        at += 6;
        if (auto t = argument(preamble, at))
            body = "\\title{" + trim(*t) + "}\n\n" + body;
    }
    tidyBlanks(body);
    paper.body = std::move(body);

    // the sections, numbered as LaTeX does
    static const std::vector<std::string> names = {"\\part", "\\chapter", "\\section", "\\subsection", "\\subsubsection"};
    auto& s = paper.body;
    int counts[5] = {};
    bool appendix = false;
    int shallowest = 5;
    for (auto& command : commandsIn(s))
        for (int k = 1; k < 5; ++k)
            if (command == names[(size_t)k])
                shallowest = std::min(shallowest, k);
    for (size_t i = 0; (i = s.find('\\', i)) != npos;) {
        auto c = commandAt(s, i);
        const size_t from = i;
        i += std::max<size_t>(c.size(), 1);
        if (c == "\\appendix" || c == "\\appendices" || (c == "\\begin" && (s.compare(i, 10, "{appendix}") == 0 || s.compare(i, 12, "{appendices}") == 0))) {
            appendix = true;
            for (int& n : counts)
                n = 0;
            continue;
        }
        if (c == "\\begin" && s.compare(i, 10, "{abstract}") == 0) {
            paper.sections.push_back({"", "Abstract", 1, from, 0});
            continue;
        }
        const auto it = std::find(names.begin() + 1, names.end(), c);
        if (it == names.end())
            continue;
        const int level = int(it - names.begin());
        size_t at = i;
        bool star = false;
        if (at < s.size() && s[at] == '*')
            star = true, ++at;
        argument(s, at, '[');
        auto title = argument(s, at);
        if (!title)
            continue;
        LatexSection section{"", plainTitle(*title), level - shallowest + 1, from, 0};
        if (!star) {
            ++counts[level];
            for (int k = level + 1; k < 5; ++k)
                counts[k] = 0;
            for (int k = shallowest; k <= level; ++k)
                section.number += (k > shallowest ? "." : "") +
                                  (k == shallowest && appendix && counts[k] >= 1 && counts[k] <= 26 ? std::string(1, char('A' + counts[k] - 1))
                                                                                                    : std::to_string(counts[k]));
        }
        paper.sections.push_back(std::move(section));
        i = at;
    }
    for (size_t k = 0; k < paper.sections.size(); ++k) {
        size_t to = s.size();
        for (size_t n = k + 1; n < paper.sections.size(); ++n)
            if (paper.sections[n].level <= paper.sections[k].level) {
                to = paper.sections[n].from;
                break;
            }
        paper.sections[k].to = to;
        if (paper.sections[k].title == "Abstract" && paper.sections[k].number.empty())
            if (auto close = s.find("\\end{abstract}", paper.sections[k].from); close < to)
                paper.sections[k].to = close + 14;
    }
    return paper;
}

std::string macrosFor(const LatexPaper& paper, const std::string& text)
{
    // (LaTeX's own, that a conference's style gives another look)
    static const std::set<std::string> known = {"\\section", "\\subsection", "\\subsubsection", "\\paragraph", "\\subparagraph", "\\normalsize", "\\small",
                                                "\\footnotesize", "\\scriptsize", "\\tiny", "\\large", "\\Large", "\\LARGE", "\\caption", "\\footnote", "\\title",
                                                "\\author", "\\thanks", "\\eqref", "\\cite", "\\item", "\\label", "\\ref", "\\toprule", "\\midrule", "\\bottomrule"};
    std::set<std::string> need;
    std::vector<std::string> look;
    auto take = [&](const std::string& s) {
        for (auto& c : commandsIn(s))
            if (auto m = paper.macros.find(c); m != paper.macros.end() && !known.count(c) && m->second.find("\\@") == npos && need.insert(c).second)
                look.push_back(c);
    };
    take(text);
    while (!look.empty() && need.size() < 400) {
        auto name = look.back();
        look.pop_back();
        take(paper.macros.at(name));
    }
    std::string out;
    for (auto& name : need) {
        std::string one;
        for (char c : paper.macros.at(name))
            if (!(ascii::isspace((unsigned char)c) && (one.empty() || one.back() == ' ')))
                one += ascii::isspace((unsigned char)c) ? ' ' : c;
        if (one.size() < 1200)
            out += one + "\n";
    }
    return out;
}

int findSection(const std::vector<LatexSection>& sections, const std::string& spec)
{
    static const std::regex lead(R"(^\s*(?:§+|sections?|sec\.?|appendix|app\.?|chapter)\s*(?=[\dA-Z.]+\s*$))", std::regex::icase);
    if (spec.size() > 300)
        return -1;
    auto wanted = trim(std::regex_replace(spec, lead, ""));
    while (!wanted.empty() && wanted.back() == '.')
        wanted.pop_back();
    for (size_t i = 0; i < sections.size(); ++i)
        if (!sections[i].number.empty() && iequals(sections[i].number, wanted))
            return (int)i;
    static const char* const romans[] = {"I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X", "XI", "XII"};
    for (int n = 0; n < 12; ++n)
        if (wanted == romans[n])
            for (size_t i = 0; i < sections.size(); ++i)
                if (sections[i].number == std::to_string(n + 1))
                    return (int)i;
    const auto letters = lettersOnly(wanted);
    if (letters.empty())
        return -1;
    for (size_t i = 0; i < sections.size(); ++i)
        if (auto t = lettersOnly(sections[i].title); t == letters || lettersOnly(sections[i].number) + t == letters)
            return (int)i;
    if (letters.size() >= 3)
        for (size_t i = 0; i < sections.size(); ++i)
            if (lettersOnly(sections[i].title).find(letters) != npos)
                return (int)i;
    return -1;
}

// --- from arXiv ----------------------------------------------------------------------------------

namespace {

fs::path cacheFile(const std::string& id, const fs::path& cache)
{
    static const std::regex good(R"(^(\d{4}\.\d{4,5}|[a-zA-Z-]+(\.[A-Z]{2})?/\d{7})(v\d{1,3})?$)");
    if (!std::regex_match(id, good))
        throw Error(id + " is no arXiv ID");
    return cache / u8path(replaceAll(id, "/", "_") + ".json");
}

} // namespace

bool arxivSourceKept(const std::string& id, const fs::path& cache)
{
    std::error_code ec;
    return fs::is_regular_file(cacheFile(id, cache), ec);
}

std::map<std::string, std::string> arxivSource(const std::string& id, const fs::path& cache)
{
    const auto file = cacheFile(id, cache);
    std::map<std::string, std::string> out;
    std::error_code ec;
    if (fs::is_regular_file(file, ec)) {
        auto j = Json::parse(readFile(file), nullptr, false);
        if (j.is_object() && j.contains("none"))
            throw Error(jstr(j, "none"));
        if (j.is_object() && j.contains("files") && j["files"].is_object()) {
            for (auto& [name, text] : j["files"].items())
                if (text.is_string())
                    out[name] = text.get<std::string>();
            if (!out.empty())
                return out;
        }
    }
    {
        static std::mutex mutex;
        static std::chrono::steady_clock::time_point last{};
        std::lock_guard lock(mutex);
        const auto next = last + std::chrono::seconds(3);
        if (last.time_since_epoch().count() && std::chrono::steady_clock::now() < next)
            std::this_thread::sleep_until(next);
        fs::create_directories(cache, ec);
        auto archive = cache / u8path("source-" + randomToken(6));
        struct Gone {
            fs::path path;
            ~Gone()
            {
                std::error_code e;
                fs::remove(path, e);
            }
        } gone{archive};
        try {
            downloadFile("https://export.arxiv.org/e-print/" + id, archive, false);
            last = std::chrono::steady_clock::now();
        } catch (const std::exception& e) {
            last = std::chrono::steady_clock::now();
            throw Error(std::string("arXiv's source of it cannot be fetched now: ") + e.what());
        }
        std::string none;
        try {
            out = pdf::packedTexts(archive, {".tex", ".ltx", ".sty"}, kMostText);
            // (some are a line that puts in the pages of a PDF)
            if (std::none_of(out.begin(), out.end(), [](auto& f) {
                    return !endsWith(toLower(f.first), ".sty") && f.second.find('\\') != npos &&
                           (f.second.size() > 3000 || f.second.find("\\includepdf") == npos);
                }))
                none = "arXiv has only the PDF of it, no LaTeX";
        } catch (const Error& e) {
            none = std::string(e.what()) == "it is a PDF" ? "arXiv has only the PDF of it, no LaTeX" : std::string("arXiv's source of it cannot be read: ") + e.what();
        }
        if (!none.empty()) {
            writeFileAtomic(file, Json{{"none", none}, {"fetched", nowIso()}}.dump());
            throw Error(none);
        }
    }
    // (the styles of conferences and packages that come with it are large, and of no use here)
    for (auto it = out.begin(); it != out.end();)
        it = endsWith(toLower(it->first), ".sty") && it->second.size() > 150000 ? out.erase(it) : std::next(it);
    Json files = Json::object();
    for (auto& [name, text] : out)
        files[name] = text;
    writeFileAtomic(file, Json{{"id", id}, {"fetched", nowIso()}, {"files", files}}.dump(-1, ' ', false, Json::error_handler_t::replace));
    return out;
}

} // namespace on::formats
