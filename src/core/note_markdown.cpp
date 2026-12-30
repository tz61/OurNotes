#include "core/note_markdown.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>

#include "core/ascii.h"
#include "core/formula_tag.h"
#include "core/links.h"
#include "core/util.h"

extern const unsigned char on_tex_commands[];
extern const std::size_t on_tex_commands_size;

namespace on {

namespace {

// --- the HTML as a tree --------------------------------------------------------------------------

struct Node {
    std::string tag;  // lower case; empty: text
    std::string text;  // of a text: as it reads, entities resolved
    std::vector<std::pair<std::string, std::string>> attrs;
    std::vector<std::unique_ptr<Node>> children;
    size_t from = 0, to = 0;  // where it is in the HTML, its tags too

    std::string attr(std::string_view name) const
    {
        for (auto& [n, v] : attrs)
            if (n == name)
                return v;
        return {};
    }
};

bool isOneOf(const std::string& tag, std::initializer_list<const char*> tags)
{
    return std::any_of(tags.begin(), tags.end(), [&](const char* t) { return tag == t; });
}

bool isVoid(const std::string& tag) { return isOneOf(tag, {"br", "hr", "img", "col", "input", "wbr"}); }

bool isBlock(const std::string& tag)
{
    return isOneOf(tag, {"p", "div", "h1", "h2", "h3", "h4", "h5", "h6", "ul", "ol", "li", "blockquote", "pre", "table",
                         "thead", "tbody", "tfoot", "tr", "td", "th", "hr"});
}

struct Tag {
    std::string name;
    bool closing = false, closed = false;  // </p>, <br/>
    std::vector<std::pair<std::string, std::string>> attrs;
    size_t end = 0;  // after its ">"
};

std::optional<Tag> tagAt(std::string_view h, size_t at)
{
    Tag t;
    size_t i = at + 1;
    if (i < h.size() && h[i] == '/') {
        t.closing = true;
        ++i;
    }
    if (i >= h.size() || !ascii::isalpha((unsigned char)h[i]))
        return std::nullopt;
    while (i < h.size() && (ascii::isalnum((unsigned char)h[i]) || h[i] == '-'))
        t.name += (char)ascii::tolower((unsigned char)h[i++]);
    while (i < h.size() && h[i] != '>') {
        if (ascii::isspace((unsigned char)h[i]) || h[i] == '/') {
            t.closed = h[i] == '/';
            ++i;
            continue;
        }
        std::string name, value;
        while (i < h.size() && !ascii::isspace((unsigned char)h[i]) && h[i] != '=' && h[i] != '>' && h[i] != '/')
            name += (char)ascii::tolower((unsigned char)h[i++]);
        while (i < h.size() && ascii::isspace((unsigned char)h[i]))
            ++i;
        if (i < h.size() && h[i] == '=') {
            ++i;
            while (i < h.size() && ascii::isspace((unsigned char)h[i]))
                ++i;
            if (i < h.size() && (h[i] == '"' || h[i] == '\'')) {
                auto close = h.find(h[i], i + 1);
                if (close == std::string_view::npos)
                    return std::nullopt;
                value = std::string(h.substr(i + 1, close - i - 1));
                i = close + 1;
            } else {
                while (i < h.size() && !ascii::isspace((unsigned char)h[i]) && h[i] != '>')
                    value += h[i++];
            }
        } else if (name.empty()) {
            ++i;  // (a stray "=" or quote)
        }
        if (!name.empty())
            t.attrs.push_back({name, htmlUnescape(value)});
        t.closed = false;
    }
    if (i >= h.size())
        return std::nullopt;
    t.end = i + 1;
    return t;
}

std::unique_ptr<Node> parse(std::string_view h)
{
    auto root = std::make_unique<Node>();
    root->to = h.size();
    std::vector<Node*> open{root.get()};
    auto text = [&](size_t from, size_t to) {
        if (from >= to)
            return;
        auto n = std::make_unique<Node>();
        n->text = htmlUnescape(h.substr(from, to - from));
        n->from = from;
        n->to = to;
        open.back()->children.push_back(std::move(n));
    };
    size_t i = 0, last = 0;
    while ((i = h.find('<', i)) != std::string_view::npos) {
        if (h.substr(i, 4) == "<!--") {
            text(last, i);
            auto end = h.find("-->", i);
            last = i = end == std::string_view::npos ? h.size() : end + 3;
            continue;
        }
        auto t = tagAt(h, i);
        if (!t) {
            ++i;
            continue;
        }
        text(last, i);
        if (t->closing) {
            for (size_t k = open.size(); k-- > 1;)
                if (open[k]->tag == t->name) {
                    for (size_t j = k; j < open.size(); ++j)
                        open[j]->to = j == k ? t->end : i;
                    open.resize(k);
                    break;
                }
        } else {
            // (a <p> or an <li> begins: the one before it ended, closed or not)
            if (isOneOf(t->name, {"p", "li"}) && open.size() > 1 && open.back()->tag == t->name) {
                open.back()->to = i;
                open.pop_back();
            }
            auto n = std::make_unique<Node>();
            n->tag = t->name;
            n->attrs = std::move(t->attrs);
            n->from = i;
            n->to = t->end;
            auto* p = n.get();
            open.back()->children.push_back(std::move(n));
            if (!t->closed && !isVoid(p->tag) && open.size() < 200)
                open.push_back(p);
        }
        last = i = t->end;
    }
    text(last, h.size());
    for (size_t j = 1; j < open.size(); ++j)
        open[j]->to = h.size();
    return root;
}

// --- written as Markdown -------------------------------------------------------------------------

std::string blanksAsOne(std::string_view s)
{
    std::string out;
    for (char c : s) {
        const bool blank = c == ' ' || c == '\t' || c == '\n' || c == '\r';
        if (!blank)
            out += c;
        else if (out.empty() || out.back() != ' ')
            out += ' ';
    }
    return out;
}

std::string textOf(const Node& n)
{
    if (n.tag.empty())
        return n.text;
    std::string out;
    for (auto& c : n.children)
        out += c->tag == "br" ? "\n" : textOf(*c);
    return out;
}

bool isMath(const Node& n)
{
    for (auto& word : split(n.attr("class"), ' '))
        if (word == "math")
            return true;
    return false;
}

// "rgb(255, 32, 32)", as notes from elsewhere have it, as "#ff2020"
std::string hexColour(const std::string& value)
{
    if (!startsWith(value, "rgb(") || !endsWith(value, ")"))
        return value;
    std::string out = "#";
    for (auto& part : split(value.substr(4, value.size() - 5), ',', false)) {
        auto n = trim(part);
        if (n.empty() || n.size() > 3 || n.find_first_not_of("0123456789") != std::string::npos || std::stoi(n) > 255)
            return value;
        static const char* digits = "0123456789abcdef";
        out += digits[std::stoi(n) / 16];
        out += digits[std::stoi(n) % 16];
    }
    return out.size() == 7 ? out : value;
}

// The declarations of a style that Markdown's <span style> keeps, and the names of the others
std::string colours(const std::string& style, std::set<std::string>& lost)
{
    std::vector<std::string> kept;
    for (auto& d : split(style, ';')) {
        auto colon = d.find(':');
        if (colon == std::string::npos)
            continue;
        auto name = toLower(trim(d.substr(0, colon))), value = hexColour(toLower(trim(d.substr(colon + 1))));
        const bool plain = !value.empty() && value.size() <= 20 && std::all_of(value.begin(), value.end(), [](char c) {
            return ascii::isalnum((unsigned char)c) || c == '#';
        });
        if ((name == "color" || name == "background-color") && plain)
            kept.push_back(name + ": " + value);
        else
            lost.insert(name);
    }
    return join(kept, "; ");
}

// How carefully marks are written: as in Markdown, escaped where they need be by themselves; or, when
// that does not come back the same, with every sign escaped and tags instead of ** and *.
struct Writer {
    bool careful = false;
    std::set<std::string> lost;
    std::vector<std::string> headerAligns;  // of a table whose header is aligned otherwise than its columns

