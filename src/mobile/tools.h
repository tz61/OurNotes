#pragma once

#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include "core/json.h"
#include "gui/reading_day.h"

namespace on::mobile {

class App;

// What the desktop has under Tools, for the pages of the same names: the syncs and their
// conflicts, the room taken here and on the server, the time read, items there twice.
class Tools : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int syncs READ syncs NOTIFY syncsChanged)              // goes up with each: `runs` is read again
    Q_PROPERTY(int conflictCount READ conflictCount NOTIFY conflictsChanged)
    Q_PROPERTY(QVariantMap storage READ storage NOTIFY storageChanged)  // of this device; empty: not counted yet
    Q_PROPERTY(QVariantMap server READ server NOTIFY storageChanged)    // {error} or what it tells; empty: not asked yet
    Q_PROPERTY(bool looking READ looking NOTIFY storageChanged)

public:
    explicit Tools(App* app);

    int syncs() const { return syncs_; }
    // Newest first: {when, server, by, ok, what, error, changes: how many}
    Q_INVOKABLE QVariantList runs() const;
    // One of them: {text, title, kind, action, incoming, by, library, libraryId, key, parent, gone}
    Q_INVOKABLE QVariantList changes(int run) const;

    int conflictCount() const;
    // {id, kind, when, kept (true: this device's), here, there: how each side was called}
    Q_INVOKABLE QVariantList conflicts() const;
    // Both sides in full, or as far as they differ: {here, there}
    Q_INVOKABLE QVariantMap conflict(qint64 id) const;
    Q_INVOKABLE void forgetConflicts();  // the list: the library is as it is

    Q_INVOKABLE void look();  // counts and asks, on threads of their own
    QVariantMap storage() const { return storage_; }
    QVariantMap server() const { return server_; }
    bool looking() const { return pending_ > 0; }

    // The time read, on every device: {today, week, month, days: [{day (ISO), number, seconds,
    // text, today}] (14, the last is today), most (seconds, whole hours), papers: [{title, text,
    // about, library, key}]}
    Q_INVOKABLE QVariantMap reading() const;
    // {title, text, items: [{title, text, share, notes, part, colour, library, key, note}], hours: [[{colour, from, part}]],
    //  hour (how high one is), spans: [{from, part, colour}], sessions: [{span, text, title, device, library, key, note}]}
    Q_INVOKABLE QVariantMap readingOn(const QString& day) const;
    Q_INVOKABLE QVariantList readingColours(int theme) const;

    // Items there more than once: [[{key, title, subtitle, about, kind, cover}]], the oldest of each first
    Q_INVOKABLE QVariantList duplicates() const;
    Q_INVOKABLE bool merge(const QString& keep, const QStringList& others);

signals:
    void syncsChanged();
    void conflictsChanged();
    void storageChanged();

private:
    mutable gui::ReadingColorsGiven colours_;
    App* app_;
    int syncs_ = 0;
    int generation_ = 0, pending_ = 0;
    QVariantMap storage_, server_;
};

} // namespace on::mobile
