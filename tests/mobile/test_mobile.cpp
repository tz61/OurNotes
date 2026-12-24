// The phone and tablet app, driven with touches as a finger or a pen makes them.
// With OURNOTES_SHOTS=<dir>, what the window shows on the way is saved there.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest.h>
#include <httplib.h>

#include <QApplication>
#include <QClipboard>
#include <QPainter>
#include <QPointingDevice>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickTextDocument>
#include <QQuickWindow>
#include <QStyleHints>
#include <QTest>
#include <QTextDocument>
#include <QtPlugin>

#include <thread>

#include "core/sync/engine.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "mobile/app.h"
#include "mobile/page_items.h"
#include "mobile/setup.h"
#include "mobile/touch_area.h"
#include "pdf/sample_pdf.h"
#include "sync/http_transport.h"
#include "sync/server_api.h"
#include "sync/store.h"
#include "sync/sync_test_util.h"

using namespace on;
using namespace on::mobile;
using gui::qs;
using gui::ss;
using on::test::TempDir;

Q_IMPORT_PLUGIN(OurNotesMobilePlugin)

namespace {

QStringList complaints;  // of the QML

struct Rig {
    TempDir dir;
    Config config{dir / "config.json"};
    Library lib{dir / "library"};
    int64_t library;
    std::unique_ptr<gui::AppContext> context;
    std::unique_ptr<QQmlApplicationEngine> engine;
    App* app = nullptr;
    QQuickWindow* window = nullptr;
    QPointingDevice* finger = QTest::createTouchDevice();

    explicit Rig(bool start = true)
    {
        config.set("/sync/files", "on_demand");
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
        REQUIRE(!engine->rootObjects().isEmpty());
        window = qobject_cast<QQuickWindow*>(engine->rootObjects().first());
        app = engine->singletonInstance<App*>("OurNotesMobile", "App");
        REQUIRE(window);
        REQUIRE(app);
        window->resize(size);
        REQUIRE(QTest::qWaitForWindowExposed(window));
        QTest::qWait(50);
    }
    ~Rig()
    {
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
        QTest::touchEvent(window, finger).press(1, at, window);
        QTest::touchEvent(window, finger).release(1, at, window);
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
        QTest::touchEvent(window, finger).press(1, from, window);
        for (int i = 1; i <= steps; ++i) {
            QTest::touchEvent(window, finger).move(1, from + (to - from) * i / steps, window);
            QTest::qWait(8);
        }
        QTest::qWait(pause);
        QTest::touchEvent(window, finger).release(1, to, window);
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

    rig.app->setCollection(qs(collection));  // with what is in those inside it
    CHECK(rig.app->items()->rowCount() == 1);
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
    QTest::touchEvent(rig.window, rig.finger).press(1, row, rig.window);
    QTest::qWait(1000);
    QTest::touchEvent(rig.window, rig.finger).release(1, row, rig.window);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("itemPage") != nullptr; }));
    QTest::qWait(500);
    CHECK(rig.find("itemTitle")->property("text") == "A Second Paper");
    rig.shot("item");
    QTest::keyClick(rig.window, Qt::Key_Back);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("itemPage") == nullptr; }));
    // a tap opens the PDF
    rig.touch(row);
    REQUIRE(QTest::qWaitFor([&] { return rig.find("readerPage") != nullptr; }));
    QTest::qWait(500);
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

TEST_CASE("reader: a held word is selected, its ends moved, and marked")
{
    Rig rig;
    std::string pdf;
    rig.addPaper("Paper", 0, &pdf);
    rig.openPdf(pdf);
    QPoint word = rig.at(90, 85);
    QTest::touchEvent(rig.window, rig.finger).press(1, word, rig.window);
    REQUIRE(QTest::qWaitFor([&] { return rig.reader->hasSelection(); }));
    QTest::touchEvent(rig.window, rig.finger).release(1, word, rig.window);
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
    QTest::touchEvent(rig.window, rig.finger).press(1, a, rig.window);
    QTest::touchEvent(rig.window, rig.finger).move(1, a + QPoint(3, 3), rig.window);
    QTest::touchEvent(rig.window, rig.finger).move(1, a + QPoint(3, 3), rig.window).press(2, b, rig.window);
    for (int i = 1; i <= 10; ++i)
        QTest::touchEvent(rig.window, rig.finger).move(1, a - QPoint(5 * i, 0), rig.window).move(2, b + QPoint(5 * i, 0), rig.window);
    QTest::touchEvent(rig.window, rig.finger).release(1, a - QPoint(50, 0), rig.window).release(2, b + QPoint(50, 0), rig.window);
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
    rig.reader->find("no such words", false);
    REQUIRE(QTest::qWaitFor([&] { return rig.reader->findStatus() == "Not found"; }));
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
    QTest::qWait(300);
    qreal top = rig.view()->property("topY").toReal();
    CHECK(top > rig.reader->pageTop(1));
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
    QTest::touchEvent(rig.window, rig.finger).press(1, {300, 700}, rig.window);
    send(QEvent::MouseMove, {210, 310});
    send(QEvent::MouseButtonRelease, {210, 310});
    QTest::touchEvent(rig.window, rig.finger).release(1, {300, 700}, rig.window);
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
    REQUIRE(QTest::qWaitFor([&] { return rig.find("itemPage") != nullptr; }));
    QMetaObject::invokeMethod(rig.window, "openNote", Q_ARG(QVariant, qs(key)));
    REQUIRE(QTest::qWaitFor([&] { return rig.find("noteText") != nullptr; }));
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

int main(int argc, char** argv)
{
    qputenv("QT_IM_MODULE", "compose");  // (none of the desktop's)
    QQuickStyle::setStyle("Material");
    QApplication app(argc, argv);
    TempDir files;
    unpackResources(files.path);
    static QtMessageHandler before = qInstallMessageHandler([](QtMsgType type, const QMessageLogContext& c, const QString& m) {
        if (type != QtDebugMsg && type != QtInfoMsg && (m.contains("qrc:") || m.contains(".qml")) && !m.contains("Protocol \"math\""))
            complaints << m;
        before(type, c, m);
    });
    doctest::Context context(argc, argv);
    return context.run();
}
