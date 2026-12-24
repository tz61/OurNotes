#include "gui/shortcuts_window.h"

#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QGridLayout>
#include <QLabel>
#include <QPainter>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>

#include "core/util.h"
#include "gui/close_shortcut.h"
#include "gui/common.h"

extern const unsigned char on_shortcuts_json[];
extern const std::size_t on_shortcuts_json_size;

namespace on::gui {

namespace {

// "Ctrl+Shift+T / Ctrl+W" as keys: alternatives, each the keys held together
QList<QStringList> chords(const QString& keys)
{
    QList<QStringList> out;
    for (auto& alternative : keys.split(" / ")) {
        auto chord = alternative == "+" ? QStringList{"+"} : alternative.split('+');
#ifdef Q_OS_MACOS
        const bool tab = chord.contains("Tab");  // (⌘Tab is the system's)
        for (auto& key : chord)
            key = key == "Ctrl" ? (tab ? "\u2303" : "\u2318") : key == "Shift" ? "\u21e7" : key == "Alt" ? "\u2325" : key;
        if (chord == QStringList{"F11"})
            chord = {"\u2303", "\u2318", "F"};
#endif
        out << chord;
    }
    return out;
}

// Keys drawn as on a keyboard
class KeyCaps : public QWidget {
public:
    KeyCaps(const QString& keys, QWidget* parent) : QWidget(parent), chords_(chords(keys))
    {
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setAccessibleName(keys);
    }
    QSize sizeHint() const override { return {int(std::ceil(draw(nullptr))), capHeight() + 2}; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        draw(&p);
    }

private:
    QFont keyFont() const
    {
        auto f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        if (font().pointSizeF() > 0)
            f.setPointSizeF(font().pointSizeF() * 0.92);
        return f;
    }
    int capHeight() const { return QFontMetrics(keyFont()).height() + 6; }
    // Draws it (or only measures); returns how wide it is
    qreal draw(QPainter* p) const
    {
        const QFontMetricsF caps(keyFont()), words(font());
        const qreal h = capHeight();
        const QColor ink = palette().color(QPalette::WindowText);
        QColor soft = ink, edge = ink, face = ink;
        soft.setAlphaF(0.55f);
        edge.setAlphaF(0.3f);
        face.setAlphaF(0.07f);
        auto between = [&](qreal x, const QString& text) {
            const qreal w = words.horizontalAdvance(text) + 6;
            if (p) {
                p->setFont(font());
                p->setPen(soft);
                p->drawText(QRectF(x, 0, w, h), Qt::AlignCenter, text);
            }
            return x + w;
        };
        qreal x = 0;
        for (int i = 0; i < chords_.size(); ++i) {
            if (i > 0)
                x = between(x, "/");
            for (int k = 0; k < chords_[i].size(); ++k) {
                if (k > 0)
                    x = between(x, "+");
                const auto& key = chords_[i][k];
                const qreal w = std::max(h, caps.horizontalAdvance(key) + 12);
                if (p) {
                    QRectF cap(x + 0.5, 0.5, w - 1, h - 1);
                    p->setPen(edge);
                    p->setBrush(face);
                    p->drawRoundedRect(cap, 4, 4);
                    p->drawLine(QPointF(cap.left() + 3, cap.bottom() + 1), QPointF(cap.right() - 3, cap.bottom() + 1));
                    p->setFont(keyFont());
                    p->setPen(ink);
                    p->drawText(cap, Qt::AlignCenter, key);
                }
                x += w;
            }
        }
        return x;
    }

    QList<QStringList> chords_;
};

} // namespace

ShortcutsWindow::ShortcutsWindow(QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Keyboard Shortcuts"));
    auto* page = new QWidget;
    auto* columns = new QHBoxLayout(page);
    columns->setSpacing(36);
    columns->setContentsMargins(16, 12, 16, 12);
    const auto sections = Json::parse(on_shortcuts_json, on_shortcuts_json + on_shortcuts_json_size);
    std::size_t rows = 0, before = 0;
    for (auto& s : sections)
        rows += s["keys"].size() + 2;
    QGridLayout* grid = nullptr;
    for (auto& s : sections) {
        if (!grid || (columns->count() == 1 && before >= rows / 2 - 4)) {  // (two columns, about as long)
            grid = new QGridLayout;
            grid->setHorizontalSpacing(14);
            grid->setVerticalSpacing(5);
            grid->setColumnStretch(1, 1);
            auto* column = new QVBoxLayout;
            column->addLayout(grid);
            column->addStretch();
            columns->addLayout(column, 1);
        }
        int row = grid->rowCount();
        auto* title = new QLabel(qs(jstr(s, "title")), page);
        QFont bold = title->font();
        bold.setBold(true);
        title->setFont(bold);
        title->setContentsMargins(0, grid->count() > 0 ? 14 : 0, 0, 3);
        grid->addWidget(title, row++, 0, 1, 2);
        for (auto& k : s["keys"]) {
            grid->addWidget(new KeyCaps(qs(k[0].get<std::string>()), page), row, 0, Qt::AlignLeft | Qt::AlignVCenter);
            auto* what = new QLabel(qs(k[1].get<std::string>()), page);
            what->setTextFormat(Qt::PlainText);
            grid->addWidget(what, row++, 1, Qt::AlignVCenter);
        }
        before += s["keys"].size() + 2;
    }

    auto* scroll = new QScrollArea(this);
    scroll->setWidget(page);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* v = new QVBoxLayout(this);
    v->addWidget(scroll, 1);
    auto* foot = new QHBoxLayout;
    auto* hint = new QLabel(tr("Keys without Ctrl work while the page or the list has the keyboard; in a note, a comment or a "
                               "field they are text."),
                            this);
    hint->setWordWrap(true);
    hint->setForegroundRole(QPalette::PlaceholderText);
    foot->addWidget(hint, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    foot->addWidget(buttons);
    v->addLayout(foot);
    // all of it, where the screen has the room
    const QSize all = page->sizeHint() + QSize(scroll->verticalScrollBar()->sizeHint().width() + 24, 90);
    const QSize room = screen() ? screen()->availableSize() * 0.92 : all;
    resize(all.boundedTo(room));
}

} // namespace on::gui
