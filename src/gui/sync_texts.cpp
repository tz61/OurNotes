#include "gui/sync_texts.h"

#include <QDateTime>
#include <QLocale>
#include <QObject>
#include <QStringList>

#include <cstring>

#include "core/library.h"
#include "core/reading_log.h"
#include "core/schema.h"
#include "core/util.h"
#include "gui/common.h"

namespace on::gui {

QString syncTimeText(const std::string& iso)
{
    auto t = QDateTime::fromString(qs(iso), Qt::ISODate).toLocalTime();
    if (!t.isValid())
        return qs(iso);
    QLocale locale;
    auto days = t.date().daysTo(QDate::currentDate());
    QString time = locale.toString(t.time(), QLocale::ShortFormat);
    if (days == 0)
        return QObject::tr("Today %1").arg(time);
    if (days == 1)
        return QObject::tr("Yesterday %1").arg(time);
    return locale.toString(t, QLocale::ShortFormat);
}

QString syncKindText(const std::string& kind)
{
    if (kind == "note")
        return QObject::tr("Note");
    if (kind == "annotation")
        return QObject::tr("Annotation");
    if (kind == "attachment")
        return QObject::tr("Attachment");
    if (kind == "file")
        return QObject::tr("File");
    if (kind == "collection")
        return QObject::tr("Collection");
    if (kind == "search")
        return QObject::tr("Saved search");
    if (kind == "setting")
        return QObject::tr("Setting");
    auto label = schema::typeLabel(kind);
    return label.empty() ? QObject::tr("Item") : qs(label);
}

QString syncActionText(const std::string& action)
{
    if (action == "added")
        return QObject::tr("Added");
    if (action == "deleted")
        return QObject::tr("Deleted");
    return QObject::tr("Changed");
}

QString syncRunText(const Json& run)
{
    if (!run.value("ok", true)) {
        auto errors = run.value("errors", Json::array());
        return QObject::tr("Failed: %1").arg(errors.empty() ? QObject::tr("unknown error") : qs(errors[0].get<std::string>()));
    }
    int in = 0, out = 0;
    auto changes = run.value("changes", Json::array());
    for (auto& c : changes)
        (c.value("incoming", false) ? in : out)++;
    int more = run.value("more", 0);
    if (changes.empty() && more == 0)
        return QObject::tr("No changes");
    QStringList parts;
    if (in)
        parts << QObject::tr("↓ %n received", nullptr, in);
    if (out)
        parts << QObject::tr("↑ %n sent", nullptr, out);
    if (more)
        parts << QObject::tr("%n more", nullptr, more);
    return parts.join("  ");
}

static bool isReadingTime(const Json& change)  // a day's (ReadingTimer)
{
    return jstr(change, "kind") == "setting" && startsWith(jstr(change, "key"), kReadingLogPrefix);
}

QString syncChangeTitle(const Json& change)
{
    if (!isReadingTime(change))
        return jqs(change, "title");
    auto day = QDate::fromString(jqs(change, "key").mid(int(strlen(kReadingLogPrefix)), 8), "yyyyMMdd");
    return QLocale().toString(day, QLocale::ShortFormat);
}

QString syncChangeKind(const Json& change)
{
    if (isReadingTime(change))
        return QObject::tr("Reading time");
    const auto kind = jstr(change, "kind");
    return kind == "setting" && !readingPlaceOf(jstr(change, "key")).empty() ? QObject::tr("Reading place") : syncKindText(kind);
}

QString syncChangeText(const Json& change)
{
    auto title = syncChangeTitle(change);
    if (isReadingTime(change))
        return syncChangeKind(change) + "  " + title;
    return syncChangeKind(change) + (title.isEmpty() ? QString() : "  “" + title + "”");
}

QString conflictTitle(const Json& d)
{
    if (d.is_null())
        return QObject::tr("(deleted)");
    auto t = jqs(d, "title");
    if (t.isEmpty())
        t = qs(noteTitle(jstr(d, "note")));
    if (t.isEmpty())
        t = jqs(d, "name");
    if (t.isEmpty())
        t = jqs(d, "annotationText");
    return t.isEmpty() ? qs(d.dump()).left(200) : t;
}

} // namespace on::gui
