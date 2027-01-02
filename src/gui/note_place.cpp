#include "gui/note_place.h"

#include <QTextBlock>
#include <QTextDocument>

#include <algorithm>

#include "core/formula_tag.h"
#include "core/library.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/math_render.h"

namespace on::gui {

namespace {

constexpr int kWords = 60;

// How a paragraph begins, its formulas as they are written: many are nothing but one. Not their
// numbers, which change with those before them.
QString beginningOf(const QTextBlock& block)
{
    QString out;
    for (auto it = block.begin(); !it.atEnd() && out.size() < kWords; ++it) {
        const auto name = it.fragment().charFormat().toImageFormat().name();
        QString latex;
        if (parseMathResourceName(name, &latex, nullptr))
            out += '$' + qs(withoutFormulaTag(ss(latex))) + '$';
        else
            out += it.fragment().text();
    }
    out = out.simplified().left(kWords);
    if (!out.isEmpty() && out.back().isHighSurrogate())
        out.chop(1);
    return out;
}

// The heading it is under, or is
QString headingOver(QTextBlock block)
{
    while (block.isValid() && block.blockFormat().headingLevel() == 0)
        block = block.previous();
    return beginningOf(block);
}

} // namespace

Json notePlaceAt(const QTextDocument* doc, int position)
{
    auto block = doc->findBlock(position);
    if (position <= 0 || !block.isValid())
        return Json{{"block", 0}};
    int letter = position - block.position();
    while (beginningOf(block).isEmpty() && block.next().isValid()) {  // (an empty line is like any other)
        block = block.next();
        letter = 0;
    }
    return Json{{"block", block.blockNumber()}, {"heading", ss(headingOver(block))}, {"words", ss(beginningOf(block))}, {"letter", letter}};
}

int positionOfNotePlace(const QTextDocument* doc, const Json& place)
{
    if (!place.is_object())
        return 0;
    const int number = int(std::clamp<int64_t>(jint(place, "block"), 0, doc->blockCount() - 1));
    const auto words = jqs(place, "words");
    if (words.isEmpty())
        return 0;
    const auto heading = jqs(place, "heading");
    const auto there = doc->findBlockByNumber(number);
    // the nearest that begins so, under that heading if one does; none (it was written anew): the one
    // that has its number
    QTextBlock found;
    bool under = false;
    auto look = [&](const QTextBlock& block) {
        if (under || !block.isValid() || beginningOf(block) != words)
            return;
        under = headingOver(block) == heading;
        if (under || !found.isValid())
            found = block;
    };
    for (auto up = there, down = there; !under && (up.isValid() || down.isValid());) {
        look(down);
        look(up);
        up = up.isValid() ? up.previous() : up;
        down = down.isValid() ? down.next() : down;
    }
    if (!found.isValid())
        found = there;
    return found.position() + int(std::clamp<int64_t>(jint(place, "letter"), 0, found.length() - 1));
}

void keepNotePlace(int64_t libraryId, const QString& key, const QTextDocument* doc, int position)
{
    auto& lib = AppContext::get().library();
    if (key.isEmpty() || !doc || !lib.item(libraryId, ss(key)))
        return;
    const auto name = kNotePlacePrefix + ss(key);
    const auto place = notePlaceAt(doc, position);
    if (jint(place, "block") == 0 && jint(place, "letter") == 0 && lib.setting(libraryId, name).is_null())
        return;  // (at its beginning, where each opens)
    lib.setSetting(libraryId, name, place);
}

int keptNotePlace(int64_t libraryId, const QString& key, const QTextDocument* doc)
{
    return key.isEmpty() || !doc ? 0 : positionOfNotePlace(doc, AppContext::get().library().setting(libraryId, kNotePlacePrefix + ss(key)));
}

} // namespace on::gui
