#include "gui/note_numbers.h"

#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextList>
#include <QTextTable>

#include <vector>

#include "core/formula_tag.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/math_render.h"
#include "gui/note_html.h"

namespace on::gui {

namespace {

struct Displayed {
    int at = 0;
    FormulaTag tag;
    bool open = false;  // its source is
};

// $…$ and nothing else, in a paragraph of the note's text
bool aloneInItsLine(const QTextBlock& block)
{
    if (block.length() != 2 || block.textList() || block.text() != QString(QChar::ObjectReplacementCharacter))
        return false;
    const auto bf = block.blockFormat();
    return block.begin().fragment().charFormat().toImageFormat().name().startsWith(QLatin1String("math:i:")) && !bf.hasProperty(kCaptionProperty) &&
           bf.headingLevel() == 0 && !bf.nonBreakableLines() && !qobject_cast<QTextTable*>(block.document()->frameAt(block.position()));
}

// Those of the note, from the top
std::vector<Displayed> displayed(const QTextDocument* doc)
{
    std::vector<Displayed> out;
    for (auto block = doc->begin(); block.isValid(); block = block.next()) {
        QString latex;
        if (canHaveNumber(block)) {
            parseMathResourceName(block.begin().fragment().charFormat().toImageFormat().name(), &latex, nullptr);
            out.push_back({block.position(), readFormulaTag(ss(latex))});
            continue;
        }
        for (auto it = block.begin(); !it.atEnd(); ++it)
            if (it.fragment().charFormat().hasProperty(kMathSourceProperty)) {
                out.push_back({it.fragment().position(), {}, true});
                break;
            }
    }
    return out;
}

void set(QTextCursor& step, int at, const FormulaTag& tag)
{
    QTextCursor c = step;  // (of the same edit block)
    c.setPosition(at);
    c.setPosition(at + 1, QTextCursor::KeepAnchor);
    auto f = c.charFormat().toImageFormat();
    auto latex = qs(withFormulaTag(tag));
    const bool display = tag.tagged || isDisplayedFormula(c.block());
    if (tag.tagged && aloneInItsLine(c.block())) {  // (as large as it is there without being told)
        static const QRegularExpression large(R"(^\s*\\displaystyle(?![A-Za-z])\s*)");
        latex.remove(large);
        auto bf = c.blockFormat();
        bf.setAlignment(Qt::AlignHCenter);
        c.setBlockFormat(bf);
    }
    f.setName(mathResourceName(latex, display));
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

bool countFormulas(QTextDocument* doc, const std::function<QTextCursor()>& step)
{
    int number = 0;
    std::vector<std::pair<int, FormulaTag>> wrong;
    bool open = false;
    for (auto& one : displayed(doc)) {
        open = open || one.open;
        if (one.tag.counted && one.tag.number != std::to_string(++number))
            wrong.push_back({one.at, counted(one.tag, number)});
    }
    if (wrong.empty() || open)
        return false;
    auto c = step();
    for (auto& [at, tag] : wrong)
        set(c, at, tag);
    return true;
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

bool canHaveNumber(const QTextBlock& block) { return isDisplayedFormula(block) || aloneInItsLine(block); }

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