    std::string plain(const std::string& text) const
    {
        auto s = blanksAsOne(text);
        if (!careful) {
            auto body = markdownToNoteHtml("x" + s + "x");  // (within a line, at none of its ends)
            if (body.find("<p>x" + htmlEscape(s) + "x</p>") != std::string::npos)
                return s;
        }
        std::string out;
        for (char c : s) {
            if (std::string_view("\\`*_[$<").find(c) != std::string_view::npos)
                out += '\\';
            out += c;
        }
        return out;
    }

    void attrsLost(const Node& n, std::initializer_list<const char*> known)
    {
        for (auto& [name, value] : n.attrs)
            if (std::none_of(known.begin(), known.end(), [&](const char* k) { return name == k; }) &&
                !isOneOf(name, {"rel", "target", "title", "id", "dir"}))
                lost.insert(name);
    }

    std::string inlines(const Node& n)
    {
        std::string out;
        for (auto& c : n.children)
            out += inlineOf(*c);
        return out;
    }

    // `inner` between marks, the blanks at its ends outside them
    static std::string marked(const std::string& inner, const std::string& open, const std::string& close)
    {
        auto from = inner.find_first_not_of(' ');
        if (from == std::string::npos)
            return inner;
        auto to = inner.find_last_not_of(' ') + 1;
        return inner.substr(0, from) + open + inner.substr(from, to - from) + close + inner.substr(to);
    }

