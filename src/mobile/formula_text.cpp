#include "mobile/formula_text.h"

#include <QFont>
#include <QPainter>
#include <QQuickWindow>

#include "gui/math_render.h"
#include "gui/math_text.h"

namespace on::mobile {

FormulaText::FormulaText(QQuickItem* parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
}

void FormulaText::setText(const QString& text)
{
    if (text == text_)
        return;
    text_ = text;
    error_.clear();
    if (auto runs = gui::mathTextRuns(text); runs.size() == 1 && runs[0].kind != gui::MathTextRun::Text)
        error_ = gui::renderMath(runs[0].text, runs[0].kind == gui::MathTextRun::Display, pixelSize_, color_, 1).error;
    measure();
}

void FormulaText::setColor(const QColor& color)
{
    if (color == color_)
        return;
    color_ = color;
    update();
    emit changed();
}

void FormulaText::setPixelSize(qreal size)
{
    if (size == pixelSize_ || size <= 0)
        return;
    pixelSize_ = size;
    measure();
}

void FormulaText::setWeight(int weight)
{
    if (weight == weight_)
        return;
    weight_ = weight;
    measure();
}

void FormulaText::geometryChange(const QRectF& now, const QRectF& before)
{
    QQuickPaintedItem::geometryChange(now, before);
    if (now.width() != before.width())
        measure();
}

void FormulaText::measure()
{
    setImplicitHeight(text_.isEmpty() || width() <= 0 ? 0 : std::ceil(draw(nullptr)));
    update();
    emit changed();
}

qreal FormulaText::draw(QPainter* p) const
{
    QFont font;
    font.setPixelSize(qRound(pixelSize_));
    font.setWeight(QFont::Weight(weight_));
    return gui::drawMathText(p, QRectF(0, 0, width(), 100000), text_, font, color_,
                             window() ? window()->effectiveDevicePixelRatio() : 1);
}

void FormulaText::paint(QPainter* p)
{
    if (!text_.isEmpty())
        draw(p);
}

} // namespace on::mobile
