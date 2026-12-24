#pragma once

#include <QDialog>

namespace on::gui {

// Help → Keyboard Shortcuts: every key and what it does (resources/shortcuts.json, which the
// README's figure is drawn from as well).
class ShortcutsWindow : public QDialog {
    Q_OBJECT
public:
    explicit ShortcutsWindow(QWidget* parent = nullptr);
};

} // namespace on::gui