    std::string inlineOf(const Node& n)
    {
        if (n.tag.empty())
            return plain(n.text);
        if (n.tag == "br")
            return "<br>";
        if (n.tag == "strong" || n.tag == "b") {
            attrsLost(n, {});
            return careful ? marked(inlines(n), "<strong>", "</strong>") : marked(inlines(n), "**", "**");
        }
        if (n.tag == "em" || n.tag == "i") {
            attrsLost(n, {});
            return careful ? marked(inlines(n), "<em>", "</em>") : marked(inlines(n), "*", "*");
        }
        if (isOneOf(n.tag, {"u", "s", "sub", "sup"})) {
            attrsLost(n, {});
            return "<" + n.tag + ">" + inlines(n) + "</" + n.tag + ">";
        }
        if (n.tag == "del" || n.tag == "strike")
            return "<s>" + inlines(n) + "</s>";
        if (n.tag == "code") {
            auto text = textOf(n);
            if (text.find('`') != std::string::npos || text.find('\n') != std::string::npos)
                lost.insert("code");
            return "`" + replaceAll(replaceAll(text, "`", "'"), "\n", " ") + "`";
        }
        if (n.tag == "span" && isMath(n)) {
            auto tex = trim(textOf(n));
            if (startsWith(tex, "$") && endsWith(tex, "$") && tex.size() > 1)
                tex = tex.substr(1, tex.size() - 2);
            tex = trim(blanksAsOne(tex));
            if (tex.empty() || tex.find('$') != std::string::npos)
                lost.insert("formula");
            return "$" + tex + "$";
        }
        if (n.tag == "a") {
            attrsLost(n, {"href", "class"});
            auto href = n.attr("href"), inner = inlines(n);
            if (href.empty())
                return inner;
            const bool plainAddress = href.find_first_of("()<>\" \n") == std::string::npos && inner.find("](") == std::string::npos;
            return careful || !plainAddress ? "<a href=\"" + htmlEscape(href) + "\">" + inner + "</a>" : "[" + inner + "](" + href + ")";
        }
        if (n.tag == "img") {
            auto key = n.attr("data-attachment-key"), alt = n.attr("alt");
            if (key.empty()) {
                if (startsWith(n.attr("src"), "data:")) {
                    lost.insert("picture");
                    return "[picture]";
                }
                attrsLost(n, {"src", "alt"});
                return "![" + replaceAll(alt, "]", ")") + "](" + n.attr("src") + ")";
            }
            attrsLost(n, {"data-attachment-key", "alt", "width", "height"});
            std::string out = "<img data-attachment-key=\"" + key + "\"";
            for (auto name : {"width", "height", "alt"})
                if (auto v = n.attr(name); !v.empty())
                    out += " " + std::string(name) + "=\"" + htmlEscape(v) + "\"";
            return out + ">";
        }
        if (n.tag == "span") {
            attrsLost(n, {"style"});
            auto style = colours(n.attr("style"), lost);
            return style.empty() ? inlines(n) : marked(inlines(n), "<span style=\"" + style + "\">", "</span>");
        }
        lost.insert("<" + n.tag + ">");
        return inlines(n);
    }

    // The words of a paragraph: what would make a line of it something else is escaped
    static std::string paragraph(std::string s)
    {
        s = trim(s);
        if (s.empty())
            return s;
        size_t digits = 0;
        while (digits < s.size() && ascii::isdigit((unsigned char)s[digits]))
            ++digits;
        if (digits && digits + 1 < s.size() && (s[digits] == '.' || s[digits] == ')') && s[digits + 1] == ' ')
            return s.substr(0, digits) + "\\" + s.substr(digits);
        const bool list = s.size() > 1 && std::string_view("-*+").find(s[0]) != std::string_view::npos && s[1] == ' ';
        if (list || s[0] == '#' || s[0] == '>' || startsWith(s, "$$") || startsWith(s, "```") || s == "---" || s == "***" || s == "___" ||
            startsWith(s, "|"))
            return "\\" + s;
        return s;
    }

    // Of a paragraph, a cell or an entry: its words, in which a paragraph inside it is no other
    std::string words(const Node& n, bool withoutLists = false)
    {
        std::string out;
        int paragraphs = 0;
        for (auto& c : n.children) {
            if (withoutLists && (c->tag == "ul" || c->tag == "ol"))
                continue;
            if (c->tag == "p" || c->tag == "div") {
                if (++paragraphs > 1 || !trim(out).empty())
                    lost.insert("paragraphs in it");
                out += (trim(out).empty() ? "" : "<br>") + words(*c);
            } else if (isBlock(c->tag)) {
                lost.insert("<" + c->tag + "> in it");
                out += (trim(out).empty() ? "" : "<br>") + trim(blanksAsOne(plain(textOf(*c))));
            } else {
                out += inlineOf(*c);
            }
        }
        return trim(out);
    }

    std::string list(const Node& n, size_t indent)
    {
        std::string out;
        attrsLost(n, {});
        int number = 0;
        for (auto& li : n.children) {
            if (li->tag != "li") {
                if (!trim(textOf(*li)).empty())
                    lost.insert("<" + n.tag + ">");
                continue;
            }
            attrsLost(*li, {});
            auto mark = n.tag == "ol" ? std::to_string(++number) + ". " : std::string("- ");
            std::string under;  // the lists in it come under its words
            for (auto& c : li->children) {
                if (c->tag == "ul" || c->tag == "ol")
                    under += "\n" + list(*c, indent + mark.size());
                else if (!under.empty() && !trim(textOf(*c)).empty())
                    lost.insert("words after a list");
            }
            const auto said = words(*li, true);
            if (said.empty())
                lost.insert("an empty entry");
            out += (out.empty() ? "" : "\n") + std::string(indent, ' ') + mark + (said.empty() ? "<br>" : said) + under;
        }
        return out;
    }

    void rowsOf(const Node& n, std::vector<const Node*>& rows)
    {
        for (auto& c : n.children) {
            if (c->tag == "tr")
                rows.push_back(c.get());
            else if (isOneOf(c->tag, {"thead", "tbody", "tfoot"}))
                rowsOf(*c, rows);
        }
    }

