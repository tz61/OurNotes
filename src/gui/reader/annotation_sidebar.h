#pragma once

#include <QFrame>
#include <QMap>
#include <QTimer>
#include <QWidget>

#include <functional>
#include <vector>

#include "core/json.h"

class QLabel;
class QLineEdit;
class QScrollArea;
class QToolButton;
class QVBoxLayout;

namespace on::gui {

class AutoTextEdit;

// Shows an image scaled down to the available width (keeps its aspect ratio).
class FitImageView : public QWidget {
public:
    using QWidget::QWidget;
    void setImage(const QImage& image);
    bool hasImage() const { return !image_.isNull(); }
    bool hasHeightForWidth() const override { return !image_.isNull(); }
    int heightForWidth(int width) const override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {40, image_.isNull() ? 0 : 20}; }

protected:
    void paintEvent(QPaintEvent* e) override;

private:
    QImage image_;
};

// Text with its formulas drawn ($…$, $$…$$), wrapped to the width there is.
class MathTextView : public QWidget {
public:
    using QWidget::QWidget;
    void setText(const QString& text);
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override;
    QSize sizeHint() const override { return {160, heightForWidth(160)}; }
    QSize minimumSizeHint() const override { return {40, 10}; }

protected:
    void paintEvent(QPaintEvent* e) override;

private:
    QString text_;
};

class AnnotationCard : public QFrame {
    Q_OBJECT
public:
    AnnotationCard(const Json& data, bool editable, QWidget* parent = nullptr);
    void update(const Json& data, bool editable);
    void setSelected(bool selected);
    const Json& data() const { return data_; }
    bool isEditing() const;
    void focusComment();
    std::function<QImage(const Json&)> imageProvider;
    std::function<bool()> notesAvailable;  // "Add to Note" in its menu; offered if unset

signals:
    void activated(const QString& key);
    void changed(const on::Json& data, const on::Json& from);  // (`from`: it as it was shown)
    void deleted(const QString& key);
    void addToNote(const on::Json& data);
    void referenceCopied(const on::Json& data);  // "Copy Reference"

protected:
    void mousePressEvent(QMouseEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    void refresh();
    Json data_;
    bool editable_ = true;
    bool selected_ = false;
    QLabel* header_;
    QToolButton* menu_;
    QLabel* text_;
    FitImageView* image_;
    AutoTextEdit* comment_;
    MathTextView* formulas_;  // the comment, its formulas drawn, while it is not edited
    bool editing_ = false;
    QLabel* tags_;
};

class AnnotationSidebar : public QWidget {
    Q_OBJECT
public:
    explicit AnnotationSidebar(QWidget* parent = nullptr);

    void setAnnotations(const std::vector<Json>& annotations, bool editable);
    void setSelected(const QString& key, bool scroll);
    void focusComment(const QString& key);
    // Whether the cards offer "Add to Note" (a PDF filed under an item); on by default.
    void setNotesAvailable(bool available) { notesAvailable_ = available; }
    std::function<QImage(const Json&)> imageProvider;

signals:
    void activated(const QString& key);
    void changed(const on::Json& data, const on::Json& from);  // (`from`: it as it was shown)
    void deleted(const QString& key);
    void addToNote(const on::Json& data);
    void referenceCopied(const on::Json& data);  // "Copy Reference"

protected:
    void showEvent(QShowEvent* e) override;

private:
    void applyFilter();
    bool passes(const Json& annotation) const;
    void makeCards(int most, int ms, const QString& until = {});
    void makeCardsUntil(const QString& key);

    QLineEdit* search_;
    QWidget* colorBar_;
    QString colorFilter_;
    QScrollArea* scroll_;
    QWidget* container_;
    QVBoxLayout* list_;
    QLabel* empty_;
    std::vector<Json> annotations_;  // all, in their order
    bool editable_ = true;
    QMap<QString, AnnotationCard*> cards_;  // of the first of them, until all are made
    QTimer more_;                           // makes the others, a few at a time
    bool notesAvailable_ = true;
    QString selected_;
};

} // namespace on::gui
