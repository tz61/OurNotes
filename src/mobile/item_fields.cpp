#include <QRegularExpression>

#include <algorithm>
#include <set>

#include "core/schema.h"
#include "formats/common.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "mobile/app.h"

namespace on::mobile {

using gui::AppContext;
using gui::jqs;
using gui::qs;
using gui::ss;

namespace {

// A creator as a line: "Ada Lovelace", "Lovelace, Ada" where the first would be read otherwise,
// "Bell Labs", "Ada Lovelace (Editor)" for one that is not of the main kind
QString lineOf(const Json& c, const std::string& type)
{
    QString line = jqs(c, "name");
    if (line.isEmpty()) {
        const QString first = jqs(c, "firstName"), last = jqs(c, "lastName");
        line = (first + ' ' + last).trimmed();
        auto read = formats::splitName(ss(line));
        if (jqs(read, "firstName") != first || jqs(read, "lastName") != last)
            line = first.isEmpty() ? last : last + ", " + first;
    }
    auto kind = jstr(c, "creatorType");
    if (!kind.empty() && kind != schema::primaryCreatorType(type))
        line += " (" + qs(schema::creatorLabel(kind)) + ")";
    return line;
}

Json readLines(const QString& text, const Json& before, const std::string& type)
{
    std::vector<QString> had;
    for (auto& c : before)
        had.push_back(lineOf(c, type));
    std::vector<bool> used(had.size());
    QStringList lines;
    for (auto& l : text.split('\n'))
        if (auto line = l.simplified(); !line.isEmpty())
            lines << line;
    // What was not touched stays as it is
    std::vector<int> same(lines.size(), -1);
    for (qsizetype i = 0; i < lines.size(); ++i)
        for (size_t k = 0; k < had.size(); ++k)
            if (!used[k] && had[k].simplified() == lines[i]) {
                used[k] = true;
                same[i] = (int)k;
                break;
            }
    Json out = Json::array();
    for (qsizetype i = 0; i < lines.size(); ++i) {
        if (same[i] >= 0) {
            out.push_back(before[(size_t)same[i]]);
            continue;
        }
        QString line = lines[i];
        std::string kind = schema::primaryCreatorType(type);
        for (auto& k : schema::creatorTypesFor(type))
            if (QString end = " (" + qs(schema::creatorLabel(k)) + ")"; line.endsWith(end, Qt::CaseInsensitive)) {
                kind = k;
                line.chop(end.size());
                break;
            }
        // one name, as that of an institute, stays one
        const bool whole = (size_t)i < had.size() && !used[(size_t)i] && !jstr(before[(size_t)i], "name").empty();
        Json c = whole ? Json{{"name", ss(line)}} : formats::splitName(ss(line));
        c["creatorType"] = kind;
        out.push_back(c);
    }
    return out;
}

} // namespace

QVariantList App::fields(const QString& key) const
{
    auto d = AppContext::get().library().item(libraryId_, ss(key));
    if (!d)
        return {};
    const auto type = jstr(*d, "itemType");
    static const std::set<std::string> tall = {"title", "abstractNote", "extra"},
        main = {"title", "date", "abstractNote", "DOI", "url", "publicationTitle"};
    const auto bases = schema::baseFieldMap(type);
    QVariantList out;
    auto add = [&](const std::string& name) {
        const QString value = jqs(*d, name.c_str());
        auto base = bases.find(name);
        const bool first = main.count(name) || (base != bases.end() && (main.count(base->second)));
        out << QVariantMap{{"name", qs(name)}, {"label", qs(schema::fieldLabel(name))}, {"value", value},
                           {"tall", tall.count(name) > 0 || (base != bases.end() && base->second == "title")},
                           {"main", first || !value.isEmpty()}};
    };
    const auto names = schema::fieldsFor(type);
    auto isTitle = [&](const std::string& n) {
        auto base = bases.find(n);
        return n == "title" || (base != bases.end() && base->second == "title");
    };
    for (auto& n : names)
        if (isTitle(n))
            add(n);
    if (!schema::creatorTypesFor(type).empty()) {
        QStringList lines;
        for (auto& c : d->value("creators", Json::array()))
            lines << lineOf(c, type);
        out << QVariantMap{{"name", "creators"}, {"label", tr("%1s, one a line").arg(qs(schema::creatorLabel(schema::primaryCreatorType(type))))},
                           {"value", lines.join('\n')}, {"tall", true}, {"main", true}};
    }
    for (auto& n : names)
        if (!isTitle(n) && n != "abstractNote")
            add(n);
    for (auto& n : names)
        if (n == "abstractNote")
            add(n);
    return out;
}

QString App::setField(const QString& key, const QString& name, const QString& value)
{
    auto& lib = AppContext::get().library();
    auto d = lib.item(libraryId_, ss(key));
    if (!d || !editable())
        return {};
    const auto type = jstr(*d, "itemType");
    try {
        if (name == "creators") {
            const auto before = d->value("creators", Json::array());
            const Json now = readLines(value, before, type);
            if (now != before)
                lib.updateItem(libraryId_, ss(key), [&](Json& i) { i["creators"] = now; });
            return {};
        }
        const auto names = schema::fieldsFor(type);
        if (std::find(names.begin(), names.end(), ss(name)) == names.end())
            return {};
        // (no line ends but in what has paragraphs)
        const QString text = name == "abstractNote" || name == "extra" ? value.trimmed() : value.simplified();
        if (text != jqs(*d, ss(name).c_str()))
            lib.updateItem(libraryId_, ss(key), [&](Json& i) { i[ss(name)] = ss(text); });
    } catch (const std::exception& e) {
        return qs(e.what());
    }
    return {};
}

} // namespace on::mobile