    std::string table(const Node& n)
    {
        std::vector<const Node*> rows;
        rowsOf(n, rows);
        std::string out;
        size_t columns = 0;
        for (auto* r : rows)
            columns = std::max<size_t>(columns, (size_t)std::count_if(r->children.begin(), r->children.end(), [](auto& c) { return isOneOf(c->tag, {"td", "th"}); }));
        if (!columns)
            return {};
        auto alignOf = [](const Node& cell) {
            auto a = cell.attr("align");
            return a == "left" ? std::string() : a;
        };
        std::vector<std::string> aligns(columns), header(columns);
        for (size_t r = 0; r < rows.size() && r < 2; ++r) {  // the columns': of the first row under the header
            size_t col = 0;
            for (auto& c : rows[r]->children)
                if (isOneOf(c->tag, {"td", "th"}))
                    (r == 0 ? header : aligns)[col++] = alignOf(*c);
        }
        if (rows.size() < 2)
            aligns = header;
        else if (header != aligns)
            headerAligns = header;
        for (size_t r = 0; r < rows.size(); ++r) {
            std::string line = "|";
            size_t col = 0;
            for (auto& c : rows[r]->children) {
                if (!isOneOf(c->tag, {"td", "th"}))
                    continue;
                attrsLost(*c, {"align"});
                if ((c->tag == "th") != (r == 0))
                    lost.insert("a table's header");
                if (r > 0 && alignOf(*c) != aligns[col])
                    lost.insert("align");
                line += " " + replaceAll(words(*c), "|", "\\|") + " |";
                ++col;
            }
            if (col < columns)
                lost.insert("a table's cells");
            for (; col < columns; ++col)
                line += "  |";
            out += (out.empty() ? "" : "\n") + line;
            if (r == 0) {
                out += "\n|";
                for (auto& a : aligns)
                    out += a == "center" ? ":-:|" : a == "right" ? "--:|" : "---|";
            }
        }
        return out;
    }

    std::string block(const Node& n)
    {
        if (n.tag == "hr")
            return "---";
        if (n.tag == "ul" || n.tag == "ol")
            return list(n, 0);
        if (n.tag == "table")
            return table(n);
        if (n.tag == "pre") {
            auto text = textOf(n);
            if (isMath(n) || (startsWith(trim(text), "$$") && endsWith(trim(text), "$$") && trim(text).size() > 4)) {
                auto tex = trim(text);
                if (startsWith(tex, "$$") && endsWith(tex, "$$") && tex.size() > 3)
                    tex = trim(tex.substr(2, tex.size() - 4));
                if (tex.find("$$") != std::string::npos || tex.empty())
                    lost.insert("formula");
                return "$$" + tex + "$$";
            }
            if (text.find("```") != std::string::npos)
                lost.insert("code");
            return "```\n" + text + "\n```";
        }
        if (n.tag == "blockquote") {
            std::string out;
            auto line = [&](const std::string& s) { out += (out.empty() ? "> " : "\n> ") + s; };
            for (auto& c : n.children) {
                if (c->tag == "p" || (c->tag == "div" && !hasBlocks(*c)))
                    line(words(*c));
                else if (isBlock(c->tag))
                    lost.insert("<" + c->tag + "> in it"), line(trim(blanksAsOne(plain(textOf(*c)))));
                else if (!trim(textOf(*c)).empty() || c->tag == "img")
                    lost.insert("<blockquote>"), line(trim(inlineOf(*c)));
            }
            return out;
        }
        if (n.tag.size() == 2 && n.tag[0] == 'h') {
            const int level = std::min(n.tag[1] - '0', 3);
            if (n.tag[1] - '0' > 3)
                lost.insert(n.tag);
            return std::string((size_t)std::max(level, 1), '#') + " " + words(n);
        }
        return paragraph(words(n));
    }

