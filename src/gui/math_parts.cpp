#include "gui/math_parts.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <utility>

#include "gui/math_render.h"

namespace on::gui {

namespace {

constexpr int kDeepest = 60;  // (groups in groups: what is deeper is one part)

// Commands with formulas in them. m: such a one; s: such a one, of no parts if it is a single sign
// (\hat{x}); r: read as it is; o: as it is, in [ ]; c: a colour of a box.
const QHash<QString, QString>& shapes()
{
    static const QHash<QString, QString> all = [] {
        QHash<QString, QString> h;
        for (auto n : {"frac", "dfrac", "tfrac", "sfrac", "binom", "dbinom", "tbinom", "overset", "underset", "accentset", "underaccent"})
            h.insert(n, "mm");
        for (auto n : {"cfrac", "stackrel", "stackbin"})
            h.insert(n, "omm");
        for (auto n : {"sqrt", "xleftarrow", "xrightarrow", "smash"})
            h.insert(n, "om");
        for (auto n : {"boxed", "fbox", "cancel", "bcancel", "xcancel", "substack"})
            h.insert(n, "m");
        for (auto n : {"hat", "widehat", "tilde", "widetilde", "acute", "grave", "ddot", "mathring", "bar", "breve", "check", "vec", "dot",
                       "overline", "underline", "overbrace", "underbrace", "overbrack", "underbrack", "overparen", "underparen",
                       "overrightarrow", "overleftarrow", "overleftrightarrow", "underrightarrow", "underleftarrow", "underleftrightarrow"})
            h.insert(n, "s");
        h.insert("genfrac", "rrrrmm");
        h.insert("colorbox", "cm");
        h.insert("bgcolor", "cm");
        h.insert("fcolorbox", "ccm");
        return h;
    }();
    return all;
}

// Those nothing is seen of
const QSet<QString>& unseen()
{
    static const QSet<QString> all{
        ",", ":", ";", "!", ">", " ", "quad", "qquad", "thinspace", "medspace", "thickspace", "negthinspace", "negmedspace", "negthickspace",
        "enspace", "enskip", "nbsp", "hspace", "vspace", "hphantom", "vphantom", "phantom", "displaystyle", "textstyle", "scriptstyle",
        "scriptscriptstyle", "bf", "it", "rm", "sf", "tt", "sc", "tiny", "scriptsize", "footnotesize", "small", "normalsize", "large", "Large",
        "LARGE", "huge", "Huge", "limits", "nolimits", "label", "nonumber", "notag", "hline", "cline", "toprule", "midrule", "bottomrule",
        "allowbreak", "color", "newcommand", "renewcommand", "definecolor", "relax", "strut", "mathstrut", "rowcolor", "cellcolor",
        "arrayrulecolor", "makeatletter", "makeatother", "-"};
    return all;
}

const QSet<QString>& infixes()
{
    static const QSet<QString> all{"over", "atop", "choose", "above", "brace", "brack", "bangle", "overwithdelims", "atopwithdelims", "abovewithdelims"};
    return all;
}

qreal away(const QRectF& r, const QPointF& p)
{
    const qreal x = std::max({r.left() - p.x(), p.x() - r.right(), 0.0}), y = std::max({r.top() - p.y(), p.y() - r.bottom(), 0.0});
    return std::hypot(x, y);
}

qreal beside(const QRectF& r, const QPointF& p) { return std::max({r.left() - p.x(), p.x() - r.right(), 0.0}); }

// (letters right after \alpha would be of its name)
void keepApart(QString& out, const QString& next)
{
    auto letter = [](QChar c) { return c.unicode() < 128 && c.isLetter(); };
    if (next.isEmpty() || !letter(next[0]) || out.isEmpty() || !letter(out.back()))
        return;
    qsizetype i = out.size();
    while (i > 0 && letter(out[i - 1]))
        --i;
    int slashes = 0;
    while (i > 0 && out[i - 1] == '\\')
        --i, ++slashes;
    if (slashes % 2)
        out += ' ';
}

} // namespace

// --- reading ---------------------------------------------------------------------------------

MathParts::MathParts(const QString& latex) : latex_(latex)
{
    root_ = cells(0);
    if (infix_)
        flatten(root_);
    if (at_ != latex_.size()) {  // (a } or an \end of nothing, a { never closed: no parts)
        nodes_.clear();
        root_ = add(Node::Row, 0);
        raw(root_, 0, int(latex_.size()));
        nodes_[root_].to = int(latex_.size());
    }
    // (those read that are no parts after all)
    std::vector<char> there(nodes_.size(), 0);
    std::vector<int> next{root_};
    while (!next.empty()) {
        const int i = next.back();
        next.pop_back();
        there[size_t(i)] = 1;
        next.insert(next.end(), nodes_[i].children.begin(), nodes_[i].children.end());
    }
    for (size_t i = 0; i < nodes_.size(); ++i)
        if (!there[i])
            nodes_[i] = {};
}

int MathParts::add(Node::Kind kind, int from)
{
    Node n;
    n.kind = kind;
    n.from = n.to = from;
    nodes_.push_back(n);
    return int(nodes_.size()) - 1;
}

void MathParts::raw(int node, int from, int to)
{
    if (to <= from)
        return;
    Piece p;
    p.from = from;
    p.to = to;
    nodes_[node].pieces.push_back(p);
}

void MathParts::put(int node, int child)
{
    Piece p;
    p.child = child;
    nodes_[node].pieces.push_back(p);
    nodes_[node].children.push_back(child);
    nodes_[child].parent = node;
}

void MathParts::space()
{
    while (at_ < latex_.size()) {
        if (latex_[at_] == '%')  // (up to the end of its line)
            while (at_ < latex_.size() && latex_[at_] != '\n')
                ++at_;
        else if (latex_[at_].isSpace())
            ++at_;
        else
            break;
    }
}

// The name of the command there; empty where there is none
QString MathParts::commandAt(int at) const
{
    if (at + 1 >= latex_.size() || latex_[at] != '\\')
        return {};
    int end = at + 1;
    while (end < latex_.size() && latex_[end].isLetter() && latex_[end].unicode() < 128)
        ++end;
    return latex_.mid(at + 1, std::max(1, end - at - 1));
}

// One thing of no parts
void MathParts::flatten(int node)
{
    auto& n = nodes_[node];
    const int from = n.from, to = n.to;
    n.pieces.clear();
    n.children.clear();
    n.kind = Node::Row;
    const int one = add(Node::Item, from);
    raw(one, from, to);
    nodes_[one].to = to;
    put(node, one);
}

int MathParts::cells(int depth)
{
    const int from = at_;
    const bool outer = std::exchange(infix_, false);
    int first = row(depth), table = -1, line = 0, column = 0;
    while (at_ < latex_.size()) {
        const int sign = at_;
        const auto name = commandAt(at_);
        const bool next = name == "\\" || name == "cr" || name == "newline";
        if (latex_[at_] != '&' && !next)
            break;
        if (table < 0) {
            table = add(Node::Table, from);
            put(table, first);
        }
        at_ += next ? int(name.size()) + 1 : 1;
        if (name == "\\") {  // \\*[2pt]
            if (at_ < latex_.size() && latex_[at_] == '*')
                ++at_;
            const int here = at_;
            space();
            if (const int close = at_ < latex_.size() && latex_[at_] == '[' ? int(latex_.indexOf(']', at_)) : -1; close > 0)
                at_ = close + 1;
            else
                at_ = here;
        }
        raw(table, sign, at_);
        line += next ? 1 : 0;
        column = next ? 0 : column + 1;
        const int cell = row(depth);
        nodes_[cell].line = line;
        nodes_[cell].column = column;
        put(table, cell);
        nodes_[table].to = at_;
    }
    const int all = table < 0 ? first : table;
    if (infix_ && depth > 0)
        flatten(all);
    if (depth > 0)
        infix_ = outer;
    return all;
}

int MathParts::row(int depth)
{
    const int r = add(Node::Row, at_);
    while (at_ < latex_.size()) {
        const int before = at_;
        space();
        raw(r, before, at_);
        const int one = item(depth, false);
        if (one < 0)
            break;
        put(r, one);
    }
    nodes_[r].to = at_;
    return r;
}

// The next thing of a row; -1 where the row ends. alone: an argument without { }: one sign, no scripts
int MathParts::item(int depth, bool alone)
{
    if (at_ >= latex_.size())
        return -1;
    const QChar c = latex_[at_];
    if (c == '}' || c == '&')
        return -1;
    int one = -1;
    if (c == '\\') {
        one = command(depth);
        if (one < 0)
            return -1;
    } else if (c == '{') {
        one = add(Node::Item, at_);
        argument(one, depth);
        nodes_[one].to = at_;
    } else if (c == '^' || c == '_') {
        one = add(Node::Item, at_);  // (scripts at nothing)
        nodes_[one].seen = false;
    } else {
        one = add(Node::Item, at_);
        const int from = at_;
        at_ += c.isHighSurrogate() && at_ + 1 < latex_.size() ? 2 : 1;
        auto digit = [&](int i) { return i < latex_.size() && latex_[i] >= '0' && latex_[i] <= '9'; };
        if (!alone && digit(from))  // a number
            while (digit(at_) || (at_ < latex_.size() && latex_[at_] == '.' && digit(at_ + 1)))
                ++at_;
        nodes_[one].seen = c != '~' && c != '$';
        raw(one, from, at_);
        nodes_[one].to = at_;
    }
    return alone ? one : scripts(one, depth);
}

// What is at a thing: primes, which are its own, and scripts, which make one thing with it
int MathParts::scripts(int base, int depth)
{
    int whole = -1, end = at_;
    while (true) {
        const int before = at_;
        space();
        const QChar c = at_ < latex_.size() ? latex_[at_] : QChar();
        const auto name = commandAt(at_);
        if (c == '\'' || c == QChar(0x2019)) {
            ++at_;
            if (whole < 0 && nodes_[base].children.empty()) {
                raw(base, before, at_);
                nodes_[base].to = at_;
            } else {
                if (whole < 0) {
                    whole = add(Node::Item, nodes_[base].from);
                    put(whole, base);
                    nodes_[base].base = true;
                }
                raw(whole, before, at_);
            }
        } else if (name == "limits" || name == "nolimits") {
            at_ += int(name.size()) + 1;
            if (whole < 0) {
                whole = add(Node::Item, nodes_[base].from);
                put(whole, base);
                nodes_[base].base = true;
            }
            raw(whole, before, at_);
        } else if (c == '^' || c == '_') {
            if (whole < 0) {
                whole = add(Node::Item, nodes_[base].from);
                put(whole, base);
                nodes_[base].base = true;
            }
            raw(whole, before, ++at_);
            argument(whole, depth);
        } else {
            at_ = before;
            break;
        }
        end = at_;
    }
    if (whole < 0)
        return base;
    nodes_[whole].to = end;
    return whole;
}

// An argument that is a formula, in { } or not
void MathParts::argument(int node, int depth, bool color)
{
    const int before = at_;
    space();
    raw(node, before, at_);
    auto brace = [&](int from, bool there, const QString& sign) {
        Piece p;
        p.from = from;
        p.to = there ? from + 1 : from;
        p.added = there ? QString() : sign;
        p.color = color;
        nodes_[node].pieces.push_back(p);
    };
    if (at_ < latex_.size() && latex_[at_] == '{') {
        brace(at_, true, {});
        ++at_;
        int inside = -1;
        if (depth >= kDeepest) {
            inside = add(Node::Row, at_);
            for (int open = 0; at_ < latex_.size(); ++at_) {
                if (latex_[at_] == '\\')
                    ++at_;
                else if (latex_[at_] == '{')
                    ++open;
                else if (latex_[at_] == '}' && open-- == 0)
                    break;
            }
            at_ = std::min<int>(at_, int(latex_.size()));
            nodes_[inside].to = at_;
            flatten(inside);
        } else {
            inside = cells(depth + 1);
        }
        put(node, inside);
        if (at_ < latex_.size() && latex_[at_] == '}')
            brace(at_++, true, {});
        else if (at_ < latex_.size())
            at_ = int(latex_.size()) + 1;  // (not to be read: see the constructor)
        return;
    }
    const int r = add(Node::Row, at_);
    nodes_[r].bare = true;
    brace(at_, false, "{");
    if (const int one = item(depth + 1, true); one >= 0)
        put(r, one);
    nodes_[r].to = at_;
    put(node, r);
    brace(at_, false, "}");
}

// An argument that is no formula: a length, words, a bracket after \big
void MathParts::rawArgument(int node)
{
    const int before = at_;
    space();
    if (at_ >= latex_.size() || latex_[at_] == '}' || latex_[at_] == '&') {
        at_ = before;
        return;
    }
    if (latex_[at_] == '{') {
        for (int open = 0; at_ < latex_.size(); ++at_) {
            if (latex_[at_] == '\\')
                ++at_;
            else if (latex_[at_] == '{')
                ++open;
            else if (latex_[at_] == '}' && --open == 0)
                break;
        }
        at_ = std::min<int>(at_ + 1, int(latex_.size()));
    } else if (const auto name = commandAt(at_); !name.isEmpty()) {
        at_ += int(name.size()) + 1;
        for (int i = mathArguments(name).first; i > 0; --i)
            rawArgument(node);
    } else {
        at_ += latex_[at_].isHighSurrogate() && at_ + 1 < latex_.size() ? 2 : 1;
    }
    // (what an inner one has put is written here as a whole)
    auto& pieces = nodes_[node].pieces;
    while (!pieces.empty() && pieces.back().child < 0 && pieces.back().from >= before)
        pieces.pop_back();
    raw(node, before, at_);
}

bool MathParts::optional(int node)
{
    const int before = at_;
    space();
    if (at_ < latex_.size() && latex_[at_] == '[') {
        int open = 0;
        for (int i = at_ + 1; i < latex_.size(); ++i) {
            if (latex_[i] == '\\') {
                ++i;
            } else if (latex_[i] == '{') {
                ++open;
            } else if (latex_[i] == '}' && --open < 0) {
                break;
            } else if (latex_[i] == ']' && open == 0) {
                at_ = i + 1;
                raw(node, before, at_);
                return true;
            }
        }
    }
    at_ = before;
    return false;
}

int MathParts::command(int depth)
{
    const auto name = commandAt(at_);
    if (name.isEmpty()) {  // (a \ at the end)
        const int one = add(Node::Item, at_);
        raw(one, at_, at_ + 1);
        nodes_[one].to = ++at_;
        return one;
    }
    if (name == "\\" || name == "cr" || name == "newline" || name == "end" || name == "right" || name == "middle")
        return -1;
    const int one = add(Node::Item, at_);
    const int from = at_;
    at_ += int(name.size()) + 1;
    auto done = [&] {
        nodes_[one].to = at_;
        return one;
    };
    if (depth >= kDeepest) {
        raw(one, from, at_);
        return done();
    }
    if (name == "left") {
        auto sign = [&] {  // the bracket after \left, \middle, \right
            space();
            if (const auto bracket = commandAt(at_); !bracket.isEmpty())
                at_ += int(bracket.size()) + 1;
            else if (at_ < latex_.size())
                ++at_;
        };
        sign();
        raw(one, from, at_);
        while (true) {
            put(one, cells(depth + 1));
            const int here = at_;
            const auto next = commandAt(at_);
            if (next != "middle" && next != "right") {
                at_ = int(latex_.size()) + 1;  // (never closed)
                return done();
            }
            at_ += int(next.size()) + 1;
            sign();
            raw(one, here, at_);
            if (next == "right")
                return done();
        }
    }
    if (name == "begin") {
        static const QRegularExpression called(R"(\s*\{([A-Za-z]+\*?)\})");
        const auto m = called.match(latex_, at_, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption);
        if (!m.hasMatch()) {
            at_ = int(latex_.size()) + 1;
            return done();
        }
        at_ = int(m.capturedEnd());
        raw(one, from, at_);
        nodes_[one].environment = true;
        const auto environment = m.captured(1);
        static const QSet<QString> placed{"array", "tabular", "aligned", "alignedat", "gathered", "split"};
        static const QSet<QString> given{"array", "tabular", "subarray", "alignat", "alignat*", "alignedat"};
        if (placed.contains(environment))
            optional(one);
        if (given.contains(environment))
            rawArgument(one);
        put(one, cells(depth + 1));
        const QString end = "\\end{" + environment + "}";
        const int here = at_;
        if (!QStringView(latex_).mid(std::min<int>(at_, int(latex_.size()))).startsWith(end)) {
            at_ = int(latex_.size()) + 1;
            return done();
        }
        at_ += int(end.size());
        raw(one, here, at_);
        return done();
    }
    if (name == "textcolor" || name == "fgcolor") {
        optional(one);
        rawArgument(one);
        nodes_[one].pieces.clear();
        raw(one, from, at_);
        nodes_[one].pieces.back().color = true;
        nodes_[one].color = true;
        argument(one, depth, true);
        return done();
    }
    if (name == "color") {
        optional(one);
        rawArgument(one);
        nodes_[one].pieces.clear();
        raw(one, from, at_);
        nodes_[one].pieces.back().color = true;
        nodes_[one].seen = false;
        return done();
    }
    if (infixes().contains(name))
        infix_ = true;
    if (const auto shape = shapes().value(name); !shape.isEmpty()) {
        raw(one, from, at_);
        for (QChar kind : shape) {
            if (kind == 'o') {
                optional(one);
            } else if (kind == 'r') {
                rawArgument(one);
            } else if (kind == 'c') {
                if (optional(one))
                    nodes_[one].pieces.back().model = true;
                rawArgument(one);
                nodes_[one].pieces.back().fill = true;
            } else {
                argument(one, depth);
            }
        }
        if (shape == "s") {
            const auto& inside = nodes_[nodes_[one].children.front()];
            if (inside.kind == Node::Row && std::count_if(inside.children.begin(), inside.children.end(), [&](int i) { return nodes_[i].seen; }) <= 1) {
                nodes_[one].children.clear();
                nodes_[one].pieces.clear();
                raw(one, from, at_);
            }
        }
        return done();
    }
    nodes_[one].seen = !unseen().contains(name);
    if ((name == "operatorname" || name == "hspace" || name == "vspace") && at_ < latex_.size() && latex_[at_] == '*')
        ++at_;
    if (name == "not") {
        rawArgument(one);
    } else if (name == "kern" || name == "hskip" || name == "mskip" || name == "mkern") {
        static const QRegularExpression length(R"(\s*-?[0-9.]*\s*[a-z]{2})");
        nodes_[one].seen = false;
        if (const auto m = length.match(latex_, at_, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption); m.hasMatch())
            at_ = int(m.capturedEnd());
    } else {
        const auto [count, options] = mathArguments(name);
        for (int i = 0; i < count; ++i) {
            if (options == i + 1)  // (before the first one, or after it)
                while (optional(one)) {}
            rawArgument(one);
        }
    }
    nodes_[one].pieces.clear();
    raw(one, from, at_);
    return done();
}

// --- writing ---------------------------------------------------------------------------------

// Source: as it was. Marked: each thing in a colour that is its number, to see where it is drawn.
void MathParts::write(int node, Write how, QString& out) const
{
    const auto& n = nodes_[node];
    const bool mine = how == Write::Marked && n.kind == Node::Item && n.seen && !n.base;
    if (mine)
        out += QString("\\textcolor{#%1}{").arg(node + 1, 6, 16, QChar('0'));
    if (n.color && how != Write::Source) {
        // its words alone; in { } where they are one thing: with scripts at them
        QString words;
        for (auto& p : n.pieces)
            if (p.child >= 0)
                write(p.child, how, words);
        const auto& inside = nodes_[n.children.front()];
        const bool one = inside.kind == Node::Row && inside.children.size() == 1;
        if (n.base && !(one && how == Write::Plain))
            words = "{" + words + "}";
        keepApart(out, words);
        out += words;
    } else {
        for (size_t i = 0; i < n.pieces.size(); ++i) {
            const auto& p = n.pieces[i];
            if (p.child >= 0) {
                write(p.child, how, out);
            } else if (!p.added.isEmpty()) {
                // (x^\textcolor{red}{ab} is x^{ab}; x^2 stays as it is)
                const auto& inside = nodes_[n.pieces[p.added == "{" ? i + 1 : i - 1].child];
                if (how == Write::Marked || (how == Write::Plain && !inside.children.empty() && nodes_[inside.children.front()].color))
                    out += p.added;
            } else if (p.fill && how == Write::Marked) {
                out += QString("{#%1}").arg(node + 1, 6, 16, QChar('0'));
            } else if ((!p.color || how == Write::Source) && !(p.model && how == Write::Marked)) {
                const auto text = latex_.mid(p.from, p.to - p.from);
                keepApart(out, text);
                out += text;
            }
        }
    }
    if (mine)
        out += '}';
}

int MathParts::firstSeen(int node, bool last) const
{
    const auto& c = nodes_[node].children;
    if (last) {
        for (auto it = c.rbegin(); it != c.rend(); ++it)
            if (nodes_[*it].seen)
                return *it;
    } else {
        for (int i : c)
            if (nodes_[i].seen)
                return i;
    }
    return -1;
}

void MathParts::writeColored(int node, const Range& part, const QString& color, QString& out, Range& at) const
{
    const auto& n = nodes_[node];
    auto touched = [&](int i) { return nodes_[i].from < part.to && nodes_[i].to > part.from; };
    auto text = [&](const Piece& p) {
        if (!p.added.isEmpty()) {  // (x^{\textcolor{red}{2}}: without the { } it is no LaTeX)
            const auto& inside = (&p)[p.added == "{" ? 1 : -1];
            if (!color.isEmpty() && touched(inside.child))
                out += p.added;
        } else {
            const auto s = latex_.mid(p.from, p.to - p.from);
            keepApart(out, s);
            out += s;
        }
    };
    auto within = [&](int i) { return nodes_[i].from >= part.from && nodes_[i].to <= part.to; };
    // in a row, those of the part one after another are in one \textcolor
    int first = -1, last = -1;
    if (n.kind == Node::Row)
        for (int i : n.children)
            if (nodes_[i].seen && within(i)) {
                first = first < 0 ? i : first;
                last = i;
            }
    bool inside = false;
    for (auto& p : n.pieces) {
        if (p.child >= 0 && p.child == first) {
            inside = true;
            const int before = int(out.size());
            if (!color.isEmpty())
                out += "\\textcolor{" + color + "}{";
            if (at.to < 0)
                at.from = before;
        }
        if (p.child < 0) {
            if (inside && p.color)
                continue;
            text(p);
        } else if (inside) {
            write(p.child, Write::Plain, out);
        } else if (touched(p.child) && !(nodes_[p.child].kind == Node::Item && nodes_[p.child].children.empty())) {
            writeColored(p.child, part, color, out, at);
        } else {
            QString s;
            write(p.child, Write::Source, s);
            keepApart(out, s);
            out += s;
        }
        if (p.child >= 0 && p.child == last && inside) {
            inside = false;
            if (!color.isEmpty())
                out += '}';
            at.to = int(out.size());
        }
    }
}

MathParts::Edited MathParts::colored(const Range& part, const QString& color) const
{
    // Out of the colour it is in: that is then of what is before it, and after it
    if (color.isEmpty()) {
        for (int i = int(nodes_.size()) - 1; i >= 0; --i) {
            const auto& n = nodes_[i];
            if (!n.color || n.children.empty())
                continue;
            const auto& words = nodes_[n.children.front()];
            if (words.from > part.from || words.to < part.to || words.kind != Node::Row)
                continue;
            const auto start = latex_.mid(n.pieces.front().from, n.pieces.front().to - n.pieces.front().from);
            auto piece = [&](int from, int to) {
                const auto s = latex_.mid(from, to - from);
                return s.trimmed().isEmpty() ? s : start + "{" + s + "}";
            };
            QString out = latex_.left(n.from);
            const bool braces = n.base || (n.parent >= 0 && nodes_[n.parent].bare);
            if (braces)
                out += '{';
            out += piece(words.from, part.from);
            const auto middle = latex_.mid(part.from, part.to - part.from);
            keepApart(out, middle);
            const int from = int(out.size());
            out += middle;
            const int to = int(out.size());
            const auto after = piece(part.to, words.to) + (braces ? "}" : "");
            out += after;
            const auto rest = latex_.mid(n.to);
            keepApart(out, rest);
            return MathParts(out + rest).colored({from, to}, color);
        }
    }
    Edited out;
    out.part = {0, -1};
    writeColored(root_, part, color, out.latex, out.part);
    if (out.part.to < 0)
        return {latex_, part};
    return out;
}

QString withoutColors(const QString& latex)
{
    if (!latex.contains(QLatin1String("color")))
        return latex;
    return MathParts(latex).plain().trimmed();
}

QString MathParts::plain() const
{
    QString out;
    write(root_, Write::Plain, out);
    return out;
}

QString MathParts::without(const Range& part) const
{
    QString out = latex_.left(part.from), after = latex_.mid(part.to);
    for (auto& n : nodes_)
        if (n.kind == Node::Row && n.bare && n.from == part.from && n.to == part.to)
            out += "{}";  // (all of an argument without { })
    // (no two spaces where it was)
    while (out.endsWith(' ') && after.startsWith(' '))
        after.remove(0, 1);
    keepApart(out, after);
    return (out + after).trimmed();
}

// --- where they are --------------------------------------------------------------------------

bool MathParts::locate(bool display, qreal pixelSize, qreal dpr)
{
    located_ = false;
    for (auto& n : nodes_) {
        n.own.clear();
        n.all = {};
    }
    // The same signs are drawn in the same order in colours or not; where each is, is told by the
    // formula as it is (in colours, its letters are a hair's breadth farther apart).
    QString marked;
    write(root_, Write::Marked, marked);
    const auto place = mathSigns(latex_, display, pixelSize, dpr, true);
    const auto whose = mathSigns(marked, display, pixelSize, dpr, false);
    if (place.empty() || place.size() != whose.size())
        return false;
    for (size_t i = 0; i < place.size(); ++i) {
        const int at = int(whose[i].color & 0xffffff) - 1;
        if (at < 0 || at >= int(nodes_.size()))
            continue;
        int to = at;
        while (!nodes_[to].children.empty() && nodes_[nodes_[to].children.front()].base)  // (what the scripts are at)
            to = nodes_[to].children.front();
        nodes_[to].own.push_back(place[i].rect);
        for (int up = to; up >= 0; up = nodes_[up].parent)
            nodes_[up].all |= place[i].rect;
    }
    return located_ = !nodes_[root_].all.isEmpty();
}

// A row is as high as all that is in its line
QRectF MathParts::lineOf(int row) const
{
    const auto& n = nodes_[row];
    if (n.parent < 0 || nodes_[n.parent].kind != Node::Table)
        return n.all;
    QRectF all;
    for (int i : nodes_[n.parent].children)
        if (nodes_[i].line == n.line)
            all |= nodes_[i].all;
    return all;
}

std::vector<int> MathParts::pathTo(const QPointF& p) const
{
    std::vector<int> path{root_};
    while (true) {
        const auto& n = nodes_[path.back()];
        int best = -1;
        std::pair<qreal, qreal> least{1e9, 1e9};
        auto consider = [&](int i, qreal a, qreal b) {
            if (std::pair(a, b) < least) {
                least = {a, b};
                best = i;
            }
        };
        for (int i : n.children) {
            const auto& c = nodes_[i];
            if (c.all.isEmpty())
                continue;
            if (n.kind == Node::Row) {
                consider(i, beside(c.all, p), away(c.all, p));
            } else if (n.kind == Node::Table) {
                const auto line = lineOf(i);
                consider(i, std::max({line.top() - p.y(), p.y() - line.bottom(), 0.0}), beside(c.all, p));
            } else {
                consider(i, away(c.all, p), 0);
            }
        }
        if (best < 0)
            return path;
        if (n.kind == Node::Item)
            for (auto& r : n.own)
                if (away(r, p) < least.first)
                    return path;
        path.push_back(best);
    }
}

// Its first or last sign; in the environment that is all of it
std::vector<int> MathParts::pathToEdge(bool end) const
{
    std::vector<int> path{root_};
    while (true) {
        const auto& n = nodes_[path.back()];
        std::vector<int> drawn;
        for (int i : n.children)
            if (!nodes_[i].all.isEmpty())
                drawn.push_back(i);
        if (drawn.empty())
            return path;
        const int next = end ? drawn.back() : drawn.front();
        path.push_back(next);
        const auto& c = nodes_[next];
        if (c.kind == Node::Item && !(c.environment && drawn.size() == 1))
            return path;
    }
}

std::optional<MathParts::Range> MathParts::between(std::optional<QPointF> from, std::optional<QPointF> to) const
{
    if (!located_)
        return std::nullopt;
    auto a = from ? pathTo(*from) : pathToEdge(false), b = to ? pathTo(*to) : pathToEdge(true);
    size_t same = 0;
    while (same < a.size() && same < b.size() && a[same] == b[same])
        ++same;
    const int common = a[same - 1];
    const auto& n = nodes_[common];
    auto whole = [&](int i) { return widened({nodes_[i].from, nodes_[i].to}); };
    if (n.kind == Node::Item) {
        if (n.children.empty()) {  // one sign: most of it, or a good deal
            const qreal least = std::min(n.all.width() / 3, 8.0);
            const qreal x0 = from ? from->x() : n.all.left(), x1 = to ? to->x() : n.all.right();
            const qreal passed = std::min(std::max(x0, x1), n.all.right()) - std::max(std::min(x0, x1), n.all.left());
            if (passed < least)
                return std::nullopt;
        }
        return whole(common);
    }
    if (same >= a.size() || same >= b.size())
        return std::nullopt;
    // The first one is first: in the order they are written in
    const auto& order = n.children;
    if (std::find(order.begin(), order.end(), b[same]) < std::find(order.begin(), order.end(), a[same])) {
        std::swap(a, b);
        std::swap(from, to);
    }
    // One at an end is of the part if its middle is passed; one made of parts, if it is touched
    auto passed = [&](int i, const std::optional<QPointF>& p, bool start) {
        if (!p)
            return true;
        const auto& c = nodes_[i];
        const qreal edge = std::min(3.0, c.all.width() / 4);
        const bool parts = !c.children.empty();
        const qreal left = parts ? c.all.right() - edge : c.all.center().x(), right = parts ? c.all.left() + edge : c.all.center().x();
        return start ? p->x() < left : p->x() > right;
    };
    if (n.kind == Node::Row) {
        auto first = std::find(order.begin(), order.end(), a[same]), last = std::find(order.begin(), order.end(), b[same]);
        auto seen = [&](int i) { return !nodes_[i].all.isEmpty(); };
        const bool one = first == last;
        if (!passed(*first, from, true)) {
            if (one)
                return std::nullopt;
            do
                ++first;
            while (first != last && !seen(*first));
        }
        if (!passed(*last, to, false)) {
            if (first == last)
                return std::nullopt;
            do
                --last;
            while (last != first && !seen(*last));
        }
        if (last < first || !seen(*first) || !seen(*last))
            return std::nullopt;
        return widened({nodes_[*first].from, nodes_[*last].to});
    }
    // From one cell to another
    auto edgeOf = [&](const std::vector<int>& path, const std::optional<QPointF>& p, bool start) {
        const auto& cell = nodes_[path[same]];
        if (same + 1 >= path.size())
            return start ? cell.from : cell.to;
        const int i = path[same + 1];
        const bool in = passed(i, p, start);
        return start ? (in ? nodes_[i].from : nodes_[i].to) : (in ? nodes_[i].to : nodes_[i].from);
    };
    Range out{edgeOf(a, from, true), edgeOf(b, to, false)};
    bool any = false;
    for (int cell : order)
        for (int i : nodes_[cell].children)
            any |= !nodes_[i].all.isEmpty() && nodes_[i].from >= out.from && nodes_[i].to <= out.to;
    if (!any)
        return std::nullopt;
    while (out.from < out.to && latex_[out.from].isSpace())
        ++out.from;
    while (out.to > out.from && latex_[out.to - 1].isSpace())
        --out.to;
    return widened(out);
}

// All that is seen in a \textcolor, in { } or between a \begin and its \end is that as a whole; and
// all that is seen of the formula, the formula
MathParts::Range MathParts::widened(Range part) const
{
    bool again = true;
    while (again) {
        again = false;
        for (int i = 0; i < int(nodes_.size()); ++i) {
            const auto& n = nodes_[i];
            if (n.kind == Node::Item || n.from > part.from || n.to < part.to)
                continue;
            int first = -1, last = -1;
            if (n.kind == Node::Row) {
                first = firstSeen(i, false);
                last = firstSeen(i, true);
            } else {
                for (int cell : n.children) {
                    if (first < 0)
                        first = firstSeen(cell, false);
                    if (const int l = firstSeen(cell, true); l >= 0)
                        last = l;
                }
            }
            if (first < 0 || nodes_[first].from < part.from || nodes_[last].to > part.to)
                continue;
            Range wider = part;
            if (i == root_) {
                wider = {0, int(latex_.size())};
            } else if (const auto& up = nodes_[n.parent]; up.kind == Node::Item && up.children.size() == 1) {
                const bool group = !up.pieces.empty() && up.pieces.front().child < 0 && up.pieces.front().to - up.pieces.front().from == 1 &&
                                   latex_[up.pieces.front().from] == '{';
                if (up.color || group || up.environment)
                    wider = {up.from, up.to};
            }
            if (wider.from < part.from || wider.to > part.to) {
                part = {std::min(part.from, wider.from), std::max(part.to, wider.to)};
                again = true;
                break;
            }
        }
    }
    return part;
}

std::optional<MathParts::Range> MathParts::around(int from, int to) const
{
    from = std::clamp(from, 0, int(latex_.size()));
    to = std::clamp(to, from, int(latex_.size()));
    while (from < to && latex_[from].isSpace())
        ++from;
    while (to > from && latex_[to - 1].isSpace())
        --to;
    if (from == to)
        return std::nullopt;
    int node = root_;
    while (true) {
        const auto& n = nodes_[node];
        std::vector<int> touched;
        for (int i : n.children)
            if (nodes_[i].from < to && nodes_[i].to > from)
                touched.push_back(i);
        if (n.kind == Node::Item && n.from == from && n.to == to)
            return widened({from, to});
        if (touched.size() == 1 && nodes_[touched[0]].from <= from && nodes_[touched[0]].to >= to) {
            node = touched[0];
            continue;
        }
        if (n.kind == Node::Item)  // (on more of it than one row, or on some of its name)
            return widened({n.from, n.to});
        if (touched.empty())
            return std::nullopt;
        if (n.kind == Node::Row)
            return widened({nodes_[touched.front()].from, nodes_[touched.back()].to});
        // cells: each end on whole things
        Range out{from, to};
        for (int cell : touched)
            for (int i : nodes_[cell].children)
                if (nodes_[i].from < to && nodes_[i].to > from)
                    out = {std::min(out.from, nodes_[i].from), std::max(out.to, nodes_[i].to)};
        return widened(out);
    }
}

bool MathParts::whole(const Range& part) const { return part.from <= 0 && part.to >= latex_.size(); }

QString MathParts::copied(const Range& part, bool* lines) const
{
    const auto text = latex_.mid(part.from, part.to - part.from);
    if (lines)
        *lines = false;
    auto touched = [&](int i) { return nodes_[i].from < part.to && nodes_[i].to > part.from; };
    int node = root_;
    while (true) {  // (as rects)
        const auto& n = nodes_[node];
        std::vector<int> found;
        for (int i : n.children)
            if (touched(i))
                found.push_back(i);
        if (found.empty())
            return text;
        const auto &first = nodes_[found.front()], &last = nodes_[found.back()];
        if (found.size() == 1 && !(part.from <= first.from && part.to >= first.to)) {
            node = found.front();
            continue;
        }
        if (n.kind != Node::Table || found.size() == 1)
            return text;
        if (first.line != last.line) {
            if (lines)
                *lines = true;
            return QString("& ").repeated(first.column) + text;
        }
        QString out;  // cells of one line: what is in them
        int at = part.from;
        for (auto& p : n.pieces)
            if (p.child < 0 && p.from >= part.from && p.to <= part.to) {
                out += latex_.mid(at, p.from - at);
                if (!out.isEmpty() && !out.back().isSpace())
                    out += ' ';
                at = p.to;
                while (at < part.to && latex_[at].isSpace())
                    ++at;
            }
        return (out + latex_.mid(at, part.to - at)).trimmed();
    }
}

std::vector<QRectF> MathParts::rects(const Range& part) const
{
    if (!located_)
        return {};
    auto touched = [&](int i) { return !nodes_[i].all.isEmpty() && nodes_[i].from < part.to && nodes_[i].to > part.from; };
    int node = root_;
    while (true) {
        const auto& n = nodes_[node];
        std::vector<int> found;
        for (int i : n.children)
            if (touched(i))
                found.push_back(i);
        if (found.empty())
            return {};
        const auto& one = nodes_[found.front()];
        if (found.size() == 1 && !one.children.empty() && !(part.from <= one.from && part.to >= one.to)) {
            node = found.front();
            continue;
        }
        if (n.kind == Node::Item)
            return {n.all};
        std::vector<QRectF> out;
        auto line = [&](int row, const QRectF& r) {
            const auto high = lineOf(row);
            out.push_back(QRectF(QPointF(r.left(), high.top()), QPointF(r.right(), high.bottom())));
        };
        if (n.kind == Node::Row) {
            QRectF r;
            for (int i : found)
                r |= nodes_[i].all;
            line(node, r);
            return out;
        }
        int last = -1;
        QRectF r;
        int row = -1;
        for (int cell : found) {
            if (nodes_[cell].line != last && !r.isEmpty()) {
                line(row, r);
                r = {};
            }
            last = nodes_[cell].line;
            row = cell;
            for (int i : nodes_[cell].children)
                if (touched(i))
                    r |= nodes_[i].all;
        }
        if (!r.isEmpty())
            line(row, r);
        return out;
    }
}

} // namespace on::gui
