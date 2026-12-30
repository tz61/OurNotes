#pragma once

#include <QColor>
#include <QFont>
#include <QQuickPaintedItem>

namespace on::mobile {

// Text with formulas in it ($…$, $$…$$), as a comment or a text box has them; as wide as it
// is made, as high as it needs.
class FormulaText : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString text MEMBER text_ WRITE setText NOTIFY changed)
    Q_PROPERTY(QColor color MEMBER color_ WRITE setColor NOTIFY changed)
    Q_PROPERTY(qreal pixelSize MEMBER pixelSize_ WRITE setPixelSize NOTIFY changed)
    Q_PROPERTY(int weight MEMBER weight_ WRITE setWeight NOTIFY changed)  // of its words: Font.Medium...
    Q_PROPERTY(QString error READ error NOTIFY changed)  // of a formula alone: what LaTeX does not take
public:
    explicit FormulaText(QQuickItem* parent = nullptr);
    void setText(const QString& text);
    void setColor(const QColor& color);
    void setPixelSize(qreal size);
    void setWeight(int weight);
    QString error() const { return error_; }
    void paint(QPainter* p) override;

signals:
    void changed();

protected:
    void geometryChange(const QRectF& now, const QRectF& before) override;

private:
    void measure();
    qreal draw(QPainter* p) const;
    QString text_, error_;
    QColor color_;
    qreal pixelSize_ = 16;
    int weight_ = QFont::Normal;
};

} // namespace on::mobile