    static bool hasBlocks(const Node& n)
    {
        return std::any_of(n.children.begin(), n.children.end(), [](auto& c) { return isBlock(c->tag); });
    }
};

// What the tree says, whatever way it is written: for telling whether two notes say the same
std::string meaning(const Node& n)
{
    std::string out;
    if (n.tag.empty())
        return blanksAsOne(n.text);
    if (isMath(n))
        return "<math>" + trim(blanksAsOne(replaceAll(textOf(n), "$", " "))) + "</math>";
    auto tag = n.tag == "b" ? "strong" : n.tag == "i" ? "em" : n.tag == "del" || n.tag == "strike" ? "s" : n.tag;
    for (auto& c : n.children)
        out += meaning(*c);
    if (isOneOf(tag, {"strong", "em", "a", "u", "s", "sub", "sup", "code"}) || (tag == "span" && !n.attr("style").empty())) {
        // (the blanks at its ends inside it or beside it: no difference)
        std::set<std::string> other;
        auto style = tag == "span" ? colours(n.attr("style"), other) : std::string();
        if (tag == "span" && style.empty())
            return out;
        auto from = out.find_first_not_of(' ');
        if (from == std::string::npos)
            return out;
        auto to = out.find_last_not_of(' ') + 1;
        return out.substr(0, from) + "<" + tag + " " + style + n.attr("href") + ">" + out.substr(from, to - from) + "</" + tag + ">" + out.substr(to);
    }
    if (tag == "img")
        return "<img " + n.attr("data-attachment-key") + n.attr("src") + " " + n.attr("width") + " " + n.attr("height") + " " + n.attr("alt") + ">";
    if (tag == "br" || tag == "hr")
        return "<" + tag + ">";
    if (tag == "span" || isOneOf(tag, {"tbody", "thead", "tfoot", "div"}))
        return out;
    if (tag == "pre")
        return "<pre>" + textOf(n) + "</pre>";
    // (a paragraph that is all of an entry or a cell: none)
    if (isOneOf(tag, {"li", "td", "th"}) && startsWith(out, "<p>") && out.find("</p>") == out.size() - 4 && out.size() > 6)
        out = out.substr(3, out.size() - 7);
    return "<" + tag + ">" + trim(out) + "</" + tag + ">";
}

std::string meaningOf(std::string_view html)
{
    std::string out;
    auto root = parse(html);
    for (auto& c : root->children)
        out += meaning(*c);
    // (blanks between two blocks, or before a line's break, are nothing)
    for (const char* t : {"<br>", "</p>", "</li>", "</ul>", "</ol>", "</blockquote>", "</table>", "</tr>", "<ul>", "<ol>", "<li>", "<p>"}) {
        out = replaceAll(out, " " + std::string(t), t);
        out = replaceAll(out, std::string(t) + " ", t);
    }
    return trim(out);
}

// --- a note as its blocks ------------------------------------------------------------------------

struct Block {
    size_t from = 0, to = 0;  // in the HTML
    size_t at = 0;            // its Markdown, in the note's
    std::string markdown;
    std::set<std::string> lost;
    std::vector<std::string> headerAligns;
    std::string tag, attrs;  // its outermost tag, and the attributes on it as they are written there
    std::set<std::string> attrNames;
};

std::string insideOf(const std::string& html)  // (without the <div data-schema-version> around it)
{
    auto from = html.find('>') + 1;
    return html.substr(from, html.size() - from - 6);
}

std::vector<Block> blocksOf(std::string_view html)
{
    auto root = parse(html);
    const Node* in = root.get();
    // into what is around it all
    for (;;) {
        const Node* only = nullptr;
        for (auto& c : in->children)
            if (!c->tag.empty() || !trim(c->text).empty()) {
                if (only || c->tag != "div") {
                    only = nullptr;
                    break;
                }
                only = c.get();
            }
        if (!only)
            break;
        in = only;
    }
    std::vector<Block> out;
    std::vector<std::pair<const Node*, const Node*>> parts;  // first and last node of each
    std::function<void(const Node&)> gather = [&](const Node& n) {
        bool words = false;
        for (auto& c : n.children) {
            if (c->tag == "div") {  // (a group of blocks: each for itself; or words)
                gather(*c);
                words = false;
            } else if (isBlock(c->tag)) {
                parts.push_back({c.get(), nullptr});
                words = false;
            } else if (words) {
                parts.back().second = c.get();
            } else if (!c->tag.empty() || !trim(c->text).empty()) {
                parts.push_back({c.get(), c.get()});  // words in no paragraph
                words = true;
            }
        }
    };
    gather(*in);
    for (auto& [first, last] : parts) {
        Block b;
        b.from = first->from;
        b.to = last ? last->to : first->to;
        const auto own = html.substr(b.from, b.to - b.from);
        for (bool careful : {false, true}) {
            Writer w;
            w.careful = careful;
            if (last) {
                auto piece = parse(own);
                b.markdown = Writer::paragraph(w.words(*piece));
            } else {
                b.markdown = w.block(*first);
            }
            b.lost = w.lost;
            b.headerAligns = w.headerAligns;
            if (!b.lost.empty())
                break;
            auto again = insideOf(markdownToNoteHtml(b.markdown));
            auto was = last ? "<p>" + std::string(own) + "</p>" : std::string(own);
            if (meaningOf(again) == meaningOf(was) || (b.markdown.empty() && trim(textOf(*first)).empty()))
                break;
            if (careful)
                b.lost.insert("formatting");
        }
        if (!last) {
            b.tag = first->tag;
            for (auto& [name, value] : first->attrs)
                if (!(first->tag == "pre" && name == "class")) {
                    b.attrNames.insert(name == "style" ? "style (" + value + ")" : name);
                    b.attrs += " " + name + "=\"" + htmlEscape(value) + "\"";
                }
        }
        out.push_back(std::move(b));
    }
    return out;
}

std::string joined(std::vector<Block>& blocks)
{
    std::string out;
    bool first = true;
    for (auto& b : blocks) {
        if (b.markdown.empty()) {  // (an empty paragraph, as between two others)
            b.at = out.size();
            continue;
        }
        if (!first)
            out += "\n\n";
        first = false;
        b.at = out.size();
        out += b.markdown;
    }
    return out;
}

// Where `words` are in `text`: a blank there is any blanks here
std::vector<std::pair<size_t, size_t>> placesOf(const std::string& text, std::string_view words)
{
    std::vector<std::pair<size_t, size_t>> out;
    for (size_t at = 0; (at = text.find(words, at)) != std::string::npos; at += std::max<size_t>(words.size(), 1))
        out.push_back({at, at + words.size()});
    if (!out.empty())
        return out;
    const auto wanted = trim(blanksAsOne(words));
    auto blank = [](char c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r'; };
    for (size_t at = 0; at < text.size() && !wanted.empty(); ++at) {
        size_t i = at, k = 0;
        while (k < wanted.size() && i < text.size()) {
            if (wanted[k] == ' ') {
                if (!blank(text[i]))
                    break;
                while (i < text.size() && blank(text[i]))
                    ++i;
                ++k;
            } else if (text[i] == wanted[k]) {
                ++i, ++k;
            } else {
                break;
            }
        }
        if (k == wanted.size()) {
            out.push_back({at, i});
            at = i - 1;
        }
    }
    return out;
}

} // namespace

NoteMarkdown noteToMarkdown(std::string_view html)
{
    auto blocks = blocksOf(html);
    NoteMarkdown out;
    out.text = joined(blocks);
    for (auto& b : blocks) {
        out.lost.insert(b.lost.begin(), b.lost.end());
        if (!b.markdown.empty())
            out.lost.insert(b.attrNames.begin(), b.attrNames.end());
    }
    return out;
}

std::string replaceInNote(std::string_view html, std::string_view old, std::string_view with)
{
    auto blocks = blocksOf(html);
    const auto text = joined(blocks);
    if (trim(old).empty())
        throw Error("say which words of the note are to be replaced");
    auto places = placesOf(text, old);
    if (places.empty())
        throw Error("the note does not have those words: give them as they are in its Markdown, with its **, $ and links");
    if (places.size() > 1)
        throw Error("those words are " + std::to_string(places.size()) + " times in the note: give more of what is around them, so that it is one place");
    auto [from, to] = places[0];

    // the blocks they are in (or beside, when they begin or end with the blank line between two)
    size_t first = blocks.size(), last = 0;
    for (size_t i = 0; i < blocks.size(); ++i) {
        auto& b = blocks[i];
        if (b.markdown.empty())
            continue;
        if (b.at <= to && b.at + b.markdown.size() >= from) {
            first = std::min(first, i);
            last = i;
        }
    }
    std::set<std::string> lost;
    for (size_t i = first; i <= last; ++i)
        lost.insert(blocks[i].lost.begin(), blocks[i].lost.end());
    // (words that begin in the blank line before a block: that is not of any)
    const auto written = text.substr(blocks[first].at, from > blocks[first].at ? from - blocks[first].at : 0) + std::string(with) +
                         text.substr(to, std::max(to, blocks[last].at + blocks[last].markdown.size()) - to);
    auto anew = insideOf(markdownToNoteHtml(written));
    if (first == last && !blocks[first].attrs.empty() && !anew.empty()) {
        // the same paragraph, heading or table with other words: aligned and coloured as it was
        auto now = parse(anew);
        const auto open = "<" + blocks[first].tag;
        if (now->children.size() == 1 && now->children[0]->tag == blocks[first].tag && startsWith(anew, open))
            anew.insert(open.size(), blocks[first].attrs);
        else
            lost.insert(blocks[first].attrNames.begin(), blocks[first].attrNames.end());
    } else if (first != last && !anew.empty()) {
        for (size_t i = first; i <= last; ++i)
            lost.insert(blocks[i].attrNames.begin(), blocks[i].attrNames.end());
    }
    if (auto& aligns = blocks[first].headerAligns; first == last && !aligns.empty()) {  // (its header too)
        const auto end = anew.find("</tr>");
        size_t at = 0, col = 0;
        while ((at = anew.find("<th", at)) < end) {
            auto close = anew.find('>', at);
            if (col < aligns.size())
                anew.replace(at, close - at, "<th align=\"" + (aligns[col].empty() ? "left" : aligns[col]) + "\"");
            ++col;
            ++at;
        }
    }
    if (!lost.empty() && !anew.empty()) {
        std::string what;
        for (auto& l : lost)
            what += (what.empty() ? "" : ", ") + l;
        throw Error("that part of the note has formatting that Markdown does not keep (" + what +
                    "): give the old and the new text as HTML, as the note has it, with format html");
    }
    return std::string(html.substr(0, blocks[first].from)) + anew + std::string(html.substr(blocks[last].to));
}

// --- formulas ------------------------------------------------------------------------------------

namespace {

struct Known {
    std::set<std::string> commands, environments;
    Known()
    {
        const std::string all((const char*)on_tex_commands, on_tex_commands_size);
        const auto line = all.find('\n');
        for (auto& c : split(all.substr(0, line), ' '))
            commands.insert(trim(c));
        for (auto& e : split(trim(all.substr(line + 1)), ' '))
            environments.insert(trim(e));
    }
};

// What is wrong with one formula; empty: nothing that is seen without drawing it
std::string problemOf(const std::string& written)
{
    const auto tex = withoutFormulaTag(written);  // (its number is shown beside it)
    static const Known known;
    // (what papers' sources have, and the app has by another name)
    static const std::pair<const char*, const char*> others[] = {
        {"bm", "\\boldsymbol"},      {"mathbbm", "\\mathbb"},        {"coloneqq", ":="},          {"argmax", "\\operatorname{arg\\,max}"},
        {"argmin", "\\operatorname{arg\\,min}"}, {"norm", "\\lVert x \\rVert"}, {"abs", "\\lvert x \\rvert"}, {"eqref", "leave it out"},
        {"ensuremath", "leave it out"}, {"mathds", "\\mathbb"}};
    int open = 0;
    std::vector<std::string> environments;
    int left = 0;
    std::set<std::string> own;  // (\newcommand in the formula itself)
    for (size_t i = 0; i < tex.size(); ++i) {
        if (tex[i] == '{') {
            ++open;
        } else if (tex[i] == '}') {
            if (--open < 0)
                return "a } opens nothing";
        } else if (tex[i] == '\\') {
            size_t j = i + 1;
            while (j < tex.size() && ascii::isalpha((unsigned char)tex[j]))
                ++j;
            if (j == i + 1) {
                ++i;  // \{ or \\ or \,
                // \\[6pt], \\*[\jot]: a length, whose name is no command to be drawn
                if (i < tex.size() && tex[i] == '\\') {
                    auto from = tex.find_first_not_of("* \n", i + 1);
                    auto to = from != std::string::npos && tex[from] == '[' ? tex.find(']', from) : std::string::npos;
                    if (to != std::string::npos && tex.substr(from, to - from).find_first_of("{}&^_=(,") == std::string::npos)
                        i = to;
                }
                continue;
            }
            auto name = tex.substr(i + 1, j - i - 1);
            i = j - 1;
            if (name == "newcommand" || name == "renewcommand" || name == "def" || name == "DeclareMathOperator") {
                auto at = tex.find('\\', j);
                size_t k = at == std::string::npos ? tex.size() : at + 1;
                std::string defined;
                while (k < tex.size() && ascii::isalpha((unsigned char)tex[k]))
                    defined += tex[k++];
                own.insert(defined);
            }
            if (name == "begin" || name == "end") {
                auto from = tex.find('{', j), to = tex.find('}', j);
                if (from == std::string::npos || to == std::string::npos || to < from)
                    return "\\" + name + " without its environment";
                auto env = trim(tex.substr(from + 1, to - from - 1));
                if (name == "begin") {
                    if (!known.environments.count(env))
                        return "the environment " + env + " is not known to the app" +
                               (endsWith(env, "*") && known.environments.count(env.substr(0, env.size() - 1)) ? " (without the * it is)" : "");
                    environments.push_back(env);
                } else {
                    if (environments.empty() || environments.back() != env)
                        return "\\end{" + env + "} ends nothing";
                    environments.pop_back();
                }
                i = to;
                continue;
            }
            left += name == "left" ? 1 : name == "right" ? -1 : 0;
            if (left < 0)
                return "\\right without \\left";
            if (!known.commands.count(name) && !own.count(name)) {
                for (auto& [other, instead] : others)
                    if (name == other)
                        return "\\" + name + " is not known to the app (instead: " + instead + ")";
                return "\\" + name + " is not known to the app";
            }
        }
    }
    if (open > 0)
        return "a { is not closed";
    if (!environments.empty())
        return "\\begin{" + environments.back() + "} is not ended";
    if (left > 0)
        return "\\left without \\right";
    return {};
}

// --- their numbers -------------------------------------------------------------------------------

struct HtmlFormula {
    size_t from = 0, to = 0;  // what is written anew: what is in its <pre>, or all of its <p>
    std::string tex, colour;
    bool single = false;  // $…$, a paragraph by itself
};

// The formulas on lines of their own, those in the note's text in single dollars too
std::vector<HtmlFormula> formulasIn(const Node& root)
{
    std::vector<HtmlFormula> out;
    auto texOf = [](const Node& n, const char* sign) {
        auto tex = trim(textOf(n));
        const size_t length = std::string_view(sign).size();
        if (tex.size() >= 2 * length && startsWith(tex, sign) && endsWith(tex, sign))
            tex = trim(tex.substr(length, tex.size() - 2 * length));
        return tex;
    };
    auto only = [](const Node& n) -> const Node* {  // all there is in it, but for blanks
        const Node* one = nullptr;
        for (auto& c : n.children) {
            if (c->tag.empty() && trim(c->text).empty())
                continue;
            if (one || c->tag != "span")
                return nullptr;
            one = c.get();
        }
        return one;
    };
    std::function<void(const Node&, bool)> look = [&](const Node& n, bool inside) {
        if (n.tag == "pre") {
            if (isMath(n) && !n.children.empty())
                out.push_back({n.children.front()->from, n.children.back()->to, texOf(n, "$$"), {}, false});
            return;
        }
        if (const Node* one = n.tag == "p" && !inside ? only(n) : nullptr) {
            std::set<std::string> others;
            std::string colour;
            if (!isMath(*one)) {
                colour = colours(one->attr("style"), others);
                one = startsWith(colour, "color: #") && colour.size() == 14 && others.empty() ? only(*one) : nullptr;
            }
            if (one && isMath(*one))
                out.push_back({n.from, n.to, texOf(*one, "$"), colour, true});
            return;
        }
        for (auto& c : n.children)
            look(*c, inside || isOneOf(n.tag, {"td", "th", "li"}));
    };
    look(root, false);
    return out;
}

using Edits = std::vector<std::pair<std::pair<size_t, size_t>, std::string>>;

void put(Edits& edits, const HtmlFormula& f, FormulaTag tag)
{
    if (!f.single) {
        edits.push_back({{f.from, f.to}, "$$" + htmlEscape(withFormulaTag(tag)) + "$$"});
        return;
    }
    if (startsWith(tag.body, "\\displaystyle") && (tag.body.size() == 13 || !ascii::isalpha((unsigned char)tag.body[13])))
        tag.body = trim(tag.body.substr(13));
    edits.push_back({{f.from, f.to}, "<pre class=\"math\"" + (f.colour.empty() ? "" : " style=\"" + f.colour + "\"") + ">$$" + htmlEscape(withFormulaTag(tag)) + "$$</pre>"});
}

std::string written(std::string_view html, Edits edits)
{
    std::sort(edits.begin(), edits.end());
    std::string out;
    size_t at = 0;
    for (auto& [place, text] : edits) {
        out += std::string(html.substr(at, place.first - at)) + text;
        at = place.second;
    }
    return out + std::string(html.substr(at));
}

} // namespace

std::string settleNoteFormulas(std::string_view html, const std::string& self)
{
    if (html.find("\\tag") == std::string_view::npos && html.find("href=\"#") == std::string_view::npos && html.find("formula=") == std::string_view::npos)
        return std::string(html);
    auto root = parse(html);
    auto formulas = formulasIn(*root);
    std::vector<FormulaTag> tags;
    std::set<std::string> names;
    int number = 0;
    for (auto& f : formulas) {
        tags.push_back(readFormulaTag(f.tex));
        auto& tag = tags.back();
        if (tag.counted)
            tag.number = std::to_string(++number);
        if (!tag.name.empty() && !names.insert(tag.name).second)
            tag.name.clear();  // (a copy: what is referred to is the first)
    }
    std::vector<std::string> headings;
    std::vector<const Node*> links;
    std::function<void(const Node&)> look = [&](const Node& n) {
        if (n.tag.size() == 2 && n.tag[0] == 'h' && ascii::isdigit((unsigned char)n.tag[1]))
            headings.push_back(trim(blanksAsOne(textOf(n))));
        if (n.tag == "a" && !n.children.empty())
            links.push_back(&n);
        for (auto& c : n.children)
            look(*c);
    };
    look(*root);
    Edits edits;
    const auto here = parseItemLink(self);
    for (size_t k = 0; k < links.size(); ++k) {
        const auto* n = links[k];
        const auto href = n->attr("href");
        auto says = [&](const std::string& text, const std::string& to) {
            edits.push_back({{n->from, n->to}, "<a href=\"" + htmlEscape(to) + "\">" + htmlEscape(text) + "</a>"});
        };
        if (startsWith(href, "#") && here) {
            const auto to = urlDecode(href.substr(1));
            ItemLink link = *here;
            if (startsWith(to, "formula-")) {
                for (auto& tag : tags)
                    if (tag.tagged && tag.number == to.substr(8) && link.formula.empty()) {
                        if (tag.name.empty())
                            tag.name = newFormulaName();
                        link.formula = tag.name;
                        says(shownFormulaNumber(tag), itemLinkUrl(link));
                    }
                continue;
            }
            auto plain = [](const std::string& s) {  // (as GitHub names it, too: words-of-it)
                std::string out;
                for (char c : toLower(s))
                    if (!ascii::isspace((unsigned char)c) && c != '-')
                        out += c;
                return out;
            };
            for (auto& heading : headings)
                if (link.heading.empty() && !heading.empty() && plain(heading) == plain(to)) {
                    link.heading = heading;
                    says(trim(textOf(*n)), itemLinkUrl(link));
                }
            continue;
        }
        const auto link = parseItemLink(href);
        if (!link || link->formula.empty() || !here || link->library != here->library || link->key != here->key)
            continue;
        std::string shown = kFormulaGone;
        for (auto& tag : tags)
            if (tag.name == link->formula)
                shown = shownFormulaNumber(tag);
        // (one link in pieces, some of it bold)
        auto said = textOf(*n);
        size_t end = n->to;
        for (; k + 1 < links.size() && links[k + 1]->from == end && links[k + 1]->attr("href") == href; ++k) {
            said += textOf(*links[k + 1]);
            end = links[k + 1]->to;
        }
        if (const auto words = referenceWords(said, shown); said != words)
            edits.push_back({{n->from, end}, "<a href=\"" + htmlEscape(href) + "\">" + htmlEscape(words) + "</a>"});
    }
    for (size_t i = 0; i < formulas.size(); ++i) {
        auto& f = formulas[i];
        if (tags[i].tagged && (f.single ? tags[i].counted : withFormulaTag(tags[i]) != f.tex))
            put(edits, f, tags[i]);
    }
    return edits.empty() ? std::string(html) : written(html, std::move(edits));
}

std::string numberNoteFormulas(std::string_view html, bool on, int* changed)
{
    auto root = parse(html);
    Edits edits;
    for (auto& f : formulasIn(*root)) {
        auto tag = readFormulaTag(f.tex);
        if (on ? tag.tagged : !tag.counted)
            continue;
        if (on)
            tag.tagged = tag.counted = true;
        else
            tag = {tag.body};
        put(edits, f, tag);
    }
    if (changed)
        *changed = int(edits.size());
    return edits.empty() ? std::string(html) : written(html, std::move(edits));
}

std::string formulaNumberIn(std::string_view html, const std::string& name)
{
    if (html.find("\\vphantom{" + name + "}") == std::string_view::npos)
        return {};
    auto root = parse(html);
    for (auto& f : formulasIn(*root))
        if (const auto tag = readFormulaTag(f.tex); tag.name == name)
            return shownFormulaNumber(tag);
    return {};
}

std::vector<std::string> formulaProblems(std::string_view html, int* formulas)
{
    std::vector<std::string> out;
    int count = 0;
    auto root = parse(html);
    std::function<void(const Node&)> look = [&](const Node& n) {
        if (isMath(n)) {
            ++count;
            auto tex = trim(textOf(n));
            while (startsWith(tex, "$"))
                tex.erase(0, 1);
            while (endsWith(tex, "$") && !endsWith(tex, "\\$"))
                tex.pop_back();
            if (auto what = problemOf(tex); !what.empty()) {
                auto shown = blanksAsOne(trim(tex));
                if (shown.size() > 80) {
                    size_t to = 77;
                    while (to > 0 && ((unsigned char)shown[to] & 0xC0) == 0x80)
                        --to;
                    shown = shown.substr(0, to) + "...";
                }
                out.push_back("$" + shown + "$: " + what);
            }
            return;
        }
        for (auto& c : n.children)
            look(*c);
    };
    look(*root);
    if (formulas)
        *formulas = count;
    return out;
}

} // namespace on
