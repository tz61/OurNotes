#include "gui/note_numbers.h"

#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextList>
#include <QTextTable>

#include <algorithm>
#include <map>
#include <set>
#include <vector>

#include "core/formula_tag.h"
#include "core/library.h"
#include "core/links.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/math_render.h"
#include "gui/note_html.h"
#include "gui/note_marks.h"

namespace on::gui {

// $…$ and nothing else, in a paragraph of the note's text
bool isAloneInline(const QTextBlock& block)
{
    if (block.length() != 2 || block.textList() || block.text() != QString(QChar::ObjectReplacementCharacter))
        return false;
    const auto bf = block.blockFormat();
    return block.begin().fragment().charFormat().toImageFormat().name().startsWith(QLatin1String("math:i:")) && !bf.hasProperty(kCaptionProperty) &&
           bf.headingLevel() == 0 && !bf.nonBreakableLines() && !qobject_cast<QTextTable*>(block.document()->frameAt(block.position()));
}

namespace {

struct Displayed {
    int at = 0;
    FormulaTag tag;
    bool open = false;  // its source is
    std::string latex;  // as it is written
};

// Those of the note, from the top
std::vector<Displayed> displayed(const QTextDocument* doc)
{
    std::vector<Displayed> out;
    for (auto block = doc->begin(); block.isValid(); block = block.next()) {
        QString latex;
        if (canHaveNumber(block)) {
            parseMathResourceName(block.begin().fragment().charFormat().toImageFormat().name(), &latex, nullptr);
            out.push_back({block.position(), readFormulaTag(ss(latex)), false, ss(latex)});
            continue;
        }
        for (auto it = block.begin(); !it.atEnd(); ++it)
            if (it.fragment().charFormat().hasProperty(kMathSourceProperty)) {
                out.push_back({it.fragment().position(), {}, true, {}});
                break;
            }
    }
    return out;
}

// (displayed: made one that is, whatever its number)
void set(QTextCursor& step, int at, const FormulaTag& tag, bool displayed = false)
{
    QTextCursor c = step;  // (of the same edit block)
    c.setPosition(at);
    c.setPosition(at + 1, QTextCursor::KeepAnchor);
    auto f = c.charFormat().toImageFormat();
    auto latex = qs(withFormulaTag(tag));
    const bool becomes = isAloneInline(c.block()) && (tag.tagged || displayed);
    if (becomes) {  // (as large as it is there without being told)
        static const QRegularExpression large(R"(^\s*\\displaystyle(?![A-Za-z])\s*)");
        latex.remove(large);
        auto bf = c.blockFormat();
        bf.setAlignment(Qt::AlignHCenter);
        c.setBlockFormat(bf);
    }
    f.setName(mathResourceName(latex, becomes || isDisplayedFormula(c.block())));
    f.setToolTip(latex);
    c.setCharFormat(f);
}

FormulaTag counted(FormulaTag tag, int number)
{
    tag.bare = tag.bare && tag.counted;
    tag.tagged = tag.counted = true;
    tag.number = std::to_string(number);
    return tag;
}

} // namespace

static QString noteLink(const QTextDocument* doc) { return doc->property(kNoteLinkProperty).toString(); }

namespace {

struct Said {
    int from = 0, to = 0;
    QString text, url;
};

// The links in it to formulas (whose formats are looked through first: most notes have none)
std::vector<Said> references(const QTextDocument* doc)
{
    std::vector<Said> out;
    auto refers = [](const QTextFormat& f) {
        return f.isCharFormat() && f.hasProperty(QTextFormat::AnchorHref) && f.property(QTextFormat::AnchorHref).toString().contains(QLatin1String("?formula="));
    };
    const auto formats = doc->allFormats();
    if (std::none_of(formats.begin(), formats.end(), refers))
        return out;
    for (auto block = doc->begin(); block.isValid(); block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto fragment = it.fragment();
            if (!refers(fragment.charFormat()))
                continue;
            const auto url = fragment.charFormat().anchorHref();
            const int from = fragment.position(), to = from + fragment.length();
            if (!out.empty() && out.back().to == from && out.back().url == url)
                out.back().to = to, out.back().text += fragment.text();
            else
                out.push_back({from, to, fragment.text(), url});
        }
    return out;
}

} // namespace

bool countFormulas(QTextDocument* doc, const std::function<QTextCursor()>& step, bool others)
{
    int number = 0;
    std::vector<std::pair<int, FormulaTag>> wrong;
    std::map<std::string, QString> numbers;  // by their names
    for (auto& one : displayed(doc)) {
        if (one.open)
            return false;
        auto tag = one.tag;
        if (tag.counted)
            tag = counted(tag, ++number);
        const auto shown = qs(shownFormulaNumber(tag));
        if (!tag.name.empty() && !numbers.emplace(tag.name, shown).second)
            tag.name.clear();  // (a copy: what is referred to is the first)
        if (tag.tagged && withFormulaTag(tag) != one.latex)  // (its number at its end as well)
            wrong.push_back({one.at, tag});
    }
    const auto self = parseItemLink(ss(noteLink(doc)));
    auto said = references(doc);
    said.erase(std::remove_if(said.begin(), said.end(), [&](Said& one) {
        const auto link = parseItemLink(ss(one.url));
        if (!link || link->formula.empty())
            return true;
        QString now = kFormulaGone;
        if (self && link->library == self->library && link->key == self->key) {
            if (auto it = numbers.find(link->formula); it != numbers.end())
                now = it->second;
        } else {
            auto* ctx = others ? AppContext::tryGet() : nullptr;
            const auto target = ctx ? linkTarget(ctx->library(), *link) : std::nullopt;
            if (!target)
                return true;
            if (auto there = formulaNumberIn(jstr(target->item, "note"), link->formula); !there.empty())
                now = qs(there);
        }
        const auto words = qs(referenceWords(ss(one.text), ss(now)));
        const bool right = one.text == words;
        one.text = words;
        return right;
    }), said.end());
    if (wrong.empty() && said.empty())
        return false;
    auto c = step();
    for (auto& [at, tag] : wrong)
        set(c, at, tag);
    for (auto it = said.rbegin(); it != said.rend(); ++it) {  // (from the last: what is before it stays where it is)
        QTextCursor words = c;
        words.setPosition(it->from + 1);
        const auto format = words.charFormat();
        words.setPosition(it->from);
        words.setPosition(it->to, QTextCursor::KeepAnchor);
        words.insertText(it->text, format);
    }
    return true;
}

void setNoteLink(QTextDocument* doc, int64_t libraryId, const QString& key)
{
    auto* ctx = AppContext::tryGet();
    const auto info = ctx && !key.isEmpty() ? ctx->library().library(libraryId) : std::nullopt;
    ItemLink link;
    if (info) {
        link.library = info->uid;
        link.key = ss(key);
    }
    doc->setProperty(kNoteLinkProperty, info ? qs(itemLinkUrl(link)) : QString());
}

std::vector<NoteFormula> formulasOf(const QTextDocument* doc)
{
    std::vector<NoteFormula> out;
    for (auto& one : displayed(doc))
        if (!one.open)
            out.push_back({one.at, qs(one.tag.body), qs(shownFormulaNumber(one.tag))});
    return out;
}

QString linkToFormula(QTextCursor& step, int at)
{
    auto* doc = step.document();
    auto link = parseItemLink(ss(noteLink(doc)));
    if (!link)
        return {};
    for (auto& one : displayed(doc)) {
        if (one.at != at || one.open)
            continue;
        auto tag = one.tag.tagged ? one.tag : counted(one.tag, 0);
        if (tag.name.empty())
            tag.name = newFormulaName();
        if (withFormulaTag(tag) != withFormulaTag(one.tag))
            set(step, at, tag);
        countFormulas(doc, [&] { return step; });
        link->formula = tag.name;
        return qs(itemLinkUrl(*link));
    }
    return {};
}

QString linkToHeading(const QTextDocument* doc, const QString& words)
{
    auto link = parseItemLink(ss(noteLink(doc)));
    if (!link || words.trimmed().isEmpty())
        return {};
    link->heading = ss(words.simplified());
    return qs(itemLinkUrl(*link));
}

bool isPlaceHere(const QTextDocument* doc, const QString& url)
{
    const auto link = parseItemLink(ss(url)), self = parseItemLink(ss(noteLink(doc)));
    return link && self && link->library == self->library && link->key == self->key && (!link->formula.empty() || !link->heading.empty());
}

int placeOfLink(const QTextDocument* doc, const QString& url)
{
    const auto link = parseItemLink(ss(url));
    if (!link)
        return -1;
    if (!link->formula.empty())
        for (auto& one : displayed(doc))
            if (!one.open && one.tag.name == link->formula)
                return one.at;
    if (!link->heading.empty()) {
        // (the very words, or else but for capitals and the like)
        const auto headings = noteHeadings(const_cast<QTextDocument*>(doc));
        for (bool exactly : {true, false})
            for (auto& h : headings)
                if (h.text.compare(qs(link->heading), exactly ? Qt::CaseSensitive : Qt::CaseInsensitive) == 0)
                    return h.position;
    }
    return -1;
}

QString wordsOfPlace(const QTextDocument* doc, const QString& url)
{
    const auto link = parseItemLink(ss(url));
    if (!link || (link->formula.empty() && link->heading.empty()))
        return {};
    if (!link->heading.empty())
        return qs(link->heading);
    if (isPlaceHere(doc, url)) {
        for (auto& one : displayed(doc))
            if (!one.open && one.tag.name == link->formula)
                return qs(shownFormulaNumber(one.tag));
        return {};
    }
    auto* ctx = AppContext::tryGet();
    const auto target = ctx ? linkTarget(ctx->library(), *link) : std::nullopt;
    return target ? qs(formulaNumberIn(jstr(target->item, "note"), link->formula)) : QString();
}

void dropKnownNames(QTextDocument* pasted, const QTextDocument* into)
{
    std::set<std::string> known;
    for (auto& one : displayed(into))
        if (!one.tag.name.empty())
            known.insert(one.tag.name);
    QTextCursor step(pasted);
    for (auto& one : displayed(pasted))
        if (!one.open && known.count(one.tag.name)) {
            auto tag = one.tag;
            tag.name.clear();
            set(step, one.at, tag);
        }
}

bool setFormulaNumbered(QTextCursor& step, int at, bool on)
{
    for (auto& one : displayed(step.document())) {
        if (one.at != at || one.open)
            continue;
        if (on ? !one.tag.counted : one.tag.tagged)
            set(step, at, on ? counted(one.tag, 0) : FormulaTag{one.tag.body});
        return true;
    }
    return false;
}

bool canHaveNumber(const QTextBlock& block) { return isDisplayedFormula(block) || isAloneInline(block); }

bool displayIfAlone(QTextCursor& step, const QTextBlock& block)
{
    if (!isAloneInline(block))
        return false;
    QString latex;
    parseMathResourceName(block.begin().fragment().charFormat().toImageFormat().name(), &latex, nullptr);
    set(step, block.position(), readFormulaTag(ss(asNewFormula(latex, true))), true);
    return true;
}

int setFormulasNumbered(QTextCursor& step, bool on)
{
    int changed = 0;
    for (auto& one : displayed(step.document()))
        if (!one.open && (on ? !one.tag.tagged : one.tag.counted)) {
            set(step, one.at, on ? counted(one.tag, 0) : FormulaTag{one.tag.body});
            ++changed;
        }
    return changed;
}

FormulaNumbers formulaNumbers(const QTextDocument* doc)
{
    FormulaNumbers out;
    for (auto& one : displayed(doc))
        if (!one.open)
            ++(one.tag.counted ? out.counted : one.tag.tagged ? out.written : out.without);
    return out;
}

bool numbersNewFormulas()
{
    auto* ctx = AppContext::tryGet();
    const auto on = ctx ? ctx->config().get("/notes/numberFormulas", false) : Json(false);
    return on.is_boolean() && on.get<bool>();
}

void setNumbersNewFormulas(bool on)
{
    auto& config = AppContext::get().config();
    config.set("/notes/numberFormulas", on);
    config.save();
}

QString asNewFormula(const QString& latex, bool display)
{
    if (!display || !numbersNewFormulas() || readFormulaTag(ss(latex)).tagged)
        return latex;
    return qs(withFormulaTag({ss(latex), {}, true, true}));
}

} // namespace on::gui
