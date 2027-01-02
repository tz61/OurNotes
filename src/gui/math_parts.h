#pragma once

#include <QPointF>
#include <QRectF>
#include <QString>

#include <optional>
#include <vector>

namespace on::gui {

// A formula's LaTeX read as what it is made of: signs in rows, rows in fractions, roots, scripts,
// brackets and cells. A part of a formula is some of these one after another in a row (or of rows
// and cells one after another), and so LaTeX by itself: never half a fraction.
class MathParts {
public:
    // Places in the LaTeX
    struct Range {
        int from = 0, to = 0;
        bool operator==(const Range& o) const { return from == o.from && to == o.to; }
    };

    // Its number (\tag) is none of its parts: places are those without it, and what is written has
    // it again at the end.
    explicit MathParts(const QString& latex);
    const QString& latex() const { return latex_; }  // (without it)

    // Finds out where each is in the formula's image (see renderMath); false: it cannot be told.
    bool locate(bool display, qreal pixelSize, qreal dpr);
    // What is selected from one point of the image to another, whichever is first: what is passed, in
    // the smallest thing that has it all. Without a point: from its start, up to its end. Nothing
    // where no sign is passed.
    std::optional<Range> between(std::optional<QPointF> from, std::optional<QPointF> to) const;
    // Where a part is in the image: a rectangle for each of its lines
    std::vector<QRectF> rects(const Range& part) const;

    // The part that holds these places, as small as it can be
    std::optional<Range> around(int from, int to) const;
    bool whole(const Range& part) const;  // all that is seen of it
    // The part as LaTeX by itself. `lines`: it is several, aligned as they are here, and not
    // something in a line.
    QString copied(const Range& part, bool* lines = nullptr) const;

    struct Edited {
        QString latex;
        Range part;  // the same part there
    };
    // The part in a colour, in place of those it has; "": in none of its own
    Edited colored(const Range& part, const QString& color) const;
    QString without(const Range& part) const;
    QString plain() const;  // without any colours

private:
    Edited coloredBody(const Range& part, const QString& color) const;
    struct Piece {
        int child = -1;
        int from = 0, to = 0;  // (of the LaTeX, where it is no child)
        QString added;         // (a { around an argument that has none)
        bool color = false;    // \textcolor{red}, and the { } of its words
        bool fill = false;     // the colour of a box
        bool model = false;    // [HTML] before one
    };
    struct Node {
        enum Kind { Row, Item, Table } kind = Item;
        int from = 0, to = 0, parent = -1;
        bool seen = true;      // no space, no \displaystyle
        bool color = false;    // \textcolor{...}{...}
        bool base = false;     // what scripts are at: drawn with them, not in a colour of its own
        bool bare = false;     // (a row) an argument without { }
        bool environment = false;
        int line = 0, column = 0;  // (a row) of a table
        std::vector<Piece> pieces;
        std::vector<int> children;
        std::vector<QRectF> own;  // what is drawn of it that is none of its children's
        QRectF all;
    };
    enum class Write { Source, Marked, Plain };  // (Plain: without its colours)

    // reading
    int add(Node::Kind kind, int from);
    void raw(int node, int from, int to);
    void put(int node, int child);
    int cells(int depth);
    int row(int depth);
    int item(int depth, bool alone);
    int command(int depth);
    int scripts(int base, int depth);
    void argument(int node, int depth, bool color = false);
    void rawArgument(int node);
    bool optional(int node);
    void space();
    QString commandAt(int at) const;
    void flatten(int node);
    void read();

    void write(int node, Write how, QString& out) const;
    void writeColored(int node, const Range& part, const QString& color, QString& out, Range& at) const;
    QRectF lineOf(int row) const;
    bool passed(int item, qreal lo, qreal hi) const;
    std::vector<int> passedIn(int row, qreal lo, qreal hi) const;
    std::optional<Range> partIn(int node, const QPointF& a, const QPointF& b, bool edge) const;
    std::optional<Range> partInItem(int item, const QPointF& a, const QPointF& b, bool edge) const;
    std::optional<Range> partInLines(int table, const QPointF& a, const QPointF& b, bool edge) const;
    Range widened(Range part) const;
    int firstSeen(int node, bool last) const;

    QString latex_;
    QString number_;  // " \tag{1}", or empty
    std::vector<Node> nodes_;
    int root_ = -1, at_ = 0;
    bool infix_ = false, located_ = false;
};

// A formula without any colours of its own: \textcolor{red}{x} is x, \color{red} nothing
QString withoutColors(const QString& latex);

} // namespace on::gui
