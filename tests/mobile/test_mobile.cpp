// The phone and tablet app, driven with touches as a finger or a pen makes them.
// With OURNOTES_SHOTS=<dir>, what the window shows on the way is saved there.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest.h>
#include <httplib.h>

#include <QAccessible>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QNetworkProxy>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QMimeData>
#include <QRandomGenerator>
#include <QStyleHints>
#include <QPainter>
#include <QPointingDevice>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlProperty>
#include <QQuickItem>
#include <QQuickStyle>
#include <QAbstractTextDocumentLayout>
#include <QTextTable>
#include <QQuickTextDocument>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QStyleHints>
#include <QSignalSpy>
#include <QTest>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QtPlugin>

#ifdef __GLIBC__
#include <malloc.h>
#endif
#ifdef __linux__
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <atomic>
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <thread>

#include "core/fulltext.h"
#include "core/links.h"
#include "core/login_link.h"
#include "core/qr_code.h"
#include "core/sync/engine.h"
#include "gui/app_context.h"
#include "gui/theme.h"
#include "gui/common.h"
#include "gui/math_render.h"
#include "gui/note_html.h"
#include "gui/note_text.h"
#include "gui/signing_in.h"
#include "gui/translation.h"
#include "core/formula_tag.h"
#include "core/reading_log.h"
#include "fake_google.h"
#include "fake_speaker.h"
#include "gui/read_aloud.h"
#include "gui/speaker_google.h"
#include "mobile/adder.h"
#include "mobile/app.h"
#include "mobile/code_scanner.h"
#include "mobile/items_model.h"
#include "mobile/keyboard.h"
#include "mobile/link_inbox.h"
#include "mobile/note_editing.h"
#include "mobile/packed_image.h"
#include "mobile/page_items.h"
#include "mobile/accounts.h"
#include "mobile/server_side.h"
#include "mobile/session.h"
#include "mobile/setup.h"
#include "mobile/touch_area.h"
#include "mobile/translator.h"
#include "pdf/sample_pdf.h"
#include "sync/http_transport.h"
#include "sync/server_api.h"
#include "sync/store.h"
#include "sync/google_service.h"
#include "sync/served.h"
#include "sync/sync_test_util.h"

using namespace on;
using namespace on::mobile;
using gui::qs;
using gui::ss;
using gui::qpath;
using on::test::TempDir;

Q_IMPORT_PLUGIN(OurNotesMobilePlugin)

namespace {

int touchId = 2;  // each touch has a new one, as on iOS (1 and 2: a pinch)

QStringList complaints;  // of the QML

struct Rig {
    TempDir dir;
    Config config{dir / "config.json"};
    Library lib{dir / "library"};
    int64_t library;
    std::unique_ptr<gui::AppContext> context;
    std::unique_ptr<QQmlApplicationEngine> engine;
    std::unique_ptr<Session> session;  // or as the program itself opens its window, with a library to each server
    App* app = nullptr;
    QQuickWindow* window = nullptr;
    QPointingDevice* finger = QTest::createTouchDevice();

    explicit Rig(bool start = true)
    {
        config.set("/sync/files", "on_demand");
        config.set("/fulltext/enabled", false);  // (no thread that reads PDFs meanwhile; its own test asks for it)
        library = lib.defaultLibrary();
        if (start)
            begin();
    }
    void begin(QSize size = {420, 860})
    {
        complaints.clear();
        context = std::make_unique<gui::AppContext>(config, lib);
        engine = std::make_unique<QQmlApplicationEngine>();
        addImages(engine.get(), dir / "covers");
        engine->loadFromModule("OurNotesMobile", "Main");
        look(*engine, size);
    }
    void beginSession()
    {
        complaints.clear();
        session = std::make_unique<Session>(dir.path, config);
        session->opened = [this] { look(session->engine(), {420, 860}); };
        session->open();
    }
    void look(QQmlApplicationEngine& at, QSize size)
    {
        REQUIRE(!at.rootObjects().isEmpty());
        window = qobject_cast<QQuickWindow*>(at.rootObjects().first());
        app = at.singletonInstance<App*>("OurNotesMobile", "App");
        REQUIRE(window);
        REQUIRE(app);
        window->resize(size);
        REQUIRE(QTest::qWaitForWindowExposed(window));
        QTest::qWait(50);
    }
    ~Rig()
    {
        session.reset();
        engine.reset();
        context.reset();
        for (auto& c : complaints)
            MESSAGE(ss(c));
        CHECK(complaints.isEmpty());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }

    std::string addPaper(const std::string& title, int pages = 0, std::string* pdf = nullptr)
    {
        auto key = jstr(lib.createItem(library, Json{{"itemType", "journalArticle"}, {"title", title}, {"date", "2024"},
            {"creators", Json::array({Json{{"creatorType", "author"}, {"firstName", "Ada"}, {"lastName", "Lovelace"}}})}}), "key");
        auto file = dir / "in.pdf";
        if (pages)
            writeManyPagesPdf(file, pages);
        else
            writeSamplePdf(file);
        auto att = jstr(lib.importAttachment(library, file, key), "key");
        if (pdf)
            *pdf = att;
        return key;
    }
    template <class T = QQuickItem>
    T* find(const char* name) const
    {
        // (a page left stays a moment while it slides out: the last is the one in front)
        auto all = window->findChildren<T*>(name);
        QList<QQuickItem*> todo{window->contentItem()};
        T* found = nullptr;
        while (!todo.isEmpty()) {
            auto* item = todo.takeFirst();
            if (item->objectName() == name)
                if (auto* t = qobject_cast<T*>(item))
                    found = t;
            todo += item->childItems();
        }
        return found ? found : all.isEmpty() ? nullptr : all.last();
    }
    // Every one of a name that is shown
    QList<QQuickItem*> all(const char* name) const
    {
        QList<QQuickItem*> todo{window->contentItem()}, found;
        while (!todo.isEmpty()) {
            auto* item = todo.takeFirst();
            if (item->objectName() == name && item->isVisible())
                found << item;
            todo += item->childItems();
        }
        return found;
    }
    void tap(QQuickItem* item)
    {
        REQUIRE(item);
        QTest::qWait(60);  // (laid out)
        touch(middle(item));
        QTest::qWait(30);
    }
    // The library's row of an item
    QQuickItem* row(const std::string& key) const
    {
        QList<QQuickItem*> todo{find("items")};
        while (!todo.isEmpty()) {
            auto* item = todo.takeFirst();
            if (item->property("key") == qs(key))
                return item;
            todo += item->childItems();
        }
        FAIL("no row of the item");
        return nullptr;
    }
    void shot(const char* name)
    {
        if (!qEnvironmentVariableIsSet("OURNOTES_SHOTS"))
            return;
        QTest::qWait(350);
        window->grabWindow().save(qEnvironmentVariable("OURNOTES_SHOTS") + "/" + name + ".png");
    }
    QPoint middle(QQuickItem* item) const { return item->mapToScene({item->width() / 2, item->height() / 2}).toPoint(); }
    void touch(QPoint at)
    {
        QTest::touchEvent(window, finger).press(++touchId, at, window);
        QTest::touchEvent(window, finger).release(touchId, at, window);
    }
    void touch(const char* name)
    {
        auto* item = find(name);
        INFO(name);
        REQUIRE(item);
        REQUIRE(QTest::qWaitFor([&] { return item->isVisible(); }));
        // where it stays: what was just shown is laid out with the next frame, and a page
        // slides in
        QPoint at = middle(item), before;
        for (int i = 0; i < 100 && at != before; ++i) {
            before = at;
            QTest::qWait(40);
            at = middle(item);
        }
        touch(at);
        QTest::qWait(30);
    }
    // What the system says is cut out of the screen, or under its bars
    void cutOut(QMarginsF margins)
    {
        QQmlProperty out(window, "SafeArea.additionalMargins", qmlContext(window));
        REQUIRE(out.isValid());
        REQUIRE(out.write(QVariant::fromValue(margins)));
        QTest::qWait(50);
        REQUIRE(window->property("safeLeft").toReal() == margins.left());
    }
    // What is open over the page
    QObject* popup() const { return window->property("popup").value<QObject*>(); }
    void waitOpened()
    {
        REQUIRE(QTest::qWaitFor([&] { return popup() && popup()->property("opened").toBool(); }));
        QTest::qWait(40);
    }
    // Where an item is, in the window
    QRectF place(QQuickItem* item) const
    {
        REQUIRE(item);
        return item->mapRectToScene({0, 0, item->width(), item->height()});
    }
    void call(const char* what) { QMetaObject::invokeMethod(window, what); }
    void call(const char* what, const std::string& with) { QMetaObject::invokeMethod(window, what, Q_ARG(QVariant, qs(with))); }
    // OK in the dialog, once it is open
    void accept()
    {
        QObject* open = nullptr;
        REQUIRE(QTest::qWaitFor([&] {
            for (auto* d : window->findChildren<QObject*>())
                if (d->property("yes").isValid() && d->property("opened").toBool())
                    open = d;
            return open != nullptr;
        }));
        QMetaObject::invokeMethod(open, "accept");
    }
    void drag(QPoint from, QPoint to, int steps = 12, int pause = 0)
    {
        QTest::touchEvent(window, finger).press(++touchId, from, window);
        for (int i = 1; i <= steps; ++i) {
            QTest::touchEvent(window, finger).move(touchId, from + (to - from) * i / steps, window);
            QTest::qWait(8);
        }
        QTest::qWait(pause);
        QTest::touchEvent(window, finger).release(touchId, to, window);
        QTest::qWait(30);
    }
    // Two fingers, going apart (or together) from `a` to `b` pixels around `at`
    void pinch(QPoint at, int a, int b)
    {
        auto put = [&](int d, int what) {
            QPoint p = at - QPoint(d / 2, 0), q = at + QPoint(d / 2, 0);
            auto e = QTest::touchEvent(window, finger);
            what == 0 ? e.press(1, p, window).press(2, q, window)
                      : what == 1 ? e.move(1, p, window).move(2, q, window) : e.release(1, p, window).release(2, q, window);
        };
        put(a, 0);
        for (int i = 1; i <= 12; ++i) {
            put(a + (b - a) * i / 12, 1);
            QTest::qWait(8);
        }
        put(b, 2);
        QTest::qWait(30);
    }

    // --- the reader ---
    Reader* reader = nullptr;
    void openPdf(const std::string& key)
    {
        QMetaObject::invokeMethod(window, "openPdf", Q_ARG(QVariant, qs(key)));
        REQUIRE(QTest::qWaitFor([&] {
            auto* page = find("readerPage");
            reader = page ? page->findChild<Reader*>("reader") : nullptr;
            return reader && (reader->ready() || !reader->error().isEmpty());
        }));
        QTest::qWait(600);  // (it slides in)
    }
    QQuickItem* view() const { return find("readerPage"); }
    // Where in the window a point of the document is
    QPoint at(qreal x, qreal y) const
    {
        auto* flick = find("flick");
        qreal zoom = view()->property("zoom").toReal();
        QPointF p(x * zoom + view()->property("leftEdge").toReal() - flick->property("contentX").toReal(),
                  y * zoom + view()->property("topEdge").toReal() - flick->property("contentY").toReal());
        return flick->mapToScene(p).toPoint();
    }
    std::vector<Json> annotations(const std::string& pdf) { return lib.annotations(library, pdf); }
};

QImage page1(Reader* r)
{
    REQUIRE(QTest::qWaitFor([&] { return !r->pageImage(0).isNull(); }));
    return r->pageImage(0);
}

} // namespace

TEST_CASE("library: items, search, collections, sorting, an item's page")
{
    Rig rig;
    CHECK(rig.app->items()->rowCount() == 0);
    CHECK(rig.find("signInButton")->isVisible());
    rig.shot("empty");
    std::string pdf;
    auto a = rig.addPaper("Notes on the Analytical Engine", 0, &pdf);
    auto b = rig.addPaper("A Second Paper");
    auto collection = jstr(rig.lib.createCollection(rig.library, "Reading"), "key");
    auto inner = jstr(rig.lib.createCollection(rig.library, "Deeper", collection), "key");
    rig.lib.addToCollection(rig.library, inner, {b});
    rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"parentItem", a}, {"note", "<p>wombat habitat</p>"}});
    REQUIRE(QTest::qWaitFor([&] { return rig.app->items()->rowCount() == 2; }));
    rig.shot("library");
    CHECK(rig.app->collections().size() == 2);
    CHECK(rig.app->collections()[1].toMap()["depth"] == 1);

    rig.app->setCollection(qs(collection));  // its own: not what is in those inside it
    CHECK(rig.app->items()->rowCount() == 0);
    rig.app->setCollection(qs(inner));
    CHECK(rig.app->items()->rowCount() == 1);
    rig.lib.addToCollection(rig.library, collection, {a});
    rig.app->setCollection(qs(collection));
    REQUIRE(QTest::qWaitFor([&] { return rig.app->items()->rowCount() == 1; }));
    CHECK(rig.app->items()->index(0, 0).data(ItemsModel::KeyRole) == qs(a));
    // searched, too
    rig.app->setQuery("paper");
    QTest::qWait(300);
    CHECK(rig.app->items()->rowCount() == 0);
    rig.app->setQuery("");
    rig.app->setCollection({});
    rig.find("search")->setProperty("text", "wombat");  // in a note of it
    REQUIRE(QTest::qWaitFor([&] { return rig.app->items()->rowCount() == 1; }));
    CHECK(rig.app->items()->index(0, 0).data(ItemsModel::KeyRole) == qs(a));
    rig.find("search")->setProperty("text", "");
    REQUIRE(QTest::qWaitFor([&] { return rig.app->items()->rowCount() == 2; }));
    // a word that a phone's keyboard still holds is searched for already, and the hint is gone
    auto* search = rig.find("search");
    auto* hint = search->findChild<QQuickItem*>("hint");
    REQUIRE(hint);
    CHECK(hint->isVisible());
    rig.touch("search");
    QInputMethodEvent typing("wombat", {});
    QCoreApplication::sendEvent(search, &typing);
    CHECK(search->property("text").toString().isEmpty());
    CHECK_FALSE(hint->isVisible());
    REQUIRE(QTest::qWaitFor([&] { return rig.app->items()->rowCount() == 1; }));
    CHECK(rig.app->items()->index(0, 0).data(ItemsModel::FoundRole) == "In a note: <b>wombat</b> habitat");
    rig.shot("searching");
    QInputMethodEvent dropped("", {});
    QCoreApplication::sendEvent(search, &dropped);
    CHECK(hint->isVisible());
    REQUIRE(QTest::qWaitFor([&] { return rig.app->items()->rowCount() == 2; }));
    rig.app->setSort(ItemsModel::ByTitle);
    CHECK(rig.app->items()->index(0, 0).data(ItemsModel::KeyRole) == qs(b));
    CHECK(rig.app->pdfOf(qs(a)) == qs(pdf));

    auto item = rig.app->item(qs(a));
    CHECK(item["creators"] == "Ada Lovelace");
    CHECK(item["files"].toList().size() == 1);
    CHECK(item["notes"].toList().first().toMap()["title"] == "wombat habitat");
    // a long press shows the item; back leaves it
    QTest::qWait(300);  // (the rows go to their new places)
    QPoint row = rig.middle(rig.row(b));
    QTest::touchEvent(rig.window, rig.finger).press(++touchId, row, rig.window);
    QTest::qWait(1000);
    QTest::touchEvent(rig.window, rig.finger).release(touchId, row, rig.window);
    rig.touch("rowDetails");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("itemPage") != nullptr; }));
    QTest::qWait(500);
    CHECK(rig.find("itemTitle")->property("text") == "A Second Paper");
    REQUIRE(rig.find("readButton"));
    CHECK(rig.find("readButton")->isVisible());
    CHECK(rig.find("readButton")->property("text") == "Read");
    CHECK_FALSE(rig.find("webButton")->isVisible());  // (no address)
    rig.shot("item");
    QTest::keyClick(rig.window, Qt::Key_Back);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("itemPage") == nullptr; }));
    // a tap opens the PDF, two quick ones no other page on it
    rig.touch(row);
    QTest::qWait(60);
    rig.touch(row + QPoint(0, 70));
    rig.touch(row);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("readerPage") != nullptr; }));
    QTest::qWait(500);
    CHECK(rig.find("stack")->property("depth").toInt() == 2);
}

TEST_CASE("what an item's page says: where one was, dates in words; why a search found it")
{
    Rig rig(false);
    std::string pdf;
    auto key = rig.addPaper("Bees", 12, &pdf);
    rig.lib.updateItem(rig.library, key, [](Json& d) {
        d["date"] = "1905-06-30";
        d["url"] = "https://example.org/bees";
        d["abstractNote"] = "What is known of <hives>, and of how the queen of one is chosen by all the others in the course of a long summer.";
    });
    auto mark = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "annotation"}, {"parentItem", pdf}, {"annotationType", "highlight"},
        {"annotationText", "honey is made"}, {"annotationColor", "#ffd400"}, {"annotationPageLabel", "1"},
        {"annotationSortIndex", "00000|000000|00000"}, {"annotationPosition", R"({"pageIndex":0,"rects":[[72,600,200,640]]})"}}), "key");
    rig.config.set("/mobile/recent", Json::array({Json{{"library", rig.library}, {"key", pdf}, {"page", 6}, {"pages", 12}}}));
    rig.begin();
    auto item = rig.app->item(qs(key));
    CHECK(item["date"] == "30 June 1905");
    CHECK(item["reading"].toMap()["page"].toInt() == 7);
    CHECK(item["files"].toList().first().toMap()["about"] == QString("12 pages \u00b7 1 annotation"));
    QMetaObject::invokeMethod(rig.window, "openDetails", Q_ARG(QVariant, qs(key)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("readButton") != nullptr; }));
    QTest::qWait(500);
    CHECK(rig.find("readButton")->property("text") == "Continue on Page 7 of 12");
    CHECK(rig.find("webButton")->isVisible());
    rig.shot("item-reading");
    QMetaObject::invokeMethod(rig.window, "back");

    auto found = [&](const QString& words) {
        rig.app->setQuery(words);
        QTest::qWait(250);
        return rig.app->items()->rowCount() == 1 ? rig.app->items()->index(0, 0).data(ItemsModel::FoundRole).toString() : QString("(none)");
    };
    CHECK(found("bees") == "");  // (in the title: seen)
    CHECK(found("hives") == "In the abstract: What is known of &lt;<b>hives</b>&gt;, and of how the queen of one is chosen by all the others in the course of a long summer.");
    CHECK(found("bees queen").contains(QString::fromUtf8("In the abstract: …of <hives>, and of how the <b>queen</b> of").replace("<hives>", "&lt;hives&gt;")));
    CHECK(found("honey") == "Marked: <b>honey</b> is made");
    // the line leads there
    QTest::qWait(400);
    rig.touch("foundLine");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("readerPage") != nullptr; }));
    auto* reader = rig.find("readerPage")->findChild<Reader*>("reader");
    REQUIRE(QTest::qWaitFor([&] { return reader->selectedKey() == qs(mark); }));
    CHECK(rig.view()->property("page").toInt() == 0);  // (not where one was: page 7)
    rig.shot("found-mark");
}

TEST_CASE("reader: two taps make a column as wide as the screen; the text as wide, always")
{
    Rig rig;
    auto file = rig.dir / "columns.pdf";
    std::vector<PdfTextLine> lines{{72, 60, "A Title over both of the columns, in one long line of words, to its end"}};
    for (int i = 0; i < 20; ++i) {
        lines.push_back({72, 100.0 + 14 * i, "Words of the left column, all as long."});
        lines.push_back({330, 100.0 + 14 * i, "Words of the other one, just as long."});
    }
    writeTextPdf(file, {lines, lines});
    auto pdf = jstr(rig.lib.importAttachment(rig.library, file, {}), "key");
    rig.openPdf(pdf);
    auto left = rig.reader->columnAt(150, 200), right = rig.reader->columnAt(400, 200);
    CHECK(left.left() == doctest::Approx(72).epsilon(0.05));
    CHECK(left.right() < 320);
    CHECK(right.left() == doctest::Approx(330).epsilon(0.02));
    CHECK(rig.reader->columnAt(400, 700).isNull());  // (no words there)
    auto zoom = [&] { return rig.view()->property("zoom").toReal(); };
    const qreal whole = zoom();
    auto twice = [&](QPoint at) {
        rig.touch(at);
        QTest::qWait(60);
        rig.touch(at);
        QTest::qWait(500);
    };
    twice(rig.at(400, 200));
    CHECK(zoom() == doctest::Approx(420 / (right.width() + 18)).epsilon(0.02));
    CHECK(std::abs(rig.at(right.left(), 200).x() - 9 * zoom()) < 4);  // its left side, with a little room
    rig.shot("column");
    twice(rig.at(400, 200));
    CHECK(zoom() == doctest::Approx(whole));
    CHECK(std::abs(rig.at(0, 0).x()) <= 1);
    // where there are no words: as before, twice as near
    twice(rig.at(300, 700));
    CHECK(zoom() == doctest::Approx(2 * whole).epsilon(0.02));
    twice(rig.at(300, 700));
    CHECK(zoom() == doctest::Approx(whole));

    QMetaObject::invokeMethod(rig.view(), "fitText", Q_ARG(QVariant, true));
    QTest::qWait(300);
    CHECK(rig.app->fitsText());
    auto span = rig.reader->textSpan();
    CHECK(span.left() == doctest::Approx(72).epsilon(0.05));
    CHECK(span.right() > right.right() - 1);
    CHECK(zoom() == doctest::Approx(420 / (span.width() + 18)).epsilon(0.02));
    CHECK(rig.at(span.left(), 100).x() > 0);
    CHECK(rig.at(span.right(), 100).x() < 420);
    rig.shot("fit-text");
    // a finger down the page, not quite straight: the page goes straight
    const int before = rig.at(72, 300).x();
    rig.drag({200, 600}, {230, 400});
    QTest::qWait(700);
    CHECK(rig.at(72, 300).x() == before);
    QMetaObject::invokeMethod(rig.view(), "fitText", Q_ARG(QVariant, false));
    CHECK(zoom() == doctest::Approx(whole));
}

TEST_CASE("reader: a comment's sign is beside its line; a tap on it chooses what it is about")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    auto mark = [&](const char* rects, const char* comment, const char* color) {
        return jstr(rig.lib.createItem(rig.library, Json{{"itemType", "annotation"}, {"parentItem", pdf}, {"annotationType", "highlight"},
            {"annotationText", "Hello"}, {"annotationComment", comment}, {"annotationColor", color}, {"annotationPageLabel", "1"},
            {"annotationSortIndex", "00000|000000|00000"}, {"annotationPosition", std::string(R"({"pageIndex":0,"rects":[)") + rects + "]}"}}), "key");
    };
    auto hello = mark("[72,695,130,722]", "a word", "#ffd400");
    auto our = mark("[265,695,345,722]", "a name", "#a28ae5");
    mark("[72,655,140,682]", "", "#5fb236");
    rig.openPdf(pdf);
    // the line "Hello World from OurNotes" ends at about 360 points: both signs are past it
    auto page = page1(rig.reader);
    const qreal k = page.width() / 612.0;
    int colored = 0;
    for (int y = int(70 * k); y < int(110 * k); ++y)
        for (int x = int(361 * k); x < int(374 * k); ++x)
            colored += page.pixelColor(x, y).saturation() > 60;
    CHECK(colored > 40 * k * k);
    for (int y = int(110 * k); y < int(140 * k); ++y)  // (no comment: no sign)
        for (int x = int(290 * k); x < int(374 * k); ++x)
            REQUIRE(page.pixelColor(x, y).lightness() > 250);
    rig.shot("signs");
    rig.touch(rig.at(366, 82));
    QTest::qWait(400);
    CHECK((rig.reader->selectedKey() == qs(hello) || rig.reader->selectedKey() == qs(our)));
}

TEST_CASE("reader: lines in three widths: of the pen, under words, and of what is chosen")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    auto area = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "annotation"}, {"parentItem", pdf}, {"annotationType", "image"},
        {"annotationText", ""}, {"annotationComment", ""}, {"annotationColor", "#ff0000"}, {"annotationPageLabel", "1"},
        {"annotationSortIndex", "00000|000000|00000"}, {"annotationPosition", Json{{"pageIndex", 0}, {"rects", Json::array({Json::array({100, 500, 200, 600})})}}}}), "key");
    rig.openPdf(pdf);
    // the red down a column of the page, in points
    auto thick = [&](double x, double from, double to) {
        auto image = page1(rig.reader);
        const double k = image.width() / 612.0;
        double n = 0;
        for (int y = int(from * k); y < int(to * k); ++y) {
            QColor c = image.pixelColor(int(x * k), y);
            n += (c.red() - std::min(c.green(), c.blue())) / 255.0;
        }
        return n / k;
    };
    const double usual = thick(150, 180, 204);
    CHECK(usual > 1);

    // the pen's and the underline's, from what opens with a second tap on the tool
    auto widthOf = [&](const char* type) {
        double w = 0;
        for (auto& a : rig.annotations(pdf))
            if (jstr(a, "annotationType") == type)
                w = a["annotationPosition"].value("width", 0.0);
        return w;
    };
    CHECK(rig.reader->strokeWidth() == 2);
    auto touchWidth = [&](const char* row, const char* width) {
        QQuickItem* one = nullptr;
        for (auto* item : rig.find(row)->childItems())
            if (item->objectName() == width)
                one = item;
        REQUIRE(one);
        rig.touch(rig.middle(one));
    };
    auto choose = [&](const char* tool, const char* row, const char* width) {
        rig.touch(tool);
        if (!rig.find("colors")->property("shown").toBool())
            rig.touch(tool);
        REQUIRE(QTest::qWaitFor([&] { return rig.find("colors")->property("shown").toBool() && rig.find(row)->isVisible(); }));
        QTest::qWait(250);
        rig.shot((std::string(tool) + "-widths").c_str());
        touchWidth(row, width);
        QTest::qWait(250);
        CHECK_FALSE(rig.find("colors")->property("shown").toBool());
    };
    choose("tool-ink", "strokeWidths", "width-4");
    CHECK(rig.reader->strokeWidth() == 4);
    rig.drag(rig.at(250, 400), rig.at(350, 400));
    CHECK(widthOf("ink") == 4);
    choose("tool-underline", "strokeWidths", "width-1");
    rig.reader->setTool(Reader::Select);
    rig.reader->selectWord(90, 85);
    rig.reader->markSelection(true);
    CHECK(widthOf("underline") == 1);
    // what the four widths of before left in the settings: the nearest
    gui::AppContext::get().config().set("/mobile/penWidth", 8.0);
    CHECK(rig.reader->strokeWidth() == 4);

    // an area from the computer, chosen: thick and thin, and back
    rig.reader->select(qs(area));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("chosenWidths")->isVisible(); }));
    QTest::qWait(300);
    CHECK(rig.find("chosenWidths")->property("current").toReal() == 2);
    rig.shot("chosen-widths");
    touchWidth("chosenWidths", "width-4");
    QTest::qWait(100);
    CHECK(widthOf("image") == 4);
    CHECK(rig.find("chosenWidths")->property("current").toReal() == 4);
    CHECK(thick(150, 180, 204) == doctest::Approx(usual * 2).epsilon(0.1));
    rig.shot("chosen-thick");
    touchWidth("chosenWidths", "width-1");
    QTest::qWait(100);
    CHECK(thick(150, 180, 204) < usual * 0.8);
    rig.reader->undo();
    rig.reader->undo();
    CHECK(widthOf("image") == 0);
    // a highlight has none to choose
    rig.reader->select("");
    rig.reader->selectWord(90, 125);
    rig.reader->markSelection(false);
    for (auto& a : rig.annotations(pdf))
        if (jstr(a, "annotationType") == "highlight")
            rig.reader->select(gui::jqs(a, "key"));
    QTest::qWait(300);
    CHECK(rig.reader->selected()["lineWidth"].toReal() == 0);
    CHECK_FALSE(rig.find("chosenWidths")->isVisible());
}

TEST_CASE("reader: an underline is tapped at its line, near in; the words over it are held as any")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    rig.openPdf(pdf);
    rig.reader->selectWord(90, 85);
    rig.reader->markSelection(true);
    REQUIRE(rig.annotations(pdf).size() == 1);
    const auto key = gui::jqs(rig.annotations(pdf)[0], "key");
    rig.reader->select("");
    const double foot = 792 - rig.annotations(pdf)[0]["annotationPosition"]["rects"][0][1].get<double>();
    auto tap = [&](qreal x, qreal y) {
        rig.reader->select("");
        rig.touch(rig.at(x, y));
        QTest::qWait(400);  // (not two taps)
        return rig.reader->selectedKey();
    };
    CHECK(tap(95, foot) == key);
    // all of the page in sight, the words are as high as a finger is wide; larger, they are beside the line
    QMetaObject::invokeMethod(rig.view(), "zoomAt", Q_ARG(QVariant, 50), Q_ARG(QVariant, 100), Q_ARG(QVariant, 2.0));
    QTest::qWait(300);
    CHECK(tap(95, 79) == "");
    CHECK(tap(95, foot + 3) == key);
    rig.reader->select("");
    QPoint word = rig.at(95, 84);
    QTest::touchEvent(rig.window, rig.finger).press(++touchId, word, rig.window);
    CHECK(QTest::qWaitFor([&] { return rig.reader->hasSelection(); }));
    QTest::touchEvent(rig.window, rig.finger).release(touchId, word, rig.window);
    CHECK(rig.reader->selectedText() == "Hello");
}

TEST_CASE("reader: an area is chosen and moved by its line; inside it the page is scrolled, its words held, its marks tapped")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    auto mark = [&](const char* type, const char* rect) {
        return qs(jstr(rig.lib.createItem(rig.library, Json{{"itemType", "annotation"}, {"parentItem", pdf}, {"annotationType", type},
            {"annotationText", ""}, {"annotationComment", ""}, {"annotationColor", "#a28ae5"}, {"annotationPageLabel", "1"},
            {"annotationSortIndex", "00000|000000|00000"}, {"annotationPosition", std::string(R"({"pageIndex":0,"rects":[[)") + rect + "]]}"}}), "key"));
    };
    auto line = mark("highlight", "72,655,140,682");
    auto area = mark("image", "50,560,450,740");  // (from the top, y 52 to 232)
    rig.openPdf(pdf);
    auto tap = [&](qreal x, qreal y) {
        rig.touch(rig.at(x, y));
        QTest::qWait(400);  // (not two taps)
        return rig.reader->selectedKey();
    };
    CHECK(tap(300, 190) == "");
    CHECK(tap(100, 124) == line);
    CHECK(tap(300, 190) == "");
    CHECK(tap(300, 232) == area);
    rig.shot("area");

    // chosen, a finger inside scrolls (nearer to it: all of the page is in sight); one on the line moves it
    auto* flick = rig.find("flick");
    auto frame = rig.reader->selectedFrame();
    const QVariant fits = rig.view()->property("fitZoom");
    auto zoom = [&](const QVariant& to) {
        QMetaObject::invokeMethod(rig.view(), "zoomAt", Q_ARG(QVariant, 200), Q_ARG(QVariant, 200), Q_ARG(QVariant, to));
        QTest::qWait(300);
    };
    zoom(fits.toReal() * 2);
    REQUIRE(rig.reader->selectedKey() == area);
    qreal before = flick->property("contentY").toReal();
    rig.drag(rig.at(250, 180), rig.at(250, 180) - QPoint(0, 90));
    QTest::qWait(300);
    CHECK(rig.reader->selectedFrame() == frame);
    CHECK(flick->property("contentY").toReal() > before + 50);
    zoom(fits);
    rig.reader->select(area);
    rig.drag(rig.at(200, 232), rig.at(230, 272));
    auto now = rig.reader->selectedFrame();
    CHECK(now.x() == doctest::Approx(frame.x() + 30).epsilon(0.06));
    CHECK(now.y() == doctest::Approx(frame.y() + 40).epsilon(0.06));
    CHECK(now.width() == doctest::Approx(frame.width()).epsilon(0.01));
    rig.reader->undo();

    // a word inside is held, the area chosen or not
    rig.reader->select(area);
    QPoint word = rig.at(90, 85);
    QTest::touchEvent(rig.window, rig.finger).press(++touchId, word, rig.window);
    CHECK(QTest::qWaitFor([&] { return rig.reader->hasSelection(); }));
    QTest::touchEvent(rig.window, rig.finger).release(touchId, word, rig.window);
    CHECK(rig.reader->selectedText() == "Hello");
    CHECK(rig.reader->selectedKey() == "");
}

TEST_CASE("a tablet shows the collections beside the items")
{
    Rig rig(false);
    rig.addPaper("Paper");
    rig.lib.createCollection(rig.library, "Reading");
    rig.begin({1200, 800});
    REQUIRE(rig.find("collections"));
    CHECK(rig.find("collections")->isVisible());
    rig.shot("tablet");
}

TEST_CASE("reader: a finger highlights; the highlight is selected, recoloured, commented, undone")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    rig.openPdf(pdf);
    auto plain = page1(rig.reader);
    rig.touch("tool-highlight");
    CHECK(rig.reader->tool() == Reader::Highlight);
    rig.drag(rig.at(80, 85), rig.at(200, 85));  // "Hello World" is at 72, 92 from the top
    auto all = rig.annotations(pdf);
    REQUIRE(all.size() == 1);
    CHECK(jstr(all[0], "annotationType") == "highlight");
    CHECK(jstr(all[0], "annotationText").find("World") != std::string::npos);
    CHECK(jstr(all[0], "annotationColor") == "#ffd400");
    CHECK(page1(rig.reader) != plain);
    rig.shot("highlight");

    rig.touch("tool-select");
    rig.touch(rig.at(100, 85));
    CHECK(rig.reader->selectedKey() == gui::jqs(all[0], "key"));
    rig.shot("selected");
    rig.reader->setSelectedColor("#ff6666");
    CHECK(jstr(rig.annotations(pdf)[0], "annotationColor") == "#ff6666");
    rig.touch("editComment");
    auto* text = rig.find("dialogText");
    REQUIRE(QTest::qWaitFor([&] { return text->isVisible(); }));
    text->setProperty("text", "my comment");
    rig.shot("comment");
    QMetaObject::invokeMethod(rig.view(), "forceActiveFocus");
    rig.accept();
    CHECK(jstr(rig.annotations(pdf)[0], "annotationComment") == "my comment");

    rig.reader->undo();
    rig.reader->undo();
    CHECK(jstr(rig.annotations(pdf)[0], "annotationColor") == "#ffd400");
    rig.reader->undo();
    CHECK(rig.annotations(pdf).empty());
    CHECK(page1(rig.reader) == plain);
    CHECK_FALSE(rig.reader->canUndo());
    while (rig.reader->canRedo())
        rig.reader->redo();
    CHECK(jstr(rig.annotations(pdf)[0], "annotationComment") == "my comment");
    rig.reader->removeAnnotation(gui::jqs(all[0], "key"));
    CHECK(rig.annotations(pdf).empty());
}

TEST_CASE("reader: links are seen: blue where the PDF has them black, in the page and in a part of it drawn sharper")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    auto file = rig.lib.attachmentFile(rig.library, *rig.lib.item(rig.library, pdf));
    writeLinkedPdf(file);  // "See [1] for the details." at (72, 92) from the top, black; "[1]" a link
    rig.openPdf(pdf);
    auto inkOf = [](const QImage& image, QRectF part, qreal scale) {  // (page points)
        int blue = 0, black = 0;
        for (int y = int(part.top() * scale); y < int(part.bottom() * scale); ++y)
            for (int x = int(part.left() * scale); x < int(part.right() * scale); ++x) {
                QColor c = image.pixelColor(x, y);
                if (std::min({c.red(), c.green(), c.blue()}) > 170)
                    continue;
                (c.blue() > c.red() + 50 ? blue : black) += 1;
            }
        return std::pair(blue, black);
    };
    auto page = page1(rig.reader);
    const qreal s = page.width() / 612.0;
    auto [blue, black] = inkOf(page, QRectF(94, 78, 16, 18), s);  // "[1]"
    CHECK(blue > 8);
    CHECK(black < blue / 4);
    auto [others, words] = inkOf(page, QRectF(72, 78, 20, 18), s);  // "See"
    CHECK(others == 0);
    CHECK(words > 8);
    rig.shot("links");
}

TEST_CASE("reader: a tapped annotation shows its comment, with formulas drawn, and a long one scrolls")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    rig.openPdf(pdf);
    rig.touch("tool-highlight");
    rig.drag(rig.at(75, 85), rig.at(250, 85));
    REQUIRE(rig.annotations(pdf).size() == 1);
    auto key = gui::jqs(rig.annotations(pdf)[0], "key");
    rig.touch("tool-select");
    rig.reader->setComment(key, "only words, no formula");
    rig.touch(rig.at(100, 85));
    REQUIRE(rig.reader->selectedKey() == key);
    auto* comment = rig.find("chosenComment");
    auto* formulas = rig.find("chosenFormulas");
    REQUIRE(comment);
    REQUIRE(formulas);
    CHECK_FALSE(formulas->isVisible());
    CHECK(comment->height() > 10);
    CHECK(comment->height() < 40);
    // formulas are drawn, not shown as they are written
    rig.reader->setComment(key, "white noise: $W(t)$ has no derivative, $\\frac{dW}{dt}$ is only a way to write it");
    CHECK(QTest::qWaitFor([&] { return formulas->isVisible() && formulas->height() > 20; }));
    CHECK(comment->height() == doctest::Approx(formulas->height()));
    rig.shot("formulas");
    // a long one is all there, scrolled, and the card stays on the screen
    QString lines;
    for (int i = 0; i < 60; ++i)
        lines += QString("line %1 with $x_{%1}$\n").arg(i);
    rig.reader->setComment(key, lines);
    CHECK(QTest::qWaitFor([&] { return formulas->height() > 900; }));
    CHECK(comment->height() < rig.view()->height() * 0.4);
    CHECK(comment->property("contentHeight").toReal() == doctest::Approx(formulas->height()));
    CHECK(comment->property("interactive").toBool());
    auto* card = rig.find("chosen");
    CHECK(QTest::qWaitFor([&] { return card->y() > 0 && card->y() + card->height() <= rig.view()->height(); }));
    rig.shot("long");
}

TEST_CASE("reader: on a turned phone the page is between what is cut out of the screen")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 6, &pdf);
    rig.openPdf(pdf);
    auto* flick = rig.find("flick");
    auto real = [&](const char* name) { return rig.view()->property(name).toReal(); };
    auto left = [&] { return real("leftEdge") - flick->property("contentX").toReal(); };  // of the page, on the screen
    auto right = [&] { return left() + rig.reader->property("contentWidth").toReal() * real("zoom"); };
    CHECK(left() == doctest::Approx(0));
    CHECK(right() == doctest::Approx(420));
    QMetaObject::invokeMethod(rig.view(), "goToPage", Q_ARG(QVariant, 3));
    QTest::qWait(250);
    const qreal at = real("topY");
    // turned: as wide as what is left, and at the same place
    rig.window->resize(874, 402);
    rig.cutOut({62, 0, 62, 21});
    QTest::qWait(300);
    CHECK(left() == doctest::Approx(62));
    CHECK(right() == doctest::Approx(874 - 62));
    CHECK(real("topY") == doctest::Approx(at).epsilon(0.01));
    rig.shot("turned");
    // larger, it can be moved until its ends are clear, and no further
    QMetaObject::invokeMethod(rig.view(), "zoomAt", Q_ARG(QVariant, 437), Q_ARG(QVariant, 200), Q_ARG(QVariant, real("zoom") * 2));
    QTest::qWait(100);
    CHECK(left() < 0);
    QMetaObject::invokeMethod(rig.view(), "scrollTo", Q_ARG(QVariant, -500), Q_ARG(QVariant, flick->property("contentY")));
    CHECK(left() == doctest::Approx(62));
    QMetaObject::invokeMethod(rig.view(), "scrollTo", Q_ARG(QVariant, 9000), Q_ARG(QVariant, flick->property("contentY")));
    CHECK(right() == doctest::Approx(874 - 62));
    QMetaObject::invokeMethod(rig.view(), "zoomAt", Q_ARG(QVariant, 437), Q_ARG(QVariant, 200), Q_ARG(QVariant, real("fitZoom")));
    // the words as wide as the screen: they are clear, their margins need not be
    rig.app->setFitsText(true);
    QMetaObject::invokeMethod(rig.view(), "fitText", Q_ARG(QVariant, true));
    QTest::qWait(300);
    const auto span = rig.view()->property("span").toRectF();
    REQUIRE(span.width() > 0);
    CHECK(left() + span.left() * real("zoom") >= 62);
    CHECK(left() + span.right() * real("zoom") <= 874 - 62);
    rig.shot("turned-text");
    // the camera at one side only
    rig.cutOut({40, 0, 0, 21});
    QTest::qWait(300);
    CHECK(left() + span.left() * real("zoom") >= 40);
    CHECK(left() + span.right() * real("zoom") <= 874);
    rig.app->setFitsText(false);
    QMetaObject::invokeMethod(rig.view(), "fitText", Q_ARG(QVariant, false));
    QTest::qWait(200);
    CHECK(left() == doctest::Approx(40));
    CHECK(right() == doctest::Approx(874));
    // a column under two taps
    QMetaObject::invokeMethod(rig.view(), "zoomInto", Q_ARG(QVariant, 200), Q_ARG(QVariant, 200));
    QTest::qWait(400);
    CHECK(real("zoom") > 0);
    // and upright again
    rig.cutOut({0, 59, 0, 34});
    rig.window->resize(402, 874);
    QTest::qWait(300);
    CHECK(rig.view()->property("byText").toBool() == false);
}

TEST_CASE("reader: from a held word on without lifting the finger, either way")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);  // "Hello World from OurNotes", "second line of text"
    rig.openPdf(pdf);
    auto text = [&] { return ss(rig.reader->selectedText().simplified()); };
    auto press = [&](QPoint at) { QTest::touchEvent(rig.window, rig.finger).press(++touchId, at, rig.window); };
    auto move = [&](QPoint at) {
        QTest::touchEvent(rig.window, rig.finger).move(touchId, at, rig.window);
        QTest::qWait(10);
    };
    auto lift = [&](QPoint at) { QTest::touchEvent(rig.window, rig.finger).release(touchId, at, rig.window); };
    const qreal zoom = rig.view()->property("zoom").toReal(), top = rig.view()->property("topY").toReal();
    const QPoint hello = rig.at(90, 85), world = rig.at(165, 85), ournotes = rig.at(300, 85), below = rig.at(110, 125);

    press(world);
    REQUIRE(QTest::qWaitFor([&] { return rig.reader->hasSelection(); }));
    CHECK(text() == "World");
    move(world + QPoint(3, 2));  // (a finger is never quite still)
    CHECK(text() == "World");
    move((world + ournotes) / 2);
    move(ournotes);
    CHECK(startsWith(text(), "World from O"));
    CHECK(rig.find("bubble")->opacity() < 0.05);  // (not under the finger)
    move(below);  // the next line
    CHECK(text().find("OurNotes sec") != std::string::npos);
    move(world);
    CHECK(text() == "World");
    move(hello);  // and to the left: the word stays whole
    CHECK(endsWith(text(), "lo World"));
    lift(hello);
    CHECK(endsWith(text(), "lo World"));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("bubble")->opacity() == 1; }));
    rig.shot("held-on");
    // nothing else has moved, and the handles go on from there
    CHECK(rig.view()->property("zoom").toReal() == zoom);
    CHECK(rig.view()->property("topY").toReal() == top);
    QPoint end = rig.middle(rig.find("lastHandle"));
    rig.drag(end, end + (ournotes - world));
    CHECK(text().find("World from") != std::string::npos);
    rig.touch(rig.at(300, 600));
    REQUIRE(QTest::qWaitFor([&] { return !rig.reader->hasSelection(); }));

    // the second of two taps, held: sooner, and on from there; no zoom
    QTest::qWait(400);
    QElapsedTimer clock;
    rig.touch(world);
    QTest::qWait(60);
    press(world);
    clock.start();
    REQUIRE(QTest::qWaitFor([&] { return rig.reader->hasSelection(); }));
    CHECK(clock.elapsed() < 420);
    move((world + ournotes) / 2);
    move(ournotes);
    lift(ournotes);
    CHECK(startsWith(text(), "World from O"));
    QTest::qWait(300);
    CHECK(rig.view()->property("zoom").toReal() == zoom);
    // two taps still zoom
    rig.touch(rig.at(300, 600));
    QTest::qWait(400);
    rig.touch(rig.at(300, 300));
    QTest::qWait(60);
    rig.touch(rig.at(300, 300));
    CHECK(QTest::qWaitFor([&] { return std::abs(rig.view()->property("zoom").toReal() - zoom) > zoom * 0.1; }));
    CHECK_FALSE(rig.reader->hasSelection());
    // where there are no words: nothing to go on from
    QTest::qWait(500);
    const QPoint bare = rig.window->contentItem()->mapToGlobal(QPointF(200, 700)).toPoint() - rig.window->position();
    press(bare);
    QTest::qWait(700);
    if (!rig.reader->hasSelection()) {
        move(bare - QPoint(40, 200));
        CHECK_FALSE(rig.reader->hasSelection());
    }
    lift(bare - QPoint(40, 200));
}

TEST_CASE("reader: a selecting finger held at the edge brings the page along, one hand is enough")
{
    Rig rig;
    // two pages of two columns, 40 numbered lines each
    std::vector<std::vector<PdfTextLine>> pages(2);
    for (int p = 0; p < 2; ++p)
        for (int i = 0; i < 40; ++i)
            for (int c = 0; c < 2; ++c) {
                PdfTextLine line;
                line.x = 60 + c * 260;
                line.y = 52 + i * 17;
                line.text = "p" + std::to_string(p) + "c" + std::to_string(c) + "line" + std::to_string(i) + " some words to fill it";
                pages[p].push_back(line);
            }
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    writeTextPdf(rig.lib.attachmentFile(rig.library, *rig.lib.item(rig.library, pdf)), pages);
    rig.openPdf(pdf);
    auto text = [&] { return ss(rig.reader->selectedText().simplified()); };
    auto press = [&](QPoint at) { QTest::touchEvent(rig.window, rig.finger).press(++touchId, at, rig.window); };
    auto move = [&](QPoint at) {
        QTest::touchEvent(rig.window, rig.finger).move(touchId, at, rig.window);
        QTest::qWait(10);
    };
    auto lift = [&](QPoint at) { QTest::touchEvent(rig.window, rig.finger).release(touchId, at, rig.window); };
    auto topY = [&] { return rig.view()->property("topY").toReal(); };
    auto lineY = [](int i) { return 52 + i * 17.0 + 6; };  // (in the page)
    // the left column as wide as the window, and more: much of the page is below
    QMetaObject::invokeMethod(rig.view(), "zoomInto", Q_ARG(QVariant, rig.at(100, lineY(3)).x()), Q_ARG(QVariant, rig.at(100, lineY(3)).y()));
    QTest::qWait(500);
    QMetaObject::invokeMethod(rig.view(), "goTo", Q_ARG(QVariant, 0));
    QTest::qWait(300);
    REQUIRE(rig.at(100, lineY(39)).y() > rig.window->height());
    const qreal left = rig.find("flick")->property("contentX").toReal();

    // down: the finger stays where it is, and the text comes to it, to the page's end and no further
    const QPoint word = rig.at(75, lineY(8)), low(rig.at(150, 0).x(), rig.window->height() - 70);
    const qreal start = topY();
    press(word);
    REQUIRE(QTest::qWaitFor([&] { return rig.reader->hasSelection(); }));
    CHECK(text() == "p0c0line8");
    QTest::qWait(200);
    CHECK(topY() == start);  // (nothing goes by itself)
    move((word + low) / 2);
    const qreal before = topY();
    QTest::qWait(150);
    CHECK(topY() == before);  // (nor in the middle)
    move(low);
    CHECK(QTest::qWaitFor([&] { return text().find("p0c0line39") != std::string::npos; }, 8000));
    CHECK(startsWith(text(), "p0c0line8"));
    INFO(text());
    CHECK(text().find("p1c0line") == std::string::npos);
    qreal rests = -1;
    CHECK(QTest::qWaitFor([&] { return rests == std::exchange(rests, topY()); }, 4000));
    CHECK(rig.at(100, 792).y() > rig.window->height() / 2);  // the page's end, not the next one's middle
    CHECK(rig.find("flick")->property("contentX").toReal() == doctest::Approx(left).epsilon(0.02));  // (the column stays)
    rig.shot("edge-down");
    // at the end of a line the column stays; at the very edge the next one comes
    auto flickX = [&] { return rig.find("flick")->property("contentX").toReal(); };
    const int middle = rig.window->height() / 2;
    move(QPoint(rig.window->width() - 16, middle));
    QTest::qWait(300);
    const qreal column = flickX();
    CHECK(column == doctest::Approx(left).epsilon(0.03));
    move(QPoint(rig.window->width() - 3, middle));
    CHECK(QTest::qWaitFor([&] { return rig.at(320, 0).x() < rig.window->width() - 100; }, 5000));
    move(QPoint(3, middle));
    CHECK(QTest::qWaitFor([&] { return rig.at(60, 0).x() > 0; }, 5000));
    // up again, without lifting it
    move(QPoint(low.x(), rig.window->height() / 2));
    const qreal still = topY();
    QTest::qWait(150);
    CHECK(topY() == still);
    move(QPoint(low.x(), 30));
    CHECK(QTest::qWaitFor([&] { return text().find("p0c0line1 ") != std::string::npos; }, 8000));
    CHECK(QTest::qWaitFor([&] { return rig.at(75, lineY(0)).y() > 60; }, 4000));  // (the first line under the bar)
    CHECK(endsWith(text(), "p0c0line8"));
    CHECK(topY() < still);
    lift(QPoint(low.x(), 30));
    const qreal lifted = topY();
    QTest::qWait(200);
    CHECK(topY() == doctest::Approx(lifted).epsilon(0.01));
    CHECK(QTest::qWaitFor([&] { return rig.find("bubble")->opacity() == 1; }));
    rig.reader->clearSelection();

    // a word near the edge does not run away as it is held, nor while the finger goes up from it
    QMetaObject::invokeMethod(rig.view(), "goTo", Q_ARG(QVariant, 0));
    QTest::qWait(300);
    int near = 0;
    while (rig.at(75, lineY(near + 1)).y() < rig.window->height() - 100)
        ++near;
    const QPoint edge = rig.at(75, lineY(near));
    press(edge);
    REQUIRE(QTest::qWaitFor([&] { return rig.reader->hasSelection(); }));
    const qreal here = topY();
    move(edge - QPoint(0, 25));
    move(edge - QPoint(0, 26));
    QTest::qWait(150);
    CHECK(topY() == here);
    lift(edge - QPoint(0, 26));

    // a handle does the same
    rig.reader->clearSelection();
    rig.reader->selectWord(75, lineY(8));
    QTest::qWait(300);
    const QPoint end = rig.middle(rig.find("lastHandle"));
    press(end);
    move(end + QPoint(0, 40));
    move(QPoint(end.x(), rig.window->height() - 60));
    CHECK(QTest::qWaitFor([&] { return text().find("p0c0line38") != std::string::npos; }, 8000));
    CHECK(startsWith(text(), "p0c0line8"));
    lift(QPoint(end.x(), rig.window->height() - 60));
    const qreal then = topY();
    QTest::qWait(200);
    CHECK(topY() == doctest::Approx(then).epsilon(0.01));
}

TEST_CASE("reader: a held word is selected, its ends moved, and marked")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    rig.openPdf(pdf);
    QPoint word = rig.at(90, 85);
    QTest::touchEvent(rig.window, rig.finger).press(++touchId, word, rig.window);
    REQUIRE(QTest::qWaitFor([&] { return rig.reader->hasSelection(); }));
    QTest::touchEvent(rig.window, rig.finger).release(touchId, word, rig.window);
    CHECK(rig.reader->selectedText() == "Hello");
    auto* end = rig.find("lastHandle");
    QPoint from = rig.middle(end);
    rig.drag(from, from + QPoint(60, 0));
    CHECK(rig.reader->selectedText().startsWith("Hello W"));
    rig.shot("selection");
    rig.reader->markSelection(true);
    REQUIRE(rig.annotations(pdf).size() == 1);
    CHECK(jstr(rig.annotations(pdf)[0], "annotationType") == "underline");
    CHECK_FALSE(rig.reader->hasSelection());
}

TEST_CASE("reader: a PDF is read aloud: a bar in the place of the tools, a tap on a word, the page goes along")
{
    FakeSpeaker::InTests fake;
    Rig rig;
    auto file = rig.dir / "paper.pdf";
    writePaperPdf(file);
    auto pdf = jstr(rig.lib.importAttachment(rig.library, file, ""), "key");
    rig.openPdf(pdf);
    auto* reader = rig.reader;
    auto* bar = rig.find("readAloudBar");
    auto shown = [&](const char* name) { return rig.find(name)->property("shown").toBool(); };
    CHECK(shown("tools"));
    CHECK_FALSE(shown("readAloudBar"));
    CHECK(reader->voice() == Reader::Silent);

    // from the reader's menu: from the first sentence in sight
    rig.touch("readerMenu");
    rig.waitOpened();
    rig.shot("read-aloud-menu");
    rig.touch("readAloudRow");
    REQUIRE(QTest::qWaitFor([&] { return reader->voice() != Reader::Silent; }));
    auto* voice = FakeSpeaker::last();
    REQUIRE(voice);
    CHECK(shown("readAloudBar"));
    CHECK_FALSE(shown("tools"));
    voice->say(15);
    CHECK(reader->voice() == Reader::Speaking);
    CHECK(rig.app->property("listening").toBool());  // (time read, without a touch)
    CHECK(reader->reading()->text() == "spoken");
    CHECK(reader->spokenWord().size() == 2);  // (broken at the end of a line)
    CHECK(rig.all("spokenWord").size() == 2);
    CHECK(reader->spokenSentence().size() == 3);
    QTest::qWait(350);
    rig.shot("read-aloud");
    // the marks are where the word is
    {
        const auto word = reader->spokenWord()[1].toRectF();
        const auto mark = rig.place(rig.all("spokenWord")[1]);
        CHECK(mark.contains(QPointF(rig.at(word.center().x(), word.center().y()))));
    }
    // it stays when the other bars go away
    rig.view()->setProperty("bars", false);
    QTest::qWait(300);
    CHECK(shown("readAloudBar"));
    CHECK(rig.place(bar).bottom() < rig.window->height());

    // pause, and on; a sentence on, and back
    rig.touch("readAloudPlay");
    CHECK(reader->voice() == Reader::Paused);
    CHECK_FALSE(rig.app->property("listening").toBool());
    rig.touch("readAloudPlay");
    CHECK(reader->voice() == Reader::Speaking);
    CHECK(rig.app->property("listening").toBool());
    rig.touch("readAloudOn");
    CHECK(reader->reading()->text() == "All");
    rig.touch("readAloudBack");
    CHECK(reader->reading()->text() == "Each");

    // a touch on a word: on from there, and the bars stay as they are
    REQUIRE(reader->voice() != Reader::Paused);
    rig.touch(rig.at(330, 135));
    CHECK(QTest::qWaitFor([&] { return reader->reading()->text() == "The"; }));
    CHECK_FALSE(rig.view()->property("bars").toBool());
    // beside the text: the bars, as ever
    rig.touch(rig.at(300, 500));
    CHECK(QTest::qWaitFor([&] { return rig.view()->property("bars").toBool(); }));
    CHECK(reader->reading()->text() == "The");

    // how fast: for every PDF, or this one alone, kept
    rig.touch("readAloudSpeed");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("paceBox")->opacity() == 1; }));
    rig.shot("read-aloud-speed");
    auto pace = [&](const QString& name) {
        for (auto* item : rig.all("pace"))
            if (item->property("text") == name)
                return rig.tap(item);
        FAIL("no such speed");
    };
    pace(gui::ReadAloud::speedName(1.5));
    CHECK(gui::ReadAloud::defaultSpeed() == 1.5);
    CHECK(reader->speed() == 1.5);
    CHECK_FALSE(reader->ownSpeed());
    rig.touch("readAloudOwnSpeed");
    CHECK(reader->ownSpeed());
    pace(gui::ReadAloud::speedName(2));
    CHECK(reader->speed() == 2);
    CHECK(gui::ReadAloud::defaultSpeed() == 1.5);
    CHECK(rig.lib.readerState(pdf).value("readAloudSpeed", 0.0) == 2);
    rig.touch("readAloudSpeed");
    CHECK(QTest::qWaitFor([&] { return !rig.find("paceBox")->isVisible(); }));
    REQUIRE(QTest::qWaitFor([&] { return !voice->texts.empty() && voice->texts[0].rate == 2; }));

    // how loud: every PDF, on this device; the system's voice no louder than it is
    rig.touch("readAloudSpeed");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("paceBox")->opacity() == 1; }));
    rig.touch("readAloudVolume");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("volumeBox")->opacity() == 1 && !rig.find("paceBox")->isVisible(); }));
    rig.shot("read-aloud-volume");
    {
        auto* slider = rig.find("volume");
        REQUIRE(slider);
        CHECK(slider->property("to").toReal() == 1);
        const auto at = [&](double part) { return slider->mapToScene(QPointF(44 + 12 + (slider->width() - 44 - 62 - 24) * part, slider->height() / 2)).toPoint(); };
        rig.drag(at(1), at(0.5), 12);
        CHECK(std::abs(gui::Speaker::volume() - 0.55) < 0.06);
        CHECK(Config(rig.config.path()).get("/readAloud/volume", 0.0) == gui::Speaker::volume());
        REQUIRE(QTest::qWaitFor([&] { return !voice->texts.empty() && voice->texts[0].volume == gui::Speaker::volume(); }));
        CHECK(reader->voice() != Reader::Silent);
        gui::Speaker::setVolume(1);
    }
    rig.touch("readAloudVolume");
    CHECK(QTest::qWaitFor([&] { return !rig.find("volumeBox")->isVisible(); }));
    REQUIRE(QTest::qWaitFor([&] { return !voice->texts.empty() && voice->texts[0].volume == 1; }));

    // zoomed in, the page goes along with the words, down and across
    auto inSight = [&] {
        const auto word = reader->spokenWord().value(0).toRectF();
        const QPointF at = rig.at(word.center().x(), word.center().y());
        return at.x() > 0 && at.x() < rig.window->width() && at.y() > 60 && at.y() < rig.place(bar).top();
    };
    rig.view()->setProperty("bars", false);
    QMetaObject::invokeMethod(rig.view(), "zoomInto", Q_ARG(QVariant, rig.at(150, 170).x()), Q_ARG(QVariant, rig.at(150, 170).y()));
    QTest::qWait(500);
    REQUIRE(reader->readAloudAt(80, 191));
    CHECK(QTest::qWaitFor(inSight));
    rig.touch("readAloudOn");  // the next column
    CHECK(reader->reading()->text() == "The");
    CHECK(QTest::qWaitFor(inSight, 2000));
    QTest::qWait(400);
    rig.shot("read-aloud-zoomed");
    while (reader->spokenWord().value(0).toRectF().top() < reader->pageTop(1))
        REQUIRE(voice->next());
    voice->say(12);
    CHECK(QTest::qWaitFor(inSight, 2000));
    QTest::qWait(400);
    // so far that a column does not fit: the word is kept in the middle, as the page's edges let it be
    {
        const qreal was = rig.view()->property("zoom").toReal();
        auto* flick = rig.find("flick");
        auto off = [&] {
            const auto word = reader->spokenWord().value(0).toRectF();
            const qreal top = rig.view()->property("bars").toBool() ? rig.find("readerBar")->height() : 0;
            const QPointF to = rig.at(word.center().x(), word.center().y()) - QPointF(rig.window->width() / 2.0, (top + rig.place(bar).top()) / 2);
            auto one = [&](qreal way, const char* at, const char* size, qreal seen) {
                const qreal now = flick->property(at).toReal(), end = flick->property(size).toReal() - seen;
                return way > 0 ? std::min(way, end - now) : std::max(way, -now);
            };
            return std::hypot(one(to.x(), "contentX", "contentWidth", flick->width()), one(to.y(), "contentY", "contentHeight", flick->height()));
        };
        QMetaObject::invokeMethod(rig.view(), "zoomAt", Q_ARG(QVariant, 200), Q_ARG(QVariant, 400), Q_ARG(QVariant, was * 2.2));
        for (int i = 0; i < 4; ++i) {
            voice->say(5);
            CHECK(QTest::qWaitFor([&] { return off() < 12; }, 3000));
        }
        rig.shot("read-aloud-close-up");
        QMetaObject::invokeMethod(rig.view(), "zoomAt", Q_ARG(QVariant, 200), Q_ARG(QVariant, 400), Q_ARG(QVariant, was));
        QTest::qWait(300);
        voice->say(2);
        CHECK(QTest::qWaitFor(inSight, 2000));
        QTest::qWait(400);
    }
    // scrolled away by a finger: it stays there, until a button of the bar is touched
    rig.drag({200, 250}, {200, 700}, 8, 60);
    rig.drag({200, 250}, {200, 700}, 8, 60);
    REQUIRE_FALSE(inSight());
    QTest::qWait(200);
    const auto stood = rig.find("flick")->property("contentY").toReal();
    voice->say(3);
    QTest::qWait(400);
    CHECK(rig.find("flick")->property("contentY").toReal() == stood);
    rig.touch("readAloudOn");
    CHECK(QTest::qWaitFor(inSight, 2000));

    // Back (the system's) ends it first, and the tools are there again
    QTest::keyClick(rig.window, Qt::Key_Back);
    CHECK(reader->voice() == Reader::Silent);
    CHECK(reader->spokenWord().isEmpty());
    CHECK(rig.all("spokenWord").isEmpty());
    rig.view()->setProperty("bars", true);
    CHECK(QTest::qWaitFor([&] { return shown("tools"); }));
    CHECK_FALSE(shown("readAloudBar"));

    // from chosen words; no voice: it is said
    QMetaObject::invokeMethod(rig.view(), "zoomTo", Q_ARG(QVariant, 200), Q_ARG(QVariant, 300), Q_ARG(QVariant, rig.view()->property("fitZoom")));
    QTest::qWait(400);
    QMetaObject::invokeMethod(rig.view(), "scrollTo", Q_ARG(QVariant, 0), Q_ARG(QVariant, 0));
    QTest::qWait(200);
    reader->selectWord(112, 191);
    REQUIRE(reader->hasSelection());
    QTest::qWait(250);
    rig.shot("read-aloud-selection");
    rig.window->resize(360, 700);  // (a small phone: all of it is there)
    QTest::qWait(300);
    CHECK(rig.place(rig.find("bubble")).left() >= 0);
    CHECK(rig.place(rig.find("bubble")).right() <= 360);
    rig.shot("read-aloud-small");
    rig.window->resize(420, 860);
    QTest::qWait(300);
    rig.touch("readSelection");
    CHECK(reader->voice() != Reader::Silent);
    CHECK_FALSE(reader->hasSelection());
    CHECK(reader->reading()->text() == "text");
    emit FakeSpeaker::last()->failed("There is no voice");
    CHECK(reader->voice() == Reader::Silent);

    // dark pages, on a small phone turned on its side
    reader->setDark(true);
    rig.window->resize(640, 340);
    QTest::qWait(500);
    REQUIRE(reader->readAloudAt(125, 191));
    FakeSpeaker::last()->say(3);
    QTest::qWait(500);
    CHECK(inSight());
    rig.shot("read-aloud-dark");
    // left while it reads
    QMetaObject::invokeMethod(rig.window, "leave");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("readerPage") == nullptr; }));
    CHECK(QTest::qWaitFor([&] { return !FakeSpeaker::last() || FakeSpeaker::last()->texts.empty(); }));
    // its own speed is there again, and that of all in the settings
    rig.window->resize(420, 860);
    rig.openPdf(pdf);
    CHECK(rig.reader->ownSpeed());
    CHECK(rig.reader->speed() == 2);
    QMetaObject::invokeMethod(rig.window, "openSettings");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("readAloudSpeeds") != nullptr; }));
    CHECK(rig.find("readAloudSpeeds")->property("current").toReal() == 1.5);
    rig.window->resize(360, 2000);
    rig.shot("read-aloud-settings");
    REQUIRE(rig.find("readAloudVolume"));
    CHECK(rig.find("readAloudVolume")->property("value").toReal() == 1);
    rig.app->setReadAloudSpeed(1.25);
    CHECK(rig.find("readAloudSpeeds")->property("current").toReal() == 1.25);
    CHECK(rig.reader->speed() == 2);
}

TEST_CASE("reader: chosen words are translated, at the bottom of the page")
{
    std::vector<std::string> asked;
    std::mutex lock;
    auto before = std::exchange(Translator::service(), [&](const std::string& text, const std::string& target) {
        std::lock_guard g(lock);
        asked.push_back(target + ":" + text);
        if (text == "World")
            throw Error("no network");
        formats::Translation t;
        t.text = target == "ja" ? "こんにちは" : "你好";
        t.source = "en";
        t.target = target;
        t.phonetic = "həˈlō";
        t.dictionary = {{"感叹词", {"你好", "喂"}}, {"名词", {"招呼", "问候"}}};
        return t;
    });
    {
        Rig rig;
        rig.config.set("/translate/target", "zh-CN");
        std::string pdf;
        rig.addPaper("Paper", 0, &pdf);
        rig.openPdf(pdf);
        auto shown = [&] { return rig.find("translation")->property("text").toString(); };
        rig.reader->selectWord(90, 85);
        rig.touch("translateSelection");
        REQUIRE(QTest::qWaitFor([&] { return shown() == QString::fromUtf8("你好"); }));
        CHECK(asked == std::vector<std::string>{"zh-CN:Hello"});
        CHECK_FALSE(rig.find("tools")->property("shown").toBool());
        rig.shot("translation");
        // the next words as well; what went wrong is said
        rig.reader->selectWord(165, 85);
        REQUIRE(QTest::qWaitFor([&] { return shown() == "no network"; }));
        CHECK(rig.find("translateThere")->isVisible());  // (Google's own page)
        QTest::qWait(300);
        rig.shot("translation-refused");
        // into another language, kept
        rig.reader->selectWord(90, 85);
        REQUIRE(QTest::qWaitFor([&] { return shown() == QString::fromUtf8("你好"); }));
        rig.touch("translateInto");
        QTest::qWait(500);
        rig.shot("languages");
        QMetaObject::invokeMethod(rig.window, "back");
        rig.view()->findChild<Translator*>("translator")->setTarget("ja");
        REQUIRE(QTest::qWaitFor([&] { return shown() == QString::fromUtf8("こんにちは"); }));
        CHECK(rig.config.get("/translate/target", "").get<std::string>() == "ja");
        // back: it goes, then the selection, then the page
        QTest::qWait(400);
        QMetaObject::invokeMethod(rig.window, "back");
        CHECK_FALSE(rig.find("translationCard")->property("shown").toBool());
        CHECK(rig.reader->hasSelection());
        QMetaObject::invokeMethod(rig.window, "back");
        CHECK_FALSE(rig.reader->hasSelection());
        CHECK(rig.find("readerPage")->isVisible());
    }
    Translator::service() = before;
}

TEST_CASE("an item's fields changed on the phone; the authors, a line each")
{
    Rig rig;
    auto key = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "journalArticle"}, {"title", "A papper"}, {"date", "2024"},
        {"creators", Json::array({Json{{"creatorType", "author"}, {"firstName", "Ada"}, {"lastName", "Lovelace"}},
                                  Json{{"creatorType", "author"}, {"firstName", "Jan"}, {"lastName", "Van Der Berg"}},
                                  Json{{"creatorType", "author"}, {"name", "Bell Labs Research"}},
                                  Json{{"creatorType", "editor"}, {"firstName", "Charles"}, {"lastName", "Babbage"}}})}}), "key");
    auto of = [&](const char* name) {
        for (auto& f : rig.app->fields(qs(key)))
            if (f.toMap()["name"] == name)
                return f.toMap();
        return QVariantMap();
    };
    CHECK(rig.app->fields(qs(key)).first().toMap()["name"] == "title");
    CHECK(of("creators")["value"] == "Ada Lovelace\nVan Der Berg, Jan\nBell Labs Research\nCharles Babbage (Editor)");
    CHECK(of("DOI")["main"].toBool());
    CHECK_FALSE(of("callNumber")["main"].toBool());
    auto creators = [&] { return rig.lib.item(rig.library, key)->at("creators"); };
    const Json before = creators();
    auto version = rig.lib.item(rig.library, key)->dump();
    CHECK(rig.app->setField(qs(key), "creators", of("creators")["value"].toString() + "\n\n").isEmpty());
    CHECK(rig.lib.item(rig.library, key)->dump() == version);  // (nothing was changed)
    // one more in the middle, one gone, one put right: the others as they were
    rig.app->setField(qs(key), "creators", "Grace Hopper\nVan Der Berg, Jan\nBell Laboratories Research\nCharles Babbage (Editor)");
    CHECK(creators() == Json::array({Json{{"firstName", "Grace"}, {"lastName", "Hopper"}, {"creatorType", "author"}}, before[1],
                                     Json{{"name", "Bell Laboratories Research"}, {"creatorType", "author"}}, before[3]}));

    QMetaObject::invokeMethod(rig.window, "openDetails", Q_ARG(QVariant, qs(key)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("itemMenu") != nullptr; }));
    QTest::qWait(500);
    rig.touch("itemMenu");
    QTest::qWait(300);
    rig.touch("editDetails");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("field-title") != nullptr; }));
    QTest::qWait(600);
    rig.shot("edit");
    rig.touch("field-title");
    auto* title = rig.find("field-title");
    REQUIRE(QTest::qWaitFor([&] { return title->hasActiveFocus(); }));
    title->setProperty("text", "A paper");
    rig.touch("field-date");  // left: kept
    CHECK(jstr(*rig.lib.item(rig.library, key), "title") == "A paper");
    CHECK_FALSE(rig.find("field-callNumber")->isVisible());
    rig.touch("moreFields");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("field-callNumber")->isVisible(); }));
    rig.shot("edit-more");
    rig.find("field-volume")->setProperty("text", "12");
    // the page left with the way back: what is still written in is kept as well
    QMetaObject::invokeMethod(rig.window, "back");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("editPage") == nullptr; }));
    CHECK(jstr(*rig.lib.item(rig.library, key), "volume") == "12");
    CHECK(rig.find("itemTitle")->property("text") == "A paper");
}

TEST_CASE("a tablet's keyboard: through a PDF, and in a note")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 20, &pdf);
    rig.openPdf(pdf);
    auto y = [&] { return rig.find("flick")->property("contentY").toReal(); };
    QTest::keyClick(rig.window, Qt::Key_Space);
    QTest::qWait(400);
    const qreal one = y();
    CHECK(one > 500);
    QTest::keyClick(rig.window, Qt::Key_Space);
    QTest::keyClick(rig.window, Qt::Key_Space);  // (before the first has come to its end)
    QTest::qWait(400);
    CHECK(y() == doctest::Approx(3 * one).epsilon(0.02));
    QTest::keyClick(rig.window, Qt::Key_Space, Qt::ShiftModifier);
    QTest::qWait(400);
    CHECK(y() == doctest::Approx(2 * one).epsilon(0.02));
    const int page = rig.view()->property("page").toInt();
    QTest::keyClick(rig.window, Qt::Key_Right);
    CHECK(rig.view()->property("page").toInt() == page + 1);
    QTest::keyClick(rig.window, Qt::Key_End);
    CHECK(rig.view()->property("page").toInt() == 19);
    const qreal zoom = rig.view()->property("zoom").toReal();
    QTest::keySequence(rig.window, QKeySequence(QKeySequence::ZoomIn));
    REQUIRE(QTest::qWaitFor([&] { return rig.view()->property("zoom").toReal() > 1.2 * zoom; }));
    QTest::keySequence(rig.window, QKeySequence(QKeySequence::Find));
    CHECK(rig.view()->property("finding").toBool());
    QTest::keyClick(rig.window, Qt::Key_Escape);
    CHECK_FALSE(rig.view()->property("finding").toBool());
    QTest::keyClick(rig.window, Qt::Key_Escape);
    REQUIRE(QTest::qWaitFor([&] { return !rig.find("readerPage"); }));

    auto key = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"note", "<p>Text</p>"}}), "key");
    QMetaObject::invokeMethod(rig.window, "openNote", Q_ARG(QVariant, qs(key)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));
    QTest::qWait(500);
    rig.touch("noteEdit");
    auto* text = rig.find("noteText");
    REQUIRE(QTest::qWaitFor([&] { return text->hasActiveFocus(); }));
    text->setProperty("cursorPosition", 4);
    QTest::keySequence(rig.window, QKeySequence("Ctrl+B"));
    for (char c : std::string(" strong"))
        QTest::keyClick(rig.window, c);
    auto* editing = rig.find("notePage")->findChild<NoteEditing*>("noteEditing");
    auto html = [&] { editing->save(); return jstr(*rig.lib.item(rig.library, key), "note"); };
    CHECK(html().find("Text<strong> strong</strong>") != std::string::npos);
    QTest::keySequence(rig.window, QKeySequence(QKeySequence::Undo));
    CHECK(html().find("Text<strong> </strong>") != std::string::npos);  // (a word at a time)
    QTest::keySequence(rig.window, QKeySequence(QKeySequence::Redo));
    CHECK(html().find("Text<strong> strong</strong>") != std::string::npos);
}

TEST_CASE("a tablet: the lists stay beside the page while one goes from part to part")
{
    Rig rig(false);
    std::string pdf;
    rig.addPaper("Paper", 40, &pdf);
    rig.begin({1180, 820});
    rig.openPdf(pdf);
    rig.touch("listsButton");
    auto* lists = rig.find<QObject>("lists");
    REQUIRE(QTest::qWaitFor([&] { return lists->property("opened").toBool(); }));
    auto* pages = rig.find("smallPages");
    QTest::qWait(300);
    const int before = rig.view()->property("page").toInt();
    rig.touch(pages->mapToScene({pages->width() * 5 / 6, 260}).toPoint());  // the third across, the second row
    QTest::qWait(400);
    CHECK(rig.view()->property("page").toInt() > before + 2);
    CHECK(lists->property("opened").toBool());
    rig.shot("tablet-lists");
    rig.touch(QPoint(200, 400));  // beside them: away
    REQUIRE(QTest::qWaitFor([&] { return !lists->property("visible").toBool(); }));
}

TEST_CASE("reader: back closes the lists beside the page, then the page")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    rig.openPdf(pdf);
    auto* lists = rig.window->findChild<QObject*>("lists");
    REQUIRE(lists);
    QMetaObject::invokeMethod(lists, "open");
    REQUIRE(QTest::qWaitFor([&] { return lists->property("opened").toBool(); }));
    rig.shot("lists");
    rig.window->close();  // (what Android asks for when nothing took its back key: a popup does not)
    REQUIRE(QTest::qWaitFor([&] { return !lists->property("visible").toBool(); }));
    REQUIRE(rig.find("readerPage"));
    CHECK(rig.find("readerPage")->isVisible());
    // a dialog as well
    rig.reader->setTool(Reader::Text);
    rig.touch(rig.at(200, 300));
    auto* text = rig.window->findChild<QObject*>("dialog");
    REQUIRE(text);
    REQUIRE(QTest::qWaitFor([&] { return text->property("opened").toBool(); }));
    rig.window->close();
    REQUIRE(QTest::qWaitFor([&] { return !text->property("visible").toBool(); }));
    CHECK(rig.window->isVisible());
    CHECK(rig.find("readerPage")->isVisible());
    CHECK(rig.annotations(pdf).empty());
    QTest::keyClick(rig.window, Qt::Key_Back);
    CHECK(QTest::qWaitFor([&] { auto* page = rig.find("readerPage"); return !page || !page->isVisible(); }));
}

TEST_CASE("reader: drawing, erasing; a second finger zooms in place of drawing")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    rig.openPdf(pdf);
    rig.reader->setTool(Reader::Ink);
    CHECK(rig.reader->color() == "#2ea8e5");  // (each tool has its own; a line in yellow is hard to see)
    rig.drag(rig.at(100, 300), rig.at(400, 300), 30);
    auto all = rig.annotations(pdf);
    REQUIRE(all.size() == 1);
    CHECK(jstr(all[0], "annotationType") == "ink");
    auto paths = all[0]["annotationPosition"]["paths"];
    REQUIRE(paths.size() == 1);
    CHECK(paths[0].size() > 20);
    CHECK(paths[0][0].get<double>() == doctest::Approx(100).epsilon(0.02));
    CHECK(paths[0][1].get<double>() == doctest::Approx(492).epsilon(0.01));  // (from the page's foot)
    rig.shot("ink");

    // the first finger of a zoom draws nothing
    auto zoom = rig.view()->property("zoom").toReal();
    QPoint a = rig.at(200, 400), b = a + QPoint(60, 0);
    QTest::touchEvent(rig.window, rig.finger).press(++touchId, a, rig.window);
    QTest::touchEvent(rig.window, rig.finger).move(touchId, a + QPoint(3, 3), rig.window);
    QTest::touchEvent(rig.window, rig.finger).move(touchId, a + QPoint(3, 3), rig.window).press(2, b, rig.window);
    for (int i = 1; i <= 10; ++i)
        QTest::touchEvent(rig.window, rig.finger).move(touchId, a - QPoint(5 * i, 0), rig.window).move(2, b + QPoint(5 * i, 0), rig.window);
    QTest::touchEvent(rig.window, rig.finger).release(touchId, a - QPoint(50, 0), rig.window).release(2, b + QPoint(50, 0), rig.window);
    CHECK(rig.annotations(pdf).size() == 1);
    CHECK(rig.reader->stroke().isEmpty());
    CHECK(rig.view()->property("zoom").toReal() > zoom * 1.8);

    // erased in the middle: two lines are left; undone as one
    rig.reader->setTool(Reader::Eraser);
    auto* flick = rig.find("flick");
    flick->setProperty("contentX", 100 * rig.view()->property("zoom").toReal());
    rig.drag(rig.at(250, 280), rig.at(250, 320));
    all = rig.annotations(pdf);
    REQUIRE(all.size() == 1);
    CHECK(all[0]["annotationPosition"]["paths"].size() == 2);
    rig.reader->undo();
    CHECK(rig.annotations(pdf)[0]["annotationPosition"]["paths"].size() == 1);
}

TEST_CASE("reader: Draw can make a straight line or an arrow")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    rig.openPdf(pdf);
    rig.reader->setTool(Reader::Ink);

    rig.reader->setInkMode("line");
    CHECK(rig.reader->inkMode() == "line");
    rig.drag(rig.at(100, 340), rig.at(400, 340), 8);
    auto all = rig.annotations(pdf);
    REQUIRE(all.size() == 1);
    CHECK(jstr(all[0], "annotationType") == "ink");
    CHECK(all[0]["annotationPosition"]["paths"].size() == 1);
    CHECK(all[0]["annotationPosition"]["paths"][0].size() == 4);

    rig.reader->setInkMode("arrow");
    rig.drag(rig.at(100, 380), rig.at(400, 380), 8);
    all = rig.annotations(pdf);
    REQUIRE(all.size() == 2);
    CHECK(all[1]["annotationPosition"]["paths"].size() == 3);
    CHECK(all[1]["annotationPosition"]["paths"][0].size() == 4);

    // rubbed across the middle, two pieces of the line are left, and of the arrow its head too
    rig.reader->setTool(Reader::Eraser);
    rig.drag(rig.at(250, 325), rig.at(250, 395));
    auto pathsOf = [&](const std::string& key) { return (*rig.lib.item(rig.library, key))["annotationPosition"]["paths"]; };
    const auto line = pathsOf(jstr(all[0], "key")), arrow = pathsOf(jstr(all[1], "key"));
    REQUIRE(line.size() == 2);
    CHECK(line[0][0].get<double>() == doctest::Approx(100).epsilon(0.03));
    CHECK(line[0][2].get<double>() > 220);
    CHECK(line[0][2].get<double>() < 249);
    CHECK(line[1][0].get<double>() > 251);
    CHECK(line[1][2].get<double>() == doctest::Approx(400).epsilon(0.02));
    CHECK(arrow.size() == 4);
    rig.reader->undo();
    CHECK(pathsOf(jstr(all[0], "key")).size() == 1);
    rig.reader->setInkMode("freehand");
}

TEST_CASE("reader: a text box is as high as its text, and is brought back onto the page")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    rig.openPdf(pdf);
    rig.reader->addText(100, 300, "shshxjsjsshshxjsjs", 14);
    auto frame = rig.reader->selectedFrame();
    CHECK(frame.height() < 30);
    // narrower than its one word: the word goes on in the next lines, inside the frame
    CHECK(rig.reader->begin(frame.right(), frame.bottom(), 20));
    rig.reader->move(frame.left() + 50, frame.bottom());
    auto during = rig.reader->dragFrame();
    rig.reader->end();
    auto now = rig.reader->selectedFrame();
    CHECK(now.width() == doctest::Approx(50).epsilon(0.03));
    CHECK(now.height() > 45);
    CHECK(during.height() == doctest::Approx(now.height()).epsilon(0.02));
    auto drawn = page1(rig.reader);
    qreal s = drawn.width() / 612.0;
    auto paper = rig.reader->pagePlace(0);
    auto coloured = [&](QRectF part) {
        part.translate(-paper.topLeft());
        int n = 0;
        for (int y = int(part.top() * s); y < int(part.bottom() * s); ++y)
            for (int x = int(part.left() * s); x < int(part.right() * s); ++x) {
                QColor c = drawn.pixelColor(x, y);
                n += std::max({c.red(), c.green(), c.blue()}) - std::min({c.red(), c.green(), c.blue()}) > 60;
            }
        return n;
    };
    CHECK(coloured(now) > 50);
    CHECK(coloured(QRectF(now.right() + 3, now.top(), 200, now.height() + 100)) == 0);
    CHECK(coloured(QRectF(now.left() - 20, now.bottom() + 2, 200, 100)) == 0);

    // one made elsewhere that reaches beside the page: its corner out there is taken hold of
    auto wide = rig.annotations(pdf)[0];
    rig.lib.updateItem(rig.library, jstr(wide, "key"), [](Json& d) {
        d["annotationPosition"]["rects"] = Json::array({Json::array({400, 500, 700, 530})});
    });
    rig.reader->select(gui::jqs(wide, "key"));
    CHECK(QTest::qWaitFor([&] { return rig.reader->selectedFrame().width() > 250; }, 3000));  // (it hears of the change)
    frame = rig.reader->selectedFrame();
    CHECK(frame.right() - paper.left() == doctest::Approx(700).epsilon(0.005));
    CHECK(rig.reader->begin(frame.right(), frame.bottom(), 20));
    rig.reader->move(frame.right() + 80, frame.bottom());  // (no farther out)
    rig.reader->end();
    CHECK(rig.reader->selectedFrame() == frame);
    CHECK(rig.reader->begin(frame.right(), frame.bottom(), 20));
    rig.reader->move(paper.left() + 560, frame.bottom());
    rig.reader->end();
    CHECK(rig.reader->selectedFrame().right() - paper.left() == doctest::Approx(560).epsilon(0.005));
}

TEST_CASE("reader: a text box is made smaller and larger with its text")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    rig.openPdf(pdf);
    auto size = [&] { return rig.annotations(pdf)[0]["annotationPosition"]["fontSize"].get<double>(); };
    rig.reader->addText(100, 300, "one frame for the whole horizon");
    REQUIRE(rig.annotations(pdf).size() == 1);
    CHECK(size() == rig.reader->document()->newTextSize(0, {}));  // (as large as the page's text)
    rig.reader->removeAnnotation(rig.reader->selectedKey());

    rig.reader->addText(100, 300, "one frame for the whole horizon", 14);
    REQUIRE(size() == 14);
    const auto was = rig.reader->selectedFrame();
    rig.shot("text-size");
    rig.touch("smallerText");
    CHECK(size() == 12);
    rig.touch("smallerText");
    CHECK(size() == 11);
    auto now = rig.reader->selectedFrame();
    CHECK(now.width() == doctest::Approx(was.width() * 11 / 14).epsilon(0.01));
    CHECK(now.height() == doctest::Approx(was.height() * 11 / 14).epsilon(0.1));
    CHECK(now.topLeft() == was.topLeft());
    rig.shot("text-smaller");
    rig.touch("largerText");
    rig.touch("largerText");
    CHECK(size() == 14);
    CHECK(rig.reader->selectedFrame().width() == doctest::Approx(was.width()).epsilon(0.01));
    rig.reader->undo();
    CHECK(size() == 12);
    // the next one is as large
    rig.reader->addText(100, 500, "another");
    auto all = rig.annotations(pdf);
    REQUIRE(all.size() == 2);
    CHECK(all[0]["annotationPosition"]["fontSize"] == 12);
    CHECK(all[1]["annotationPosition"]["fontSize"] == 12);
    // the least and the most there is
    for (int i = 0; i < 30; ++i)
        rig.reader->resizeText(false);
    CHECK(rig.reader->selected()["textSize"].toDouble() == 6);
    CHECK(!rig.find("smallerText")->isEnabled());
    for (int i = 0; i < 30; ++i)
        rig.reader->resizeText(true);
    CHECK(rig.reader->selected()["textSize"].toDouble() == 72);
    CHECK(!rig.find("largerText")->isEnabled());
    CHECK(rig.reader->selectedFrame().right() <= rig.reader->pagePlace(0).right() + 0.5);
}

TEST_CASE("reader: text, a note and a picture on the page; moved and resized")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    rig.openPdf(pdf);
    rig.reader->addText(100, 300, "A line with $\\frac{a}{b}$");
    REQUIRE(rig.annotations(pdf).size() == 1);
    auto text = rig.annotations(pdf)[0];
    CHECK(jstr(text, "annotationType") == "text");
    CHECK(rig.reader->selectedKey() == gui::jqs(text, "key"));  // to be moved at once
    rig.shot("text");
    auto frame = rig.reader->selectedFrame();
    rig.drag(rig.at(frame.center().x(), frame.center().y()), rig.at(frame.center().x() + 50, frame.center().y() + 100));
    auto now = rig.reader->selectedFrame();
    CHECK(now.x() == doctest::Approx(frame.x() + 50).epsilon(0.05));
    CHECK(now.y() == doctest::Approx(frame.y() + 100).epsilon(0.02));
    CHECK(now.width() == doctest::Approx(frame.width()).epsilon(0.01));

    rig.reader->addNote(400, 200, "remember");
    CHECK(rig.annotations(pdf).size() == 2);

    QImage image(300, 150, QImage::Format_RGB32);
    image.fill(Qt::red);
    QGuiApplication::clipboard()->setImage(image);
    REQUIRE(rig.reader->clipboardHasPicture());
    rig.reader->pastePicture(300, 600);
    REQUIRE(rig.annotations(pdf).size() == 3);
    CHECK(rig.reader->selected()["picture"].toBool());
    auto drawn = page1(rig.reader);
    qreal s = drawn.width() / 612.0;
    CHECK(drawn.pixelColor(int(300 * s), int(600 * s)) == QColor(Qt::red));
    rig.shot("picture");
    frame = rig.reader->selectedFrame();
    rig.drag(rig.at(frame.right(), frame.bottom()), rig.at(frame.right() + 60, frame.bottom() + 30));
    now = rig.reader->selectedFrame();
    CHECK(now.width() > frame.width() + 30);
    CHECK(now.width() / now.height() == doctest::Approx(2).epsilon(0.02));
    // deleted, and brought back with its file
    auto key = rig.reader->selectedKey();
    rig.reader->removeAnnotation(key);
    CHECK(rig.annotations(pdf).size() == 2);
    rig.reader->undo();
    REQUIRE(rig.annotations(pdf).size() == 3);
    CHECK(page1(rig.reader).pixelColor(int(300 * s), int(600 * s)) == QColor(Qt::red));
}

TEST_CASE("reader: scrolling, a fling, zooming; a sharp part when far in; where it was left")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Long", 40, &pdf);
    rig.openPdf(pdf);
    auto* flick = rig.find("flick");
    auto y = [&] { return flick->property("contentY").toReal(); };
    CHECK(y() == 0);
    rig.drag({200, 600}, {200, 400}, 12, 150);  // held still at its end
    int least = QGuiApplication::styleHints()->startDragDistance();  // (no jump by it: as far less)
    CHECK(y() == doctest::Approx(200 - least).epsilon(0.02));
    QTest::qWait(200);
    CHECK(y() == doctest::Approx(200 - least).epsilon(0.02));
    rig.drag({200, 700}, {200, 300}, 6);
    qreal after = y();
    REQUIRE(QTest::qWaitFor([&] { return y() > after + 100; }));  // goes on by itself
    // a touch stops it
    rig.drag({200, 400}, {200, 401}, 1, 150);
    // a light push goes on for about half a second's way, and comes to rest
    after = y();
    rig.drag({200, 500}, {200, 440}, 6);
    qreal let = y();
    REQUIRE(QTest::qWaitFor([&] { qreal was = y(); QTest::qWait(60); return y() == was; }, 6000));
    CHECK(let > after + 30);
    CHECK(y() > let + 60);
    CHECK(y() < let + 1500);
    after = y();
    QTest::qWait(150);
    CHECK(y() == doctest::Approx(after));
    CHECK(rig.reader->pages()->rowCount() <= 6);
    CHECK(rig.annotations(pdf).empty());

    qreal zoom = rig.view()->property("zoom").toReal();
    QPoint center(210, 450);
    auto docY = [&] { return (y() + flick->mapFromScene(center).y() - rig.view()->property("topEdge").toReal()) / rig.view()->property("zoom").toReal(); };
    qreal under = docY();
    rig.pinch(center, 60, 360);
    CHECK(rig.view()->property("zoom").toReal() == doctest::Approx(zoom * 6).epsilon(0.05));
    CHECK(docY() == doctest::Approx(under).epsilon(0.01));  // what is between the fingers stays there
    rig.pinch(center, 60, 360);  // no further than 10 times
    CHECK(rig.view()->property("zoom").toReal() == doctest::Approx(zoom * 10).epsilon(0.01));
    int page = rig.reader->pageAt(docY());
    QRectF place;
    REQUIRE(QTest::qWaitFor([&] { return !rig.reader->detailImage(page, &place).isNull(); }));
    CHECK(place.width() < 200);
    rig.shot("detail");
    rig.pinch(center, 360, 30);
    REQUIRE(QTest::qWaitFor([&] { return rig.reader->detailImage(page, &place).isNull(); }));

    // left and opened again: at the same place; also after it was turned
    QMetaObject::invokeMethod(rig.view(), "goTo", Q_ARG(QVariant, rig.reader->pageTop(20) + 100));
    QTest::qWait(400);
    qreal top = rig.view()->property("topY").toReal();
    CHECK(rig.reader->pageAt(top) == 20);
    QTest::keyClick(rig.window, Qt::Key_Back);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("readerPage") == nullptr; }));
    rig.openPdf(pdf);
    CHECK(rig.view()->property("topY").toReal() == doctest::Approx(top).epsilon(0.001));
    rig.window->resize(860, 420);
    QTest::qWait(300);
    CHECK(rig.view()->property("topY").toReal() == doctest::Approx(top).epsilon(0.001));
    CHECK(rig.view()->property("zoom").toReal() == doctest::Approx(rig.find("flick")->width() / 612).epsilon(0.2));
    rig.shot("landscape");
}

TEST_CASE("reader: finding, links, dark pages")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Long", 40, &pdf);
    rig.openPdf(pdf);
    rig.reader->find("page 23", false);
    REQUIRE(QTest::qWaitFor([&] { return rig.reader->foundPlace().isValid(); }));
    CHECK(rig.reader->pageAt(rig.reader->foundPlace().y()) == 22);
    QTest::qWait(300);
    CHECK(rig.reader->pageAt(rig.view()->property("topY").toReal()+ 200) == 22);
    rig.shot("found");
    // which of all the places it is, and how many there are; round at the ends
    auto says = [&](const char* what) {
        bool so = QTest::qWaitFor([&] { return rig.reader->findStatus() == what; }, 5000);
        if (!so)
            MESSAGE(ss(rig.reader->findStatus()) << " and not " << what);
        return so;
    };
    CHECK(says("1/1"));
    rig.reader->find("page", false, 0);
    CHECK(says("1/40"));
    rig.reader->find("page", false);
    CHECK(says("2/40"));
    rig.reader->find("page", true);
    CHECK(says("1/40"));
    rig.reader->find("page", true);
    CHECK(says("40/40"));
    CHECK(rig.reader->pageAt(rig.reader->foundPlace().y()) == 39);
    rig.reader->find("page", false);
    CHECK(says("1/40"));
    rig.reader->find("page 1", false, 0);  // 1 and 10 to 19
    CHECK(says("1/11"));
    rig.reader->find("page 1", false, 15);
    CHECK(says("8/11"));
    rig.reader->find("no such words", false);
    CHECK(says("Not found"));
    rig.reader->find("no such words", true);
    CHECK(says("Not found"));
    CHECK(!rig.reader->foundPlace().isValid());
    rig.reader->clearFind();
    CHECK(rig.reader->findStatus().isEmpty());
    // with its buttons, also a word that a phone's keyboard still holds (English typed with pinyin)
    QMetaObject::invokeMethod(rig.view(), "find");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("findText")->hasActiveFocus(); }));
    QInputMethodEvent holds("page 3", {});
    QCoreApplication::sendEvent(rig.find("findText"), &holds);
    CHECK(rig.find("findText")->property("text").toString().isEmpty());
    rig.reader->find("page 3", false, 0);
    REQUIRE(says("1/11"));  // 3 and 30 to 39
    rig.touch("findNext");
    CHECK(says("2/11"));
    rig.touch("findPrevious");
    CHECK(says("1/11"));
    rig.reader->clearFind();
    rig.touch("findNext");
    CHECK(QTest::qWaitFor([&] { return rig.reader->findStatus().endsWith("/11"); }));
    QInputMethodEvent none;
    QCoreApplication::sendEvent(rig.find("findText"), &none);
    rig.touch("findDone");
    rig.reader->setDark(true);
    int page = rig.reader->pageAt(rig.view()->property("topY").toReal() + 200);
    REQUIRE(QTest::qWaitFor([&] { return !rig.reader->pageImage(page).isNull(); }));
    CHECK(rig.reader->pageImage(page).pixelColor(3, 3).lightness() < 80);
    rig.shot("dark");
    rig.reader->setDark(false);

    auto file = rig.dir / "linked.pdf";
    writeLinkedPdf(file);
    auto linked = jstr(rig.lib.importAttachment(rig.library, file, ""), "key");
    rig.openPdf(linked);
    rig.touch(rig.at(100, 792 - 705));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("linkCard")->opacity() == 1; }));
    rig.touch("linkCardWords");
    QTest::qWait(300);
    qreal top = rig.view()->property("topY").toReal();
    CHECK(top > rig.reader->pageTop(1));
}

struct WebHandler : QObject {  // in place of a browser
    Q_OBJECT
public:
    QList<QUrl> asked;
public slots:
    void open(const QUrl& url) { asked << url; }
};

TEST_CASE("reader: a link shows first where it leads; followed, there is a way back, and forward again")
{
    Rig rig;
    auto file = rig.dir / "linked.pdf";
    writeLinkedPdf(file);  // "[1]" at (92..112, 77..97) on page 1 leads to the right column of page 3, at (320, 372)
    auto text = readFile(file);  // and "Back to page" on page 2 to the web
    const std::string dest = "/Dest [3 0 R /XYZ 0 792 null]";
    REQUIRE(text.find(dest) != std::string::npos);
    text.replace(text.find(dest), dest.size(), "/A << /S /URI /URI (https://example.org/a/paper) >>");
    writeFileAtomic(file, text);
    auto pdf = jstr(rig.lib.importAttachment(rig.library, file, ""), "key");
    rig.openPdf(pdf);
    auto* card = rig.find("linkCard");
    auto* ways = rig.find("ways");
    auto* glance = rig.find("glance");
    auto topY = [&] { return rig.view()->property("topY").toReal(); };
    auto open = [&] { return card->property("shown").toBool(); };
    auto shows = [&] { return QTest::qWaitFor([&] { return open() && card->opacity() == 1; }); };
    auto gone = [&] { return QTest::qWaitFor([&] { return !open() && !card->isVisible(); }); };
    const QPoint link = rig.at(102, 87), bare = rig.at(300, 740);
    const qreal start = topY();
    CHECK_FALSE(ways->isVisible());

    // a touch shows the entry of the right column, by the link and within the window; nothing moves
    rig.touch(link);
    REQUIRE(shows());
    CHECK(topY() == start);
    const qreal each = card->property("each").toReal();
    CHECK(glance->property("contentX").toReal() / each == doctest::Approx(322).epsilon(0.03));
    const qreal third = rig.reader->pageTop(2);
    CHECK(glance->property("contentY").toReal() / each == doctest::Approx(third + 372).epsilon(0.01));
    CHECK(QTest::qWaitFor([&] { return !rig.reader->glanceImage(2).isNull(); }));
    auto place = rig.place(card);
    CHECK(place.top() > link.y());
    CHECK(place.left() >= 0);
    CHECK(place.right() <= rig.window->width());
    CHECK(rig.find("linkCardWords")->property("text") == "Go to page 3");
    rig.shot("link-card");
    // moved about in it: neither followed nor closed
    const auto middle = rig.place(glance).center().toPoint();
    rig.drag(middle, middle + QPoint(0, 60));
    CHECK(open());
    CHECK(topY() == start);
    CHECK(glance->property("contentY").toReal() / each < third + 365);
    // a touch elsewhere closes it, and does nothing else
    const bool bars = rig.view()->property("bars").toBool();
    rig.touch(bare);
    CHECK(gone());
    QTest::qWait(300);
    CHECK(rig.view()->property("bars").toBool() == bars);
    CHECK(rig.reader->glanceImage(2).isNull());  // (let go)
    CHECK(topY() == start);
    // so does a scroll, and Back
    rig.touch(link);
    REQUIRE(shows());
    rig.drag(bare, bare - QPoint(0, 60), 12, 120);
    CHECK(gone());
    rig.drag(bare - QPoint(0, 60), bare + QPoint(0, 40), 12, 120);
    QTest::qWait(200);
    rig.touch(rig.at(102, 87));
    REQUIRE(shows());
    rig.call("back");
    CHECK(gone());
    CHECK(rig.find("readerPage"));

    // a touch on it goes there; the way back tells its page
    const qreal from = topY();
    QTest::qWait(450);  // (not the second of two taps)
    rig.touch(rig.at(102, 87));
    REQUIRE(shows());
    rig.touch(rig.place(glance).center().toPoint());
    CHECK(QTest::qWaitFor([&] { return topY() > rig.reader->pageTop(1); }));
    const qreal there = topY();
    CHECK(gone());
    REQUIRE(QTest::qWaitFor([&] { return ways->opacity() == 1; }));
    CHECK(rig.all("wayBack").size() == 1);
    CHECK(rig.all("wayForward").isEmpty());
    rig.shot("way-back");
    rig.touch("wayBack");
    CHECK(QTest::qWaitFor([&] { return topY() == doctest::Approx(from).epsilon(0.01); }));
    CHECK(rig.all("wayBack").isEmpty());
    rig.touch("wayForward");
    CHECK(QTest::qWaitFor([&] { return topY() == doctest::Approx(there).epsilon(0.01); }));
    CHECK(rig.all("wayForward").isEmpty());
    // and as large as it was
    QMetaObject::invokeMethod(rig.view(), "zoomAt", Q_ARG(QVariant, 200), Q_ARG(QVariant, 300), Q_ARG(QVariant, 2.5));
    QTest::qWait(300);
    CHECK_FALSE(rig.view()->property("fits").toBool());
    rig.touch("wayBack");
    CHECK(QTest::qWaitFor([&] { return rig.view()->property("fits").toBool() && topY() == doctest::Approx(from).epsilon(0.01); }));
    rig.touch("wayForward");
    CHECK(QTest::qWaitFor([&] { return rig.view()->property("zoom").toReal() == doctest::Approx(2.5).epsilon(0.01); }));
    // a page gone to is one to come back from as well, and what was forward is no more
    rig.touch("wayBack");
    QTest::qWait(400);
    if (!rig.view()->property("bars").toBool())  // (they went as it was scrolled)
        rig.touch(bare);
    REQUIRE(QTest::qWaitFor([&] { return rig.view()->property("bars").toBool() && rig.find("readerBar")->y() == 0; }));
    CHECK(ways->isVisible());
    rig.touch("readerMenu");
    rig.waitOpened();
    rig.touch("goToRow");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("pageNumber") && rig.find("pageNumber")->isVisible(); }));
    rig.find("pageNumber")->setProperty("text", "2");
    rig.accept();
    CHECK(QTest::qWaitFor([&] { return rig.view()->property("page").toInt() == 1; }));
    CHECK(QTest::qWaitFor([&] { return rig.all("wayBack").size() == 1 && rig.all("wayForward").isEmpty(); }));

    // to the web: the address, and the browser only by a touch on that
    WebHandler web;
    QDesktopServices::setUrlHandler("https", &web, "open");
    QTest::qWait(400);
    rig.touch(rig.at(120, rig.reader->pageTop(1) + 87));
    REQUIRE(shows());
    CHECK(web.asked.isEmpty());
    CHECK(rig.find("linkCardWords")->property("text") == "Open in the Browser");
    rig.shot("link-card-web");
    rig.touch("linkCardWords");
    CHECK(web.asked == QList<QUrl>{QUrl("https://example.org/a/paper")});
    CHECK(gone());
    QDesktopServices::unsetUrlHandler("https");
}

TEST_CASE("reader: zoomed in, a link followed shows the column it leads to")
{
    Rig rig;
    auto file = rig.dir / "linked.pdf";
    writeLinkedPdf(file);
    rig.openPdf(jstr(rig.lib.importAttachment(rig.library, file, ""), "key"));
    QMetaObject::invokeMethod(rig.view(), "zoomAt", Q_ARG(QVariant, 0), Q_ARG(QVariant, 100), Q_ARG(QVariant, 1.5));
    QTest::qWait(300);
    REQUIRE(rig.at(330, 0).x() > rig.window->width());  // (the right column is not seen)
    rig.touch(rig.at(102, 87));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("linkCard")->opacity() == 1; }));
    rig.touch("linkCardWords");
    CHECK(QTest::qWaitFor([&] {
        const auto to = rig.at(330, rig.reader->pageTop(2) + 380);
        return to.x() >= 0 && to.x() < rig.window->width() / 2 && to.y() > 0 && to.y() < rig.window->height() / 2;
    }));
}

TEST_CASE("reader: a pen draws, and fingers then only scroll when the user says so")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Long", 5, &pdf);
    rig.openPdf(pdf);
    rig.reader->setTool(Reader::Ink);
    rig.app->setPenOnly(true);
    auto* flick = rig.find("flick");
    rig.drag({200, 600}, {200, 400}, 12, 150);
    CHECK(flick->property("contentY").toReal() ==
          doctest::Approx(200 - QGuiApplication::styleHints()->startDragDistance()).epsilon(0.02));
    CHECK(rig.annotations(pdf).empty());
    QPointingDevice pen("pen", 77, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen,
                        QInputDevice::Capability::Position, 1, 1);
    auto send = [&](QEvent::Type type, QPoint at) {
        QMouseEvent e(type, at, rig.window->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                      type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier, &pen);
        QCoreApplication::sendEvent(rig.window, &e);
    };
    send(QEvent::MouseButtonPress, {100, 300});
    for (int i = 1; i <= 10; ++i)
        send(QEvent::MouseMove, {100 + 10 * i, 300});
    // (the hand comes down beside it)
    QTest::touchEvent(rig.window, rig.finger).press(++touchId, {300, 700}, rig.window);
    send(QEvent::MouseMove, {210, 310});
    send(QEvent::MouseButtonRelease, {210, 310});
    QTest::touchEvent(rig.window, rig.finger).release(touchId, {300, 700}, rig.window);
    REQUIRE(rig.annotations(pdf).size() == 1);
    CHECK(rig.annotations(pdf)[0]["annotationPosition"]["paths"][0].size() >= 20);
}

TEST_CASE("a note, with a formula")
{
    Rig rig;
    auto key = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"},
        {"note", "<h1>Lecture 4</h1><p>Energy <span class=\"math\">$E=mc^2$</span> of <b>it</b>.</p>"
                 "<table><tr><td>a</td><td>b</td></tr></table>"}}), "key");
    QMetaObject::invokeMethod(rig.window, "openItem", Q_ARG(QVariant, qs(key)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));  // (its own page)
    QTest::qWait(500);
    auto* text = rig.find("noteText");
    auto* doc = text->property("textDocument").value<QQuickTextDocument*>()->textDocument();
    CHECK(doc->toPlainText().contains("Lecture 4"));
    CHECK(doc->toPlainText().contains(QChar::ObjectReplacementCharacter));  // the formula, drawn
    rig.shot("note");
    auto d = *rig.lib.item(rig.library, key);  // a sync changes it
    d["note"] = "<p>Changed</p>";
    rig.lib.saveItem(rig.library, d);
    REQUIRE(QTest::qWaitFor([&] { return doc->toPlainText() == "Changed"; }));
}

namespace {
// What a phone's keyboard sends: words at once
void commit(Rig& rig, const QString& words)
{
    for (auto& word : words.split(QRegularExpression("(?<= )"), Qt::SkipEmptyParts)) {
        for (int n = 1; n < word.size(); ++n) {  // (letter by letter, under the cursor)
            QInputMethodEvent e(word.left(n), {{QInputMethodEvent::Cursor, n, 1}});
            QCoreApplication::sendEvent(rig.window->activeFocusItem(), &e);
        }
        QInputMethodEvent e;
        e.setCommitString(word);
        QCoreApplication::sendEvent(rig.window->activeFocusItem(), &e);
        QCoreApplication::processEvents();
    }
}
void enter(Rig& rig)
{
    QTest::keyClick(rig.window, Qt::Key_Return);
    QCoreApplication::processEvents();
}
// As Android's keyboard does with every letter: what is written so far is put into the text,
// and taken out of it again to go on with
void take(Rig& rig, const QString& word)
{
    QInputMethodEvent e(word, {{QInputMethodEvent::Cursor, int(word.size()), 1}});
    e.setCommitString({}, -int(word.size()), int(word.size()));
    QCoreApplication::sendEvent(rig.window->activeFocusItem(), &e);
    QCoreApplication::processEvents();
}
void give(Rig& rig, const QString& word)
{
    QInputMethodEvent e;
    e.setCommitString(word);
    QCoreApplication::sendEvent(rig.window->activeFocusItem(), &e);
    QCoreApplication::processEvents();
}
void compose(Rig& rig, const QString& before, const QString& letters)
{
    QString word = before;
    for (auto letter : letters) {
        if (!word.isEmpty())
            take(rig, word);
        word += letter;
        give(rig, word);
    }
}
std::string noteOf(Rig& rig, const std::string& key) { return jstr(*rig.lib.item(rig.library, key), "note"); }
} // namespace

TEST_CASE("a note's undo with a phone's keyboard: word by word, and nothing twice")
{
    Rig rig;
    auto note = jstr(rig.lib.createItem(rig.library, {{"itemType", "note"}, {"note", "<div><p>all at <b>on</b>ce</p></div>"}}), "key");
    const auto first = noteOf(rig, note);
    QMetaObject::invokeMethod(rig.window, "openItem", Q_ARG(QVariant, qs(note)));
    QQuickItem* text = nullptr;
    REQUIRE(QTest::qWaitFor([&] { text = rig.window->findChild<QQuickItem*>("noteText"); return text && !rig.window->property("busy").toBool(); }));
    auto* editing = rig.window->findChild<NoteEditing*>();
    REQUIRE(editing);
    QMetaObject::invokeMethod(rig.find("notePage"), "edit", Q_ARG(QVariant, 11));
    REQUIRE(QTest::qWaitFor([&] { return text->hasActiveFocus() && editing->property("active").toBool(); }));
    auto plain = [&] {
        QString s;
        QMetaObject::invokeMethod(text, "getText", Q_RETURN_ARG(QString, s), Q_ARG(int, 0), Q_ARG(int, 1000));
        return ss(s);
    };
    REQUIRE(text->property("cursorPosition").toInt() == 11);
    REQUIRE(plain() == "all at once");
    CHECK_FALSE(editing->canUndo());
    // the keyboard takes the word at the cursor: still nothing to undo, nor another note
    take(rig, "once");
    CHECK(plain() == "all at ");
    CHECK_FALSE(editing->canUndo());
    editing->save();
    CHECK(noteOf(rig, note) == first);
    // and puts it back, as it was (two of its letters are bold)
    give(rig, "once");
    CHECK(plain() == "all at once");
    CHECK(text->property("cursorPosition").toInt() == 11);
    CHECK_FALSE(editing->canUndo());
    CHECK_FALSE(text->property("canUndo").toBool());
    editing->save();
    CHECK(noteOf(rig, note) == first);
    // written on from it, a letter at a time: one step
    compose(rig, "once", "nello");
    take(rig, "oncenello");
    CHECK(editing->canUndo());
    give(rig, "oncenello");
    CHECK(plain() == "all at oncenello");
    editing->undo();
    CHECK(plain() == "all at once");
    CHECK_FALSE(editing->canUndo());
    editing->save();
    CHECK(noteOf(rig, note) == first);
    editing->redo();
    CHECK(plain() == "all at oncenello");
    // the next words are steps of their own
    give(rig, " ");
    compose(rig, "", "again");
    give(rig, " ");
    compose(rig, "", "and");
    CHECK(plain() == "all at oncenello again and");
    editing->undo();
    CHECK(plain() == "all at oncenello again ");
    editing->undo();
    CHECK(plain() == "all at oncenello ");
    // something else written instead: the steps are these now
    compose(rig, "", "so");
    editing->undo();
    CHECK(plain() == "all at oncenello ");
    editing->undo();
    CHECK(plain() == "all at oncenello");
    editing->undo();
    CHECK(plain() == "all at once");
    // letters put in one by one (iPhone): a word is a step as well; taken away again they are one
    for (auto c : QString(" more of it"))
        give(rig, QString(c));
    for (int n = 0; n < 2; ++n) {
        QInputMethodEvent e;
        e.setCommitString({}, -1, 1);
        QCoreApplication::sendEvent(text, &e);
        QCoreApplication::processEvents();
    }
    CHECK(plain() == "all at once more of ");
    editing->undo();
    CHECK(plain() == "all at once more of it");
    editing->undo();
    CHECK(plain() == "all at once more of ");
    editing->undo();
    CHECK(plain() == "all at once more ");
    // after an undo the keyboard takes the word next to it, and the document forgets what was
    // undone: it can be redone all the same
    editing->setHeading(2);
    editing->toggleList(1);
    editing->save();
    const auto listed = noteOf(rig, note);
    CAPTURE(listed);
    REQUIRE(listed.find("<li>") != std::string::npos);
    editing->undo();
    editing->undo();
    editing->undo();
    CHECK(plain() == "all at once ");
    take(rig, "once ");
    CHECK(editing->canRedo());
    CHECK_FALSE(text->property("canRedo").toBool());
    give(rig, "once ");
    editing->redo();
    CHECK(plain() == "all at once more ");
    take(rig, "more ");
    give(rig, "more ");
    editing->redo();
    editing->redo();
    editing->save();
    CHECK(noteOf(rig, note) == listed);
    CHECK_FALSE(editing->canRedo());
    for (int n = 0; n < 2; ++n)
        editing->undo();
    CHECK(plain() == "all at once more ");
    // left with a word taken: it is in the note
    take(rig, "more ");
    editing->save();
    CHECK(noteOf(rig, note).find("ce more") != std::string::npos);
    editing->setProperty("active", false);
    give(rig, "more ");  // (the commit the system would send)
    CHECK(plain() == "all at once more ");
}

TEST_CASE("a phone's keyboard: a word it goes on with stays bold, a link, code")
{
    Rig rig;
    auto note = [&](const char* html) {
        auto key = jstr(rig.lib.createItem(rig.library, {{"itemType", "note"}, {"note", html}}), "key");
        QMetaObject::invokeMethod(rig.window, "openItem", Q_ARG(QVariant, qs(key)));
        REQUIRE(QTest::qWaitFor([&] { return rig.window->findChild<QQuickItem*>("noteText") != nullptr; }));
        QTest::qWait(450);
        QMetaObject::invokeMethod(rig.find("notePage"), "edit", Q_ARG(QVariant, -1));
        return key;
    };
    auto left = [&](const std::string& key) {
        QMetaObject::invokeMethod(rig.window, "back");
        QMetaObject::invokeMethod(rig.window, "back");
        REQUIRE(QTest::qWaitFor([&] { return !rig.find("notePage"); }));
        return noteOf(rig, key);
    };
    auto at = [&](int position) { rig.find("noteText")->setProperty("cursorPosition", position); };
    auto editing = [&] { return rig.window->findChild<NoteEditing*>(); };

    // chosen, then typed letter by letter
    auto key = note("<p>all at </p>");
    at(7);
    editing()->toggle("bold");
    compose(rig, "", "strong");
    CHECK(editing()->bold());
    take(rig, "strong");
    CHECK(editing()->bold());  // (it is in the keyboard)
    give(rig, "strong ");
    editing()->toggle("bold");
    compose(rig, "", "not");
    CHECK(left(key).find("<p>all at <strong>strong </strong>not</p>") != std::string::npos);

    // a word gone on with, and put right in its middle
    key = note("<p>it is <strong>importent</strong> to</p>");
    at(15);
    take(rig, "importent");
    give(rig, "importently");
    CHECK(noteOf(rig, key).find("importent<") != std::string::npos);
    take(rig, "importently");
    give(rig, "importantly");
    CHECK(left(key).find("it is <strong>importantly</strong> to") != std::string::npos);

    key = note("<p>see <a href=\"https://example.org/a\">paper</a> now, <code>foo</code> and <span style=\"color: #ff0000\">red</span></p>");
    at(9);
    compose(rig, "paper", "s");
    at(19);
    compose(rig, "foo", "s");
    at(28);
    compose(rig, "red", "d");
    // and one taken and changed in the middle of the link
    at(10);
    take(rig, "papers");
    give(rig, "pagers");
    auto html = left(key);
    INFO(html);
    CHECK(html.find("<a href=\"https://example.org/a\">pager</a>s now") != std::string::npos);
    CHECK(html.find("<code>foos</code>") != std::string::npos);
    CHECK(html.find("#ff0000\">redd</span>") != std::string::npos);

    // bold for letters added to a plain word, and only those
    key = note("<p>word</p>");
    at(4);
    editing()->toggle("bold");
    take(rig, "word");
    give(rig, "words");
    take(rig, "words");
    give(rig, "wordsy");
    CHECK(left(key).find("<p>word<strong>sy</strong></p>") != std::string::npos);

    // left while a word is written: it is in the note as chosen, and a formula one
    key = note("<p>x </p>");
    at(2);
    editing()->toggle("bold");
    compose(rig, "", "wor");
    CHECK(left(key).find("<strong>wor</strong>") != std::string::npos);

    // undone and done again, a word at a time
    key = note("<p>one </p>");
    at(4);
    editing()->toggle("italic");
    compose(rig, "", "two");
    give(rig, " ");
    compose(rig, "", "three");
    editing()->undo();
    editing()->undo();
    editing()->save();
    CHECK(noteOf(rig, key).find("two") == std::string::npos);
    editing()->redo();
    editing()->redo();
    CHECK(left(key).find("one <em>two three</em>") != std::string::npos);
}

TEST_CASE("a note changed elsewhere while it is written in: the cursor stays at its words, nothing twice")
{
    Rig rig;
    auto key = jstr(rig.lib.createItem(rig.library, {{"itemType", "note"}, {"note", "<p>first</p><p>more</p>"}}), "key");
    QMetaObject::invokeMethod(rig.window, "openItem", Q_ARG(QVariant, qs(key)));
    REQUIRE(QTest::qWaitFor([&] { return rig.window->findChild<QQuickItem*>("noteText") && !rig.window->property("busy").toBool(); }));
    auto* text = rig.find("noteText");
    auto* editing = rig.window->findChild<NoteEditing*>();
    QMetaObject::invokeMethod(rig.find("notePage"), "edit", Q_ARG(QVariant, 5));
    auto elsewhere = [&](const char* html) {
        rig.lib.updateItem(rig.library, key, [&](Json& d) { d["note"] = html; });
        QTest::qWait(20);
    };
    elsewhere("<p>zero</p><p>first</p><p>more</p>");
    CHECK(text->property("cursorPosition").toInt() == 10);
    give(rig, " words");
    editing->save();
    CHECK(noteOf(rig, key).find("<p>zero</p><p>first words</p><p>more</p>") != std::string::npos);
    // while the keyboard has the word
    take(rig, "words");
    elsewhere("<p>zero</p><p>half</p><p>first words</p><p>more</p>");
    give(rig, "words");
    QTest::qWait(20);
    CHECK(text->property("cursorPosition").toInt() == 21);
    give(rig, " here");
    editing->save();
    CHECK(noteOf(rig, key).find("<p>zero</p><p>half</p><p>first words here</p><p>more</p>") != std::string::npos);
    // what is said there and not here is taken too, at the end of the text
    text->setProperty("cursorPosition", 0);
    elsewhere("<p>zero</p><p>half</p><p>first words here</p><p>more</p><p>end</p>");
    CHECK(text->property("cursorPosition").toInt() == 0);
}

TEST_CASE("a note that a sync changed or deleted while it is written in: both are kept")
{
    Rig rig;
    auto key = jstr(rig.lib.createItem(rig.library, {{"itemType", "note"}, {"note", "<p>first</p>"}}), "key");
    QMetaObject::invokeMethod(rig.window, "openItem", Q_ARG(QVariant, qs(key)));
    REQUIRE(QTest::qWaitFor([&] { return rig.window->findChild<QQuickItem*>("noteText") && !rig.window->property("busy").toBool(); }));
    auto* editing = rig.window->findChild<NoteEditing*>();
    QMetaObject::invokeMethod(rig.find("notePage"), "edit", Q_ARG(QVariant, 5));
    Library sync(rig.dir / "library");  // (as it writes: the page does not know yet)
    give(rig, " here");
    sync.updateItem(rig.library, key, [](Json& d) { d["note"] = "<p>first there</p>"; });
    editing->save();
    CHECK(noteOf(rig, key).find("first here") != std::string::npos);
    auto conflicts = rig.lib.conflicts(rig.library);
    REQUIRE(conflicts.size() == 1);
    CHECK(jstr(conflicts[0].remote, "note") == "<p>first there</p>");
    give(rig, " again");
    editing->save();
    CHECK(rig.lib.conflicts(rig.library).size() == 1);
    sync.eraseItems(rig.library, {key});
    give(rig, " and still");
    rig.lib.notifyRefresh();  // (the sync is done)
    editing->save();
    CHECK(noteOf(rig, key).find("first here again and still") != std::string::npos);
}

TEST_CASE("a note that cannot be saved: said, and tried again")
{
    Rig rig;
    auto key = jstr(rig.lib.createItem(rig.library, {{"itemType", "note"}, {"note", "<p>first</p>"}}), "key");
    QMetaObject::invokeMethod(rig.window, "openItem", Q_ARG(QVariant, qs(key)));
    REQUIRE(QTest::qWaitFor([&] { return rig.window->findChild<QQuickItem*>("noteText") && !rig.window->property("busy").toBool(); }));
    auto* editing = rig.window->findChild<NoteEditing*>();
    QMetaObject::invokeMethod(rig.find("notePage"), "edit", Q_ARG(QVariant, 5));
    QSignalSpy failed(editing, &NoteEditing::failed);
    rig.lib.db().exec("PRAGMA query_only = 1");
    give(rig, " words");
    editing->save();
    editing->save();
    CHECK(failed.size() == 1);
    CHECK(noteOf(rig, key).find("words") == std::string::npos);
    rig.lib.db().exec("PRAGMA query_only = 0");
    editing->save();
    CHECK(noteOf(rig, key).find("first words") != std::string::npos);
    CHECK(failed.size() == 1);
}

TEST_CASE("a note written on the phone: headings, lists, formulas, as the desktop saves them")
{
    Rig rig;
    auto paper = rig.addPaper("Paper");
    QMetaObject::invokeMethod(rig.window, "openDetails", Q_ARG(QVariant, qs(paper)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("itemPage") != nullptr; }));
    QTest::qWait(450);
    rig.touch("addNote");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") && rig.find("noteText")->hasActiveFocus(); }));
    auto* note = rig.find("notePage")->findChild<NoteEditing*>("noteEditing");
    auto notes = [&] { return rig.lib.children(rig.library, paper, "note"); };
    CHECK(notes().empty());  // (with its first words only)
    QTest::qWait(400);
    rig.shot("note-new");
    commit(rig, "# Lecture 4");
    CHECK(note->heading() == 1);
    enter(rig);
    CHECK(note->heading() == 0);
    commit(rig, "$$\\int_0^1 x\\,dx$$");
    commit(rig, "Energy is $E=mc^2$");
    commit(rig, " and so on");
    enter(rig);
    commit(rig, "- first");
    CHECK(note->list() == 1);
    enter(rig);
    commit(rig, "second");
    enter(rig);
    enter(rig);
    CHECK(note->list() == 0);
    commit(rig, "1. counted");
    CHECK(note->list() == 2);
    enter(rig);
    enter(rig);
    CHECK(note->list() == 0);
    rig.touch("noteBold");
    CHECK(note->bold());
    commit(rig, "strong");
    CHECK(note->bold());
    rig.touch("noteBold");
    commit(rig, " words");
    CHECK_FALSE(note->bold());
    REQUIRE(QTest::qWaitFor([&] { return notes().size() == 1; }));
    rig.shot("note-writing");
    rig.touch("noteDone");
    CHECK_FALSE(rig.find("noteTools")->isVisible());
    CHECK(jstr(notes()[0], "note") ==
          "<div data-schema-version=\"9\"><h1>Lecture 4</h1><pre class=\"math\">$$\\int_0^1 x\\,dx$$</pre><p>Energy is <span class=\"math\">$E=mc^2$</span> and so on</p>"
          "<ul><li>first</li><li>second</li></ul><ol><li>counted</li></ol><p><strong>strong</strong> words</p></div>");
    // back at the paper, with the note in its list
    QMetaObject::invokeMethod(rig.window, "back");
    REQUIRE(QTest::qWaitFor([&] { return rig.app->item(qs(paper))["notes"].toList().size() == 1; }));
    // one left empty is none
    QTest::qWait(450);
    rig.touch("addNote");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") && rig.find("noteText")->hasActiveFocus(); }));
    QTest::qWait(400);
    QMetaObject::invokeMethod(rig.window, "back");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("notePage") == nullptr; }));
    CHECK(notes().size() == 1);
}

TEST_CASE("a note of the desktop's changed on the phone: what is not touched stays as it is")
{
    Rig rig;
    std::string before =
        "<div data-schema-version=\"9\"><h2>Notes</h2><p>Text with <em>style</em>, <span style=\"color: #ff2020\">red</span> and "
        "<a href=\"https://example.org/\">a link</a></p><pre class=\"math\">$$\\int_0^1 x\\,dx$$</pre><blockquote><p>said</p></blockquote>"
        "<table><tbody><tr><th>a</th><th>b</th></tr><tr><td>1</td><td><span class=\"math\">$x$</span></td></tr></tbody></table>"
        "<ol><li>one<ul><li>inner</li></ul></li><li>two</li></ol><p>x<sup>2</sup> and <code>code</code> here</p>";
    auto key = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"note", before + "</div>"}}), "key");
    QMetaObject::invokeMethod(rig.window, "openNote", Q_ARG(QVariant, qs(key)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));
    QTest::qWait(500);
    auto* text = rig.find("noteText");
    auto* note = rig.find("notePage")->findChild<NoteEditing*>("noteEditing");
    auto* doc = text->property("textDocument").value<QQuickTextDocument*>()->textDocument();
    // looked at, and left: as it was
    rig.touch("noteEdit");
    REQUIRE(QTest::qWaitFor([&] { return text->hasActiveFocus(); }));
    rig.touch("noteDone");
    CHECK(noteOf(rig, key) == before + "</div>");
    // what the desktop's editor makes of the same note, and a word at its end
    QTextDocument there;
    there.setHtml(gui::noteHtmlForEditor(qs(before), rig.library, &there));
    gui::prepareNote(&there);
    auto same = ss(gui::documentToNoteHtml(&there));
    REQUIRE(same.substr(same.size() - 10) == "</p></div>");
    rig.touch("noteEdit");
    text->setProperty("cursorPosition", doc->characterCount() - 1);
    commit(rig, " more");
    rig.shot("note-edit");
    note->save();
    CHECK(noteOf(rig, key) == same.substr(0, same.size() - 10) + " more</p></div>");
    // undone: as it was
    while (text->property("canUndo").toBool())
        QMetaObject::invokeMethod(text, "undo");
    note->save();
    CHECK(noteOf(rig, key) == same);
    // a sync changes it while it is open
    auto d = *rig.lib.item(rig.library, key);
    d["note"] = "<p>Changed there</p>";
    rig.lib.saveItem(rig.library, d);
    REQUIRE(QTest::qWaitFor([&] { return doc->toPlainText() == "Changed there"; }));
    // into the trash, and back from there
    rig.touch("noteDone");
    rig.touch("noteMore");
    rig.touch("noteTrash");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("notePage") == nullptr; }));
    CHECK(rig.app->items()->rowCount() == 0);
    QTest::qWait(500);
    rig.shot("note-trashed");
    rig.touch("toastAction");
    CHECK(QTest::qWaitFor([&] { return rig.app->items()->rowCount() == 1; }));
}

TEST_CASE("notes: each Enter on an empty line begins another one, after a heading too")
{
    Rig rig;
    auto key = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"note", "<p>Text</p>"}}), "key");
    rig.call("openNote", key);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));
    QTest::qWait(500);
    auto* doc = rig.find("noteText")->property("textDocument").value<QQuickTextDocument*>()->textDocument();
    rig.touch("noteEdit");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText")->hasActiveFocus(); }));
    for (int i = 0; i < 3; ++i)
        enter(rig);
    commit(rig, "one");
    CHECK(doc->toPlainText() == "Text\n\n\none");
    enter(rig);
    commit(rig, "## Two");
    for (int i = 0; i < 3; ++i)
        enter(rig);
    commit(rig, "three");
    CHECK(doc->toPlainText() == "Text\n\n\none\nTwo\n\n\nthree");
    CHECK(doc->lastBlock().blockFormat().headingLevel() == 0);
}

TEST_CASE("a formula's next line: a key puts its = under the one above; the note has whole LaTeX")
{
    Rig rig;
    auto key = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"note", "<p>Text</p>"}}), "key");
    rig.call("openNote", key);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));
    QTest::qWait(500);
    auto* text = rig.find("noteText");
    auto* note = rig.find("notePage")->findChild<NoteEditing*>("noteEditing");
    rig.touch("noteEdit");
    REQUIRE(QTest::qWaitFor([&] { return text->hasActiveFocus(); }));
    text->setProperty("cursorPosition", 4);
    enter(rig);
    rig.touch("noteFormula");
    auto* source = rig.find("formulaText");
    REQUIRE(QTest::qWaitFor([&] { return source->hasActiveFocus(); }));
    source->setProperty("text", "x = a");
    source->setProperty("cursorPosition", 5);
    rig.touch("formulaNextLine");
    CHECK(QTest::qWaitFor([&] { return source->property("text") == "x &= a \\\\ &= "; }));
    CHECK(source->property("cursorPosition").toInt() == 13);
    QMetaObject::invokeMethod(source, "insert", Q_ARG(int, 13), Q_ARG(QString, "b"));
    // what is chosen of it in a colour
    rig.find("formulaSigns")->setProperty("contentX", 330);
    QMetaObject::invokeMethod(source, "select", Q_ARG(int, 13), Q_ARG(int, 14));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("formula#ff6666") != nullptr; }));
    QTest::qWait(100);
    rig.touch("formula#ff6666");
    CHECK(QTest::qWaitFor([&] { return source->property("text") == "x &= a \\\\ &= \\textcolor{red}{b}"; }));
    CHECK(rig.find("formulaLook")->property("error").toString().isEmpty());
    CHECK(rig.find<QObject>("formulaDialog")->property("display").toBool());  // (a new one of several lines: on lines of its own)
    QTest::qWait(300);
    rig.shot("formula-aligned");
    rig.accept();
    note->save();
    CHECK(noteOf(rig, key) == "<div data-schema-version=\"9\"><p>Text</p><pre class=\"math\">$$\\begin{aligned} x &amp;= a \\\\ &amp;= \\textcolor{red}{b} \\end{aligned}$$</pre></div>");
}

TEST_CASE("formula numbers on the phone: in the dialog, all of a note, new ones, counted again as one goes")
{
    Rig rig;
    auto own = [](const std::string& latex) { return "<pre class=\"math\">$$" + latex + "$$</pre>"; };
    auto key = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"},
        {"note", "<div data-schema-version=\"9\"><p>Text</p>" + own("a = b") + "<p>one</p>" + own("c = d") + "<p>two</p>" + own("e = f \\tag{7}") + "<p>end</p></div>"}}), "key");
    auto single = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"},
        {"note", "<div data-schema-version=\"9\"><p>Text <span class=\"math\">$t$</span></p><p><span class=\"math\">$\\displaystyle a = b$</span></p><p>end</p></div>"}}), "key");
    // (one in single dollars that is a paragraph by itself has one, too)
    rig.call("openNote", single);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));
    QTest::qWait(500);
    rig.touch("noteMore");
    rig.waitOpened();
    rig.touch("noteNumberAll");
    CHECK(QTest::qWaitFor([&] { return noteOf(rig, single).find("<p>Text <span class=\"math\">$t$</span></p><pre class=\"math\">$$a = b \\tag{1{}}$$</pre>") != std::string::npos; }));
    QTest::qWait(400);
    rig.shot("formula-number-single");
    rig.call("back");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("notePage") == nullptr; }));
    rig.call("openNote", key);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));
    QTest::qWait(500);
    auto* text = rig.find("noteText");
    auto* note = rig.find("notePage")->findChild<NoteEditing*>("noteEditing");
    // "(1) - (7)": of each formula
    auto numbers = [&] {
        note->save();
        std::string out, html = noteOf(rig, key);
        for (size_t at = html.find("$$"); at != std::string::npos; at = html.find("$$", at)) {
            const size_t end = html.find("$$", at + 2);
            const auto tag = readFormulaTag(html.substr(at + 2, end - at - 2));
            out += (out.empty() ? "" : " ") + (tag.tagged ? shownFormulaNumber(tag) : "-");
            at = end + 2;
        }
        return out;
    };
    CHECK(numbers() == "- - (7)");
    // all of them, while it is read
    rig.touch("noteMore");
    rig.waitOpened();
    CHECK(rig.all("noteNumberNone").isEmpty());
    rig.touch("noteNumberAll");
    CHECK(QTest::qWaitFor([&] { return numbers() == "(1) (2) (7)"; }));
    QTest::qWait(400);
    rig.shot("formula-numbers");
    // each by itself, in its dialog
    rig.touch("noteEdit");
    REQUIRE(QTest::qWaitFor([&] { return text->hasActiveFocus(); }));
    auto* dialog = rig.find<QObject>("formulaDialog");
    auto* source = rig.find("formulaText");
    auto open = [&](int which) {
        QVariantMap there;
        QPointF where;
        std::set<int> seen;
        for (int y = 0; y < text->height() && int(seen.size()) <= which; y += 2)
            if (auto f = note->formulaAt(text->width() / 2, y); !f.isEmpty() && seen.insert(f["at"].toInt()).second)
                there = f, where = {text->width() / 2, y + 8.0};
        REQUIRE(int(seen.size()) == which + 1);
        QTest::qWait(400);  // (no double tap)
        rig.touch(text->mapToScene(where).toPoint());
        REQUIRE(QTest::qWaitFor([&] { return dialog->property("opened").toBool() && source->hasActiveFocus(); }));
        QTest::qWait(100);
    };
    auto closed = [&] {
        rig.accept();
        REQUIRE(QTest::qWaitFor([&] { return !dialog->property("visible").toBool(); }));
    };
    open(0);
    CHECK(source->property("text") == "a = b");  // (a counted number is the switch's, not in the source)
    CHECK(rig.find("formulaNumber")->property("on").toBool());
    rig.shot("formula-number-dialog");
    rig.touch("formulaNumber");
    CHECK_FALSE(rig.find("formulaNumber")->property("on").toBool());
    closed();
    CHECK(numbers() == "- (1) (7)");
    open(2);  // (by hand: it is)
    CHECK(source->property("text") == "e = f \\tag{7}");
    CHECK(rig.find("formulaNumber")->property("on").toBool());
    closed();
    CHECK(numbers() == "- (1) (7)");
    open(2);
    rig.touch("formulaNumber");
    CHECK(source->property("text") == "e = f");
    rig.touch("formulaNumber");
    closed();
    CHECK(numbers() == "- (1) (2)");
    // one deleted with the keyboard, in one step with the others' numbers
    open(0);
    rig.touch("formulaNumber");
    closed();
    CHECK(numbers() == "(1) (2) (3)");
    for (bool key : {true, false}) {
        CAPTURE(key);
        auto* doc = text->property("textDocument").value<QQuickTextDocument*>()->textDocument();
        const int at = int(doc->toRawText().indexOf(QChar::ObjectReplacementCharacter));
        text->setProperty("cursorPosition", at + 1);
        if (key) {
            QTest::keyClick(rig.window, Qt::Key_Backspace);
        } else {
            QInputMethodEvent away;
            away.setCommitString({}, -1, 1);
            QCoreApplication::sendEvent(text, &away);
        }
        QTest::qWait(30);
        CHECK(numbers() == "(1) (2)");
        note->undo();
        CHECK(numbers() == "(1) (2) (3)");
        note->redo();
        CHECK(numbers() == "(1) (2)");
        note->undo();
    }
    // new ones
    for (bool on : {false, true}) {
        CAPTURE(on);
        rig.app->setNumbersFormulas(on);
        text->setProperty("cursorPosition", text->property("length").toInt() - 0);
        enter(rig);
        rig.touch("noteFormula");
        REQUIRE(QTest::qWaitFor([&] { return dialog->property("opened").toBool() && source->hasActiveFocus(); }));
        source->setProperty("text", "x");
        dialog->setProperty("display", true);
        QTest::qWait(60);
        CHECK(rig.find("formulaNumber")->property("on").toBool() == on);
        closed();
        CHECK(numbers() == (on ? "(1) (2) (3) (4)" : "(1) (2) (3) -"));
        note->undo();
        CHECK(numbers() == "(1) (2) (3)");
    }
    // none
    rig.touch("noteDone");
    CHECK(QTest::qWaitFor([&] { return !note->property("active").toBool(); }));
    rig.touch("noteMore");
    rig.waitOpened();
    CHECK(rig.all("noteNumberAll").isEmpty());
    rig.touch("noteNumberNone");
    CHECK(QTest::qWaitFor([&] { return numbers() == "- - -"; }));
}

TEST_CASE("references on the phone: chosen among the formulas and headings, followed, and back")
{
    Rig rig;
    std::string lines;
    for (int i = 0; i < 40; ++i)
        lines += "<p>line " + std::to_string(i) + "</p>";
    auto key = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"},
        {"note", "<div data-schema-version=\"9\"><h2>First</h2><pre class=\"math\">$$a = b$$</pre>" + lines + "<pre class=\"math\">$$c = d$$</pre><p>see </p></div>"}}), "key");
    rig.call("openNote", key);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));
    QTest::qWait(500);
    auto* text = rig.find("noteText");
    auto* note = rig.find("notePage")->findChild<NoteEditing*>("noteEditing");
    QQuickItem* flick = text;
    while (flick && !flick->property("contentY").isValid())
        flick = flick->parentItem();
    REQUIRE(flick);
    rig.touch("noteEdit");
    REQUIRE(QTest::qWaitFor([&] { return text->hasActiveFocus(); }));
    text->setProperty("cursorPosition", text->property("length").toInt());
    auto choose = [&](const char* kind, const char* row, int which) {
        rig.touch("noteLink");
        rig.waitOpened();
        rig.touch(kind);
        REQUIRE(QTest::qWaitFor([&] { return rig.all(row).size() > which; }));
        QTest::qWait(450);
        rig.shot(kind);
        rig.tap(rig.all(row)[which]);
        REQUIRE(QTest::qWaitFor([&] { return !rig.popup() || !rig.popup()->property("visible").toBool(); }));
        QTest::qWait(300);
        CHECK(text->hasActiveFocus());
    };
    choose("linkFormula", "formulaRow", 0);
    note->save();
    CHECK(noteOf(rig, key).find("$$a = b \\tag{1{}\\vphantom{") != std::string::npos);
    CHECK(noteOf(rig, key).find("\">(1)</a></p>") != std::string::npos);
    commit(rig, " and ");
    choose("linkHeading", "titleRow", 0);
    note->save();
    CHECK(noteOf(rig, key).find("(1)</a> and <a href=\"ournotes://item/") != std::string::npos);
    CHECK(noteOf(rig, key).find("?heading=First\">First</a></p>") != std::string::npos);
    rig.touch("noteDone");
    REQUIRE(QTest::qWaitFor([&] { return !note->property("active").toBool(); }));
    QTest::qWait(300);
    // followed
    const double from = flick->property("contentY").toDouble();
    CHECK(from > 300);
    const auto html = noteOf(rig, key);
    const auto at = html.find("ournotes://item/");
    const auto link = html.substr(at, html.find('"', at) - at);
    QVariant done;
    QMetaObject::invokeMethod(rig.find("notePage"), "follow", Q_RETURN_ARG(QVariant, done), Q_ARG(QVariant, qs(link)));
    CHECK(done.toBool());
    QTest::qWait(150);
    rig.shot("reference-followed");
    CHECK(flick->property("contentY").toDouble() < 100);
    rig.call("back");
    CHECK(flick->property("contentY").toDouble() == doctest::Approx(from));
    REQUIRE(rig.find("notePage"));
    QMetaObject::invokeMethod(rig.find("notePage"), "follow", Q_RETURN_ARG(QVariant, done), Q_ARG(QVariant, QString("https://example.org")));
    CHECK_FALSE(done.toBool());
    // from elsewhere: opened there
    rig.call("back");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("notePage") == nullptr; }));
    QMetaObject::invokeMethod(rig.window, "openLink", Q_ARG(QVariant, qs(link)), Q_ARG(QVariant, false));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));
    QTest::qWait(500);
}

TEST_CASE("the keyboard stays while a note's formula or link is written, and after it")
{
    Rig rig;
    auto key = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"note", "<p>Text</p>"}}), "key");
    rig.call("openNote", key);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));
    QTest::qWait(500);
    auto* text = rig.find("noteText");
    auto* note = rig.find("notePage")->findChild<NoteEditing*>("noteEditing");
    rig.touch("noteEdit");
    REQUIRE(QTest::qWaitFor([&] { return text->hasActiveFocus(); }));
    text->setProperty("cursorPosition", 4);
    // A phone's keyboard goes down at once when what has the focus is nothing to write in
    int without = 0;
    QObject watch;
    QObject::connect(qApp, &QGuiApplication::focusObjectChanged, &watch, [&](QObject* now) {
        QInputMethodQueryEvent ask(Qt::ImEnabled);
        if (now)
            QCoreApplication::sendEvent(now, &ask);
        without += !ask.value(Qt::ImEnabled).toBool();
    });
    auto* formula = rig.find<QObject>("formulaDialog");
    auto* line = rig.find<QObject>("lineDialog");
    auto over = [&](QObject* dialog, QQuickItem* source, const char* how) {
        REQUIRE(QTest::qWaitFor([&] { return dialog->property("opened").toBool() && source->hasActiveFocus(); }));
        QTest::qWait(300);
        CHECK(source->hasActiveFocus());
        // its button, by a finger: pressed, it leaves the focus where it is
        auto* button = [&] {
            QQuickItem* found = nullptr;
            for (auto* b : rig.all(how))
                if (!found || dialog->findChildren<QObject*>(how).contains(b))
                    found = b;
            return found;
        }();
        REQUIRE(button);
        const auto at = rig.middle(button);
        QTest::touchEvent(rig.window, rig.finger).press(++touchId, at, rig.window);
        QTest::qWait(60);
        CHECK(source->hasActiveFocus());
        QTest::touchEvent(rig.window, rig.finger).release(touchId, at, rig.window);
        CHECK(text->hasActiveFocus());  // (at once, not when it has faded out)
        REQUIRE(QTest::qWaitFor([&] { return !dialog->property("visible").toBool(); }));
        QTest::qWait(100);
        CHECK(text->hasActiveFocus());
        CHECK(note->property("active").toBool());
    };
    for (int round = 0; round < 2; ++round) {
        CAPTURE(round);
        rig.touch("noteFormula");
        auto* source = rig.find("formulaText");
        source->setProperty("text", "a+b");
        over(formula, source, "yes");
        rig.touch("noteFormula");
        over(formula, source, "no");
        rig.touch("noteLink");
        over(line, rig.find("dialogText"), "no");
    }
    CHECK(without == 0);
    // what is typed next comes after the formula
    commit(rig, "on");
    note->save();
    CHECK(noteOf(rig, key).find("$a+b$</span>on") != std::string::npos);
}

TEST_CASE("a note: formulas by the dialog, what is pasted, pictures, links")
{
    Rig rig;
    auto key = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"note", "<p>Text</p>"}}), "key");
    QMetaObject::invokeMethod(rig.window, "openNote", Q_ARG(QVariant, qs(key)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));
    QTest::qWait(500);
    auto* text = rig.find("noteText");
    auto* note = rig.find("notePage")->findChild<NoteEditing*>("noteEditing");
    rig.touch("noteEdit");
    REQUIRE(QTest::qWaitFor([&] { return text->hasActiveFocus(); }));
    text->setProperty("cursorPosition", 4);
    enter(rig);
    rig.touch("noteFormula");
    auto* source = rig.find("formulaText");
    REQUIRE(QTest::qWaitFor([&] { return source->hasActiveFocus(); }));
    source->setProperty("text", "\\frac{a}{b}");
    rig.shot("note-formula");
    rig.accept();
    note->save();
    CHECK(noteOf(rig, key) == "<div data-schema-version=\"9\"><p>Text</p><p><span class=\"math\">$\\frac{a}{b}$</span></p></div>");
    // touched: changed, on a line of its own
    REQUIRE(QTest::qWaitFor([&] { return text->hasActiveFocus(); }));
    QVariantMap there;
    QPointF where;
    for (int y = 0; y < text->height() && there.isEmpty(); y += 4)
        there = note->formulaAt((where = {8, qreal(y)}).x(), y);
    REQUIRE(there["latex"] == "\\frac{a}{b}");
    QTest::qWait(400);
    rig.touch(text->mapToScene(where).toPoint());
    REQUIRE(QTest::qWaitFor([&] { return source->hasActiveFocus() && source->property("text") == "\\frac{a}{b}"; }));
    source->setProperty("text", "x");
    rig.find<QObject>("formulaDialog")->setProperty("display", true);
    rig.accept();
    note->save();
    CHECK(noteOf(rig, key) == "<div data-schema-version=\"9\"><p>Text</p><pre class=\"math\">$$x$$</pre></div>");
    // a page's text, without its look; LaTeX in it
    auto* mime = new QMimeData;
    mime->setHtml("<p style=\"font-family: Georgia; font-size: 30px; color: #141413; line-height: 200%\">Copied <b>words</b> with $y^2$</p>");
    QGuiApplication::clipboard()->setMimeData(mime);
    note->paste();
    note->save();
    CHECK(noteOf(rig, key) ==
          "<div data-schema-version=\"9\"><p>Text</p><pre class=\"math\">$$x$$</pre><p>Copied <strong>words</strong> with "
          "<span class=\"math\">$y^2$</span></p></div>");
    note->setLink("example.org");
    note->save();
    CHECK(noteOf(rig, key).find("<a href=\"https://example.org\">example.org</a>") != std::string::npos);
    CHECK(noteOf(rig, key).find("example.org</a> </p>") != std::string::npos);  // (and no second formula)
    // words made a link: what is written after them is none, what is written in them is
    REQUIRE(QTest::qWaitFor([&] { return text->hasActiveFocus(); }));
    enter(rig);
    commit(rig, "see paper");
    int end = text->property("cursorPosition").toInt();
    QMetaObject::invokeMethod(text, "select", Q_ARG(int, end - 5), Q_ARG(int, end));
    note->setLink("example.com");
    commit(rig, " for");
    commit(rig, " details");
    text->setProperty("cursorPosition", end - 2);
    commit(rig, "p");
    note->save();
    CAPTURE(noteOf(rig, key));
    CHECK(noteOf(rig, key).find("<p>see <a href=\"https://example.com\">papper</a> for details</p>") != std::string::npos);
    text->setProperty("cursorPosition", end + 1 + 12);
    // a formula or a list made of what was typed, and undone: it stays what was typed
    enter(rig);
    commit(rig, "from $5-$");
    note->save();
    REQUIRE(noteOf(rig, key).find("<span class=\"math\">$5-$</span>") != std::string::npos);
    QMetaObject::invokeMethod(text, "undo");
    QTest::qWait(50);
    note->save();
    CHECK(noteOf(rig, key).find("<p>from $5-$</p>") != std::string::npos);
    CHECK(text->property("canRedo").toBool());
    commit(rig, " to");
    note->save();
    CHECK(noteOf(rig, key).find("<p>from $5-$ to</p>") != std::string::npos);
    // a picture: stored beside the note
    QImage big(3000, 1500, QImage::Format_RGB32);
    big.fill(QColor(120, 160, 210));
    big.save(qpath(rig.dir / "big.png"));
    note->addPicture(QUrl::fromLocalFile(qpath(rig.dir / "big.png")));
    note->save();
    auto pictures = rig.lib.children(rig.library, key, "attachment");
    REQUIRE(pictures.size() == 1);
    CHECK(QImage(qpath(rig.lib.attachmentFile(rig.library, pictures[0]))).size() == QSize(2000, 1000));
    CHECK(noteOf(rig, key).find("<img data-attachment-key=\"" + jstr(pictures[0], "key") + "\">") != std::string::npos);
    rig.shot("note-picture");
}

TEST_CASE("papers added on the phone: a PDF, looked up, and by its DOI")
{
    auto before = Adder::services();
    Adder::services().ofPdf = [](const fs::path& file) -> std::optional<formats::PdfMetadataMatch> {
        if (file.filename() != "known.pdf")
            return std::nullopt;
        return formats::PdfMetadataMatch{Json{{"itemType", "journalArticle"}, {"title", "The Known Paper"}}, "DOI"};
    };
    Adder::services().lookup = [](const formats::Identifier& id) {
        if (id.value == "10.1000/none")
            throw Error("HTTP 404");
        return Json{{"itemType", "preprint"}, {"title", "By " + id.kind}, {"DOI", id.value}};
    };
    Adder::services().pdf = [](const formats::Identifier&, const Json&, const fs::path& dir) {
        fs::create_directories(dir);
        writeSamplePdf(dir / "x.pdf");
        return dir / "x.pdf";
    };
    {
        Rig rig;
        auto collection = jstr(rig.lib.createCollection(rig.library, "Reading"), "key");
        REQUIRE(QTest::qWaitFor([&] { return rig.app->collections().size() == 1; }));
        rig.app->setCollection(qs(collection));
        auto* adder = rig.find<Adder>("adder");
        std::string last;
        QObject::connect(adder, &Adder::added, [&](const QString& key) { last = ss(key); });
        auto add = [&](const char* name) {
            writeSamplePdf(rig.dir / name);
            adder->addPdf(QUrl::fromLocalFile(qpath(rig.dir / name)));
            REQUIRE(QTest::qWaitFor([&] { return adder->busy() == 0; }));
        };
        add("known.pdf");
        auto rows = [&](int n) { return QTest::qWaitFor([&] { return rig.app->items()->rowCount() == n; }); };
        REQUIRE(rows(1));
        auto found = *rig.lib.item(rig.library, last);
        CHECK(jstr(found, "title") == "The Known Paper");
        CHECK(found.value("collections", Json()) == Json::array({collection}));
        CHECK(rig.lib.children(rig.library, last, "attachment").size() == 1);
        CHECK(rig.find<QObject>("toast")->property("text") == "Added: The Known Paper");
        rig.shot("added");
        rig.touch("toastAction");  // Open
        REQUIRE(QTest::qWaitFor([&] { return rig.find("readerPage") != nullptr; }));
        QTest::qWait(500);
        QMetaObject::invokeMethod(rig.window, "back");
        add("unknown.pdf");  // it stays a PDF
        CHECK(rows(2));
        writeFileAtomic(rig.dir / "no.pdf", "text");
        adder->addPdf(QUrl::fromLocalFile(qpath(rig.dir / "no.pdf")));
        REQUIRE(QTest::qWaitFor([&] { return adder->busy() == 0; }));
        CHECK(rows(2));
        CHECK(rig.find<QObject>("toast")->property("text").toString().contains("not a PDF"));
        // by a DOI, in the dialog
        QTest::qWait(500);
        rig.touch("addButton");
        rig.shot("add-menu");
        rig.touch("addById");
        REQUIRE(QTest::qWaitFor([&] { return rig.find<QObject>("identifiers")->property("opened").toBool(); }));
        rig.find<QObject>("identifiers")->setProperty("text", "see doi.org/10.1038/nature14539");
        rig.accept();
        REQUIRE(rows(3));
        CHECK(adder->addByIdentifier("10.1000/none"));
        REQUIRE(QTest::qWaitFor([&] { return adder->busy() == 0; }));
        CHECK(rows(3));
        CHECK_FALSE(adder->addByIdentifier("nothing"));

        // handed over by other apps: two of one name, one that is no PDF (it does not come again)
        auto box = rig.dir / "inbox";
        for (auto* d : {"a", "b", "c"})
            fs::create_directories(box / d);
        writeSamplePdf(box / "a" / "paper.pdf");
        writeSamplePdf(box / "b" / "paper.pdf");
        writeSamplePdf(box / "third.pdf");
        writeFileAtomic(box / "c" / "page.pdf", "<html>");
        writeFileAtomic(box / "c" / "coming.pdf.part", "%PDF");
        Adder::inboxes() = {qpath(box)};
        QStringList failures;
        QObject::connect(adder, &Adder::failed, [&](const QString& why) { failures << why; });
        adder->takeIn();
        adder->takeIn();
        REQUIRE(QTest::qWaitFor([&] { return adder->busy() == 0; }));
        CHECK(rows(6));
        CHECK(failures.size() == 1);
        adder->takeIn();
        CHECK(adder->busy() == 0);
        int left = 0;
        for (auto& e : fs::recursive_directory_iterator(box))
            left += e.is_regular_file();
        CHECK(left == 1);  // (what is still being written)
        CHECK_FALSE(fs::exists(box / "a"));
        Adder::inboxes().clear();
    }
    Adder::services() = before;
}

TEST_CASE("the library: only what has a tag; a tag on an item's page")
{
    Rig rig;
    auto one = rig.addPaper("First", 0), two = rig.addPaper("Second", 0);
    rig.addPaper("Third", 0);
    auto tag = [&](const std::string& key, std::vector<std::string> names) {
        rig.lib.updateItem(rig.library, key, [&](Json& d) {
            d["tags"] = Json::array();
            for (auto& n : names)
                d["tags"].push_back(Json{{"tag", n}});
        });
    };
    tag(one, {"optics", "read"});
    tag(two, {"optics"});
    auto rows = [&](int n) { return QTest::qWaitFor([&] { return rig.app->items()->rowCount() == n; }); };
    REQUIRE(rows(3));
    REQUIRE(QTest::qWaitFor([&] { return rig.app->tags().size() == 2; }));
    CHECK(rig.app->tags()[0].toMap()["name"] == "optics");  // (the most used first)
    auto* drawer = rig.find<QObject>("drawer");
    QMetaObject::invokeMethod(drawer, "open");
    REQUIRE(QTest::qWaitFor([&] { return drawer->property("opened").toBool(); }));
    rig.touch("tagChip");
    CHECK(rig.app->tagged().size() == 1);
    rig.app->setTagged({"optics"});
    CHECK(rows(2));
    rig.shot("tags");
    rig.app->setTagged({"optics", "read"});
    CHECK(rows(1));
    QMetaObject::invokeMethod(drawer, "close");
    REQUIRE(QTest::qWaitFor([&] { return !drawer->property("visible").toBool(); }));
    QTest::qWait(200);
    rig.shot("tagged");
    rig.touch("tagShown");
    CHECK(rig.app->tagged().size() == 1);
    rig.touch("tagShown");
    CHECK(rows(3));
    // from an item
    QMetaObject::invokeMethod(rig.window, "openDetails", Q_ARG(QVariant, qs(two)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("itemPage") != nullptr; }));
    QTest::qWait(600);
    rig.touch("tag");
    CHECK(rig.app->tagged() == QStringList{"optics"});
    REQUIRE(QTest::qWaitFor([&] { return rig.find("itemPage") == nullptr; }));
    CHECK(rows(2));
}

TEST_CASE("the library: searching letter by letter, the field stays the one written in")
{
    Rig rig(false);
    for (int i = 0; i < 40; ++i)
        rig.addPaper((i % 3 ? "Robot " : "Paper ") + std::to_string(i));
    rig.begin();  // (there from the start: a list of items has a current one, which took the focus as they changed)
    REQUIRE(QTest::qWaitFor([&] { return rig.app->items()->rowCount() == 40; }));
    QTest::qWait(300);
    rig.touch("search");
    auto* search = rig.find("search");
    REQUIRE(QTest::qWaitFor([&] { return search->hasActiveFocus(); }));
    for (auto* typed : {"r", "ro", "rob", "robo", "robot 1"}) {
        QInputMethodEvent e(QString::fromLatin1(typed), {});
        QCoreApplication::sendEvent(rig.window->activeFocusItem(), &e);
        QTest::qWait(350);  // (found meanwhile)
        INFO(typed);
        REQUIRE(search->hasActiveFocus());
        CHECK(rig.app->query() == typed);
    }
    CHECK(rig.app->items()->rowCount() < 12);
    CHECK(rig.find("search") == search);
}

TEST_CASE("the drawer opens at its top, however much is in it")
{
    Rig rig(false);
    for (int i = 0; i < 40; ++i)
        rig.lib.createCollection(rig.library, "Collection " + std::to_string(i));
    rig.lib.addTag(rig.library, {rig.addPaper("Paper")}, "read");
    rig.begin();
    auto* drawer = rig.find<QObject>("drawer");
    auto first = [&] {
        QMetaObject::invokeMethod(drawer, "open");
        REQUIRE(QTest::qWaitFor([&] { return drawer->property("opened").toBool(); }));
        QTest::qWait(100);
        auto* list = rig.find("collections");
        return list->property("contentY").toReal() - list->property("originY").toReal();
    };
    CHECK(first() == doctest::Approx(0));
    rig.shot("drawer-many");
    // a collection more while it is open, and the next time
    rig.lib.createCollection(rig.library, "Another");
    REQUIRE(QTest::qWaitFor([&] { return rig.app->collections().size() == 41; }));
    CHECK(first() == doctest::Approx(0));
    QMetaObject::invokeMethod(drawer, "close");
    QTest::qWait(400);
    CHECK(first() == doctest::Approx(0));
    // moved with a trackpad it stays where it is, whatever comes
    auto* list = rig.find("collections");
    static QPointingDevice pad("pad", 77, QInputDevice::DeviceType::TouchPad, QPointingDevice::PointerType::Finger,
                               QInputDevice::Capability::Position | QInputDevice::Capability::PixelScroll, 2, 0);
    auto roll = [&](int by, Qt::ScrollPhase phase) {
        QPointF at = rig.middle(list);
        QWheelEvent e(at, rig.window->mapToGlobal(at), {0, by}, {0, by * 2}, Qt::NoButton, Qt::NoModifier, phase, false,
                      Qt::MouseEventSynthesizedBySystem, &pad);
        QCoreApplication::sendEvent(rig.window, &e);
        QTest::qWait(10);
    };
    roll(0, Qt::ScrollBegin);
    for (int i = 0; i < 12; ++i)
        roll(-20, Qt::ScrollUpdate);
    roll(0, Qt::ScrollEnd);
    QTest::qWait(300);
    const qreal there = list->property("contentY").toReal() - list->property("originY").toReal();
    CHECK(there > 150);
    rig.lib.createCollection(rig.library, "Zebra");
    REQUIRE(QTest::qWaitFor([&] { return rig.app->collections().size() == 42; }));
    QTest::qWait(100);
    CHECK(list->property("contentY").toReal() - list->property("originY").toReal() == doctest::Approx(there));
}

TEST_CASE("a list in a sheet: a quick flick moves it, pulled down at its top it closes the sheet")
{
    Rig rig(false);
    std::string pdf;
    rig.addPaper("Marked", 0, &pdf);
    for (int i = 0; i < 60; ++i)
        rig.lib.createItem(rig.library, Json{{"itemType", "annotation"}, {"parentItem", pdf}, {"annotationType", "highlight"},
                                             {"annotationText", "words " + std::to_string(i)}, {"annotationColor", "#ffd400"},
                                             {"annotationSortIndex", "00000|" + std::to_string(100000 + i) + "|00000"},
                                             {"annotationPosition", R"({"pageIndex":0,"rects":[[72,700,200,712]]})"}});
    rig.begin();
    QMetaObject::invokeMethod(rig.window, "openPdf", Q_ARG(QVariant, qs(pdf)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("listsButton") && rig.find("listsButton")->isVisible(); }));
    QTest::qWait(500);
    auto* sheet = rig.find<QObject>("lists");
    auto shown = [&] {
        rig.touch("listsButton");
        REQUIRE(QTest::qWaitFor([&] { return sheet->property("opened").toBool(); }));
        rig.find("tabs")->setProperty("current", 2);
        QTest::qWait(100);
    };
    for (int round = 0; round < 3; ++round) {
        CAPTURE(round);
        shown();
        auto* list = rig.find("annotations");
        list->setProperty("contentY", list->property("originY"));
        REQUIRE(list->property("count").toInt() == 60);
        // a flick comes as a few far steps
        rig.drag({200, 650}, {200, 330}, 4, 0);
        QTest::qWait(700);
        CHECK(sheet->property("opened").toBool());
        CHECK(list->property("contentY").toReal() - list->property("originY").toReal() > 200);
        // to its top again, and on: the sheet goes
        list->setProperty("contentY", list->property("originY"));
        rig.drag({200, 400}, {200, 720}, 10, 10);
        REQUIRE(QTest::qWaitFor([&] { return !sheet->property("visible").toBool(); }));
    }
    // touched beside it, or from a bar's button behind it
    for (QPoint outside : {QPoint{200, 90}, QPoint{40, 30}}) {
        shown();
        rig.touch(outside);
        CHECK(QTest::qWaitFor([&] { return !sheet->property("visible").toBool(); }, 1500));
        if (sheet->property("visible").toBool())
            QMetaObject::invokeMethod(sheet, "close");
        QTest::qWait(400);
        CHECK(rig.find("readerPage")->isVisible());
    }
    // by the keys
    for (auto key : {Qt::Key_Back, Qt::Key_Escape}) {
        CAPTURE(key);
        shown();
        QTest::keyClick(rig.window, key);
        CHECK(QTest::qWaitFor([&] { return !sheet->property("visible").toBool(); }, 1500));
        if (sheet->property("visible").toBool())
            QMetaObject::invokeMethod(sheet, "close");
        QTest::qWait(400);
        CHECK(rig.find("readerPage")->isVisible());
    }
    // by its head
    shown();
    rig.drag({200, int(rig.window->height() - sheet->property("height").toReal()) + 10}, {200, 780}, 6, 10);
    CHECK(QTest::qWaitFor([&] { return !sheet->property("visible").toBool(); }));
}

TEST_CASE("the library moves with the first flick, however little is below")
{
    for (int count : {9, 40}) for (int steps : {3, 10}) {
        CAPTURE(count);
        CAPTURE(steps);
        Rig rig(false);
        for (int i = 0; i < count; ++i)
            rig.addPaper("Paper " + std::to_string(i));
        rig.begin({402, 700});
        QTest::qWait(500);
        auto* list = rig.find("items");
        auto gone = [&] { return list->property("contentY").toReal() - list->property("originY").toReal() + list->property("topMargin").toReal(); };
        const qreal most = list->property("contentHeight").toReal() + list->property("bottomMargin").toReal()
                           + list->property("topMargin").toReal() - list->height();
        CAPTURE(most);
        REQUIRE(gone() == doctest::Approx(0));
        rig.drag({200, 600}, {200, 200}, steps);
        QTest::qWait(1500);
        CHECK(gone() > std::min(most - 2, 200.0));
    }
}

TEST_CASE("what is just opened moves with the first flick: a note, the settings by a field")
{
    Rig rig(false);
    std::string text;
    for (int i = 0; i < 80; ++i)
        text += "<p>Line " + std::to_string(i) + "</p>";
    auto note = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"note", text}}), "key");
    rig.begin();
    QMetaObject::invokeMethod(rig.window, "openNote", Q_ARG(QVariant, qs(note)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") && rig.find("noteText")->isVisible(); }));
    QTest::qWait(500);
    auto* words = rig.find("noteText");
    const qreal before = words->mapToScene({0, 0}).y();
    rig.drag({200, 700}, {200, 400}, 5);
    CHECK(words->mapToScene({0, 0}).y() < before - 100);
}

TEST_CASE("iOS: with the keyboard told of, what is written stays over it, at once")
{
    Rig rig(false);
    std::string text;
    for (int i = 0; i < 60; ++i)
        text += "<p>Line " + std::to_string(i) + "</p>";
    auto note = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"note", text}}), "key");
    Keyboard::get().setHeight(0);  // (as from the start there)
    rig.begin({393, 700});
    QMetaObject::invokeMethod(rig.window, "openNote", Q_ARG(QVariant, qs(note)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") && rig.find("noteText")->isVisible(); }));
    QTest::qWait(500);
    rig.touch("noteEdit");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText")->hasActiveFocus(); }));
    rig.find("noteText")->setProperty("cursorPosition", rig.find("noteText")->property("length"));
    QTest::qWait(100);
    REQUIRE(QGuiApplication::focusWindow() == rig.window);
    REQUIRE(QGuiApplication::inputMethod()->cursorRectangle().bottom() > 700 - 336);
    Keyboard::get().setHeight(336);
    // (Qt looks here, right after, and moves the whole window if the cursor is not in what is left)
    CHECK(QGuiApplication::inputMethod()->cursorRectangle().bottom() + 20 < 700 - 336);
    CHECK(QGuiApplication::inputMethod()->cursorRectangle().top() > 100);
    CHECK(rig.find("noteDone")->mapToScene({0, 0}).y() < 60);
    QTest::qWait(400);
    CHECK(rig.find("noteTools")->mapToScene({0, 50}).y() == doctest::Approx(700 - 336).epsilon(0.01));
    rig.shot("ios-keyboard");
    Keyboard::get().setHeight(0);
    rig.touch("noteDone");
    QMetaObject::invokeMethod(rig.window, "back");
    QTest::qWait(500);

    // the last field of the sign-in, in a low window
    rig.window->resize(393, 560);
    QMetaObject::invokeMethod(rig.window, "openSettings");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("password") && rig.find("password")->isVisible(); }));
    QTest::qWait(500);
    rig.find("password")->forceActiveFocus();
    Keyboard::get().setHeight(300);
    auto* field = rig.find("password");
    CHECK(field->mapToScene({0, field->height()}).y() <= 560 - 300);
    CHECK(field->mapToScene({0, 0}).y() > 60);
    // left before the keyboard goes: the page stays where it is
    const qreal stood = field->mapToScene({0, 0}).y();
    field->setFocus(false);
    QTest::qWait(50);
    CHECK(field->mapToScene({0, 0}).y() == doctest::Approx(stood));
    // a note begun with a keyboard there already: its tools come up by what it grew only
    QMetaObject::invokeMethod(rig.window, "openNote", Q_ARG(QVariant, qs(note)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteEdit") && rig.find("noteEdit")->isVisible(); }));
    QTest::qWait(500);
    QMetaObject::invokeMethod(rig.find("noteEdit"), "clicked");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteTools")->isVisible(); }));
    Keyboard::get().setHeight(345);
    CHECK(rig.find("noteTools")->mapToScene({0, 0}).y() < 560 - 300);
    Keyboard::get().setHeight(0);
}

TEST_CASE("a note's formulas, and a picture that is not here: Qt Quick goes to fetch neither")
{
    Rig rig(false);
    auto note = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"},
        {"note", "<p>With <span class=\"math\">$x^2$</span> and</p><pre class=\"math\">$$\\frac{1}{2}$$</pre><p><img data-attachment-key=\"ABCD2345\" width=\"200\" height=\"100\"></p>"}}), "key");
    rig.begin();
    QMetaObject::invokeMethod(rig.window, "openNote", Q_ARG(QVariant, qs(note)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") && rig.find("noteText")->isVisible(); }));
    QTest::qWait(700);  // (it would complain then of an address it does not know)
    CHECK(complaints.isEmpty());
    auto* doc = rig.find("noteText")->property("textDocument").value<QQuickTextDocument*>()->textDocument();
    int seen = 0;
    for (auto b = doc->begin(); b.isValid(); b = b.next())
        for (auto it = b.begin(); !it.atEnd(); ++it)
            if (it.fragment().charFormat().isImageFormat()) {
                auto picture = doc->resource(QTextDocument::ImageResource, QUrl(it.fragment().charFormat().toImageFormat().name()));
                CHECK(picture.isValid());
                CHECK(picture.value<QImage>().isNull());
                ++seen;
            }
    CHECK(seen == 3);
    rig.shot("note-not-here");
}

TEST_CASE("a formula in a line stands on it as its words do")
{
    Rig rig(false);
    for (std::string before : {"", "\xE4\xB8\xAD\xE6\x96\x87 "}) {
        CAPTURE(before);
        // an x of the text, and one of a formula
        auto note = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"},
            {"note", "<p>" + before + "xx <span class=\"math\">$\\mathrm{xx}$</span></p>"}}), "key");
        if (before.empty())
            rig.begin();
        QMetaObject::invokeMethod(rig.window, "openNote", Q_ARG(QVariant, qs(note)));
        REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") && rig.find("noteText")->isVisible(); }));
        QTest::qWait(700);
        auto* text = rig.find("noteText");
        auto* doc = text->property("textDocument").value<QQuickTextDocument*>()->textDocument();
        const int length = doc->characterCount() - 1;
        auto lowest = [&](int from, int to, const QImage& seen) {
            QRectF start, end;
            QMetaObject::invokeMethod(text, "positionToRectangle", Q_RETURN_ARG(QRectF, start), Q_ARG(int, from));
            QMetaObject::invokeMethod(text, "positionToRectangle", Q_RETURN_ARG(QRectF, end), Q_ARG(int, to));
            QPointF p = text->mapToScene(start.topLeft()), q = text->mapToScene(end.topLeft());
            for (int y = int(p.y() + 40); y > p.y() - 10; --y)
                for (int x = int(p.x()) + 2; x < q.x() - 2; ++x)
                    if (seen.pixelColor(x, y).lightness() < 120)
                        return y;
            return -1;
        };
        auto seen = rig.window->grabWindow().convertToFormat(QImage::Format_RGB32);
        int words = lowest(length - 4, length - 2, seen), formula = lowest(length - 1, length, seen);
        CHECK(words > 0);
        CAPTURE(words);
        CAPTURE(formula);
        CHECK(std::abs(words - formula) <= 1);
        rig.shot(before.empty() ? "on-the-line" : "on-the-line-chinese");
        QMetaObject::invokeMethod(rig.window, "back");
        QTest::qWait(500);
    }
}

TEST_CASE("a formula higher than its line is whole in a table too")
{
    Rig rig(false);
    // (the cells of a row line up on their text: what a formula has above that goes into the cell's room)
    const std::string root = "<span class=\"math\">$\\displaystyle\\sqrt{\\frac{\\mathrm{x}}{\\mathrm{x}}}$</span>";
    auto note = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"},
        {"note", "<p>" + root + "</p><table><tr><td>x</td><td>" + root + "</td></tr></table>"}}), "key");
    rig.begin();
    QMetaObject::invokeMethod(rig.window, "openNote", Q_ARG(QVariant, qs(note)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") && rig.find("noteText")->isVisible(); }));
    QTest::qWait(700);
    auto* text = rig.find("noteText");
    auto* doc = text->property("textDocument").value<QQuickTextDocument*>()->textDocument();
    auto seen = rig.window->grabWindow().convertToFormat(QImage::Format_RGB32);
    QList<int> heights;
    for (int at = 0; at < doc->characterCount(); ++at) {
        if (doc->characterAt(at) != QChar::ObjectReplacementCharacter)
            continue;
        QRectF start, end;
        QMetaObject::invokeMethod(text, "positionToRectangle", Q_RETURN_ARG(QRectF, start), Q_ARG(int, at));
        QMetaObject::invokeMethod(text, "positionToRectangle", Q_RETURN_ARG(QRectF, end), Q_ARG(int, at + 1));
        QPointF p = text->mapToScene(start.topLeft()), q = text->mapToScene(end.topLeft());
        int first = -1, last = -1;
        for (int y = std::ceil(p.y()) - 6; y < p.y() + start.height() + 1; ++y)  // (inside the cell)
            for (int x = int(p.x()) + 1; x < q.x() - 1; ++x)
                if (seen.pixelColor(x, y).lightness() < 200) {
                    first = first < 0 ? y : first;
                    last = y;
                }
        heights << last - first;
    }
    rig.shot("root-in-table");
    REQUIRE(heights.size() == 2);
    CAPTURE(heights[0]);
    CAPTURE(heights[1]);
    CHECK(heights[0] > 10);
    CHECK(std::abs(heights[0] - heights[1]) <= 1);
}

TEST_CASE("Android: the font of Chinese characters is that of the device's languages")
{
    CHECK(hanFont({"en-US", "en"}) == "Noto Sans CJK SC");
    CHECK(hanFont({"en-US", "ja-JP", "zh-Hans-CN"}) == "Noto Sans CJK JP");
    CHECK(hanFont({"zh-CN", "zh"}) == "Noto Sans CJK SC");
    CHECK(hanFont({"zh-Hant-TW", "zh-TW"}) == "Noto Sans CJK TC");
    CHECK(hanFont({"zh-HK"}) == "Noto Sans CJK TC");
    CHECK(hanFont({"zh-Hans-HK"}) == "Noto Sans CJK SC");
    CHECK(hanFont({"de-DE", "ko-KR"}) == "Noto Sans CJK KR");
}

TEST_CASE("the library: back, out of a search, then of a tag, then of a collection")
{
    Rig rig;
    auto a = rig.addPaper("First");
    rig.addPaper("Second");
    auto c = jstr(rig.lib.createCollection(rig.library, "Optics"), "key");
    rig.lib.addToCollection(rig.library, c, {a});
    rig.lib.addTag(rig.library, {a}, "read");
    REQUIRE(QTest::qWaitFor([&] { return rig.app->tags().size() == 1; }));
    rig.app->setCollection(qs(c));
    rig.app->setTagged({"read"});
    rig.find("search")->setProperty("text", "fir");
    REQUIRE(rig.app->query() == "fir");
    auto back = [&] {
        QVariant closed;
        QMetaObject::invokeMethod(rig.window, "back", Q_RETURN_ARG(QVariant, closed));
        return closed.toBool();
    };
    CHECK(back());
    CHECK(rig.app->query() == "");
    CHECK(rig.app->tagged().size() == 1);
    CHECK(back());
    CHECK(rig.app->tagged().isEmpty());
    CHECK(rig.app->collectionName() == "Optics");
    CHECK(back());
    CHECK(rig.app->collection() == "");
    CHECK(rig.app->items()->rowCount() == 2);
    CHECK_FALSE(back());
}

TEST_CASE("the library: searched by title, in every field, or in all there is; as it was chosen")
{
    Rig rig(false);
    std::string pdf, marked;
    auto titled = rig.addPaper("Ether and motion", 0, &pdf);
    auto abstract = rig.addPaper("Another", 0);
    rig.lib.updateItem(rig.library, abstract, [](Json& d) { d["abstractNote"] = "It is about ether."; });
    auto noted = rig.addPaper("With a note", 0);
    rig.lib.createNote(rig.library, "<p>Ether is the title of this note</p>", noted);
    auto highlighted = rig.addPaper("With a mark", 0, &marked);
    rig.lib.createItem(rig.library, Json{{"itemType", "annotation"}, {"parentItem", marked}, {"annotationType", "highlight"},
        {"annotationText", "the ether"}, {"annotationColor", "#ffd400"}, {"annotationPageLabel", "1"}, {"annotationSortIndex", "00000|000000|00000"},
        {"annotationPosition", R"({"pageIndex":0,"rects":[[72,600,200,640]]})"}});
    auto inside = rig.addPaper("Only in its PDF", 0, &pdf);
    rig.lib.fulltext().store(rig.library, pdf, "md5", "ether in the text", 1);
    auto byAuthor = rig.addPaper("By somebody", 0);
    rig.lib.updateItem(rig.library, byAuthor, [](Json& d) {
        d["creators"].push_back(Json{{"creatorType", "author"}, {"firstName", "B."}, {"lastName", "Second"}});
        d["creators"].push_back(Json{{"creatorType", "author"}, {"firstName", "C."}, {"lastName", "Etherington"}});
        d["abstractNote"] = "Nothing on ether.";
    });
    rig.begin();
    using Keys = std::set<std::string>;
    auto listed = [&] {
        QTest::qWait(300);
        Keys keys;
        auto* m = rig.app->items();
        for (int i = 0; i < m->rowCount(); ++i)
            keys.insert(ss(m->index(i, 0).data(ItemsModel::KeyRole).toString()));
        return keys;
    };
    auto says = [&](const std::string& key) {
        auto* m = rig.app->items();
        for (int i = 0; i < m->rowCount(); ++i)
            if (ss(m->index(i, 0).data(ItemsModel::KeyRole).toString()) == key)
                return ss(m->index(i, 0).data(ItemsModel::FoundRole).toString());
        return std::string("not listed");
    };
    auto* choice = rig.find("searchIn");
    REQUIRE(choice);
    CHECK_FALSE(choice->isVisible());
    CHECK(rig.app->searchIn() == 2);
    // it comes with the field
    rig.touch("search");
    REQUIRE(QTest::qWaitFor([&] { return choice->isVisible() && choice->parentItem()->height() > 47; }));
    for (char c : std::string("ether"))
        QTest::keyClick(rig.window, c);
    CHECK(listed() == Keys{titled, abstract, noted, highlighted, inside, byAuthor});
    CHECK(says(inside).find("On page 1") != std::string::npos);
    rig.shot("search-in-all");
    auto choose = [&](int i) {
        const auto at = rig.place(choice);
        rig.touch(QPointF(at.left() + at.width() * (i + 0.5) / 3, at.center().y()).toPoint());
        REQUIRE(QTest::qWaitFor([&] { return rig.app->searchIn() == i; }));
        CHECK(rig.find("search")->hasActiveFocus());  // (one goes on writing)
    };
    choose(0);
    CHECK(listed() == Keys{titled, byAuthor});
    CHECK(says(titled) == "");
    CHECK(says(byAuthor).find("By") == 0);  // (not its abstract, where nobody looked)
    rig.shot("search-in-titles");
    choose(1);
    CHECK(listed() == Keys{titled, abstract, noted, highlighted, byAuthor});
    CHECK(says(abstract).find("In the abstract") == 0);
    CHECK(says(noted).find("In a note") == 0);
    rig.shot("search-in-fields");
    // kept; away with the search
    rig.touch("searchCancel");
    REQUIRE(QTest::qWaitFor([&] { return !choice->isVisible(); }));
    CHECK(listed().size() == 6);
    CHECK(rig.config.get("/mobile/searchIn", 2).get<int>() == 1);
    rig.app->setQuery("ether");
    CHECK(listed().size() == 5);
}

TEST_CASE("the tags of an item, then the collections while the list glides: from their top")
{
    Rig rig(false);
    auto key = rig.addPaper("Paper");
    for (int i = 0; i < 60; ++i) {
        rig.lib.createCollection(rig.library, "Collection " + std::to_string(i));
        rig.lib.addTag(rig.library, {key}, "tag " + std::to_string(i));
    }
    rig.begin();
    QMetaObject::invokeMethod(rig.window, "openDetails", Q_ARG(QVariant, qs(key)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("addTag") && rig.find("addTag")->isVisible(); }));
    QTest::qWait(400);
    QMetaObject::invokeMethod(rig.find("addTag"), "clicked");
    REQUIRE(QTest::qWaitFor([&] { return !rig.all("filingRow").isEmpty() && rig.find<QObject>("filing")->property("opened").toBool(); }));
    auto* list = rig.find("filingRows");
    rig.drag({200, 700}, {200, 420}, 4, 0);
    QTest::qWait(60);
    CHECK(list->property("moving").toBool());
    auto* tabs = rig.find("filingTabs");
    rig.touch(tabs->mapToScene({tabs->width() * 0.75, tabs->height() / 2}).toPoint());
    QTest::qWait(700);
    CHECK(tabs->property("current").toInt() == 1);
    CHECK(list->property("contentY").toReal() - list->property("originY").toReal() == doctest::Approx(0).epsilon(0.5));
}

TEST_CASE("the rows of the library are alike, whatever the length of the title: what is under it stays in line")
{
    Rig rig;
    std::vector<std::string> keys = {
        rig.addPaper("Short"),
        rig.addPaper("A title that is so long that it goes on in a second line, and is cut short there because even that is not enough for it"),
        rig.addPaper("\u4eff\u751f\u5730\u96f7\u4eba\u65e0\u6cd5\u89e6\u78b0\u7535\u5b50\u6ef4\u8721\u718a"),
        rig.addPaper("\u4eff\u751f\u5730\u96f7\u4eba\u65e0\u6cd5\u89e6\u78b0\u7535\u5b50\u6ef4\u8721\u718a\uff0c\u4eff\u751f\u5730\u96f7\u4eba\u65e0\u6cd5\u89e6\u78b0\u7535\u5b50\u6ef4\u8721\u718a"),
        rig.addPaper("By somebody"),
    };
    rig.lib.updateItem(rig.library, keys[4], [](Json& d) {
        d["creators"] = Json::array({Json{{"creatorType", "author"}, {"name", "\u5b81\u6ce2\u97f3\u6e38\u540c\u597d\u4f1a"}}});
    });
    QTest::qWait(500);
    auto part = [&](const std::string& key, const char* name) {
        QList<QQuickItem*> todo{rig.row(key)};
        while (!todo.isEmpty()) {
            auto* item = todo.takeFirst();
            if (item->objectName() == name)
                return item;
            todo += item->childItems();
        }
        FAIL("no such part");
        return (QQuickItem*)nullptr;
    };
    auto from = [&](const std::string& key, const char* name) { return rig.place(part(key, name)).top() - rig.place(rig.row(key)).top(); };
    auto baseline = [&](const std::string& key, const char* name) { return from(key, name) + part(key, name)->baselineOffset(); };
    auto middle = [&](const std::string& key, const char* name) { return from(key, name) + part(key, name)->height() / 2; };
    CHECK(part(keys[0], "rowTitle")->property("lineCount").toInt() == 1);
    CHECK(part(keys[1], "rowTitle")->property("lineCount").toInt() == 2);
    for (auto& key : keys) {
        INFO(key);
        CHECK(rig.row(key)->height() == 80);
        CHECK(baseline(key, "added") == doctest::Approx(baseline(keys[0], "added")).epsilon(0.02));
        CHECK(baseline(key, "rowSubtitle") == doctest::Approx(baseline(key, "added")).epsilon(0.02));
        CHECK(middle(key, "rowInfo") == doctest::Approx(middle(key, "rowTitle")).epsilon(0.02));
    }
    rig.shot("rows-alike");
}

TEST_CASE("an item's page says when it was published and when it was added, each by its name")
{
    Rig rig;
    auto key = rig.addPaper("Paper");
    rig.lib.updateItem(rig.library, key, [](Json& d) {
        d["date"] = "2017-06-12";
        d["publicationTitle"] = "A Journal";
        d["dateAdded"] = "2026-12-24T19:02:33Z";
    });
    auto shown = ss(qs(isoToLocalDisplay("2026-12-24T19:02:33Z")).section(' ', 1));  // (in this computer's time zone)
    auto open = [&](const std::string& which) {
        rig.call("openDetails", which);
        REQUIRE(QTest::qWaitFor([&] { return rig.find("itemDates") != nullptr; }));
        QTest::qWait(400);
        return ss(rig.find("itemDates")->property("text").toString());
    };
    auto dates = open(key);
    CHECK(startsWith(dates, "Published 12 June 2017\nAdded "));
    CHECK(endsWith(dates, " December 2026, " + shown));
    rig.shot("item-dates");
    rig.call("back");
    QTest::qWait(450);
    // without a date of its own: when it was added alone
    auto note = jstr(rig.lib.createNote(rig.library, "<p>A note</p>"), "key");
    dates = open(note);
    CHECK(startsWith(dates, "Added "));
    CHECK(dates.find('\n') == std::string::npos);
}

TEST_CASE("an item's tags and collections, changed on its page")
{
    Rig rig;
    std::string pdf;
    auto key = rig.addPaper("Paper", 1, &pdf);
    rig.addPaper("Other");
    auto optics = jstr(rig.lib.createCollection(rig.library, "Optics"), "key");
    auto lens = jstr(rig.lib.createCollection(rig.library, "Lenses", optics), "key");
    rig.lib.addTag(rig.library, {key}, "read");
    rig.lib.setTagColor(rig.library, "later", "#ff6666");
    rig.lib.addTag(rig.library, {rig.addPaper("Third")}, "later");
    REQUIRE(QTest::qWaitFor([&] { return rig.app->tags().size() == 2; }));
    QMetaObject::invokeMethod(rig.window, "openDetails", Q_ARG(QVariant, qs(key)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("addTag") && rig.find("addTag")->isVisible(); }));
    QTest::qWait(400);
    rig.shot("item-filing");
    auto tags = [&] {
        QStringList out;
        for (auto& t : rig.lib.item(rig.library, key)->value("tags", Json::array()))
            out << qs(jstr(t, "tag"));
        out.sort();
        return out.join(',');
    };
    auto row = [&](const QString& name) -> QQuickItem* {
        for (auto* i : rig.all("filingRow"))
            if (i->property("text") == name && i->isVisible())
                return i;
        return nullptr;
    };
    // tags: the item's own first; a tap sets one, another takes it away
    QMetaObject::invokeMethod(rig.find("addTag"), "clicked");
    REQUIRE(QTest::qWaitFor([&] { return row("read") && row("later"); }));
    QTest::qWait(450);
    CHECK(row("read")->property("on").toBool());
    CHECK(row("read")->y() < row("later")->y());
    rig.tap(row("later"));
    CHECK(QTest::qWaitFor([&] { return tags() == "later,read" && row("later") && row("later")->property("on").toBool(); }));
    rig.shot("filing-tags");
    rig.tap(row("read"));
    CHECK(QTest::qWaitFor([&] { return tags() == "later"; }));
    // found by its letters, whatever their case; made when there is none
    rig.find("filingWanted")->setProperty("text", "LAT");
    CHECK(QTest::qWaitFor([&] { return !row("read") && row("later"); }));
    CHECK(rig.find("filingMake")->isVisible());
    rig.find("filingWanted")->setProperty("text", "Later");
    CHECK(QTest::qWaitFor([&] { return !rig.find("filingMake")->isVisible(); }));
    rig.find("filingWanted")->setProperty("text", " to cite ");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("filingMake")->isVisible(); }));
    rig.shot("filing-new");
    rig.tap(rig.find("filingMake"));
    CHECK(QTest::qWaitFor([&] { return tags() == "later,to cite"; }));
    CHECK(QTest::qWaitFor([&] { return row("to cite") && row("to cite")->property("on").toBool(); }));
    CHECK(rig.find("filingWanted")->property("text") == "");
    // collections, one in the other
    auto in = [&](const std::string& c) { return rig.lib.collectionItemKeys(rig.library, c).count(key) > 0; };
    rig.find("filingTabs")->setProperty("current", 1);
    REQUIRE(QTest::qWaitFor([&] { return row("Lenses") != nullptr; }));
    rig.tap(row("Lenses"));
    CHECK(QTest::qWaitFor([&] { return in(lens); }));
    CHECK_FALSE(in(optics));
    rig.shot("filing-collections");
    rig.find("filingWanted")->setProperty("text", "Waves");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("filingMake")->isVisible(); }));
    rig.tap(rig.find("filingMake"));
    REQUIRE(QTest::qWaitFor([&] { return rig.app->collections().size() == 3; }));
    CHECK(QTest::qWaitFor([&] { return row("Waves") && row("Waves")->property("on").toBool(); }));
    rig.tap(row("Lenses"));
    CHECK(QTest::qWaitFor([&] { return !in(lens); }));
    QMetaObject::invokeMethod(rig.window, "back");
    REQUIRE(QTest::qWaitFor([&] { return rig.popup() == nullptr; }));
    REQUIRE(QTest::qWaitFor([&] { return rig.all("collection").size() == 1; }));
    QTest::qWait(300);
    rig.shot("item-filed");
    // the collection shown by its name on the page
    QMetaObject::invokeMethod(rig.find("collection"), "clicked");
    CHECK(QTest::qWaitFor([&] { return rig.app->collectionName() == "Waves"; }));
    // into the trash: its page is left, and comes with Undo to the list again
    QTest::qWait(500);
    QMetaObject::invokeMethod(rig.window, "openDetails", Q_ARG(QVariant, qs(key)));
    QTest::qWait(500);
    REQUIRE(rig.find("itemPage"));
    QMetaObject::invokeMethod(rig.window, "trash", Q_ARG(QVariant, qs(key)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("itemPage") == nullptr; }));
    CHECK(rig.app->items()->rowCount() == 0);
    QTest::qWait(400);
    rig.touch("toastAction");
    CHECK(QTest::qWaitFor([&] { return rig.app->items()->rowCount() == 1; }));
}

TEST_CASE("reader: the PDF for another app, with what was marked in it")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    rig.openPdf(pdf);
    QStringList files;
    QObject::connect(rig.reader, &Reader::shared, rig.app, [&](const QString& file) { files << file; });
    auto share = [&] {
        files.clear();
        QMetaObject::invokeMethod(rig.find("sharePdf"), "clicked");
        REQUIRE(QTest::qWaitFor([&] { return !files.isEmpty(); }));
        return gui::fspath(files[0]);
    };
    auto name = rig.lib.attachmentFile(rig.library, *rig.lib.item(rig.library, pdf));
    auto plain = share();
    CHECK(plain.filename() == name.filename());
    CHECK(fs::file_size(plain) == fs::file_size(name));
    rig.reader->selectWord(90, 85);
    rig.reader->markSelection(false, "#ffd400");
    auto marked = pdf::Document::open(share())->embeddedAnnotations();
    REQUIRE(marked.size() == 1);
    CHECK(jstr(marked[0], "annotationType") == "highlight");
    // the library's own file is as it was
    CHECK(pdf::Document::open(name)->embeddedAnnotations().empty());
    fs::remove_all(plain.parent_path());
}

TEST_CASE("reader: its pages, small, to go to; formulas in the list of comments")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    rig.openPdf(pdf);
    rig.reader->selectWord(90, 85);
    rig.reader->markSelection(false, "#ffd400");
    REQUIRE(rig.annotations(pdf).size() == 1);
    rig.reader->setComment(qs(jstr(rig.annotations(pdf)[0], "key")), "with $\\frac{a}{b}$ in it");
    rig.reader->select({});
    rig.touch("listsButton");
    auto* lists = rig.find<QObject>("lists");
    REQUIRE(QTest::qWaitFor([&] { return lists->property("opened").toBool(); }));
    rig.find("tabs")->setProperty("current", 1);
    REQUIRE(QTest::qWaitFor([&] { return !rig.reader->smallImage(0).isNull(); }));
    auto small = rig.reader->smallImage(0);
    CHECK(small.width() < 400);
    QTest::qWait(200);
    rig.shot("small");
    rig.reader->setDark(true);
    REQUIRE(QTest::qWaitFor([&] { return !rig.reader->smallImage(0).isNull(); }));
    CHECK(rig.reader->smallImage(0).pixelColor(3, 3).lightness() < 80);
    rig.reader->setDark(false);
    rig.find("tabs")->setProperty("current", 2);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("commentFormulas") != nullptr; }));
    CHECK(rig.find("commentFormulas")->height() > 10);
    QTest::qWait(200);
    rig.shot("comments");
}

TEST_CASE("the page read and the time of it are shared with the user's computers")
{
    Rig rig;
    std::string a, b;
    rig.addPaper("Read on the computer", 5, &a);
    rig.addPaper("Read here", 5, &b);
    // on the computer: its page, and a session in the log
    rig.lib.setSetting(rig.library, "lastPageIndex_" + a, 3);
    auto now = QDateTime::currentSecsSinceEpoch();
    ReadingSession s;
    s.start = now - 600;
    s.end = now - 300;
    s.library = rig.lib.library(rig.library)->uid;
    s.attachment = s.item = a;
    recordReadingSession(rig.lib, rig.library, ss(QDateTime::fromSecsSinceEpoch(s.start).date().toString("yyyyMMdd")), "AAAAAAAA", "desk", s);
    REQUIRE(rig.app->recent().size() == 1);
    CHECK(rig.app->recent()[0].toMap()["key"] == qs(a));
    CHECK(rig.app->recent()[0].toMap()["progress"].toReal() == -1);  // (its pages were not counted here)
    rig.shot("read-elsewhere");
    // it opens there
    int64_t time = now * 1000;
    rig.app->reading().clock = [&] { return time; };
    rig.openPdf(a);
    REQUIRE(QTest::qWaitFor([&] { return rig.view()->property("page").toInt() == 3; }));
    // scrolled here: told the others, once it stays
    QMetaObject::invokeMethod(rig.view(), "goTo", Q_ARG(QVariant, rig.reader->pageTop(1)));
    REQUIRE(QTest::qWaitFor([&] { return rig.lib.setting(rig.library, "lastPageIndex_" + a) == Json(1); }));
    // or at once when the app is left, which may be its end
    QMetaObject::invokeMethod(rig.view(), "goTo", Q_ARG(QVariant, rig.reader->pageTop(3)));
    REQUIRE(QTest::qWaitFor([&] { return rig.lib.readerState(a).value("pageIndex", Json()) == Json(3); }));
    CHECK(rig.lib.setting(rig.library, "lastPageIndex_" + a) == Json(1));
    emit qApp->applicationStateChanged(Qt::ApplicationSuspended);
    CHECK(rig.lib.setting(rig.library, "lastPageIndex_" + a) == Json(3));
    QMetaObject::invokeMethod(rig.view(), "goTo", Q_ARG(QVariant, rig.reader->pageTop(1)));
    REQUIRE(QTest::qWaitFor([&] { return rig.lib.setting(rig.library, "lastPageIndex_" + a) == Json(1); }));
    // and the time, once it is left
    CHECK(rig.app->reading().reading());
    auto pass = [&](int seconds) {
        for (; seconds > 0; seconds -= 10) {
            time += 10 * 1000;
            rig.app->reading().check();
        }
    };
    pass(90);
    QMetaObject::invokeMethod(rig.window, "back");
    REQUIRE(QTest::qWaitFor([&] { return !rig.app->reading().reading(); }));
    auto log = readingSessions(rig.lib, rig.library, "20000101", "29990101");
    REQUIRE(log.size() == 2);
    CHECK(log[1].attachment == a);
    CHECK(log[1].seconds() == 90);
    CHECK(QTest::qWaitFor([&] { return std::abs(rig.app->recent()[0].toMap()["progress"].toReal() - 0.25) < 0.01; }));
    CHECK(rig.app->readToday() != "");
    REQUIRE(rig.find("readToday"));
    CHECK(rig.find("readToday")->isVisible());
    QTest::qWait(400);
    rig.shot("read-today");
    // as on the computer: so many minutes without a touch, the same on every device; read aloud, throughout
    CHECK(rig.app->readingIdleMinutes() == 3);
    rig.openPdf(a);
    REQUIRE(QTest::qWaitFor([&] { return rig.app->reading().reading(); }));
    pass(170);
    CHECK(rig.app->reading().reading());
    pass(600);
    CHECK_FALSE(rig.app->reading().reading());
    log = readingSessions(rig.lib, rig.library, "20000101", "29990101");
    REQUIRE(log.size() == 3);
    CHECK(log[2].seconds() == 180);
    // set in the settings, by a touch; one from a computer has its place among those there are
    rig.lib.setSetting(rig.library, "readingIdleMinutes", 4);
    rig.call("openSettings");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("readingIdle") != nullptr; }));
    QTest::qWait(500);
    auto* idle = rig.find("readingIdle");
    auto* flick = idle->parentItem();
    while (flick && !flick->inherits("QQuickFlickable"))
        flick = flick->parentItem();
    REQUIRE(flick);
    flick->setProperty("contentY", flick->property("contentY").toReal() + rig.place(idle).center().y() - 400);
    QTest::qWait(200);
    rig.shot("read-settings");
    CHECK(idle->property("model").toList().size() == 6);
    CHECK(idle->property("current").toInt() == 3);
    const auto box = rig.place(idle);
    rig.touch(QPointF(box.left() + box.width() * 4.5 / 6, box.center().y()).toPoint());
    CHECK(QTest::qWaitFor([&] { return rig.lib.setting(rig.library, "readingIdleMinutes") == Json(5); }));
    CHECK(rig.app->readingIdleMinutes() == 5);
    CHECK(idle->property("model").toList().size() == 5);
    CHECK(idle->property("current").toInt() == 3);
    rig.call("back");
    QTest::qWait(500);
    REQUIRE(rig.app->reading().reading());
    pass(900);
    log = readingSessions(rig.lib, rig.library, "20000101", "29990101");
    REQUIRE(log.size() == 4);
    CHECK(log[3].seconds() == 300);
    rig.app->setProperty("listening", true);
    rig.app->reading().activity();
    pass(900);
    CHECK(rig.app->reading().reading());
    rig.app->setProperty("listening", false);
    QMetaObject::invokeMethod(rig.window, "back");
    REQUIRE(QTest::qWaitFor([&] { return !rig.app->reading().reading(); }));
    log = readingSessions(rig.lib, rig.library, "20000101", "29990101");
    REQUIRE(log.size() == 5);
    CHECK(log[4].seconds() == 900);
    // not counted, when that is chosen
    rig.app->setCountsReading(false);
    CHECK(rig.app->readToday() == "");
    rig.openPdf(b);
    QTest::qWait(700);
    CHECK_FALSE(rig.app->reading().reading());
}

TEST_CASE("a dialog on a low screen: its answers over the keyboard, each taken once")
{
    Rig rig;
    rig.window->resize(640, 340);
    auto end = [&] { return rig.window->height() - Keyboard::get().height(); };
    rig.call("addByIdentifier");
    rig.waitOpened();
    Keyboard::get().setHeight(190);
    QTest::qWait(300);
    auto check = [&](const char* field) {
        auto yes = rig.place(rig.find("yes")), body = rig.place(rig.find("dialogBody")), text = rig.place(rig.find(field));
        CHECK(yes.bottom() <= end());
        CHECK(yes.height() >= 44);
        CHECK(body.bottom() <= yes.top());
        CHECK(body.top() >= 0);
        // (the line written in, at least)
        auto line = rig.find(field)->mapRectToScene(rig.find(field)->property("cursorRectangle").toRectF());
        CHECK(line.top() >= body.top() - 1);
        CHECK(line.bottom() <= body.bottom() + 1);
    };
    check("dialogText");
    rig.shot("low-dialog");
    QSignalSpy answers(rig.popup(), SIGNAL(accepted()));
    rig.find("dialogText")->setProperty("text", "nothing of the sort");
    auto at = rig.middle(rig.find("yes"));
    rig.touch(at);
    rig.touch(at);
    CHECK(answers.count() == 1);
    REQUIRE(QTest::qWaitFor([&] { return rig.popup() == nullptr || rig.popup()->objectName() != "identifiers"; }));

    Keyboard::get().setHeight(0);
    rig.call("newNote", "");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));
    QTest::qWait(500);
    auto* ask = rig.find("notePage")->findChild<QObject*>("formulaDialog");
    REQUIRE(ask);
    auto open = [&](bool display) {
        QMetaObject::invokeMethod(ask, "ask", Q_ARG(QVariant, "x"), Q_ARG(QVariant, display), Q_ARG(QVariant, false), Q_ARG(QVariant, QVariant()));
        rig.waitOpened();
    };
    open(false);
    Keyboard::get().setHeight(190);
    QTest::qWait(300);
    check("formulaText");
    rig.shot("low-formula");
    Keyboard::get().setHeight(0);
    rig.window->resize(420, 860);
    QTest::qWait(300);
    // in the line or on its own: shown as it is, also after it was chosen by a finger once
    auto* kinds = rig.find("formulaKind");
    REQUIRE(kinds);
    auto place = rig.place(kinds);
    rig.touch(QPointF(place.right() - 40, place.center().y()).toPoint());
    CHECK(QTest::qWaitFor([&] { return kinds->property("current").toInt() == 1; }));
    CHECK(ask->property("display").toBool());
    rig.call("back");
    REQUIRE(QTest::qWaitFor([&] { return rig.popup() == nullptr; }));
    open(false);
    CHECK(kinds->property("current").toInt() == 0);
    rig.call("back");
    REQUIRE(QTest::qWaitFor([&] { return rig.popup() == nullptr; }));
}

TEST_CASE("back: a menu, then the drawer it is in; the drawer goes as the window becomes wide")
{
    Rig rig;
    rig.lib.createLibrary("Another library, whose name is as long as names of groups are now and then");
    REQUIRE(QTest::qWaitFor([&] { return rig.app->property("libraries").toList().size() == 2; }));
    rig.touch("menuButton");
    rig.waitOpened();
    auto* drawer = rig.popup();
    CHECK(drawer->objectName() == "drawer");
    rig.touch("libraries");
    REQUIRE(QTest::qWaitFor([&] { return rig.popup() != drawer && rig.popup()->property("opened").toBool(); }));
    rig.shot("drawer-libraries");
    // (as wide as its longest line, within the window)
    CHECK(rig.popup()->property("width").toReal() > 280);
    CHECK(rig.popup()->property("width").toReal() <= 400);
    rig.call("back");
    REQUIRE(QTest::qWaitFor([&] { return rig.popup() == drawer; }));
    CHECK(drawer->property("opened").toBool());
    QVariant took;
    QMetaObject::invokeMethod(rig.window, "back", Q_RETURN_ARG(QVariant, took));
    CHECK(took.toBool());  // (not out of the app)
    REQUIRE(QTest::qWaitFor([&] { return rig.popup() == nullptr; }));
    QMetaObject::invokeMethod(rig.window, "back", Q_RETURN_ARG(QVariant, took));
    CHECK_FALSE(took.toBool());

    rig.touch("menuButton");
    rig.waitOpened();
    rig.window->resize(1100, 760);
    CHECK(QTest::qWaitFor([&] { return rig.popup() == nullptr; }));
}

TEST_CASE("a low window: the first page can be scrolled to its buttons, a long menu too")
{
    Rig rig;
    rig.window->resize(700, 330);
    QTest::qWait(200);
    CHECK(rig.place(rig.find("scopeTitle")).top() >= 0);
    auto* list = rig.find("items");
    for (int i = 0; i < 4 && rig.place(rig.find("firstPdf")).bottom() > rig.window->height(); ++i) {
        rig.drag({350, 280}, {350, 60});
        REQUIRE(QTest::qWaitFor([&] { return !list->property("moving").toBool(); }));
    }
    CHECK(rig.place(rig.find("firstPdf")).bottom() <= rig.window->height());
    rig.shot("low-first");
    rig.touch("signInButton");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("settingsPage") != nullptr; }));
    QTest::qWait(400);
    rig.call("back");
    QTest::qWait(500);

    std::string pdf;
    rig.addPaper("Paper", 5, &pdf);
    rig.openPdf(pdf);
    rig.touch("readerMenu");
    rig.waitOpened();
    auto* rows = rig.find("menuRows");
    CHECK(rig.place(rows).bottom() <= rig.window->height());
    CHECK(rig.place(rows).top() >= 0);
    auto last = [&] { return rig.place(rig.find("sharePdf")).bottom(); };
    if (last() > rig.window->height())
        rig.drag(rig.middle(rows), rig.middle(rows) - QPoint(0, 150));
    QTest::qWait(300);
    CHECK(last() <= rig.window->height());
    rig.shot("low-menu");
    rig.call("back");
    REQUIRE(QTest::qWaitFor([&] { return rig.popup() == nullptr; }));
    rig.window->resize(420, 860);
    rig.call("back");
}

TEST_CASE("a tag or a collection tapped on an item's page: all that is in it, whatever was searched for")
{
    Rig rig;
    auto key = rig.addPaper("Optics of lenses");
    rig.lib.addTag(rig.library, {key, rig.addPaper("Thermodynamics")}, "read");
    REQUIRE(QTest::qWaitFor([&] { return rig.app->items()->rowCount() == 2; }));
    rig.find("search")->setProperty("text", "lenses");
    REQUIRE(QTest::qWaitFor([&] { return rig.app->items()->rowCount() == 1; }));
    rig.call("openDetails", key);
    QTest::qWait(500);
    rig.call("showTag", "read");
    CHECK(QTest::qWaitFor([&] { return rig.app->items()->rowCount() == 2; }));
    CHECK(rig.find("search")->property("text") == "");
    auto c = jstr(rig.lib.createCollection(rig.library, "Empty but for one"), "key");
    rig.lib.addToCollection(rig.library, c, {key});
    rig.find("search")->setProperty("text", "thermo");
    REQUIRE(QTest::qWaitFor([&] { return rig.app->items()->rowCount() == 1; }));
    rig.call("showCollection", c);
    CHECK(QTest::qWaitFor([&] { return rig.app->items()->rowCount() == 1 && rig.find("search")->property("text") == ""; }));
}

TEST_CASE("an item's tags: the list stays where it is as they are set")
{
    Rig rig;
    auto key = rig.addPaper("Paper");
    std::vector<std::string> other{rig.addPaper("Other")};
    for (int i = 0; i < 50; ++i)
        rig.lib.addTag(rig.library, other, "tag " + std::to_string(100 + i));
    REQUIRE(QTest::qWaitFor([&] { return rig.app->tags().size() == 50; }));
    rig.call("openDetails", key);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("addTag") && rig.find("addTag")->isVisible(); }));
    QTest::qWait(500);
    QMetaObject::invokeMethod(rig.find("addTag"), "clicked");
    rig.waitOpened();
    auto* rows = rig.find("filingRows");
    rig.drag(rig.middle(rows) + QPoint(0, 150), rig.middle(rows) - QPoint(0, 200));
    REQUIRE(QTest::qWaitFor([&] { return !rows->property("moving").toBool(); }));
    const qreal y = rows->property("contentY").toReal();
    REQUIRE(y > 150);
    for (int i = 0; i < 3; ++i) {
        auto at = rig.middle(rows) + QPoint(0, 60 * i - 60);
        rig.touch(at);
        REQUIRE(QTest::qWaitFor([&] { return rig.lib.item(rig.library, key)->value("tags", Json::array()).size() == size_t(i + 1); }));
        QTest::qWait(80);
        CHECK(rows->property("contentY").toReal() == doctest::Approx(y));
    }
    // letters: from the top again
    rig.find("filingWanted")->setProperty("text", "tag 1");
    QTest::qWait(80);
    CHECK(rows->property("gone").toReal() < 2);
}

TEST_CASE("reader: a key after a button; Find in the menu; back closes the colours; what was found beside the words")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 20, &pdf);
    rig.openPdf(pdf);
    for (int i = 0; i < 3; ++i)
        rig.reader->addNote(300, 300 + 40 * i, qs("note " + std::to_string(i)));
    REQUIRE(rig.annotations(pdf).size() == 3);
    rig.reader->select("");
    QTest::qWait(300);
    rig.touch("undo");
    REQUIRE(QTest::qWaitFor([&] { return rig.annotations(pdf).size() == 2; }));
    auto y = [&] { return rig.find("flick")->property("contentY").toReal(); };
    const qreal before = y();
    QTest::keyClick(rig.window, Qt::Key_Space);
    QTest::qWait(400);
    CHECK(rig.annotations(pdf).size() == 2);  // (a page on, no second undo)
    CHECK(y() > before + 400);
    CHECK_FALSE(rig.view()->property("bars").toBool());  // (read on: they are away until a tap)
    rig.view()->setProperty("bars", true);
    QTest::qWait(300);
    // no room for the button: it is in the menu
    CHECK_FALSE(rig.find("findButton")->isVisible());
    rig.touch("readerMenu");
    rig.waitOpened();
    rig.touch("findRow");
    REQUIRE(QTest::qWaitFor([&] { return rig.view()->property("finding").toBool() && rig.popup() == nullptr; }));
    // what was found is not over the words
    auto* field = rig.find("findText");
    field->setProperty("text", "page number twenty three and more of it");
    rig.reader->find("page", false);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("foundWords")->isVisible(); }));
    QTest::qWait(50);
    CHECK(rig.place(rig.find("foundWords")).left() >= rig.place(field).right() - field->property("rightPadding").toReal());
    rig.shot("found-words");
    const qreal stays = y();
    field->forceActiveFocus();
    field->setProperty("cursorPosition", 0);
    QTest::keyClick(rig.window, Qt::Key_Left);
    QTest::qWait(300);
    CHECK(y() == doctest::Approx(stays));
    rig.call("back");
    CHECK_FALSE(rig.view()->property("finding").toBool());
    // the colours
    rig.reader->select("");
    QTest::qWait(300);
    rig.touch("tool-highlight");
    rig.touch("tool-highlight");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("colors")->property("shown").toBool(); }));
    rig.call("back");
    CHECK_FALSE(rig.find("colors")->property("shown").toBool());
    QTest::qWait(500);
    CHECK(rig.find("readerPage"));
}

TEST_CASE("translated into English, and English into the device's other language; the choice in the settings")
{
    std::vector<std::string> asked;
    std::atomic<bool> fails{false};
    auto before = std::exchange(Translator::service(), [&](const std::string& text, const std::string& target) {
        if (fails && target != "en")
            throw Error("not into that");
        QMetaObject::invokeMethod(qApp, [&asked, target] { asked.push_back(target); }, Qt::QueuedConnection);
        formats::Translation t;
        t.text = target + " of " + text;
        t.source = "en";
        t.target = target;
        return t;
    });
    auto device = Translator::deviceLanguages();
    using Asked = std::vector<std::string>;
    auto name = [](const char* code) { return qs(formats::languageName(code)); };
    {
        Rig rig;
        std::string pdf;
        rig.addPaper("Paper", 0, &pdf);
        auto said = [&] {
            QStringList all;
            for (auto* i : rig.find("translationCard")->findChildren<QQuickItem*>())
                if (i->isVisible() && i->property("text").isValid())
                    all << i->property("text").toString();
            return all.join('|');
        };
        auto translates = [&](const char* expected) {
            asked.clear();
            rig.openPdf(pdf);
            rig.reader->selectWord(90, 85);
            rig.touch("translateSelection");
            CHECK(QTest::qWaitFor([&] { return rig.find("translation")->property("text") == QString(expected) + " of Hello"; }));
            QTest::qWait(300);
        };
        auto leave = [&] {
            for (int i = 0; i < 5 && rig.find("readerPage"); ++i) {
                rig.call("back");
                QTest::qWait(450);
            }
        };
        // English first, then Chinese: an English word comes in Chinese
        Translator::deviceLanguages() = {"en-US", "zh-Hans-US"};
        translates("zh-CN");
        CHECK(asked == Asked{"en", "zh-CN"});
        CHECK(said().contains("into " + name("zh-CN")));
        rig.shot("translated-other");
        leave();
        // the second of the two went wrong: that alone is said, and there is nothing to copy
        fails = true;
        rig.openPdf(pdf);
        rig.reader->selectWord(90, 85);
        rig.touch("translateSelection");
        CHECK(QTest::qWaitFor([&] { return rig.find("translation")->property("text") == "not into that"; }));
        CHECK_FALSE(said().contains("already"));
        CHECK_FALSE(rig.find("translationCopy")->isEnabled());
        fails = false;
        leave();
        // nothing but English: it is said
        Translator::deviceLanguages() = {"en-US", "en-GB"};
        translates("en");
        CHECK(asked == Asked{"en"});
        CHECK(said().contains("choose another language"));
        rig.shot("translated-same");
        leave();
        // another one, in the settings; kept, and shown there
        rig.call("openSettings");
        QTest::qWait(500);
        CHECK(rig.find("translateTo")->property("value") == name("en"));
        auto* page = rig.find("settingsPage");
        for (auto* f : page->findChildren<QQuickItem*>())
            if (f->inherits("QQuickFlickable") && f->height() > 400)
                f->setProperty("contentY", rig.find("translateTo")->mapToItem(f, {0, 0}).y() + f->property("contentY").toReal() - 300);
        QTest::qWait(200);
        rig.shot("settings-translation");
        rig.touch("translateTo");
        rig.waitOpened();
        QTest::qWait(400);
        rig.shot("settings-languages");
        rig.touch("language-ja");
        REQUIRE(QTest::qWaitFor([&] { return rig.popup() == nullptr; }));
        CHECK(rig.find("translateTo")->property("value") == name("ja"));
        CHECK(rig.config.get("/translate/target", "").get<std::string>() == "ja");
        rig.call("back");
        QTest::qWait(500);
        translates("ja");
        CHECK(asked == Asked{"ja"});
        CHECK_FALSE(said().contains("already"));
    }
    Translator::service() = before;
    Translator::deviceLanguages() = device;
}

TEST_CASE("narrow phones: a translation's languages beside its buttons, the state of the sync beside the bar's")
{
    auto before = std::exchange(Translator::service(), [](const std::string&, const std::string& target) {
        formats::Translation t;
        t.text = "x";
        t.source = "zh-CN";
        t.target = target;
        return t;
    });
    {
        Rig rig;
        rig.window->resize(320, 640);
        rig.config.set("/translate/target", "zh-CN");
        std::string pdf;
        rig.addPaper("Paper", 0, &pdf);
        rig.openPdf(pdf);
        rig.reader->selectWord(90, 85);
        rig.touch("translateSelection");
        REQUIRE(QTest::qWaitFor([&] { return rig.find("translation")->property("text").toString() == "x"; }));
        QTest::qWait(300);
        rig.shot("narrow-translation");
        CHECK(rig.place(rig.find("translateInto")).right() <= rig.place(rig.find("translationCopy")).left());
        CHECK(rig.find("translateInto")->width() > 80);
        rig.call("back");
        rig.call("back");
        rig.call("back");
        QTest::qWait(500);
        auto state = rig.place(rig.find("syncState")), add = rig.place(rig.find("addButton"));
        CHECK(state.right() <= add.left());
    }
    Translator::service() = before;
}

// Its name for who does not see it
static QString spoken(QQuickItem* item)
{
    auto* what = QAccessible::queryAccessibleInterface(item);
    return what ? what->text(QAccessible::Name) : QString();
}

TEST_CASE("every button says what it is")
{
    Rig rig;
    std::string pdf;
    auto key = rig.addPaper("Paper", 5, &pdf);
    rig.lib.updateItem(rig.library, key, [](Json& d) { d["abstractNote"] = std::string(900, 'a'); });
    rig.lib.addTag(rig.library, {key}, "read");
    rig.lib.createCollection(rig.library, "Optics");
    rig.lib.createLibrary("Another");
    auto look = [&](const char* where) {
        INFO(where);
        int seen = 0;
        QList<QQuickItem*> todo{rig.window->contentItem()};
        while (!todo.isEmpty()) {
            auto* item = todo.takeFirst();
            if (!item->isVisible())
                continue;
            todo += item->childItems();
            if (!item->inherits("QQuickAbstractButton") || item->width() < 1)
                continue;
            ++seen;
            INFO(ss(item->objectName()), " ", item->metaObject()->className(), " at ", rig.place(item).x(), ", ", rig.place(item).y());
            CHECK_FALSE(spoken(item).isEmpty());
        }
        CHECK(seen > 2);
    };
    rig.find("search")->setProperty("text", "read");
    QTest::qWait(300);
    look("library");
    rig.touch("menuButton");
    rig.waitOpened();
    look("drawer");
    rig.call("back");
    QTest::qWait(300);
    rig.call("openSettings");
    QTest::qWait(500);
    look("settings");
    // by its name alone, as a screen reader does it
    QList<QQuickItem*> parts{rig.find("appearance")};
    bool pressed = false;
    while (!parts.isEmpty()) {
        auto* i = parts.takeFirst();
        parts += i->childItems();
        auto* what = spoken(i) == "Dark" ? QAccessible::queryAccessibleInterface(i) : nullptr;
        if (what && what->actionInterface()) {
            what->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
            pressed = true;
        }
    }
    CHECK(pressed);
    CHECK(rig.app->property("appearance").toInt() == 2);
    rig.call("back");
    QTest::qWait(500);
    rig.call("openDetails", key);
    QTest::qWait(500);
    look("item");
    rig.openPdf(pdf);
    look("reader");
    rig.touch("readerMenu");
    rig.waitOpened();
    look("reader's menu");
}

TEST_CASE("signing in, syncing, a file when it is opened, and an annotation back to the server")
{
    TempDir there;
    sync::Store store(there / "server");
    store.createUser("ada", "secret-word");
    httplib::Server http;
    sync::ApiServer api(store);
    api.mount(http);
    int port = http.bind_to_any_port("127.0.0.1");
    REQUIRE(port > 0);
    struct Serving {
        httplib::Server& http;
        sync::ApiServer& api;
        std::thread thread{[this] { http.listen_after_bind(); }};
        ~Serving()
        {
            api.stop();
            http.stop();
            thread.join();
        }
    } serving{http, api};
    http.wait_until_ready();
    auto url = "http://127.0.0.1:" + std::to_string(port);
    auto token = sync::HttpTransport::login(url, "ada", "secret-word", "computer", true);
    {
        Library computer(there / "computer");  // where the paper was added
        auto lib = computer.defaultLibrary();
        auto key = jstr(computer.createItem(lib, Json{{"itemType", "book"}, {"title", "From the Computer"}}), "key");
        writeSamplePdf(there / "a.pdf");
        auto pdf = jstr(computer.importAttachment(lib, there / "a.pdf", key), "key");
        sync::HttpTransport transport(url, token, true);
        REQUIRE(sync::SyncEngine(computer, transport, "t").syncAll().errors.empty());

        App::setBuildTime("2026-12-23T12:00:00Z");
        Rig rig;
        QMetaObject::invokeMethod(rig.window, "openSettings");
        REQUIRE(QTest::qWaitFor([&] { return rig.find("server") != nullptr; }));
        CHECK(rig.find("about")->property("subtitle").toString().contains("Built 2026-12-2"));
        QTest::qWait(500);
        rig.shot("settings");
        rig.app->signIn(qs(url), "ada", "wrong", true);
        REQUIRE(QTest::qWaitFor([&] { return !rig.app->signingIn(); }));
        CHECK_FALSE(rig.app->signedIn());
        rig.find("server")->setProperty("text", qs(url));
        rig.find("user")->setProperty("text", "ada");
        rig.find("password")->setProperty("text", "secret-word");
        QTest::qWait(30);
        rig.touch("signIn");
        REQUIRE(QTest::qWaitFor([&] { return rig.app->signedIn(); }));
        REQUIRE(QTest::qWaitFor([&] { return rig.app->items()->rowCount() == 1 && !rig.app->syncing(); }, 20000));
        CHECK_FALSE(rig.app->syncFailed());
        CHECK(rig.find("password")->property("text").toString().isEmpty());
        rig.shot("signed-in");
        CHECK(rig.app->libraries().size() == 1);
        CHECK(readFile(rig.dir / "config.json").find("secret-word") == std::string::npos);

        CHECK_FALSE(rig.app->fileHere(qs(pdf)));
        rig.openPdf(pdf);  // downloads it
        REQUIRE(rig.reader->ready());
        CHECK(rig.app->fileHere(qs(pdf)));
        rig.reader->addNote(200, 300, "from the phone");
        rig.app->sync();
        REQUIRE(QTest::qWaitFor([&] {
            sync::HttpTransport again(url, token, true);
            sync::SyncEngine(computer, again, "t").syncAll();
            return computer.annotations(lib, pdf).size() == 1;
        }, 20000));
        CHECK(jstr(computer.annotations(lib, pdf)[0], "annotationComment") == "from the phone");
        REQUIRE(QTest::qWaitFor([&] { return !rig.app->syncing(); }, 20000));
        rig.app->signOut();
        CHECK_FALSE(rig.app->signedIn());
        CHECK(rig.app->items()->rowCount() == 1);
        QTest::qWait(300);
    }
}

TEST_CASE("a finger from the left side takes a page back, and is followed by it")
{
    Rig rig;
    std::string pdf;
    auto item = rig.addPaper("Paper", 5, &pdf);
    auto* swipe = rig.find("swipe");
    REQUIRE(swipe);
    auto press = [&](QPoint at) { QTest::touchEvent(rig.window, rig.finger).press(++touchId, at, rig.window); };
    auto slide = [&](QPoint from, QPoint to, int steps, int each = 8) {
        for (int i = 1; i <= steps; ++i) {
            QTest::touchEvent(rig.window, rig.finger).move(touchId, from + (to - from) * i / steps, rig.window);
            QTest::qWait(each);
        }
    };
    auto release = [&](QPoint at) { QTest::touchEvent(rig.window, rig.finger).release(touchId, at, rig.window); };
    auto settled = [&] {
        return QTest::qWaitFor([&] { return swipe->property("over").value<QQuickItem*>() == nullptr; });
    };

    QMetaObject::invokeMethod(rig.window, "openDetails", Q_ARG(QVariant, qs(item)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("itemPage") && rig.find("itemPage")->x() == 0; }));
    QTest::qWait(450);
    auto* page = rig.find("itemPage");
    auto* under = rig.find("libraryPage");
    CHECK_FALSE(under->isVisible());
    // part of the way and still: both pages are where the finger has them; let go, it stays
    press({8, 500});
    slide({8, 500}, {150, 505}, 12);
    CHECK(swipe->property("swiping").toBool());
    CHECK(page->x() > 100);
    CHECK(page->x() < 150);
    CHECK(under->isVisible());
    CHECK(under->x() < -60);
    slide({150, 505}, {90, 505}, 8, 20);
    QTest::qWait(150);
    release({90, 505});
    REQUIRE(settled());
    CHECK(rig.find("itemPage") == page);
    CHECK(page->x() == 0);
    CHECK_FALSE(under->isVisible());
    // up and down it is the page's own
    press({20, 500});
    slide({20, 500}, {24, 300}, 10);
    CHECK_FALSE(swipe->property("swiping").toBool());
    release({24, 300});
    QTest::qWait(300);
    // a quick one goes back, though short
    press({8, 500});
    slide({8, 500}, {120, 500}, 5, 5);
    release({120, 500});
    REQUIRE(QTest::qWaitFor([&] { return rig.find("itemPage") == nullptr; }));
    CHECK(under->isVisible());
    CHECK(under->x() == 0);
    CHECK(under->property("dim").toReal() == 0);

    // three deep: to the page under it, no further
    QMetaObject::invokeMethod(rig.window, "openDetails", Q_ARG(QVariant, qs(item)));
    QTest::qWait(500);
    rig.openPdf(pdf);
    press({8, 500});
    slide({8, 500}, {330, 500}, 16);
    release({330, 500});
    REQUIRE(QTest::qWaitFor([&] { auto* p = rig.find("readerPage"); return !p || !p->isVisible(); }));
    REQUIRE(settled());
    REQUIRE(rig.find("itemPage"));
    CHECK(rig.find("itemPage")->isVisible());
    CHECK(rig.find("itemPage")->x() == 0);
    CHECK(rig.find("stack")->property("depth").toInt() == 2);
    QMetaObject::invokeMethod(rig.window, "back");
    QTest::qWait(500);

    // in the reader from its side only: elsewhere a finger draws
    rig.openPdf(pdf);
    rig.reader->setTool(Reader::Ink);
    rig.drag({90, 500}, {300, 500});
    CHECK(rig.annotations(pdf).size() == 1);
    CHECK_FALSE(swipe->property("swiping").toBool());
    press({8, 500});
    slide({8, 500}, {330, 500}, 16);
    release({330, 500});
    REQUIRE(QTest::qWaitFor([&] { auto* p = rig.find("readerPage"); return !p || !p->isVisible(); }));
    CHECK(rig.annotations(pdf).size() == 1);
    // (nothing under the first page: a finger there takes out the collections)
    QTest::qWait(300);
    auto* drawer = rig.window->findChild<QObject*>("drawer");
    REQUIRE(drawer);
    rig.drag({60, 600}, {330, 600});
    CHECK(QTest::qWaitFor([&] { return drawer->property("opened").toBool(); }));
    rig.shot("drawer");
    rig.window->close();  // (Android's back, with a popup open)
    CHECK(QTest::qWaitFor([&] { return !drawer->property("visible").toBool(); }));
    CHECK(rig.window->isVisible());
}

TEST_CASE("a dialog opened from a menu can be written in at once")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 12, &pdf);
    auto writes = [&](const char* field) {  // also once the menu has gone, and given back the focus it had
        REQUIRE(QTest::qWaitFor([&] { return rig.find(field) && rig.find(field)->isVisible(); }));
        QTest::qWait(700);
        INFO(field);
        auto* has = rig.window->activeFocusItem();
        std::string who = has ? has->metaObject()->className() : "nothing";
        INFO(who);
        CHECK(rig.find(field)->hasActiveFocus());
        for (char c : std::string("17"))
            QTest::keyClick(rig.window, c);
        CHECK(rig.find(field)->property("text").toString().contains("17"));
        rig.call("back");
        QTest::qWait(300);
    };
    rig.touch("addButton");
    rig.waitOpened();
    rig.touch("addById");
    writes("dialogText");
    rig.openPdf(pdf);
    rig.touch("readerMenu");
    rig.waitOpened();
    rig.touch("goToRow");
    writes("pageNumber");
}

TEST_CASE("the system ended the app while it was away: the page it was left at is there again")
{
    Rig rig(false);
    std::string pdf, gone;
    auto paper = rig.addPaper("The paper", 12, &pdf);
    auto other = rig.addPaper("Another", 3, &gone);
    auto note = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"note", [] {
        std::string text;
        for (int i = 0; i < 90; ++i)
            text += "<p>Line " + std::to_string(i) + "</p>";
        return text;
    }()}}), "key");
    auto shelf = jstr(rig.lib.createCollection(rig.library, "Shelf"), "key");
    rig.lib.addToCollection(rig.library, shelf, {paper, other});
    auto leave = [&] {
        emit qApp->applicationStateChanged(Qt::ApplicationInactive);
        emit qApp->applicationStateChanged(Qt::ApplicationSuspended);
        QTest::qWait(30);
    };
    auto start = [&] {
        rig.session.reset();
        rig.beginSession();
    };
    auto page = [&] { return rig.window->findChild<QObject*>("stack")->property("currentItem").value<QQuickItem*>(); };
    auto depth = [&] { return rig.window->findChild<QObject*>("stack")->property("depth").toInt(); };
    auto view = [&] { return QPointF(rig.find("readerPage")->property("topY").toReal(), rig.find("readerPage")->property("zoom").toReal()); };
    auto ready = [&] {
        rig.reader = rig.find("readerPage")->findChild<Reader*>("reader");
        return rig.reader && rig.reader->ready() && rig.find("readerPage")->property("placed").toBool();
    };
    rig.beginSession();
    CHECK(depth() == 1);

    // a PDF, over its item, in a collection; in the middle of a page, larger
    rig.app->setCollection(qs(shelf));
    rig.call("openDetails", paper);
    rig.call("openPdf", pdf);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("readerPage") && ready(); }));
    QTest::qWait(400);
    QMetaObject::invokeMethod(rig.view(), "goToPage", Q_ARG(QVariant, 6));
    QMetaObject::invokeMethod(rig.view(), "zoomAt", Q_ARG(QVariant, 120), Q_ARG(QVariant, 300),
                              Q_ARG(QVariant, view().y() * 1.7));
    QTest::qWait(300);
    rig.view()->setProperty("bars", false);
    auto before = view();
    auto beside = rig.view()->property("leftEdge").toReal() - rig.find("readerPage")->findChild<QQuickItem*>("flick")->property("contentX").toReal();
    CHECK(rig.view()->property("page").toInt() == 6);
    rig.shot("left-pdf");
    leave();
    start();
    CHECK(depth() == 3);  // (at once: nothing else is seen first)
    CHECK(page()->objectName() == "readerPage");
    CHECK(page()->x() == 0);
    REQUIRE(QTest::qWaitFor(ready));
    QTest::qWait(300);
    CHECK(view().x() == doctest::Approx(before.x()).epsilon(0.002));
    CHECK(view().y() == doctest::Approx(before.y()).epsilon(0.002));
    CHECK(rig.view()->property("leftEdge").toReal() - rig.find("readerPage")->findChild<QQuickItem*>("flick")->property("contentX").toReal()
          == doctest::Approx(beside).epsilon(0.02));
    CHECK_FALSE(rig.view()->property("bars").toBool());
    rig.shot("back-pdf");
    // and what it was opened from
    rig.call("back");
    REQUIRE(QTest::qWaitFor([&] { return depth() == 2 && page()->objectName() == "itemPage"; }));
    QTest::qWait(450);
    rig.call("back");
    REQUIRE(QTest::qWaitFor([&] { return depth() == 1; }));
    CHECK(rig.app->collection() == qs(shelf));

    // once: a start after one that it was the end of is without it
    leave();
    rig.call("openPdf", pdf);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("readerPage") && ready(); }));
    leave();
    start();
    CHECK(depth() == 2);
    REQUIRE(QTest::qWaitFor(ready));
    start();
    CHECK(depth() == 1);

    // a note, where it was read
    rig.call("openNote", note);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("notePage") && rig.find("noteText")->height() > 2000; }));
    QTest::qWait(400);
    auto* text = rig.find("noteText")->parentItem()->parentItem();
    text->setProperty("contentY", 900);
    QTest::qWait(50);
    leave();
    start();
    REQUIRE(page()->objectName() == "notePage");
    QTest::qWait(100);
    CHECK(std::abs(rig.find("noteText")->parentItem()->parentItem()->property("contentY").toReal() - 885) < 25);  // (the line that was at the top)
    rig.shot("back-note");

    // one just begun, with its words
    rig.call("back");
    REQUIRE(QTest::qWaitFor([&] { return depth() == 1; }));
    QMetaObject::invokeMethod(rig.window, "newNote", Q_ARG(QVariant, QString()));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("notePage") && rig.find("noteEdit"); }));
    QTest::qWait(450);
    for (char c : std::string("Just begun"))
        QTest::keyClick(rig.window, c);
    leave();
    start();
    REQUIRE(page()->objectName() == "notePage");
    CHECK(rig.find("noteText")->property("text").toString().contains("Just begun"));

    // the other pages
    for (std::string what : {"openSettings", "openTools"}) {
        rig.call(what.c_str());
        leave();
        start();
        CHECK(page()->objectName() == (what == "openTools" ? "toolsPage" : "settingsPage"));
    }
    for (QString tool : {"HistoryPage", "ConflictsPage", "StoragePage", "ReadingPage", "DuplicatesPage"}) {
        QMetaObject::invokeMethod(rig.window, "openTool", Q_ARG(QVariant, tool), Q_ARG(QVariant, QVariant()));
        leave();
        start();
        CHECK(page()->objectName().compare(tool, Qt::CaseInsensitive) == 0);
        CHECK(depth() == 5);  // (over the note, the settings and the tools)
        rig.call("back");
        QTest::qWait(450);
    }

    // what is gone meanwhile is not opened; what cannot be read is passed over
    start();
    rig.call("openDetails", other);
    rig.call("openPdf", gone);
    QTest::qWait(500);
    leave();
    rig.session.reset();
    rig.lib.eraseItems(rig.library, {other});
    rig.beginSession();
    CHECK(depth() == 1);
    rig.session.reset();
    for (auto bad : {Json("words"), Json{{"dir", "library"}, {"library", rig.library}, {"pages", "x"}},
                     Json{{"dir", "library-of-another"}, {"library", rig.library}, {"pages", Json::array({Json::array({"SettingsPage", Json::object()})})}}}) {
        rig.config.set("/mobile/place", bad);
        rig.beginSession();
        CHECK(depth() == 1);
        rig.session.reset();
    }
}

TEST_CASE("what was read last, at its place; light and dark by choice")
{
    Rig rig;
    std::string a, b;
    rig.addPaper("First", 12, &a);
    rig.addPaper("Second", 3, &b);
    CHECK(rig.app->recent().isEmpty());
    rig.openPdf(a);
    QMetaObject::invokeMethod(rig.view(), "goToPage", Q_ARG(QVariant, 5));
    QTest::qWait(300);
    CHECK(rig.view()->property("page").toInt() == 5);
    QTest::keyClick(rig.window, Qt::Key_Back);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("readerPage") == nullptr; }));
    rig.openPdf(b);
    QTest::keyClick(rig.window, Qt::Key_Back);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("readerPage") == nullptr; }));
    auto recent = rig.app->recent();
    REQUIRE(recent.size() == 2);
    CHECK(recent[0].toMap()["title"] == "Second");
    CHECK(recent[1].toMap()["key"] == qs(a));
    CHECK(recent[1].toMap()["progress"].toReal() == doctest::Approx(0.5).epsilon(0.1));
    CHECK(rig.find("recent")->isVisible());
    rig.shot("recent");
    // a PDF that is not here, and no server to get it from
    std::string gone;
    rig.addPaper("Elsewhere", 0, &gone);
    fs::remove(rig.lib.attachmentFile(rig.library, *rig.lib.item(rig.library, gone)));
    QTest::qWait(300);
    QMetaObject::invokeMethod(rig.window, "openPdf", Q_ARG(QVariant, qs(gone)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("readerProblem") && rig.find("readerProblem")->isVisible(); }));
    CHECK(rig.find("readerProblem")->property("text").toString().contains("not on this device"));
    CHECK(rig.find("readerBar")->property("title") == "Elsewhere");
    QTest::qWait(450);
    rig.shot("not-here");
    QMetaObject::invokeMethod(rig.window, "back");
    QTest::qWait(450);
    // another library has its own
    auto group = rig.lib.createLibrary("Group", "group");
    QSignalSpy others(rig.app, &App::recentChanged);
    rig.app->setLibraryId(group);
    CHECK(others.count() == 1);
    CHECK(rig.app->recent().isEmpty());
    rig.app->setLibraryId(rig.library);
    CHECK(rig.app->recent().size() == 2);
    // files brought by a sync: the rows are asked for them again
    QSignalSpy again(rig.app->items(), &QAbstractItemModel::dataChanged);
    emit rig.app->controller().filesDownloaded();
    CHECK(again.count() == 1);
    // the covers are drawn, and kept
    REQUIRE(QTest::qWaitFor([&] {
        std::error_code ec;
        auto files = fs::directory_iterator(rig.dir / "covers", ec);
        return !ec && std::distance(fs::begin(files), fs::end(files)) == 2;
    }));
    // one that is deleted is not offered any more
    rig.lib.eraseItems(rig.library, {b});
    REQUIRE(QTest::qWaitFor([&] { return rig.app->recent().size() == 1; }));

    auto ground = [&] { return rig.window->property("color").value<QColor>().lightness(); };
    rig.app->setAppearance(2);
    REQUIRE(QTest::qWaitFor([&] { return ground() < 60; }));
    rig.shot("dark-library");
    rig.app->setAppearance(1);
    REQUIRE(QTest::qWaitFor([&] { return ground() > 200; }));
    CHECK(rig.config.get("/mobile/appearance", 0).get<int>() == 1);
    rig.app->setAppearance(0);
}

TEST_CASE("reader: the bars leave while one reads, and only a tap brings them back; to a page by its number")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Long", 40, &pdf);
    rig.openPdf(pdf);
    auto bars = [&] { return rig.view()->property("bars").toBool(); };
    CHECK(bars());
    rig.drag({200, 700}, {200, 300}, 10, 150);
    CHECK_FALSE(bars());
    QTest::qWait(350);
    CHECK_FALSE(rig.find("tools")->isVisible());
    rig.shot("bare");
    // back up, also to the very top
    QSignalSpy shown(rig.view(), SIGNAL(barsChanged()));
    rig.drag({200, 300}, {200, 450}, 10, 150);
    rig.drag({200, 200}, {200, 800}, 10, 150);
    rig.drag({200, 200}, {200, 800}, 10, 150);
    CHECK(rig.find("flick")->property("contentY").toReal() == 0);
    QTest::qWait(300);
    CHECK_FALSE(bars());
    CHECK(shown.isEmpty());
    // a tap on the page
    rig.touch(QPoint(300, 500));
    REQUIRE(QTest::qWaitFor([&] { return bars(); }));
    QTest::qWait(400);  // (not a double tap)
    rig.touch(QPoint(300, 500));
    REQUIRE(QTest::qWaitFor([&] { return !bars(); }));
    // two taps: the words larger, and the page again; the bars stay as they are, not even for a moment
    auto zoom = [&] { return rig.view()->property("zoom").toReal(); };
    for (bool on : {false, true}) {
        QTest::qWait(400);
        if (bars() != on)
            rig.touch(QPoint(300, 500));
        REQUIRE(QTest::qWaitFor([&] { return bars() == on; }));
        for (int i = 0; i < 2; ++i) {
            QTest::qWait(400);
            shown.clear();
            auto before = zoom();
            rig.touch(QPoint(300, 500));
            QTest::qWait(60);
            rig.touch(QPoint(300, 500));
            QTest::qWait(500);
            CHECK(std::abs(zoom() - before) > before * 0.1);
            CHECK(bars() == on);
            CHECK(shown.isEmpty());
        }
        // slow ones: the first has done what it does; undone
        QTest::qWait(400);
        auto before = zoom();
        rig.touch(QPoint(300, 500));
        QTest::qWait(230);
        rig.touch(QPoint(300, 500));
        QTest::qWait(500);
        if (std::abs(zoom() - before) > before * 0.1)  // (else the machine was slow, and they were two)
            CHECK(bars() == on);
    }
    // a scroll up takes them away as well
    REQUIRE(bars());
    QMetaObject::invokeMethod(rig.view(), "goToPage", Q_ARG(QVariant, 5));
    QTest::qWait(300);
    rig.drag({200, 300}, {200, 600}, 10, 150);
    CHECK_FALSE(bars());
    QTest::qWait(400);
    rig.touch(QPoint(300, 500));
    REQUIRE(QTest::qWaitFor([&] { return bars(); }));
    // with a tool they stay
    QTest::qWait(400);
    rig.app->setPenOnly(true);
    rig.touch("tool-highlight");
    rig.drag({200, 700}, {200, 300}, 10, 150);
    CHECK(bars());
    rig.touch("tool-highlight");  // again: its colours
    REQUIRE(QTest::qWaitFor([&] { return rig.find("colors")->isVisible(); }));
    rig.reader->setTool(Reader::Select);

    CHECK(rig.reader->pageOf("12") == 11);
    CHECK(rig.reader->pageOf("41") == -1);
    CHECK(rig.reader->pageOf("") == -1);
    rig.touch("readerMenu");
    QTest::qWait(300);
    rig.shot("reader-menu");
    auto* ask = rig.window->findChild<QObject*>("pageAsk");
    REQUIRE(ask);
    QMetaObject::invokeMethod(rig.window, "back");
    QMetaObject::invokeMethod(ask, "open");
    REQUIRE(QTest::qWaitFor([&] { return ask->property("opened").toBool(); }));
    rig.find("pageNumber")->setProperty("text", "23");
    rig.shot("page-ask");
    rig.accept();
    QTest::qWait(300);
    CHECK(rig.view()->property("page").toInt() == 22);
}

namespace {

// Pages full of words, in two columns
std::string denseWords(Rig& rig, int count)
{
    std::vector<std::vector<PdfTextLine>> pages(count);
    for (int p = 0; p < count; ++p)
        for (int i = 0; i < 44; ++i)
            for (int c = 0; c < 2; ++c) {
                PdfTextLine line;
                line.x = 54 + c * 260;
                line.y = 40 + i * 16;
                line.text = "Page " + std::to_string(p) + " line " + std::to_string(i) + " with some more words";
                pages[p].push_back(line);
            }
    std::string pdf;
    rig.addPaper("Words", 0, &pdf);
    writeTextPdf(rig.lib.attachmentFile(rig.library, *rig.lib.item(rig.library, pdf)), pages);
    return pdf;
}

} // namespace

TEST_CASE("a page's image put away is the same when it is taken out, and small where the page is words")
{
    QImage image(300, 200, QImage::Format_RGB32);
    image.fill(Qt::white);
    CHECK(PackedImage(image).bytes() < 100);
    {
        QPainter p(&image);
        p.fillRect(20, 20, 200, 3, Qt::black);
        for (int i = 0; i < 40; ++i)
            p.fillRect(i * 7, 60 + i, 2, 9, QColor(i * 5, 90, 200 - i));
        p.fillRect(299, 199, 1, 1, Qt::red);
    }
    const PackedImage packed(image);
    REQUIRE_FALSE(packed.isNull());
    CHECK(packed.bytes() < image.sizeInBytes() / 4);
    CHECK(packed.image() == image);
    // a photo is left as it is, and only for long nearly so
    std::mt19937 random(3);
    QImage photo(300, 200, QImage::Format_RGB32);
    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 300; ++x)
            photo.setPixelColor(x, y, QColor(x / 2 + int(random() % 4), y / 2 + int(random() % 4), 90 + int(random() % 4)));
    CHECK(PackedImage(photo).isNull());
    HeldImage held(photo, PackedImage(photo));
    CHECK(held.take() == photo);
    CHECK(held.take() == photo);
    held.putAway();
    CHECK(held.isRough());
    CHECK(held.bytes() < photo.sizeInBytes() / 3);
    const QImage again = held.take();
    REQUIRE(again.size() == photo.size());
    CHECK(std::abs(qGray(again.pixel(150, 100)) - qGray(photo.pixel(150, 100))) < 12);
}

TEST_CASE("reader: what it holds is bounded at any zoom, and what is seen stays sharp as it is scrolled")
{
    Rig rig;
    const auto pdf = denseWords(rig, 12);
    rig.openPdf(pdf);
    auto held = [&] { return rig.reader->imageBytes() + PageItem::textureBytes(); };
    // the part of a page in sight is in an image as sharp as the screen
    auto sharp = [&] {
        const auto view = rig.view();
        const qreal zoom = view->property("zoom").toReal();
        auto* flick = rig.find("flick");
        const QRectF seen((flick->property("contentX").toReal() - view->property("leftEdge").toReal()) / zoom,
                          (flick->property("contentY").toReal() - view->property("topEdge").toReal()) / zoom, flick->width() / zoom, flick->height() / zoom);
        for (int page = 0; page < rig.reader->pageCount(); ++page) {
            const auto place = rig.reader->pagePlace(page);
            const auto part = seen.intersected(place).translated(-place.topLeft());
            if (part.isEmpty())
                continue;
            if (const auto whole = rig.reader->pageImage(page); !whole.isNull() && whole.width() >= place.width() * zoom * 0.97)
                continue;
            QRectF has;
            const auto detail = rig.reader->detailImage(page, &has);
            if (detail.isNull() || !has.adjusted(-1, -1, 1, 1).contains(part) || detail.width() < has.width() * zoom * 0.97)
                return false;
        }
        return true;
    };
    CHECK(QTest::qWaitFor(sharp, 5000));
    CHECK(held() < 12 << 20);
    for (qreal zoom : {2.6, 6.0}) {
        CAPTURE(zoom);
        QMetaObject::invokeMethod(rig.view(), "zoomAt", Q_ARG(QVariant, 100), Q_ARG(QVariant, 300), Q_ARG(QVariant, zoom));
        CHECK(QTest::qWaitFor(sharp, 5000));
        qint64 most = 0;
        int looks = 0, soft = 0;
        for (int i = 0; i < 160; ++i) {  // some 700 pixels a second, on over the page's end
            QMetaObject::invokeMethod(rig.view(), "scrollTo", Q_ARG(QVariant, rig.find("flick")->property("contentX")),
                                      Q_ARG(QVariant, rig.find("flick")->property("contentY").toReal() + 7));
            QTest::qWait(8);
            most = std::max(most, held());
            ++looks;
            soft += !sharp();
        }
        CHECK(soft <= looks / 10);  // (a slow machine: a moment)
        CHECK(most < 24 << 20);     // (whole pages in this size were 100 MB and more)
        CHECK(QTest::qWaitFor(sharp, 5000));
    }
}

TEST_CASE("reader: under another page of the app its images are let go, and there at once when it is back; so in the background")
{
    Rig rig;
    const auto pdf = denseWords(rig, 6);
    rig.openPdf(pdf);
    QMetaObject::invokeMethod(rig.view(), "goToPage", Q_ARG(QVariant, 2));
    QTest::qWait(700);
    const QRect middle(20, 200, rig.window->width() - 40, 300);
    const QImage before = rig.window->grabWindow().copy(middle);
    const qint64 held = rig.reader->imageBytes(), textures = PageItem::textureBytes();
    CHECK(textures > 1 << 20);

    rig.call("openTools");
    QTest::qWaitFor([&] { return PageItem::textureBytes() == 0; }, 6000);
    CHECK(PageItem::textureBytes() == 0);
    CHECK(rig.reader->away());
    CHECK(rig.reader->imageBytes() <= held);
    rig.call("back");
    CHECK(QTest::qWaitFor([&] { return !rig.reader->away(); }));
    QCoreApplication::processEvents();
    CHECK_FALSE(rig.reader->pageImage(2).isNull());  // (from what was put away)
    QTest::qWait(700);
    CHECK(rig.window->grabWindow().copy(middle) == before);

    emit qApp->applicationStateChanged(Qt::ApplicationInactive);
    emit qApp->applicationStateChanged(Qt::ApplicationSuspended);
    CHECK(rig.reader->imageBytes() < 1 << 20);
    CHECK_FALSE(rig.reader->pageImage(2).isNull());
    CHECK(rig.window->grabWindow().copy(middle) == before);  // (no page goes white meanwhile)
    QTest::qWait(300);
    emit qApp->applicationStateChanged(Qt::ApplicationActive);
    QTest::qWait(500);
    CHECK(rig.window->grabWindow().copy(middle) == before);
    QMetaObject::invokeMethod(rig.view(), "goToPage", Q_ARG(QVariant, 4));
    CHECK(QTest::qWaitFor([&] { return !rig.reader->pageImage(4).isNull(); }));
}

TEST_CASE("reader: the window's textures go when it is not seen, and it is the same after (on a graphics card)" *
          doctest::skip(qEnvironmentVariable("QT_QUICK_BACKEND") == "software"))
{
    Rig rig(false);
    const auto pdf = denseWords(rig, 3);
    rig.beginSession();
    rig.openPdf(pdf);
    QTest::qWait(500);
    const QImage before = rig.window->grabWindow();
    CHECK(PageItem::textureBytes() > 1 << 20);
    const bool quits = QGuiApplication::quitOnLastWindowClosed();
    QGuiApplication::setQuitOnLastWindowClosed(false);
    rig.window->hide();
    rig.window->releaseResources();
    CHECK(QTest::qWaitFor([&] { return PageItem::textureBytes() == 0; }, 3000));
    rig.window->show();
    REQUIRE(QTest::qWaitForWindowExposed(rig.window));
    QTest::qWait(500);
    CHECK(PageItem::textureBytes() > 1 << 20);
    CHECK(rig.window->grabWindow().copy(20, 200, 300, 300) == before.copy(20, 200, 300, 300));
    QGuiApplication::setQuitOnLastWindowClosed(quits);
}

TEST_CASE("reader: in the card of a link two fingers make it larger, and it goes on into the pages before and after")
{
    Rig rig;
    auto file = rig.dir / "linked.pdf";
    writeLinkedPdf(file);
    rig.openPdf(jstr(rig.lib.importAttachment(rig.library, file, ""), "key"));
    auto* card = rig.find("linkCard");
    auto* glance = rig.find("glance");
    const qreal zoom = rig.view()->property("zoom").toReal(), top = rig.view()->property("topY").toReal();
    rig.touch(rig.at(102, 87));
    REQUIRE(QTest::qWaitFor([&] { return card->opacity() == 1; }));
    const qreal each = card->property("each").toReal();
    auto y = [&] { return glance->property("contentY").toReal() / card->property("each").toReal(); };
    auto x = [&] { return glance->property("contentX").toReal() / card->property("each").toReal(); };
    // the entry's first letter stays between the fingers
    const auto place = rig.place(glance);
    const QPoint at = (place.topLeft() + QPointF(60, 60)).toPoint();
    const QPointF under(x() + 60 / each, y() + 60 / each);
    rig.pinch(at, 40, 110);
    const qreal larger = card->property("each").toReal();
    CHECK(larger > each * 1.8);
    CHECK(card->property("shown").toBool());
    CHECK(x() + 60 / larger == doctest::Approx(under.x()).epsilon(0.02));
    CHECK(y() + 60 / larger == doctest::Approx(under.y()).epsilon(0.02));
    CHECK(rig.view()->property("zoom").toReal() == zoom);  // (the page behind it stays)
    CHECK(rig.view()->property("topY").toReal() == top);
    // sharp again: an image of what is seen, as large
    CHECK(QTest::qWaitFor([&] {
        QRectF part;
        const auto image = rig.reader->detailImage(2, &part, true);
        const auto whole = rig.reader->glanceImage(2);
        return (!image.isNull() && image.width() > part.width() * larger * 0.97) || whole.width() > 612 * larger * 0.97;
    }, 5000));
    rig.shot("link-card-larger");
    // up: the page before, which is there; and as far as the document's beginning
    for (int i = 0; i < 40 && y() > 1; ++i)
        rig.drag(place.center().toPoint() - QPoint(0, 80), place.center().toPoint() + QPoint(0, 90), 5);
    CHECK(QTest::qWaitFor([&] { return y() < 5; }, 4000));
    CHECK(QTest::qWaitFor([&] { return !rig.reader->glanceImage(0).isNull(); }));
    CHECK(rig.reader->glanceImage(2).isNull());  // (only what is near)
    CHECK(card->property("shown").toBool());
    CHECK(rig.view()->property("topY").toReal() == top);
    // smaller: not less than the page's width
    rig.pinch(place.center().toPoint(), 160, 20);
    rig.pinch(place.center().toPoint(), 160, 20);
    CHECK(card->property("each").toReal() * 612 >= glance->width() * 0.99);
    // it is still followed by a touch, to where the link leads
    QTest::qWait(500);
    rig.touch(place.center().toPoint());
    CHECK(QTest::qWaitFor([&] { return rig.view()->property("topY").toReal() > rig.reader->pageTop(1); }));
    CHECK(QTest::qWaitFor([&] { return rig.reader->imageBytes() < 8 << 20; }));
}

#ifdef __linux__
TEST_CASE("the end does not wait for a server that does not answer, nor does another account")
{
    // One that takes no more connections: to make one lasts until it is given up, ten seconds
    const int listening = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    REQUIRE(::bind(listening, reinterpret_cast<sockaddr*>(&address), sizeof address) == 0);
    REQUIRE(::listen(listening, 0) == 0);
    socklen_t length = sizeof address;
    ::getsockname(listening, reinterpret_cast<sockaddr*>(&address), &length);
    std::vector<int> waiting;
    for (int i = 0; i < 4; ++i) {
        waiting.push_back(::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0));
        ::connect(waiting.back(), reinterpret_cast<sockaddr*>(&address), sizeof address);
    }
    SyncTarget target;
    target.id = "deaf";
    target.name = "deaf";
    target.kind = "server";
    target.url = "http://127.0.0.1:" + std::to_string(ntohs(address.sin_port));
    target.username = "ada";
    target.token = "none";
    QElapsedTimer clock;
    {
        Rig rig(false);
        rig.config.upsertTarget(target);
        rig.config.setActiveTarget("deaf");
        rig.begin();
        rig.app->sync();
        REQUIRE(QTest::qWaitFor([&] { return rig.app->syncing(); }));
        QTest::qWait(200);
        CHECK(rig.app->syncing());
        // broken off: soon over, as far as one sees
        QSignalSpy done(&rig.app->controller(), &gui::SyncController::finished);
        clock.start();
        rig.app->controller().cancel();
        CHECK(clock.elapsed() < 300);
        CHECK(done.wait(4000));
        CHECK_FALSE(rig.app->syncing());
        rig.app->sync();
        QTest::qWait(200);
        clock.start();
    }
    CHECK(clock.elapsed() < 2500);
    for (int s : waiting)
        ::close(s);
    ::close(listening);
}
#endif

// What reading takes, in MB: images held, textures, the process. OURNOTES_MEMORY=<a PDF> (only read)
// QT_SCALE_FACTOR=3 test_mobile -tc=memory -ns
TEST_CASE("memory" * doctest::skip())
{
    fs::path given = qEnvironmentVariable("OURNOTES_MEMORY").toStdString();
    REQUIRE(!given.empty());
    Rig rig(false);
    std::string pdf;
    rig.addPaper("Paper", 1, &pdf);
    fs::copy_file(given, rig.lib.attachmentFile(rig.library, *rig.lib.item(rig.library, pdf)), fs::copy_options::overwrite_existing);
    for (int page = 0; page < 60; ++page)  // (something marked on each, as in what one reads)
        rig.lib.createItem(rig.library, Json{{"itemType", "annotation"}, {"parentItem", pdf}, {"annotationType", "highlight"},
            {"annotationText", "words"}, {"annotationColor", "#ffd400"}, {"annotationSortIndex", "00000|000000|00000"},
            {"annotationPosition", Json{{"pageIndex", page}, {"rects", Json::array({Json::array({72, 700, 200, 712})})}}.dump()}});
    rig.begin({402, 874});
    auto resident = [] {
        long pages = 0, of = 0;
        std::ifstream("/proc/self/statm") >> of >> pages;
        return pages * 4096 / 1048576;
    };
    auto allocated = [] {
#ifdef __GLIBC__
        const auto m = mallinfo2();
        return qint64(m.uordblks) + qint64(m.hblkhd);
#else
        return qint64(0);
#endif
    };
    long most = 0;
    qint64 mostHeld = 0;
    int looks = 0, blank = 0;  // how often a page in sight had no image yet
    QTimer watch;
    QObject::connect(&watch, &QTimer::timeout, [&] {
        most = std::max(most, resident());
        if (rig.reader && rig.view() && rig.reader->ready()) {
            const qreal zoom = rig.view()->property("zoom").toReal(), top = rig.view()->property("topY").toReal();
            ++looks;
            for (int page = rig.reader->pageAt(top); page < rig.reader->pageCount() && rig.reader->pageTop(page) < top + 800 / zoom; ++page)
                if (!rig.reader->isRendered(page)) {
                    ++blank;
                    break;
                }
        }
        if (rig.reader)
            mostHeld = std::max(mostHeld, rig.reader->imageBytes() + PageItem::textureBytes());
    });
    watch.start(15);
    auto say = [&](const char* what) {
        const qint64 images = rig.reader ? rig.reader->imageBytes() : 0, textures = PageItem::textureBytes();
        std::printf("%-22s images %4lld  textures %4lld  most of both %4lld | allocated %4lld  resident %4ld, at most %4ld MB, a page blank %2d %% of the time\n", what,
                    (long long)(images >> 20), (long long)(textures >> 20), (long long)(mostHeld >> 20), (long long)(allocated() >> 20), resident(), most, looks ? 100 * blank / looks : 0);
        std::fflush(stdout);
        most = 0;
        mostHeld = 0;
        looks = blank = 0;
    };
    QTest::qWait(1500);
    say("library");
    rig.openPdf(pdf);
    QTest::qWait(1500);
    say("opened");
    auto fling = [&](int n) {
        for (int i = 0; i < n; ++i) {
            rig.drag({200, 640}, {200, 160}, 6);
            QTest::qWait(350);
        }
    };
    fling(12);
    say("flung");
    QTest::qWait(7000);
    say("at rest");
    QMetaObject::invokeMethod(rig.view(), "zoomInto", Q_ARG(QVariant, 120), Q_ARG(QVariant, 400));
    QTest::qWait(1500);
    say("a column");
    rig.shot("memory-column");
    for (int i = 0; i < 6; ++i) {
        rig.drag({200, 640}, {200, 300}, 20);
        QTest::qWait(150);
    }
    say("scrolled in it");
    QTest::qWait(7000);
    say("at rest");
    QMetaObject::invokeMethod(rig.view(), "zoomAt", Q_ARG(QVariant, 200), Q_ARG(QVariant, 400), Q_ARG(QVariant, 2.8));
    QTest::qWait(1500);
    for (int i = 0; i < 4; ++i)
        rig.drag({300, 600}, {120, 300}, 20);
    QTest::qWait(1500);
    say("four times as large");
    rig.shot("memory-four");
    QTest::qWait(7000);
    say("at rest");
    // where a link leads, and the pages small
    QVariantMap link;
    for (int page = 0; page < std::min(10, rig.reader->pageCount()) && link.isEmpty(); ++page)
        for (auto& l : rig.reader->document()->links(page))
            if (link.isEmpty() && l.page > 1)
                link = rig.reader->linkAt(rig.reader->places()[page].left() + (l.rect.x0 + l.rect.x1) / 2,
                                          rig.reader->pageTop(page) + (l.rect.y0 + l.rect.y1) / 2, 3);
    if (!link.isEmpty()) {
        QMetaObject::invokeMethod(rig.find("linkCard"), "show", Q_ARG(QVariant, link), Q_ARG(QVariant, QRectF(100, 300, 20, 10)));
        QTest::qWait(2000);
        say("a link's card");
        QMetaObject::invokeMethod(rig.find("linkCard"), "close");
        QTest::qWait(1000);
    }
    auto* lists = rig.window->findChild<QObject*>("lists");
    QMetaObject::invokeMethod(lists, "open");
    rig.waitOpened();
    rig.window->findChild<QObject*>("tabs")->setProperty("current", 1);
    QTest::qWait(5000);
    say("the pages small");
    QMetaObject::invokeMethod(lists, "close");
    QTest::qWait(12000);
    say("at rest");
    emit qApp->applicationStateChanged(Qt::ApplicationInactive);
    emit qApp->applicationStateChanged(Qt::ApplicationSuspended);
    QTest::qWait(1500);
    say("suspended");
    emit qApp->applicationStateChanged(Qt::ApplicationActive);
    QTest::qWait(1500);
    say("back in front");
    rig.reader = nullptr;
    rig.call("back");
    QTest::qWait(3000);
    say("library");
}

// How long pages take to be made: test_mobile -tc="timing: pages" -ns
TEST_CASE("timing: pages" * doctest::skip())
{
    Rig rig;
    rig.config.set("/sync/targets", Json::array());
    auto* stack = rig.window->findChild<QObject*>("stack");
    for (int i = 0; i < qEnvironmentVariableIntValue("OURNOTES_TIMES"); ++i) {  // (to look at with a debugger)
        QMetaObject::invokeMethod(rig.window, "openSettings");
        QMetaObject::invokeMethod(rig.window, "back");
        QTest::qWait(1);
    }
    for (const char* page : {"SettingsPage", "ToolsPage", "SettingsPage", "StoragePage", "SettingsPage"}) {
        QElapsedTimer t;
        t.start();
        QMetaObject::invokeMethod(rig.window, "openTool", Q_ARG(QVariant, page), Q_ARG(QVariant, QVariant()));
        const auto made = t.nsecsElapsed() / 1e6;
        QTest::qWait(700);
        std::printf("%-16s %.1f ms, %d objects\n", page, made, (int)stack->property("currentItem").value<QQuickItem*>()->findChildren<QObject*>().size());
        QMetaObject::invokeMethod(rig.window, "back");
        QTest::qWait(700);
    }
}

// Touches, writing and changes at random, to find what breaks: nothing may crash or complain.
// OURNOTES_FUZZ=<seed> OURNOTES_FUZZ_SECONDS=<60> OURNOTES_DEMO=<a library's directory, copied
// first> test_mobile -tc=fuzz -ns
struct Nowhere : QObject {
    Q_OBJECT
public slots:
    void open(const QUrl&) {}
};

TEST_CASE("fuzz" * doctest::skip())
{
    fs::path demo = qEnvironmentVariable("OURNOTES_DEMO").toStdString();
    REQUIRE(!demo.empty());
    const int seconds = qEnvironmentVariableIntValue("OURNOTES_FUZZ_SECONDS");
    std::mt19937 random(qEnvironmentVariableIntValue("OURNOTES_FUZZ"));
    auto below = [&](int n) { return n < 1 ? 0 : int(random() % unsigned(n)); };
    // (nothing leaves this program: no pages in the browser, nothing asked of the network)
    Nowhere nowhere;
    for (auto* scheme : {"http", "https", "mailto", "file", "ournotes"})
        QDesktopServices::setUrlHandler(scheme, &nowhere, "open");
    QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::HttpProxy, "127.0.0.1", 9));
    for (auto* name : {"http_proxy", "https_proxy", "HTTPS_PROXY", "ALL_PROXY"})
        qputenv(name, "http://127.0.0.1:9");

    TempDir copy;
    fs::copy(demo, copy / "library", fs::copy_options::recursive);
    Rig rig(false);
    Library lib(copy / "library");
    rig.context = std::make_unique<gui::AppContext>(rig.config, lib);
    rig.engine = std::make_unique<QQmlApplicationEngine>();
    addImages(rig.engine.get(), copy / "covers");
    rig.engine->loadFromModule("OurNotesMobile", "Main");
    rig.window = qobject_cast<QQuickWindow*>(rig.engine->rootObjects().first());
    rig.app = rig.engine->singletonInstance<App*>("OurNotesMobile", "App");
    rig.window->resize(412, 870);
    REQUIRE(QTest::qWaitForWindowExposed(rig.window));
    auto library = lib.defaultLibrary();
    auto place = [&] { return QPoint(below(rig.window->width()), below(rig.window->height())); };
    auto any = [&](const char* type) {
        std::vector<std::string> keys;
        for (auto& i : lib.allItems(library))
            if (!*type || jstr(i, "itemType") == type)
                keys.push_back(jstr(i, "key"));
        return keys.empty() ? std::string() : keys[below((int)keys.size())];
    };
    const char* words[] = {"ether", "a $x^2$ b", "$$\\frac{1}{2}$$ ", "# ", "- ", "1. ", "\xE4\xB8\xAD\xE6\x96\x87", "10.1000/x", "<b>", " ", "$", "relativity"};
    QElapsedTimer time;
    time.start();
    int steps = 0;
    const char* step = "";
    std::map<std::string, int> pages;
    while (time.elapsed() < std::max(seconds, 5) * 1000) {
        ++steps;
        switch (below(22)) {
        case 0: case 1: case 2: case 3: case 4: case 5: case 6: step = "touch"; rig.touch(place()); break;
        case 7: case 8: case 9: step = "drag"; rig.drag(place(), place(), 2 + below(12)); break;
        case 10: step = "swipe back"; rig.drag({2, 200 + below(500)}, {150 + below(250), 200 + below(500)}, 3 + below(12)); break;
        case 11: step = "pinch"; rig.pinch(place(), 40 + below(300), 40 + below(300)); break;
        case 12: {
            step = "hold";
            auto at = place();
            QTest::touchEvent(rig.window, rig.finger).press(++touchId, at, rig.window);
            QTest::qWait(850);
            QTest::touchEvent(rig.window, rig.finger).release(touchId, at, rig.window);
            break;
        }
        case 13: case 14:
            step = "write";
            if (auto* item = rig.window->activeFocusItem()) {
                QInputMethodEvent e;
                e.setCommitString(QString::fromUtf8(words[below(std::size(words))]));
                QCoreApplication::sendEvent(item, &e);
                if (below(4) == 0)
                    QTest::keyClick(rig.window, below(2) ? Qt::Key_Return : Qt::Key_Backspace);
            }
            break;
        case 15: step = "back"; QMetaObject::invokeMethod(rig.window, "back"); break;
        case 16:
            step = "turned";
            if (below(4) == 0)
                below(3) ? rig.window->resize(412, 870) : below(2) ? rig.window->resize(870, 412) : rig.window->resize(1180, 820);
            break;
        case 17: step = "keyboard"; Keyboard::get().setHeight(below(2) ? 0 : std::min(336, rig.window->height() / 2)); break;
        case 18:
            step = "a page";
            switch (below(8)) {
            case 0: if (auto k = any("attachment"); !k.empty()) QMetaObject::invokeMethod(rig.window, "openPdf", Q_ARG(QVariant, qs(k))); break;
            case 1: if (auto k = any("note"); !k.empty()) QMetaObject::invokeMethod(rig.window, "openNote", Q_ARG(QVariant, qs(k))); break;
            case 2: if (auto k = any("journalArticle"); !k.empty()) QMetaObject::invokeMethod(rig.window, "openDetails", Q_ARG(QVariant, qs(k))); break;
            case 3: QMetaObject::invokeMethod(rig.window, "openSettings"); break;
            case 4: QMetaObject::invokeMethod(rig.window, "openTools"); break;
            case 5: {
                const char* tools[] = {"HistoryPage", "ConflictsPage", "StoragePage", "ReadingPage", "DuplicatesPage"};
                QMetaObject::invokeMethod(rig.window, "openTool", Q_ARG(QVariant, tools[below(5)]), Q_ARG(QVariant, QVariantMap()));
                break;
            }
            case 6:  // (its thread reads the PDFs while all goes on)
                rig.app->rebuildIndex();
                rig.app->setQuery(below(2) ? "ether" : "");
                break;
            default: rig.app->setAppearance(below(4)); break;
            }
            break;
        case 19: case 20: {
            // from another computer
            step = "a change";
            auto k = any(below(2) ? "note" : "");
            if (k.empty())
                break;
            switch (below(5)) {
            case 0: lib.addTag(library, {k}, "tag " + std::to_string(below(9))); break;
            case 1: lib.trashItems(library, {k}); break;
            case 2: lib.trashItems(library, {k}, false); break;
            case 3: lib.updateItem(library, k, [&](Json& d) { if (d.contains("note")) d["note"] = "<p>Anew " + std::to_string(steps) + "</p>"; else if (d.contains("title")) d["title"] = "Anew"; }); break;
            default: lib.createCollection(library, "Collection " + std::to_string(steps)); break;
            }
            break;
        }
        default: step = "wait"; QTest::qWait(below(500)); break;
        }
        QTest::qWait(below(60));
        if (auto* page = rig.find("stack") ? rig.find("stack")->property("currentItem").value<QQuickItem*>() : nullptr)
            ++pages[page->objectName().toStdString()];
        if (!complaints.isEmpty()) {
            MESSAGE("after step ", steps, ": ", step);
            break;
        }
    }
    std::string seen;
    for (auto& [name, n] : pages)
        seen += name + " " + std::to_string(n) + ", ";
    MESSAGE(steps, " steps: ", seen);
    CHECK(complaints.isEmpty());
    rig.engine.reset();
    rig.context.reset();
}

// Pictures of every page, for the README and to look at: OURNOTES_DEMO=<a library's
// directory, copied first> OURNOTES_SHOTS=<dir> test_mobile -tc=pictures -ns
TEST_CASE("pictures" * doctest::skip())
{
    fs::path demo = qEnvironmentVariable("OURNOTES_DEMO").toStdString();
    bool wide = qEnvironmentVariableIsSet("OURNOTES_DEMO_WIDE");
    REQUIRE(!demo.empty());
    for (bool dark : {false, true}) {
        TempDir copy;
        fs::copy(demo, copy / "library", fs::copy_options::recursive);
        Rig rig(false);
        Library lib(copy / "library");
        rig.context = std::make_unique<gui::AppContext>(rig.config, lib);
        rig.engine = std::make_unique<QQmlApplicationEngine>();
        addImages(rig.engine.get(), copy / "covers");
        rig.config.set("/mobile/appearance", dark ? 2 : 1);
        rig.engine->loadFromModule("OurNotesMobile", "Main");
        rig.window = qobject_cast<QQuickWindow*>(rig.engine->rootObjects().first());
        rig.app = rig.engine->singletonInstance<App*>("OurNotesMobile", "App");
        wide ? rig.window->resize(1180, 820) : rig.window->resize(412, 870);
        REQUIRE(QTest::qWaitForWindowExposed(rig.window));
        auto shot = [&](const char* name) {
            rig.shot((std::string(wide ? "w-" : "") + (dark ? "d-" : "") + name).c_str());
        };
        auto library = lib.defaultLibrary();
        auto key = [&](const char* title) {
            for (auto& i : lib.allItems(library))
                if (jstr(i, "title").rfind(title, 0) == 0)
                    return jstr(i, "key");
            FAIL(title);
            return std::string();
        };
        auto pdfOf = [&](const std::string& item) { return rig.app->pdfOf(qs(item)); };
        rig.app->reading(pdfOf(key("On the Relative")), 1, 4);
        rig.app->reading(pdfOf(key("Sketch of")), 2, 6);
        rig.app->reading(pdfOf(key("On the Electrodynamics")), 0, 7);
        QTest::qWait(900);  // (the covers are drawn)
        shot("library");
        if (!wide) {
            rig.touch("menuButton");
            QTest::qWait(400);
            shot("drawer");
            QMetaObject::invokeMethod(rig.window, "back");
            QTest::qWait(400);
        }
        rig.touch("sortButton");
        QTest::qWait(200);
        shot("sort");
        QMetaObject::invokeMethod(rig.window, "back");
        QTest::qWait(300);
        QMetaObject::invokeMethod(rig.window, "openDetails", Q_ARG(QVariant, qs(key("On the Electrodynamics"))));
        QTest::qWait(700);
        shot("item");
        QMetaObject::invokeMethod(rig.window, "openPdf", Q_ARG(QVariant, pdfOf(key("On the Electrodynamics"))));
        QTest::qWait(1200);
        rig.reader = rig.find("readerPage")->findChild<Reader*>("reader");
        shot("reader");
        rig.touch("tool-ink");
        rig.touch("tool-ink");
        QTest::qWait(200);
        shot("inks");
        rig.touch("tool-select");
        for (auto& a : lib.annotations(library, ss(pdfOf(key("On the Electrodynamics")))))
            if (jstr(a, "annotationColor") == "#5fb236")
                rig.reader->select(gui::jqs(a, "key"));
        QTest::qWait(200);
        shot("chosen");
        rig.reader->select({});
        QMetaObject::invokeMethod(rig.view(), "scrollTo", Q_ARG(QVariant, 0), Q_ARG(QVariant, 60));
        QPoint word = rig.at(300, 330);
        rig.reader->selectWord(300, 330);
        QTest::qWait(200);
        shot("words");
        rig.reader->clearSelection();
        rig.touch("listsButton");
        QTest::qWait(500);
        shot("contents");
        rig.find("tabs")->setProperty("current", 1);
        QTest::qWait(600);
        shot("pages");
        rig.find("tabs")->setProperty("current", 2);
        QTest::qWait(300);
        shot("annotations");
        QMetaObject::invokeMethod(rig.window, "back");
        QTest::qWait(400);
        if (!wide) {  // on its way back, under a finger
            QTest::touchEvent(rig.window, rig.finger).press(++touchId, {5, 500}, rig.window);
            for (int x = 10; x < 190; x += 12) {
                QTest::touchEvent(rig.window, rig.finger).move(touchId, {x, 500}, rig.window);
                QTest::qWait(8);
            }
            shot("swipe");
            QTest::touchEvent(rig.window, rig.finger).release(touchId, {190, 500}, rig.window);
            QTest::qWait(500);
        }
        auto notes = rig.app->item(qs(key("On the Electrodynamics")))["notes"].toList();
        REQUIRE(!notes.isEmpty());
        for (auto& n : notes)
            if (n.toMap()["title"].toString().startsWith("Reading"))
                QMetaObject::invokeMethod(rig.window, "openNote", Q_ARG(QVariant, n.toMap()["key"]));
        QTest::qWait(700);
        shot("note");
        QMetaObject::invokeMethod(rig.window, "openSettings");
        QTest::qWait(700);
        shot("settings");
        rig.engine.reset();
        rig.context.reset();
    }
}

// --- the desktop's tools, and several servers ---------------------------------------------------------

namespace {

// An ournotesd of the test's own
struct Served {
    TempDir dir;
    sync::Store store{dir / "server"};
    httplib::Server http;
    sync::ApiServer api;
    std::string url;
    std::thread thread;
    explicit Served(const std::string& user, sync::ServerOptions options = {}) : api(store, std::move(options))
    {
        store.createUser(user, "secret-word");
        api.mount(http);
        int port = http.bind_to_any_port("127.0.0.1");
        REQUIRE(port > 0);
        url = "http://127.0.0.1:" + std::to_string(port);
        thread = std::thread([this] { http.listen_after_bind(); });
        http.wait_until_ready();
    }
    ~Served()
    {
        api.stop();
        http.stop();
        thread.join();
    }
    // What is there, by another computer's hands
    std::set<std::string> titles(const std::string& user)
    {
        TempDir computer;
        Library lib(computer / "c");
        sync::HttpTransport transport(url, sync::HttpTransport::login(url, user, "secret-word", "computer", true), true);
        REQUIRE(sync::SyncEngine(lib, transport, "t").syncAll().errors.empty());
        std::set<std::string> out;
        for (auto& l : lib.libraries())
            for (auto& i : lib.allItems(l.id, false))
                out.insert(jstr(i, "title"));
        return out;
    }
    std::string add(const std::string& user, const std::string& title)  // its key
    {
        TempDir computer;
        Library lib(computer / "c");
        sync::HttpTransport transport(url, sync::HttpTransport::login(url, user, "secret-word", "computer", true), true);
        sync::SyncEngine engine(lib, transport, "t");
        lib.defaultLibrary();
        REQUIRE(engine.syncAll().errors.empty());
        auto key = jstr(lib.createItem(lib.libraries().front().id, Json{{"itemType", "book"}, {"title", title}}), "key");
        REQUIRE(engine.syncAll().errors.empty());
        return key;
    }
};

void signIn(Rig& rig, const std::string& url, const std::string& user)
{
    rig.find("server")->setProperty("text", qs(url));
    rig.find("user")->setProperty("text", qs(user));
    rig.find("password")->setProperty("text", "secret-word");
    QTest::qWait(30);
    rig.touch("signIn");
    REQUIRE(QTest::qWaitFor([&] { return !rig.app->signingIn(); }, 10000));
}

bool still(Rig& rig) { return QTest::qWaitFor([&] { return !rig.app->syncing() && rig.app->goingOver().isEmpty(); }, 20000); }

void openTool(Rig& rig, const char* row, const char* page)
{
    if (!rig.find("toolsPage")) {
        rig.call("openTools");
        REQUIRE(QTest::qWaitFor([&] { return rig.find("toolsPage") && rig.find("toolsPage")->x() == 0; }));
        QTest::qWait(400);
    }
    rig.touch(row);
    REQUIRE(QTest::qWaitFor([&] { return rig.find(page) && rig.find(page)->x() == 0; }));
    QTest::qWait(400);
}

} // namespace

static QStringList crowded(QQuickWindow* window, qreal cut);

TEST_CASE("reader: a PDF read aloud goes on behind other apps, from page to page, as it does in front")
{
    FakeSpeaker::InTests fake;
    Rig rig;
    const auto pdf = denseWords(rig, 4);
    auto heard = [&](bool behind) {
        rig.openPdf(pdf);
        QMetaObject::invokeMethod(rig.view(), "goToPage", Q_ARG(QVariant, 0));
        REQUIRE(rig.reader->reading()->start(0, 0));
        auto* voice = FakeSpeaker::last();
        REQUIRE(voice);
        if (behind) {
            emit qApp->applicationStateChanged(Qt::ApplicationInactive);
            emit qApp->applicationStateChanged(Qt::ApplicationSuspended);
            QTest::qWait(80);
        }
        QStringList words;
        std::set<int> pages;
        for (int i = 0; i < 20000 && rig.reader->voice() != Reader::Silent && voice->next(); ++i) {
            if (rig.reader->voice() == Reader::Silent)
                break;
            words << rig.reader->reading()->text();
            for (auto& place : rig.reader->reading()->word())
                pages.insert(place.page);
            if (behind && words.size() % 97 == 0) {  // (paused and gone on with, on the locked screen)
                rig.reader->reading()->pause();
                rig.reader->reading()->resume();
            }
        }
        CHECK(pages == std::set<int>{0, 1, 2, 3});
        if (behind) {
            CHECK(rig.reader->imageBytes() < 1 << 20);
            emit qApp->applicationStateChanged(Qt::ApplicationActive);
            CHECK(QTest::qWaitFor([&] { return !rig.reader->pageImage(0).isNull(); }));
        }
        rig.reader->reading()->stop();
        QMetaObject::invokeMethod(rig.window, "back");
        QTest::qWait(450);
        return words;
    };
    const auto before = heard(false);
    CHECK(before.size() > 100);
    CHECK(heard(true).size() >= before.size());
}

TEST_CASE("the first pages in a list are held as large as they are seen, not larger")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("The paper", 2, &pdf);
    std::function<QQuickItem*(QQuickItem*)> picture = [&](QQuickItem* in) -> QQuickItem* {
        if (in->property("source").toUrl().toString().startsWith("image://cover/") && in->implicitWidth() > 0 && in->isVisible())
            return in;
        for (auto* child : in->childItems())
            if (auto* found = picture(child))
                return found;
        return nullptr;
    };
    QQuickItem* cover = nullptr;
    REQUIRE(QTest::qWaitFor([&] { return (cover = picture(rig.window->contentItem())) != nullptr; }));
    CHECK(std::abs(cover->implicitWidth() - cover->width()) <= 1);
    CHECK(std::abs(cover->implicitHeight() - cover->height()) <= 1);
}

TEST_CASE("settings: with which voice PDFs are read aloud: this device's, or for each language one of Google's, which says a few words")
{
    FakeSound::InTests sounds;
    FakeSpeaker::InTests voices;
    gui::Speaker::maker = nullptr;
    Rig rig;
    auto open = [&] {
        rig.call("openSettings");
        REQUIRE(QTest::qWaitFor([&] { return rig.find("readAloudVoice") != nullptr; }));
        QTest::qWait(700);
        auto* row = rig.find("readAloudVoice");
        for (auto* f = row->parentItem(); f; f = f->parentItem())
            if (f->property("contentY").isValid()) {
                f->setProperty("contentY", row->mapToItem(f, {0, 0}).y() + f->property("contentY").toReal() - 300);
                break;
            }
        QTest::qWait(200);
        return row;
    };
    auto* none = open();
    CHECK(none->property("value").toString() == "This device's");
    CHECK_FALSE(none->isEnabled());
    CHECK(none->property("subtitle").toString().contains("Once your server has a Google key"));
    rig.shot("voice-no-key");
    rig.call("back");
    QTest::qWait(450);

    FakeVoices google;
    gui::GoogleSpeaker::maker = [] { return gui::GoogleSpeaker::Access{[](int64_t) { return std::string("key"); }, [](int64_t) {}, [](auto&) { return false; }}; };
    auto* row = open();
    CHECK(row->isEnabled());
    CHECK(row->property("value").toString() == "Google, US F");
    rig.touch("readAloudVoice");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("voice-en-US-Wavenet-F") != nullptr; }));
    QTest::qWait(500);
    rig.shot("voices");
    CHECK(rig.find("voice-en-US-Wavenet-F")->property("chosen").toBool());
    CHECK_FALSE(rig.find("voiceOfDevice")->property("chosen").toBool());
    rig.touch("voice-en-US-Wavenet-D");
    CHECK(gui::GoogleSpeaker::voiceFor("en-US") == "en-US-Wavenet-D");
    CHECK(rig.find("voice-en-US-Wavenet-D")->property("chosen").toBool());
    CHECK_FALSE(rig.find("voice-en-US-Wavenet-F")->property("chosen").toBool());
    CHECK(row->property("value").toString() == "Google, US D");
    REQUIRE(QTest::qWaitFor([&] { return FakeSound::last() && FakeSound::last()->played.size() == 1; }, 5000));
    CHECK(google.bodies.back()["voice"]["name"] == "en-US-Wavenet-D");
    rig.touch("voiceOfDevice");
    CHECK_FALSE(gui::GoogleSpeaker::isWanted());
    CHECK(rig.find("voiceOfDevice")->property("chosen").toBool());
    CHECK_FALSE(rig.find("voice-en-US-Wavenet-D")->property("chosen").toBool());
    CHECK(FakeSound::last()->now == gui::Sound::Over);
    CHECK(row->property("value").toString() == "This device's");
}

TEST_CASE("what the server has translated this month, in the settings and on the storage page")
{
    TempDir keys;
    sync::ServerOptions options;
    options.google = std::make_shared<sync::GoogleService>(keys.path, [](const std::string&, const std::string& text, const std::string&) {
        return sync::GoogleService::Answer{text, "en"};
    });
    Served server("ada", options);
    Rig rig;
    rig.config.set("/sync/auto", false);
    SyncTarget target;
    target.id = "t";
    target.kind = "remote";
    target.url = server.url;
    target.username = "ada";
    target.token = sync::HttpTransport::login(server.url, "ada", "secret-word", "phone");
    rig.config.upsertTarget(target);
    rig.config.setActiveTarget("t");
    auto settings = [&] {
        rig.call("openSettings");
        REQUIRE(QTest::qWaitFor([&] { return rig.find("translatedThisMonth") != nullptr; }));
        QTest::qWait(700);
        return rig.find("translatedThisMonth");
    };
    auto back = [&] { rig.call("back"); QTest::qWait(450); };
    // no key: nothing is said of it
    CHECK_FALSE(settings()->isVisible());
    back();
    options.google->setKey("k");
    options.google->setLimit(sync::GoogleUse::Translate, 480000);
    REQUIRE(options.google->translate(std::string(4800, 'a'), "en").source == "en");
    for (int i = 0; i < 24; ++i)
        options.google->translate(std::string(4800, 'a'), "en");  // a quarter of it
    auto* row = settings();
    REQUIRE(QTest::qWaitFor([&] { return row->isVisible(); }));
    CHECK(row->property("value").toString() == "120,000 of 480,000 characters");
    CHECK(row->property("part").toDouble() == doctest::Approx(0.25));
    CHECK(row->property("subtitle").toString().contains("starts anew on 1 "));
    auto* page = rig.find("settingsPage");
    for (auto* f : page->findChildren<QQuickItem*>())
        if (f->inherits("QQuickFlickable") && f->height() > 400)
            f->setProperty("contentY", row->mapToItem(f, {0, 0}).y() + f->property("contentY").toReal() - 400);
    QTest::qWait(200);
    rig.shot("settings-allowance");
    CHECK(crowded(rig.window, 0).isEmpty());
    back();
    openTool(rig, "toolStorage", "storagePage");
    REQUIRE(QTest::qWaitFor([&] { return !rig.app->tools()->looking(); }, 10000));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("serverTranslated")->isVisible(); }));
    CHECK(rig.find("serverTranslated")->property("value").toString() == "120,000 of 480,000 characters");
    CHECK(rig.find("serverSpoken")->property("value").toString() == "0 of 3,200,000 characters");
    for (auto* f : rig.find("storagePage")->findChildren<QQuickItem*>())
        if (f->inherits("QQuickFlickable") && f->height() > 400)
            f->setProperty("contentY", rig.find("serverTranslated")->mapToItem(f, {0, 0}).y() + f->property("contentY").toReal() - 500);
    QTest::qWait(200);
    rig.shot("storage-allowance");
}

TEST_CASE("translated by the server that has a key for it, else as the device can by itself")
{
    on::test::FakeGoogle google;
    google.fromHere = false;  // (the key is for the server alone)
    google.good = "k";
    gui::googleKeyChanged();
    TempDir keys;
    std::atomic<int> byServer{0}, byOther{0};
    std::atomic<bool> refuses{false}, otherFails{false};
    sync::ServerOptions options;
    options.google = std::make_shared<sync::GoogleService>(keys.path, [&](const std::string&, const std::string& text, const std::string& target) {
        ++byServer;
        if (refuses)
            throw sync::SyncError("Google does not translate for this server: no", 502);
        return sync::GoogleService::Answer{target + " of " + text + " by the server", "en"};
    });
    Served with("ada", options), without("ada");
    auto other = [&](const std::string& text, const std::string&) {
        ++byOther;
        if (otherFails)
            throw Error("the other way fails");
        formats::Translation t;
        t.text = text + " by the other";
        t.source = "en";
        return t;
    };
    Rig rig;
    auto use = [&](const Served* server) {
        rig.config.setActiveTarget("");
        if (!server)
            return;
        SyncTarget target;
        target.id = "t";
        target.kind = "remote";
        target.url = server->url;
        target.username = "ada";
        target.token = sync::HttpTransport::login(server->url, "ada", "secret-word", "phone");
        rig.config.upsertTarget(target);
        rig.config.setActiveTarget("t");
    };
    auto ask = [&] {
        byServer = byOther = 0;
        return gui::usualTranslate(other)("motion", "zh-CN").text;
    };
    // no server, one from before, one without a key
    CHECK(ask() == "motion by the other");
    use(&without);
    CHECK(ask() == "motion by the other");
    options.google->setKey("k");
    use(&with);
    CHECK(ask() == "zh-CN of motion by the server");
    CHECK(byOther == 0);
    // it refuses: the other way; that fails as well: what the server said, the first asked
    refuses = true;
    CHECK(ask() == "motion by the other");
    CHECK(byServer == 1);
    otherFails = true;
    CHECK_THROWS_WITH(ask(), doctest::Contains("for this server: no"));
    // one without is not asked each time
    otherFails = refuses = false;
    use(&without);
    options.google->setKey("");
    use(&with);
    CHECK(ask() == "motion by the other");
    options.google->setKey("k");
    CHECK(ask() == "motion by the other");
    CHECK(byServer == 0);
    // one that is not there: neither, and what the other way says is what went wrong
    Served* gone = new Served("ada", options);
    use(gone);
    delete gone;
    CHECK(ask() == "motion by the other");
    otherFails = true;
    CHECK_THROWS_WITH(ask(), "the other way fails");
    otherFails = false;
#ifndef Q_OS_IOS
    // from the reader, with nothing put in place
    CHECK_FALSE(Translator::service());
#endif
}

TEST_CASE("signing in with a link: asked first, then a token of its own; another app may bring the link")
{
    Served server("ada");
    server.add("ada", "From the Computer");
    auto made = [&] { return qs(loginLinkUrl({server.url, "ada", server.store.createLoginCode("ada"), true})); };
    Rig rig;
    rig.config.set("/sync/auto", false);
    auto* ask = rig.find<QObject>("askSignIn");
    REQUIRE(ask);
    auto open = [&](QObject* dialog) { return dialog->property("visible").toBool(); };
    const auto signedIn = [&] { return server.store.tokens("ada").size() - 1; };  // (one is the computer's)
    // what is none, or cannot be right
    CHECK(rig.app->signInLink("https://example.org").isEmpty());
    CHECK(rig.app->signInLink("ournotes://item/LIB/ABCD2345").isEmpty());
    CHECK(rig.app->signInLink("ournotes://login?server=x").contains("error"));
    LinkInbox::get().open(QUrl("ournotes://login?server=https://a.org"));
    CHECK(QTest::qWaitFor([&] { return !rig.app->signingIn(); }));
    CHECK_FALSE(open(ask));
    // from the camera app, while something else is open
    rig.addPaper("Mine");
    LinkInbox::get().open(QUrl(made()));
    REQUIRE(QTest::qWaitFor([&] { return open(ask); }));
    auto words = ask->property("words").toString();
    CHECK(words.contains(qs(server.url) + " as ada"));
    CHECK(words.contains("on this device goes to that server"));
    CHECK(words.contains("not encrypted"));
    QTest::qWait(300);
    rig.shot("sign-in-question");
    CHECK(crowded(rig.window, 0).isEmpty());
    CHECK(signedIn() == 0);  // (nothing was asked of the server)
    CHECK_FALSE(rig.app->signedIn());
    rig.call("back");  // no
    REQUIRE(QTest::qWaitFor([&] { return !open(ask); }));
    QTest::qWait(300);
    CHECK_FALSE(rig.app->signedIn());
    CHECK(signedIn() == 0);
    // pasted in the settings, and yes
    rig.call("openSettings");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("pasteLink") && rig.find("settingsPage")->x() == 0; }));
    QTest::qWait(500);
    CHECK_FALSE(rig.find("scanCode")->isVisible());  // (no camera here)
    rig.shot("settings-signed-out");
    CHECK(crowded(rig.window, 0).isEmpty());
    rig.touch("pasteLink");
    auto* paste = rig.find<QObject>("pasteSignIn");
    REQUIRE(QTest::qWaitFor([&] { return open(paste); }));
    paste->setProperty("text", made() + "\n");
    QMetaObject::invokeMethod(paste, "accept");
    REQUIRE(QTest::qWaitFor([&] { return open(ask); }));
    QTest::qWait(300);
    QMetaObject::invokeMethod(ask, "accept");
    REQUIRE(QTest::qWaitFor([&] { return rig.app->signedIn() && !rig.app->signingIn(); }, 10000));
    CHECK(signedIn() == 1);
    CHECK(rig.app->username() == "ada");
    CHECK(rig.app->server() == qs(server.url));
    REQUIRE(still(rig));
    CHECK(server.titles("ada").count("Mine"));  // (as when one signs in with a password)
    auto after = [&] { return rig.app->signInLink(made())["words"].toString(); };
    CHECK(after().contains("signed in there already"));
    Served other("grace");
    CHECK(rig.app->signInLink(qs(loginLinkUrl({other.url, "grace", "0123456789abcdef", true})))["words"].toString().contains("nothing of the one you see now"));
    // used up: said, and nothing changes
    auto link = made();
    server.store.useLoginCode(ss(link).substr(ss(link).find("code=") + 5), "someone else");
    QSignalSpy failed(rig.app, &App::signInFailed);
    rig.app->signInWith(link);
    REQUIRE(QTest::qWaitFor([&] { return failed.size() == 1; }, 10000));
    CHECK(failed[0][0].toString().contains("has been used"));
    CHECK(rig.app->accounts().size() == 1);
}

TEST_CASE("a camera: its button is there, and what it reads is asked about")
{
    Served server("ada");
    CodeScanner::instead() = [&] {
        LinkInbox::get().open(QUrl(qs(loginLinkUrl({server.url, "ada", server.store.createLoginCode("ada"), true}))));
    };
    {
        Rig rig;
        rig.config.set("/sync/auto", false);
        rig.call("openSettings");
        REQUIRE(QTest::qWaitFor([&] { return rig.find("scanCode") && rig.find("settingsPage")->x() == 0; }));
        QTest::qWait(500);
        CHECK(rig.find("scanCode")->isVisible());
        rig.shot("settings-scan");
        rig.touch("scanCode");
        auto* ask = rig.find<QObject>("askSignIn");
        REQUIRE(QTest::qWaitFor([&] { return ask->property("visible").toBool(); }));
        QTest::qWait(300);
        QMetaObject::invokeMethod(ask, "accept");
        REQUIRE(QTest::qWaitFor([&] { return rig.app->signedIn(); }, 10000));
        REQUIRE(still(rig));
        emit CodeScanner::get().failed("OurNotes may not use the camera");
        QTest::qWait(100);
    }
    CodeScanner::instead() = nullptr;
}

TEST_CASE("another device signed in with the code this one shows")
{
    Served server("ada");
    Rig rig;
    rig.config.set("/sync/auto", false);
    SyncTarget target;
    target.id = "t";
    target.kind = "remote";
    target.url = server.url;
    target.username = "ada";
    target.token = server.store.createToken("ada", "this one");
    rig.config.upsertTarget(target);
    rig.config.setActiveTarget("t");
    rig.call("openSettings");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("signInAnother") && rig.find("settingsPage")->x() == 0; }));
    QTest::qWait(500);
    rig.touch("signInAnother");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("codePage") && rig.find("codePage")->x() == 0; }));
    auto* code = rig.find("codePage")->findChild<SignInCode*>("signInCode");
    REQUIRE(code);
    REQUIRE(QTest::qWaitFor([&] { return !code->link().isEmpty(); }, 10000));
    QTest::qWait(600);
    CHECK(rig.find("codeLeft")->property("text").toString().startsWith("Good for one device, for "));
    CHECK(code->warning().contains("no other device"));  // (127.0.0.1)
    // what is on the screen is the link
    for (int theme : {1, 2}) {
        rig.app->setAppearance(theme);
        QTest::qWait(300);
        auto shown = rig.window->grabWindow().convertToFormat(QImage::Format_Grayscale8);
        auto text = qr::decode(shown.constBits(), shown.width(), shown.height(), (int)shown.bytesPerLine());
        CHECK(text == ss(code->link()));
        rig.shot(theme == 1 ? "sign-in-code" : "sign-in-code-dark");
        CHECK(crowded(rig.window, 0).isEmpty());
    }
    rig.app->setAppearance(1);
    auto parsed = parseLoginLink(ss(code->link()));
    REQUIRE(parsed);
    CHECK(gui::signInWith(*parsed, "the other one").username == "ada");
    CHECK(server.store.tokens("ada").size() == 2);
    // too old: gone from the screen, and another one is made
    code->setUntil(0);
    REQUIRE(QTest::qWaitFor([&] { return code->link().isEmpty(); }, 5000));
    CHECK_FALSE(rig.find("qr")->isVisible());
    REQUIRE(QTest::qWaitFor([&] { return rig.find("newCode")->isVisible(); }));
    QTest::qWait(100);
    rig.touch("newCode");
    REQUIRE(QTest::qWaitFor([&] { return !code->link().isEmpty(); }, 10000));
    rig.app->setAppearance(0);
}

TEST_CASE("the key for Google of the server: given here for every device, told apart, removed")
{
    on::test::FakeGoogle google;
    TempDir keys;
    sync::ServerOptions options;
    options.google = std::make_shared<sync::GoogleService>(keys.path);
    Served server("ada", options);
    Rig rig;
    rig.config.set("/sync/auto", false);
    SyncTarget target;
    target.id = "t";
    target.kind = "remote";
    target.url = server.url;
    target.username = "ada";
    target.token = server.store.createToken("ada", "phone");
    rig.config.upsertTarget(target);
    rig.config.setActiveTarget("t");
    rig.call("openSettings");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("googleKey") && rig.find("settingsPage")->x() == 0; }));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("googleKey")->isVisible(); }, 10000));
    QTest::qWait(500);
    CHECK(rig.find("googleKey")->property("subtitle").toString() == "There is no key.");
    CHECK_FALSE(rig.find("spokenThisMonth")->isVisible());
    rig.shot("settings-server");
    CHECK(crowded(rig.window, 0).isEmpty());
    rig.touch("googleKey");
    auto* dialog = rig.find<QObject>("keyDialog");
    REQUIRE(QTest::qWaitFor([&] { return dialog->property("opened").toBool(); }));
    auto* field = rig.find("keyField");
    auto state = [&] { return rig.find("keyState")->property("text").toString(); };
    CHECK(field->property("echoMode").toInt() == 2);  // (Password)
    CHECK_FALSE(rig.find("removeKey")->isVisible());
    field->setProperty("text", "a-mistyped-key");
    QTest::qWait(100);
    rig.touch("giveKey");
    REQUIRE(QTest::qWaitFor([&] { return state().startsWith("Nothing was changed"); }, 10000));
    CHECK_FALSE(options.google->configured());
    field->setProperty("text", "good-key-1");
    QTest::qWait(100);
    rig.touch("giveKey");
    REQUIRE(QTest::qWaitFor([&] { return state().contains("Reading aloud: the key works."); }, 10000));
    CHECK(options.google->key() == "good-key-1");
    CHECK(field->property("text").toString().isEmpty());
    REQUIRE(QTest::qWaitFor([&] { return rig.find("removeKey")->isVisible(); }, 10000));
    QTest::qWait(200);
    rig.shot("google-key");
    rig.app->setAppearance(2);
    QTest::qWait(300);
    rig.shot("google-key-dark");
    rig.app->setAppearance(0);
    CHECK(crowded(rig.window, 0).isEmpty());
    REQUIRE(QTest::qWaitFor([&] { return rig.find("googleKey")->property("subtitle").toString().startsWith("There is a key, since "); }, 10000));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("spokenThisMonth")->property("value").toString() == "0 of 3,200,000 characters"; }, 10000));
    // taken away again
    rig.touch("removeKey");
    auto* sure = rig.find<QObject>("askRemoveKey");
    REQUIRE(QTest::qWaitFor([&] { return sure->property("opened").toBool(); }));
    CHECK(options.google->configured());
    QMetaObject::invokeMethod(sure, "accept");
    REQUIRE(QTest::qWaitFor([&] { return !options.google->configured(); }, 10000));
    REQUIRE(QTest::qWaitFor([&] { return state() == "There is no key."; }, 10000));
    rig.call("back");
    gui::googleKeyChanged();
}

TEST_CASE("two servers: each has its own library here; a touch goes from one to the other, and nothing goes with it")
{
    Served one("ada"), two("grace");
    two.add("grace", "From the Other Server");
    Rig rig(false);
    rig.lib.createItem(rig.library, Json{{"itemType", "book"}, {"title", "From the Phone"}});
    rig.beginSession();
    auto here = [&] {
        std::set<std::string> titles;
        auto& lib = rig.session->library();
        for (auto& l : lib.libraries())
            for (auto& i : lib.allItems(l.id, false))
                if (jstr(i, "parentItem").empty())
                    titles.insert(jstr(i, "title"));
        return titles;
    };
    using Titles = std::set<std::string>;
    auto comes = [&](const std::string& url) {  // its window, and its first sync
        if (!QTest::qWaitFor([&] { return rig.app->server() == qs(url); }, 20000))
            return false;
        QTest::qWait(100);  // (the window is made anew right after)
        return still(rig) && !rig.app->syncFailed();
    };
    auto settings = [&] {
        rig.call("openSettings");
        REQUIRE(QTest::qWaitFor([&] { return rig.find("server") != nullptr; }));
        QTest::qWait(500);
    };
    settings();
    signIn(rig, one.url, "ada");
    REQUIRE(comes(one.url));
    CHECK(here() == Titles{"From the Phone"});
    CHECK(one.titles("ada") == Titles{"From the Phone"});
    CHECK(rig.app->accounts().size() == 1);
    CHECK_FALSE(rig.find("signInForm")->isVisible());

    // another: back out of the form first; a password that is wrong is not taken away; then its library
    rig.touch("addServer");
    CHECK(rig.find("signInForm")->isVisible());
    CHECK(rig.find("cancelAdding")->isVisible());
    CHECK(rig.find("server")->property("text").toString().isEmpty());
    rig.shot("server-add");
    rig.find("password")->setProperty("text", "half a wo");
    rig.call("back");  // out of the form, not of the page
    QTest::qWait(300);
    CHECK_FALSE(rig.find("signInForm")->isVisible());
    CHECK(rig.find("password")->property("text").toString().isEmpty());
    REQUIRE(rig.find("settingsPage"));
    rig.touch("addServer");
    signIn(rig, two.url, "nobody");
    QTest::qWait(100);
    CHECK(rig.find("signInForm")->isVisible());
    CHECK(rig.find("password")->property("text").toString() == "secret-word");
    CHECK(rig.app->server() == qs(one.url));
    signIn(rig, two.url, "grace");
    REQUIRE(comes(two.url));
    CHECK(here() == Titles{"From the Other Server"});
    CHECK(rig.app->accounts().size() == 2);
    rig.shot("server-other");
    CHECK(two.titles("grace") == Titles{"From the Other Server"});  // nothing went there
    CHECK(accounts::libraryDir(rig.config).size() == 16);

    // deleted for good there, changed here: each stays with its own, however often one goes
    rig.app->setQuery("Other");
    {
        auto& lib = rig.session->library();
        auto id = lib.libraries().front().id;
        lib.eraseItems(id, {jstr(lib.allItems(id, false).front(), "key")});
        lib.createItem(id, Json{{"itemType", "book"}, {"title", "Written at the Second"}});
    }
    settings();
    rig.shot("servers");
    auto rows = rig.all("account");
    REQUIRE(rows.size() == 2);
    rig.tap(rows[0]);
    CHECK((rig.app->goingOver() == qs(one.url).remove("http://") || rig.app->server() == qs(one.url)));
    REQUIRE(comes(one.url));
    CHECK(here() == Titles{"From the Phone"});
    CHECK(two.titles("grace") == Titles{"Written at the Second"});  // (sent before one left)
    CHECK(one.titles("ada") == Titles{"From the Phone"});
    CHECK(rig.app->property("query").toString().isEmpty());

    // while a sync runs, and while the server left is gone: not kept waiting for it
    {
        auto& lib = rig.session->library();
        lib.createItem(lib.libraries().front().id, Json{{"itemType", "book"}, {"title", "Later"}});
    }
    rig.app->sync();
    REQUIRE(rig.app->syncing());
    rig.app->useAccount(rig.app->accounts()[1].toMap()["id"].toString());
    REQUIRE(comes(two.url));
    CHECK(here() == Titles{"Written at the Second"});
    rig.app->useAccount(rig.app->accounts()[0].toMap()["id"].toString());
    REQUIRE(comes(one.url));
    CHECK(here() == Titles{"From the Phone", "Later"});
    REQUIRE(QTest::qWaitFor([&] { return still(rig) && one.titles("ada").count("Later") == 1; }, 10000));
    CHECK(rig.session->library().conflicts(rig.session->library().libraries().front().id).empty());

    // out of the one not shown: it stays on this device, and is there again when signed in to
    settings();
    REQUIRE(rig.all("leaveOther").size() == 1);
    rig.tap(rig.all("leaveOther")[0]);
    rig.waitOpened();
    CHECK(rig.popup()->objectName() == "askLeave");
    CHECK(rig.popup()->property("words").toString().contains("there again when you sign in"));
    rig.accept();
    REQUIRE(QTest::qWaitFor([&] { return rig.app->accounts().size() == 1; }));
    CHECK(rig.app->server() == qs(one.url));
    // and of the one shown, with another there: that one's is shown
    rig.app->signIn(qs(two.url), "grace", "secret-word", true);
    REQUIRE(comes(two.url));
    CHECK(here() == Titles{"Written at the Second"});
    settings();
    rig.touch("signOut");
    rig.waitOpened();
    CHECK(rig.popup()->property("words").toString().contains(qs(one.url).remove("http://")));
    rig.accept();
    REQUIRE(comes(one.url));
    CHECK(here() == Titles{"From the Phone", "Later"});
    // out of the last: its library is still there; another account does not get it
    rig.app->signOut();
    CHECK_FALSE(rig.app->signedIn());
    CHECK(here() == Titles{"From the Phone", "Later"});
    rig.app->signIn(qs(two.url), "grace", "secret-word", true);
    REQUIRE(comes(two.url));
    CHECK(here() == Titles{"Written at the Second"});
    CHECK(two.titles("grace") == Titles{"Written at the Second"});
    CHECK(one.titles("ada") == Titles{"From the Phone", "Later"});
    QTest::qWait(300);
}

TEST_CASE("an account from before 0.3.2 keeps the library there was, also when it is signed in to again")
{
    TempDir dir;
    Config config(dir / "config.json");
    SyncTarget a;
    a.id = "old-id";
    a.kind = "remote";
    a.url = "https://Example.org:8642/";
    a.username = "ada";
    config.upsertTarget(a);
    config.setActiveTarget(a.id);
    config.set("/mobile/recent", Json::array({Json{{"library", 1}, {"key", "ABCD2345"}}}));
    accounts::adopt(config);
    CHECK(accounts::libraryDir(config) == "library");
    auto b = a;
    b.id = "b";
    b.url = "https://other.example:1";
    CHECK(accounts::idBefore(config, b).empty());
    CHECK(accounts::show(config, b));  // a library of its own
    auto theirs = accounts::libraryDir(config);
    CHECK(startsWith(theirs, "library-"));
    CHECK(config.get("/mobile/recent", 0).empty());
    config.set("/mobile/lastSync", 77);
    a.id = "new-id";
    a.url = "https://example.org:8642";
    CHECK(accounts::idBefore(config, a) == "old-id");  // (what was synced with it stays synced)
    CHECK(accounts::show(config, a));
    CHECK(accounts::libraryDir(config) == "library");
    CHECK(config.get("/mobile/recent", 0).size() == 1);
    CHECK(config.get("/mobile/lastSync", 1) == 0);
    CHECK_FALSE(accounts::show(config, a));
    CHECK(accounts::show(config, b));
    CHECK(accounts::libraryDir(config) == theirs);
    CHECK(config.get("/mobile/lastSync", 1) == 77);
    config.set("/mobile/libraryDir", "../elsewhere");  // (nothing but one of them)
    CHECK(accounts::libraryDir(config) == "library");
}

TEST_CASE("tools: what the syncs did, and both sides of a conflict")
{
    Served server("ada");
    Rig rig;
    auto lib = rig.library;
    auto note = jstr(rig.lib.createNote(lib, "<p>First thought</p>"), "key");
    rig.addPaper("Paper");
    rig.call("openTools");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("toolsPage") && rig.find("toolsPage")->x() == 0; }));
    CHECK(rig.find("toolSync")->property("text").toString() == "Sync");  // (not signed in: to the settings)
    openTool(rig, "toolHistory", "historyPage");
    CHECK(rig.all("run").isEmpty());
    rig.call("back");
    QTest::qWait(500);

    rig.app->signIn(qs(server.url), "ada", "secret-word", true);
    REQUIRE(QTest::qWaitFor([&] { return rig.app->signedIn(); }, 10000));
    REQUIRE(still(rig));
    // the note changed on both sides at once: here first
    auto id = rig.lib.libraries().front().id;
    rig.lib.updateItem(id, note, [](Json& d) { d["note"] = "<p>Second thought, on the phone</p>"; });
    QTest::qWait(1100);  // (the later one is kept)
    {
        TempDir computer;
        Library other(computer / "c");
        sync::HttpTransport transport(server.url, sync::HttpTransport::login(server.url, "ada", "secret-word", "computer", true), true);
        sync::SyncEngine engine(other, transport, "t");
        REQUIRE(engine.syncAll().errors.empty());
        other.updateItem(other.libraries().front().id, note, [](Json& d) { d["note"] = "<p>Second thought, on the computer</p>"; });
        REQUIRE(engine.syncAll().errors.empty());
    }
    rig.app->sync();
    REQUIRE(QTest::qWaitFor([&] { return rig.app->tools()->conflictCount() == 1; }, 20000));
    REQUIRE(still(rig));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("toolConflicts")->property("value").toString() == "1"; }));
    rig.shot("tools");

    openTool(rig, "toolHistory", "historyPage");
    REQUIRE(rig.all("run").size() >= 2);
    rig.shot("history");
    auto runs = rig.app->tools()->runs();
    int first = -1;
    for (int i = 0; i < runs.size(); ++i)
        if (runs[i].toMap()["changes"].toInt() > 0)
            first = i;
    REQUIRE(first >= 0);
    rig.tap(rig.all("run")[first]);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("runPage") && rig.find("runPage")->x() == 0; }));
    QTest::qWait(300);
    CHECK_FALSE(rig.all("change").isEmpty());
    rig.shot("history-one");
    for (auto* change : rig.all("change"))
        if (change->property("modelData").toMap()["kind"] == "journalArticle") {
            rig.tap(change);
            break;
        }
    CHECK(QTest::qWaitFor([&] { return rig.find("itemPage") != nullptr; }));
    QTest::qWait(500);
    rig.call("back");
    QTest::qWait(500);
    rig.call("back");
    QTest::qWait(500);
    rig.call("back");
    QTest::qWait(500);

    openTool(rig, "toolConflicts", "conflictsPage");
    REQUIRE(rig.all("conflict").size() == 1);
    rig.shot("conflicts");
    rig.tap(rig.all("conflict")[0]);
    rig.waitOpened();
    auto sides = rig.window->findChildren<QObject*>("side");
    REQUIRE(sides.size() == 2);
    CHECK(sides[0]->property("text").toString().contains("on the computer"));
    CHECK(sides[1]->property("text").toString().contains("on the phone"));
    rig.shot("conflict-both");
    rig.call("back");
    QTest::qWait(400);
    rig.touch("forgetConflicts");
    rig.accept();
    REQUIRE(QTest::qWaitFor([&] { return rig.app->tools()->conflictCount() == 0; }));
    CHECK(rig.all("conflict").isEmpty());
    CHECK(jstr(*rig.lib.item(id, note), "note").find("on the computer") != std::string::npos);
    rig.shot("conflicts-none");
}

TEST_CASE("tools: the room taken here and on the server; one out of reach is said")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    std::string gone;
    rig.addPaper("Its file elsewhere", 0, &gone);
    fs::remove(rig.lib.attachmentFile(rig.library, *rig.lib.item(rig.library, gone)));
    openTool(rig, "toolStorage", "storagePage");
    auto* tools = rig.app->tools();
    REQUIRE(QTest::qWaitFor([&] { return !tools->looking(); }, 10000));
    CHECK(tools->storage()["files"].toString() == "1 file");
    CHECK(tools->storage()["missing"].toString() == "1 file");
    CHECK(tools->storage()["disk"].toMap()["used"].toDouble() > 0);
    CHECK(rig.find("missingFiles")->isVisible());
    CHECK_FALSE(rig.find("serverFiles")->isVisible());
    CHECK(rig.find("serverState")->property("text").toString() == "Not signed in");
    {
        Served server("ada");
        rig.app->signIn(qs(server.url), "ada", "secret-word", true);
        REQUIRE(QTest::qWaitFor([&] { return rig.app->signedIn(); }, 10000));
        REQUIRE(still(rig));
        rig.lib.createNote(rig.lib.libraries().front().id, "<p>Not sent</p>");
        rig.touch("lookAgain");
        REQUIRE(QTest::qWaitFor([&] { return !tools->looking(); }, 10000));
        CHECK(tools->storage()["unsent"].toString() == "1 change");
        CHECK(tools->server()["files"].toString() == "1 file");
        CHECK(tools->server()["version"].toString().startsWith("ournotesd"));
        CHECK(tools->server()["libraries"].toList().size() == 1);
        CHECK(rig.find("serverFiles")->isVisible());
        rig.shot("storage");
        rig.app->controller().cancel();
        REQUIRE(still(rig));
    }
    tools->look();
    REQUIRE(QTest::qWaitFor([&] { return !tools->looking(); }, 20000));
    CHECK(rig.find("serverState")->property("text").toString() == "Could not be reached");
}

TEST_CASE("tools: the time read, by day and by paper")
{
    Rig rig(false);
    std::string a, b;
    rig.addPaper("On the Electrodynamics of Moving Bodies", 0, &a);
    rig.addPaper("A Dynamical Theory of the Electromagnetic Field", 0, &b);
    auto uid = rig.lib.library(rig.library)->uid;
    auto today = QDate::currentDate();
    auto read = [&](int daysAgo, int hour, int minutes, const std::string& pdf, const char* device) {
        ReadingSession s;
        s.start = today.addDays(-daysAgo).startOfDay().toSecsSinceEpoch() + hour * 3600;
        s.end = s.start + minutes * 60;
        s.library = uid;
        s.attachment = pdf;
        s.item = jstr(*rig.lib.item(rig.library, pdf), "parentItem");
        s.title = "Paper";
        recordReadingSession(rig.lib, rig.library, gui::readingDay(today.addDays(-daysAgo)), device, device, s);
    };
    read(0, 0, 25, a, "desk");
    read(1, 9, 90, a, "desk");
    read(1, 14, 30, b, "phone");
    read(3, 10, 45, b, "phone");
    read(20, 10, 60, a, "desk");
    // yesterday also in a's note, looked away from once, and in a note under no item
    auto inNote = [&](int minute, int minutes, const std::string& note, const std::string& item) {
        ReadingSession s;
        s.start = today.addDays(-1).startOfDay().toSecsSinceEpoch() + 11 * 3600 + minute * 60;
        s.end = s.start + minutes * 60;
        s.library = uid;
        s.attachment = note;
        s.item = item;
        s.title = "Note";
        s.note = true;
        recordReadingSession(rig.lib, rig.library, gui::readingDay(today.addDays(-1)), "desk", "desk", s);
    };
    auto ofA = jstr(*rig.lib.item(rig.library, a), "parentItem");
    auto child = jstr(rig.lib.createNote(rig.library, "<p>On the paper</p>", ofA), "key");
    auto alone = jstr(rig.lib.createNote(rig.library, "<p>Plan of the week</p>"), "key");
    inNote(0, 4, child, ofA);
    inNote(6, 6, child, ofA);
    inNote(20, 10, alone, alone);
    rig.begin();
    openTool(rig, "toolReading", "readingPage");
    auto all = rig.app->tools()->reading();
    CHECK(all["today"].toString() == gui::readingDuration(25 * 60));
    CHECK(all["week"].toString() == gui::readingDuration((25 + 140 + 45) * 60));
    CHECK(all["month"].toString() == gui::readingDuration((25 + 140 + 45 + 60) * 60));
    CHECK(all["most"].toInt() == 3 * 3600);
    REQUIRE(all["papers"].toList().size() == 3);
    CHECK(all["papers"].toList()[0].toMap()["title"].toString().startsWith("On the Electro"));
    REQUIRE(rig.all("day").size() == 14);
    CHECK(rig.all("readItem").size() == 1);
    rig.shot("reading");
    rig.tap(rig.all("day")[12]);
    CHECK(QTest::qWaitFor([&] { return rig.all("readItem").size() == 3; }));
    // what the day's time went to, the most first, a paper's notes with it
    auto day = rig.app->tools()->readingOn(today.addDays(-1).toString(Qt::ISODate));
    CHECK(day["text"].toString() == gui::readingDuration(140 * 60));
    auto items = day["items"].toList();
    REQUIRE(items.size() == 3);
    CHECK(items[0].toMap()["title"].toString().startsWith("On the Electro"));
    CHECK(items[0].toMap()["text"].toString() == gui::readingDuration(100 * 60));
    CHECK(items[0].toMap()["notes"].toString() == "10 min in notes");
    CHECK(items[0].toMap()["share"].toString() == "71%");
    CHECK(items[2].toMap()["title"].toString() == "Plan of the week");
    CHECK(items[2].toMap()["note"].toBool());
    CHECK(items[2].toMap()["notes"].toString().isEmpty());
    CHECK(items[0].toMap()["colour"] != items[1].toMap()["colour"]);
    auto hours = day["hours"].toList();
    REQUIRE(hours.size() == 24);
    CHECK(hours[8].toList().isEmpty());
    CHECK(hours[9].toList()[0].toMap()["part"].toDouble() == doctest::Approx(1));
    CHECK(hours[11].toList().size() == 2);
    CHECK(day["sessions"].toList().size() == 4);  // (the two in the paper's note are one)
    rig.shot("reading-yesterday");
    auto show = [&](double at) {
        auto* segments = rig.find("readingShown");
        QTest::qWait(60);
        rig.touch(segments->mapToScene(QPointF(segments->width() * at, segments->height() / 2)).toPoint());
    };
    show(0.75);
    CHECK(QTest::qWaitFor([&] { return rig.all("session").size() == 4; }));
    CHECK(rig.all("readItem").isEmpty());
    rig.shot("reading-sessions");
    show(0.25);
    CHECK(QTest::qWaitFor([&] { return rig.all("readItem").size() == 3; }));
    auto tapItem = [&](int i) {  // (below what is seen)
        auto* scroll = rig.find("readingPage")->findChild<QQuickItem*>("scroll");
        REQUIRE(scroll);
        scroll->setProperty("contentY", 500);
        QTest::qWait(60);
        rig.tap(rig.all("readItem")[i]);
    };
    tapItem(2);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("notePage") != nullptr; }));
    QTest::qWait(500);
    rig.call("back");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("notePage") == nullptr; }));
    QTest::qWait(500);
    tapItem(1);
    CHECK(QTest::qWaitFor([&] { return rig.find("readerPage") != nullptr; }));
    QTest::qWait(500);
}

TEST_CASE("notes: a long one's formulas further down are drawn once it is there, those one goes to first")
{
    Rig rig;
    std::string html = "<div data-schema-version=\"9\">";
    for (int i = 0; i < 150; ++i)
        html += "<p>Line " + std::to_string(i) + "</p><p><span class=\"math\">$x_{" + std::to_string(i) + "}=\\frac{a}{b}$</span></p>";
    auto key = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"note", html + "</div>"}}), "key");
    QMetaObject::invokeMethod(rig.window, "openNote", Q_ARG(QVariant, qs(key)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));
    auto* note = rig.find("notePage")->findChild<NoteEditing*>("noteEditing");
    auto* flick = rig.find("noteText")->parentItem()->parentItem();
    REQUIRE(QTest::qWaitFor([&] { return note->waiting() > 100; }));
    // (light: dark points where the formulas stand, at the left of every other line)
    auto rows = [&] {
        QCoreApplication::processEvents();
        const auto image = rig.window->grabWindow();
        int rows = 0;
        bool before = false;
        for (int y = 70; y < image.height() - 20; ++y) {
            bool ink = false;
            for (int x = 10; x < 160 && !ink; ++x)
                ink = qGray(image.pixel(x, y)) < 128;
            rows += ink && !before;
            before = ink;
        }
        return rows;
    };
    QTest::qWait(400);
    const int first = rows();
    CHECK(first > 15);
    // to its end at once, before all is drawn: that comes next
    flick->setProperty("contentY", flick->property("contentHeight").toReal() - flick->height());
    CHECK(QTest::qWaitFor([&] { return rows() >= first - 6; }, 1500));
    rig.shot("note-long-end");
    REQUIRE(QTest::qWaitFor([&] { return note->waiting() == 0; }));
    flick->setProperty("contentY", flick->property("contentHeight").toReal() / 2);
    CHECK(rows() >= first - 6);
    rig.shot("note-long-middle");
}

TEST_CASE("notes: Markdown pasted on the phone is what it stands for; other text is as it is")
{
    Rig rig;
    auto pasted = [&](const QString& text) {
        auto key = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"note", "<div data-schema-version=\"9\"><p>x</p></div>"}}), "key");
        QMetaObject::invokeMethod(rig.window, "openNote", Q_ARG(QVariant, qs(key)));
        REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));
        QTest::qWait(500);
        auto* note = rig.find("notePage")->findChild<NoteEditing*>("noteEditing");
        rig.touch("noteEdit");
        REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText")->hasActiveFocus(); }));
        rig.find("noteText")->setProperty("cursorPosition", 1);
        enter(rig);
        QGuiApplication::clipboard()->setText(text);
        note->paste();
        note->save();
        rig.touch("noteDone");
        QMetaObject::invokeMethod(rig.window, "back");
        REQUIRE(QTest::qWaitFor([&] { return rig.find("notePage") == nullptr; }));
        QTest::qWait(400);
        return noteOf(rig, key);
    };
    auto html = pasted("## Head\n\n- one **two**\n- $a_1 * b_1$\n\n| a | b |\n|---|---|\n| 1 | 2 |\n");
    CHECK(html == "<div data-schema-version=\"9\"><p>x</p><h2>Head</h2><ul><li>one <strong>two</strong></li><li><span class=\"math\">$a_1 * b_1$</span></li></ul>"
                  "<table><tr><th align=\"left\">a</th><th align=\"left\">b</th></tr><tr><td>1</td><td>2</td></tr></table></div>");
    html = pasted("a_b and 2 * 3 * 4, $x_1$");
    CHECK(html == "<div data-schema-version=\"9\"><p>x</p><p>a_b and 2 * 3 * 4, <span class=\"math\">$x_1$</span></p></div>");
}

TEST_CASE("notes: anything done to a note, in any order: what is saved opens as it was, and undone it is as at first")
{
    // (OURNOTES_NOTE_SEEDS: how many, from which on: "400 1"; the steps told with OURNOTES_NOTE_STEPS)
    const auto asked = qEnvironmentVariable("OURNOTES_NOTE_SEEDS", "12 1").split(' ');
    const int seeds = asked[0].toInt(), from = asked.value(1, "1").toInt();
    const bool tell = qEnvironmentVariableIsSet("OURNOTES_NOTE_STEPS");
    Rig rig;
    const std::string firsts[] = {
        "<div data-schema-version=\"9\"><p>one</p></div>",
        "<div data-schema-version=\"9\"><h1>Title</h1><p>Some <strong>words</strong> and <span class=\"math\">$a$</span></p><ul><li>x</li><li>y</li></ul><p>end</p></div>",
        "<div data-schema-version=\"9\"><p>Before</p><table><tr><th align=\"left\">a</th><th align=\"left\">b</th></tr><tr><td>1</td><td></td></tr></table><p>after</p><pre>x = 1\ny</pre></div>"};
    const QStringList words{"word", " ", "two words ", "# ", "## ", "- ", "1. ", "> ", "**bold** ", "`code` ", "$x^2$ ", "$$y$$", "a_b", "*", "$", "|", "&", "<b>", "https://a.org ", "x = ",
                            QString::fromUtf8("中文"), QString::fromUtf8("，"), QString::fromUtf8("公式"), QString::fromUtf8("（见下）")};
    const QStringList htmls{"<p>one</p><p><b>two</b> <i>x</i></p>", "<ul><li>a</li><li>b<ul><li>c</li></ul></li></ul>", "<h2>Head</h2><p>text</p>",
                            "<table><tr><th>h</th><th>i</th></tr><tr><td>1</td><td>$z$</td></tr></table>", "<blockquote><p>said</p></blockquote>", "<pre>a = 1\nb = 2</pre>"};
    const QStringList markdowns{"# T\n\n- a\n- b\n\ntext `c`", "| a | b |\n|---|---|\n| 1 | 2 |", "> quote\n\n1. x\n2. y"};
    auto created = [&](const std::string& html) { return jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"note", html}}), "key"); };
    QMetaObject::invokeMethod(rig.window, "openNote", Q_ARG(QVariant, qs(created(firsts[0]))));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));
    QTest::qWait(500);
    auto* text = rig.find("noteText");
    auto* note = rig.find("notePage")->findChild<NoteEditing*>("noteEditing");
    auto* doc = text->property("textDocument").value<QQuickTextDocument*>()->textDocument();
    QGuiApplication::styleHints()->setCursorFlashTime(0);
    // seen is what would be if all were drawn anew (the formulas further down come later)
    auto* text_ = text;  // (not the place looked at)
    auto seen = [&] {
        REQUIRE(QTest::qWaitFor([&] { return note->waiting() == 0; }));
        QCoreApplication::processEvents();
        const QRect text(0, 56, 420, 740);  // (not the buttons: they change slowly)
        const auto now = rig.window->grabWindow().copy(text);
        REQUIRE(QMetaObject::invokeMethod(text_, "updateWholeDocument"));
        QCoreApplication::processEvents();
        const auto anew = rig.window->grabWindow().copy(text);
        int others = 0;  // (the smoothing of a letter's edge can be another)
        for (int y = 0; y < now.height(); ++y)
            for (int x = 0; x < now.width(); ++x)
                others += std::abs(qGray(now.pixel(x, y)) - qGray(anew.pixel(x, y))) > 40;
        if (others > 8 && qEnvironmentVariableIsSet("OURNOTES_SHOTS")) {
            now.save(qEnvironmentVariable("OURNOTES_SHOTS") + "/note-now.png");
            anew.save(qEnvironmentVariable("OURNOTES_SHOTS") + "/note-anew.png");
        }
        return others <= 8;
    };
    for (int seed = from; seed < from + seeds; ++seed) {
        CAPTURE(seed);
        QRandomGenerator random(seed);
        auto pick = [&](int n) { return int(random.bounded(n)); };
        note->setProperty("active", false);
        note->setKey(qs(created(firsts[seed % 3])));
        note->setProperty("active", true);
        text->forceActiveFocus();
        QCoreApplication::processEvents();
        REQUIRE(text->hasActiveFocus());
        const auto start = ss(gui::documentToNoteHtml(doc));
        CHECK(start == firsts[seed % 3]);
        for (auto* frame : doc->rootFrame()->childFrames())
            if (auto* table = qobject_cast<QTextTable*>(frame))
                CHECK(table->format().border() == 1);
        auto place = [&] { return pick(doc->characterCount()); };
        QStringList steps;
        const int count = 25 + pick(50);
        for (int i = 0; i < count; ++i) {
            const int what = pick(31);
            steps << QString::number(what);
            if (tell)
                qInfo().noquote() << seed << i << what << "at" << text->property("cursorPosition").toInt() << gui::documentToNoteHtml(doc);
            switch (what) {
            case 0: case 1: case 2: case 3: commit(rig, words[pick(int(words.size()))]); break;
            case 4: compose(rig, "", "letters"); break;
            case 5: take(rig, "word"); give(rig, "word"); break;  // (whatever is there: a keyboard that is wrong about it)
            case 6: case 7: case 8: enter(rig); break;
            case 9: case 10: QTest::keyClick(rig.window, Qt::Key_Backspace); break;
            case 11: { QInputMethodEvent e; e.setCommitString({}, -1, 1); QCoreApplication::sendEvent(text, &e); break; }
            case 12: QTest::keyClick(rig.window, Qt::Key_Delete); break;
            case 13: case 14: text->setProperty("cursorPosition", place()); break;
            case 15: QMetaObject::invokeMethod(text, "select", Q_ARG(int, place()), Q_ARG(int, place())); break;
            case 16: note->toggle(QStringList{"bold", "italic", "underline", "strike"}[pick(4)]); break;
            case 17: note->setHeading(pick(4)); break;
            case 18: note->toggleList(1 + pick(2)); break;
            case 19: note->toggleQuote(); break;
            case 20: note->putFormula(pick(2) ? "x^2" : "\\frac{a}{b}", pick(3) == 0); break;
            case 21: note->setLink(pick(4) ? "https://example.org/" : ""); break;
            case 22: { auto* m = new QMimeData; m->setHtml(htmls[pick(int(htmls.size()))]); QGuiApplication::clipboard()->setMimeData(m); note->paste(); break; }
            case 23: { auto* m = new QMimeData; m->setText(markdowns[pick(int(markdowns.size()))]); QGuiApplication::clipboard()->setMimeData(m); note->paste(); break; }
            case 24: { const int n = 1 + pick(4); for (int k = 0; k < n; ++k) note->undo(); if (pick(2)) note->redo(); break; }
            case 25: note->save(); break;
            case 26: case 27: note->putFormulaAs(pick(2) ? "n" : "a &= b", true, pick(3)); break;
            case 28: note->numberFormulas(pick(3)); break;
            case 29: case 30:
                if (const auto formulas = note->formulas(); !formulas.isEmpty())
                    note->referToFormula(formulas[pick(int(formulas.size()))].toMap()["at"].toInt());
                break;
            }
            QCoreApplication::processEvents();
            {  // the numbers go down the note one by one
                std::string numbers, wanted;
                int n = 0;
                for (auto block = doc->begin(); block.isValid(); block = block.next())
                    for (auto it = block.begin(); !it.atEnd(); ++it) {
                        QString latex;
                        bool display = false;
                        if (auto f = it.fragment().charFormat(); f.isImageFormat() && gui::parseMathResourceName(f.toImageFormat().name(), &latex, &display) && gui::isDisplayedFormula(block))
                            for (int k = 0; k < it.fragment().length(); ++k)
                                if (const auto tag = readFormulaTag(ss(latex)); tag.counted)
                                    numbers += tag.number + " ", wanted += std::to_string(++n) + " ";
                    }
                INFO("steps: ", ss(steps.join(' ')));
                CHECK(numbers == wanted);
                const auto now = ss(gui::documentToNoteHtml(doc));
                CHECK(settleNoteFormulas(now, ss(doc->property("ournotes-note-link").toString())) == now);
            }
            CHECK(text->property("cursorPosition").toInt() < doc->characterCount());
            QStringList unseen;
            for (auto block = doc->begin(); block.isValid(); block = block.next())
                if (!block.layout()->lineCount())
                    unseen << block.text();
            CHECK(ss(unseen.join(" | ")) == "");
            if (what == 24 || i % 12 == 11) {
                INFO("steps: ", ss(steps.join(' ')));
                CHECK(seen());
            }
            if (i % 12 == 11 || i == count - 1) {
                INFO("steps: ", ss(steps.join(' ')));
                const auto saved = gui::documentToNoteHtml(doc);
                QTextDocument again;
                again.setDefaultStyleSheet(gui::noteStyleSheet());
                again.setProperty("ournotes-note-link", doc->property("ournotes-note-link"));
                again.setHtml(gui::noteHtmlForEditor(saved, rig.library, &again));
                gui::prepareNote(&again);
                const auto same = gui::documentToNoteHtml(&again);
                CHECK(ss(same) == ss(saved));
                if (same != saved)
                    break;
            }
        }
        INFO("steps: ", ss(steps.join(' ')));
        for (int i = 0; i < 2000 && note->canUndo(); ++i)
            note->undo();
        CHECK(ss(gui::documentToNoteHtml(doc)) == start);
    }
}

TEST_CASE("notes: pictures of those named in OURNOTES_NOTES, read and written in, light and dark, on a phone and a tablet")
{
    if (!qEnvironmentVariableIsSet("OURNOTES_SHOTS") || !qEnvironmentVariableIsSet("OURNOTES_NOTES"))
        return;
    for (auto& file : qEnvironmentVariable("OURNOTES_NOTES").split(':', Qt::SkipEmptyParts))
        for (int look : {1, 2, 3}) {  // light, dark, and light on a tablet
            QFile f(file);
            REQUIRE(f.open(QIODevice::ReadOnly));
            Rig rig(false);
            rig.config.set("/mobile/appearance", look == 3 ? 1 : look);
            auto key = jstr(rig.lib.createNote(rig.library, f.readAll().toStdString()), "key");
            rig.begin(look == 3 ? QSize(1100, 800) : QSize(402, 874));
            const auto name = QFileInfo(file).baseName() + (look == 1 ? "-light" : look == 2 ? "-dark" : "-tablet");
            rig.shot(ss(name + "-list").c_str());
            rig.call("openNote", key);
            REQUIRE(QTest::qWaitFor([&] { return rig.window->findChild<QQuickItem*>("noteText") && !rig.window->property("busy").toBool(); }));
            QTest::qWait(700);
            auto* flick = rig.find("noteText")->parentItem()->parentItem();
            for (int page = 0; page < 3; ++page) {
                rig.shot(ss(name + QString("-%1").arg(page)).c_str());
                const qreal most = flick->property("contentHeight").toReal() - flick->height(), at = flick->property("contentY").toReal();
                if (at >= most - 1)
                    break;
                flick->setProperty("contentY", std::min(most, at + flick->height() - 90));
                QTest::qWait(250);
            }
            flick->setProperty("contentY", -flick->property("topMargin").toReal());
            rig.touch("noteEdit");
            QTest::qWait(600);
            rig.shot(ss(name + "-edit").c_str());
        }
}

TEST_CASE("a long note: its contents to go to, words found in it, and the pen where one reads")
{
    Rig rig;
    std::string html = "<div data-schema-version=\"9\"><h1>Whole</h1>";
    for (int i = 1; i <= 8; ++i) {
        html += "<h2>Part " + std::to_string(i) + (i == 2 ? ": <span class=\"math\">$\\nabla_x \\log p(x)$</span>, and why" : "") + "</h2>";
        for (int k = 0; k < 6; ++k)
            html += "<p>Line " + std::to_string(k) + " of part " + std::to_string(i) + ", with some more words so that it is long enough for two lines.</p>";
    }
    html += "<blockquote><p>Said</p></blockquote><pre>a_line_of_code_that_is_much_longer_than_the_screen = is_wide(and_is_not_broken, but_moved)\nb = 1</pre><p>The needle</p></div>";
    auto key = jstr(rig.lib.createNote(rig.library, html), "key");
    rig.call("openNote", key);
    REQUIRE(QTest::qWaitFor([&] { return rig.window->findChild<QQuickItem*>("noteText") && !rig.window->property("busy").toBool(); }));
    auto* text = rig.find("noteText");
    auto* note = rig.find("notePage")->findChild<NoteEditing*>("noteEditing");
    auto* flick = text->parentItem()->parentItem();
    REQUIRE(QTest::qWaitFor([&] { return note->headings().size() == 9; }));
    auto seen = [&](qreal y) { return text->mapToScene(QPointF(0, y)).y(); };  // where a place of the text is on the screen

    rig.touch("noteContents");
    rig.waitOpened();
    CHECK(rig.all("noteHeadingRow").size() >= 9);
    rig.shot("note-contents");
    // a heading's formulas are drawn there, its words where the others' are
    {
        QList<QQuickItem*> drawn;
        for (auto* one : rig.all("headingFormulas"))
            if (one->isVisible())
                drawn << one;
        REQUIRE(drawn.size() == 1);
        CHECK(drawn[0]->property("text") == "Part 2: $\\nabla_x \\log p(x)$, and why");
        CHECK(drawn[0]->height() > 14);
        CHECK(drawn[0]->height() < 40);
        CHECK(note->headings()[2].toMap()["text"] == "Part 2: \\nabla_x \\log p(x), and why");
    }
    rig.tap(rig.all("noteHeadingRow")[5]);
    QTest::qWait(500);
    const qreal part = seen(note->headings()[5].toMap()["y"].toReal());
    CHECK(part > 40);
    CHECK(part < 140);

    // the pen: the note stays where it is, and one writes there
    const qreal at = flick->property("contentY").toReal();
    rig.touch("noteEdit");
    REQUIRE(QTest::qWaitFor([&] { return note->property("active").toBool(); }));
    QTest::qWait(300);
    CHECK(std::abs(flick->property("contentY").toReal() - at) < 60);
    const int cursor = text->property("cursorPosition").toInt();
    CHECK(cursor >= note->headings()[4].toMap()["at"].toInt());
    CHECK(cursor <= note->headings()[6].toMap()["at"].toInt());
    rig.touch("noteDone");
    QTest::qWait(300);

    // words in it
    rig.touch("noteMore");
    rig.waitOpened();
    rig.touch("noteFind");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteFindText") && rig.find("noteFindText")->hasActiveFocus(); }));
    QTest::qWait(300);
    rig.find("noteFindText")->setProperty("text", "needle");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteFound")->property("text") == "1 of 1"; }));
    CHECK(text->property("selectedText") == "needle");
    const qreal needle = seen(text->property("cursorRectangle").toRectF().y());
    CHECK(needle > 60);
    CHECK(needle < rig.window->height() - 40);
    rig.shot("note-find");
    rig.find("noteFindText")->setProperty("text", "of part");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteFound")->property("text").toString().endsWith("of 48"); }));
    const auto first = rig.find("noteFound")->property("text").toString();
    rig.touch("noteFindNext");
    CHECK(QTest::qWaitFor([&] { return rig.find("noteFound")->property("text") != first; }));
    rig.call("back");  // (ends the search, not the page)
    QTest::qWait(300);
    CHECK(rig.find("notePage"));
    CHECK(text->property("selectedText") == "");
    CHECK_FALSE(note->property("active").toBool());

    // the code's long line is moved, in its ground
    REQUIRE(note->wideTables().size() == 1);
    CHECK(note->wideTables()[0].toMap()["code"].toBool());
    flick->setProperty("contentY", flick->property("contentHeight").toReal() - flick->height());
    QTest::qWait(200);
    auto* wide = rig.find("wideTable");
    const QPoint from = wide->mapToScene(QPointF(260, wide->height() / 2)).toPoint();
    rig.shot("note-code");
    rig.drag(from, from + QPoint(-160, 1), 12, 150);
    CHECK(wide->property("along").toReal() > 90);
    rig.shot("note-code-moved");
}

TEST_CASE("a table wider than the screen is moved sideways by a finger, the text around it stays; its columns are not squeezed")
{
    Rig rig;
    const std::string formula = "<span class=\"math\">$\\hat{x}_0 = (x_t - \\sigma_t \\hat{\\epsilon}) / \\alpha_t$</span>";
    std::string html = "<div data-schema-version=\"9\"><p>\u6362\u7b97\u8868\uff1a\u4e0b\u9762\u51e0\u79cd\u7f51\u7edc\u8f93\u51fa\u53ef\u4ee5\u7ebf\u6027\u4e92\u6362\uff1a</p><table><tr><th>\u7f51\u7edc\u8f93\u51fa</th><th>by noise</th><th>by score</th><th>where</th></tr>";
    for (auto* name : {"\u566a\u58f0", "\u5e72\u51c0\u6570\u636e", "FM velocity", "v-prediction (Salimans and Ho)"})
        html += std::string("<tr><td>") + name + "</td><td>" + formula + "</td><td>" + formula + "</td><td><a href=\"https://example.org/\">9.5</a></td></tr>";
    html += "</table><p>After the table.</p><table><tr><td>a</td><td>b</td></tr></table></div>";
    auto key = jstr(rig.lib.createNote(rig.library, html), "key");
    const auto kept = noteOf(rig, key);
    rig.call("openNote", key);
    REQUIRE(QTest::qWaitFor([&] { return rig.window->findChild<QQuickItem*>("noteText") && !rig.window->property("busy").toBool(); }));
    auto* text = rig.find("noteText");
    auto* note = rig.find("notePage")->findChild<NoteEditing*>("noteEditing");
    REQUIRE(QTest::qWaitFor([&] { return note->wideTables().size() == 1; }));  // (the small one is not)
    auto* doc = text->property("textDocument").value<QQuickTextDocument*>()->textDocument();
    auto* table = qobject_cast<QTextTable*>(doc->rootFrame()->childFrames().value(0));
    REQUIRE(table);
    auto widthOf = [&](int row, int column) {
        auto b = table->cellAt(row, column).firstCursorPosition().block();
        doc->documentLayout()->blockBoundingRect(b);
        return b.layout()->lineAt(0).width();
    };
    CHECK(widthOf(1, 0) >= 100);
    CHECK(table->cellAt(3, 0).firstCursorPosition().block().layout()->lineCount() == 1);  // (it was a letter wide)
    QTest::qWait(400);
    rig.shot("table-wide");

    auto* wide = rig.find("wideTable");
    REQUIRE(wide);
    auto drag = [&](int by) {
        const QPoint at = wide->mapToScene(QPointF(200, wide->height() / 2)).toPoint();
        rig.drag(at, at + QPoint(by, 1), 12, 150);  // (held before it is let go: no swing)
        QTest::qWait(700);
    };
    const qreal x = text->x();
    drag(-150);
    const qreal along = wide->property("along").toReal();
    CHECK(along > 90);
    CHECK(text->x() == x);
    CHECK(text->mapToScene(QPointF()).x() == doctest::Approx(x));  // (what is around it has not moved)
    rig.shot("table-moved");
    for (int i = 0; i < 4; ++i)
        drag(-190);
    CHECK(wide->property("along").toReal() == doctest::Approx(wide->property("most").toReal()));  // (its end, and no further)
    rig.shot("table-end");
    drag(150);
    CHECK(wide->property("along").toReal() < wide->property("most").toReal() - 60);
    CHECK(rig.find("notePage") != nullptr);  // (to the right: the table, not the page)
    for (int i = 0; i < 6; ++i)
        drag(150);
    CHECK(wide->property("along").toReal() == 0);
    // from its start, to the right: the page goes back, as anywhere
    const QPoint start = wide->mapToScene(QPointF(120, wide->height() / 2)).toPoint();
    rig.drag(start, start + QPoint(270, 1), 12, 150);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("notePage") == nullptr; }));
    CHECK(noteOf(rig, key) == kept);
    QTest::qWait(400);

    // written in: the cell that is touched, where the table was moved to
    rig.call("openNote", key);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("wideTable") && !rig.window->property("busy").toBool(); }));
    QTest::qWait(500);
    text = rig.find("noteText");
    note = rig.find("notePage")->findChild<NoteEditing*>("noteEditing");
    wide = rig.find("wideTable");
    doc = text->property("textDocument").value<QQuickTextDocument*>()->textDocument();
    table = qobject_cast<QTextTable*>(doc->rootFrame()->childFrames().value(0));
    for (int i = 0; i < 4; ++i)
        drag(-190);
    REQUIRE(wide->property("along").toReal() > 100);
    const int cell = table->cellAt(2, 3).firstCursorPosition().position();
    const auto place = text->property("x").toReal() + doc->documentLayout()->frameBoundingRect(table).right() - 30 - wide->property("along").toReal();
    const QPoint at = wide->mapToScene(QPointF(place, doc->documentLayout()->blockBoundingRect(doc->findBlock(cell)).center().y() -
                                                          note->wideTables()[0].toMap()["y"].toReal())).toPoint();
    rig.touch(at);
    QTest::qWait(60);
    rig.touch(at);
    REQUIRE(QTest::qWaitFor([&] { return note->property("active").toBool() && text->hasActiveFocus(); }));
    const int now = text->property("cursorPosition").toInt();
    CHECK(now >= cell);
    CHECK(now <= table->cellAt(2, 3).lastPosition());
    QTest::qWait(300);
    const qreal caret = text->mapToScene(text->property("cursorRectangle").toRectF().topLeft()).x();
    CHECK(caret > 0);  // (in sight)
    CHECK(caret < rig.window->width());
    rig.shot("table-written");
    commit(rig, "!");
    note->save();
    CHECK(noteOf(rig, key).find("width") == std::string::npos);
    CHECK(noteOf(rig, key) != kept);
}

TEST_CASE("a note's lines are as high with Chinese in them as without")
{
    Rig rig;
    auto key = jstr(rig.lib.createNote(rig.library, "<p>12/26</p><p>Danfei PodCast</p><p>12/27</p><p>Plan: \u590d\u4e60\u4e0bDreamZero, EgoWAM</p>"
                                                    "<p>12/28</p><p>\u770b\u770bHULK, BRACE</p><p><strong>Bold</strong> <em>slanted</em></p>"), "key");
    rig.call("openNote", key);
    REQUIRE(QTest::qWaitFor([&] { return rig.window->findChild<QQuickItem*>("noteText") && !rig.window->property("busy").toBool(); }));
    auto* text = rig.window->findChild<QQuickItem*>("noteText");
    auto* doc = text->property("textDocument").value<QQuickTextDocument*>()->textDocument();
    auto check = [&] {
        QSet<qreal> heights, ascents;
        for (auto b = doc->begin(); b.isValid(); b = b.next()) {
            doc->documentLayout()->blockBoundingRect(b);
            for (int i = 0; i < b.layout()->lineCount(); ++i) {
                heights << b.layout()->lineAt(i).height();
                ascents << b.layout()->lineAt(i).ascent();
            }
        }
        CHECK(doc->blockCount() >= 7);
        CHECK(heights.size() == 1);
        CHECK(ascents.size() == 1);
    };
    check();
    CHECK(text->property("font").value<QFont>().pixelSize() == 16);
    rig.shot("note-lines");
    // written in, too
    QMetaObject::invokeMethod(rig.find("notePage"), "edit", Q_ARG(QVariant, doc->characterCount() - 1));
    REQUIRE(QTest::qWaitFor([&] { return text->hasActiveFocus(); }));
    enter(rig);
    commit(rig, "ACP");
    enter(rig);
    commit(rig, QString::fromUtf8("\u8fd8\u6709"));
    CHECK(doc->blockCount() == 9);
    check();
    QTest::qWait(300);
}

TEST_CASE("the time a note is read or written is counted, as its paper's where it is under one")
{
    Rig rig;
    std::string pdf;
    auto paper = rig.addPaper("Read here", 1, &pdf);
    auto child = jstr(rig.lib.createNote(rig.library, "<p>On the paper</p>", paper), "key");
    int64_t time = QDateTime::currentMSecsSinceEpoch();
    rig.app->reading().clock = [&] { return time; };
    rig.call("openNote", child);
    REQUIRE(QTest::qWaitFor([&] { return rig.app->reading().reading(); }));
    CHECK(rig.app->reading().session()->note);
    CHECK(rig.app->reading().session()->item == paper);
    CHECK(rig.app->reading().session()->title == "On the paper");
    for (int i = 0; i < 7; ++i) {
        time += 10 * 1000;
        rig.app->reading().check();
    }
    QTest::qWait(500);
    rig.call("back");
    REQUIRE(QTest::qWaitFor([&] { return !rig.app->reading().reading(); }));
    // a new one, once there is something in it
    rig.call("newNote", std::string());
    QTest::qWait(600);
    CHECK_FALSE(rig.app->reading().reading());
    commit(rig, "Plan");
    REQUIRE(QTest::qWaitFor([&] { return rig.app->reading().reading(); }, 8000));
    time += 40 * 1000;
    rig.call("back");
    QTest::qWait(500);
    rig.call("back");
    REQUIRE(QTest::qWaitFor([&] { return !rig.app->reading().reading(); }));
    auto log = readingSessions(rig.lib, rig.library, "20000101", "29990101");
    REQUIRE(log.size() == 2);
    CHECK(log[0].attachment == child);
    CHECK(log[0].seconds() == 70);
    CHECK(log[1].note);
    CHECK(log[1].item == log[1].attachment);
    // the one under no item can be gone on with; the paper's is read with its paper
    REQUIRE(rig.app->recent().size() == 1);
    auto plan = rig.app->recent()[0].toMap();
    CHECK(plan["key"] == qs(log[1].attachment));
    CHECK(plan["title"] == "Plan");
    CHECK(plan["note"].toBool());
}

TEST_CASE("a note stays at what is read as the screen is turned")
{
    Rig rig;
    std::string html = "<h1>Robots</h1>";
    for (int i = 1; i <= 60; ++i)
        html += "<p>Line " + std::to_string(i) + " of what is known of them, and of what is not, which is a good deal more than one had thought.</p>";
    auto key = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"note", html}}), "key");
    rig.call("openNote", key);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));
    QTest::qWait(500);
    auto* text = rig.find("noteText");
    QQuickItem* flick = text;
    while (flick && !flick->property("contentY").isValid())
        flick = flick->parentItem();
    REQUIRE(flick);
    auto* note = rig.find("notePage")->findChild<NoteEditing*>("noteEditing");
    REQUIRE(note);
    // where a line is on the screen
    auto where = [&](const char* words) {
        auto found = note->find(words);
        REQUIRE(found.size() == 1);
        return text->mapToScene({0, found[0].toMap()["y"].toReal()}).y();
    };
    auto bar = [&] { return flick->property("topMargin").toDouble(); };
    flick->setProperty("contentY", flick->property("contentY").toDouble() + where("Line 33 ") - bar() - 8);
    QTest::qWait(60);
    REQUIRE(std::abs(where("Line 33 ") - bar() - 8) < 2);
    for (QSize size : {QSize(860, 420), QSize(420, 860), QSize(1024, 768), QSize(768, 1024), QSize(420, 860)}) {
        CAPTURE(size.width());
        rig.window->resize(size);
        QTest::qWait(150);
        CHECK(std::abs(where("Line 33 ") - bar() - 8) < 6);
    }
}

TEST_CASE("Continue Reading: a note under no item is in it, and opened where it was left")
{
    Rig rig;
    std::string pdf;
    auto paper = rig.addPaper("A paper", 5, &pdf);
    auto child = jstr(rig.lib.createNote(rig.library, "<p>On the paper</p>", paper), "key");
    std::string html = "<h1>Robots</h1>";
    for (int i = 1; i <= 60; ++i)
        html += "<p>Line " + std::to_string(i) + " of what is known of them, and of what is not, which is a good deal more.</p>";
    auto own = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"note", html}}), "key");
    auto empty = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"note", "<p></p>"}}), "key");
    auto opened = [&] {
        REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));
        QTest::qWait(500);
        QQuickItem* flick = rig.find("noteText");
        while (flick && !flick->property("contentY").isValid())
            flick = flick->parentItem();
        REQUIRE(flick);
        return flick;
    };
    auto leave = [&] {
        rig.call("back");
        REQUIRE(QTest::qWaitFor([&] { return rig.find("notePage") == nullptr; }));
    };
    rig.openPdf(pdf);
    rig.call("back");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("readerPage") == nullptr; }));
    for (auto& key : {child, empty}) {
        rig.call("openNote", key);
        opened();
        leave();
    }
    REQUIRE(rig.app->recent().size() == 1);
    rig.call("openNote", own);
    auto* flick = opened();
    const double top = flick->property("contentY").toDouble();
    flick->setProperty("contentY", top + 900);
    leave();
    auto recent = rig.app->recent();
    REQUIRE(recent.size() == 2);
    auto note = recent[0].toMap();
    CHECK(note["key"] == qs(own));
    CHECK(note["title"] == "Robots");
    CHECK(note["words"].toString().startsWith("Line 1 of what"));
    CHECK(note["progress"].toReal() == -1);
    CHECK(recent[1].toMap()["key"] == qs(pdf));
    QTest::qWait(400);
    rig.shot("recent-note");
    REQUIRE(rig.all("recentNote").size() == 1);
    CHECK(rig.all("recentPdf").size() == 1);
    rig.tap(rig.all("recentNote").first());
    flick = opened();
    CHECK(std::abs(flick->property("contentY").toDouble() - (top + 900)) < 40);  // (its line from its top)
    leave();
    // put under an item, it is that one's
    rig.lib.moveToParent(rig.library, {own}, paper);
    CHECK(QTest::qWaitFor([&] { return rig.app->recent().size() == 1; }));
}

TEST_CASE("tools: items there twice are made one, the one that is chosen")
{
    Rig rig(false);
    auto make = [&](const char* added, const char* doi) {
        return jstr(rig.lib.createItem(rig.library, Json{{"itemType", "journalArticle"}, {"title", "On the Electrodynamics of Moving Bodies"},
            {"date", "1905"}, {"DOI", doi}, {"dateAdded", added},
            {"creators", Json::array({Json{{"creatorType", "author"}, {"firstName", "Albert"}, {"lastName", "Einstein"}}})}}), "key");
    };
    auto older = make("2024-01-01T10:00:00Z", ""), newer = make("2025-01-01T10:00:00Z", "10.1002/andp.19053221004");
    rig.lib.createNote(rig.library, "<p>Of the older</p>", older);
    rig.addPaper("Another");
    rig.begin();
    openTool(rig, "toolDuplicates", "duplicatesPage");
    REQUIRE(rig.all("group").size() == 1);
    auto rows = rig.all("duplicate");
    REQUIRE(rows.size() == 2);
    CHECK(rows[0]->property("kept").toBool());
    CHECK(rows[0]->property("modelData").toMap()["key"].toString() == qs(older));
    rig.tap(rows[1]);
    CHECK(rows[1]->property("kept").toBool());
    CHECK_FALSE(rows[0]->property("kept").toBool());
    rig.shot("duplicates");
    rig.touch("merge");
    rig.waitOpened();
    rig.shot("duplicates-ask");
    rig.accept();
    REQUIRE(QTest::qWaitFor([&] { return rig.all("group").isEmpty(); }));
    CHECK(rig.lib.children(rig.library, newer).size() == 1);
    CHECK((jbool(*rig.lib.item(rig.library, older), "deleted") || jint(*rig.lib.item(rig.library, older), "deleted")));
    QTest::qWait(300);
    rig.shot("duplicates-none");
}

TEST_CASE("tools: their pages in the dark and on a tablet")
{
    if (!qEnvironmentVariableIsSet("OURNOTES_SHOTS"))
        return;
    for (bool tablet : {false, true}) {
        Rig rig(false);
        auto uid = rig.lib.library(rig.library)->uid;
        for (int i = 0; i < 2; ++i) {
            std::string pdf;
            auto item = rig.addPaper("On the Relative Motion of the Earth and the Luminiferous Ether", 0, &pdf);
            for (int day : {0, 1, 2, 5, 6, 9}) {
                ReadingSession s;
                s.start = QDate::currentDate().addDays(-day).startOfDay().toSecsSinceEpoch() + i * 2000;
                s.end = s.start + 900 + 400 * day;
                s.library = uid, s.attachment = pdf, s.item = item, s.title = "Paper";
                recordReadingSession(rig.lib, rig.library, gui::readingDay(QDate::currentDate().addDays(-day)), "d", "phone", s);
            }
        }
        rig.config.set("/mobile/appearance", tablet ? 1 : 2);
        rig.begin(tablet ? QSize(1200, 800) : QSize(420, 860));
        const std::string kind = tablet ? "tablet-" : "dark-";
        rig.call("openTools");
        QTest::qWait(500);
        rig.shot((kind + "tools").c_str());
        for (auto [row, page] : {std::pair{"toolStorage", "storagePage"}, {"toolReading", "readingPage"}, {"toolDuplicates", "duplicatesPage"}}) {
            openTool(rig, row, page);
            QTest::qWait(400);
            rig.shot((kind + page).c_str());
            rig.call("back");
            QTest::qWait(500);
        }
        if (!tablet) {
            rig.call("back");
            QTest::qWait(500);
            rig.touch("menuButton");
            rig.waitOpened();
            rig.shot("dark-drawer");
        }
    }
}

int main(int argc, char** argv)
{
    qputenv("QT_IM_MODULE", "compose");  // (none of the desktop's)
    QQuickStyle::setStyle("Material");
    QApplication app(argc, argv);
    TempDir files;
    unpackResources(files.path);
    static QtMessageHandler before = qInstallMessageHandler([](QtMsgType type, const QMessageLogContext& c, const QString& m) {
        if (type != QtDebugMsg && type != QtInfoMsg && (m.contains("qrc:") || m.contains(".qml"))
            && !m.contains("Material/SplitView.qml"))  // (Qt's own, as it goes)
            complaints << m;
        before(type, c, m);
    });
    doctest::Context context(argc, argv);
    return context.run();
}

#include "test_mobile.moc"

TEST_CASE("a link into the library, from another app or a note: the item, the note, the place in the PDF")
{
    Rig rig(false);
    std::string pdf, pdf2;
    auto paper = rig.addPaper("The paper", 12, &pdf);
    auto noPdf = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "book"}, {"title", "A book"}}), "key");
    auto note = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"note", "<p>A note</p>"}, {"parentItem", paper}}), "key");
    auto mark = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "annotation"}, {"parentItem", pdf}, {"annotationType", "highlight"},
        {"annotationText", "Page 10"}, {"annotationPageLabel", "10"}, {"annotationColor", "#ffd400"}, {"annotationSortIndex", "00009|000000|00072"},
        {"annotationPosition", Json{{"pageIndex", 9}, {"rects", Json::array({Json::array({72, 700, 200, 720})})}}.dump()}}), "key");
    auto group = rig.lib.createLibrary("Group", "group");
    auto theirs = jstr(rig.lib.createItem(group, Json{{"itemType", "book"}, {"title", "Theirs"}}), "key");
    auto link = [&](int64_t library, const std::string& key, int page = 0) { return referenceTo(rig.lib, library, key, page).url; };
    auto& inbox = LinkInbox::get();
    inbox.watch();
    auto open = [](const std::string& url) { QDesktopServices::openUrl(QUrl(qs(url))); };  // (as the system hands them over)
    auto depth = [&] { return rig.window->findChild<QObject*>("stack")->property("depth").toInt(); };
    auto page = [&] { return rig.window->findChild<QObject*>("stack")->property("currentItem").value<QQuickItem*>(); };
    auto comes = [&](const char* name, const std::string& key) {
        INFO(name);
        CHECK(QTest::qWaitFor([&] { return page()->objectName() == name && page()->property("key").toString() == qs(key); }));
        QTest::qWait(450);  // (it slides in)
    };
    auto at = [&](int n) {
        INFO(n);
        CHECK(QTest::qWaitFor([&] { return rig.view()->property("placed").toBool() && rig.view()->property("page").toInt() == n; }));
    };

    // the app is started with one
    open(link(rig.library, pdf, 5));
    rig.begin();
    comes("readerPage", pdf);
    at(4);
    CHECK(depth() == 2);
    CHECK(inbox.take().isEmpty());  // (once)
    // the PDF is open: to the other page, and to an annotation
    open(link(rig.library, pdf, 9));
    at(8);
    auto* reader = rig.view()->findChild<Reader*>("reader");
    CHECK(reader->selectedKey().isEmpty());
    open(link(rig.library, mark));
    CHECK(QTest::qWaitFor([&] { return reader->selectedKey() == qs(mark); }));
    at(9);
    CHECK(depth() == 2);
    // a place on a page is seen, not under the bar
    ItemLink place{rig.lib.library(rig.library)->uid, pdf, 3, std::array<double, 4>{72, 300, 200, 320}, {}};
    open(itemLinkUrl(place));
    at(2);
    auto y = rig.at(72, reader->pageTop(2) + 300).y();
    CHECK(y > rig.view()->property("topEdge").toInt());
    CHECK(y < rig.window->height() / 2);
    // a note, an item; one that is open over the page is closed
    rig.touch("readerMenu");
    rig.waitOpened();
    open(link(rig.library, note));
    comes("notePage", note);
    CHECK(QTest::qWaitFor([&] { return rig.popup() == nullptr; }));
    CHECK(depth() == 3);
    QMetaObject::invokeMethod(rig.window, "openAddress", Q_ARG(QVariant, qs(link(rig.library, noPdf))));  // (a touch on one in a note)
    comes("itemPage", noPdf);
    // in another library
    open(link(group, theirs));
    comes("itemPage", theirs);
    CHECK(rig.app->libraryId() == group);
    // to nothing, and none at all
    const int before = depth();
    for (std::string bad : {"ournotes://item/" + rig.lib.library(rig.library)->uid + "/NOSUCHKY", std::string("ournotes://item/"), std::string("ournotes:x")}) {
        rig.find<QObject>("toast")->setProperty("text", "");
        open(bad);
        CHECK(rig.find<QObject>("toast")->property("text").toString().contains("not in your library"));
        CHECK(depth() == before);
    }
    QDesktopServices::unsetUrlHandler("ournotes");
}

TEST_CASE("a link to what the server has and the phone has not yet: it comes with a sync")
{
    Served server("ada");
    Rig rig;
    LinkInbox::get().watch();
    rig.app->signIn(qs(server.url), "ada", "secret-word", true);
    REQUIRE(QTest::qWaitFor([&] { return rig.app->signedIn(); }, 10000));
    REQUIRE(still(rig));
    auto uid = rig.lib.libraries().front().uid;
    auto page = [&] { return rig.window->findChild<QObject*>("stack")->property("currentItem").value<QQuickItem*>(); };
    auto key = server.add("ada", "Added in a chat");
    QDesktopServices::openUrl(QUrl(qs(itemLinkUrl({uid, key, 0, std::nullopt, {}}))));
    CHECK(QTest::qWaitFor([&] { return page()->objectName() == "itemPage" && page()->property("key").toString() == qs(key); }, 20000));
    REQUIRE(still(rig));
    // what is not there either: said when the sync is done
    QDesktopServices::openUrl(QUrl(qs(itemLinkUrl({uid, "NOSUCHKY", 0, std::nullopt, {}}))));
    CHECK(QTest::qWaitFor([&] { return rig.find<QObject>("toast")->property("text").toString().contains("not in your library"); }, 20000));
    CHECK(rig.window->property("awaited").toString().isEmpty());
    CHECK(page()->property("key").toString() == qs(key));
    REQUIRE(still(rig));
    QDesktopServices::unsetUrlHandler("ournotes");
}

TEST_CASE("words in the text of a PDF are found, and the line leads to them; the index is made again")
{
    Rig rig(false);
    std::string pdf;
    auto key = rig.addPaper("Bees", 1, &pdf);
    writeTextPdf(rig.lib.attachmentFile(rig.library, *rig.lib.item(rig.library, pdf)),
                 {{{72, 80, "The first page is about hives."}}, {{72, 80, "Nothing here."}}, {{72, 80, "On this one a drone waits for the summer to end."}}});
    rig.lib.updateItem(rig.library, pdf, [](Json& d) { d.erase("md5"); });
    rig.begin();
    QTest::qWait(100);
    CHECK(rig.app->property("indexStatus").toString() == "0 files can be searched");
    rig.app->setQuery("drone");
    QTest::qWait(250);
    CHECK(rig.app->items()->rowCount() == 0);

    QMetaObject::invokeMethod(rig.window, "openTools");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("toolIndex") != nullptr; }));
    QTest::qWait(500);
    rig.shot("tools-index");
    rig.touch("toolIndex");
    REQUIRE(QTest::qWaitFor([&] { return rig.app->property("indexStatus").toString() == "1 file can be searched"; }, 10000));
    QMetaObject::invokeMethod(rig.window, "back");
    REQUIRE(QTest::qWaitFor([&] { return rig.app->items()->rowCount() == 1; }));  // (the search is made again by itself)
    CHECK(rig.app->items()->index(0, 0).data(ItemsModel::FoundRole).toString().startsWith("On page 3: "));
    CHECK(rig.app->items()->index(0, 0).data(ItemsModel::FoundRole).toString().contains("a <b>drone</b> waits"));
    QTest::qWait(500);
    rig.shot("found-words");
    rig.touch("foundLine");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("readerPage") != nullptr; }));
    auto* reader = rig.find("readerPage")->findChild<Reader*>("reader");
    REQUIRE(QTest::qWaitFor([&] { return !reader->property("foundPlace").toRectF().isEmpty(); }));
    CHECK(reader->pageAt(reader->property("foundPlace").toRectF().center().y()) == 2);
    CHECK(rig.find("findText")->property("text").toString() == "drone");
    QTest::qWait(400);
    rig.shot("found-pdf-there");
}

TEST_CASE("reader: how bright the paper is, of dark pages and of light ones, for every PDF and kept")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Bees", 1, &pdf);  // (one page: Qt's software renderer, of tests only, now and then draws another over it)
    rig.openPdf(pdf);
    auto* reader = rig.view()->findChild<Reader*>("reader");
    REQUIRE(reader);
    auto paper = [&] {  // beside the words, at the page's edge
        QTest::qWait(250);
        auto shot = rig.window->grabWindow();
        return qGray(shot.pixel(QPoint(8, 400) * shot.devicePixelRatio()));
    };
    reader->setDark(false);
    CHECK(rig.app->property("lightBrightness").toInt() == 100);
    CHECK(rig.app->property("darkBrightness").toInt() == 45);  // (to begin with)
    CHECK(paper() == 255);
    rig.touch("readerMenu");
    rig.waitOpened();
    auto* slider = rig.find("brightness");
    REQUIRE(slider);
    auto at = [&](double part) {
        double left = 44 + 12, wide = slider->width() - 44 - 46 - 24;
        return slider->mapToScene(QPointF(left + wide * part, slider->height() / 2)).toPoint();
    };
    rig.drag(at(1), at(0), 12);
    CHECK(rig.app->property("lightBrightness").toInt() <= 3);
    rig.shot("brightness-light");
    CHECK(rig.popup());  // (the menu stays)
    CHECK(Config(rig.config.path()).get("/reader/pageTone/light", 0).get<int>() >= 97);
    QMetaObject::invokeMethod(rig.popup(), "close");
    QTest::qWait(300);
    CHECK(std::abs(paper() - 130) < 6);
    reader->setDark(true);
    CHECK(std::abs(paper() - 58) < 3);
    rig.touch("readerMenu");
    rig.waitOpened();
    slider = rig.find("brightness");
    rig.shot("brightness-dark");
    rig.drag(at(0.45), at(1), 12);
    CHECK(rig.app->property("darkBrightness").toInt() >= 97);
    QMetaObject::invokeMethod(rig.popup(), "close");
    QTest::qWait(300);
    CHECK(std::abs(paper() - 126) < 6);
    CHECK(rig.app->property("lightBrightness").toInt() <= 3);  // (each its own)
    // HUD is dark: its pages are as bright as the dark theme's
    rig.app->setAppearance(3);
    QTest::qWait(200);
    CHECK(gui::darkPdfPages());
    CHECK(rig.app->property("darkBrightness").toInt() >= 97);
    CHECK(std::abs(paper() - 126) < 6);
    rig.app->setAppearance(0);
    // and in the settings, both; a drag there is not a swipe back
    rig.call("openSettings");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("darkBrightness") != nullptr; }));
    QTest::qWait(500);
    slider = rig.find("lightBrightness");
    auto* flick = slider->parentItem();
    while (flick && !flick->inherits("QQuickFlickable"))
        flick = flick->parentItem();
    REQUIRE(flick);
    flick->setProperty("contentY", flick->property("contentY").toReal() + 260);
    QTest::qWait(200);
    rig.shot("brightness-settings");
    rig.drag(at(0), at(1), 12);
    CHECK(rig.app->property("lightBrightness").toInt() >= 97);
    CHECK(rig.find("settingsPage"));
}

TEST_CASE("reader: while the brightness changes, a picture's white is the paper, and its photo stays")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Pictures", 0, &pdf);
    writePicturesPdf(rig.lib.attachmentFile(rig.library, *rig.lib.item(rig.library, pdf)));
    rig.openPdf(pdf);
    rig.reader->setDark(true);
    auto shownAt = [&](double x, double y) {
        auto shot = rig.window->grabWindow();
        return shot.pixelColor(rig.at(x, y) * shot.devicePixelRatio());
    };
    auto paperNow = [&] { return gui::pageToneColor(true, gui::pageTone(true)).red(); };
    REQUIRE(QTest::qWaitFor([&] { return std::abs(shownAt(180, 200).red() - paperNow()) <= 1; }, 5000));
    QTest::qWait(400);
    const auto photo = shownAt(300, 200), own = shownAt(200, 480);
    rig.shot("pictures");
    for (int brightness : {95, 10}) {
        CAPTURE(brightness);
        rig.app->setProperty("darkBrightness", brightness);
        for (bool drawnAnew : {false, true}) {
            CAPTURE(drawnAnew);
            if (drawnAnew)
                QTest::qWait(900);
            CHECK(std::abs(shownAt(30, 200).red() - paperNow()) <= 2);
            CHECK(std::abs(shownAt(180, 200).red() - paperNow()) <= 2);  // (the drawing's white: no block)
            CHECK(ss(shownAt(300, 200).name()) == ss(photo.name()));
            CHECK(ss(shownAt(200, 480).name()) == ss(own.name()));
        }
    }
}

TEST_CASE("the collections are closed until one is opened, by a button apart from its name; and when an item was added")
{
    Rig rig(false);
    auto collection = [&](const char* name, const std::string& parent = {}) {
        return jstr(rig.lib.createCollection(rig.library, name, parent), "key");
    };
    collection("Misc-Tool"), collection("R1"), collection("R2");
    auto robotics = collection("Robotics");
    collection("Agent", robotics);
    auto dataset = collection("DataSet", robotics);
    auto hoi = collection("HOI/Human-Object", dataset);
    collection("Manipulation", dataset), collection("DexHand", robotics);
    auto paper = rig.addPaper("SuperMimic: Scaling Humanoid Whole-Body Control with One Differentiable World Model", 1);
    rig.lib.updateItem(rig.library, paper, [](Json& d) { d["publicationTitle"] = "Proceedings of a Conference with a Long Name"; });
    rig.lib.createItem(rig.library, Json{{"itemType", "book"}, {"title", "A Book without a File"}, {"date", "2019"}, {"publisher", "Press"}});
    rig.lib.addToCollection(rig.library, hoi, {paper});
    rig.begin({402, 874});
    QTest::qWait(300);
    rig.shot("added");
    auto added = rig.all("added");
    REQUIRE(added.size() == 2);
    for (auto* a : added) {  // whole, to the minute, and inside the window
        CHECK(QRegularExpression("^\\d{4}-\\d\\d-\\d\\d \\d\\d:\\d\\d$").match(a->property("text").toString()).hasMatch());
        CHECK(a->width() >= a->implicitWidth() - 0.5);
        CHECK(a->mapToScene(QPointF(a->width(), 0)).x() <= 402 - 14);
    }

    auto names = [&] {
        QStringList out;
        auto entries = rig.all("collectionEntry");
        std::sort(entries.begin(), entries.end(), [](auto* a, auto* b) { return a->mapToScene({}).y() < b->mapToScene({}).y(); });
        for (auto* e : entries)
            if (e->isVisible())
                out << e->property("text").toString();
        return out;
    };
    auto opener = [&](const QString& of) -> QQuickItem* {
        for (auto* e : rig.all("collectionEntry"))
            if (e->isVisible() && e->property("text") == of)
                for (auto* s : e->parentItem()->childItems())
                    if (s->objectName() == "opener" && s->isVisible())
                        return s;
        return nullptr;
    };
    rig.touch("menuButton");
    rig.waitOpened();
    CHECK(names() == QStringList{"Misc-Tool", "R1", "R2", "Robotics"});
    CHECK(!opener("R1"));  // (nothing in it)
    REQUIRE(opener("Robotics"));
    CHECK(opener("Robotics")->width() >= 48);
    rig.shot("tree-closed");
    rig.tap(opener("Robotics"));
    QTest::qWait(400);
    CHECK(names() == QStringList{"Misc-Tool", "R1", "R2", "Robotics", "Agent", "DataSet", "DexHand"});
    CHECK(rig.popup());  // the panel stays, and what is listed
    CHECK(rig.app->collection().isEmpty());
    rig.tap(opener("DataSet"));
    QTest::qWait(400);
    CHECK(names().contains("HOI/Human-Object"));
    rig.shot("tree-open");
    // the name: that collection is listed
    for (auto* e : rig.all("collectionEntry"))
        if (e->property("text") == "HOI/Human-Object")
            rig.tap(e);
    REQUIRE(QTest::qWaitFor([&] { return rig.app->collection() == qs(hoi) && !rig.popup(); }));
    CHECK(rig.config.get("/mobile/openCollections", 0).size() == 2);  // (kept)
    rig.touch("menuButton");
    rig.waitOpened();
    CHECK(names().contains("HOI/Human-Object"));
    // closed over the one looked at: it goes with what is above it, which says so
    rig.tap(opener("Robotics"));
    QTest::qWait(400);
    CHECK(names() == QStringList{"Misc-Tool", "R1", "R2", "Robotics"});
    CHECK(rig.app->collection() == qs(hoi));
    rig.shot("tree-over");
    // opened again, what was open in it is
    rig.tap(opener("Robotics"));
    QTest::qWait(400);
    CHECK(names().contains("HOI/Human-Object"));
}

TEST_CASE("a web page is opened in the browser by a touch, its details by the button at the end")
{
    Rig rig(false);
    auto page = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "webpage"}, {"title", "Newton Papers"}, {"url", "https://example.org/newton"}}), "key");
    auto blank = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "webpage"}, {"title", "No address"}}), "key");
    auto odd = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "webpage"}, {"title", "Not a page"}, {"url", "file:///etc/passwd"}}), "key");
    auto article = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "journalArticle"}, {"title", "An article"}, {"url", "https://example.org/a"}}), "key");
    rig.begin();
    CHECK(rig.app->webOf(qs(page)) == "https://example.org/newton");
    CHECK(rig.app->webOf(qs(blank)).isEmpty());
    CHECK(rig.app->webOf(qs(odd)).isEmpty());      // (only what a browser is for)
    CHECK(rig.app->webOf(qs(article)).isEmpty());  // (its details, with where to get it)
    std::map<std::string, bool> button;
    for (int i = 0; i < rig.app->items()->rowCount(); ++i) {
        auto at = rig.app->items()->index(i, 0);
        button[ss(at.data(ItemsModel::KeyRole).toString())] = !at.data(ItemsModel::WebRole).toString().isEmpty();
    }
    CHECK(button[page]);
    CHECK_FALSE(button[article]);
    WebHandler web;
    QDesktopServices::setUrlHandler("https", &web, "open");
    QMetaObject::invokeMethod(rig.window, "openItem", Q_ARG(QVariant, qs(page)));
    CHECK(web.asked == QList<QUrl>{QUrl("https://example.org/newton")});
    QTest::qWait(300);
    CHECK(!rig.find("itemPage"));
    QDesktopServices::unsetUrlHandler("https");
    // the button at the row's end: the details
    rig.shot("web-row");
    QMetaObject::invokeMethod(rig.window, "openItem", Q_ARG(QVariant, qs(blank)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("itemPage") != nullptr; }));
}

// A finger on a row of the list
struct RowTouch {
    Rig& rig;
    QQuickItem* row(const std::string& key) const
    {
        QList<QQuickItem*> todo{rig.find("items")};
        while (!todo.isEmpty()) {
            auto* r = todo.takeFirst();
            if (r->property("aside").isValid() && r->property("key").toString() == qs(key) && r->isVisible())
                return r;
            todo += r->childItems();
        }
        return nullptr;
    }
    QPoint at(const std::string& key) const
    {
        REQUIRE(QTest::qWaitFor([&] { return row(key) != nullptr && rig.popup() == nullptr; }));  // (no sheet on its way out)
        QTest::qWait(60);
        return rig.middle(row(key));
    }
    void hold(const std::string& key) const
    {
        QPoint p = at(key);
        QTest::touchEvent(rig.window, rig.finger).press(++touchId, p, rig.window);
        QTest::qWait(950);
        QTest::touchEvent(rig.window, rig.finger).release(touchId, p, rig.window);
        rig.waitOpened();
    }
    // To the left by so much, slowly (it is not flung)
    void aside(const std::string& key, int by) const
    {
        QPoint p = at(key) + QPoint(by > 0 ? 130 : -60, 0);
        rig.drag(p, p - QPoint(by, 0), 14, 120);
        QTest::qWait(320);
    }
    qreal out(const std::string& key) const { return -row(key)->property("aside").toReal(); }
};

TEST_CASE("a row that is held: its details, another collection, the trash; each undone by the line that tells of it")
{
    Rig rig;
    auto& lib = rig.lib;
    auto lab = jstr(lib.createCollection(rig.library, "Lab"), "key");
    auto deep = jstr(lib.createCollection(rig.library, "Deep", lab), "key");
    auto done = jstr(lib.createCollection(rig.library, "Done"), "key");
    auto one = rig.addPaper("One"), two = rig.addPaper("Two"), three = rig.addPaper("Three");
    lib.addToCollection(rig.library, lab, {one});
    lib.addToCollection(rig.library, deep, {two});
    lib.addToCollection(rig.library, lab, {three});
    lib.addToCollection(rig.library, done, {three});
    auto in = [&](const std::string& key) {
        std::set<std::string> out;
        for (auto& c : lib.item(rig.library, key)->value("collections", Json::array()))
            out.insert(c.get<std::string>());
        return out;
    };
    using Set = std::set<std::string>;
    auto* app = rig.app;
    // which collection an item leaves
    CHECK(app->movesFrom(qs(one)) == qs(lab));
    CHECK(app->movesFrom(qs(three)).isEmpty());  // (of all items: not clear which)
    app->setCollection(qs(done));
    CHECK(app->movesFrom(qs(three)) == qs(done));
    app->setCollection(qs(lab));
    CHECK(app->movesFrom(qs(three)) == qs(lab));
    CHECK(app->movesFrom(qs(two)) == qs(deep));  // (listed as it is in a collection of this one)
    app->setCollection("");
    auto moved = app->move(qs(three), qs(deep));
    CHECK(moved["from"].toString().isEmpty());
    CHECK(in(three) == Set{lab, done, deep});  // put there too, taken from nowhere
    app->moveBack(qs(three), moved);
    CHECK(in(three) == Set{lab, done});
    app->setCollection(qs(lab));
    moved = app->move(qs(three), qs(done));  // it is there already: it leaves this one
    CHECK(in(three) == Set{done});
    app->moveBack(qs(three), moved);
    CHECK(in(three) == Set{lab, done});
    CHECK(app->move(qs(three), qs(lab)).isEmpty());  // (from here to here)
    CHECK(in(three) == Set{lab, done});

    // by touch: held, Move, the collection
    RowTouch finger{rig};
    finger.hold(one);
    CHECK(finger.row(one)->property("held").toBool());
    CHECK(rig.find("itemPage") == nullptr);
    rig.shot("row-menu");
    rig.touch("rowMove");
    rig.waitOpened();
    QTest::qWait(350);
    rig.shot("move-to");
    QQuickItem* there = nullptr;
    for (auto* r : rig.all("filingRow")) {
        if (r->property("text").toString() == "Lab")
            CHECK_FALSE(r->isEnabled());  // (it is there)
        if (r->property("text").toString() == "Done")
            there = r;
    }
    REQUIRE(there);
    rig.touch(rig.middle(there));
    REQUIRE(QTest::qWaitFor([&] { return in(one) == Set{done}; }));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("toast") || rig.popup() == nullptr; }));
    REQUIRE(QTest::qWaitFor([&] { return finger.row(one) == nullptr; }));  // (gone from this one)
    QTest::qWait(400);
    rig.shot("moved");
    rig.touch("toastAction");
    REQUIRE(QTest::qWaitFor([&] { return in(one) == Set{lab}; }));

    // to a new one
    finger.hold(one);
    rig.touch("rowMove");
    rig.waitOpened();
    rig.find("filingWanted")->setProperty("text", "Fresh");
    rig.touch("filingMake");
    REQUIRE(QTest::qWaitFor([&] { return in(one).size() == 1 && !in(one).count(lab); }));
    app->setCollection("");

    // to the trash, and back
    finger.hold(two);
    rig.touch("rowTrash");
    REQUIRE(QTest::qWaitFor([&] { return finger.row(two) == nullptr; }));
    QTest::qWait(400);
    rig.touch("toastAction");
    REQUIRE(QTest::qWaitFor([&] { return finger.row(two) != nullptr; }));
    CHECK(in(two) == Set{deep});
    finger.hold(two);
    rig.touch("rowDetails");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("itemPage") != nullptr; }));
}

TEST_CASE("a row moved to the left: Move and Delete at its end; all the way, it is deleted")
{
    Rig rig;
    std::vector<std::string> papers;
    for (int i = 0; i < 9; ++i)
        papers.push_back(rig.addPaper("Paper " + std::to_string(i)));
    // (one after the other: added in the same second they are in any order, and the last is out of the window)
    for (int i = 0; i < 9; ++i)
        rig.lib.updateItem(rig.library, papers[i], [i](Json& d) { d["dateAdded"] = "2026-12-24T10:00:0" + std::to_string(i) + "Z"; });
    REQUIRE(QTest::qWaitFor([&] { return rig.app->items()->index(0, 0).data(ItemsModel::KeyRole) == qs(papers[8]); }));
    RowTouch finger{rig};
    auto trashed = [&](const std::string& key) { auto i = rig.lib.item(rig.library, key); return i && (i->value("deleted", Json(false)) == Json(true) || i->value("deleted", Json(0)) == Json(1)); };
    auto &a = papers[7], &b = papers[8], &c = papers[6];
    // a little: it goes back, and nothing is opened
    finger.aside(a, 34);
    CHECK(finger.out(a) == 0);
    CHECK_FALSE(rig.find("rowSwipe")->property("swiping").toBool());
    // more: the buttons stay
    finger.aside(a, 120);
    CHECK(finger.out(a) == doctest::Approx(156));
    rig.shot("row-aside");
    // another row: only one is out at a time
    finger.aside(b, 120);
    CHECK(finger.out(a) == 0);
    CHECK(finger.out(b) == doctest::Approx(156));
    // back to the right with a finger; a touch anywhere on the rows
    finger.aside(b, -150);
    CHECK(finger.out(b) == 0);
    finger.aside(b, 120);
    rig.touch(finger.at(c));
    REQUIRE(QTest::qWaitFor([&] { return finger.out(b) == 0; }));
    QTest::qWait(300);
    CHECK(rig.find("readerPage") == nullptr);  // (that touch put the buttons away, no more)
    CHECK(rig.find("itemPage") == nullptr);
    // the list still goes up and down, also with a finger that is not quite straight, and that puts them away
    finger.aside(b, 120);
    auto* list = rig.find("items");
    const qreal before = list->property("contentY").toReal();
    QPoint p = finger.at(c);
    rig.drag(p, p - QPoint(50, 170));
    CHECK(list->property("contentY").toReal() > before + 60);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("rowSwipe")->property("row").value<QQuickItem*>() == nullptr; }));
    QMetaObject::invokeMethod(list, "again");
    QTest::qWait(300);
    for (auto& k : papers)
        CHECK_FALSE(trashed(k));

    // the button
    finger.aside(a, 120);
    for (auto* d : rig.all("sideDelete"))
        rig.touch(rig.middle(d));
    REQUIRE(QTest::qWaitFor([&] { return trashed(a); }));
    REQUIRE(QTest::qWaitFor([&] { return finger.row(a) == nullptr; }));
    QTest::qWait(400);
    rig.touch("toastAction");
    REQUIRE(QTest::qWaitFor([&] { return !trashed(a) && finger.row(a) != nullptr; }));
    CHECK(finger.out(a) == 0);
    // the other: where to
    rig.lib.createCollection(rig.library, "Somewhere");
    finger.aside(a, 120);
    for (auto* m : rig.all("sideMove"))
        rig.touch(rig.middle(m));
    rig.waitOpened();
    CHECK(rig.popup()->objectName() == "filing");
    QMetaObject::invokeMethod(rig.window, "back");
    QTest::qWait(400);
    CHECK(finger.out(a) == 0);

    // all the way, and undone. On the way back it is not
    p = finger.at(b) + QPoint(170, 0);
    QTest::touchEvent(rig.window, rig.finger).press(++touchId, p, rig.window);
    for (int x = 0; x <= 330; x += 15) {
        QTest::touchEvent(rig.window, rig.finger).move(touchId, p - QPoint(x, 0), rig.window);
        QTest::qWait(8);
    }
    CHECK(finger.row(b)->property("far").toBool());
    rig.shot("row-far");
    for (int x = 330; x >= 40; x -= 15) {
        QTest::touchEvent(rig.window, rig.finger).move(touchId, p - QPoint(x, 0), rig.window);
        QTest::qWait(8);
    }
    QTest::qWait(120);
    QTest::touchEvent(rig.window, rig.finger).release(touchId, p - QPoint(40, 0), rig.window);
    QTest::qWait(350);
    CHECK_FALSE(trashed(b));
    CHECK(finger.out(b) == 0);
    p = finger.at(b) + QPoint(170, 0);
    rig.drag(p, p - QPoint(330, 0), 20, 100);
    REQUIRE(QTest::qWaitFor([&] { return trashed(b); }));
    QTest::qWait(400);
    rig.touch("toastAction");
    REQUIRE(QTest::qWaitFor([&] { return !trashed(b) && finger.row(b) != nullptr; }));
    CHECK(finger.out(b) == 0);

    // what was read last goes sideways itself
    auto pdf = jstr(rig.lib.children(rig.library, a)[0], "key");
    rig.app->reading(qs(pdf), 0, 3);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("recent")->isVisible(); }));
    QTest::qWait(300);
    p = rig.middle(rig.find("recent"));
    rig.drag(p + QPoint(100, 20), p + QPoint(-60, 20));
    CHECK(rig.find("rowSwipe")->property("row").value<QQuickItem*>() == nullptr);
}

TEST_CASE("the trash, in the panel: what is in it, found, restored, deleted for good; and the items that are there twice")
{
    Rig rig;
    auto gone = rig.addPaper("Gone Paper"), kept = rig.addPaper("Kept Paper"), other = rig.addPaper("Other Gone");
    auto note = jstr(rig.lib.createNote(rig.library, "<p>A lone note</p>", kept), "key");
    rig.lib.trashItems(rig.library, {gone, other, note});
    auto listed = [&] {
        std::set<std::string> out;
        for (int i = 0; i < rig.app->items()->rowCount(); ++i)
            out.insert(ss(rig.app->items()->index(i, 0).data(ItemsModel::KeyRole).toString()));
        return out;
    };
    using Set = std::set<std::string>;
    REQUIRE(QTest::qWaitFor([&] { return listed() == Set{kept}; }));
    rig.touch("menuButton");
    rig.waitOpened();
    QTest::qWait(350);
    rig.shot("panel-trash");
    rig.touch("trashItem");
    REQUIRE(QTest::qWaitFor([&] { return rig.app->inTrash() && rig.popup() == nullptr; }));
    CHECK(listed() == Set{gone, other, note});  // (the note too, whose paper is not there)
    CHECK(rig.find("scopeTitle")->property("text").toString() == "Trash");
    CHECK_FALSE(rig.find("addButton")->isVisible());
    QTest::qWait(300);
    rig.shot("trash");
    rig.app->setQuery("lone");
    CHECK(QTest::qWaitFor([&] { return listed() == Set{note}; }));
    rig.app->setQuery("gone");
    CHECK(QTest::qWaitFor([&] { return listed() == Set{gone, other}; }));
    rig.app->setQuery("kept");
    CHECK(QTest::qWaitFor([&] { return listed().empty(); }));
    rig.app->setQuery("");
    // a touch asks what to do; restored, and that undone
    RowTouch finger{rig};
    rig.touch(finger.at(gone));
    rig.waitOpened();
    rig.shot("trash-menu");
    rig.touch("rowRestore");
    REQUIRE(QTest::qWaitFor([&] { return listed() == Set{other, note}; }));
    QTest::qWait(400);
    rig.touch("toastAction");
    REQUIRE(QTest::qWaitFor([&] { return listed() == Set{gone, other, note}; }));
    // for good: only after a question, also by a finger that goes all the way
    auto p = finger.at(other) + QPoint(170, 0);
    rig.drag(p, p - QPoint(330, 0), 20, 100);
    QTest::qWait(400);
    CHECK(listed().count(other));
    CHECK(finger.out(other) == doctest::Approx(156));
    for (auto* d : rig.all("sideDelete"))
        rig.touch(rig.middle(d));
    rig.waitOpened();
    rig.shot("erase");
    QMetaObject::invokeMethod(rig.window, "back");
    QTest::qWait(400);
    CHECK(rig.lib.item(rig.library, other));
    finger.hold(other);
    rig.touch("rowErase");
    rig.accept();
    REQUIRE(QTest::qWaitFor([&] { return !rig.lib.item(rig.library, other); }));
    CHECK(rig.lib.item(rig.library, gone));
    // (and nothing that is not in the trash)
    rig.app->erase(qs(kept));
    CHECK(rig.lib.item(rig.library, kept));
    QTest::qWait(300);
    rig.touch("emptyTrash");
    rig.accept();
    REQUIRE(QTest::qWaitFor([&] { return !rig.lib.item(rig.library, gone) && !rig.lib.item(rig.library, note); }));
    CHECK(rig.lib.item(rig.library, kept));
    REQUIRE(QTest::qWaitFor([&] { return listed().empty(); }));
    QTest::qWait(300);
    rig.shot("trash-empty");
    // back: all the items
    QMetaObject::invokeMethod(rig.window, "back");
    REQUIRE(QTest::qWaitFor([&] { return listed() == Set{kept}; }));
    CHECK_FALSE(rig.app->inTrash());
    rig.touch("menuButton");
    rig.waitOpened();
    rig.touch("duplicatesItem");
    REQUIRE(QTest::qWaitFor([&] { return rig.find("duplicatesPage") != nullptr; }));
}

// What does not fit: words wider or higher than their place, outside of the window, cut to
// nothing, or over other words and icons of the same row
// (`cut`: so much of the screen at each side is not to be seen, as on a turned phone with its
// camera there)
static QStringList crowded(QQuickWindow* window, qreal cut = 0)
{
    struct Seen { QQuickItem* item; QRectF at; QString what; };
    std::vector<Seen> all;
    QStringList out;
    const QRectF screen(0, 0, window->width(), window->height());
    std::function<void(QQuickItem*, QRectF, bool, bool)> walk = [&](QQuickItem* item, QRectF clip, bool sideways, bool page) {
        if (!item->isVisible() || item->opacity() < 0.05)
            return;
        const QRectF at = item->mapRectToScene({0, 0, item->width(), item->height()});
        if (item->clip())
            clip &= at;
        if (item->inherits("QQuickFlickable") && item->property("contentWidth").toReal() > item->width() + 2)
            sideways = true;
        const QString name = item->metaObject()->className();
        if (name.startsWith("QQuickText") && !name.startsWith("QQuickTextInput") && !name.startsWith("QQuickTextEdit") && !name.startsWith("QQuickTextM") &&
            !item->property("text").toString().trimmed().isEmpty() && item->width() > 0) {
            const qreal w = item->property("contentWidth").toReal(), h = item->property("contentHeight").toReal();
            const QString text = item->property("text").toString().left(40) + " [" + item->objectName() + "]";
            const int align = item->property("effectiveHorizontalAlignment").toInt();
            const qreal pad = item->property("leftPadding").toReal(), end = item->property("rightPadding").toReal();
            const qreal room = item->width() - pad - end;
            qreal x = pad + (align == Qt::AlignRight ? room - w : align == Qt::AlignHCenter ? (room - w) / 2 : 0);
            QRectF words = item->mapRectToScene({x, 0, w, std::min(h, item->height())});
            if ((words & clip & screen).height() > 4) {
                if (w > room + 1.5)
                    out << QString("wider than its place (%1 in %2): %3").arg(w).arg(room).arg(text);
                if (h > item->height() + 3)
                    out << QString("higher than its place (%1 in %2): %3").arg(h).arg(item->height()).arg(text);
                if (!sideways && (words.left() < -1 || words.right() > screen.right() + 1))
                    out << QString("out of the window (%1 to %2): %3").arg(words.left()).arg(words.right()).arg(text);
                else if (cut > 0 && !sideways && (words.left() < cut || words.right() > screen.right() - cut))
                    out << QString("under the camera (%1 to %2): %3").arg(words.left()).arg(words.right()).arg(text);
                if (item->property("truncated").toBool() && room < 48)
                    out << QString("no room (%1): %2").arg(room).arg(text);
                all.push_back({item, words & clip, text});
            }
        } else if (name.startsWith("Icon_") && item->property("name").isValid()) {
            all.push_back({item, at & clip, "icon " + item->property("name").toString()});
            if (cut > 0 && !sideways && !(at & clip & screen).isEmpty() && (at.left() < cut || at.right() > screen.right() - cut))
                out << QString("under the camera (%1 to %2): icon %3").arg(at.left()).arg(at.right()).arg(item->property("name").toString());
        }
        for (auto* c : item->childItems())
            walk(c, clip, sideways, page);
    };
    walk(window->contentItem(), screen, false, false);
    auto up = [](QQuickItem* i) {
        QList<QQuickItem*> chain;
        for (int n = 0; i && n < 7; ++n, i = i->parentItem())
            chain << i;
        return chain;
    };
    for (size_t i = 0; i < all.size(); ++i)
        for (size_t j = i + 1; j < all.size(); ++j) {
            auto both = all[i].at & all[j].at;
            if (both.width() < 3 || both.height() < 4)
                continue;
            auto a = up(all[i].item), b = up(all[j].item);
            for (auto* p : a)
                if (b.contains(p)) {
                    if (!p->inherits("QQuickFlickable") && p != window->contentItem() && p->height() < 220)
                        out << QString("over each other: %1 and %2 at %3, %4").arg(all[i].what, all[j].what).arg(both.x()).arg(both.y());
                    break;
                }
        }
    return out;
}

// Every page with the longest names, in a window of a size
static void lookAtRoom(QSize size, int cut = 0)
{
    const std::string longWord = "Loco-Manipulation_with_underscores_and_no_spaces_that_goes_on_and_on";
    const std::string longTitle = "A Very Long Title about " + longWord + " Whole-Body Control of Humanoid Robots under External Forces, with Appendices";
    Rig rig(false);
    std::string pdf, parent, deepest;
    rig.lib.renameLibrary(rig.library, "The Library of a Department with Quite a Long Name");
    rig.lib.createLibrary("Another Library whose Name Is Not Short Either");
    auto paper = rig.addPaper(longTitle, 4, &pdf);
    rig.lib.updateItem(rig.library, paper, [&](Json& d) {
        d["publicationTitle"] = "Proceedings of the International Conference on " + longWord;
        d["DOI"] = "10.1000/" + longWord;
        d["url"] = "https://example.org/" + longWord + "/" + longWord;
        d["abstractNote"] = "It is known that " + longWord + " has many parts. " + longTitle;
        for (int i = 0; i < 5; ++i)
            d["creators"].push_back(Json{{"creatorType", "author"}, {"firstName", "Hubert Blaine"}, {"lastName", "Wolfeschlegelsteinhausenbergerdorff"}});
    });
    rig.lib.updateItem(rig.library, pdf, [&](Json& d) { d["title"] = longTitle; });
    for (int i = 0; i < 6; ++i) {
        deepest = jstr(rig.lib.createCollection(rig.library, "A Collection for " + longWord + std::to_string(i), parent), "key");
        parent = deepest;
    }
    rig.lib.addToCollection(rig.library, deepest, {paper});
    rig.lib.addTag(rig.library, {paper}, "a tag that is a whole sentence about " + longWord);
    rig.lib.addTag(rig.library, {paper}, "short");
    auto note = jstr(rig.lib.createNote(rig.library, "<h1>" + longWord + longWord + "</h1><p>" + longTitle + "</p>", paper), "key");
    rig.lib.createItem(rig.library, Json{{"itemType", "annotation"}, {"parentItem", pdf}, {"annotationType", "highlight"},
        {"annotationText", longTitle}, {"annotationComment", "About " + longWord}, {"annotationColor", "#ffd400"}, {"annotationPageLabel", "1"},
        {"annotationSortIndex", "00000|000000|00000"}, {"annotationPosition", R"({"pageIndex":0,"rects":[[72,600,200,640]]})"}});
    auto twin = rig.addPaper(longTitle, 1);
    // (a title of one line, and under it where the words are: the button beside it has little room)
    auto brief = rig.addPaper("On Moving Bodies", 1);
    rig.lib.updateItem(rig.library, brief, [&](Json& d) { d["abstractNote"] = "The word underscores is in here, " + longTitle; });
    auto mine = *rig.lib.item(rig.library, paper), theirs = mine;
    theirs["title"] = longTitle + " " + longTitle;
    rig.lib.recordConflict(rig.library, "item", paper, mine, theirs, "local");
    rig.config.set("/mobile/recent", Json::array({Json{{"library", rig.library}, {"key", pdf}, {"page", 1}, {"pages", 4}}}));
    SyncTarget other;
    other.id = "other";
    other.kind = "remote";
    other.url = "https://a-very-long-host-name.of-a-department.of-a-university.example.org:8642";
    other.username = "a-very-long-user-name.of-somebody@department.example.edu";
    rig.config.upsertTarget(other);
    other.id = "used";
    other.url = "http://127.0.0.1:9";
    rig.config.upsertTarget(other);
    rig.config.setActiveTarget("used");
    rig.config.set("/sync/auto", false);
    rig.config.set("/mobile/library", rig.library);
    rig.begin();
    auto look = [&](const QString& where) {
        QTest::qWait(450);
        for (auto& c : crowded(rig.window, cut)) {
            if (where == "row-aside" && c.startsWith("out of the window"))
                continue;  // (its words go aside, to the left)
            INFO(ss(where), " ", rig.window->width(), "x", rig.window->height(), ": ", ss(c));
            CHECK(false);
        }
        if (rig.window->width() == 320 || rig.window->width() == 402 || cut)
            rig.shot(ss(QString("room-%1-%2").arg(rig.window->width()).arg(where)).c_str());
    };
    auto pushed = [&](const char* page) {
        QMetaObject::invokeMethod(rig.window, "openTool", Q_ARG(QVariant, page), Q_ARG(QVariant, QVariantMap()));
    };
    auto back = [&] {
        QMetaObject::invokeMethod(rig.window, "back");
        QTest::qWait(450);
    };
    rig.window->resize(size);
    if (cut)
        rig.cutOut({qreal(cut), 0, qreal(cut), 21});
    QTest::qWait(300);
    look("library");
    rig.app->setCollection(qs(deepest));
    look("collection");
    if (auto* m = rig.find("menuButton"); m && m->isVisible()) {
        for (auto& c : rig.app->collections())
            rig.app->openCollection(c.toMap()["key"].toString(), true);
        rig.touch("menuButton");
        rig.waitOpened();
        look("panel");
        back();
    }
    rig.app->setCollection("");
    rig.app->setQuery("underscores");
    look("search");
    // the button in a row and the date under it keep apart, whatever the row has
    auto apart = [&] {
        std::vector<QRectF> dates;
        for (auto* d : rig.all("added"))
            dates.push_back(rig.place(d));
        int n = 0;
        for (auto* b : rig.all("rowInfo"))
            for (auto& d : dates) {
                const QPointF c = rig.place(b).center();
                if (d.top() < c.y() - 20 || d.top() > c.y() + 60)
                    continue;
                CHECK(d.top() - (c.y() + 10.5) >= 1);
                ++n;
            }
        return n;
    };
    CHECK(apart() >= 1);
    rig.app->setQuery("");
    QTest::qWait(250);
    CHECK(apart() >= 1);
    {
        RowTouch finger{rig};
        // (as a finger that stays on it does; in a low window it may be further down)
        auto held = [&](const std::string& key) {
            REQUIRE(QTest::qWaitFor([&] { return finger.row(key) != nullptr && rig.popup() == nullptr; }));
            QMetaObject::invokeMethod(finger.row(key), "pressAndHold");
            rig.waitOpened();
        };
        held(paper);
        look("row-menu");
        rig.touch("rowMove");
        rig.waitOpened();
        look("move-to");
        back();
        finger.row(paper)->setProperty("aside", -156);
        look("row-aside");
        finger.row(paper)->setProperty("aside", 0);
        rig.lib.trashItems(rig.library, {twin});
        rig.app->setInTrash(true);
        look("trash");
        held(twin);
        look("trash-menu");
        rig.touch("rowErase");
        rig.waitOpened();
        look("erase");
        back();
        rig.app->setInTrash(false);
        rig.lib.trashItems(rig.library, {twin}, false);
    }
    QTest::qWait(250);
    rig.call("openDetails", paper);
    look("item");
    back();
    rig.openPdf(pdf);
    look("reader");
    rig.touch("readerMenu");
    rig.waitOpened();
    look("reader-menu");
    back();
    // with something to undo, and to do again, the bar is at its fullest
    auto bar = [&](const char* what) {
        INFO(what);
        auto* details = rig.find("detailsButton");
        REQUIRE(details);
        CHECK(details->isVisible());
        for (const char* other : {"undo", "redo", "findButton", "listsButton", "readerMenu"})
            if (auto* b = rig.find(other); b && b->isVisible())
                CHECK(rig.place(b).right() <= rig.place(details).left() + 1);
        QQuickItem* title = nullptr;  // (of the page in front)
        for (auto* t : rig.all("barTitle"))
            title = t;
        REQUIRE(title);
        CHECK(title->width() >= 60);
    };
    bar("nothing to undo");
    rig.reader->addNote(300, 300, "one");
    rig.reader->addNote(300, 400, "two");
    rig.reader->select("");
    look("reader-undo");
    bar("undo");
    rig.touch("undo");
    REQUIRE(QTest::qWaitFor([&] { return rig.reader->canRedo(); }));
    look("reader-redo");
    bar("undo and redo");
    rig.touch("readerMenu");
    rig.waitOpened();
    look("reader-redo-menu");
    back();
    QMetaObject::invokeMethod(rig.view(), "find");
    rig.find("findText")->setProperty("text", "Page of a long, long question that has no room");
    rig.reader->find("Page", false);
    REQUIRE(QTest::qWaitFor([&] { return rig.reader->findStatus().contains('/'); }));
    look("reader-find");
    CHECK(rig.place(rig.find("foundWords")).left() > rig.place(rig.find("findText")).left() + 60);
    back();
    if (rig.find("listsButton")->isVisible()) {
        rig.touch("listsButton");
    } else {  // (in the menu, where the bar has no room)
        rig.touch("readerMenu");
        rig.waitOpened();
        rig.touch("listsRow");
    }
    rig.waitOpened();
    look("lists");
    back();
    if (rig.find("readerPage"))
        back();
    rig.call("openNote", note);
    look("note");
    back();
    rig.call("openSettings");
    look("settings");
    QMetaObject::invokeMethod(rig.find("signOut"), "click");
    rig.waitOpened();
    look("sign-out");
    back();
    back();
    for (auto* page : {"ToolsPage", "HistoryPage", "ConflictsPage", "StoragePage", "ReadingPage", "DuplicatesPage"}) {
        pushed(page);
        look(page);
        back();
    }
    QMetaObject::invokeMethod(rig.window, "say", Q_ARG(QVariant, qs(longTitle)), Q_ARG(QVariant, "Undo"), Q_ARG(QVariant, QVariant()));
    look("toast");
    QTest::qWait(200);
}

TEST_CASE("everything has room: the longest names on a small phone") { lookAtRoom({320, 640}); }
TEST_CASE("everything has room: the longest names on a phone") { lookAtRoom({402, 874}); }
TEST_CASE("everything has room: the longest names on a phone turned") { lookAtRoom({740, 360}); }
TEST_CASE("everything has room: the longest names on a phone turned, with its camera at the side") { lookAtRoom({874, 402}, 62); }
TEST_CASE("everything has room: the longest names on a smaller phone turned, with its camera at the side") { lookAtRoom({780, 360}, 50); }
TEST_CASE("everything has room: the longest names on a tablet") { lookAtRoom({1180, 820}); }

TEST_CASE("a note opens where it was left, here or on another device, whatever is above it and however wide it is")
{
    Rig rig;
    std::string html = "<h1>Robots</h1>";
    for (int i = 1; i <= 40; ++i) {
        html += "<h2>Part " + std::to_string(i) + "</h2><p>What is known of them, with <span class=\"math\">$x_{" + std::to_string(i) +
                "}$</span> in it, and of what is not, which is a good deal more than one would think at first sight.</p>";
        if (i % 4 == 1)
            html += "<table><tr><th>one of the columns</th><th>another one, with more in it</th><th>third</th></tr><tr><td>a</td><td>words in "
                    "it, some more of them than there is room for on one line</td><td>and again words, quite a few of them</td></tr></table>";
        if (i % 4 == 2)
            html += "<pre class=\"math\">$$\\sum_{i=1}^{n} \\frac{x_i}{y_i}$$</pre>";
    }
    const auto key = jstr(rig.lib.createItem(rig.library, Json{{"itemType", "note"}, {"note", html}}), "key");
    const auto name = "lastNotePlace_" + key;
    auto kept = [&] { return rig.lib.setting(rig.library, name); };
    QQuickItem *text = nullptr, *flick = nullptr;
    auto open = [&] {
        REQUIRE(QTest::qWaitFor([&] { return (text = rig.find("noteText")) != nullptr; }));
        QTest::qWait(600);
        flick = text;
        while (flick && !flick->property("contentY").isValid())
            flick = flick->parentItem();
        REQUIRE(flick);
    };
    auto leave = [&] {
        rig.call("back");
        REQUIRE(QTest::qWaitFor([&] { return rig.find("notePage") == nullptr; }));
    };
    auto* note = [&] { rig.call("openNote", key); open(); return rig.find("notePage")->findChild<NoteEditing*>("noteEditing"); }();
    REQUIRE(note);
    auto bar = [&] { return flick->property("topMargin").toDouble(); };
    // how far below the bar the heading of this part is
    auto below = [&](int part) {
        auto* now = rig.find("notePage")->findChild<NoteEditing*>("noteEditing");
        for (auto& h : now->headings())
            if (h.toMap()["text"] == QString("Part %1").arg(part))
                return h.toMap()["y"].toDouble() + text->y() - flick->property("contentY").toDouble() - bar();
        return -1e9;
    };
    auto to = [&](int part) { flick->setProperty("contentY", flick->property("contentY").toDouble() + below(part) - 6); };
    CHECK(flick->property("contentY").toDouble() == doctest::Approx(-bar()));
    leave();
    CHECK(kept().is_null());  // (nothing moved)

    SUBCASE("left, and opened again")
    {
        rig.call("openNote", key);
        open();
        to(23);
        CHECK(kept().is_null());
        CHECK(QTest::qWaitFor([&] { return !kept().is_null(); }, 4000));  // (once one stays there)
        CHECK(jstr(kept(), "words") == "Part 23");
        to(30);
        leave();
        const auto place = kept();
        CHECK(jstr(place, "words") == "Part 30");
        rig.call("openNote", key);
        open();
        CHECK(below(30) == doctest::Approx(6).epsilon(0.5));
        rig.shot("note-as-left");
        // turned at once: there, and still there the other way; nothing is written for it
        rig.window->resize(800, 420);
        QTest::qWait(300);
        CHECK(std::abs(below(30) - 6) < 3);
        rig.window->resize(420, 860);
        QTest::qWait(300);
        CHECK(std::abs(below(30) - 6) < 3);
        QTest::qWait(1700);
        CHECK(kept() == place);
        // the same once one has moved on, and the text is as high as it is
        to(26);
        for (auto size : {QSize(800, 420), QSize(420, 860)}) {
            rig.window->resize(size);
            QTest::qWait(300);
            CHECK(std::abs(below(26) - 6) < 3);
            auto* doc = text->property("textDocument").value<QQuickTextDocument*>()->textDocument();
            CHECK(std::abs(text->height() - doc->size().height()) < 2);
        }
        // to its contents' last, which is not at the top but at the end
        QMetaObject::invokeMethod(rig.find("notePage"), "goTo", Q_ARG(QVariant, note ? 1e9 : 0));
        leave();
        CHECK(kept() != place);
        CHECK(jint(kept(), "block") > jint(place, "block"));
        rig.call("openNote", key);
        open();
        CHECK(flick->property("contentY").toDouble() >= flick->property("contentHeight").toDouble() - flick->height() - 40);
        // back to its beginning
        flick->setProperty("contentY", -bar());
        leave();
        rig.call("openNote", key);
        open();
        CHECK(flick->property("contentY").toDouble() == doctest::Approx(-bar()));
        leave();
    }
    SUBCASE("read on at the computer, and written in above")
    {
        rig.lib.setSetting(rig.library, name, Json{{"block", 3}, {"heading", "Part 17"}, {"words", "Part 17"}, {"letter", 0}});
        rig.call("openNote", key);
        open();
        CHECK(std::abs(below(17) - 6) < 3);
        // something put in there while it is open
        rig.lib.saveNote(rig.library, *rig.lib.item(rig.library, key), "<p>New</p><h2>Of late</h2><p>and more of it</p>" + html);
        QTest::qWait(500);
        CHECK(std::abs(below(17) - 6) < 3);
        leave();
        // a link to a heading leads there, not to where it was left
        const auto uid = rig.lib.library(rig.library)->uid;
        QMetaObject::invokeMethod(rig.window, "openLink", Q_ARG(QVariant, qs("ournotes://item/" + uid + "/" + key + "?heading=Part%209")), Q_ARG(QVariant, false));
        open();
        CHECK(below(9) > 0);
        CHECK(below(9) < 120);
        leave();
        CHECK(jstr(kept(), "heading") == "Part 8");
        // and one to the note alone opens it there
        QMetaObject::invokeMethod(rig.window, "openLink", Q_ARG(QVariant, qs("ournotes://item/" + uid + "/" + key)), Q_ARG(QVariant, false));
        open();
        CHECK(below(9) > 0);
        CHECK(below(9) < 140);
        leave();
    }
    SUBCASE("the app ended while it was away")
    {
        rig.call("openNote", key);
        open();
        to(12);
        QVariant pages;
        QMetaObject::invokeMethod(rig.find("notePage"), "again", Q_RETURN_ARG(QVariant, pages));
        CHECK(pages.toList().size() == 2);
        QMetaObject::invokeMethod(rig.find("notePage"), "remember");
        CHECK(jstr(kept(), "words") == "Part 12");
        leave();
    }
}
