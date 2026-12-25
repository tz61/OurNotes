#pragma once

#include <QDialog>

#include <optional>

#include "core/config.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QSpinBox;
class QTabWidget;

namespace on::gui {

class SyncController;

class PreferencesDialog : public QDialog {
    Q_OBJECT
public:
    PreferencesDialog(SyncController* sync, QWidget* parent = nullptr);
    enum Page { General, Reading, Sync, Advanced };
    void showPage(int page);
    bool restartRequested() const { return restart_; }

signals:
    void importZoteroRequested();
    void rebuildIndexRequested();
    void conflictsRequested();
    void connectorToggled(bool on);

private:
    QWidget* generalPage();
    QWidget* readingPage();
    QWidget* syncPage();
    QWidget* advancedPage();
    QWidget* formulaColorRow(QWidget* page);
    void reloadTargets();
    void addServer();
    std::optional<SyncTarget> chosenServer() const;  // the one selected in the list; none: a folder, or nothing
    void addFolder();
    void save();

    SyncController* sync_;
    QTabWidget* tabs_;
    QListWidget* targets_;
    QLabel* noTargets_;
    QCheckBox* autoSync_;
    QSpinBox* interval_;
    QComboBox* fileMode_;
    QComboBox* openPdf_;
    QCheckBox* subcollections_;
    QCheckBox* fulltext_;
    QComboBox* scale_;
    QComboBox* appearance_;
    QLabel* scaleHint_;
    QLabel* syncStatus_;
    bool restart_ = false;
};

} // namespace on::gui
