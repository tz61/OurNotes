#pragma once

#include <QTabWidget>

#include <functional>

class QMenu;

namespace on::gui {

class TabStrip;

// A QTabWidget whose tabs wrap onto more rows when they do not fit (like VS Code's
// wrapped tabs) instead of scrolling in one row. Its own tab bar is hidden but stays
// the model: text, icon, tooltip, order and closability are read from it. Place
// tabStrip() above the widget.
class TabWidget : public QTabWidget {
    Q_OBJECT
public:
    explicit TabWidget(QWidget* parent = nullptr);
    QWidget* tabStrip() const;
    // A widget on the right of the strip's first row, e.g. buttons that apply to all tabs.
    void addStripCornerWidget(QWidget* widget);
    // After setTabText or setTabToolTip: the strip shows them (its tabs get their widths).
    void tabTextsChanged();
    // One row whatever the number of tabs: the first (the library), then a button with the
    // number of tabs left out, which lists them, then the one shown if it would be among
    // them, and as many of the last ones as there is room for.
    void setOneRow(bool on);
    bool isOneRow() const;
    // Adds to the menu of a tab (a right click), below what closes tabs.
    std::function<void(int index, QMenu& menu)> addToMenu;

protected:
    void tabInserted(int index) override;
    void tabRemoved(int index) override;

private:
    TabStrip* strip_;
};

} // namespace on::gui
