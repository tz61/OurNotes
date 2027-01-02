// Widget-level tests, run with the offscreen Qt platform.

#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest.h>

#include <QImageWriter>
#include <QImageReader>
#include <QBuffer>
#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QElapsedTimer>
#include <QLabel>
#include <QTimer>
#include <QMessageBox>
#include <QLayout>
#include <QToolButton>
#include <QHelpEvent>
#include <QToolTip>
#include <QAbstractTextDocumentLayout>
#include <QScrollArea>
#include <QScrollBar>
#include <QTextBlock>
#include <QHeaderView>
#include <QSlider>
#include <QSplitter>
#include <QStatusBar>
#include <QTabWidget>
#include <QTabBar>
#include <QToolBar>
#include <QListWidget>
#include <QFormLayout>
#include <QFontDatabase>
#include <QMenuBar>
#include <QProxyStyle>
#include <QRegularExpression>
#include <QRandomGenerator>
#include <QStyleFactory>
#include <QStyleHints>
#include <QTreeView>
#include <QUndoStack>
#include <QTreeWidget>

#include <array>
#include <fstream>
#include <random>
#include <future>
#include <sstream>
#include <httplib.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <mutex>
#include <QNativeGestureEvent>
#include <QTest>
#include <QSignalSpy>
#include <QTextDocument>
#include <QTextTable>
#include <QTextBrowser>
#include <QMimeData>
#include <QPushButton>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QMenu>
#include <QContextMenuEvent>
#include <QCheckBox>
#include <QRadioButton>
#include <QClipboard>
#include <QDropEvent>
#include <QInputMethodEvent>
#include <QSpinBox>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#ifdef OURNOTES_TEST_BACKING_STORE
#include <QBackingStore>
#include <qpa/qplatformbackingstore.h>
#endif

#include "../core/test_helpers.h"
#include "../fake_google.h"
#include "../sync/served.h"
#include "../fake_speaker.h"
#include "../pdf/sample_pdf.h"
#include "core/config.h"
#include "core/formula_tag.h"
#include "core/library.h"
#include "core/links.h"
#include "core/schema.h"
#include "core/sync/engine.h"
#include "ournotes/version.h"
#include "gui/app_context.h"
#include "gui/close_shortcut.h"
#include "gui/collection_tree.h"
#include "gui/common.h"
#include "gui/continue_reading.h"
#include "gui/connector_server.h"
#include "gui/fancy_progress.h"
#include "gui/flow_layout.h"
#include "gui/input_methods.h"
#include "gui/item_pane.h"
#include "gui/library_view.h"
#include "gui/main_window.h"
#include "gui/items_model.h"
#include "gui/metadata_progress.h"
#include "core/note_markdown.h"
#include "gui/link_handler.h"
#include "gui/math_colors.h"
#include "gui/math_parts.h"
#include "gui/math_render.h"
#include "gui/math_text.h"
#include "gui/note_editor.h"
#include "gui/note_marks.h"
#include "gui/note_numbers.h"
#include "gui/note_outline.h"
#include "gui/note_place.h"
#include "gui/note_tab.h"
#include "gui/note_text.h"
#include "gui/note_html.h"
#include "gui/rich_text_images.h"
#include "gui/shortcuts_window.h"
#include "gui/search_field.h"
#include "gui/storage_window.h"
#include "gui/shift_wheel.h"
#include "gui/preferences.h"
#include "gui/reading_timer.h"
#include "gui/reading_window.h"
#include "core/reading_log.h"
#include "gui/sync_controller.h"
#include "gui/sync_history.h"
#include "gui/look.h"
#include "gui/page_colors.h"
#include "gui/theme.h"
#include "gui/ui_scale.h"
#include "gui/wrap_toolbar.h"
#include "gui/read_aloud.h"
#include "gui/sound.h"
#include "gui/speaker_google.h"
#include "gui/reader/annotation_sidebar.h"
#include "gui/reader/comment_bubble.h"
#include "gui/reader/pdf_view.h"
#include "gui/reader/read_aloud_bar.h"
#include "gui/reader/reader_tab.h"
#include "gui/reader/translation_popup.h"
#include "gui/update_check.h"
#include "gui/translation.h"
#include "gui/voice_trial.h"
#include "sync/local_transport.h"

using namespace on;
using namespace on::gui;

namespace {

// The QApplication lives in main() below, so it is destroyed before static teardown.
QApplication& app() { return *qApp; }

// Library + configuration in a temporary directory, registered as the app context.
struct Env {
    TempDir dir;
    Config config{dir.path / "config.json"};
    Library library{dir.path / "data"};
    AppContext context{config, library};
    int64_t lib = library.defaultLibrary();
};

QPointF charCenter(PdfView& view, int index)
{
    auto& box = view.document()->text(0).chars[index].box;
    return view.pageToViewport(0, QPointF((box.x0 + box.x1) / 2, (box.y0 + box.y1) / 2));
}

void drag(QWidget* w, QPointF from, QPointF to)
{
    QTest::mousePress(w, Qt::LeftButton, {}, from.toPoint());
    QTest::mouseMove(w, ((from + to) / 2).toPoint());
    QTest::mouseMove(w, to.toPoint());
    QTest::mouseRelease(w, Qt::LeftButton, {}, to.toPoint());
}

} // namespace

TEST_CASE("reader: the paper's top note opens with the PDF")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    auto key = jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key");
    {
        ReaderTab tab(env.lib, qs(key));  // no notes: nothing open
        REQUIRE(tab.findChild<NoteEditor*>());
        CHECK(tab.findChild<NoteEditor*>()->key().isEmpty());
    }
    env.library.createNote(env.lib, "<p>First thoughts</p>", jstr(parent, "key"));
    env.library.createNote(env.lib, "<p>Second thoughts</p>", jstr(parent, "key"));
    ReaderTab tab(env.lib, qs(key));
    tab.resize(1200, 800);
    tab.show();
    QApplication::processEvents();
    QListWidget* notes = nullptr;
    for (auto* l : tab.findChildren<QListWidget*>())
        if (l->count() == 2)
            notes = l;
    REQUIRE(notes);
    auto* editor = tab.findChild<NoteEditor*>();
    CHECK(notes->currentRow() == 0);
    CHECK(editor->key() == notes->item(0)->data(Qt::UserRole).toString());
    CHECK(!tab.findChild<NoteTextEdit*>()->hasFocus());  // the PDF keeps the keyboard
}

TEST_CASE("reader: the paper's info is beside the PDF, next to its notes")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto paper = env.library.createItem(
        env.lib, Json{{"itemType", "journalArticle"},
                      {"title", "Deep learning"},
                      {"date", "2015"},
                      {"creators", Json::array({Json{{"creatorType", "author"}, {"firstName", "Yann"}, {"lastName", "LeCun"}}})}});
    auto key = qs(jstr(env.library.importAttachment(env.lib, file, jstr(paper, "key")), "key"));
    auto tabsOf = [](ReaderTab& tab) { return tab.findChild<QTabWidget*>("readerContextTabs"); };
    auto shows = [](ReaderTab& tab, const QString& text) {
        for (auto* e : tab.findChildren<QLineEdit*>())
            if (e->text() == text)
                return true;
        for (auto* e : tab.findChildren<QPlainTextEdit*>())
            if (e->toPlainText() == text)
                return true;
        return false;
    };
    {
        ReaderTab tab(env.lib, key);  // no notes: Info
        auto* tabs = tabsOf(tab);
        REQUIRE(tabs);
        CHECK(tabs->currentIndex() == 0);
        CHECK(tabs->tabText(0) == "Info");
        CHECK(shows(tab, "Deep learning"));
        CHECK(shows(tab, "LeCun"));
        CHECK(shows(tab, "2015"));
    }
    env.library.createNote(env.lib, "<p>Thoughts</p>", jstr(paper, "key"));
    {
        ReaderTab tab(env.lib, key);  // with a note, too: Info, until Notes is chosen
        auto* tabs = tabsOf(tab);
        CHECK(tabs->currentIndex() == 0);
        tab.show();
        QApplication::processEvents();
        QTest::mouseClick(tabs->tabBar(), Qt::LeftButton, {}, tabs->tabBar()->tabRect(1).center());
        CHECK(tabs->currentIndex() == 1);
    }
    {
        ReaderTab tab(env.lib, key);
        CHECK(tabsOf(tab)->currentIndex() == 1);
    }
}

TEST_CASE("reader: the panels [ and ] show or hide are one choice for every PDF, kept")
{
    app();
    Env env;
    TempDir tmp;
    writeSamplePdf(tmp.path / "paper.pdf");
    auto open = [&] {
        auto paper = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
        auto key = jstr(env.library.importAttachment(env.lib, tmp.path / "paper.pdf", jstr(paper, "key")), "key");
        auto tab = std::make_unique<ReaderTab>(env.lib, qs(key));
        tab->resize(1200, 900);
        tab->show();
        QApplication::processEvents();
        return tab;
    };
    auto left = [](ReaderTab& t) { return t.findChild<AnnotationSidebar*>()->isVisible(); };
    auto right = [](ReaderTab& t) { return t.findChild<QTabWidget*>("readerContextTabs")->isVisible(); };
    auto first = open(), second = open();
    CHECK(left(*first));
    CHECK(right(*first));
    QTest::keyClick(first->view(), Qt::Key_BracketLeft);
    CHECK(!left(*first));
    CHECK(!left(*second));  // the other PDF too
    CHECK(right(*second));
    QTest::keyClick(second->view(), Qt::Key_BracketRight);
    CHECK(!right(*first));
    CHECK(!right(*second));
    auto third = open();  // and one opened now
    CHECK(!left(*third));
    CHECK(!right(*third));
    CHECK(!third->findChild<QAction*>("sideToggle")->isChecked());
    Config again(env.config.path());  // and the next time OurNotes is started
    CHECK(again.get("/reader/leftPanel", true) == Json(false));
    CHECK(again.get("/reader/rightPanel", true) == Json(false));
    QTest::keyClick(third->view(), Qt::Key_BracketLeft);
    CHECK(left(*first));
    CHECK(left(*third));
    CHECK(!right(*first));
    CHECK(Config(env.config.path()).get("/reader/leftPanel", false) == Json(true));
}

TEST_CASE("library: a menu acts on what it was opened for, though a sync brings something while it is open")
{
    app();
    Env env;
    for (auto name : {"A", "B", "C", "D"})
        env.library.createCollection(env.lib, name);
    CollectionTree tree;
    tree.resize(300, 500);
    tree.show();
    tree.reload();
    tree.expandAll();
    QApplication::processEvents();
    auto* row = tree.topLevelItem(0)->child(1);
    REQUIRE(row->text(0) == "B");
    auto at = tree.visualItemRect(row).center();
    bool asked = false;
    QTimer::singleShot(100, [&] {
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        REQUIRE(menu);
        env.library.createCollection(env.lib, "0 from another computer");  // (above all others)
        env.library.notifyRefresh();
        QApplication::processEvents();
        QTimer::singleShot(100, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                asked = box->text().contains("\"B\"") || box->text().contains("B");
                box->button(QMessageBox::Yes)->click();
            }
        });
        for (auto* a : menu->actions())
            if (a->text().startsWith("Delete Collection") && !a->text().contains("and Items")) {
                menu->setActiveAction(a);
                QTest::keyClick(menu, Qt::Key_Return);
                break;
            }
    });
    QContextMenuEvent e(QContextMenuEvent::Mouse, at, tree.viewport()->mapToGlobal(at));
    QApplication::sendEvent(tree.viewport(), &e);
    CHECK(asked);
    std::set<std::string> left;
    for (auto& c : env.library.collections(env.lib))
        left.insert(jstr(c, "name"));
    CHECK(left == std::set<std::string>{"0 from another computer", "A", "C", "D"});
}

TEST_CASE("reader: a PDF filed under no item has no Info or Notes beside it, until it is filed")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto key = jstr(env.library.importAttachment(env.lib, file, ""), "key");
    ReaderTab tab(env.lib, qs(key));
    tab.resize(1200, 900);
    tab.show();
    QApplication::processEvents();
    auto* view = tab.view();
    view->setFocus();
    auto* right = tab.findChild<QTabWidget*>("readerContextTabs");
    auto* toggle = tab.findChild<QAction*>("paneToggle");
    QToolButton* addToNote = nullptr;  // on the bar over selected text
    for (auto* b : view->findChildren<QToolButton*>())
        if (b->toolTip() == "Add to Note")
            addToNote = b;
    REQUIRE(right);
    REQUIRE(toggle);
    REQUIRE(addToNote);
    CHECK(!right->isVisible());
    CHECK(!toggle->isVisible());
    CHECK(addToNote->isHidden());
    for (auto k : {Qt::Key_BracketRight, Qt::Key_N, Qt::Key_I}) {
        QTest::keyClick(view, k);
        CHECK(!right->isVisible());
    }
    CHECK(toggle->isChecked());  // the keys left the toggle as it was

    // dragged onto an item in the library: its Info and notes are there
    auto paper = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Filed at last"}});
    env.library.createNote(env.lib, "<p>About it</p>", jstr(paper, "key"));
    env.library.moveToParent(env.lib, {key}, jstr(paper, "key"));
    REQUIRE(QTest::qWaitFor([&] { return right->isVisible(); }, 2000));
    CHECK(toggle->isVisible());
    CHECK(right->isTabEnabled(0));
    CHECK(!addToNote->isHidden());
    bool shown = false;
    for (auto* e : tab.findChildren<QPlainTextEdit*>())
        shown = shown || e->toPlainText() == "Filed at last";
    for (auto* e : tab.findChildren<QLineEdit*>())
        shown = shown || e->text() == "Filed at last";
    CHECK(shown);
    QListWidget* notes = nullptr;
    for (auto* l : tab.findChildren<QListWidget*>())
        if (l->count() == 1 && l->item(0)->text() == "About it")
            notes = l;
    CHECK(notes);
    QTest::keyClick(view, Qt::Key_BracketRight);
    CHECK(!right->isVisible());
    QTest::keyClick(view, Qt::Key_BracketRight);
    CHECK(right->isVisible());

    // and off it again
    env.library.moveToParent(env.lib, {key}, "");
    REQUIRE(QTest::qWaitFor([&] { return !right->isVisible(); }, 2000));
    CHECK(!toggle->isVisible());
    CHECK(addToNote->isHidden());
}

TEST_CASE("main window: Info or Notes is one choice, for every item and every PDF")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto noted = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "With a note"}});
    env.library.createNote(env.lib, "<p>Thoughts</p>", jstr(noted, "key"));
    auto plain = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Without"}});
    auto notedPdf = qs(jstr(env.library.importAttachment(env.lib, file, jstr(noted, "key")), "key"));
    auto plainPdf = qs(jstr(env.library.importAttachment(env.lib, file, jstr(plain, "key")), "key"));
    MainWindow window;
    window.resize(1400, 800);
    window.show();
    window.openAttachment(env.lib, notedPdf);
    window.openAttachment(env.lib, plainPdf);
    QApplication::processEvents();
    auto* mainTabs = window.findChild<QTabWidget*>("mainTabs");
    std::vector<QTabWidget*> readers;
    for (int i = 1; i < mainTabs->count(); ++i)
        readers.push_back(mainTabs->widget(i)->findChild<QTabWidget*>("readerContextTabs"));
    REQUIRE(readers.size() == 2);
    auto* pane = window.findChild<ItemPane*>();
    auto* library = pane->findChild<QTabWidget*>();
    auto click = [&](QTabWidget* tabs, int index) {  // on the tab bar, in its tab of the window
        for (int i = 0; i < mainTabs->count(); ++i)
            if (mainTabs->widget(i)->isAncestorOf(tabs))
                mainTabs->setCurrentIndex(i);
        QApplication::processEvents();
        QTest::mouseClick(tabs->tabBar(), Qt::LeftButton, {}, tabs->tabBar()->tabRect(index).center());
        QApplication::processEvents();
    };
    auto shown = [&] {
        std::set<int> s{library->currentIndex()};
        for (auto* r : readers)
            s.insert(r->currentIndex());
        return s;
    };
    pane->showItems(env.lib, {qs(jstr(plain, "key"))});
    CHECK(shown() == std::set<int>{0});
    // Notes in one PDF: Notes everywhere, also for the item without notes
    click(readers[0], 1);
    CHECK(shown() == std::set<int>{1});
    for (auto& item : {noted, plain, noted}) {
        pane->showItems(env.lib, {qs(jstr(item, "key"))});
        CHECK(library->currentIndex() == 1);
    }
    // Info in the library: Info everywhere, and for a PDF opened later
    click(library, 0);
    CHECK(shown() == std::set<int>{0});
    CHECK(env.config.get("/ui/itemPaneTab", "").get<std::string>() == "info");
    window.openAttachment(env.lib, notedPdf);  // already open: its tab
    QApplication::processEvents();
    CHECK(readers[0]->currentIndex() == 0);
    // closing a tab leaves the choice as it was
    click(readers[1], 1);
    mainTabs->setCurrentIndex(2);
    QTest::keyClick(&window, Qt::Key_W, Qt::ControlModifier);
    QApplication::processEvents();
    CHECK(mainTabs->count() == 2);
    CHECK(env.config.get("/ui/itemPaneTab", "").get<std::string>() == "notes");
    CHECK(readers[0]->currentIndex() == 1);
    CHECK(library->currentIndex() == 1);
}

TEST_CASE("reader: page thumbnails stay in a grid while their pictures arrive")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "pages.pdf";
    writeManyPagesPdf(file, 12);
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    auto key = jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key");
    ReaderTab tab(env.lib, qs(key));
    tab.resize(1200, 900);
    tab.show();
    QApplication::processEvents();
    int rendered = 0;
    QObject::connect(tab.view(), &PdfView::thumbnailRendered, [&] { ++rendered; });
    QToolButton* show = nullptr;
    for (auto* b : tab.findChildren<QToolButton*>())
        if (b->defaultAction() && b->defaultAction()->text() == "Thumbnails")
            show = b;
    REQUIRE(show);
    show->click();
    QListWidget* list = nullptr;
    for (auto* l : tab.findChildren<QListWidget*>())
        if (l->viewMode() == QListView::IconMode)
            list = l;
    REQUIRE(list);
    REQUIRE(list->count() == 12);
    REQUIRE(QTest::qWaitFor([&] { return rendered == 12; }, 5000));
    QApplication::processEvents();

    // without a resize, no two cells overlap and each has room for a picture
    for (int i = 0; i < list->count(); ++i) {
        QRect a = list->visualRect(list->model()->index(i, 0));
        CHECK(a.width() >= 120);
        CHECK(a.height() >= 160);
        for (int j = i + 1; j < list->count(); ++j)
            CHECK_FALSE(a.intersects(list->visualRect(list->model()->index(j, 0))));
    }
}

TEST_CASE("Shift+wheel scrolls sideways")
{
    app();
    ShiftWheelScrolling::install();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    PdfView view;
    view.resize(500, 600);
    view.open(file);
    view.show();
    view.setZoom(3);  // wider than the view
    QApplication::processEvents();
    auto* h = view.horizontalScrollBar();
    auto* v = view.verticalScrollBar();
    REQUIRE(h->maximum() > 0);
    h->setValue(0);
    v->setValue(0);
    auto wheel = [&](int dy, Qt::KeyboardModifiers mods) {
        QPointF at(200, 200);
        QWheelEvent e(at, view.viewport()->mapToGlobal(at), {}, QPoint(0, dy), Qt::NoButton, mods, Qt::NoScrollPhase,
                      false);
        QApplication::sendEvent(view.viewport(), &e);
    };
    wheel(-120, Qt::ShiftModifier);  // down: to the right
    CHECK(h->value() > 0);
    CHECK(v->value() == 0);
    int right = h->value();
    wheel(120, Qt::ShiftModifier);
    CHECK(h->value() < right);
    wheel(-120, Qt::NoModifier);  // without Shift, down as before
    CHECK(v->value() > 0);
}

TEST_CASE("pdf view: zooming deep into a long document keeps the pages in view")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "long.pdf";
    writeManyPagesPdf(file, 300);
    PdfView view;
    view.resize(900, 900);
    view.open(file);
    view.show();
    view.setDarkPages(false);
    QApplication::processEvents();
    // text on screen: the pages' rendered images, not blank paper
    auto inkShown = [&] {
        auto img = view.viewport()->grab().toImage().convertToFormat(QImage::Format_Grayscale8);
        int ink = 0;
        for (int y = 0; y < img.height(); y += 2)
            for (int x = 0; x < img.width(); x += 2)
                ink += qGray(img.pixel(x, y)) < 80;
        return ink;
    };
    for (int page : {2, 250}) {
        view.goToPage(page);
        REQUIRE(QTest::qWaitFor([&] { return inkShown() > 50; }, 10000));
        QPointF centre(view.viewport()->width() / 2.0, view.viewport()->height() / 2.0);
        for (double factor : {1.25, 0.8, 0.8, 1.6}) {
            view.setZoom(view.zoom() * factor, centre);
            // drawn before any new render can arrive: the old images, scaled
            INFO("page " << page << ", zoom x" << factor);
            CHECK(inkShown() > 20);
            CHECK(std::abs(view.currentPage() - page) <= 1);
            REQUIRE(QTest::qWaitFor([&] { return inkShown() > 50; }, 10000));
        }
    }
}

TEST_CASE("pdf view: pages are drawn pixel for pixel, not resampled")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    PdfView view;
    view.resize(801, 700);
    view.open(file);
    view.show();
    QPointF origin;
    for (double zoom : {0.71, 0.73, 0.77, 0.79, 0.83}) {  // a centred page whose edges fall between pixels
        view.setZoom(zoom);
        QApplication::processEvents();
        origin = view.pageToViewport(0, {0, 0});
        if (std::abs(origin.x() - std::round(origin.x())) > 0.2)
            break;
    }
    REQUIRE(std::abs(origin.x() - std::round(origin.x())) > 0.2);
    double scale = view.pageToViewport(0, {1, 0}).x() - origin.x();
    double dpr = view.devicePixelRatioF();
    auto r = view.document()->render(0, (float)(scale * dpr));
    QImage page = QImage(r.pixels.data(), r.width, r.height, r.stride, QImage::Format_RGB888).copy();
    QPoint at(std::lround(origin.x() * dpr), std::lround(origin.y() * dpr));

    int differing = -1;
    auto compare = [&] {
        auto shot = view.viewport()->grab().toImage().convertToFormat(QImage::Format_RGB888);
        int w = std::min(page.width(), shot.width() - at.x()), h = std::min(page.height(), shot.height() - at.y());
        differing = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                differing += shot.pixel(at.x() + x, at.y() + y) != page.pixel(x, y);
        return differing == 0;
    };
    CHECK(QTest::qWaitFor(compare, 3000));
    CHECK(differing == 0);
}

TEST_CASE("pdf view: highlight, note and ink tools create Zotero-style annotations")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    PdfView view;
    view.resize(800, 1000);
    view.open(file);
    view.show();
    QApplication::processEvents();

    std::vector<Json> created;
    QObject::connect(&view, &PdfView::annotationCreated, [&](const Json& d) { created.push_back(d); });

    view.setTool(ReaderTool::Highlight);
    drag(view.viewport(), charCenter(view, 0), charCenter(view, 10));  // "Hello World"
    REQUIRE(created.size() == 1);
    CHECK(created[0]["annotationType"] == "highlight");
    CHECK(created[0]["annotationText"] == "Hello World");
    CHECK(created[0]["annotationPageLabel"] == "1");
    auto rect = created[0]["annotationPosition"]["rects"][0];
    CHECK(rect[0].get<double>() == doctest::Approx(72).epsilon(0.02));  // PDF user space, origin bottom-left
    CHECK(rect[1].get<double>() > 680);
    CHECK(rect[3].get<double>() < 730);
    CHECK(jstr(created[0], "annotationSortIndex").substr(0, 6) == "00000|");

    view.setTool(ReaderTool::Note);
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, view.pageToViewport(0, {300, 400}).toPoint());
    REQUIRE(created.size() == 2);
    CHECK(created[1]["annotationType"] == "note");
    auto nr = created[1]["annotationPosition"]["rects"][0];
    CHECK(nr[2].get<double>() - nr[0].get<double>() == doctest::Approx(22));

    view.setTool(ReaderTool::Ink);
    drag(view.viewport(), view.pageToViewport(0, {100, 500}), view.pageToViewport(0, {200, 560}));
    REQUIRE(created.size() == 3);
    CHECK(created[2]["annotationType"] == "ink");
    CHECK(created[2]["annotationPosition"]["paths"][0].size() >= 4);

    view.setInkMode(InkMode::Line);
    drag(view.viewport(), view.pageToViewport(0, {120, 480}), view.pageToViewport(0, {220, 480}));
    REQUIRE(created.size() == 4);
    CHECK(created[3]["annotationType"] == "ink");
    CHECK(created[3]["annotationPosition"]["paths"].size() == 1);
    CHECK(created[3]["annotationPosition"]["paths"][0].size() == 4);

    view.setInkMode(InkMode::Arrow);
    drag(view.viewport(), view.pageToViewport(0, {120, 440}), view.pageToViewport(0, {220, 440}));
    REQUIRE(created.size() == 5);
    CHECK(created[4]["annotationType"] == "ink");
    CHECK(created[4]["annotationPosition"]["paths"].size() == 3);
    CHECK(created[4]["annotationPosition"]["paths"][0].size() == 4);
    CHECK(created[4]["annotationPosition"]["paths"][1].size() == 4);
    CHECK(created[4]["annotationPosition"]["paths"][2].size() == 4);
}

TEST_CASE("pdf view: a straight line and an arrow are erased where they are rubbed, and end on the page")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);  // (612 by 792 points)
    PdfView view;
    view.resize(1400, 1000);
    view.open(file);
    view.show();
    QApplication::processEvents();
    view.fitPage();  // (room beside it)
    std::vector<Json> now;
    std::vector<QString> deleted;
    QObject::connect(&view, &PdfView::annotationCreated, [&](const Json& d) { now = {d}; });
    QObject::connect(&view, &PdfView::annotationChanged, [&](const Json& d) { now = {d}; view.setAnnotations(now); });
    QObject::connect(&view, &PdfView::annotationDeleted, [&](const QString& key) { deleted.push_back(key); });
    auto at = [&](double x, double y) { return view.pageToViewport(0, {x, y}); };
    auto paths = [&] { return now.at(0)["annotationPosition"]["paths"]; };
    auto make = [&](InkMode mode, QPointF from, QPointF to) {
        now.clear();
        view.setAnnotations({});
        view.setTool(ReaderTool::Ink);
        view.setInkMode(mode);
        drag(view.viewport(), from, to);
        REQUIRE(now.size() == 1);
        view.setAnnotations(now);
        view.setTool(ReaderTool::Eraser);
    };

    // across its middle, at once (the mouse is seen on either side of it, not on it): two lines are left
    make(InkMode::Line, at(100, 400), at(400, 400));
    drag(view.viewport(), at(250, 340), at(250, 480));
    REQUIRE(paths().size() == 2);
    CHECK(paths()[0][0].get<double>() == doctest::Approx(100).epsilon(0.02));
    CHECK(paths()[0][2].get<double>() == doctest::Approx(242).epsilon(0.01));
    CHECK(paths()[1][0].get<double>() == doctest::Approx(258).epsilon(0.01));
    CHECK(paths()[1][2].get<double>() == doctest::Approx(400).epsilon(0.01));
    // at one end: shorter, not gone
    make(InkMode::Line, at(100, 400), at(400, 400));
    drag(view.viewport(), at(400, 380), at(400, 420));
    REQUIRE(paths().size() == 1);
    CHECK(paths()[0][0].get<double>() == doctest::Approx(100).epsilon(0.02));
    CHECK(paths()[0][2].get<double>() == doctest::Approx(392).epsilon(0.01));
    // beside it: as it was
    drag(view.viewport(), at(200, 430), at(300, 430));
    CHECK(paths().size() == 1);
    // an arrow's tail: the rest of its shaft and its head stay
    make(InkMode::Arrow, at(100, 400), at(400, 400));
    drag(view.viewport(), at(100, 380), at(100, 420));
    REQUIRE(paths().size() == 3);
    CHECK(paths()[0][0].get<double>() == doctest::Approx(108).epsilon(0.01));
    CHECK(deleted.empty());
    // all along it: gone
    drag(view.viewport(), at(90, 400), at(410, 400));
    CHECK(deleted.size() == 1);

    // drawn on beside the page or below it, it ends at the page's edge, with its head
    for (QPointF to : {at(700, 400), at(300, 830)}) {
        make(InkMode::Arrow, at(300, 400), to);
        REQUIRE(paths().size() == 3);
        for (auto& path : paths())
            for (size_t i = 0; i < path.size(); i += 2) {
                CHECK(path[i].get<double>() <= 612.01);
                CHECK(path[i + 1].get<double>() >= -0.01);
            }
    }
}

TEST_CASE("pdf view: an annotation with a comment shows a badge, and clicking it selects the annotation")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    PdfView view;
    view.resize(800, 1000);
    view.open(file);
    view.show();
    QApplication::processEvents();

    auto annotation = [](const char* key, const char* type, const char* color, const char* comment, Json rect) {
        return Json{{"key", key},
                    {"annotationType", type},
                    {"annotationColor", color},
                    {"annotationComment", comment},
                    {"annotationPosition", Json{{"pageIndex", 0}, {"rects", Json::array({rect})}}}};
    };
    auto withComments = [&](bool comments) {
        auto c = [&](const char* text) { return comments ? text : ""; };
        return std::vector<Json>{annotation("HIGHLIT1", "highlight", "#ffd400", c("Why?"), {72, 690, 160, 710}),
                                 annotation("PLAINHL1", "highlight", "#ffd400", "", {72, 600, 160, 620}),
                                 annotation("AREABOX1", "image", "#2ea8e5", c("A figure"), {300, 300, 400, 400}),
                                 annotation("STICKYN1", "note", "#ff6666", c("A note"), {300, 500, 322, 522})};
    };
    view.setAnnotations(withComments(true));
    QApplication::processEvents();
    QRectF badge = view.commentBadgeRect("HIGHLIT1");
    REQUIRE(!badge.isEmpty());
    CHECK(!view.commentBadgeRect("AREABOX1").isEmpty());
    CHECK(view.commentBadgeRect("PLAINHL1").isEmpty());  // no comment
    CHECK(view.commentBadgeRect("STICKYN1").isEmpty());  // a sticky note shows its comment already
    CHECK(view.viewport()->rect().contains(badge.toRect()));
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        view.viewport()->grab().save(dir + "/comment-badges.png");

    // the badge is drawn: the spot looks different without the comment
    QImage shown = view.viewport()->grab(badge.toAlignedRect()).toImage();
    view.setAnnotations(withComments(false));
    QApplication::processEvents();
    CHECK(view.commentBadgeRect("HIGHLIT1").isEmpty());
    QImage hidden = view.viewport()->grab(badge.toAlignedRect()).toImage();
    CHECK(shown != hidden);

    view.setAnnotations(withComments(true));
    QStringList selected;
    QObject::connect(&view, &PdfView::annotationSelected, [&](const QString& key) { selected << key; });
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, view.commentBadgeRect("AREABOX1").center().toPoint());
    CHECK(selected == QStringList{"AREABOX1"});
    CHECK(view.selectedAnnotation() == "AREABOX1");
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, badge.center().toPoint());
    CHECK(view.selectedAnnotation() == "HIGHLIT1");
}

TEST_CASE("pdf view: area annotations resize from the handles on their edges and corners, and move by the rest of their line")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    PdfView view;
    view.resize(800, 1000);
    view.open(file);
    view.show();
    QApplication::processEvents();
    std::vector<Json> created, changed;
    QObject::connect(&view, &PdfView::annotationCreated, [&](const Json& d) { created.push_back(d); });
    QObject::connect(&view, &PdfView::annotationChanged, [&](const Json& d) {
        changed.push_back(d);
        view.setAnnotations({d});  // as the library does after saving
    });
    view.setTool(ReaderTool::Area);
    drag(view.viewport(), view.pageToViewport(0, {200, 300}), view.pageToViewport(0, {400, 450}));
    REQUIRE(created.size() == 1);
    REQUIRE(created[0]["annotationType"] == "image");
    view.setAnnotations(created);
    view.setTool(ReaderTool::Select);
    view.selectAnnotation({}, false);  // nothing selected: the frame alone can be grabbed

    // [x1, y1, x2, y2] in PDF coordinates (y up: y2 is the top edge)
    auto box = [](const Json& d) {
        auto r = d["annotationPosition"]["rects"][0];
        return std::array<double, 4>{r[0].get<double>(), r[1].get<double>(), r[2].get<double>(), r[3].get<double>()};
    };
    auto at = [&](double x, double y) { return view.pageToViewport(0, {x, y}); };
    auto cursorAt = [&](double x, double y) {
        QTest::mouseMove(view.viewport(), at(x, y).toPoint());
        return view.viewport()->cursor().shape();
    };
    auto start = box(created[0]);

    // the top edge: vertical resize cursor, and only the top moves
    CHECK(cursorAt(300, 300) == Qt::SizeVerCursor);
    drag(view.viewport(), at(300, 300), at(300, 250));
    REQUIRE(changed.size() == 1);
    auto r = box(changed.back());
    CHECK(r[3] == doctest::Approx(start[3] + 50).epsilon(0.005));
    CHECK(r[1] == doctest::Approx(start[1]).epsilon(0.005));
    CHECK(r[0] == doctest::Approx(start[0]).epsilon(0.005));
    CHECK(r[2] == doctest::Approx(start[2]).epsilon(0.005));

    // the left edge
    CHECK(cursorAt(200, 350) == Qt::SizeHorCursor);
    drag(view.viewport(), at(200, 350), at(150, 350));
    REQUIRE(changed.size() == 2);
    r = box(changed.back());
    CHECK(r[0] == doctest::Approx(start[0] - 50).epsilon(0.005));
    CHECK(r[2] == doctest::Approx(start[2]).epsilon(0.005));

    // the bottom-right corner moves two edges
    CHECK(cursorAt(400, 450) == Qt::SizeFDiagCursor);
    CHECK(cursorAt(150, 450) == Qt::SizeBDiagCursor);
    drag(view.viewport(), at(400, 450), at(440, 480));
    REQUIRE(changed.size() == 3);
    r = box(changed.back());
    CHECK(r[2] == doctest::Approx(start[2] + 40).epsilon(0.005));
    CHECK(r[1] == doctest::Approx(start[1] - 30).epsilon(0.005));
    CHECK(r[3] == doctest::Approx(start[3] + 50).epsilon(0.005));

    // between the handles, dragging its line moves the whole box
    auto before = box(changed.back());
    double cx = (before[0] + before[2]) / 2, cy = 792 - (before[1] + before[3]) / 2;
    CHECK(cursorAt(cx, 792 - before[1]) == Qt::SizeVerCursor);
    CHECK(cursorAt(cx + 60, 792 - before[1]) == Qt::SizeAllCursor);
    CHECK(cursorAt(before[0], cy + 40) == Qt::SizeAllCursor);
    drag(view.viewport(), at(cx + 60, 792 - before[1]), at(cx + 80, 792 - before[1] + 10));
    REQUIRE(changed.size() == 4);
    r = box(changed.back());
    CHECK(r[0] - before[0] == doctest::Approx(20).epsilon(0.05));
    CHECK(r[2] - before[2] == doctest::Approx(20).epsilon(0.05));
    CHECK(r[3] - before[3] == doctest::Approx(-10).epsilon(0.05));

    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty()) {
        view.selectAnnotation(qs(jstr(changed.back(), "key")), false);
        view.viewport()->grab().save(dir + "/area-handles.png");
    }

    // an edge cannot be dragged past the opposite one
    double left = r[0], right = r[2], mid = 792 - (r[1] + r[3]) / 2;
    drag(view.viewport(), at(left, mid), at(right + 200, mid));
    r = box(changed.back());
    CHECK(r[0] < r[2]);
    CHECK(r[2] == doctest::Approx(right).epsilon(0.005));
}

TEST_CASE("pdf view: only an area's line is its own; inside it the page's text and marks are as without it")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    PdfView view;
    view.resize(800, 1000);
    view.open(file);
    view.show();
    QApplication::processEvents();
    auto annotation = [](const char* key, const char* type, const char* comment, Json rect) {
        return Json{{"key", key}, {"annotationType", type}, {"annotationColor", "#a28ae5"}, {"annotationComment", comment},
                    {"annotationPosition", Json{{"pageIndex", 0}, {"rects", Json::array({rect})}}}};
    };
    // around both lines of text (from the top, y 60 to 145), its left side 8 points before them
    auto frame = annotation("AREABOX1", "image", "Both lines", {64, 647, 420, 732});
    view.setAnnotations({frame});
    int changed = 0;
    QObject::connect(&view, &PdfView::annotationChanged, [&](const Json&) { ++changed; });
    auto at = [&](double x, double y) { return view.pageToViewport(0, {x, y}).toPoint(); };
    auto cursorAt = [&](QPoint pos) {
        QTest::mouseMove(view.viewport(), pos);
        return view.viewport()->cursor().shape();
    };

    // inside: text is selected, by a drag and by two clicks, also with the area selected
    for (bool chosen : {false, true}) {
        CAPTURE(chosen);
        view.selectAnnotation(chosen ? "AREABOX1" : "", false);
        CHECK(cursorAt(charCenter(view, 4).toPoint()) == Qt::IBeamCursor);
        CHECK(cursorAt(at(400, 100)) == Qt::ArrowCursor);
        drag(view.viewport(), charCenter(view, 0), charCenter(view, 10));
        CHECK(view.selectedText().startsWith("Hello Worl"));
        CHECK(view.selectedAnnotation().isEmpty());
        view.selectAnnotation(chosen ? "AREABOX1" : "", false);
        QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, at(400, 100));  // (off the text)
        CHECK(view.selectedAnnotation().isEmpty());
    }
    auto twice = [&](QPoint pos) {
        QTest::mouseDClick(view.viewport(), Qt::LeftButton, {}, pos);
        QTest::mouseRelease(view.viewport(), Qt::LeftButton, {}, pos);  // (QTest leaves it pressed)
    };
    twice(charCenter(view, 1).toPoint());
    CHECK(view.selectedText().trimmed() == "Hello");
    CHECK(view.selectedAnnotation().isEmpty());
    CHECK(changed == 0);

    // a comment is shown at the line (and at its sign), not over the text inside
    auto* bubble = view.commentBubble();
    QTest::mouseMove(view.viewport(), charCenter(view, 4).toPoint());
    QTest::qWait(700);
    CHECK(!bubble->isVisible());
    QTest::mouseMove(view.viewport(), at(130, 60));
    CHECK(QTest::qWaitFor([&] { return bubble->isVisible(); }, 2000));

    // the line, from a few pixels to either side of it: selected, then its comment edited, also at a handle
    for (QPoint by : {QPoint(0, 0), QPoint(0, 3), QPoint(0, -5)}) {
        CAPTURE(by.y());
        view.selectAnnotation("", false);
        QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, at(130, 60) + by);
        CHECK(view.selectedAnnotation() == "AREABOX1");
        CHECK(!bubble->isEditing());
    }
    for (QPoint on : {at(130, 60), at(242, 60)}) {
        QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, on);
        CHECK(bubble->isEditing());
        QTest::keyClick(bubble->editor(), Qt::Key_Escape);
    }
    twice(at(130, 60));
    CHECK(bubble->isEditing());
    CHECK(!view.hasTextSelection());
    QTest::keyClick(bubble->editor(), Qt::Key_Escape);
    CHECK(changed == 0);

    // a highlight inside, though older than the area, is clicked; also right beside the line
    view.setAnnotations({annotation("HIGHLIT1", "highlight", "", {66, 690, 160, 731}), frame});
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, at(100, 85));
    CHECK(view.selectedAnnotation() == "HIGHLIT1");
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, at(130, 60) + QPoint(0, 4));
    CHECK(view.selectedAnnotation() == "HIGHLIT1");
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, at(130, 60));
    CHECK(view.selectedAnnotation() == "AREABOX1");

    // of an area as low as a line of text, the middle is the page's
    view.setAnnotations({annotation("AREABOX1", "image", "", {70, 694, 200, 706})});
    view.selectAnnotation("", false);
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, at(100, 92));
    CHECK(view.selectedAnnotation().isEmpty());
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, at(100, 98));
    CHECK(view.selectedAnnotation() == "AREABOX1");
}

TEST_CASE("pdf view: an underline is clicked on its line; the words over it are selected as any")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    PdfView view;
    view.resize(800, 1000);
    view.open(file);
    view.show();
    QApplication::processEvents();
    std::vector<Json> made;
    QObject::connect(&view, &PdfView::annotationCreated, [&](const Json& d) { made.push_back(d); });
    view.setTool(ReaderTool::Underline);
    drag(view.viewport(), charCenter(view, 0), charCenter(view, 10));  // "Hello World"
    REQUIRE(made.size() == 1);
    auto underline = made[0];
    underline["annotationComment"] = "a greeting";
    const auto key = qs(jstr(underline, "key"));
    view.setTool(ReaderTool::Select);
    auto cursorAt = [&](QPointF pos) {
        QTest::mouseMove(view.viewport(), pos.toPoint());
        return view.viewport()->cursor().shape();
    };
    auto click = [&](QPointF pos) {
        QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, pos.toPoint());
        return view.selectedAnnotation();
    };
    for (double width : {1.0, 2.0, 4.0}) {
        CAPTURE(width);
        schema::setLineWidth(&underline, width);
        view.setAnnotations({underline});
        view.selectAnnotation("", false);
        // where its line is drawn (view pixels), under the fifth letter
        auto r = underline["annotationPosition"]["rects"][0];
        const double foot = view.pageToViewport(0, {0, 792 - r[1].get<double>()}).y();
        const double high = foot - view.pageToViewport(0, {0, 792 - r[3].get<double>()}).y();
        const QPointF letter = charCenter(view, 4), line(letter.x(), foot - high * 0.045);

        // the words: selected by a drag, by two clicks, and from low in them, just over the line
        CHECK(cursorAt(letter) == Qt::IBeamCursor);
        CHECK(click(letter).isEmpty());
        drag(view.viewport(), charCenter(view, 2), charCenter(view, 8));
        CHECK(view.selectedText() == "llo Wor");
        drag(view.viewport(), charCenter(view, 2) + QPointF(0, high * 0.15), charCenter(view, 8));
        CHECK(view.selectedText() == "llo Wor");
        CHECK(view.selectedAnnotation().isEmpty());
        QTest::mouseDClick(view.viewport(), Qt::LeftButton, {}, letter.toPoint());
        QTest::mouseRelease(view.viewport(), Qt::LeftButton, {}, letter.toPoint());
        CHECK(view.selectedText().trimmed() == "Hello");

        // the line: a pixel or two off it too; the line of text below is none of it
        CHECK(click(line + QPointF(0, high)).isEmpty());
        CHECK(cursorAt(line) == Qt::PointingHandCursor);
        for (double off : {0.0, -2.0, 2.0}) {
            CAPTURE(off);
            view.selectAnnotation("", false);
            CHECK(click(line + QPointF(0, off)) == key);
        }
        CHECK(!view.hasTextSelection());
        // again: its comment is edited
        CHECK(click(line) == key);
        CHECK(view.commentBubble()->isEditing());
        QTest::keyClick(view.commentBubble()->editor(), Qt::Key_Escape);
    }

    // its comment is shown over the words as well
    view.selectAnnotation("", false);
    QTest::mouseMove(view.viewport(), view.pageToViewport(0, {300, 400}).toPoint());
    CHECK(QTest::qWaitFor([&] { return !view.commentBubble()->isVisible(); }, 2000));
    QTest::mouseMove(view.viewport(), charCenter(view, 4).toPoint());
    CHECK(QTest::qWaitFor([&] { return view.commentBubble()->isVisible(); }, 2000));

    // the same words highlighted afterwards: each is clicked where it is
    Json highlight = underline;
    highlight["key"] = "HIGHLIT1";
    highlight["annotationType"] = "highlight";
    highlight["annotationComment"] = "";
    view.setAnnotations({underline, highlight});
    auto r = underline["annotationPosition"]["rects"][0];
    const double foot = view.pageToViewport(0, {0, 792 - r[1].get<double>()}).y();
    CHECK(click(charCenter(view, 4)) == "HIGHLIT1");
    CHECK(click(QPointF(charCenter(view, 4).x(), foot - 1)) == key);

    // its menu: from the words while none are selected, else what is selected is meant
    view.setAnnotations({underline});
    auto menuAt = [&](QPointF where) {
        bool its = false;
        QTimer::singleShot(0, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            REQUIRE(menu);
            its = menu->findChild<QMenu*>("lineWidths");
            menu->close();
        });
        QContextMenuEvent e(QContextMenuEvent::Mouse, where.toPoint(), view.viewport()->mapToGlobal(where.toPoint()));
        QApplication::sendEvent(view.viewport(), &e);
        return its;
    };
    click(view.pageToViewport(0, {300, 400}));
    CHECK(menuAt(charCenter(view, 4)));
    drag(view.viewport(), charCenter(view, 2), charCenter(view, 8));
    REQUIRE(view.hasTextSelection());
    CHECK_FALSE(menuAt(charCenter(view, 4)));
    CHECK(view.hasTextSelection());
}

TEST_CASE("pdf view: a text box holds its text, stays on the page, and is taken hold of beside it")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);  // (612 by 792 points)
    PdfView view;
    view.resize(1400, 1000);
    view.open(file);
    view.show();
    QApplication::processEvents();
    view.fitPage();  // (room beside it)
    std::vector<Json> changed;
    QObject::connect(&view, &PdfView::annotationChanged, [&](const Json& d) {
        changed.push_back(d);
        view.setAnnotations({d});
    });
    auto textBox = [](std::array<double, 4> r, const std::string& text) {
        return Json{{"key", "TEXT2345"}, {"itemType", "annotation"}, {"annotationType", "text"}, {"annotationColor", "#ff6666"},
                    {"annotationComment", text},
                    {"annotationPosition", Json{{"pageIndex", 0}, {"fontSize", 14}, {"rotation", 0}, {"rects", Json::array({r})}}}};
    };
    auto box = [](const Json& d) {
        auto r = d["annotationPosition"]["rects"][0];
        return std::array<double, 4>{r[0].get<double>(), r[1].get<double>(), r[2].get<double>(), r[3].get<double>()};
    };
    auto at = [&](double x, double y) { return view.pageToViewport(0, {x, y}); };

    // one that reaches beside the page (x 400 to 700; from its top, y 200 to 230)
    view.setAnnotations({textBox({400, 562, 700, 592}, "asaddasd")});
    REQUIRE(at(700, 215).x() < view.viewport()->width());
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, at(660, 215).toPoint());  // (selected out there)
    QTest::mouseMove(view.viewport(), at(680, 215).toPoint());
    CHECK(view.viewport()->cursor().shape() == Qt::SizeAllCursor);
    QTest::mouseMove(view.viewport(), at(700, 215).toPoint());
    CHECK(view.viewport()->cursor().shape() == Qt::SizeHorCursor);
    QTest::mouseMove(view.viewport(), at(700, 200).toPoint());
    CHECK(view.viewport()->cursor().shape() == Qt::SizeBDiagCursor);
    // its corner and its edge out there are dragged; no farther out than it is, and back onto the page
    drag(view.viewport(), at(700, 200), at(740, 200));
    CHECK(changed.empty());
    drag(view.viewport(), at(700, 215), at(740, 215));
    CHECK(changed.empty());
    drag(view.viewport(), at(700, 215), at(550, 215));
    REQUIRE(changed.size() == 1);
    CHECK(box(changed.back())[2] == doctest::Approx(550).epsilon(0.005));
    CHECK(box(changed.back())[3] == doctest::Approx(592).epsilon(0.005));
    CHECK(changed.back()["annotationPosition"]["fontSize"] == 14);
    // on the page now, it is neither moved nor made larger past the page's edges
    drag(view.viewport(), at(450, 210), at(800, 210));
    REQUIRE(changed.size() == 2);
    CHECK(box(changed.back())[2] == doctest::Approx(612).epsilon(0.002));
    CHECK(box(changed.back())[2] - box(changed.back())[0] == doctest::Approx(150).epsilon(0.01));
    drag(view.viewport(), at(462, 210), at(300, 210));
    REQUIRE(changed.size() == 3);
    drag(view.viewport(), at(612, 210), at(680, 210));
    CHECK(changed.size() == 3);

    // narrower than its word, the box grows in height, and nothing is drawn beside it
    changed.clear();
    view.setAnnotations({textBox({100, 562, 300, 592}, "shshxjsjsshshxjsjs")});
    view.selectAnnotation("TEXT2345", false);
    drag(view.viewport(), at(300, 215), at(150, 215));
    REQUIRE(changed.size() == 1);
    auto r = box(changed.back());
    CHECK(r[2] == doctest::Approx(150).epsilon(0.01));
    CHECK(r[3] == doctest::Approx(592).epsilon(0.005));
    CHECK(r[3] - r[1] > 45);  // (three lines and more)
    view.selectAnnotation({}, false);
    QApplication::processEvents();
    auto image = view.viewport()->grab().toImage();
    auto red = [&](QRectF part) {
        int n = 0;
        QRectF v(at(part.left(), part.top()), at(part.right(), part.bottom()));
        for (int y = int(v.top()); y < int(v.bottom()); ++y)
            for (int x = int(v.left()); x < int(v.right()); ++x) {
                QColor c = image.pixelColor(QPoint(x, y) * image.devicePixelRatio());
                n += c.red() > 200 && c.green() < 170 && c.blue() < 170;
            }
        return n;
    };
    CHECK(red(QRectF(100, 200, 52, r[3] - r[1])) > 50);
    CHECK(red(QRectF(154, 200, 300, 200)) == 0);
    CHECK(red(QRectF(90, 200 + r[3] - r[1] + 2, 400, 200)) == 0);
}

TEST_CASE("pdf view: a text box is made smaller and larger with its text, by a corner or from its menu")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);  // (612 by 792 points)
    PdfView view;
    view.resize(1400, 1000);
    view.open(file);
    view.show();
    QApplication::processEvents();
    view.fitPage();
    std::vector<Json> changed, created;
    QObject::connect(&view, &PdfView::annotationChanged, [&](const Json& d) {
        changed.push_back(d);
        view.setAnnotations({d});
    });
    QObject::connect(&view, &PdfView::annotationCreated, [&](const Json& d) { created.push_back(d); });
    auto at = [&](double x, double y) { return view.pageToViewport(0, {x, y}); };
    struct Shown {
        double left, top, width, height, size;  // from the page's top
    };
    auto shown = [](const Json& d) {
        auto& pos = d["annotationPosition"];
        auto r = pos["rects"][0].get<std::vector<double>>();
        return Shown{r[0], 792 - r[3], r[2] - r[0], r[3] - r[1], pos["fontSize"].get<double>()};
    };
    // x 100 to 300, from the page's top 200 to 260
    const Json first{{"key", "TEXT2345"}, {"itemType", "annotation"}, {"annotationType", "text"}, {"annotationColor", "#ff6666"},
                     {"annotationComment", "in this horizon all of the actions are given in one frame"},
                     {"annotationPosition", Json{{"pageIndex", 0}, {"fontSize", 14}, {"rotation", 0},
                                                 {"rects", Json::array({Json::array({100, 532, 300, 592})})}}}};
    auto start = [&] {
        changed.clear();
        view.setAnnotations({first});
        view.selectAnnotation("TEXT2345", false);
    };

    // the lower right corner, to half way: the text is half as large, and stands at the same upper left
    start();
    drag(view.viewport(), at(300, 260), at(200, 230));
    REQUIRE(changed.size() == 1);
    auto now = shown(changed.back());
    CHECK(now.size == doctest::Approx(7).epsilon(0.08));
    CHECK(now.width == doctest::Approx(200 * now.size / 14).epsilon(0.01));
    CHECK(now.left == doctest::Approx(100).epsilon(0.005));
    CHECK(now.top == doctest::Approx(200).epsilon(0.005));
    CHECK(now.height < 36);
    // the upper left one, outwards: larger, and the lower right stays
    start();
    drag(view.viewport(), at(100, 200), at(50, 185));
    REQUIRE(changed.size() == 1);
    now = shown(changed.back());
    CHECK(now.size == doctest::Approx(17.5).epsilon(0.04));
    CHECK(now.left + now.width == doctest::Approx(300).epsilon(0.005));
    CHECK(now.top + now.height == doctest::Approx(260).epsilon(0.01));
    // not larger than the page has room for, and never too small to be taken hold of again
    start();
    drag(view.viewport(), at(300, 260), at(900, 420));
    REQUIRE(changed.size() == 1);
    now = shown(changed.back());
    CHECK(now.left + now.width <= 612.5);
    CHECK(now.size > 30);
    start();
    drag(view.viewport(), at(300, 260), at(60, 150));
    REQUIRE(changed.size() == 1);
    CHECK(shown(changed.back()).size == 4);
    // by an edge, its lines are shorter and the text is as large as it was
    start();
    drag(view.viewport(), at(300, 230), at(200, 230));
    REQUIRE(changed.size() == 1);
    CHECK(shown(changed.back()).size == 14);
    CHECK(shown(changed.back()).width == doctest::Approx(100).epsilon(0.01));

    // from its menu
    auto choose = [&](const QString& size, QPointF where) {
        QStringList offered;
        QString current;
        QTimer::singleShot(0, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            REQUIRE(menu);
            auto* sizes = menu->findChild<QMenu*>("textSizes");
            REQUIRE(sizes);
            for (auto* a : sizes->actions()) {
                offered << a->text();
                if (a->isChecked())
                    current += a->text();
            }
            for (auto* a : sizes->actions())
                if (a->text() == size)
                    a->trigger();
            menu->close();
        });
        QContextMenuEvent e(QContextMenuEvent::Mouse, where.toPoint(), view.viewport()->mapToGlobal(where.toPoint()));
        QApplication::sendEvent(view.viewport(), &e);
        CHECK(offered.size() >= 16);
        return current;
    };
    start();
    CHECK(choose("9", at(150, 215)) == "14");
    REQUIRE(changed.size() == 1);
    now = shown(changed.back());
    CHECK(now.size == 9);
    CHECK(now.width == doctest::Approx(200 * 9 / 14.0).epsilon(0.01));
    CHECK(now.left == doctest::Approx(100).epsilon(0.005));
    CHECK(now.top == doctest::Approx(200).epsilon(0.005));
    CHECK(choose("14", at(110, 205)) == "9");  // and back: as it was
    now = shown(changed.back());
    CHECK(now.size == 14);
    CHECK(now.width == doctest::Approx(200).epsilon(0.01));
    CHECK(now.height == doctest::Approx(60).epsilon(0.1));

    // a new one is as large as the page's text, or as the one put in or changed last
    view.setTool(ReaderTool::Text);
    view.setAnnotations({});
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, at(100, 400).toPoint());
    REQUIRE(created.size() == 1);
    CHECK(shown(created.back()).size == view.document()->newTextSize(0, {}));
    auto older = first, newer = first;
    older["dateModified"] = "2026-01-01T00:00:00Z";
    newer["dateModified"] = "2026-02-01T00:00:00Z";
    newer["key"] = "TEXT2346";
    newer["annotationPosition"]["fontSize"] = 8.5;
    view.setAnnotations({newer, older});
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, at(100, 500).toPoint());
    REQUIRE(created.size() == 2);
    CHECK(shown(created.back()).size == 8.5);
}

TEST_CASE("pdf view: double-click selects a word")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    PdfView view;
    view.resize(800, 1000);
    view.open(file);
    view.show();
    QApplication::processEvents();
    QTest::mouseDClick(view.viewport(), Qt::LeftButton, {}, charCenter(view, 8).toPoint());
    CHECK(view.selectedText() == "World");
}

TEST_CASE("reader: PDF pages follow dark mode")
{
    app();
    Env env;
    // paper becomes dark, ink light, and colours keep their hue
    QImage img(3, 1, QImage::Format_RGB888);
    img.setPixelColor(0, 0, Qt::white);
    img.setPixelColor(1, 0, Qt::black);
    img.setPixelColor(2, 0, QColor(220, 30, 30));
    darkenPage(img);
    CHECK(img.pixelColor(0, 0) == darkPageColor());
    CHECK(img.pixelColor(1, 0).lightness() > 200);
    CHECK(img.pixelColor(2, 0).red() > img.pixelColor(2, 0).green() + 80);

    // pictures keep their colours on a dark page
    {
        TempDir pics;
        writeImagePdf(pics.path / "image.pdf");
        auto doc = pdf::Document::open(pics.path / "image.pdf");
        auto rendered = doc->render(0, 1);
        QImage page = QImage(rendered.pixels.data(), rendered.width, rendered.height, rendered.stride,
                             QImage::Format_RGB888)
                          .copy();
        darkenPage(page, doc->imageRects(0), 1, doc->pageSize(0));
        CHECK(page.pixelColor(122, 242) == QColor(255, 0, 0));  // the middle of the picture
        CHECK(page.pixelColor(400, 400) == darkPageColor());    // paper
        // an image as large as the page (a scan) is recoloured like text
        QImage scan(100, 100, QImage::Format_RGB888);
        scan.fill(Qt::white);
        darkenPage(scan, {pdf::Rect{0, 0, 100, 100}}, 1, pdf::Size{100, 100});
        CHECK(scan.pixelColor(50, 50) == darkPageColor());
    }

    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    auto key = jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key");
    applyAppearance(Appearance::Light);
    ReaderTab tab(env.lib, qs(key));
    tab.resize(1200, 900);
    tab.show();
    auto* view = tab.view();
    auto paper = [&] {  // a blank spot on the page
        auto img = view->viewport()->grab().toImage();
        return img.pixelColor((view->pageToViewport(0, {500, 500}) * img.devicePixelRatio()).toPoint());
    };
    auto inkIsLight = [&] {  // the darkest and lightest pixels along the first line of text
        auto img = view->viewport()->grab().toImage();
        int lightest = 0;
        auto a = charCenter(*view, 0) * img.devicePixelRatio(), b = charCenter(*view, 10) * img.devicePixelRatio();
        for (int x = int(a.x()); x < int(b.x()); ++x)
            lightest = std::max(lightest, img.pixelColor(x, int(a.y())).lightness());
        return lightest > 180;
    };
    auto* toggle = tab.findChild<QAction*>("darkPages");
    REQUIRE(toggle);
    CHECK(!view->darkPages());
    CHECK(toggle->isVisible());  // (dark pages in a light theme too, see the next test)
    CHECK(QTest::qWaitFor([&] { return paper().lightness() > 240; }));

    applyAppearance(Appearance::Dark);
    QApplication::processEvents();
    CHECK(view->darkPages());
    CHECK(toggle->isVisible());
    CHECK(toggle->isChecked());
    CHECK(QTest::qWaitFor([&] { return paper() == darkPageColor() && inkIsLight(); }));
    // highlights stay visible on dark paper (multiplying would leave it dark)
    view->setTool(ReaderTool::Highlight);
    drag(view->viewport(), charCenter(*view, 0), charCenter(*view, 10));
    view->setTool(ReaderTool::Select);
    view->clearTextSelection();
    QApplication::processEvents();
    {
        auto img = view->viewport()->grab().toImage();
        auto top = charCenter(*view, 2) * img.devicePixelRatio();
        // just above the glyphs, inside the highlight box
        QColor c = img.pixelColor(int(top.x()), int(top.y() - 9 * img.devicePixelRatio()));
        CHECK(c.lightness() > darkPageColor().lightness() + 25);
        CHECK(c.red() > c.blue() + 30);
        CHECK(inkIsLight());
    }
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        tab.grab().save(dir + "/reader-dark.png");

    // the toolbar button shows the PDF's own colours, and is remembered
    toggle->trigger();
    CHECK(!view->darkPages());
    CHECK(env.config.get("/reader/darkPages").get<bool>() == false);
    CHECK(QTest::qWaitFor([&] { return paper().lightness() > 240; }));
    toggle->trigger();
    CHECK(view->darkPages());

    applyAppearance(Appearance::System);
}

TEST_CASE("reader: L turns the pages dark or light, the page colour tints them, in every PDF")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    auto key = qs(jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key"));
    applyAppearance(Appearance::Light);
    ReaderTab a(env.lib, key), b(env.lib, key);
    for (auto* t : {&a, &b}) {
        t->resize(1200, 900);
        t->show();
    }
    auto paper = [](ReaderTab& t) {  // a blank spot on the page
        auto img = t.view()->viewport()->grab().toImage();
        return img.pixelColor((t.view()->pageToViewport(0, {500, 500}) * img.devicePixelRatio()).toPoint());
    };
    auto* tone = a.findChild<QSlider*>("pageTone");
    REQUIRE(tone);
    REQUIRE(!a.view()->darkPages());
    CHECK(QTest::qWaitFor([&] { return paper(a) == QColor(Qt::white); }));

    // L on the page: dark pages, here and in the other PDF; the application stays light
    a.view()->setFocus();
    QTest::keyClick(a.view(), Qt::Key_L);
    CHECK(a.view()->darkPages());
    CHECK(b.view()->darkPages());
    CHECK(!isDarkTheme());
    CHECK(env.config.get("/reader/darkPagesInLightMode", false).get<bool>());
    CHECK(darkPageColor() == QColor(Qt::black));
    CHECK(QTest::qWaitFor([&] { return paper(b) == QColor(Qt::black); }));
    // the page colour: black to gray, for every PDF
    tone->setValue(100);
    CHECK(b.findChild<QSlider*>("pageTone")->value() == 100);
    CHECK(paper(b) == QColor(128, 128, 128));

    // light pages again: their own page colour, white to gray
    QTest::keyClick(a.view(), Qt::Key_L);
    CHECK(!a.view()->darkPages());
    CHECK(tone->value() == 0);
    CHECK(QTest::qWaitFor([&] { return paper(a) == QColor(Qt::white); }));
    tone->setValue(50);
    CHECK(paper(a) == QColor(191, 191, 191));
    CHECK(paper(b) == QColor(191, 191, 191));
    CHECK(env.config.get("/reader/pageTone/light", 0).get<int>() == 50);
    // and the dark pages kept theirs
    QTest::keyClick(a.view(), Qt::Key_L);
    CHECK(tone->value() == 100);
    QTest::keyClick(a.view(), Qt::Key_L);
    applyAppearance(Appearance::System);
}

TEST_CASE("reader: the page colour tints the paper only, not the text nor the pictures on it")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "picture.pdf";
    writeImagePdf(file);  // a line of text, a red square picture (72..172, 192..292 from the top)
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    auto key = qs(jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key"));
    applyAppearance(Appearance::Light);
    ReaderTab tab(env.lib, key);
    tab.resize(1200, 900);
    tab.show();
    auto* view = tab.view();
    auto* tone = tab.findChild<QSlider*>("pageTone");
    REQUIRE(tone);
    auto at = [&](QPointF point) {
        auto img = view->viewport()->grab().toImage();
        return img.pixelColor((view->pageToViewport(0, point) * img.devicePixelRatio()).toPoint());
    };
    auto lightnessOfText = [&](bool brightest) {  // in the first letters' boxes
        auto img = view->viewport()->grab().toImage();
        int least = 255, most = 0;
        auto& text = view->document()->text(0);
        for (int i = 0; i < 4; ++i) {
            auto& b = text.chars[i].box;
            QRectF r(view->pageToViewport(0, {b.x0, b.y0}) * img.devicePixelRatio(),
                     view->pageToViewport(0, {b.x1, b.y1}) * img.devicePixelRatio());
            for (int y = int(r.top()); y < int(r.bottom()); ++y)
                for (int x = int(r.left()); x < int(r.right()); ++x) {
                    least = std::min(least, img.pixelColor(x, y).lightness());
                    most = std::max(most, img.pixelColor(x, y).lightness());
                }
        }
        return brightest ? most : least;
    };
    auto darkestOfText = [&] { return lightnessOfText(false); };
    REQUIRE(QTest::qWaitFor([&] { return darkestOfText() < 40 && at({122, 242}) == QColor(Qt::red); }));  // (rendered)
    CHECK(at({400, 600}) == QColor(Qt::white));
    int ink = darkestOfText();
    tone->setValue(50);
    CHECK(at({400, 600}) == QColor(191, 191, 191));  // the paper, gray
    CHECK(at({122, 242}) == QColor(Qt::red));         // the picture as it is
    CHECK(darkestOfText() == ink);                     // the text too
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        view->grab().save(dir + "/page-colour-light.png");

    // dark pages: black paper towards gray, the text as light, the picture as it is
    view->setFocus();
    QTest::keyClick(view, Qt::Key_L);
    REQUIRE(view->darkPages());
    tone->setValue(50);
    REQUIRE(QTest::qWaitFor([&] { return at({400, 600}) == QColor(64, 64, 64) && lightnessOfText(true) > 200; }));
    // (the ink as light as reads well on that gray: lighter than on black)
    // (once it is drawn anew: until then it is under the veil, a little darker)
    CHECK(QTest::qWaitFor([&] { return std::abs(lightnessOfText(true) - pageColor(Qt::black, {true, 50}).lightness()) <= 2; }));
    CHECK(pageColor(Qt::black, {true, 50}).lightness() > pageColor(Qt::black, {true, 0}).lightness() + 8);
    CHECK(at({122, 242}) == QColor(Qt::red));
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        view->grab().save(dir + "/page-colour-dark.png");
    QTest::keyClick(view, Qt::Key_L);
    applyAppearance(Appearance::System);
}

TEST_CASE("reader: [ and ] show or hide the panels, I and N open Info and Notes")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    auto key = qs(jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key"));
    ReaderTab tab(env.lib, key);
    tab.resize(1200, 900);
    tab.show();
    QApplication::processEvents();
    auto* view = tab.view();
    view->setFocus();
    auto* left = tab.findChild<AnnotationSidebar*>();
    auto* right = tab.findChild<QTabWidget*>("readerContextTabs");
    REQUIRE(left);
    REQUIRE(right);
    CHECK(left->isVisible());
    CHECK(right->isVisible());
    QTest::keyClick(view, Qt::Key_BracketLeft);  // each press: hidden, shown
    CHECK(!left->isVisible());
    CHECK(right->isVisible());
    QTest::keyClick(view, Qt::Key_BracketLeft);
    CHECK(left->isVisible());
    QTest::keyClick(view, Qt::Key_BracketRight);
    CHECK(!right->isVisible());
    QTest::keyClick(view, Qt::Key_BracketRight);
    CHECK(right->isVisible());
    // N: Notes, the panel shown if it was hidden; I: Info; the choice is everyone's
    QTest::keyClick(view, Qt::Key_BracketRight);
    QTest::keyClick(view, Qt::Key_N);
    CHECK(right->isVisible());
    CHECK(right->currentIndex() == 1);
    CHECK(env.config.get("/ui/itemPaneTab", "").get<std::string>() == "notes");
    QTest::keyClick(view, Qt::Key_I);
    CHECK(right->currentIndex() == 0);
    CHECK(view->hasFocus());  // the page keeps the keys
}

TEST_CASE("reader: underlines, areas and drawings in three widths, from the toolbar and from their menu")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "one.pdf";
    writeSamplePdf(file);
    auto key = jstr(env.library.importAttachment(env.lib, file), "key");
    ReaderTab tab(env.lib, qs(key));
    tab.resize(1200, 1000);
    tab.show();
    QApplication::processEvents();
    auto* view = tab.view();
    view->setZoom(1.5);
    view->goToPage(0, 0);
    QApplication::processEvents();
    auto anns = [&] { return env.library.annotations(env.lib, key); };
    auto pick = [&](const char* name) {
        auto* a = tab.findChild<QToolButton*>("lineWidth")->menu()->findChild<QAction*>(name);
        REQUIRE(a);
        a->trigger();
        CHECK(a->isChecked());
        CHECK(env.config.get("/reader/lineWidth", "").get<std::string>() == name);
    };
    auto at = [&](double x, double y) { return view->pageToViewport(0, {x, y}); };
    // how thick what is drawn is, down a column of the screen (coloured, on the page's white or black)
    auto thick = [&](double x, double from, double to) {
        auto image = view->viewport()->grab().toImage();
        const double dpr = image.devicePixelRatio();
        double n = 0;
        for (int y = int(at(x, from).y() * dpr); y < int(at(x, to).y() * dpr); ++y) {
            QColor c = image.pixelColor(int(at(x, from).x() * dpr), y);
            n += (std::max({c.red(), c.green(), c.blue()}) - std::min({c.red(), c.green(), c.blue()})) / 255.0;
        }
        return n / dpr / ((at(0, 100).y() - at(0, 0).y()) / 100);
    };
    view->setColor("#ff0000");
    CHECK(view->lineWidth() == 2);

    struct Made {
        const char* name;
        double width, area, ink;
    };
    double under[3];
    int n = 0;
    for (auto& w : {Made{"thin", 1, 0.75, 1}, {"medium", 2, 1.5, 2}, {"thick", 4, 3, 4}}) {
        CAPTURE(w.name);
        pick(w.name);
        // an area, a drawing, an underline
        view->setTool(ReaderTool::Area);
        drag(view->viewport(), at(100, 200), at(250, 260));
        view->setTool(ReaderTool::Ink);
        drag(view->viewport(), at(300, 230), at(420, 230));
        view->setTool(ReaderTool::Underline);
        drag(view->viewport(), charCenter(*view, 0), charCenter(*view, 10));
        view->setTool(ReaderTool::Select);
        view->selectAnnotation("", false);
        auto all = anns();
        REQUIRE(all.size() == 3);
        for (auto& a : all) {
            CAPTURE(jstr(a, "annotationType"));
            CHECK(schema::lineWidthOf(a) == w.width);
            // the usual one is not written, but of a drawing (as Zotero's have it)
            CHECK(a["annotationPosition"].contains("width") == (w.width != 2 || jstr(a, "annotationType") == "ink"));
        }
        QApplication::processEvents();
        CHECK(thick(150, 190, 210) == doctest::Approx(w.area).epsilon(0.12));
        CHECK(thick(360, 220, 240) == doctest::Approx(w.ink).epsilon(0.12));
        under[n++] = thick(105, 93, 105);
        if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
            tab.grab().save(dir + "/lines-" + w.name + ".png");
        for (auto& a : all)
            env.library.eraseItems(env.lib, {jstr(a, "key")});
        view->setAnnotations({});
        QApplication::processEvents();
        REQUIRE(anns().empty());
    }
    CAPTURE(under[0]);
    CAPTURE(under[1]);
    CAPTURE(under[2]);
    CHECK(under[0] < under[1] * 0.75);
    CHECK(under[2] > under[1] * 1.6);

    // two strokes one after the other are one drawing, but not of two widths
    view->setTool(ReaderTool::Ink);
    drag(view->viewport(), at(300, 230), at(420, 230));
    drag(view->viewport(), at(300, 240), at(420, 240));
    CHECK(anns().size() == 1);
    pick("thin");
    drag(view->viewport(), at(300, 250), at(420, 250));
    REQUIRE(anns().size() == 2);
    // another PDF opened now draws as thin; a value nobody can choose is as if there were none
    ReaderTab other(env.lib, qs(key));
    CHECK(other.view()->lineWidth() == 1);
    env.config.set("/reader/lineWidth", "huge");
    ReaderTab third(env.lib, qs(key));
    CHECK(third.view()->lineWidth() == 2);

    // one that is there, from its menu; undone as any change; one without a line has no such menu
    view->setTool(ReaderTool::Area);
    pick("medium");
    drag(view->viewport(), at(100, 300), at(250, 380));
    view->setTool(ReaderTool::Highlight);
    drag(view->viewport(), charCenter(*view, 0), charCenter(*view, 10));
    view->setTool(ReaderTool::Select);
    auto choose = [&](const char* name, QPointF where) {
        QString had = "no menu";
        QTimer::singleShot(0, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            REQUIRE(menu);
            if (auto* widths = menu->findChild<QMenu*>("lineWidths")) {
                for (auto* a : widths->actions())
                    if (a->isChecked())
                        had = a->objectName();
                widths->findChild<QAction*>(name)->trigger();
            }
            menu->close();
        });
        QContextMenuEvent e(QContextMenuEvent::Mouse, where.toPoint(), view->viewport()->mapToGlobal(where.toPoint()));
        QApplication::sendEvent(view->viewport(), &e);
        QApplication::processEvents();
        return had;
    };
    auto area = [&] {
        for (auto& a : anns())
            if (jstr(a, "annotationType") == "image")
                return a;
        return Json();
    };
    CHECK(choose("thick", at(130, 300)) == "medium");
    CHECK(schema::lineWidthOf(area()) == 4);
    CHECK(choose("medium", at(130, 300)) == "thick");
    CHECK_FALSE(area()["annotationPosition"].contains("width"));
    CHECK(choose("thick", at(100, 85)) == "no menu");
    // moved, it stays as thick; its line is taken hold of all through
    CHECK(choose("thick", at(130, 300)) == "medium");
    view->setZoom(5);
    view->goToPage(0, 280);
    QApplication::processEvents();
    view->selectAnnotation("", false);
    QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, (at(140, 300) + QPointF(0, 9)).toPoint());
    CHECK(view->selectedAnnotation() == qs(jstr(area(), "key")));
    drag(view->viewport(), at(140, 300), at(150, 310));
    CHECK(schema::lineWidthOf(area()) == 4);
    CHECK(area()["annotationPosition"]["rects"][0][0].get<double>() == doctest::Approx(110).epsilon(0.02));
}

TEST_CASE("reader: Q, W and E give three colours of one's own, set with the gear, in every PDF")
{
    app();
    Env env;
    TempDir tmp;
    QStringList keys;
    for (auto name : {"one.pdf", "two.pdf"}) {
        auto file = tmp.path / name;
        writeSamplePdf(file);
        keys << qs(jstr(env.library.importAttachment(env.lib, file), "key"));
    }
    ReaderTab tab(env.lib, keys[0]), other(env.lib, keys[1]);
    tab.resize(1200, 900);
    tab.show();
    QApplication::processEvents();
    auto* view = tab.view();
    view->setFocus();
    CHECK(annotationPalette() == QStringList{"#ffd400", "#ff6666", "#5fb236"});  // yellow, red, green
    for (auto [key, color] : {std::pair{Qt::Key_W, "#ff6666"}, {Qt::Key_E, "#5fb236"}, {Qt::Key_Q, "#ffd400"}}) {
        QTest::keyClick(view, key);
        CHECK(view->color() == color);
        CHECK(env.config.get("/reader/color", "").get<std::string>() == color);  // kept, as when picked
    }

    // the gear: W becomes blue, here and in the other PDF at once
    auto paletteMenu = [](ReaderTab& t, const char* name) {
        return t.findChild<QToolButton*>("colorPalette")->menu()->findChild<QMenu*>(name);
    };
    REQUIRE(paletteMenu(tab, "paletteW"));
    CHECK(paletteMenu(tab, "paletteW")->title() == "W: Red");
    QAction* blue = nullptr;
    for (auto* a : paletteMenu(tab, "paletteW")->actions())
        if (a->text() == "Blue")
            blue = a;
    REQUIRE(blue);
    blue->trigger();
    CHECK(env.config.get("/reader/palette", Json())[1] == "#2ea8e5");
    CHECK(paletteMenu(tab, "paletteW")->title() == "W: Blue");
    CHECK(blue->isChecked());
    CHECK(paletteMenu(other, "paletteW")->title() == "W: Blue");
    other.view()->setFocus();
    QTest::keyClick(other.view(), Qt::Key_W);
    CHECK(other.view()->color() == "#2ea8e5");

    // typed into a field, a q is just a q
    auto* find = tab.findChild<SearchField*>("findInDocument");
    find->setFocus();
    QTest::keyClick(find, Qt::Key_W);
    CHECK(find->text() == "w");
    CHECK(view->color() == "#ffd400");

    // and back to yellow, red and green
    for (auto* a : tab.findChild<QToolButton*>("colorPalette")->menu()->actions())
        if (a->text() == "Back to Yellow, Red and Green")
            a->trigger();
    CHECK(annotationPalette() == QStringList{"#ffd400", "#ff6666", "#5fb236"});
    CHECK(paletteMenu(other, "paletteW")->title() == "W: Red");
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        tab.findChild<QToolBar*>()->grab().save(dir + "/reader-toolbar.png");
}

TEST_CASE("reader: on a page Highlight and Underline have the text cursor, the other tools the arrow")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    ReaderTab tab(env.lib, qs(jstr(env.library.importAttachment(env.lib, file), "key")));
    tab.resize(1200, 900);
    tab.show();
    QApplication::processEvents();
    auto* view = tab.view();
    view->setFocus();
    QPoint onPage = view->pageToViewport(0, QPointF(300, 250)).toPoint();
    REQUIRE(view->viewport()->rect().contains(onPage));
    auto cursorAt = [&](QPoint at) {
        QTest::mouseMove(view->viewport(), at + QPoint(1, 0));
        QTest::mouseMove(view->viewport(), at);
        return view->viewport()->cursor();
    };
    CHECK(cursorAt(onPage).shape() == Qt::ArrowCursor);
    for (auto key : {Qt::Key_2, Qt::Key_3}) {
        QTest::keyClick(view, key);
        CHECK(cursorAt(onPage).shape() == Qt::IBeamCursor);
        CHECK(cursorAt(QPoint(2, 2)).shape() == Qt::ArrowCursor);  // (off the pages)
    }
    for (auto key : {Qt::Key_4, Qt::Key_5, Qt::Key_6, Qt::Key_7, Qt::Key_8}) {
        QTest::keyClick(view, key);
        CHECK(cursorAt(onPage).shape() == Qt::ArrowCursor);
    }
    // Select: as before, over the text the text cursor
    QTest::keyClick(view, Qt::Key_1);
    CHECK(cursorAt(onPage).shape() == Qt::ArrowCursor);
    CHECK(cursorAt(charCenter(*view, 1).toPoint()).shape() == Qt::IBeamCursor);
}

TEST_CASE("reader: a word double-clicked with the highlight or underline tool is marked at once, it alone")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto key = qs(jstr(env.library.importAttachment(env.lib, file), "key"));
    ReaderTab tab(env.lib, key);
    tab.resize(1200, 900);
    tab.show();
    QApplication::processEvents();
    auto* view = tab.view();
    view->setFocus();
    auto annotations = [&] { return env.library.annotations(env.lib, key.toStdString()); };
    auto has = [&](const std::string& type, const std::string& text) {  // (they come in the page's order)
        for (auto& a : annotations())
            if (jstr(a, "annotationType") == type && jstr(a, "annotationText") == text)
                return true;
        return false;
    };
    auto& chars = view->document()->text(0).chars;
    QTest::keyClick(view, Qt::Key_2);
    QTest::mouseDClick(view->viewport(), Qt::LeftButton, {}, charCenter(*view, 8).toPoint());
    auto made = annotations();
    REQUIRE(made.size() == 1);
    CHECK(jstr(made[0], "annotationType") == "highlight");
    CHECK(jstr(made[0], "annotationText") == "World");
    CHECK(!view->hasTextSelection());

    QTest::keyClick(view, Qt::Key_3);
    QTest::mouseDClick(view->viewport(), Qt::LeftButton, {}, charCenter(*view, 2).toPoint());
    REQUIRE(annotations().size() == 2);
    CHECK(has("underline", "Hello"));

    // not exactly on a letter: just under the word (the characters' boxes leave much uncovered)
    auto& from = chars[14].box;  // "from"
    auto under = view->pageToViewport(0, QPointF((from.x0 + from.x1) / 2, from.y1 + 3)).toPoint();
    QTest::mouseDClick(view->viewport(), Qt::LeftButton, {}, under);
    REQUIRE(annotations().size() == 3);
    CHECK(has("underline", "from"));
    // on the space between two words: the one on that side
    auto& space = chars[5].box;
    QTest::mouseDClick(view->viewport(), Qt::LeftButton, {},
                       view->pageToViewport(0, QPointF(space.x1 - 0.5, (space.y0 + space.y1) / 2)).toPoint());
    REQUIRE(annotations().size() == 4);
    CHECK(has("underline", "World"));
    // far from any: nothing
    QTest::mouseDClick(view->viewport(), Qt::LeftButton, {}, view->pageToViewport(0, QPointF(300, 500)).toPoint());
    CHECK(annotations().size() == 4);

    // the mouse moving a little during the first click, past a letter's edge: only the word
    QTest::keyClick(view, Qt::Key_2);
    auto& edge = chars[13].box;  // "r" of "from"
    auto at = view->pageToViewport(0, QPointF(edge.x1 - 0.5, (edge.y0 + edge.y1) / 2)).toPoint();
    QTest::mousePress(view->viewport(), Qt::LeftButton, {}, at);
    QTest::mouseMove(view->viewport(), at + QPoint(3, 0));
    QTest::mouseRelease(view->viewport(), Qt::LeftButton, {}, at + QPoint(3, 0));
    CHECK(annotations().size() == 4);
    QTest::mouseDClick(view->viewport(), Qt::LeftButton, {}, at + QPoint(3, 0));
    REQUIRE(annotations().size() == 5);
    CHECK(has("highlight", "from"));
}

TEST_CASE("pdf view: text dragged over with the highlight or underline tool is marked as the mouse goes, in the tool's colour")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    PdfView view;
    view.resize(800, 1000);
    view.open(file);
    view.show();
    view.setColor("#ff2020");
    QApplication::processEvents();
    std::vector<Json> created;
    QObject::connect(&view, &PdfView::annotationCreated, [&](const Json& d) { created.push_back(d); });
    struct Ink {
        int red = 0, blue = 0, redInUpperPart = 0;
    };
    auto inkIn = [&](int firstChar, int lastChar) {  // over those characters of the first line
        auto img = view.viewport()->grab().toImage();
        double d = img.devicePixelRatio();
        auto& chars = view.document()->text(0).chars;
        auto from = chars[firstChar].box, to = chars[lastChar].box;
        QRect pixels(QPointF(view.pageToViewport(0, QPointF(from.x0 + 1, from.y0)) * d).toPoint(),
                     QPointF(view.pageToViewport(0, QPointF(to.x1 - 1, to.y1)) * d).toPoint());
        Ink ink;
        for (int y = pixels.top(); y <= pixels.bottom(); ++y)
            for (int x = pixels.left(); x <= pixels.right(); ++x) {
                auto c = img.pixelColor(x, y);
                if (c.red() > c.green() + 40 && c.red() > c.blue() + 40) {
                    ++ink.red;
                    ink.redInUpperPart += y < pixels.center().y();
                }
                ink.blue += c.blue() > c.red() + 30;
            }
        return ink;
    };
    REQUIRE(QTest::qWaitFor([&] { return view.renderedPages() > 0; }));
    for (auto tool : {ReaderTool::Highlight, ReaderTool::Underline}) {
        CAPTURE((int)tool);
        created.clear();
        view.setTool(tool);
        QTest::mousePress(view.viewport(), Qt::LeftButton, {}, charCenter(view, 0).toPoint());
        CHECK(inkIn(0, 4).red == 0);  // (a press alone marks nothing)
        QTest::mouseMove(view.viewport(), charCenter(view, 4).toPoint());
        auto part = inkIn(0, 4), beyond = inkIn(7, 10);
        CHECK(part.red > 0);  // as far as the mouse has come, and no further
        CHECK(beyond.red == 0);
        CHECK(part.blue == 0);  // not the selection's blue
        if (tool == ReaderTool::Underline)
            CHECK(part.redInUpperPart == 0);  // a line under the text, no more
        else
            CHECK(part.redInUpperPart > 0);
        QTest::mouseMove(view.viewport(), charCenter(view, 10).toPoint());
        CHECK(inkIn(7, 10).red > 0);
        // back again: drawn back too
        QTest::mouseMove(view.viewport(), charCenter(view, 4).toPoint());
        CHECK(inkIn(7, 10).red == 0);
        CHECK(created.empty());  // (made when let go)
        QTest::mouseMove(view.viewport(), charCenter(view, 10).toPoint());
        QTest::mouseRelease(view.viewport(), Qt::LeftButton, {}, charCenter(view, 10).toPoint());
        REQUIRE(created.size() == 1);
        CHECK(jstr(created[0], "annotationText") == "Hello World");
        CHECK(!view.hasTextSelection());
    }

    // Select: the selection's colour, as before
    view.setTool(ReaderTool::Select);
    QTest::mousePress(view.viewport(), Qt::LeftButton, {}, charCenter(view, 0).toPoint());
    QTest::mouseMove(view.viewport(), charCenter(view, 4).toPoint());
    CHECK(inkIn(0, 4).red == 0);
    QTest::mouseRelease(view.viewport(), Qt::LeftButton, {}, charCenter(view, 4).toPoint());
}

TEST_CASE("reader: annotation cards stay idle and follow the theme")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    auto key = jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key");
    {
        ReaderTab tab(env.lib, qs(key));
        tab.resize(1200, 900);
        tab.show();
        QApplication::processEvents();
        auto* view = tab.view();
        view->setTool(ReaderTool::Highlight);
        for (int i = 0; i < 40; ++i)  // many annotations, like a well-read paper
            drag(view->viewport(), charCenter(*view, (i % 4) * 5), charCenter(*view, (i % 4) * 5 + 3));
        view->setTool(ReaderTool::Select);
        QTest::qWait(100);
    }
    REQUIRE(env.library.annotations(env.lib, key).size() == 40);

    ReaderTab tab(env.lib, qs(key));
    tab.resize(1200, 900);
    tab.show();
    applyAppearance(Appearance::Dark);

    // nothing keeps restyling itself once the theme has changed (this used to loop
    // forever, freezing the reader and eventually running out of memory)
    struct Counter : QObject {
        int changes = 0;
        bool eventFilter(QObject*, QEvent* e) override
        {
            if (e->type() == QEvent::StyleChange || e->type() == QEvent::PaletteChange)
                ++changes;
            return false;
        }
    } counter;
    QTest::qWait(100);
    qApp->installEventFilter(&counter);
    QTest::qWait(300);
    qApp->removeEventFilter(&counter);
    CHECK(counter.changes == 0);

    // cards are painted in the current theme's colours
    QWidget* card = nullptr;
    for (auto* c : tab.findChildren<QWidget*>("annotationCard"))
        if (c->isVisible())
            card = c;
    REQUIRE(card);
    auto img = card->grab().toImage();
    QColor inside = img.pixelColor(img.width() - 4 * img.devicePixelRatio(), img.height() / 2);
    CHECK(inside == QApplication::palette().color(QPalette::Base));
    QColor edge = img.pixelColor(int(1.5 * img.devicePixelRatio()), img.height() / 2);
    CHECK(edge == QColor("#ffd400"));  // the annotation's colour

    applyAppearance(Appearance::System);
}

TEST_CASE("reader: the view state round-trips in Zotero's format")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    PdfView a;
    a.resize(800, 600);
    a.open(file);
    a.show();
    QApplication::processEvents();
    a.setZoom(2.5);
    a.horizontalScrollBar()->setValue(140);
    a.verticalScrollBar()->setValue(900);
    auto state = a.viewState();
    CHECK(state["pageIndex"] == 0);
    CHECK(state["scale"].get<double>() == doctest::Approx(250));
    // PDF coordinates: the viewport's top is 900 px down the page, i.e. this far up from the bottom
    CHECK(state["top"].get<double>() == doctest::Approx(792 - (900 - 24) / (2.5 * 96 / 72)).epsilon(0.02));

    PdfView b;
    b.resize(800, 600);
    b.open(file);
    b.show();
    QApplication::processEvents();
    b.restoreViewState(state);
    CHECK(b.zoom() == doctest::Approx(2.5));
    CHECK(std::abs(b.verticalScrollBar()->value() - 900) <= 2);
    CHECK(std::abs(b.horizontalScrollBar()->value() - 140) <= 2);

    // fitted zoom is kept as a mode, as Zotero does
    a.fitPage();
    CHECK(a.viewState()["scale"] == "page-fit");
    b.restoreViewState(Json{{"pageIndex", 0}, {"scale", "page-width"}});
    CHECK(b.isFitWidth());
}

TEST_CASE("reader: pinching on a touchpad zooms, keeping the point under the fingers")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    PdfView view, expected;
    for (auto* v : {&view, &expected}) {
        v->resize(800, 600);
        v->open(file);
        v->show();
        QApplication::processEvents();
        v->setZoom(1);
    }
    // macOS (and Wayland) deliver a touchpad pinch as a native zoom gesture, not as Ctrl+wheel
    QPointF fingers(300, 200);
    auto pinch = [&](double value) {
        QNativeGestureEvent e(Qt::ZoomNativeGesture, QPointingDevice::primaryPointingDevice(), 2, fingers, fingers,
                              view.viewport()->mapToGlobal(fingers), value, {});
        QApplication::sendEvent(view.viewport(), &e);
        return e.isAccepted();
    };
    CHECK(pinch(0.5));
    CHECK(view.zoom() == doctest::Approx(1.5));
    expected.setZoom(1.5, fingers);
    CHECK(view.horizontalScrollBar()->value() == expected.horizontalScrollBar()->value());
    CHECK(view.verticalScrollBar()->value() == expected.verticalScrollBar()->value());
    pinch(-0.2);
    CHECK(view.zoom() == doctest::Approx(1.2));
}

TEST_CASE("reader: a document opens where it was left")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    auto key = jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key");
    int scrolled = 0;
    {
        ReaderTab tab(env.lib, qs(key));
        tab.resize(1200, 900);
        tab.show();
        QApplication::processEvents();
        tab.view()->setZoom(3);
        tab.view()->verticalScrollBar()->setValue(1500);
        scrolled = tab.view()->verticalScrollBar()->value();
        REQUIRE(scrolled > 1000);
    }  // closing the tab saves where it was
    auto state = env.library.readerState(key);
    CHECK(state["scale"].get<double>() == doctest::Approx(300));
    CHECK(fs::exists(env.library.storageDir() / key / ".zotero-reader-state"));

    ReaderTab tab(env.lib, qs(key));
    tab.resize(1200, 900);
    tab.show();
    QApplication::processEvents();
    QApplication::processEvents();
    CHECK(tab.view()->zoom() == doctest::Approx(3));
    CHECK(std::abs(tab.view()->verticalScrollBar()->value() - scrolled) <= 2);
}

TEST_CASE("main window: open tabs and the library view come back after a restart")
{
    app();
    Env env;
    TempDir tmp;
    QStringList keys;
    QString paper;
    for (auto name : {"first", "second"}) {
        auto file = tmp.path / (std::string(name) + ".pdf");
        writeSamplePdf(file);
        auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", name}});
        keys << qs(jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key"));
        paper = qs(jstr(parent, "key"));
    }
    {
        MainWindow window;
        window.resize(1400, 900);
        window.show();
        QApplication::processEvents();
        window.selectItem(paper);  // "second" in the library tab
        window.openAttachment(env.lib, keys[0]);
        window.openAttachment(env.lib, keys[1]);
        auto* tabs = window.findChild<QTabWidget*>("mainTabs");
        REQUIRE(tabs->count() == 3);
        tabs->setCurrentIndex(1);  // "first" is the tab being read
        window.close();
    }
    CHECK(env.config.get("/ui/session")["tabs"].size() == 2);

    MainWindow window;
    window.resize(1400, 900);
    window.show();
    QApplication::processEvents();
    QApplication::processEvents();
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    REQUIRE(tabs->count() == 3);
    CHECK(tabs->currentIndex() == 1);
    auto* first = qobject_cast<ReaderTab*>(tabs->widget(1));
    REQUIRE(first);
    CHECK(first->attachmentKey() == keys[0]);
    CHECK(tabs->tabText(2) == "second");
    // the other tab loads only when it is shown
    CHECK(qobject_cast<ReaderTab*>(tabs->widget(2)) == nullptr);
    tabs->setCurrentIndex(2);
    auto* second = qobject_cast<ReaderTab*>(tabs->widget(2));
    REQUIRE(second);
    CHECK(second->attachmentKey() == keys[1]);
    CHECK(tabs->currentIndex() == 2);
    // and the library tab has the same item selected
    auto* library = window.findChild<LibraryView*>();
    REQUIRE(library);
    CHECK(library->selectedKeys() == QStringList{paper});
}

TEST_CASE("the first start: the titles have most of the list, the list most of the window")
{
    app();
    Env env;
    env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "A title of some length, as papers have"}});
    for (int width : {1440, 1180}) {
        INFO(width);
        env.config.set("/ui/geometry", "");
        env.config.set("/ui/libraryState", "");
        env.config.set("/ui/sidePaneWidth", 0);
        MainWindow window;
        window.resize(width, 850);
        window.show();
        QApplication::processEvents();
        auto* library = window.findChild<LibraryView*>();
        QTreeView* list = nullptr;
        for (auto* t : library->findChildren<QTreeView*>())
            if (qobject_cast<ItemsModel*>(t->model()))
                list = t;
        REQUIRE(list);
        CHECK(list->width() > width * 45 / 100);
        CHECK(list->header()->sectionSize(ItemsModel::Title) > 160);
        CHECK(list->header()->sectionSize(ItemsModel::Title) >= list->header()->sectionSize(ItemsModel::Creator));
        CHECK(library->findChild<QLineEdit*>("librarySearch")->width() > 120);
    }
}

TEST_CASE("reader: Ctrl+Z / Ctrl+Y undo and redo annotation changes, per tab")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    auto key = jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key");
    ReaderTab tab(env.lib, qs(key));
    tab.resize(1200, 900);
    tab.show();
    tab.activateWindow();
    CHECK(QTest::qWaitForWindowActive(&tab));
    auto* view = tab.view();
    view->setFocus();
    QApplication::processEvents();
    auto anns = [&] { return env.library.annotations(env.lib, key); };
    auto undo = [&] { QTest::keyClick(view, Qt::Key_Z, Qt::ControlModifier); };
    auto redo = [&] { QTest::keyClick(view, Qt::Key_Y, Qt::ControlModifier); };

    view->setTool(ReaderTool::Highlight);
    drag(view->viewport(), charCenter(*view, 0), charCenter(*view, 4));
    view->setTool(ReaderTool::Select);
    REQUIRE(anns().size() == 1);
    auto annKey = jstr(anns()[0], "key");
    undo();
    CHECK(anns().empty());
    redo();
    REQUIRE(anns().size() == 1);
    CHECK(jstr(anns()[0], "key") == annKey);  // the same annotation comes back

    // a change, then undo puts the old value back
    Json changed = anns()[0];
    changed["annotationColor"] = "#ff6666";
    emit view->annotationChanged(changed);
    CHECK(jstr(anns()[0], "annotationColor") == "#ff6666");
    undo();
    CHECK(jstr(anns()[0], "annotationColor") == "#ffd400");
    redo();
    CHECK(jstr(anns()[0], "annotationColor") == "#ff6666");

    // typing a comment is one step
    for (auto text : {"n", "ni", "nic", "nice"}) {
        Json c = anns()[0];
        c["annotationComment"] = text;
        emit view->annotationChanged(c);
    }
    CHECK(jstr(anns()[0], "annotationComment") == "nice");
    undo();
    CHECK(jstr(anns()[0], "annotationComment").empty());
    CHECK(jstr(anns()[0], "annotationColor") == "#ff6666");
    redo();

    // deleting, and getting it back
    view->selectAnnotation(qs(annKey), false);
    QTest::keyClick(view, Qt::Key_Delete);
    CHECK(anns().empty());
    undo();
    REQUIRE(anns().size() == 1);
    CHECK(jstr(anns()[0], "key") == annKey);
    CHECK(jstr(anns()[0], "annotationComment") == "nice");

    // at most 50 steps are kept
    for (int i = 0; i < 60; ++i) {
        Json c = anns()[0];
        c["annotationColor"] = i % 2 ? "#5fb236" : "#2ea8e5";
        emit view->annotationChanged(c);
    }
    auto* stack = tab.findChild<QUndoStack*>();
    REQUIRE(stack);
    CHECK(stack->count() == 50);

    // in a text field, Ctrl+Z is the field's own
    auto* note = tab.findChild<NoteTextEdit*>();
    REQUIRE(note);
    note->setFocus();
    int before = stack->index();
    QTest::keyClick(note, Qt::Key_Z, Qt::ControlModifier);
    QTest::keyClick(note, Qt::Key_Y, Qt::ControlModifier);
    CHECK(stack->index() == before);
}

TEST_CASE("reader: a mark changed here writes only what was changed of it, whatever a sync brought meanwhile")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto key = jstr(env.library.importAttachment(env.lib, file), "key");
    auto mark = jstr(env.library.createItem(env.lib, Json{{"itemType", "annotation"}, {"annotationType", "highlight"},
        {"parentItem", key}, {"annotationColor", "#ffd400"}, {"annotationText", "Hello"}, {"annotationPageLabel", "1"},
        {"annotationSortIndex", "00000|000000|00000"}, {"annotationPosition", {{"pageIndex", 0}, {"rects", {{72, 700, 120, 712}}}}}}), "key");
    ReaderTab tab(env.lib, qs(key));
    tab.resize(1200, 900);
    tab.show();
    QApplication::processEvents();
    Library sync(env.dir.path / "data");  // (as it writes: the window does not know yet)
    sync.updateItem(env.lib, mark, [](Json& d) { d["annotationComment"] = "from the phone"; });
    auto now = [&] { return *env.library.item(env.lib, mark); };
    auto* card = tab.findChild<AnnotationCard*>();
    REQUIRE(card);
    for (auto* menu : card->findChildren<QMenu*>())
        for (auto* a : menu->actions())
            if (a->text() == "Red")
                a->trigger();
    CHECK(jstr(now(), "annotationColor") == "#ff6666");
    CHECK(jstr(now(), "annotationComment") == "from the phone");
    sync.addTag(env.lib, {mark}, "read");
    auto* stack = tab.findChild<QUndoStack*>();
    REQUIRE(stack);
    stack->undo();
    CHECK(jstr(now(), "annotationColor") == "#ffd400");
    CHECK(jstr(now(), "annotationComment") == "from the phone");
    CHECK(now()["tags"].size() == 1);
    stack->redo();
    CHECK(jstr(now(), "annotationColor") == "#ff6666");
    CHECK(now()["tags"].size() == 1);
}

TEST_CASE("notes: one that a sync changed or deleted while it is typed in: nothing is lost")
{
    app();
    Env env;
    auto key = jstr(env.library.createNote(env.lib, "<p>one</p>"), "key");
    NoteEditor editor;
    editor.resize(500, 400);
    editor.show();
    editor.setNote(env.lib, qs(key));
    auto* edit = editor.findChild<NoteTextEdit*>();
    Library sync(env.dir.path / "data");  // (as it writes: the window does not know yet)
    auto type = [&](const char* text) {
        edit->moveCursor(QTextCursor::End);
        QTest::keyClicks(edit, text);
    };
    auto stored = [&] { auto i = env.library.item(env.lib, key); return i ? jstr(*i, "note") : std::string("gone"); };
    type(" here");
    sync.updateItem(env.lib, key, [](Json& d) { d["note"] = "<p>one there</p>"; d["tags"] = Json::array({Json{{"tag", "new"}}}); });
    editor.flush();
    CHECK(stored().find("one here") != std::string::npos);
    CHECK(env.library.item(env.lib, key)->at("tags").size() == 1);
    auto conflicts = env.library.conflicts(env.lib);
    REQUIRE(conflicts.size() == 1);
    CHECK(conflicts[0].kept == "local");
    CHECK(jstr(conflicts[0].remote, "note") == "<p>one there</p>");
    // the same words go on: no conflict more
    type(" again");
    editor.flush();
    CHECK(stored().find("one here again") != std::string::npos);
    CHECK(env.library.conflicts(env.lib).size() == 1);
    // nor where the note itself was not changed
    sync.addTag(env.lib, {key}, "other");
    type(".");
    editor.flush();
    CHECK(env.library.conflicts(env.lib).size() == 1);
    CHECK(env.library.item(env.lib, key)->at("tags").size() == 2);
    // deleted there: with what is written here it is there again
    sync.eraseItems(env.lib, {key});
    type(" Still here");
    editor.flush();
    CHECK(stored().find("one here again. Still here") != std::string::npos);
    // deleted here: gone, whatever was typed
    type(" no more");
    env.library.eraseItems(env.lib, {key});
    QApplication::processEvents();
    editor.flush();
    CHECK(stored() == "gone");
}

TEST_CASE("library: a collection whose parent another computer deleted is shown at the top")
{
    app();
    Env env;
    auto parent = jstr(env.library.createCollection(env.lib, "Parent"), "key");
    auto child = jstr(env.library.createCollection(env.lib, "Child", parent), "key");
    env.library.deleteRemoteObject(env.lib, "collection", parent);
    REQUIRE(env.library.collection(env.lib, child));
    LibraryView view;
    view.show();
    auto* tree = view.findChild<CollectionTree*>();
    REQUIRE(tree);
    tree->selectScope({env.lib, ScopeKind::Collection, child});
    QApplication::processEvents();
    REQUIRE(tree->currentItem());
    CHECK(tree->currentItem()->text(0) == "Child");
    CHECK(tree->currentItem()->parent() == tree->topLevelItem(0));
}

TEST_CASE("reader: a hidden tab gives back its memory and comes back when shown")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    QTabWidget tabs;
    tabs.resize(900, 900);
    auto* view = new PdfView;
    view->open(file);
    tabs.addTab(view, "pdf");
    tabs.addTab(new QWidget, "other");
    tabs.show();
    view->setReleaseDelays(100, 300);
    CHECK(QTest::qWaitFor([&] { return view->renderedPages() > 0; }));
    view->setZoom(2);
    view->verticalScrollBar()->setValue(300);
    int scrolled = view->verticalScrollBar()->value();

    tabs.setCurrentIndex(1);  // hidden: first the rendered pages go, then the render thread
    CHECK(QTest::qWaitFor([&] { return view->renderedPages() == 0; }, 2000));
    CHECK(view->isRendering());
    CHECK(QTest::qWaitFor([&] { return !view->isRendering(); }, 2000));

    tabs.setCurrentIndex(0);  // shown again: rendering resumes where it was
    CHECK(QTest::qWaitFor([&] { return view->isRendering() && view->renderedPages() > 0; }, 3000));
    CHECK(view->verticalScrollBar()->value() == scrolled);
    CHECK(view->zoom() == doctest::Approx(2));
}

TEST_CASE("reader tab persists annotations in the library")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    auto att = env.library.importAttachment(env.lib, file, jstr(parent, "key"));
    auto key = jstr(att, "key");

    ReaderTab tab(env.lib, qs(key));
    tab.resize(1200, 900);
    tab.show();
    QApplication::processEvents();
    auto* view = tab.view();
    view->setTool(ReaderTool::Underline);
    drag(view->viewport(), charCenter(*view, 12), charCenter(*view, 15));  // "from"
    auto anns = env.library.annotations(env.lib, key);
    REQUIRE(anns.size() == 1);
    CHECK(anns[0]["annotationType"] == "underline");
    CHECK(anns[0]["annotationText"] == "from");
    CHECK(anns[0]["parentItem"] == key);

    // select it and delete with the keyboard
    view->setTool(ReaderTool::Select);
    view->selectAnnotation(qs(jstr(anns[0], "key")), false);
    QTest::keyClick(view, Qt::Key_Delete);
    CHECK(env.library.annotations(env.lib, key).empty());
}

TEST_CASE("note HTML round trip")
{
    app();
    QTextDocument doc;
    doc.setHtml("<h1>Title</h1><p>Some <b>bold</b>, <i>italic</i> and a <a href=\"https://x.org\">link</a>.</p>"
                "<ul><li>one</li><li>two</li></ul><ol><li>first</li></ol><blockquote><p>quoted</p></blockquote>");
    auto html = documentToNoteHtml(&doc);
    CHECK(html.startsWith("<div data-schema-version=\"9\">"));
    CHECK(html.contains("<h1>Title</h1>"));
    CHECK(html.contains("<strong>bold</strong>"));
    CHECK(html.contains("<em>italic</em>"));
    CHECK(html.contains("<a href=\"https://x.org\">link</a>"));
    CHECK(html.contains("<ul><li>one</li><li>two</li></ul>"));
    CHECK(html.contains("<ol><li>first</li></ol>"));
    CHECK(html.contains("<blockquote><p>quoted</p></blockquote>"));
    QTextDocument again;
    again.setHtml(html);
    CHECK(documentToNoteHtml(&again) == html);
}

TEST_CASE("items model: scopes, search and trash")
{
    app();
    Env env;
    auto& lib = env.library;
    auto a = lib.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Alpha"}});
    auto b = lib.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Beta"}});
    lib.createNote(env.lib, "<p>about gradients</p>", jstr(a, "key"));
    auto coll = lib.createCollection(env.lib, "C");
    lib.addToCollection(env.lib, jstr(coll, "key"), {jstr(b, "key")});

    ItemsModel model;
    model.setScope({env.lib, ScopeKind::Library, {}});
    CHECK(model.rowCount() == 2);
    auto ia = model.indexOfKey(qs(jstr(a, "key")));
    CHECK(model.rowCount(ia) == 1);  // the note

    model.setScope({env.lib, ScopeKind::Collection, jstr(coll, "key")});
    CHECK(model.rowCount() == 1);
    model.setScope({env.lib, ScopeKind::Unfiled, {}});
    CHECK(model.rowCount() == 1);

    model.setScope({env.lib, ScopeKind::Library, {}});
    model.setSearch("gradients", SearchMode::AllFields);
    REQUIRE(model.rowCount() == 1);
    CHECK(model.keyAt(model.index(0, 0)) == qs(jstr(a, "key")));
    model.setSearch({}, SearchMode::AllFields);

    lib.trashItems(env.lib, {jstr(b, "key")});
    model.reload();
    CHECK(model.rowCount() == 1);
    model.setScope({env.lib, ScopeKind::Trash, {}});
    CHECK(model.rowCount() == 1);
}

TEST_CASE("interface scale: 150% unless on a Mac, and editable in preferences")
{
    app();
    Env env;
#ifdef Q_OS_MACOS
    CHECK(interfaceScale(env.config) == 100);
#else
    CHECK(interfaceScale(env.config) == 150);
#endif
    env.config.set("/ui/scale", 1000);
    CHECK(interfaceScale(env.config) == 300);  // clamped
    env.config.set("/ui/scale", 150);

    SyncController sync;
    PreferencesDialog dlg(&sync);
    auto* combo = dlg.findChild<QComboBox*>("interfaceScale");
    REQUIRE(combo);
    REQUIRE(combo->currentData().toInt() == 150);
    combo->setCurrentIndex(combo->findData(125));
    CHECK(env.config.get("/ui/scale").get<int>() == 125);
    CHECK(interfaceScale(env.config) == 125);
    if (qEnvironmentVariableIsSet("OURNOTES_TEST_SNAPSHOT_DIR"))
        dlg.grab().save(qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR") + "/preferences.png");
}

TEST_CASE("preferences: the sync targets: none yet, and what can be done with the one selected")
{
    app();
    Env env;
    SyncController sync;
    {
        PreferencesDialog dialog(&sync);
        dialog.showPage(PreferencesDialog::Sync);
        CHECK(!dialog.findChild<QLabel*>("noSyncTargets")->isHidden());
        CHECK(!dialog.findChild<QPushButton*>("useForSync")->isEnabled());
        CHECK(!dialog.findChild<QPushButton*>("removeSyncTarget")->isEnabled());
    }
    for (std::string id : {"a", "b"}) {
        SyncTarget t;
        t.id = id;
        t.kind = "local";
        t.name = id;
        t.path = ss(qpath(env.dir.path / id));
        env.config.upsertTarget(t);
    }
    env.config.setActiveTarget("a");
    PreferencesDialog dialog(&sync);
    dialog.showPage(PreferencesDialog::Sync);
    CHECK(dialog.findChild<QLabel*>("noSyncTargets")->isHidden());
    auto* targets = dialog.findChild<QListWidget*>("syncTargets");
    REQUIRE(targets->count() == 2);
    auto* use = dialog.findChild<QPushButton*>("useForSync");
    CHECK(!use->isEnabled());
    targets->setCurrentRow(0);
    CHECK(!use->isEnabled());  // (it is used already)
    CHECK(dialog.findChild<QPushButton*>("removeSyncTarget")->isEnabled());
    targets->setCurrentRow(1);
    CHECK(use->isEnabled());
    use->click();
    CHECK(env.config.activeTarget()->id == "b");
    // the one used removed: the other is used from then on, also with a third one added
    env.config.removeTarget("b");
    CHECK(env.config.get("/sync/active") == "a");
    env.config.removeTarget("a");
    CHECK(env.config.get("/sync/active").is_null());
}

TEST_CASE("retrieve metadata window: progress, results and parent items")
{
    app();
    Env env;
    TempDir tmp;
    std::vector<MetadataProgressDialog::Job> jobs;
    auto reading = jstr(env.library.createCollection(env.lib, "Reading"), "key");
    for (auto name : {"found.pdf", "unknown.pdf", "slow.pdf"}) {
        auto file = tmp.path / name;
        writeSamplePdf(file);
        auto att = env.library.importAttachment(env.lib, file);
        if (std::string(name) == "found.pdf")  // as the browser's connector saves a PDF on its own
            env.library.updateItem(env.lib, jstr(att, "key"), [&](Json& d) {
                d["tags"] = Json::array({Json{{"tag", "to read"}}});
                d["collections"] = Json::array({reading});
            });
        jobs.push_back({qs(jstr(att, "key")), name, env.library.attachmentFile(env.lib, att)});
    }
    std::atomic<bool> release{false};
    auto retriever = [&](const fs::path& p, const std::function<void(const std::string&)>& stage)
        -> std::optional<formats::PdfMetadataMatch> {
        stage("Looking up DOI 10.1234/test");
        auto name = pathString(p.filename());
        if (name == "unknown.pdf")
            return std::nullopt;
        if (name == "slow.pdf")
            while (!release)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
        return formats::PdfMetadataMatch{
            Json{{"itemType", "journalArticle"}, {"title", "Paper for " + name}, {"DOI", "10.1234/test"}},
            "DOI 10.1234/test \u00b7 Crossref"};
    };
    MetadataProgressDialog dlg(env.lib, jobs, nullptr, retriever);
    dlg.show();
    dlg.start();
    REQUIRE(QTest::qWaitFor([&] { return dlg.foundCount() + dlg.notFoundCount() == 2; }, 5000));
    QTest::qWait(500);  // let the bar animation settle
    auto snapshots = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR");
    if (!snapshots.isEmpty())
        dlg.grab().save(snapshots + "/metadata-progress.png");
    CHECK(!dlg.isFinished());
    release = true;
    REQUIRE(QTest::qWaitFor([&] { return dlg.isFinished(); }, 5000));
    QTest::qWait(500);
    if (!snapshots.isEmpty())
        dlg.grab().save(snapshots + "/metadata-done.png");
    CHECK(dlg.foundCount() == 2);
    CHECK(dlg.notFoundCount() == 1);
    for (auto& job : jobs) {
        auto att = *env.library.item(env.lib, ss(job.key));
        bool shouldHaveParent = job.name != "unknown.pdf";
        CHECK(jstr(att, "parentItem").empty() != shouldHaveParent);
        if (shouldHaveParent) {
            auto parent = env.library.item(env.lib, jstr(att, "parentItem"));
            REQUIRE(parent);
            CHECK(jstr(*parent, "title") == "Paper for " + ss(job.name));
            CHECK(jstr(att, "title") == "PDF");
            if (job.name == "found.pdf") {  // its tags and collections: the paper's now
                CHECK((*parent)["tags"] == Json::array({Json{{"tag", "to read"}}}));
                CHECK((*parent)["collections"] == Json::array({reading}));
                CHECK(att.value("tags", Json::array()).empty());
                CHECK(att.value("collections", Json::array()).empty());
            }
        }
    }
}

namespace {

int countMath(QTextDocument* doc, QStringList* latex = nullptr)
{
    int n = 0;
    for (auto b = doc->begin(); b.isValid(); b = b.next())
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            auto f = it.fragment().charFormat();
            QString tex;
            if (f.isImageFormat() && parseMathResourceName(f.toImageFormat().name(), &tex, nullptr)) {
                ++n;
                if (latex)
                    *latex << tex;
            }
        }
    return n;
}

} // namespace

TEST_CASE("notes: Zotero math markup survives load and save")
{
    app();
    Env env;
    QTextDocument doc;
    QString note = "<div data-schema-version=\"9\"><p>Energy <span class=\"math\">$E=mc^2$</span> and "
                   "<span class=\"math\">$a &lt; b$</span> hold.</p>"
                   "<pre class=\"math\">$$\\int_0^1 x\\,dx = \\frac{1}{2}$$</pre><p>After.</p></div>";
    doc.setHtml(noteHtmlForEditor(note, env.lib, &doc));
    QStringList latex;
    CHECK(countMath(&doc, &latex) == 3);
    CHECK(latex.contains("a < b"));
    auto out = documentToNoteHtml(&doc);
    CHECK(out.contains("<span class=\"math\">$E=mc^2$</span>"));
    CHECK(out.contains("<span class=\"math\">$a &lt; b$</span>"));
    CHECK(out.contains("<pre class=\"math\">$$\\int_0^1 x\\,dx = \\frac{1}{2}$$</pre>"));
    CHECK(out.contains("<p>After.</p>"));

    auto m = renderMath("\\frac{a}{b}", false, 16, Qt::black, 1);
    CHECK(m.ok);
    CHECK(m.descent > 0);  // fractions reach below the baseline
    auto bad = renderMath("\\frac{a}{", false, 16, Qt::black, 1);
    CHECK(!bad.ok);
}

TEST_CASE("formulas MicroTeX cannot take do not bring the app down")
{
    app();
    // a style with nothing after it to style crashed MicroTeX: "\textstyle " went before
    // every inline formula, so one that began with \\ took the app with it
    for (QString tex : {"\\\\alpha", "\\\\", "\\\\ x", "\\textstyle \\\\", "\\displaystyle \\\\ x", "\\scriptstyle \\cr",
                        "\\textstyle \\hline", "\\textstyle &", "\\begin{matrix} \\displaystyle & b \\end{matrix}",
                        "\\textstyle \\textstyle  ", "\\left( \\textstyle \\right)", "\\textstyle }", "\\displaystyle "})
        for (bool display : {false, true}) {
            INFO(tex.toStdString() << (display ? " (display)" : " (inline)"));
            auto m = renderMath(tex, display, 16, Qt::black, 1);
            CHECK(!m.image.isNull());
        }
    CHECK(renderMath("-x", false, 16, Qt::black, 1).ok);  // and nothing more before others

    // and on more, found by rendering random formulas and going through its commands: nothing
    // in a command that needs something, rows and columns that are not there, a command
    // defined by itself (written out without end), something too big to draw
    for (QString tex :
         {R"(\shoveright{ })", R"(\st{ })", R"(\rlap{ })", R"(\c{ })", R"(\k{ })", R"(\mathop{ })", R"(\( \))",
          R"(\smash{ })", R"({\tiny })", R"(\scalebox{2}{ })", R"(\reflectbox{ })", R"(\resizebox{1cm}{1cm}{ })",
          R"(\rotatebox{90}{ })", R"({\tt })", R"({\sf })", R"({\sc })", R"(\undertilde{ }x)", R"(\^{ })",
          R"(\begin{array}{c}\multirow{2}{*}{ }\end{array})", R"(\begin{array}{c}\multirow{2}{*}{x}\end{array})",
          R"(\left.\begin{matrix}&\multirow{}{}{}^\makeatother\end{matrix}\right.)",
          R"(\begin{gather} x \\ \\ y \end{gather})", R"(\begin{multline}\end{multline})",
          R"(\begin{array}{cc} \\ a & \hline \end{array})", R"(\begin{matrix} {a & b} \end{matrix})",
          R"(\begin{smallmatrix} a & b \\ c & d \end{smallmatrix})", R"(\genfrac{}{}{}{99999999}{a}{b})",
          R"(\begin{matrix}\multicolumn{-9223372036854775808}{c}{x}\end{matrix})",
          R"(\longdiv{-9223372036854775808}{-1})", R"(\newcommand{\newcommand}{}\newcommand\)",
          R"(\newcommand{\ournotesa}[-1]{}\ournotesa)", R"(\newcommand{\ournotesb}{\ournotesb}\ournotesb)",
          R"(\ournotesc\newcommand{\ournotesc}{\frac{\ournotesc}{b}})", R"(x^\ournotesd\newcommand\ournotesd\ournotesd)",
          R"(\ournotese\newcommand{\ournotese}{\sqrt{\ournotese}})", R"(\newcolumntype{Q}{QQ}\begin{array}{Q}\end{array})",
          R"(\sqrt{\scalebox{1e6}x})", R"(\overrightarrow{\scalebox{1e8}x})", R"(\sqrt{\resizebox{1cm}{100000cm}{x}})",
          R"(\begin{matrix}\scalebox{1e8}x\\\hdotsfor{1}\end{matrix})"})
        for (bool display : {false, true}) {
            INFO(tex.toStdString() << (display ? " (display)" : " (inline)"));
            CHECK(!renderMath(tex, display, 16, Qt::black, 1).image.isNull());
        }
    CHECK(!renderMath(R"(\scalebox{1000}{x})", true, 16, Qt::black, 1).ok);  // too big to draw
}

TEST_CASE("formulas: what was fixed in MicroTeX still draws as before, or better")
{
    app();
    auto render = [](const QString& tex) { return renderMath(tex, true, 16, Qt::black, 1); };
    // \\ and the commands of a table in a {group} in a cell, and a column's colour
    CHECK(render(R"(\begin{array}{cc} {\multirow{2}{*}{x}} & y \\ & z \end{array})").ok);
    auto lines = render(R"(\begin{pmatrix} {a \\ b} & c \end{pmatrix})");
    CHECK(lines.ok);
    CHECK(lines.ascent + lines.descent > 1.5 * render("a").image.height());  // two lines
    auto red = render(R"(\begin{array}{>{\color{red}}c|c} x & y \\ z & w \end{array})").image;
    int reds = 0;
    for (int y = 0; y < red.height(); ++y)
        for (int x = 0; x < red.width(); ++x)
            if (QColor(red.pixel(x, y)).red() > 150 && qAlpha(red.pixel(x, y)) > 100) ++reds;
    CHECK(reds > 0);
    // what comes after a smallmatrix keeps its size; \magnification changes none
    CHECK(render(R"(\begin{smallmatrix} a \end{smallmatrix}xxxxxxxxxx)").width > render("xxxxxxxxxx").width);
    CHECK(render(R"(\magnification{5000}x)").width == render("x").width);
    // gather, multline and align at their own width, not spread over a text's
    for (QString tex : {R"(\begin{gather} a \\ b \end{gather})", R"(\begin{multline} a + b \\ = c \end{multline})",
                        R"(\begin{align} a &= b \\ c &= d \end{align})"}) {
        INFO(tex.toStdString());
        auto m = render(tex);
        CHECK(m.ok);
        CHECK(m.width < 200);
    }
}

TEST_CASE("notes: a synced note's <img> naming a file is not read; titles in tooltips stay text")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "secret.png";
    QImage red(4, 4, QImage::Format_RGB32);
    red.fill(Qt::red);
    REQUIRE(red.save(qpath(file)));
    NoteTextEdit edit;
    for (auto url : {QUrl::fromLocalFile(qpath(file)), QUrl(qpath(file))}) {
        INFO(url.toString().toStdString());
        auto v = edit.document()->resource(QTextDocument::ImageResource, url);
        CHECK(v.value<QImage>().isNull());
        CHECK(v.toByteArray().isEmpty());
    }
    edit.setHtml("<p>x <img src=\"" + qpath(file).toHtmlEscaped() + "\"> y</p>");
    CHECK(edit.toPlainText().startsWith("x "));
    // a web address is not read either way, and is still not the note's own (pasted: adopted)
    CHECK(!edit.document()->resource(QTextDocument::ImageResource, QUrl("https://example.org/a.png")).isValid());

    CHECK(asPlainText("A title") == "A title");
    auto tip = asPlainText("<img src=\"/dev/zero\"> & co");
    CHECK(!tip.contains("<img"));
    CHECK(tip.contains("&lt;img src=&quot;/dev/zero&quot;&gt; &amp; co"));
}

TEST_CASE("notes: typing $...$ makes a formula, prices stay text")
{
    app();
    NoteTextEdit edit;
    edit.resize(500, 300);
    edit.show();
    QTest::keyClicks(&edit, "Let $x^2$ be");
    QStringList latex;
    CHECK(countMath(edit.document(), &latex) == 1);
    CHECK(latex == QStringList{"x^2"});
    CHECK(edit.toPlainText().startsWith("Let "));
    CHECK(edit.toPlainText().endsWith(" be"));

    edit.clear();
    QTest::keyClicks(&edit, "It costs $5 and $10 today");
    CHECK(countMath(edit.document()) == 0);

    edit.clear();
    QTest::keyClicks(&edit, "$$\\sum_i x_i$$");
    CHECK(countMath(edit.document(), &latex) == 1);
    CHECK((edit.document()->begin().blockFormat().alignment() & Qt::AlignHCenter) != 0);
}

TEST_CASE("comments: plain text with formulas, to the editor and back")
{
    app();
    for (QString comment : {QString("a $x_y$ b"), QString("first line\n$$\\sum_i x_i$$\nlast"),
                            QString("costs $5 and $10"), QString("no formula"), QString()}) {
        NoteTextEdit edit;
        edit.setHtml(commentHtmlForEditor(comment));
        edit.prepareDocument();
        CHECK(documentToComment(edit.document()) == comment);
    }
    NoteTextEdit edit;
    edit.setHtml(commentHtmlForEditor("a $x_y$ b, costs $5 and $10"));
    CHECK(countMath(edit.document()) == 1);
}

TEST_CASE("reader: the paper's tags show in Info beside the PDF")
{
    app();
    Env env;
    auto file = env.dir.path / "sample.pdf";
    writeSamplePdf(file);
    Json tags = Json::array();
    for (auto* t : {"Computer Science - Artificial Intelligence", "Computer Science - Computer Vision and Pattern Recognition",
                    "Computer Science - Machine Learning",
                    "Electrical Engineering and Systems Science - Image and Video Processing"})
        tags.push_back(Json{{"tag", t}, {"type", 1}});
    auto paper = jstr(env.library.createItem(env.lib, Json{{"itemType", "preprint"}, {"title", "I-JEPA"}, {"tags", tags}}), "key");
    auto pdf = jstr(env.library.importAttachment(env.lib, file, paper), "key");
    MainWindow window;
    window.resize(1400, 900);
    window.show();
    QApplication::processEvents();
    window.openAttachment(env.lib, qs(pdf));
    QTest::qWait(300);
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    auto* reader = qobject_cast<ReaderTab*>(tabs->currentWidget());
    REQUIRE(reader);
    auto* context = reader->findChild<QTabWidget*>("readerContextTabs");
    context->setCurrentIndex(0);
    QTest::qWait(200);
    auto laidOut = [&] {
        std::vector<QWidget*> chips;
        for (auto* w : reader->findChildren<QWidget*>("tagChip"))
            chips.push_back(w);
        CHECK(chips.size() == 4);
        for (auto* chip : chips) {
            INFO(chip->geometry().x() << "," << chip->geometry().y() << " " << chip->width() << "x" << chip->height()
                 << " visible " << chip->isVisible() << " parent width " << chip->parentWidget()->width());
            CHECK(chip->isVisible());
            CHECK(chip->width() <= chip->parentWidget()->width());
            CHECK(chip->height() < 40);
        }
    };
    laidOut();
    // made again while Notes is in front (after a sync, say): placed when Info is shown again
    // (they were left at 640 x 480, one big pill over the others)
    context->setCurrentIndex(1);
    QTest::qWait(100);
    emit env.context.changed(0, "*", "", {});
    QTest::qWait(200);
    context->setCurrentIndex(0);
    QTest::qWait(200);
    laidOut();
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty()) {
        for (auto* area : context->findChildren<QScrollArea*>())  // (down to the tags)
            area->verticalScrollBar()->setValue(area->verticalScrollBar()->maximum());
        QTest::qWait(100);
        window.grab().save(dir + "/reader-tags.png");
    }
}

TEST_CASE("pdf view: a link rested on shows where it leads; followed, Ctrl+Left goes back, Ctrl+Right forward")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "linked.pdf";
    writeLinkedPdf(file);
    PdfView view;
    view.resize(800, 900);
    view.open(file);
    view.show();
    QApplication::processEvents();
    auto* bar = view.verticalScrollBar();
    auto onLink = view.pageToViewport(0, {102, 87}).toPoint();  // "[1]"
    auto* preview = view.linkPreview();

    // resting on it: where it leads, small: the reference's column (the right one of two), from it on
    QTest::mouseMove(view.viewport(), onLink + QPoint(0, 80));
    QTest::mouseMove(view.viewport(), onLink);
    REQUIRE(QTest::qWaitFor([&] { return preview->isVisible(); }, 2000));
    auto area = view.linkPreviewArea();
    CHECK(area.left() > 300);
    CHECK(area.left() < 330);
    CHECK(area.top() == doctest::Approx(364).epsilon(0.01));
    CHECK(preview->geometry().top() > onLink.y());  // (under the link)
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        view.grab().save(dir + "/pdf-link-preview.png");
    // off it, elsewhere: gone a moment later
    QTest::mouseMove(view.viewport(), onLink + QPoint(200, 300));
    CHECK(preview->isVisible());
    CHECK(QTest::qWaitFor([&] { return !preview->isVisible(); }, 2000));

    // into it (off the link, through the gap): kept while the mouse is in it; the wheel
    // scrolls it, down, across (Shift), Ctrl+wheel zooms it
    QTest::mouseMove(view.viewport(), onLink);
    REQUIRE(QTest::qWaitFor([&] { return preview->isVisible(); }, 2000));
    QTest::mouseMove(view.viewport(), QPoint(onLink.x(), preview->geometry().top() - 2));
    QTest::mouseMove(preview, QPoint(30, 30));
    QTest::qWait(500);
    REQUIRE(preview->isVisible());
    auto wheel = [&](int dy, Qt::KeyboardModifiers mods) {
        QPointF at(30, 30);
        QWheelEvent e(at, preview->mapToGlobal(at), QPoint(), QPoint(0, dy), Qt::NoButton, mods, Qt::NoScrollPhase, false);
        QApplication::sendEvent(preview, &e);
    };
    wheel(-120, {});  // (down)
    CHECK(view.linkPreviewArea().top() > area.top() + 5);
    CHECK(bar->value() == 0);  // (the page did not scroll)
    // (Shift and Ctrl pressed for that, on the page that has the keys, keep it)
    QTest::keyPress(&view, Qt::Key_Shift);
    CHECK(preview->isVisible());
    wheel(-120, Qt::ShiftModifier);
    QTest::keyRelease(&view, Qt::Key_Shift);
    CHECK(view.linkPreviewArea().left() > area.left() + 5);
    double wide = view.linkPreviewArea().width();
    QTest::keyPress(&view, Qt::Key_Control);
    CHECK(preview->isVisible());
    wheel(120, Qt::ControlModifier);
    QTest::keyRelease(&view, Qt::Key_Control);
    CHECK(preview->isVisible());
    CHECK(view.linkPreviewArea().width() < wide - 1);
    // a touchpad's pinch (macOS, Wayland) zooms it alone, not the page under it
    auto pinch = [&](QWidget* on, Qt::NativeGestureType type, double by) {
        QPointF at(30, 30);
        QNativeGestureEvent e(type, QPointingDevice::primaryPointingDevice(), 2, at, at, on->mapToGlobal(at), by, {});
        QApplication::sendEvent(on, &e);
    };
    wide = view.linkPreviewArea().width();
    const double zoom = view.zoom();
    pinch(preview, Qt::BeginNativeGesture, 0);
    pinch(preview, Qt::ZoomNativeGesture, 0.2);
    pinch(preview, Qt::EndNativeGesture, 0);
    CHECK(preview->isVisible());
    CHECK(view.linkPreviewArea().width() == doctest::Approx(wide / 1.2).epsilon(0.01));
    CHECK(view.zoom() == zoom);
    CHECK(bar->value() == 0);
    // out of it: gone; shown again, as it began
    QTest::mouseMove(view.viewport(), onLink + QPoint(200, 300));
    CHECK(!preview->isVisible());
    QTest::mouseMove(view.viewport(), onLink);
    REQUIRE(QTest::qWaitFor([&] { return preview->isVisible(); }, 2000));
    CHECK(view.linkPreviewArea() == area);
    QTest::mouseMove(view.viewport(), onLink + QPoint(200, 300));
    CHECK(QTest::qWaitFor([&] { return !preview->isVisible(); }, 2000));

    // followed: there; Ctrl+Left back to where it was followed from, Ctrl+Right to where that
    // went back from
    CHECK(!view.canGoBack());
    int start = bar->value();
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, onLink);
    CHECK(view.currentPage() == 2);
    REQUIRE(view.canGoBack());
    int read = bar->value() - 50;  // (looked a little further up there: the last page)
    bar->setValue(read);
    QTest::keyClick(&view, Qt::Key_Left, Qt::ControlModifier);
    CHECK(bar->value() == start);
    CHECK(view.canGoForward());
    QTest::keyClick(&view, Qt::Key_Right, Qt::ControlModifier);
    CHECK(bar->value() == read);
    CHECK(!view.canGoForward());
    QTest::keyClick(&view, Qt::Key_Left, Qt::ControlModifier);
    CHECK(bar->value() == start);

    // gone back, a link followed from elsewhere: the newest, what was forward of it gone
    view.goToPage(1);
    int page2 = bar->value();
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, view.pageToViewport(1, {120, 87}).toPoint());
    CHECK(view.currentPage() == 0);
    CHECK(!view.canGoForward());
    int top = bar->value();
    QTest::keyClick(&view, Qt::Key_Right, Qt::ControlModifier);
    CHECK(bar->value() == top);
    QTest::keyClick(&view, Qt::Key_Left, Qt::ControlModifier);
    CHECK(bar->value() == page2);
    CHECK(!view.canGoBack());
    // the mouse's side buttons too; a zoom between keeps the place
    QTest::mouseClick(view.viewport(), Qt::ForwardButton, {}, QPoint(10, 10));
    CHECK(bar->value() == top);
    view.zoomIn();
    QTest::mouseClick(view.viewport(), Qt::BackButton, {}, QPoint(10, 10));
    CHECK(view.currentPage() == 1);
    CHECK(view.pageToViewport(1, {0, 0}).y() == doctest::Approx(view.pageToViewport(1, {0, 0}).y()));
}

TEST_CASE("dark pages: a part of a page darkened stays dark beside a picture outside it, and keeps one inside")
{
    app();
    pdf::Size page{612, 792};
    // a part of a page (as the link preview draws), a picture of the page far below it
    QImage part(100, 50, QImage::Format_RGB888);
    part.fill(Qt::white);
    darkenPage(part, {pdf::Rect{0, 500, 100, 600}}, 1.0, page);
    CHECK(part.pixelColor(50, 25).lightness() < 40);  // (it came back white: all of it drawn again)
    // a picture in it: its own colours
    QImage withPicture(100, 50, QImage::Format_RGB888);
    withPicture.fill(Qt::white);
    QPainter(&withPicture).fillRect(QRect(10, 10, 20, 20), Qt::red);
    darkenPage(withPicture, {pdf::Rect{10, 10, 30, 30}}, 1.0, page);
    CHECK(withPicture.pixelColor(20, 20) == QColor(Qt::red));
    CHECK(withPicture.pixelColor(60, 25).lightness() < 40);
}

TEST_CASE("main window: the status is written at the window's right, not under what is being read")
{
    app();
    Env env;
    MainWindow window;
    window.resize(1400, 800);
    window.show();
    QApplication::processEvents();
    auto* status = window.statusBar()->findChild<QLabel*>("statusMessage");
    REQUIRE(status);
    emit window.findChild<LibraryView*>()->statusMessage("Syncing");
    CHECK(status->text() == "Syncing");
    auto image = status->grab().toImage();
    int leftmost = image.width();
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < leftmost; ++x)
            if (image.pixelColor(x, y) != image.pixelColor(0, 0))
                leftmost = x;
    CHECK(image.width() > 1000);
    CHECK(leftmost > image.width() * 3 / 4);
    CHECK(leftmost < image.width());
}

TEST_CASE("pdf view: a citation the PDF does not link is marked, rested on shows its entry, and is followed")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeTextPdf(file, {{{72, 100, "As shown in [2] before, and here at no number."}},
                        {{72, 100, "References"},
                         {72, 300, "[1] A. Author. The first paper."},
                         {72, 320, "[2] B. Author. The second paper."},
                         {72, 340, "[3] C. Author. The third paper."}}});
    auto doc = pdf::Document::open(file);
    REQUIRE(doc->links(0).size() == 1);
    auto link = doc->links(0)[0];
    QRectF box(link.rect.x0, link.rect.y0, link.rect.width(), link.rect.height());
    PdfView view;
    view.resize(800, 900);
    view.open(file);
    view.show();
    auto onLink = view.pageToViewport(0, box.center()).toPoint();
    auto blueInk = [&] {
        auto img = view.viewport()->grab().toImage();
        double d = img.devicePixelRatio();
        QRect pixels(QPointF(view.pageToViewport(0, box.topLeft()) * d).toPoint(),
                     QPointF(view.pageToViewport(0, box.bottomRight()) * d).toPoint());
        int blue = 0;
        for (int y = pixels.top(); y <= pixels.bottom(); ++y)
            for (int x = pixels.left(); x <= pixels.right(); ++x) {
                auto c = img.pixelColor(x, y);
                blue += c.blue() > c.red() + 60 && c.blue() > c.green() + 30;
            }
        return blue;
    };
    CHECK(QTest::qWaitFor([&] { return blueInk() > 0; }));

    QTest::mouseMove(view.viewport(), onLink + QPoint(0, 80));
    QTest::mouseMove(view.viewport(), onLink);
    REQUIRE(QTest::qWaitFor([&] { return view.linkPreview()->isVisible(); }, 2000));
    CHECK(view.linkPreviewArea().top() == doctest::Approx(link.y - 8).epsilon(0.01));

    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, onLink);
    CHECK(view.currentPage() == 1);
    CHECK(view.canGoBack());
    QTest::keyClick(&view, Qt::Key_Left, Qt::ControlModifier);
    CHECK(view.currentPage() == 0);
}

namespace {

double shine(const QColor& c)
{
    auto linear = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * linear(c.redF()) + 0.7152 * linear(c.greenF()) + 0.0722 * linear(c.blueF());
}
double contrastOf(const QColor& a, const QColor& b)
{
    double x = shine(a) + 0.05, y = shine(b) + 0.05;
    return std::max(x, y) / std::min(x, y);
}

} // namespace

TEST_CASE("page colours: ink and colours are read on the paper of any gray, and keep their hues")
{
    app();
    for (bool dark : {true, false})
        for (int tone : {0, 15, 30, 45, 60, 80, 100}) {
            PageLook look{dark, tone};
            CAPTURE(dark);
            CAPTURE(tone);
            auto paper = pageToneColor(dark, tone);
            CHECK(pageColor(Qt::white, look) == paper);
            auto ink = pageColor(Qt::black, look);
            CHECK(ink.saturation() == 0);
            CHECK(contrastOf(ink, paper) > (tone <= 45 ? 8 : tone <= 60 ? 7 : 3.9));
            CHECK((ink.lightness() > paper.lightness()) == dark);
            for (auto name : {"#0000ff", "#ff0000", "#008000", "#2665ab", "#7a1fa2"}) {
                if (!look.changesPage())
                    break;
                CAPTURE(name);
                auto c = pageColor(QColor(name), look);
                CHECK(contrastOf(c, paper) > (tone <= 45 ? 4.5 : tone <= 60 ? 4 : 2.4));
                int turned = std::abs(c.hslHue() - QColor(name).hslHue()) % 360;
                CHECK(std::min(turned, 360 - turned) < 22);  // (a blue is a blue, no violet)
                CHECK(c.hslSaturation() > 60);
            }
            // grays stay in their order, faint tints faint
            int before = -1;
            for (int v = 255; v >= 0; v -= 5) {
                int l = std::abs(pageColor(QColor(v, v, v), look).lightness() - paper.lightness());
                CHECK(l >= before);
                before = l;
            }
            CHECK(contrastOf(pageColor("#fff4c0", look), paper) < 1.35);
        }
    CHECK(pageColor("#1234ab", {false, 0}) == QColor("#1234ab"));
    // while the slider moves: the paper as it will be
    for (auto [from, to] : {std::pair(0, 60), std::pair(60, 10), std::pair(45, 45), std::pair(100, 0)})
        for (bool dark : {true, false}) {
            QImage one(1, 1, QImage::Format_RGB32);
            one.fill(pageToneColor(dark, from));
            QPainter(&one).fillRect(one.rect(), toneVeil(dark, from, to));
            CHECK(std::abs(one.pixelColor(0, 0).red() - pageToneColor(dark, to).red()) <= 1);
        }
}

TEST_CASE("page colours: a chart is adapted to dark paper, the photos in it and beside it are not")
{
    app();
    QImage page(1200, 1000, QImage::Format_RGB888);
    page.fill(Qt::white);
    QImage photo(300, 220, QImage::Format_RGB888);
    std::mt19937 random(7);
    for (int y = 0; y < photo.height(); ++y)
        for (int x = 0; x < photo.width(); ++x) {
            int grain = int(random() % 9) - 4;
            photo.setPixelColor(x, y, QColor(std::clamp(60 + x / 2 + grain, 0, 255), std::clamp(40 + y / 2 + grain, 0, 255), std::clamp(90 + (x + y) / 6 + grain, 0, 255)));
        }
    {
        QPainter p(&page);
        p.setRenderHint(QPainter::Antialiasing);
        // a chart with bars and words, a photo in it and a ball cut out of its ground
        p.setPen(QPen(Qt::black, 2));
        p.drawRect(60, 60, 1000, 500);
        p.fillRect(100, 300, 60, 200, QColor("#1f77b4"));
        p.fillRect(200, 200, 60, 300, QColor("#ffcc99"));
        QFont f = p.font();
        f.setPixelSize(26);
        p.setFont(f);
        p.drawText(100, 110, "Average reward of four policies");
        p.drawImage(600, 200, photo);
        QRadialGradient ball(QPointF(420, 330), 90, QPointF(390, 300));
        ball.setColorAt(0, QColor(250, 190, 150));
        ball.setColorAt(1, QColor(70, 30, 20));
        p.setPen(Qt::NoPen);
        p.setBrush(ball);
        p.drawEllipse(QPointF(420, 330), 90, 90);
        p.drawImage(100, 700, photo);  // a picture of its own
    }
    std::vector<pdf::Rect> pictures{{30, 30, 530, 280}, {50, 350, 200, 460}};
    pdf::Size size{600, 500};
    auto found = findPhotos(page, 2, pictures, size);
    REQUIRE(found.boxes.size() == 2);
    auto& inside = found.boxes[0].y0 < 300 ? found.boxes[0] : found.boxes[1];
    CHECK(std::abs(inside.x0 - 300) < 1.6);
    CHECK(std::abs(inside.y0 - 100) < 1.6);
    CHECK(std::abs(inside.x1 - 450) < 1.6);
    CHECK(std::abs(inside.y1 - 210) < 1.6);
    CHECK(found.isCut(210, 165));
    CHECK_FALSE(found.isCut(60, 180));  // (a bar)
    CHECK_FALSE(found.isCut(100, 50));  // (words)

    PageLook look{true, 20};
    auto paper = pageToneColor(true, 20);
    auto shown = page;
    showPage(shown, look, found, pictures, 2, size);
    CHECK(shown.pixelColor(500, 100) == paper);  // the chart's white
    CHECK(shown.pixelColor(1100, 900) == paper);
    CHECK(contrastOf(shown.pixelColor(130, 400), paper) > 4);  // its blue bar
    for (auto at : {QPoint(700, 300), QPoint(620, 215), QPoint(890, 410), QPoint(200, 800)})  // the photos
        CHECK(std::abs(shown.pixelColor(at).lightness() - page.pixelColor(at).lightness()) < 12);  // (what is bright, a little less)
    CHECK(shown.pixelColor(700, 300) == page.pixelColor(700, 300));
    CHECK(shown.pixelColor(400, 310).lightness() > shown.pixelColor(480, 390).lightness() + 40);  // the ball: lit as it was
    CHECK(shown.pixelColor(420, 225) == paper);  // and white around it is the paper
    // a part of the page: the same
    auto part = page.copy(550, 150, 400, 300);
    showPage(part, look, found, pictures, 2, size, {275, 75});
    CHECK(part == shown.copy(550, 150, 400, 300));
    // turned off: pictures as they are, white and all
    look.adapt = false;
    shown = page;
    showPage(shown, look, found, pictures, 2, size);
    CHECK(shown.pixelColor(500, 100) == QColor(Qt::white));
}

TEST_CASE("page colours: a photo has no light line about it on dark paper, at any size")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "pictures.pdf";
    writePicturesPdf(file);
    auto doc = pdf::Document::open(file);
    const auto pictures = doc->imageRects(0);
    REQUIRE(pictures.size() == 2);
    PagePhotos photos;
    PageLook look{true, 25};
    const auto paper = pageToneColor(true, 25);
    for (double scale : {1.3, 2.0, 2.7, 4.3, 6.4}) {  // (looked for in the first, small one)
        CAPTURE(scale);
        auto img = doc->render(0, (float)scale);
        QImage page = QImage(img.pixels.data(), img.width, img.height, img.stride, QImage::Format_RGB888).copy();
        auto& found = photos.of(*doc, 0, page, scale);
        REQUIRE(found.boxes.size() == 2);
        showPage(page, look, found, pictures, scale, doc->pageSize(0));
        int lightest = 0;
        for (QRectF edge : {QRectF(72.4, 400.3, 200, 150), QRectF(220, 140, 130, 120)})
            for (int y = int((edge.top() - 4) * scale); y < (edge.bottom() + 4) * scale; ++y)
                for (int x = int((edge.left() - 4) * scale); x < (edge.right() + 4) * scale; ++x)
                    lightest = std::max(lightest, qGray(page.pixel(x, y)));
        CHECK(lightest < 115);  // (the photo's own lightest; its rim half white was about 170)
        CHECK(page.pixelColor(int(60 * scale), int(450 * scale)) == paper);
    }
    // what stays as it is while the slider moves
    auto plain = doc->render(0, 3);
    const auto edges = photoEdges(QImage(plain.pixels.data(), plain.width, plain.height, plain.stride, QImage::Format_RGB888).copy(),
                                  photos.of(*doc, 0), 3);
    REQUIRE(edges.size() == 2);
    CHECK(keptParts(look, edges, pictures, doc->pageSize(0)).size() == 2);
    look.adapt = false;
    CHECK(keptParts(look, edges, pictures, doc->pageSize(0)).at(0).width() > 299);  // (whole pictures)
    look = {false, 40};
    CHECK(keptParts(look, edges, pictures, doc->pageSize(0)).size() == 2);
    look.dimPictures = true;  // (the phone's light pages: they are dimmed with the paper)
    CHECK(keptParts(look, edges, pictures, doc->pageSize(0)).empty());
}

TEST_CASE("page colours: a thin light frame or a soft shadow about a photo is no gray band on dark paper; its light rim stays")
{
    app();
    // a light photo, a wall with dark things before it, in a frame of light gray; a dark one that throws
    // a shadow all around; on white, `scale` pixels a point
    for (int scale : {2, 4}) {
        CAPTURE(scale);
        const int k = scale / 2;
        QImage page(1200 * k, 700 * k, QImage::Format_RGB888);
        page.fill(Qt::white);
        std::mt19937 random(7);
        const QRect light(100 * k, 100 * k, 480 * k, 300 * k), dark(700 * k, 100 * k, 360 * k, 300 * k);
        {
            QPainter p(&page);
            p.setPen(Qt::NoPen);
            p.fillRect(light.adjusted(-3 * k, -3 * k, 3 * k, 3 * k), QColor(211, 211, 211));
            for (int n = 12 * k; n > 0; --n) {
                p.setBrush(QColor(0, 0, 0, std::max(1, 9 / k)));
                p.drawRoundedRect(dark.adjusted(-n, -n, n, n), n, n);
            }
        }
        for (int y = light.top(); y <= light.bottom(); ++y)
            for (int x = light.left(); x <= light.right(); ++x) {
                const int grain = int(random() % 11), u = (x - light.left()) / k, v = (y - light.top()) / k;
                QColor c(230 + grain, 228 + grain - v / 60, 224 + grain - v / 40);
                if (u % 80 > 30 && u % 80 < 58 && v > 3 + (u / 80) * 2 && v < 250)  // (each begins a little lower than the last)
                    c = QColor(40 + grain * 4 + v / 6, 44 + grain * 3, 60 + grain * 5 + u / 12);
                page.setPixelColor(x, y, c);
            }
        for (int y = dark.top(); y <= dark.bottom(); ++y)
            for (int x = dark.left(); x <= dark.right(); ++x) {
                const int grain = int(random() % 9), u = (x - dark.left()) / k, v = (y - dark.top()) / k;
                page.setPixelColor(x, y, QColor(50 + u / 5 + grain, 40 + v / 6 + grain, 80 + (u + v) / 9 + grain));
            }
        const std::vector<pdf::Rect> pictures{{40, 40, 560, 220}};
        const pdf::Size size{600, 350};
        QImage small = scale == 2 ? page : page.scaled(1200, 700, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB888);
        auto found = findPhotos(small, 2, pictures, size);
        REQUIRE(found.boxes.size() == 2);
        auto shown = page;
        PageLook look{true, 0};
        const auto boxes = showPage(shown, look, found, pictures, scale, size);
        const int paper = pageToneColor(true, 0).red();
        for (const QRect& photo : {light, dark}) {
            int most = 0, at = 0;
            for (int n = 2; n < 14 * k; ++n)  // (a pixel may be mixed)
                for (int m = 20; m < 100; m += 7) {
                    const int x = photo.left() + photo.width() * m / 120, y = photo.top() + photo.height() * m / 120;
                    for (QPoint q : {QPoint(photo.left() - n, y), QPoint(photo.right() + n, y), QPoint(x, photo.top() - n), QPoint(x, photo.bottom() + n)})
                        if (qGray(shown.pixel(q)) > most) {
                            most = qGray(shown.pixel(q));
                            at = n;
                        }
                }
            CAPTURE(at);
            CHECK(most <= paper + 8);  // (the last of the shadow)
        }
        // the wall is as light at its rim as farther in
        const int inside = qGray(shown.pixel(light.left() + 10 * k, light.top() + 20 * k));
        CHECK(inside > 170);
        for (int n = 1; n < 12 * k; ++n) {
            CAPTURE(n);
            CHECK(std::abs(qGray(shown.pixel(light.left() + 10 * k, light.top() + n)) - inside) < 14);
            CHECK(std::abs(qGray(shown.pixel(light.left() + n, light.top() + 20 * k)) - inside) < 14);
        }
        // parts of the page, with what was told of the whole of it, are as the whole is
        Photos exact;
        auto whole = page;
        showPage(whole, look, found, pictures, scale, size, {}, &exact);
        REQUIRE(exact.about.size() == 2);
        for (QRect part : {QRect(90 * k, 90 * k, 60 * k, 40 * k), QRect(560 * k, 380 * k, 200 * k, 40 * k), QRect(300 * k, 85 * k, 90 * k, 200 * k)}) {
            auto one = page.copy(part);
            showPage(one, look, exact, pictures, scale, size, {float(part.x()) / scale, float(part.y()) / scale});
            int off = 0;
            for (int y = 0; y < one.height(); ++y)
                for (int x = 0; x < one.width(); ++x)
                    off += std::abs(qGray(one.pixel(x, y)) - qGray(whole.pixel(part.x() + x, part.y() + y))) > 12;
            CHECK(off <= one.width() * one.height() / 200);
        }
        // on gray light paper a frame is a frame
        shown = page;
        look = {false, 40};
        showPage(shown, look, found, pictures, scale, size);
        CHECK(qGray(shown.pixel(light.left() - 2 * k, light.center().y())) < qGray(shown.pixel(20 * k, 20 * k)) - 15);
    }
}

TEST_CASE("page colours: photos side by side, framed, with a shadow, round corners, and words under them")
{
    app();
    // two photos with white between them in one picture; one with a frame and round corners, one that throws a shadow
    QImage page(1200, 900, QImage::Format_RGB888);
    page.fill(Qt::white);
    std::mt19937 random(5);
    auto photo = [&](int w, int h) {
        QImage p(w, h, QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                int grain = int(random() % 9);
                p.setPixelColor(x, y, QColor(50 + x / 6 + grain, 40 + y / 6 + grain, 80 + (x + y) / 9 + grain));
            }
        return p;
    };
    {
        QPainter p(&page);
        p.setRenderHint(QPainter::Antialiasing);
        for (int k = 14; k > 0; --k) {  // the shadow, to the right and below
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, 9));
            p.drawRoundedRect(QRectF(660 + 4, 100 + 4, 400 + k, 300 + k), k, k);
        }
        p.drawImage(660, 100, photo(400, 300));
        QPainterPath round;
        round.addRoundedRect(QRectF(100, 100, 500, 300), 36, 36);
        p.setClipPath(round);
        p.drawImage(100, 100, photo(500, 300));
        p.setClipping(false);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(Qt::black, 3));
        p.drawPath(round);
        QFont f = p.font();
        f.setPixelSize(24);
        p.setFont(f);
        p.drawText(QRect(100, 420, 500, 40), Qt::AlignCenter, "Words under a photo");
        p.drawImage(100, 500, photo(500, 300));
        p.fillRect(100, 500, 120, 34, Qt::white);  // a label in its corner
        p.drawText(QRect(100, 500, 120, 34), Qt::AlignCenter, "Label");
    }
    std::vector<pdf::Rect> pictures{{40, 40, 560, 410}};
    auto found = findPhotos(page, 2, pictures, {600, 450});
    auto shown = page;
    PageLook look{true, 0};
    auto boxes = showPage(shown, look, found, pictures, 2, {600, 450});
    const auto paper = pageToneColor(true, 0);
    auto lightest = [&](QRect r) {
        int most = 0;
        for (int y = r.top(); y <= r.bottom(); ++y)
            for (int x = r.left(); x <= r.right(); ++x)
                most = std::max(most, qGray(shown.pixel(x, y)));
        return most;
    };
    CHECK(shown.pixelColor(330, 250) == page.pixelColor(330, 250));  // the photos, as they are
    CHECK(shown.pixelColor(860, 250) == page.pixelColor(860, 250));
    CHECK(shown.pixelColor(350, 650) == page.pixelColor(350, 650));
    CHECK(shown.pixelColor(630, 250) == paper);       // the white between them
    CHECK(shown.pixelColor(104, 104) == paper);       // and in a round corner
    CHECK(lightest({90, 90, 30, 30}) < 100);          // no light line there, nor about the photos
    CHECK(lightest({200, 92, 300, 20}) < 100);
    CHECK(lightest({1050, 200, 60, 100}) < 170);      // (the photo's own lightest is about 150)
    CHECK(lightest({100, 420, 500, 40}) > 180);       // the words: light on dark
    CHECK(shown.pixelColor(106, 506).lightness() > 200);  // the label is the photo's
    CHECK(boxes.size() >= 2);
}

TEST_CASE("pdf view: while the slider moves, a picture's white is the paper, and its photo stays")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "pictures.pdf";
    writePicturesPdf(file);
    setPageTone(true, 0);
    PdfView view;
    view.resize(900, 1100);
    view.open(file);
    view.setDarkPages(true);
    view.fitPage();
    view.show();
    auto shownAt = [&](double x, double y) {
        auto img = view.viewport()->grab().toImage();
        return img.pixelColor((view.pageToViewport(0, {x, y}) * img.devicePixelRatio()).toPoint());
    };
    REQUIRE(QTest::qWaitFor([&] { return view.renderedPages() > 0 && shownAt(180, 200) == pageToneColor(true, 0); }));
    QTest::qWait(500);  // (drawn at its own size: a colour may be one off in an image of another)
    const auto photo = shownAt(300, 200), own = shownAt(200, 480);
    for (int tone : {70, 20}) {  // lighter, and darker
        setPageTone(true, tone);
        emit env.context.pageToneChanged();
        for (bool drawnAnew : {false, true}) {
            CAPTURE(tone);
            CAPTURE(drawnAnew);
            if (drawnAnew)
                QTest::qWait(500);
            const int paper = pageToneColor(true, tone).red();
            CHECK(std::abs(shownAt(30, 200).red() - paper) <= 2);
            CHECK(std::abs(shownAt(180, 200).red() - paper) <= 2);  // (the drawing's white: no block)
            CHECK(shownAt(300, 200).name().toStdString() == photo.name().toStdString());
            CHECK(shownAt(200, 480).name().toStdString() == own.name().toStdString());
        }
    }
    setPageTone(true, 0);
    // light pages as they are, and the slider's first move
    view.setDarkPages(false);
    REQUIRE(QTest::qWaitFor([&] { return shownAt(180, 200) == QColor(Qt::white); }));
    QTest::qWait(300);
    const auto lit = shownAt(300, 200);
    setPageTone(false, 60);
    emit env.context.pageToneChanged();
    CHECK(std::abs(shownAt(180, 200).red() - pageToneColor(false, 60).red()) <= 2);
    CHECK(shownAt(300, 200) == lit);
    setPageTone(false, 0);
}

TEST_CASE("pdf view: zoomed in far, a page is drawn in parts: few bytes, never blank, and pixel for pixel as all of it")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "lines.pdf";
    std::vector<std::vector<PdfTextLine>> pages(4);
    for (auto& page : pages)
        for (int i = 0; i < 48; ++i)
            page.push_back({40, 20 + i * 15.5, std::to_string(i) + " words enough to go from one side of the page to the other, or nearly so, " + std::to_string(i)});
    writeTextPdf(file, pages);
    auto doc = pdf::Document::open(file);
    PdfView view;
    view.resize(900, 700);
    for (bool dark : {false, true}) {
        CAPTURE(dark);
        view.setDarkPages(dark);
        setPageTone(dark, 0);
        view.open(file);
        view.show();
        view.setZoom(1);
        REQUIRE(QTest::qWaitFor([&] { return view.isSharp(); }, 10000));
        const auto usual = view.imageBytes();
        // (all of a page at 800 %, as it was kept before: 165 MB)
        const float scale = float(8 * 96 / 72.0 * view.devicePixelRatioF());
        auto all = doc->render(0, scale, true, dark);
        QImage whole = QImage(all.pixels.data(), all.width, all.height, all.stride, QImage::Format_RGB888).copy();
        all = {};
        if (dark)
            showPage(whole, {true, 0, true, true}, {}, {}, scale, {612, 792});
        auto shown = [&] { return view.viewport()->grab().toImage().convertToFormat(QImage::Format_RGB888); };
        // how much of what is shown is not as the whole page has it there, and how much ink is on it
        struct Seen {
            int other = 0, ink = 0, inkThere = 0, asked = 0;
        };
        auto compare = [&](const QImage& image) {
            Seen seen;
            const double dpr = view.devicePixelRatioF();
            const QPointF at = view.pageToViewport(0, {0, 0}) * dpr;
            const QPoint corner(int(std::lround(at.x())), int(std::lround(at.y())));
            const QColor paper = pageToneColor(dark, 0);
            for (int y = 0; y < image.height(); y += 3)
                for (int x = 0; x < image.width(); x += 3) {
                    const QPoint on = QPoint(x, y) - corner;
                    if (!whole.rect().contains(on))
                        continue;
                    const QColor is = image.pixelColor(x, y), should = whole.pixelColor(on);
                    ++seen.asked;
                    seen.other += is != should;
                    seen.ink += std::abs(is.lightness() - paper.lightness()) > 60;
                    seen.inkThere += std::abs(should.lightness() - paper.lightness()) > 60;
                }
            return seen;
        };
        qint64 most = 0;
        // in, a step at a time: something is always there
        for (double zoom = 1; zoom < 8; zoom = std::min(8.0, zoom * 1.35)) {
            view.setZoom(zoom, {300, 200});
            const auto image = shown();
            const int paper = pageToneColor(dark, 0).lightness();
            int ink = 0;
            for (int y = 0; y < image.height(); y += 2)
                for (int x = 0; x < image.width(); x += 2)
                    ink += std::abs(image.pixelColor(x, y).lightness() - paper) > 60 && view.pageToViewport(0, {0, 0}).x() < x;
            CHECK(ink > 300);
            QTest::qWait(15);
            most = std::max(most, view.imageBytes());
        }
        view.setZoom(8, {300, 200});
        auto seen = compare(shown());
        CHECK(seen.asked > 10000);
        CHECK(seen.ink > seen.inkThere * 0.6);
        REQUIRE(QTest::qWaitFor([&] { return view.isSharp(); }, 10000));
        seen = compare(shown());
        CHECK(seen.inkThere > 500);
        CHECK(seen.other == 0);
        // moved about: as much as there should be, and right again as soon as it rests
        for (int k = 0; k < 90; ++k) {
            auto* bar = k % 45 < 22 ? view.verticalScrollBar() : view.horizontalScrollBar();
            bar->setValue(bar->value() + (k < 45 ? 70 : -55));
            seen = compare(shown());
            CHECK(seen.ink >= seen.inkThere * 0.6);
            QTest::qWait(5);
            most = std::max(most, view.imageBytes());
        }
        REQUIRE(QTest::qWaitFor([&] { return view.isSharp(); }, 10000));
        CHECK(compare(shown()).other == 0);
        QTest::qWait(300);  // (what is asked for ahead is there as well)
        most = std::max(most, view.imageBytes());
        CHECK(most < (100 << 20));
        CHECK(compare(shown()).other == 0);
        // and out again
        view.setZoom(1, {300, 200});
        CHECK(QTest::qWaitFor([&] { return view.isSharp() && view.imageBytes() < 2 * usual + (24 << 20); }, 10000));
    }
    setPageTone(true, 0);
}

TEST_CASE("pdf view: a minimised window lets go of all but the page in sight, and is right again when it is back")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "pages.pdf";
    writeManyPagesPdf(file, 12);
    PdfView view;
    view.resize(900, 700);
    view.setReleaseDelays(30, 60);
    view.open(file);
    view.show();
    view.setZoom(8);
    REQUIRE(QTest::qWaitFor([&] { return view.isSharp(); }, 10000));
    QTest::qWait(300);
    const auto before = view.viewport()->grab().toImage();
    const auto bytes = view.imageBytes();
    REQUIRE(view.renderedPages() >= 1);
    for (const bool onWindows : {false, true}) {  // (there it is told that it is seen while it is minimised)
        CAPTURE(onWindows);
        if (onWindows)
            view.setWindowState(Qt::WindowMinimized);
        QHideEvent hide;
        QSpontaneKeyEvent::setSpontaneous(&hide);  // (as the system tells it)
        qApp->notify(&view, &hide);  // (sendEvent would say that it was not)
        if (onWindows) {
            QShowEvent show;
            QSpontaneKeyEvent::setSpontaneous(&show);
            qApp->notify(&view, &show);
        }
        REQUIRE(QTest::qWaitFor([&] { return !view.isRendering(); }, 5000));
        CHECK(view.imageBytes() < bytes);
        CHECK(view.imageBytes() < (20 << 20));
        CHECK(view.renderedPages() >= 1);
        if (onWindows) {
            view.setWindowState(Qt::WindowNoState);
        } else {
            QShowEvent show;
            QSpontaneKeyEvent::setSpontaneous(&show);
            qApp->notify(&view, &show);
        }
        CHECK(view.renderedPages() >= 1);  // (something is seen at once)
        REQUIRE(QTest::qWaitFor([&] { return view.isRendering() && view.isSharp(); }, 10000));
        CHECK(view.viewport()->grab().toImage() == before);
    }
}

TEST_CASE("pdf view: a page drawn in parts leaves no line between them, wherever the view is in its window")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "black.pdf";
    {
        std::string body = "0 0 0 rg 0 0 595 842 re f", pdf = "%PDF-1.4\n";
        std::vector<size_t> at;
        for (auto& object : {std::string("<</Type/Catalog/Pages 2 0 R>>"), std::string("<</Type/Pages/Kids[3 0 R]/Count 1>>"),
                             std::string("<</Type/Page/Parent 2 0 R/MediaBox[0 0 595 842]/Contents 4 0 R>>"),
                             "<</Length " + std::to_string(body.size()) + ">>stream\n" + body + "\nendstream"}) {
            at.push_back(pdf.size());
            pdf += std::to_string(at.size()) + " 0 obj" + object + "endobj\n";
        }
        const auto table = pdf.size();
        pdf += "xref\n0 5\n0000000000 65535 f \n";
        for (auto offset : at) {
            char line[32];
            std::snprintf(line, sizeof line, "%010zu 00000 n \n", offset);
            pdf += line;
        }
        pdf += "trailer<</Size 5/Root 1 0 R>>\nstartxref\n" + std::to_string(table) + "\n%%EOF\n";
        std::ofstream(file, std::ios::binary) << pdf;
    }
#ifndef OURNOTES_TEST_BACKING_STORE
    MESSAGE("Qt's private headers are not there: the pixels are not compared");
#else
    for (const QPoint corner : {QPoint(0, 0), QPoint(1, 0), QPoint(0, 1), QPoint(2, 2), QPoint(3, 5), QPoint(4, 10)}) {
        CAPTURE(corner.x());
        CAPTURE(corner.y());
        QWidget window;
        window.resize(720, 560);
        PdfView view(&window);
        view.setGeometry(QRect(corner, QSize(700, 540)));
        view.setFrameShape(QFrame::NoFrame);
        view.open(file);
        window.show();
        view.setZoom(9);
        REQUIRE(QTest::qWaitFor([&] { return view.isSharp(); }, 10000));
        view.horizontalScrollBar()->setValue(900);
        view.verticalScrollBar()->setValue(1100);
        int lines = 0;
        for (int step = 0; step < 40; ++step) {
            view.horizontalScrollBar()->setValue(view.horizontalScrollBar()->value() + 37);
            view.verticalScrollBar()->setValue(view.verticalScrollBar()->value() + 23);
            REQUIRE(QTest::qWaitFor([&] { return view.isSharp(); }, 10000));
            QCoreApplication::processEvents();
            const auto shown = window.backingStore()->handle()->toImage().convertToFormat(QImage::Format_RGB32);
            const double dpr = window.devicePixelRatioF();
            const QRect in = QRectF(QPointF(view.viewport()->mapTo(&window, QPoint(2, 2))) * dpr, QSizeF(660, 500) * dpr).toRect();
            int light = 0;
            for (int y = in.top(); y < in.bottom(); ++y)
                for (int x = in.left(); x < in.right(); ++x)
                    light += qGray(shown.pixel(x, y)) > 8;
            lines += light > 0;
        }
        CHECK(lines == 0);
    }
#endif
}

TEST_CASE("pdf view: the page colour changes while a page is zoomed in far: its paper at once, its photo stays")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "pictures.pdf";
    writePicturesPdf(file);
    setPageTone(true, 0);
    PdfView view;
    view.resize(900, 700);
    view.open(file);
    view.setDarkPages(true);
    view.show();
    view.setZoom(6);
    // in sight: the drawing's white (180, 200) and its photo (300, 200)
    auto place = [&] {
        view.horizontalScrollBar()->setValue(int(view.horizontalScrollBar()->value() + view.pageToViewport(0, {200, 0}).x()));
        view.verticalScrollBar()->setValue(int(view.verticalScrollBar()->value() + view.pageToViewport(0, {0, 160}).y()));
    };
    place();
    auto shownAt = [&](double x, double y) {
        auto img = view.viewport()->grab().toImage();
        const QPoint at = (view.pageToViewport(0, {x, y}) * img.devicePixelRatio()).toPoint();
        REQUIRE(img.rect().contains(at));
        return img.pixelColor(at);
    };
    REQUIRE(QTest::qWaitFor([&] { return view.isSharp() && shownAt(215, 200) == pageToneColor(true, 0); }, 10000));
    QTest::qWait(300);
    const auto photo = shownAt(262, 200);
    CHECK(photo != pageToneColor(true, 0));
    for (int tone : {70, 20}) {
        setPageTone(true, tone);
        emit env.context.pageToneChanged();
        for (bool drawnAnew : {false, true}) {
            CAPTURE(tone);
            CAPTURE(drawnAnew);
            if (drawnAnew) {
                CHECK(QTest::qWaitFor([&] { return view.isSharp(); }, 10000));
                QTest::qWait(100);
            }
            CHECK(std::abs(shownAt(215, 200).red() - pageToneColor(true, tone).red()) <= 2);
            const auto now = shownAt(262, 200);
            CHECK(std::abs(now.red() - photo.red()) + std::abs(now.green() - photo.green()) + std::abs(now.blue() - photo.blue()) <= 6);
        }
    }
    setPageTone(true, 0);
}

TEST_CASE("pdf view: a link up the side whose box cuts its letters is blue all over, and lit under the pointer")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "side.pdf";
    {   // arXiv's line up the side of a first page: the link's box covers the upper half of the letters
        std::string content = "BT /F1 20 Tf 0.5 g 0 1 -1 0 40 200 Tm (arXiv:2603.03279v3  [cs.RO]) Tj ET\n"
                              "BT /F1 20 Tf 0 g 200 500 Td (plain words) Tj ET\n";
        std::string pdf = "%PDF-1.4\n1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                          "2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 >> endobj\n"
                          "3 0 obj << /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 4 0 R /Annots [6 0 R] "
                          "/Resources << /Font << /F1 5 0 R >> >> >> endobj\n4 0 obj << /Length " +
                          std::to_string(content.size()) + " >> stream\n" + content +
                          "endstream endobj\n5 0 obj << /Type /Font /Subtype /Type1 /BaseFont /Helvetica >> endobj\n"
                          "6 0 obj << /Type /Annot /Subtype /Link /Rect [22 195 33 460] /Border [0 0 0] "
                          "/A << /S /URI /URI (https://arxiv.org/abs/2603.03279v3) >> >> endobj\n"
                          "xref\n0 7\n0000000000 65535 f \ntrailer << /Size 7 /Root 1 0 R >>\nstartxref\n0\n%%EOF\n";
        std::ofstream(file, std::ios::binary) << pdf;
    }
    auto doc = pdf::Document::open(file);
    auto marked = doc->render(0, 3, true), plain = doc->render(0, 3);
    int gray = 0, blue = 0, elsewhere = 0;
    for (int y = 0; y < marked.height; ++y)
        for (int x = 0; x < marked.width; ++x) {
            auto* p = &marked.pixels[size_t(y) * marked.stride + size_t(x) * 3];
            auto* q = &plain.pixels[size_t(y) * plain.stride + size_t(x) * 3];
            if (x > 3 * 60) {
                elsewhere += p[0] != q[0] || p[1] != q[1] || p[2] != q[2];
            } else if (std::min({p[0], p[1], p[2]}) < 150) {
                (p[2] > p[0] + 40 ? blue : gray) += 1;
            }
        }
    CHECK(blue > 1500);
    CHECK(gray == 0);       // (none left as it was: half of each letter was)
    CHECK(elsewhere == 0);  // (the other words as they were)
    auto letters = doc->linkLetters(0, doc->links(0).at(0).rect);
    CHECK(letters.x1 > 39);
    CHECK(letters.x0 < 28);

    PdfView view;
    view.resize(1000, 1100);
    view.open(file);
    view.fitPage();
    view.show();
    QApplication::processEvents();
    auto at = [&](double x, double y) { return view.pageToViewport(0, {x, y}); };
    auto shownAt = [&](double x, double y) {
        auto img = view.viewport()->grab().toImage();
        return img.pixelColor((at(x, y) * img.devicePixelRatio()).toPoint());
    };
    REQUIRE(QTest::qWaitFor([&] { return view.renderedPages() > 0; }));
    QTest::mouseMove(view.viewport(), at(300, 300).toPoint());
    CHECK(shownAt(41, 580) == QColor(Qt::white));
    QTest::mouseMove(view.viewport(), at(28, 500).toPoint());
    auto lit = shownAt(41, 580);  // (beside the letters' feet, where the box does not reach)
    CHECK(lit != QColor(Qt::white));
    CHECK(lit.blue() > lit.red());
    QTest::mouseMove(view.viewport(), at(300, 300).toPoint());
    CHECK(shownAt(41, 580) == QColor(Qt::white));
}

TEST_CASE("pdf view: links' text is blue (in a colour of its own: that colour) unless turned off")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "linked.pdf";
    writeLinkedPdf(file);
    PdfView view;
    view.resize(800, 900);
    view.open(file);
    view.show();
    struct Ink {
        int count = 0, blue = 0, green = 0;
    };
    auto inkIn = [&](int page, QRectF area) {  // in a link's box: pixels that are not paper
        auto img = view.viewport()->grab().toImage();
        double d = img.devicePixelRatio();
        QRect pixels(QPointF(view.pageToViewport(page, area.topLeft()) * d).toPoint(),
                     QPointF(view.pageToViewport(page, area.bottomRight()) * d).toPoint());
        Ink ink;
        for (int y = pixels.top(); y <= pixels.bottom(); ++y)
            for (int x = pixels.left(); x <= pixels.right(); ++x) {
                auto c = img.pixelColor(x, y);
                if (std::min({c.red(), c.green(), c.blue()}) > 185)
                    continue;
                ++ink.count;
                ink.blue += c.blue() > c.red() + 60 && c.blue() > c.green() + 30;
                ink.green += c.green() > c.red() + 40 && c.green() > c.blue() + 20;
            }
        return ink;
    };
    QRectF one(92, 77, 20, 20), back(72, 77, 108, 20);  // "[1]" on page 1, "Back to page" on page 2
    REQUIRE(QTest::qWaitFor([&] { return inkIn(0, one).count > 0; }));  // (rendered)
    CHECK(highlightPdfLinks());
    auto marked = inkIn(0, one);
    CHECK(marked.blue > marked.count / 3);  // black: blue
    // while zooming (the page drawn from the last zoom's, until this one's comes): marked too
    view.setZoom(view.zoom() * 1.3);
    auto zooming = inkIn(0, one);
    CHECK(zooming.count > 0);
    CHECK(zooming.blue > zooming.count / 3);
    view.setZoom(view.zoom() / 1.3);
    REQUIRE(QTest::qWaitFor([&] { return inkIn(0, one).blue > 0 && view.renderedPages() > 0; }));
    QTest::qWait(200);
    marked = inkIn(0, one);
    setHighlightPdfLinks(false);
    CHECK(QTest::qWaitFor([&] { return inkIn(0, one).blue == 0; }));
    auto plain = inkIn(0, one);
    CHECK(std::abs(marked.count - plain.count) < 0.2 * plain.count);  // (no bolder)
    CHECK(env.config.get("/reader/highlightLinks", true) == false);
    // green of its own: kept as it is
    view.goToPage(1);
    REQUIRE(QTest::qWaitFor([&] { return inkIn(1, back).count > 0; }));
    auto green = inkIn(1, back);
    setHighlightPdfLinks(true);
    QTest::qWait(300);
    auto greenMarked = inkIn(1, back);
    CHECK(greenMarked.blue == 0);
    CHECK(greenMarked.green > greenMarked.count / 3);
    CHECK(greenMarked.count == green.count);
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        view.grab().save(dir + "/pdf-links-marked.png");
    // turned off in Preferences too
    SyncController sync;
    PreferencesDialog dialog(&sync);
    auto* box = dialog.findChild<QCheckBox*>("highlightLinks");
    REQUIRE(box);
    CHECK(box->isChecked());
    box->setChecked(false);
    CHECK(!highlightPdfLinks());
}

TEST_CASE("reader: text highlighted across two pages is one annotation, on both (Zotero's nextPageRects)")
{
    app();
    Env env;
    auto file = env.dir.path / "pages.pdf";
    writeManyPagesPdf(file, 4);
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    auto pdf = jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key");
    ReaderTab tab(env.lib, qs(pdf));
    tab.resize(1200, 900);
    tab.show();
    QTest::qWait(100);
    auto* view = tab.view();
    view->setZoom(0.4);  // (two pages in sight)
    view->goToPage(0);
    QApplication::processEvents();
    auto charAt = [&](int page, int index) {
        auto& box = view->document()->text(page).chars[index].box;
        return view->pageToViewport(page, QPointF((box.x0 + box.x1) / 2, (box.y0 + box.y1) / 2));
    };
    // "Page 1" on the first page, "Page 2" on the next: from "ge 1" to "Pa"
    drag(view->viewport(), charAt(0, 2), charAt(1, 1));
    REQUIRE(view->hasTextSelection());
    CHECK(view->selectedText() == "ge 1 Pa");
    view->setTool(ReaderTool::Highlight);
    drag(view->viewport(), charAt(0, 2), charAt(1, 1));
    QApplication::processEvents();
    auto made = env.library.annotations(env.lib, pdf);
    REQUIRE(made.size() == 1);
    auto position = made[0]["annotationPosition"];
    CHECK(position["pageIndex"] == 0);
    CHECK(position["rects"].size() == 1);
    CHECK(position["nextPageRects"].size() == 1);
    CHECK(jstr(made[0], "annotationText") == "ge 1 Pa");
    CHECK(tab.findChildren<AnnotationCard*>().size() == 1);
    // drawn on the next page too, and picked there
    QTest::qWait(100);
    auto img = view->viewport()->grab().toImage();
    auto under = img.pixelColor((charAt(1, 0) * img.devicePixelRatio()).toPoint() + QPoint(0, 4));
    CHECK(under != QColor(Qt::white));  // (the highlight, over "P")
    view->setTool(ReaderTool::Select);
    QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, charAt(1, 0).toPoint());
    CHECK(view->selectedAnnotation() == qs(jstr(made[0], "key")));
    // a copy of the PDF with it: on both pages
    auto exported = env.dir.path / "annotated.pdf";
    view->document()->exportWithAnnotations(exported, env.library.annotations(env.lib, pdf));
    auto written = pdf::Document::open(exported)->embeddedAnnotations();
    REQUIRE(written.size() == 2);
    std::set<int> pages;
    for (auto& w : written)
        pages.insert((int)jint(w["annotationPosition"], "pageIndex"));
    CHECK(pages == std::set<int>{0, 1});
    // undone, and across three pages: one for the first two, one for the third, one step to undo
    view->setFocus();
    QTest::keyClick(view, Qt::Key_Z, Qt::ControlModifier);
    QApplication::processEvents();
    REQUIRE(env.library.annotations(env.lib, pdf).empty());
    view->setTool(ReaderTool::Highlight);
    drag(view->viewport(), charAt(0, 2), charAt(2, 1));
    QApplication::processEvents();
    CHECK(env.library.annotations(env.lib, pdf).size() == 2);
    view->setFocus();
    QTest::keyClick(view, Qt::Key_Z, Qt::ControlModifier);
    QApplication::processEvents();
    CHECK(env.library.annotations(env.lib, pdf).empty());
}

TEST_CASE("pdf view: a click on an annotation selects it, Delete deletes it; a click on it selected edits its comment")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    PdfView view;
    view.resize(800, 900);
    view.open(file);
    view.show();
    QApplication::processEvents();
    Json highlight;
    QObject::connect(&view, &PdfView::annotationCreated, [&](const Json& d) { highlight = d; });
    view.setTool(ReaderTool::Highlight);
    drag(view.viewport(), charCenter(view, 0), charCenter(view, 10));
    REQUIRE(highlight.is_object());
    view.setTool(ReaderTool::Select);
    view.setAnnotations({highlight});
    QString deleted;
    QObject::connect(&view, &PdfView::annotationDeleted, [&](const QString& key) { deleted = key; });
    auto on = charCenter(view, 4).toPoint();
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, on);
    CHECK(view.selectedAnnotation() == qs(jstr(highlight, "key")));
    CHECK(!view.commentBubble()->isVisible());
    QTest::keyClick(&view, Qt::Key_Delete);
    CHECK(deleted == qs(jstr(highlight, "key")));
    // (back again, say after an undo: a click selects it, a second edits its comment)
    view.setAnnotations({highlight});
    deleted.clear();
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, on);
    CHECK(!view.commentBubble()->isVisible());
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, on);
    CHECK(view.commentBubble()->isEditing());
    CHECK(deleted.isEmpty());
}

TEST_CASE("comments: shown over the page on hover, edited in place after a click")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    PdfView view;
    view.resize(800, 900);
    view.open(file);
    view.show();
    QApplication::processEvents();
    Json highlight;
    QObject::connect(&view, &PdfView::annotationCreated, [&](const Json& d) { highlight = d; });
    view.setTool(ReaderTool::Highlight);
    drag(view.viewport(), charCenter(view, 0), charCenter(view, 10));  // "Hello World"
    REQUIRE(highlight.is_object());
    view.setTool(ReaderTool::Select);
    highlight["annotationComment"] = "Energy $E=mc^2$ here";
    view.setAnnotations({highlight});
    std::vector<Json> changed;
    QObject::connect(&view, &PdfView::annotationChanged, [&](const Json& d) { changed.push_back(d); });
    auto* bubble = view.commentBubble();
    REQUIRE(bubble);
    QPoint on = charCenter(view, 4).toPoint(), off = view.pageToViewport(0, {300, 400}).toPoint();

    // resting on it shows the comment, as small as its text, below the highlight
    QTest::mouseMove(view.viewport(), off);
    QTest::mouseMove(view.viewport(), on);
    REQUIRE(QTest::qWaitFor([&] { return bubble->isVisible(); }, 2000));
    CHECK(!bubble->isEditing());
    CHECK(bubble->editor()->isReadOnly());
    CHECK(countMath(bubble->editor()->document()) == 1);
    CHECK(bubble->width() < 300);
    CHECK(bubble->y() > on.y());
    auto snapshot = [&](const QString& name) {
        if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
            view.grab().save(dir + "/" + name + ".png");
    };
    snapshot("comment-shown");
    QTest::mouseMove(view.viewport(), off);
    CHECK(QTest::qWaitFor([&] { return !bubble->isVisible(); }, 2000));

    // a click selects it, nothing more (Delete would delete it); a second edits its comment;
    // Escape saves
    QString selected;
    QObject::connect(&view, &PdfView::annotationSelected, [&](const QString& key) { selected = key; });
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, on);
    CHECK(selected == qs(jstr(highlight, "key")));
    CHECK(!bubble->isEditing());
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, on);
    REQUIRE(bubble->isVisible());
    CHECK(bubble->isEditing());
    CHECK(!bubble->editor()->isReadOnly());
    QTest::keyClicks(bubble->editor(), " and $x_y$ too");
    snapshot("comment-edited");
    QTest::keyClick(bubble->editor(), Qt::Key_Escape);
    CHECK(!bubble->isVisible());
    REQUIRE(changed.size() == 1);
    CHECK(jstr(changed[0], "annotationComment") == "Energy $E=mc^2$ here and $x_y$ too");
    CHECK(jstr(changed[0], "key") == jstr(highlight, "key"));

    // an unchanged comment is not saved again; clicking elsewhere closes it
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, on);
    REQUIRE(bubble->isEditing());
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, off);
    CHECK(!bubble->isVisible());
    CHECK(changed.size() == 1);

    // a highlight without a comment gets an empty box to write in; read-only shows only
    highlight["annotationComment"] = "";
    view.setAnnotations({highlight});
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, on);  // (selected)
    CHECK(!bubble->isVisible());
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, on);
    CHECK(bubble->isEditing());
    QTest::keyClick(bubble->editor(), Qt::Key_Escape);
    CHECK(changed.size() == 1);
    highlight["annotationComment"] = "Read me";
    view.setAnnotations({highlight});
    view.setEditable(false);
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, on);
    CHECK(bubble->isVisible());
    CHECK(!bubble->isEditing());
    // and takes no keys: they are the page's
    CHECK(bubble->editor()->focusPolicy() == Qt::NoFocus);
    CHECK(!bubble->editor()->hasFocus());
}

// A format whose font families are an empty list is not the note's font: Qt then picks a
// fallback, on macOS Apple Color Emoji, whose spaces and digits are three or four times as
// wide and whose lines are taller.
static bool usesNoteFont(const QTextCharFormat& f) { return !f.hasProperty(QTextFormat::FontFamilies); }

TEST_CASE("notes: text copied from a note pastes as it was shown: font, spaces, lines")
{
    app();
    Env env;
    auto from = env.library.createNote(
        env.lib, "<div data-schema-version=\"9\"><p>Test</p><ol><li>在note 内选中复制文本, 请复制源码, paste到note "
                 "也要和被选中的显示一样. 现在在macos上面选中再复制会乱; 图片的话可以直接复制.</li><li>有时候note 1234</li></ol></div>");
    auto to = env.library.createNote(env.lib, "<p></p>");
    NoteEditor a, b;
    for (auto* e : {&a, &b}) {
        e->resize(600, 400);
        e->show();
    }
    a.setNote(env.lib, qs(jstr(from, "key")));
    b.setNote(env.lib, qs(jstr(to, "key")));
    QApplication::processEvents();
    auto* source = a.findChild<NoteTextEdit*>();
    auto* target = b.findChild<NoteTextEdit*>();
    source->selectAll();
    source->copy();
    target->setFocus();
    target->paste();
    QApplication::processEvents();

    auto blocks = [](QTextDocument* d) {
        std::vector<QTextBlock> v;
        for (auto block = d->begin(); block.isValid(); block = block.next())
            v.push_back(block);
        return v;
    };
    auto was = blocks(source->document()), now = blocks(target->document());
    REQUIRE(was.size() == now.size());
    for (size_t i = 0; i < was.size(); ++i) {
        INFO("paragraph " << i << ": " << was[i].text().toStdString());
        CHECK(now[i].text() == was[i].text());
        for (auto it = now[i].begin(); !it.atEnd(); ++it)
            CHECK(usesNoteFont(it.fragment().charFormat()));
        // laid out alike: as many lines, as wide and as high
        auto* before = was[i].layout();
        auto* after = now[i].layout();
        REQUIRE(after->lineCount() == before->lineCount());
        for (int l = 0; l < before->lineCount(); ++l) {
            CHECK(after->lineAt(l).naturalTextWidth() == doctest::Approx(before->lineAt(l).naturalTextWidth()));
            CHECK(after->lineAt(l).height() == doctest::Approx(before->lineAt(l).height()));
        }
    }
}

TEST_CASE("notes: the next paragraph is as far below as the next line, opened, pasted or typed")
{
    app();
    Env env;
    const QString longText = "A paragraph long enough to take two lines in a narrow note, so that the room "
                             "between its own lines can be measured against the room between paragraphs.";
    auto note = env.library.createNote(
        env.lib, qs("<div data-schema-version=\"9\"><h2>Title</h2><p>" + longText.toStdString() +
                    "</p><p>One</p><p>Two</p><ul><li>a</li><li>b</li></ul><blockquote><p>Quoted</p></blockquote><p>After</p></div>")
                     .toStdString());
    NoteEditor editor;
    editor.resize(420, 500);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    QApplication::processEvents();
    auto* edit = editor.findChild<NoteTextEdit*>();
    auto* layout = edit->document()->documentLayout();
    // from one line's top to the next one's: within a paragraph, and across into the next
    auto lineTops = [&] {
        std::vector<double> tops;
        for (auto block = edit->document()->begin(); block.isValid(); block = block.next()) {
            double y = layout->blockBoundingRect(block).top();
            for (int i = 0; i < block.layout()->lineCount(); ++i)
                tops.push_back(y + block.layout()->lineAt(i).y());
        }
        return tops;
    };
    auto paragraph = edit->document()->begin().next();
    REQUIRE(paragraph.text() == longText);
    REQUIRE(paragraph.layout()->lineCount() >= 2);
    double line = paragraph.layout()->lineAt(1).y() - paragraph.layout()->lineAt(0).y();
    auto everyLine = [&](const char* what) {
        auto tops = lineTops();
        // past the heading (its line is taller): every step is one line of text
        for (size_t i = 2; i < tops.size(); ++i) {
            INFO(std::string(what) << ", line " << i);
            CHECK(tops[i] - tops[i - 1] == doctest::Approx(line));
        }
        return tops.size();
    };
    size_t lines = everyLine("as opened");
    // the heading's own line is no taller than its text
    auto title = edit->document()->begin();
    CHECK(layout->blockBoundingRect(title).height() == doctest::Approx(title.layout()->lineAt(0).height()));

    // pasted: from another program's HTML with Qt's 12 px around paragraphs, and Markdown
    edit->moveCursor(QTextCursor::End);
    auto* html = new QMimeData;
    html->setHtml("<p style=\"margin-top:12px; margin-bottom:12px;\">Pasted one</p><p style=\"margin-top:12px; "
                  "margin-bottom:12px;\">Pasted two</p>");
    QApplication::clipboard()->setMimeData(html);
    QTest::keyClick(edit, Qt::Key_Return);
    edit->paste();
    auto* markdown = new QMimeData;
    markdown->setText("# Pasted heading\n\nParagraph.\n\n- one\n- two\n");
    QApplication::clipboard()->setMimeData(markdown);
    QTest::keyClick(edit, Qt::Key_Return);
    edit->paste();
    QApplication::processEvents();
    // a heading typed in Markdown, and the line after it
    QTest::keyClick(edit, Qt::Key_Return);
    QTest::keyClicks(edit, "## Typed");
    QTest::keyClick(edit, Qt::Key_Return);
    QTest::keyClicks(edit, "text");
    QApplication::processEvents();
    auto tops = lineTops();
    REQUIRE(tops.size() > lines + 6);
    for (auto block = edit->document()->begin(); block.isValid(); block = block.next()) {
        INFO(block.text().toStdString());
        const bool heading = block.blockFormat().headingLevel() > 0;  // (they alone have room around them)
        CHECK(block.blockFormat().topMargin() == (heading ? kHeadingRoom : 0));
        CHECK(block.blockFormat().bottomMargin() == (heading ? 2 : 0));
        // every block is as high as its lines, with nothing around them
        double linesHeight = 0;
        for (int i = 0; i < block.layout()->lineCount(); ++i)
            linesHeight += block.layout()->lineAt(i).height();
        CHECK(layout->blockBoundingRect(block).height() == doctest::Approx(linesHeight));
    }
}

TEST_CASE("notes: a formula has the colour of the text it is typed in, kept when saved")
{
    app();
    Env env;
    auto note = env.library.createNote(env.lib, "<p></p>");
    QColor green("#00aa00");
    // where the formula is, and whether it is drawn in green
    auto formulaIn = [](NoteTextEdit* edit) -> std::optional<QTextFragment> {
        for (auto block = edit->document()->begin(); block.isValid(); block = block.next())
            for (auto it = block.begin(); !it.atEnd(); ++it)
                if (it.fragment().charFormat().isImageFormat() &&
                    parseMathResourceName(it.fragment().charFormat().toImageFormat().name(), nullptr, nullptr))
                    return it.fragment();
        return std::nullopt;
    };
    auto drawnGreen = [](NoteTextEdit* edit, const QTextFragment& formula) {
        QTextCursor at(edit->document());
        at.setPosition(formula.position());
        QRect from = edit->cursorRect(at);
        at.setPosition(formula.position() + 1);
        QRect to = edit->cursorRect(at);
        QImage shot = edit->viewport()->grab().toImage();
        double dpr = shot.devicePixelRatio();
        int greenish = 0;
        for (int x = from.left(); x < to.left(); ++x)
            for (int y = from.top(); y <= from.bottom(); ++y) {
                QColor c = shot.pixelColor(int(x * dpr), int(y * dpr));
                if (c.green() > c.red() + 60 && c.green() > c.blue() + 60)
                    ++greenish;
            }
        return greenish > 5;
    };
    {
        NoteEditor editor;
        editor.resize(600, 300);
        editor.show();
        editor.setNote(env.lib, qs(jstr(note, "key")));
        auto* edit = editor.findChild<NoteTextEdit*>();
        edit->setFocus();
        QApplication::processEvents();
        edit->setTextColor(green);
        QTest::keyClicks(edit, "a $x^2+y$ b");
        QApplication::processEvents();
        auto formula = formulaIn(edit);
        REQUIRE(formula);
        CHECK(formula->charFormat().foreground().color() == green);
        CHECK(drawnGreen(edit, *formula));
        editor.flush();
    }
    auto html = jstr(*env.library.item(env.lib, jstr(note, "key")), "note");
    CHECK(html.find("<span style=\"color: #00aa00\"><span class=\"math\">$x^2+y$</span></span>") != std::string::npos);
    {
        NoteEditor editor;  // opened again
        editor.resize(600, 300);
        editor.show();
        editor.setNote(env.lib, qs(jstr(note, "key")));
        QApplication::processEvents();
        auto* edit = editor.findChild<NoteTextEdit*>();
        auto formula = formulaIn(edit);
        REQUIRE(formula);
        CHECK(formula->charFormat().foreground().color() == green);
        CHECK(drawnGreen(edit, *formula));
    }

    // a formula on a line of its own, too
    auto own = env.library.createNote(
        env.lib, "<div data-schema-version=\"9\"><p>before</p><pre class=\"math\" style=\"color: #00aa00\">$$a+b$$</pre></div>");
    {
        NoteEditor editor;
        editor.resize(600, 300);
        editor.show();
        editor.setNote(env.lib, qs(jstr(own, "key")));
        QApplication::processEvents();
        auto* edit = editor.findChild<NoteTextEdit*>();
        auto formula = formulaIn(edit);
        REQUIRE(formula);
        CHECK(formula->charFormat().foreground().color() == green);
        CHECK(drawnGreen(edit, *formula));
        edit->moveCursor(QTextCursor::Start);
        QTest::keyClicks(edit, "x");
        editor.flush();
    }
    CHECK(jstr(*env.library.item(env.lib, jstr(own, "key")), "note").find("<pre class=\"math\" style=\"color: #00aa00\">$$a+b$$</pre>") !=
          std::string::npos);

    // in dark mode a black formula is shown readable, and still saved black
    applyAppearance(Appearance::Dark);
    auto dark = env.library.createNote(
        env.lib, "<div data-schema-version=\"9\"><p>z <span style=\"color: #000000\"><span class=\"math\">$y$</span></span></p></div>");
    {
        NoteEditor editor;
        editor.resize(600, 300);
        editor.show();
        editor.setNote(env.lib, qs(jstr(dark, "key")));
        QApplication::processEvents();
        auto* edit = editor.findChild<NoteTextEdit*>();
        auto formula = formulaIn(edit);
        REQUIRE(formula);
        CHECK(!formula->charFormat().hasProperty(QTextFormat::ForegroundBrush));  // the formula colour, readable
        QTest::keyClicks(edit, "!");
        editor.flush();
    }
    CHECK(jstr(*env.library.item(env.lib, jstr(dark, "key")), "note").find("<span style=\"color: #000000\"><span class=\"math\">$y$</span></span>") !=
          std::string::npos);
    applyAppearance(Appearance::System);
}

// The formulas in a note, in order: their LaTeX, and whether on a line of their own.
static std::vector<std::pair<QString, bool>> formulasIn(QTextDocument* doc)
{
    std::vector<std::pair<QString, bool>> out;
    for (auto block = doc->begin(); block.isValid(); block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            QString latex;
            bool display = false;
            auto f = it.fragment().charFormat();
            if (f.isImageFormat() && parseMathResourceName(f.toImageFormat().name(), &latex, &display))
                out.push_back({latex, display});
        }
    return out;
}

static int picturesIn(QTextDocument* doc)
{
    int n = 0;
    for (auto block = doc->begin(); block.isValid(); block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            auto f = it.fragment().charFormat();
            if (f.isImageFormat() && !parseMathResourceName(f.toImageFormat().name(), nullptr, nullptr))
                n += it.fragment().length();
        }
    return n;
}

TEST_CASE("notes: copied out, formulas are their LaTeX and pictures [image]; a picture alone is the picture")
{
    app();
    Env env;
    auto note = env.library.createNote(env.lib, "<div data-schema-version=\"9\"><p>a <span class=\"math\">$x^2$</span> <strong>b</strong></p>"
                                                "<pre class=\"math\">$$\\int f$$</pre><p>c</p></div>");
    NoteEditor editor;
    editor.resize(600, 400);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    QApplication::processEvents();
    auto* edit = editor.findChild<NoteTextEdit*>();
    edit->setFocus();
    REQUIRE(formulasIn(edit->document()).size() == 2);
    // a picture pasted in (it becomes the note's attachment), on a line of its own; what is
    // typed with it picked goes on the line under it
    QImage picture(40, 30, QImage::Format_RGB32);
    picture.fill(Qt::red);
    auto* image = new QMimeData;
    image->setImageData(picture);
    QApplication::clipboard()->setMimeData(image);
    edit->moveCursor(QTextCursor::End);
    edit->paste();
    QTest::keyClicks(edit, "d");
    REQUIRE(picturesIn(edit->document()) == 1);

    edit->selectAll();
    edit->copy();
    auto* copied = QApplication::clipboard()->mimeData();
    CHECK(copied->text() == "a $x^2$ b\n$$\\int f$$\nc\n[image]\nd");
    QString html = copied->html();
    // its encoding said: without it, macOS (Notes, TextEdit) reads it as Latin-1, and
    // Chinese turns into "ä¸­æ–‡"
    CHECK(html.startsWith("<html><head><meta charset=\"utf-8\">"));
    CHECK(html.contains("<span class=\"math\">$x^2$</span>"));
    CHECK(html.contains("<strong>b</strong>"));
    CHECK(html.contains("<pre class=\"math\">$$\\int f$$</pre>"));
    CHECK(html.contains("[image]"));
    CHECK(!html.contains("<img"));
    CHECK(!html.contains("math:"));

    // the picture alone: copied as a picture
    auto line = edit->document()->lastBlock().previous();
    REQUIRE(line.text() == QString(QChar::ObjectReplacementCharacter));
    int at = line.position();
    QTextCursor c(edit->document());
    c.setPosition(at);
    c.setPosition(at + 1, QTextCursor::KeepAnchor);
    edit->setTextCursor(c);
    edit->copy();
    copied = QApplication::clipboard()->mimeData();
    REQUIRE(copied->hasImage());
    CHECK(qvariant_cast<QImage>(copied->imageData()).size() == QSize(40, 30));
    CHECK(!copied->hasText());
    // and pasted into a note, it is the picture again
    edit->moveCursor(QTextCursor::End);
    edit->paste();
    CHECK(picturesIn(edit->document()) == 2);
    CHECK(formulasIn(edit->document()).size() == 2);
}

TEST_CASE("notes: copied out, headings keep their level: <h1>..<h6> in HTML, # signs in text")
{
    app();
    Env env;
    auto note = env.library.createNote(env.lib, "<div data-schema-version=\"9\"><h2>Title</h2><p>text with <span class=\"math\">$x$</span></p>"
                                                "<h1>Big</h1><h3>Small</h3></div>");
    NoteEditor editor;
    editor.resize(600, 400);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    QApplication::processEvents();
    auto* edit = editor.findChild<NoteTextEdit*>();
    edit->selectAll();
    edit->copy();
    auto* copied = QApplication::clipboard()->mimeData();
    CHECK(copied->text() == "## Title\ntext with $x$\n# Big\n### Small");
    QString html = copied->html();
    CHECK(html.contains("<h2>Title</h2>"));
    CHECK(html.contains("<h1>Big</h1>"));
    CHECK(html.contains("<h3>Small</h3>"));

    // from the middle of a heading to the next line: the part of it, with its level
    QTextCursor c(edit->document());
    c.setPosition(2);
    c.setPosition(edit->document()->begin().next().position() + 4, QTextCursor::KeepAnchor);
    edit->setTextCursor(c);
    edit->copy();
    CHECK(QApplication::clipboard()->mimeData()->text() == "tle\ntext");
    // a few words of a heading are just words
    c.setPosition(1);
    c.setPosition(4, QTextCursor::KeepAnchor);
    edit->setTextCursor(c);
    edit->copy();
    CHECK(QApplication::clipboard()->mimeData()->text() == "itl");
}

TEST_CASE("formulas: signs at codes that are no letters are drawn; one a style's font does not have brings nothing down")
{
    app();
    auto ink = [](const QString& latex, qreal size = 40) {  // where there is any
        const auto m = renderMath(latex, false, size, Qt::black, 1);
        INFO(ss(latex));
        CHECK(m.ok);
        QRect r;
        for (int y = 0; y < m.image.height(); ++y)
            for (int x = 0; x < m.image.width(); ++x)
                if (qAlpha(m.image.pixel(x, y)) > 100)
                    r |= QRect(x, y, 1, 1);
        return r;
    };
    // the left one of \\big was not there: its code is that of the soft hyphen
    for (qreal size : {14.0, 40.0, 150.0}) {
        const auto left = ink("\\big\\langle", size), right = ink("\\big\\rangle", size);
        REQUIRE(!left.isEmpty());
        CHECK(std::abs(left.height() - right.height()) <= 2);
        CHECK(std::abs(left.width() - right.width()) <= 2);
        CHECK(left.height() > size);
    }
    CHECK(ink("\\big\\langle f(x),\\, u \\big\\rangle").width() > ink("f(x),\\, u \\big\\rangle").width() + 5);
    // these crashed: some fonts have the sign elsewhere
    const auto omega = ink("\\Omega");
    for (auto* style : {"\\mathit{%1}", "\\mathsf{%1}", "\\mathtt{%1}", "\\mathbf{%1}", "\\boldsymbol{%1}", "\\mathbf{\\mathit{%1}}"})
        for (auto* sign : {"\\Omega", "\\varOmega", "\\otimes", "\\varparallel"}) {
            const auto drawn = ink(QString(style).arg(sign));
            CHECK(!drawn.isEmpty());
            if (QString(sign) == "\\Omega")  // (an omega, also where another font of that name is installed)
                CHECK(std::abs(drawn.height() - omega.height()) <= 6);
        }
    CHECK(omega.height() > 24);
    // control characters to Unicode
    for (auto* sign : {"\\bigtriangledown", "\\bigtriangleup", "\\bigcurlyvee", "\\bigcurlywedge", "\\bigsqcap", "\\bigbox", "\\bigparallel",
                       "\\biginterleave", "\\bignplus", "\\llbracket", "\\rrbracket"})
        CHECK(ink(sign).height() > 24);
}

TEST_CASE("formulas: a length after \\\\ is room under the line, not shown; lines aligned at & need no environment")
{
    app();
    auto size = [](const char* latex) {
        const auto m = renderMath(latex, true, 20, Qt::black, 1);
        INFO(latex);
        INFO(ss(m.error));
        CHECK(m.ok);
        return QSizeF(m.width, m.ascent + m.descent);
    };
    const auto plain = size("\\begin{aligned} a &= b \\\\ &= c \\end{aligned}");
    // (6 points of a text of 10)
    for (auto* latex : {"\\begin{aligned} a &= b \\\\[6pt] &= c \\end{aligned}", "\\begin{aligned} a &= b \\\\*[0.6em] &= c \\end{aligned}",
                        "\\begin{aligned} a &= b \\\\\n [ 6 pt ] &= c \\end{aligned}", "\\begin{align*} a &= b \\\\[2\\jot] &= c \\end{align*}"}) {
        const auto wider = size(latex);
        INFO(latex);
        CHECK(std::abs(wider.width() - plain.width()) <= 1);
        CHECK(std::abs(wider.height() - plain.height() - 12) <= 2);
    }
    CHECK(std::abs(size("\\begin{aligned} a &= b \\\\* &= c \\end{aligned}").height() - plain.height()) <= 1);
    CHECK(size("\\begin{aligned} a &= b \\\\[-3pt] &= c \\end{aligned}").height() < plain.height() - 3);
    CHECK(size("a = b \\\\[1em] c = d").height() > size("a = b \\\\ c = d").height() + 15);
    CHECK(size("\\begin{pmatrix} 1 \\\\[1em] 2 \\end{pmatrix}").height() > size("\\begin{pmatrix} 1 \\\\ 2 \\end{pmatrix}").height() + 8);  // (brackets grow in steps)
    CHECK(size("\\begin{gather*} a \\\\[1em] b \\end{gather*}").height() > size("\\begin{gather*} a \\\\ b \\end{gather*}").height() + 15);
    // what is no length is the next line's own
    CHECK(size("\\begin{aligned} a &= b \\\\ [x] &= c \\end{aligned}").width() > plain.width() + 5);
    // no environment, or one with a star, or an equation with its label
    CHECK(size("a &= b \\\\ &= c") == plain);
    CHECK(size("\\begin{align*} a &= b \\nonumber \\\\ &= c \\label{x} \\end{align*}").width() == plain.width());
    CHECK(size("\\begin{equation} a = b \\label{eq:1} \\end{equation}") == size("a = b"));

    CHECK(alignedLatex("a &= b") == "\\begin{aligned} a &= b \\end{aligned}");
    for (auto* same : {"a = b", "a \\& b", "\\begin{cases} x & y \\end{cases}", "\\substack{a & b}"})
        CHECK(alignedLatex(same) == same);
    // the next line: its & and that of the first
    auto next = [](QString latex, int at = -1) {
        const auto line = alignedLine(latex, at < 0 ? int(latex.size()) : at);
        latex.insert(at < 0 ? int(latex.size()) : at, line.text);
        return line.mark < 0 ? latex : latex.insert(line.mark, '&');
    };
    CHECK(next("a = b") == "a &= b \\\\ &= ");
    CHECK(next("a &= b \\\\ &= c") == "a &= b \\\\ &= c \\\\ &= ");
    CHECK(next("p(x=1) \\le b") == "p(x=1) &\\le b \\\\ &= ");
    CHECK(next("\\sum_{i=1}^n i = b") == "\\sum_{i=1}^n i &= b \\\\ &= ");
    CHECK(next("f(x)") == "&f(x) \\\\ &= ");
    CHECK(next("\\begin{aligned} a = b \\end{aligned}", 21) == "\\begin{aligned} a = b \\\\ &=  \\end{aligned}");
}

TEST_CASE("formulas: Ctrl+Enter begins the next line, aligned at the = of the first; the note has whole LaTeX")
{
    app();
    Env env;
    auto key = jstr(env.library.createNote(env.lib, "<p></p>"), "key");
    NoteEditor editor;
    editor.resize(700, 400);
    editor.show();
    editor.setNote(env.lib, qs(key));
    auto* edit = editor.findChild<NoteTextEdit*>();
    edit->setFocus();
    CHECK_FALSE(edit->nextAlignedLine());  // (no formula)
    edit->insertMath(true);
    CHECK(edit->writesFormula());
    QTest::keyClicks(edit, "a = b");
    QTest::keyClick(edit, Qt::Key_Return, Qt::ControlModifier);
    CHECK(edit->toPlainText().trimmed() == "$$a &= b \\\\ &= $$");
    QTest::keyClicks(edit, "c");
    QTest::keyClick(edit, Qt::Key_Return, Qt::ControlModifier);
    QTest::keyClicks(edit, "d");
    CHECK(edit->toPlainText().trimmed() == "$$a &= b \\\\ &= c \\\\ &= d$$");
    QTest::keyClick(edit, Qt::Key_Return);  // done
    editor.flush();
    CHECK(jstr(*env.library.item(env.lib, key), "note").find("$$\\begin{aligned} a &amp;= b \\\\ &amp;= c \\\\ &amp;= d \\end{aligned}$$") !=
          std::string::npos);
}

TEST_CASE("notes: LaTeX pasted from other programs becomes formulas; prices stay text")
{
    app();
    Env env;
    auto note = env.library.createNote(env.lib, "<p></p>");
    NoteEditor editor;
    editor.resize(600, 400);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    QApplication::processEvents();
    auto* edit = editor.findChild<NoteTextEdit*>();
    edit->setFocus();
    auto paste = [&](QMimeData* data) {
        QApplication::clipboard()->setMimeData(data);
        edit->moveCursor(QTextCursor::End);
        edit->paste();
        QApplication::processEvents();
    };
    auto* plain = new QMimeData;
    plain->setText("E $E=mc^2$ costs $5 and $10\n$$a+b$$\nend");
    paste(plain);
    auto formulas = formulasIn(edit->document());
    REQUIRE(formulas.size() == 2);
    CHECK(formulas[0] == std::pair<QString, bool>{"E=mc^2", false});
    CHECK(formulas[1] == std::pair<QString, bool>{"a+b", true});
    CHECK(edit->document()->begin().text().contains("costs $5 and $10"));
    CHECK(edit->document()->toPlainText().endsWith("end"));

    // Zotero's formulas, and LaTeX in another program's rich text
    auto* zotero = new QMimeData;
    zotero->setHtml("<p>z <span class=\"math\">$y$</span></p>");
    paste(zotero);
    auto* rich = new QMimeData;
    rich->setHtml("<p>see <b>$k_1$</b> here, for $3 or $4</p>");
    paste(rich);
    formulas = formulasIn(edit->document());
    REQUIRE(formulas.size() == 4);
    CHECK(formulas[2].first == "y");
    CHECK(formulas[3].first == "k_1");
    CHECK(edit->document()->toPlainText().contains("for $3 or $4"));

    // code has $ of its own: R, the shell, PHP, JavaScript
    auto* code = new QMimeData;
    code->setText("plot(d$x, d$y)\ndf$age + df$height\ncp \"$SRC/$NAME\" out\necho $first.$last;\nlet s = ${a}${b};");
    paste(code);
    CHECK(formulasIn(edit->document()).size() == 4);
    for (auto* line : {"plot(d$x, d$y)", "df$age + df$height", "cp \"$SRC/$NAME\" out", "echo $first.$last;", "${a}${b}"})
        CHECK_MESSAGE(edit->document()->toPlainText().contains(line), line);
    // a formula with an ending, or in Chinese, still one
    auto* prose = new QMimeData;
    prose->setText("the $n$th term, the $x$s, 其中$z$是变量");
    paste(prose);
    formulas = formulasIn(edit->document());
    REQUIRE(formulas.size() == 7);
    CHECK(formulas[4].first == "n");
    CHECK(formulas[5].first == "x");
    CHECK(formulas[6].first == "z");
    // code in rich text (<pre>, <code>), and in Markdown (`…`, ``` blocks)
    auto* richCode = new QMimeData;
    richCode->setHtml("<pre>x &lt;- \"$p$\"</pre><p>R: <code>$q$</code> and $r$, "
                      "<code style=\"font-family: ui-monospace, Menlo, monospace\">$v$</code></p>");
    paste(richCode);
    auto* markdownCode = new QMimeData;
    markdownCode->setText("Use `$s$` here, and $t$\n```\necho \"$u$\"\n```\n");
    paste(markdownCode);
    formulas = formulasIn(edit->document());
    std::string found;
    for (auto& [latex, display] : formulas)
        found += latex.toStdString() + " | ";
    INFO(found);
    REQUIRE(formulas.size() == 9);
    CHECK(formulas[7].first == "r");
    CHECK(formulas[8].first == "t");
    for (auto* kept : {"\"$p$\"", "$q$", "$v$", "$s$", "\"$u$\""})
        CHECK_MESSAGE(edit->document()->toPlainText().contains(kept), kept);

    // a $$ never closed, in a long text: pasted at once (it was tried at each place after it,
    // seconds for every 100k letters)
    QString longText = "Price tier: $$\n";
    for (int i = 0; i < 12000; ++i)
        longText += "a line of text without a dollar sign in it, at all\n";
    auto* big = new QMimeData;
    big->setText(longText);
    QElapsedTimer clock;
    clock.start();
    paste(big);
    CHECK(clock.elapsed() < 5000);
    CHECK(formulasIn(edit->document()).size() == 9);
}

TEST_CASE("notes: plain text with LaTeX pasted takes the format where it goes, as plain text does")
{
    app();
    Env env;
    auto note = env.library.createNote(env.lib, "<h2>Head</h2><p><span style=\"color: #e02020\">red</span></p>");
    NoteEditor editor;
    editor.resize(600, 400);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    QApplication::processEvents();
    auto* edit = editor.findChild<NoteTextEdit*>();
    edit->setFocus();
    auto* doc = edit->document();
    auto pasteAt = [&](int at, const QString& text) {
        QTextCursor c(doc);
        c.setPosition(at);
        edit->setTextCursor(c);
        auto* data = new QMimeData;
        data->setText(text);
        QApplication::clipboard()->setMimeData(data);
        edit->paste();
        QApplication::processEvents();
    };
    auto formatAt = [&](int at) {
        QTextCursor c(doc);
        c.setPosition(at);
        return c.charFormat();
    };
    // at a heading's end: a heading's text, on a heading's lines
    auto head = doc->begin();
    auto headFormat = formatAt(head.position() + 2);
    pasteAt(head.position() + 4, " of $E=mc^2$\nand more");
    head = doc->begin();
    CHECK(head.blockFormat().headingLevel() == 2);
    CHECK(head.text() == "Head of " + QString(QChar::ObjectReplacementCharacter));
    CHECK(formatAt(head.position() + 7) == headFormat);
    CHECK(head.next().blockFormat().headingLevel() == 2);
    CHECK(formatAt(head.next().position() + 2) == headFormat);
    // in red text: red, the formula too
    auto red = doc->findBlockByNumber(2);
    REQUIRE(red.text() == "red");
    pasteAt(red.position() + 3, " and $y$");
    CHECK(formatAt(red.position() + 6).foreground().color() == QColor("#e02020"));
    auto formula = formatAt(red.position() + 9);
    REQUIRE(formula.isImageFormat());
    CHECK(formula.foreground().color() == QColor("#e02020"));
}

TEST_CASE("notes: after `code`, what is typed next is in the note's font again")
{
    app();
    Env env;
    auto note = env.library.createNote(env.lib, "<p></p>");
    NoteEditor editor;
    editor.resize(600, 400);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    auto* edit = editor.findChild<NoteTextEdit*>();
    edit->setFocus();
    QApplication::processEvents();
    QTest::keyClicks(edit, "run `make` then 1 2");
    auto block = edit->document()->begin();
    REQUIRE(block.text() == "run make then 1 2");
    QTextCursor c(edit->document());
    c.setPosition(block.position() + block.text().indexOf("make") + 1);
    CHECK(c.charFormat().fontFixedPitch());  // the code
    c.setPosition(block.position() + block.text().indexOf("then") + 1);
    CHECK(usesNoteFont(c.charFormat()));
    CHECK(usesNoteFont(edit->currentCharFormat()));
}

TEST_CASE("notes: a list stands in as far as its numbers need, at any text size")
{
    app();
    Env env;
    std::string items;
    for (int i = 1; i <= 12; ++i)
        items += "<li>line " + std::to_string(i) + "</li>";
    auto note = env.library.createNote(env.lib, "<div data-schema-version=\"9\"><p>Before</p><ol>" + items +
                                                    "</ol><p>Between</p><ul><li>one</li><li>two</li></ul></div>");
    NoteEditor editor;
    editor.resize(500, 700);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    auto* edit = editor.findChild<NoteTextEdit*>();
    REQUIRE(edit);
    auto* doc = edit->document();
    qreal before = 0;
    for (int steps : {0, 1, 1, 1, -1, -1, -1, -1, -1}) {
        if (steps)
            edit->zoomBy(steps);
        QApplication::processEvents();
        QFontMetricsF metrics(doc->defaultFont());
        INFO("text of " << metrics.height() << " px");
        auto left = [&](int block) { return edit->cursorRect(QTextCursor(doc->findBlockByNumber(block))).left(); };
        const qreal in = left(1) - left(0);
        // "12. " fits before the text, and no more than that is left free
        const qreal number = metrics.horizontalAdvance("12. ");
        CHECK(in >= number - 1);
        CHECK(in <= metrics.horizontalAdvance("00. ") + 2);
        CHECK(left(14) - left(0) == doctest::Approx(in).epsilon(0.05));  // (points like numbers)
        if (steps)
            CHECK((steps > 0 ? in > before : in < before));
        before = in;
    }
    if (auto shots = qEnvironmentVariable("OURNOTES_SHOTS"); !shots.isEmpty()) {
        edit->zoomBy(0);
        QApplication::processEvents();
        edit->grab().save(shots + "/note-lists.png");
    }
}

TEST_CASE("notes: a line is as high with Chinese in it as without, at any text size; the letters keep their font")
{
    app();
#ifdef Q_OS_MACOS
    // (the tests' font, "Sans Serif", is not there on a Mac: the system's, which the app has)
    const auto usual = QApplication::font();
    QApplication::setFont(QFont(".AppleSystemUIFont", usual.pointSize()));
    const auto back = qScopeGuard([&] { QApplication::setFont(usual); });
#endif
    Env env;
    const std::string html = "<p>12/27</p>\n<p>Plan: \u590d\u4e60\u4e0bDreamZero, VICES</p>\n<p>\u4e2d\u6587</p>\n<p></p>\n"
                             "<p><strong>Bold \u7c97</strong> <em>slanted</em></p>\n<p><a href=\"https://example.org\">(Kareer et al., 2024)</a></p>\n"
                             "<p><code>int x;</code></p>\n<p><code>int x; // \u6574\u6570</code></p>\n<p>end</p>";
    auto key = jstr(env.library.createNote(env.lib, html), "key");
    NoteEditor editor;
    editor.resize(700, 500);
    editor.show();
    const auto own = editor.findChild<NoteTextEdit*>()->font();
    editor.setNote(env.lib, qs(key));
    auto* edit = editor.findChild<NoteTextEdit*>();
    auto* zoom = editor.findChild<QToolButton*>("noteZoom");
    REQUIRE(zoom);
    auto check = [&] {
        QApplication::processEvents();
        QSet<qreal> heights, ascents, codes;  // (the letters' lines; code's own font may be a little otherwise)
        QStringList all;
        for (auto b = edit->document()->begin(); b.isValid(); b = b.next()) {
            edit->document()->documentLayout()->blockBoundingRect(b);
            for (int i = 0; i < b.layout()->lineCount(); ++i) {
                (b.text().contains("int x") ? codes : heights) << b.layout()->lineAt(i).height();
                ascents << b.layout()->lineAt(i).ascent();
                all << QString("%1+%2").arg(b.layout()->lineAt(i).ascent()).arg(b.layout()->lineAt(i).descent());
            }
        }
        INFO("zoom ", ss(zoom->text()), ", lines ", ss(all.join(' ')), ", font ", ss(edit->document()->defaultFont().families().join('/')));
        CHECK(edit->document()->blockCount() >= 8);
        CHECK(heights.size() == 1);
        const qreal size = QFontInfo(edit->document()->defaultFont()).pixelSize();
#ifndef Q_OS_MACOS  // (of code's font there a line with Chinese is a little higher: Chinese would be as wide in another)
        CHECK(codes.size() == 1);
        CHECK(std::abs(*codes.begin() - *heights.begin()) < size / 8);
#endif
        CHECK(*std::max_element(ascents.begin(), ascents.end()) - *std::min_element(ascents.begin(), ascents.end()) < size / 8);
    };
    check();
    for (int i = 0; i < 4; ++i) {
        edit->zoomBy(1);
        check();
    }
    edit->zoomBy(0);
    // the letters are those of the font it had: as wide, drawn in the same font
    auto now = edit->font();
    now.setPixelSize(100);
    auto before = own;
    before.setPixelSize(100);
    CHECK(QFontMetricsF(now).horizontalAdvance("Plan: DreamZero") == doctest::Approx(QFontMetricsF(before).horizontalAdvance("Plan: DreamZero")));
    CHECK(QFontMetricsF(now).xHeight() == doctest::Approx(QFontMetricsF(before).xHeight()).epsilon(0.05));
    auto drawnIn = [](const QFont& f) {
        QTextLayout l("Plan", f);
        l.beginLayout();
        l.createLine().setLineWidth(5000);
        l.endLayout();
        auto runs = l.glyphRuns(-1, -1, QTextLayout::RetrieveAll);
        return runs.isEmpty() ? QString() : runs[0].rawFont().familyName();
    };
    CHECK(drawnIn(now) == drawnIn(before));
    // typed: a line of letters, and one with Chinese after it; nothing of it in the note saved
    auto c = edit->textCursor();
    c.movePosition(QTextCursor::End);
    edit->setTextCursor(c);
    QTest::keyClick(edit, Qt::Key_Return);
    QTest::keyClicks(edit, "ACP");
    QTest::keyClick(edit, Qt::Key_Return);
    QInputMethodEvent typed;
    typed.setCommitString(QString::fromUtf8("\u8fd8\u6709"));
    QCoreApplication::sendEvent(edit, &typed);
    check();
    editor.flush();
    auto saved = jstr(*env.library.item(env.lib, key), "note");
    CHECK(saved.find("ACP") != std::string::npos);
    CHECK(saved.find("<code>int x;</code>") != std::string::npos);
    CHECK(saved.find("OurNotes Lines") == std::string::npos);
    CHECK(saved.find("font-family") == std::string::npos);
}

TEST_CASE("notes: a list's bullets stand beside the middle of the small letters, at any text size")
{
    app();
    Env env;
    auto key = jstr(env.library.createNote(env.lib, "<ul><li>xxx</li><li>xxx \u4e2d\u6587</li><li>xxx</li></ul><p>xxx</p>"), "key");
    NoteEditor editor;
    editor.resize(500, 500);
    editor.show();
    editor.setNote(env.lib, qs(key));
    auto* edit = editor.findChild<NoteTextEdit*>();
    edit->moveCursor(QTextCursor::End);  // (the text cursor is ink, too)
    for (int step = 0; step < 4; ++step) {
        if (step)
            edit->zoomBy(step == 3 ? -5 : 2);
        QApplication::processEvents();
        const auto image = edit->viewport()->grab().toImage().convertToFormat(QImage::Format_RGB32);
        const double dpr = image.devicePixelRatio();
        const auto paper = image.pixelColor(image.width() - 3, image.height() - 3);
        // the rows with ink from one x to another
        auto inked = [&](double x0, double x1, double y0, double y1) {
            int top = -1, bottom = -1;
            for (int y = int(y0 * dpr); y < int(y1 * dpr) && y < image.height(); ++y)
                for (int x = std::max(0, int(x0 * dpr)); x < int(x1 * dpr); ++x)
                    if (std::abs(image.pixelColor(x, y).lightness() - paper.lightness()) > 90) {
                        top = top < 0 ? y : top;
                        bottom = y;
                        break;
                    }
            return std::pair<double, double>(top / dpr, (bottom + 1) / dpr);
        };
        for (auto b = edit->document()->begin(); b.isValid() && b.textList(); b = b.next()) {
            QTextCursor c(b);
            const QRectF line = edit->cursorRect(c);
            c.setPosition(b.position() + 3);
            const double end = edit->cursorRect(c).left();
            auto bullet = inked(0, line.left() - 1, line.top(), line.bottom()), letters = inked(line.left(), end, line.top(), line.bottom());
            REQUIRE(bullet.first >= 0);
            REQUIRE(letters.first >= 0);
            CHECK(std::abs((bullet.first + bullet.second) / 2 - (letters.first + letters.second) / 2) <= 1.01);
            CHECK(bullet.second - bullet.first < (letters.second - letters.first) * 1.1 + 1);
        }
    }
}

TEST_CASE("notes: what is done to a note while a formula in it is typed stays when the formula is done")
{
    app();
    Env env;
    auto key = jstr(env.library.createNote(env.lib, "<p>one</p><p>two</p><p>three</p>"), "key");
    for (int what = 0; what < 5; ++what) {
        CAPTURE(what);
        NoteEditor editor;
        editor.resize(700, 500);
        editor.show();
        editor.setNote(env.lib, qs(key));
        auto* edit = editor.findChild<NoteTextEdit*>();
        edit->setFocus();
        const auto before = documentToNoteHtml(edit->document());
        QTextCursor formula(edit->document());
        formula.setPosition(7);  // (after "one" and "two")
        edit->setTextCursor(formula);
        QTest::keyClicks(edit, " ");
        edit->insertMath(false);
        QTest::keyClicks(edit, "a+b");
        auto act = [&](const char* name) {
            for (auto* a : editor.actions())
                if (a->text() == name)
                    a->trigger();
        };
        QTextCursor first(edit->document());
        switch (what) {
        case 0: act("Bulleted list"); break;
        case 1: act("Block quote"); break;
        case 2: edit->insertTable(edit->textCursor(), 2, 3); break;
        case 3: first.insertText("zero "); break;
        case 4: break;
        }
        auto c = edit->textCursor();
        c.setPosition(0);
        edit->setTextCursor(c);
        const auto html = documentToNoteHtml(edit->document());
        INFO(ss(html));
        CHECK(html.contains("$a+b$"));
        CHECK(html.contains("<ul>") == (what == 0));
        CHECK(html.contains("<blockquote>") == (what == 1));
        CHECK(html.contains("<table>") == (what == 2));
        CHECK(html.contains("zero one") == (what == 3));
        for (int i = 0; i < 100 && edit->document()->isUndoAvailable(); ++i)
            edit->undo();
        edit->commitMathEdits(true);
        CHECK(ss(documentToNoteHtml(edit->document())) == ss(before));
    }
}

TEST_CASE("notes: no line begins with the comma or full stop of the formula before it, at any width")
{
    app();
    Env env;
    const char* body = "<p>数据 <span class=\"math\">$x_0 \\sim p$</span>，噪声 <span class=\"math\">$\\epsilon \\sim N(0, I)$</span>，维度 <span class=\"math\">$d$</span>。</p>"
                       "<ul><li>It is <span class=\"math\">$a+b$</span>, and <span class=\"math\">$c$</span>); then（<span class=\"math\">$\\alpha_0 = 1$</span>），<span class=\"math\">$t=1$</span> 是噪声</li></ul>"
                       "<p style=\"text-align: center\"><span class=\"math\">$x$</span>。<span class=\"math\">$y$</span>。<span class=\"math\">$z+w+u+v$</span>。</p>"
                       "<table><tr><td>对 <span class=\"math\">$\\theta$</span>；是</td><td><span class=\"math\">$\\frac{a}{b}$</span>。</td></tr></table>";
    NoteEditor editor;
    editor.setNote(env.lib, qs(jstr(env.library.createNote(env.lib, body), "key")));
    editor.show();
    auto* edit = editor.findChild<NoteTextEdit*>();
    const QString marks = QString::fromUtf8("，。；）,);");
    int kept = 0;
    for (int width = 90; width < 700; width += 3) {
        editor.resize(width, 600);
        QApplication::processEvents();
        for (auto block = edit->document()->begin(); block.isValid(); block = block.next()) {
            auto* layout = block.layout();
            const auto text = block.text();
            for (int i = 0; i < layout->lineCount(); ++i) {
                const auto line = layout->lineAt(i);
                INFO("width ", width, " line ", i, " of ", ss(text));
                // the formula has its own width again, and nothing sticks out but a mark
                const int last = line.textStart() + line.textLength() - 1;
                if (line.textLength() > 1 && marks.contains(text[last]))
                    CHECK(line.naturalTextWidth() < line.width() + 1);
                if (i == 0 || text[line.textStart() - 1] != QChar::ObjectReplacementCharacter || !marks.contains(text[line.textStart()]))
                    continue;
                // only where there was nowhere else to end the line: before the formula it begins
                const auto before = layout->lineAt(i - 1);
                CHECK(text.mid(before.textStart(), before.textLength() - 1).trimmed().size() <= 1);
                ++kept;
            }
        }
    }
    CHECK(kept < 60);  // (a formula wider than the note)
}

TEST_CASE("notes: a table's words are whole while there is room, in a pane of any width; nothing to undo or save for that")
{
    app();
    Env env;
    const std::string body = "<div data-schema-version=\"9\"><p>x</p><table><tr><th align=\"left\"></th><th align=\"left\">训练目标</th><th align=\"left\">采样方程</th><th align=\"left\">一步的操作</th></tr>"
                             "<tr><td>DDPM</td><td><span class=\"math\">$\\epsilon$</span>（<span class=\"math\">$L_{\\text{simple}}$</span>）</td><td>reverse SDE（ancestral）</td>"
                             "<td>先算 <span class=\"math\">$\\hat x_0$</span>，再按 <span class=\"math\">$t'$</span> 重新混合；等于坐标下的 Euler 步</td></tr></table><p>after</p></div>";
    auto key = jstr(env.library.createNote(env.lib, body), "key");
    NoteEditor editor;
    editor.setNote(env.lib, qs(key));
    editor.show();
    auto* edit = editor.findChild<NoteTextEdit*>();
    auto broken = [&] {
        QStringList out;
        for (auto block = edit->document()->begin(); block.isValid(); block = block.next())
            for (int i = 1; i < block.layout()->lineCount(); ++i) {
                const int at = block.layout()->lineAt(i).textStart();
                const auto text = block.text();
                if (text[at - 1].unicode() < 128 && text[at - 1].isLetter() && text[at].unicode() < 128 && text[at].isLetter())
                    out << text.mid(at - 4, 8);
            }
        return ss(out.join(" "));
    };
    auto* doc = edit->document();
    auto* table = qobject_cast<QTextTable*>(doc->rootFrame()->childFrames().first());
    for (int width = 330; width < 900; width += 7) {
        CAPTURE(width);
        editor.resize(width, 600);
        QApplication::processEvents();
        CHECK(broken() == "");
        CHECK(doc->documentLayout()->frameBoundingRect(table).width() <= doc->textWidth() - doc->documentMargin() + 1);
    }
    CHECK_FALSE(doc->isUndoAvailable());
    CHECK_FALSE(doc->isModified());
    CHECK(ss(documentToNoteHtml(doc)) == body);
    // written in: its columns follow, one step to undo, and what was undone can be done again
    editor.resize(420, 600);
    auto c = table->cellAt(1, 0).lastCursorPosition();
    edit->setTextCursor(c);
    edit->setFocus();
    QTest::keyClicks(edit, " sampler");
    QApplication::processEvents();
    CHECK(broken() == "");
    const auto written = documentToNoteHtml(doc);
    edit->undo();
    QApplication::processEvents();
    editor.resize(700, 600);
    QApplication::processEvents();
    CHECK(ss(documentToNoteHtml(doc)) == body);
    REQUIRE(doc->isRedoAvailable());
    edit->redo();
    CHECK(documentToNoteHtml(doc) == written);
}

TEST_CASE("notes: anything done to a note, in any order: what is saved opens as it was, and undone it is as at first")
{
    // (OURNOTES_NOTE_SEEDS: how many, from which on: "2000 1"; some steps told with OURNOTES_NOTE_STEPS)
    app();
    const auto asked = qEnvironmentVariable("OURNOTES_NOTE_SEEDS", "24 1").split(' ');
    const int seeds = asked[0].toInt(), from = asked.value(1, "1").toInt();
    const bool tell = qEnvironmentVariableIsSet("OURNOTES_NOTE_STEPS");
    const QStringList words{"word", " ", "two words ", "# ", "## ", "- ", "1. ", "> ", "**bold** ", "`code` ", "$x^2$ ", "$$y$$", "a_b", "*", "$", "|", "\\", "&", "<b>", "https://a.org ", "x = "};
    const QStringList chinese{QString::fromUtf8("中文"), QString::fromUtf8("，"), QString::fromUtf8("公式"), QString::fromUtf8("。"), QString::fromUtf8("（见下）")};
    const QStringList htmls{"<p>one</p><p><b>two</b> <i>x</i></p>", "<ul><li>a</li><li>b<ul><li>c</li></ul></li></ul>", "<h2>Head</h2><p>text</p>",
                            "<table><tr><th>h</th><th>i</th></tr><tr><td>1</td><td>$z$</td></tr></table>", "<blockquote><p>said</p></blockquote>", "<pre>a = 1\nb = 2</pre>",
                            "<p style=\"background-color:#fff;color:#111\">page <span style=\"color:#ff6666\">red</span></p>"};
    const QStringList markdowns{"# T\n\n- a\n- b\n\ntext `c`", "| a | b |\n|---|---|\n| 1 | 2 |", "> quote\n\n1. x\n2. y", "$$\\begin{aligned} a &= b \\\\ &= c \\end{aligned}$$"};
    int looked = 0;
    for (int seed = from; seed < from + seeds; ++seed) {
        CAPTURE(seed);
        QRandomGenerator random(seed);
        auto pick = [&](int n) { return int(random.bounded(n)); };
        Env env;
        const std::string first = seed % 3 ? "<div data-schema-version=\"9\"><h1>Title</h1><p>Some <strong>words</strong> and <span class=\"math\">$a$</span></p><ul><li>x</li><li>y</li></ul><p>end</p></div>" : "";
        auto key = jstr(env.library.createNote(env.lib, first), "key"), other = jstr(env.library.createNote(env.lib, "<p>other</p>"), "key");
        NoteEditor editor;
        editor.resize(300 + pick(900), 500);
        editor.show();
        editor.setNote(env.lib, qs(key));
        auto* edit = editor.findChild<NoteTextEdit*>();
        edit->setFocus();
        const auto start = documentToNoteHtml(edit->document());
        bool reopened = false;
        QStringList steps;
        auto act = [&](const char* name) {
            for (auto* a : editor.actions())
                if (a->text() == name)
                    a->trigger();
        };
        const int count = 25 + pick(50);
        for (int i = 0; i < count; ++i) {
            const int what = pick(46);
            steps << QString::number(what);
            if (tell)
                qInfo() << seed << i << what;
            switch (what) {
            case 0: case 1: case 2: case 3: case 4: QTest::keyClicks(edit, words[pick(int(words.size()))]); break;
            case 5: case 6: {
                QInputMethodEvent e;
                e.setCommitString(chinese[pick(int(chinese.size()))]);
                QCoreApplication::sendEvent(edit, &e);
                break;
            }
            case 7: case 8: case 9: QTest::keyClick(edit, Qt::Key_Return); break;
            case 10: case 11: QTest::keyClick(edit, Qt::Key_Backspace); break;
            case 12: QTest::keyClick(edit, Qt::Key_Delete); break;
            case 13: QTest::keyClick(edit, std::array{Qt::Key_Left, Qt::Key_Right, Qt::Key_Up, Qt::Key_Down, Qt::Key_Home, Qt::Key_End}[pick(6)]); break;
            case 14: case 15: QTest::keyClick(edit, std::array{Qt::Key_Left, Qt::Key_Right, Qt::Key_Up, Qt::Key_Down}[pick(4)], Qt::ShiftModifier); break;
            case 16: { auto c = edit->textCursor(); c.setPosition(pick(edit->document()->characterCount())); edit->setTextCursor(c); break; }
            case 17: act(std::array{"Bold", "Italic", "Underline", "Strikethrough"}[pick(4)]); break;
            case 18: act("Code"); break;
            case 19: act("Bulleted list"); break;
            case 20: act("Numbered list"); break;
            case 21: act("Block quote"); break;
            case 22: { auto* box = editor.findChild<QComboBox*>(); box->setCurrentIndex(pick(4)); emit box->activated(box->currentIndex()); break; }
            case 23: edit->insertMath(pick(2)); break;
            case 24: edit->nextAlignedLine(); break;
            case 25: QTest::keyClick(edit, Qt::Key_Escape); break;
            case 26: edit->insertTable(edit->textCursor(), 1 + pick(3), 2 + pick(2)); break;
            case 27: if (edit->textCursor().currentTable()) edit->editTable(edit->textCursor(), NoteTextEdit::TableEdit(pick(7))); break;
            case 28: QTest::keyClick(edit, Qt::Key_Tab); break;
            case 29: { auto* m = new QMimeData; m->setHtml(htmls[pick(int(htmls.size()))]); QApplication::clipboard()->setMimeData(m); edit->paste(); break; }
            case 30: { auto* m = new QMimeData; m->setText(markdowns[pick(int(markdowns.size()))]); QApplication::clipboard()->setMimeData(m); edit->paste(); break; }
            case 31: { const int n = 1 + pick(4); for (int k = 0; k < n; ++k) edit->undo(); if (pick(2)) edit->redo(); break; }
            case 32: if (pick(2)) edit->copy(); else edit->cut(); edit->paste(); break;
            case 34: case 35: {  // from somewhere to somewhere, in formulas where there are some
                std::vector<int> formulas;
                for (auto block = edit->document()->begin(); block.isValid(); block = block.next())
                    for (auto it = block.begin(); !it.atEnd(); ++it)
                        if (it.fragment().charFormat().isImageFormat())
                            formulas.push_back(it.fragment().position());
                auto place = [&] {
                    if (formulas.empty() || pick(3) == 0)
                        return QPoint(pick(edit->viewport()->width()), pick(edit->viewport()->height()));
                    QTextCursor c(edit->document());
                    c.setPosition(formulas[pick(int(formulas.size()))]);
                    const auto left = edit->cursorRect(c);
                    c.movePosition(QTextCursor::NextCharacter);
                    return QPoint(left.left() + pick(std::max(1, edit->cursorRect(c).left() - left.left())), left.top() + pick(std::max(1, left.height())));
                };
                const auto from = place(), to = place();
                QTest::mousePress(edit->viewport(), Qt::LeftButton, {}, from);
                for (auto at : {(from + to) / 2, to}) {
                    QMouseEvent move(QEvent::MouseMove, at, edit->viewport()->mapToGlobal(at), Qt::NoButton, Qt::LeftButton, {});
                    if (!edit->textCursor().hasSelection() || i % 2)
                        QApplication::sendEvent(edit->viewport(), &move);
                }
                QTest::mouseRelease(edit->viewport(), Qt::LeftButton, {}, to);
                for (auto& one : edit->formulaParts())
                    CHECK(one.part.from < one.part.to);
                if (auto c = edit->textCursor(); !edit->formulaParts().empty() && !c.hasComplexSelection()) {  // as many copied as are selected
                    edit->copy();
                    QTextDocument copied;
                    copied.setHtml(QString::fromUtf8(QApplication::clipboard()->mimeData()->data("application/x-ournotes-note-fragment")));
                    int things = 0;
                    for (int k = 0; k < copied.characterCount(); ++k)
                        things += copied.characterAt(k) == QChar::ObjectReplacementCharacter;
                    CHECK(things == c.selectedText().count(QChar::ObjectReplacementCharacter));
                }
                break;
            }
            case 36: case 37: {
                const QString wanted = std::array{"Text: Red", "Text: Purple", "Highlight: Green", "Clear formatting"}[pick(4)];
                for (auto* a : editor.findChildren<QAction*>())
                    if (a->text() == wanted)
                        a->trigger();
                break;
            }
            case 33:
                if (pick(4)) {  // (no edit: nothing to save, nothing to undo)
                    const auto html = documentToNoteHtml(edit->document());
                    const int steps = edit->document()->availableUndoSteps();
                    if (pick(2))
                        editor.resize(300 + pick(1300), 200 + pick(600));
                    else
                        editor.setZoom(std::array{50, 80, 100, 125, 200, 300}[pick(6)]);
                    CHECK(documentToNoteHtml(edit->document()) == html);
                    CHECK(edit->document()->availableUndoSteps() == steps);
                } else {  // another note and back
                    editor.setNote(env.lib, qs(other));
                    editor.setNote(env.lib, qs(key));
                    reopened = true;
                }
                break;
            case 38: case 39: {  // a number for one of the formulas, or none
                std::vector<int> formulas;
                for (auto block = edit->document()->begin(); block.isValid(); block = block.next())
                    for (auto it = block.begin(); !it.atEnd(); ++it)
                        if (it.fragment().charFormat().isImageFormat())
                            formulas.push_back(it.fragment().position());
                if (!formulas.empty())
                    edit->numberFormula(formulas[size_t(pick(int(formulas.size())))], pick(3));
                break;
            }
            case 40: edit->numberFormulas(pick(3)); break;
            case 41: case 42:
                edit->insertMath(true);
                QTest::keyClicks(edit, std::array{"n", "x \\tag{}", "k \\tag{7}", "a &= b \\tag{}"}[pick(4)]);
                if (pick(2))
                    QTest::keyClick(edit, Qt::Key_Escape);
                break;
            }
            if (what == 43 || what == 44) {
                if (const auto formulas = formulasOf(edit->document()); !formulas.empty())
                    edit->referToFormula(formulas[size_t(pick(int(formulas.size())))].at);
            } else if (what == 45) {
                if (const auto headings = noteHeadings(edit->document()); !headings.empty())
                    edit->referToHeading(headings[size_t(pick(int(headings.size())))].text);
            }
            // whatever was done, the numbers go down the note one by one (none while one is written)
            {
                std::string numbers, wanted;
                bool open = false;
                int n = 0;
                for (auto block = edit->document()->begin(); block.isValid(); block = block.next())
                    for (auto it = block.begin(); !it.atEnd(); ++it) {
                        const auto f = it.fragment().charFormat();
                        QString latex;
                        bool display = false;
                        open = open || f.hasProperty(kMathSourceProperty);
                        if (!f.isImageFormat() || !parseMathResourceName(f.toImageFormat().name(), &latex, &display) || !isDisplayedFormula(block))
                            continue;
                        for (int k = 0; k < it.fragment().length(); ++k)
                            if (const auto tag = readFormulaTag(ss(latex)); tag.counted)
                                numbers += tag.number + " ", wanted += std::to_string(++n) + " ";
                    }
                INFO("steps: ", ss(steps.join(' ')));
                if (!open) {
                    CHECK(numbers == wanted);
                    // and as those who write notes without the app have them
                    const auto now = ss(documentToNoteHtml(edit->document()));
                    CHECK(settleNoteFormulas(now, ss(edit->document()->property(kNoteLinkProperty).toString())) == now);
                }
            }
            CHECK(edit->textCursor().position() < edit->document()->characterCount());
            edit->document()->documentLayout()->documentSize();  // (the rest of a long note is laid out a little later)
            QStringList unseen;
            for (auto block = edit->document()->begin(); block.isValid(); block = block.next())
                if (!block.layout()->lineCount())
                    unseen << block.text();
            CHECK(ss(unseen.join(" | ")) == "");
            if (i % 12 == 11 || i == count - 1) {
                INFO("steps: ", ss(steps.join(' ')));
                edit->commitMathEdits(true);
                QApplication::processEvents();
                const auto saved = documentToNoteHtml(edit->document());
                noteMarks(edit->document());
                noteHeadings(edit->document());
                // opened again
                QTextDocument again;
                again.setDefaultStyleSheet(noteStyleSheet());
                again.setProperty(kNoteLinkProperty, edit->document()->property(kNoteLinkProperty));
                again.setHtml(noteHtmlForEditor(saved, env.lib, &again));
                prepareNote(&again);
                const auto same = documentToNoteHtml(&again);
                ++looked;
                CHECK(ss(same) == ss(saved));
                if (same != saved)
                    break;
            }
        }
        if (!reopened) {
            INFO("steps: ", ss(steps.join(' ')));
            for (int i = 0; i < 2000 && edit->document()->isUndoAvailable(); ++i)
                edit->undo();
            edit->commitMathEdits(true);
            CHECK(ss(documentToNoteHtml(edit->document())) == ss(start));
        }
    }
    CHECK(looked > seeds);
}

TEST_CASE("notes: a tab is as wide as four spaces, at any text size")
{
    app();
    Env env;
    auto note = env.library.createNote(env.lib, "<p></p>");
    NoteEditor editor;
    editor.resize(600, 400);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    auto* edit = editor.findChild<NoteTextEdit*>();
    for (int zoom : {100, 150}) {
        editor.setZoom(zoom);
        INFO("zoom " << zoom);
        CHECK(edit->tabStopDistance() == doctest::Approx(4 * QFontMetricsF(edit->font()).horizontalAdvance(' ')));
    }
}

TEST_CASE("notes: Ctrl+B, Ctrl+I and Ctrl+U format the text")
{
    app();
    Env env;
    auto note = env.library.createNote(env.lib, "<p></p>");
    NoteEditor editor;
    editor.resize(600, 400);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    auto* edit = editor.findChild<NoteTextEdit*>();
    edit->setFocus();
    QApplication::processEvents();
    QTest::keyClicks(edit, "plain ");
    QTest::keyClick(edit, Qt::Key_B, Qt::ControlModifier);
    QTest::keyClicks(edit, "bold");
    QTest::keyClick(edit, Qt::Key_B, Qt::ControlModifier);
    QTest::keyClick(edit, Qt::Key_I, Qt::ControlModifier);
    QTest::keyClicks(edit, " slanted");
    auto block = edit->document()->begin();
    auto formatOf = [&](const QString& word) {
        QTextCursor c(edit->document());
        c.setPosition(block.position() + block.text().indexOf(word) + 1);
        return c.charFormat();
    };
    CHECK(block.text() == "plain bold slanted");
    CHECK(formatOf("plain").fontWeight() != QFont::Bold);
    CHECK(formatOf("bold").fontWeight() == QFont::Bold);
    CHECK(!formatOf("bold").fontItalic());
    CHECK(formatOf("slanted").fontItalic());
    CHECK(formatOf("slanted").fontWeight() != QFont::Bold);
    // on a selection
    QTest::keyClick(edit, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(edit, Qt::Key_U, Qt::ControlModifier);
    CHECK(formatOf("plain").fontUnderline());
    CHECK(formatOf("slanted").fontUnderline());
}

TEST_CASE("library: rows are as high whatever is written in them, and in whichever order")
{
    app();
    Env env;
    env.library.createItem(env.lib, Json{{"itemType", "webpage"}, {"title", "A word in English"}});
    env.library.createItem(env.lib, Json{{"itemType", "webpage"}, {"title", "\u4eff\u751f\u5730\u96f7\u4eba"}});
    env.library.createCollection(env.lib, "Collection");
    env.library.createCollection(env.lib, "\u4e2d\u6587");
    LibraryView view;
    view.resize(1000, 700);
    view.show();
    QApplication::processEvents();
    auto* model = view.findChild<ItemsModel*>();
    REQUIRE(model);
    QTreeView* items = nullptr;
    for (auto* t : view.findChildren<QTreeView*>())
        if (t->model() == model)
            items = t;
    REQUIRE(items);
    std::set<int> heights;
    QSet<QString> first;
    for (auto order : {Qt::AscendingOrder, Qt::DescendingOrder}) {
        items->sortByColumn(ItemsModel::Title, order);
        QApplication::processEvents();
        REQUIRE(model->rowCount() == 2);
        first << model->index(0, ItemsModel::Title).data().toString();
        for (int row : {0, 1})
            heights.insert(items->visualRect(model->index(row, ItemsModel::Title)).height());
        // not for the view's sake alone: each row asks for as much
        for (int row : {0, 1})
            heights.insert(items->itemDelegate()->sizeHint([&] {
                QStyleOptionViewItem o;
                o.initFrom(items);
                o.widget = items;
                o.font = items->font();
                o.decorationSize = items->iconSize();
                return o;
            }(), model->index(row, ItemsModel::Title)).height());
    }
    CHECK(first.size() == 2);
    CHECK(heights.size() == 1);
    // room for the characters themselves
    CHECK(*heights.begin() >= QFontMetrics(items->font()).height());
}

TEST_CASE("library: a column's edge follows the mouse, the columns after it make room")
{
    app();
    Env env;
    env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Book"}});
    LibraryView view;
    view.resize(1400, 700);
    view.show();
    QApplication::processEvents();
    QTreeView* items = nullptr;
    for (auto* t : view.findChildren<QTreeView*>())
        if (qobject_cast<ItemsModel*>(t->model()))
            items = t;
    REQUIRE(items);
    auto* header = items->header();
    header->showSection(ItemsModel::Date);
    QApplication::processEvents();
    auto rightEdge = [&](int c) { return header->sectionViewportPosition(c) + header->sectionSize(c); };
    auto lastEnd = [&] {
        int end = 0;
        for (int c = 0; c < header->count(); ++c)
            if (!header->isSectionHidden(c))
                end = std::max(end, rightEdge(c));
        return end;
    };
    REQUIRE(lastEnd() == items->viewport()->width());
    int title = header->sectionSize(ItemsModel::Title), creator = header->sectionSize(ItemsModel::Creator);
    int edge = rightEdge(ItemsModel::Creator);
    int y = header->height() / 2;
    QTest::mousePress(header->viewport(), Qt::LeftButton, {}, QPoint(edge - 1, y));
    for (int dx = 5; dx <= 40; dx += 5)
        QTest::mouseMove(header->viewport(), QPoint(edge - 1 + dx, y));
    QTest::mouseRelease(header->viewport(), Qt::LeftButton, {}, QPoint(edge - 1 + 40, y));
    CHECK(std::abs(rightEdge(ItemsModel::Creator) - (edge + 40)) <= 1);  // where the mouse let go
    CHECK(header->sectionSize(ItemsModel::Creator) == creator + 40);
    CHECK(header->sectionSize(ItemsModel::Title) == title);  // the columns before it stay
    CHECK(lastEnd() == items->viewport()->width());

    // and back, narrower
    edge = rightEdge(ItemsModel::Creator);
    QTest::mousePress(header->viewport(), Qt::LeftButton, {}, QPoint(edge - 1, y));
    for (int dx = 5; dx <= 60; dx += 5)
        QTest::mouseMove(header->viewport(), QPoint(edge - 1 - dx, y));
    QTest::mouseRelease(header->viewport(), Qt::LeftButton, {}, QPoint(edge - 1 - 60, y));
    CHECK(std::abs(rightEdge(ItemsModel::Creator) - (edge - 60)) <= 1);
    CHECK(header->sectionSize(ItemsModel::Title) == title);
    CHECK(lastEnd() == items->viewport()->width());
}

TEST_CASE("notes: Markdown typed or pasted becomes formatting")
{
    app();
    Env env;
    auto note = env.library.createNote(env.lib, "<p></p>");
    NoteEditor editor;
    editor.resize(600, 500);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    auto* edit = editor.findChild<NoteTextEdit*>();
    REQUIRE(edit);
    edit->setFocus();
    auto* doc = edit->document();

    QTest::keyClicks(edit, "# Title");
    CHECK(doc->begin().blockFormat().headingLevel() == 1);
    CHECK(doc->begin().text() == "Title");
    QTest::keyClick(edit, Qt::Key_Return);
    QTest::keyClicks(edit, "- first");
    CHECK(edit->textCursor().currentList());
    CHECK(edit->textCursor().block().text() == "first");
    QTest::keyClick(edit, Qt::Key_Return);
    QTest::keyClick(edit, Qt::Key_Return);  // out of the list
    QTest::keyClicks(edit, "> quoted");
    CHECK(edit->textCursor().blockFormat().leftMargin() >= 20);
    QTest::keyClick(edit, Qt::Key_Return);
    auto quote = edit->textCursor().blockFormat();
    quote.setLeftMargin(0);
    quote.setRightMargin(0);
    edit->textCursor().setBlockFormat(quote);

    QTest::keyClicks(edit, "a **bold** and *slanted* and `code` and ~~gone~~ and snake_case_name");
    auto block = edit->textCursor().block();
    CHECK(block.text() == "a bold and slanted and code and gone and snake_case_name");
    auto formatAt = [&](const QString& word) {
        QTextCursor c(doc);
        c.setPosition(block.position() + block.text().indexOf(word) + 1);
        return c.charFormat();
    };
    CHECK(formatAt("bold").fontWeight() == QFont::Bold);
    CHECK(formatAt("slanted").fontItalic());
    CHECK(formatAt("code").fontFixedPitch());
    CHECK(formatAt("gone").fontStrikeOut());
    CHECK(formatAt("and").fontWeight() != QFont::Bold);
    CHECK(!formatAt("snake").fontItalic());

    // a link, and Ctrl+Z gives back what was typed
    QTest::keyClicks(edit, " [site](https://example.org)");
    CHECK(edit->textCursor().block().text().endsWith(" site"));
    CHECK(formatAt("site").anchorHref() == "https://example.org");
    QTest::keyClick(edit, Qt::Key_Z, Qt::ControlModifier);
    CHECK(edit->textCursor().block().text().endsWith(" [site](https://example.org)"));
    QTest::keyClick(edit, Qt::Key_Y, Qt::ControlModifier);
    CHECK(edit->textCursor().block().text().endsWith(" site"));

    editor.flush();
    auto html = jstr(*env.library.item(env.lib, jstr(note, "key")), "note");
    CHECK(html.find("<h1>Title</h1>") != std::string::npos);
    CHECK(html.find("<li>") != std::string::npos);
    CHECK(html.find("bold</") != std::string::npos);
    CHECK(html.find("**") == std::string::npos);
    CHECK(html.find("href=\"https://example.org\"") != std::string::npos);

    // pasted as plain text
    edit->moveCursor(QTextCursor::End);
    QTest::keyClick(edit, Qt::Key_Return);
    QApplication::clipboard()->setText("## Pasted\n\n- one\n- **two** with $x_y$\n\n$$E=mc^2$$\n");
    int blocksBefore = doc->blockCount();
    edit->paste();
    CHECK(doc->blockCount() > blocksBefore + 2);
    bool heading = false, bold = false;
    for (auto b = doc->begin(); b.isValid(); b = b.next()) {
        heading |= b.text() == "Pasted" && b.blockFormat().headingLevel() == 2;
        for (auto it = b.begin(); !it.atEnd(); ++it)
            bold |= it.fragment().text() == "two" && it.fragment().charFormat().fontWeight() == QFont::Bold;
    }
    CHECK(heading);
    CHECK(bold);
    QStringList latex;
    CHECK(countMath(doc, &latex) == 2);
    CHECK(latex.contains("x_y"));
    CHECK(latex.contains("E=mc^2"));

    // comments stay as typed
    NoteTextEdit comment;
    comment.show();
    QTest::keyClicks(&comment, "# not a heading **nor bold**");
    CHECK(comment.toPlainText() == "# not a heading **nor bold**");
}

TEST_CASE("notes: a Markdown table typed is a table; Tab and Enter go through it; kept as Zotero's <table>")
{
    app();
    Env env;
    auto note = env.library.createNote(env.lib, "<p></p>");
    NoteEditor editor;
    editor.resize(700, 500);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    auto* edit = editor.findChild<NoteTextEdit*>();
    REQUIRE(edit);
    edit->setFocus();
    auto* doc = edit->document();
    auto cellText = [](QTextTable* t, int r, int c) {
        auto cell = t->cellAt(r, c);
        QTextCursor cur = cell.firstCursorPosition();
        cur.setPosition(cell.lastCursorPosition().position(), QTextCursor::KeepAnchor);
        return cur.selectedText();
    };
    auto alignOf = [](QTextTable* t, int r, int c) {
        return t->cellAt(r, c).firstCursorPosition().blockFormat().alignment() & (Qt::AlignLeft | Qt::AlignRight | Qt::AlignHCenter);
    };

    QTest::keyClicks(edit, "Results");
    QTest::keyClick(edit, Qt::Key_Return);
    QTest::keyClicks(edit, "| Model | Acc. |");
    QTest::keyClick(edit, Qt::Key_Return);
    QTest::keyClicks(edit, "|:--|--:|");
    QTest::keyClick(edit, Qt::Key_Return);
    auto* table = edit->textCursor().currentTable();
    REQUIRE(table);
    CHECK(table->rows() == 2);
    CHECK(table->columns() == 2);
    CHECK(table->format().headerRowCount() == 1);
    CHECK(table->format().border() == 1);
    CHECK(cellText(table, 0, 0) == "Model");
    CHECK(cellText(table, 0, 1) == "Acc.");
    CHECK(table->cellAt(0, 0).firstCursorPosition().charFormat().fontWeight() == QFont::Bold);
    CHECK(alignOf(table, 1, 1) == Qt::AlignRight);
    CHECK(table->cellAt(edit->textCursor()).row() == 1);  // in the first cell under the header
    CHECK(table->cellAt(edit->textCursor()).column() == 0);
    CHECK(doc->begin().text() == "Results");

    // Tab to the next cell, a new row after the last; Shift+Tab back
    QTest::keyClicks(edit, "A");
    QTest::keyClick(edit, Qt::Key_Tab);
    QTest::keyClicks(edit, "0.91");
    QTest::keyClick(edit, Qt::Key_Backtab);
    CHECK(table->cellAt(edit->textCursor()).column() == 0);
    QTest::keyClick(edit, Qt::Key_Tab);
    QTest::keyClick(edit, Qt::Key_Tab);
    CHECK(table->rows() == 3);
    CHECK(table->cellAt(edit->textCursor()).row() == 2);
    CHECK(alignOf(table, 2, 1) == Qt::AlignRight);  // as the column above
    CHECK(table->cellAt(2, 0).firstCursorPosition().charFormat().fontWeight() != QFont::Bold);
    QTest::keyClicks(edit, "B");
    // Enter: the cell below (a new row); in an empty last row, out of the table without it
    QTest::keyClick(edit, Qt::Key_Return);
    CHECK(table->rows() == 4);
    QTest::keyClick(edit, Qt::Key_Return);
    CHECK(!edit->textCursor().currentTable());
    CHECK(table->rows() == 3);
    QTest::keyClicks(edit, "after");
    CHECK(edit->textCursor().block().text() == "after");

    editor.flush();
    auto html = jstr(*env.library.item(env.lib, jstr(note, "key")), "note");
    INFO(html);
    CHECK(html.find("<p>Results</p><table><tr><th align=\"left\">Model</th><th align=\"right\">Acc.</th></tr>"
                    "<tr><td>A</td><td align=\"right\">0.91</td></tr><tr><td>B</td><td align=\"right\"></td></tr></table>"
                    "<p>after</p>") != std::string::npos);
    CHECK(html.find("<strong>") == std::string::npos);  // the header row is bold as <th>

    // opened again: the same table, header row and all
    {
        NoteEditor again;
        again.resize(700, 500);
        again.show();
        again.setNote(env.lib, qs(jstr(note, "key")));
        auto* d = again.findChild<NoteTextEdit*>()->document();
        QTextTable* t = nullptr;
        for (auto* f : d->rootFrame()->childFrames())
            t = t ? t : qobject_cast<QTextTable*>(f);
        REQUIRE(t);
        CHECK(t->rows() == 3);
        CHECK(t->format().headerRowCount() == 1);
        CHECK(t->format().border() == 1);
        CHECK(cellText(t, 1, 1) == "0.91");
        CHECK(alignOf(t, 1, 1) == Qt::AlignRight);
        CHECK(alignOf(t, 0, 0) == Qt::AlignLeft);
        again.flush();
        CHECK(jstr(*env.library.item(env.lib, jstr(note, "key")), "note") == html);  // nothing to save
    }

    // copied out: a Markdown table in text, Zotero's table in HTML
    edit->selectAll();
    edit->copy();
    auto* copied = QApplication::clipboard()->mimeData();
    INFO(copied->text().toStdString());
    CHECK(copied->text() == "Results\n| Model | Acc. |\n| --- | --: |\n| A | 0.91 |\n| B |  |\nafter");
    CHECK(copied->html().contains("<th align=\"left\">Model</th>"));

    // the context menu's rows and columns
    QTextCursor inA(doc);
    inA.setPosition(table->cellAt(1, 0).firstPosition());
    edit->editTable(inA, NoteTextEdit::TableEdit::RowAbove);
    CHECK(table->rows() == 4);
    CHECK(cellText(table, 2, 0) == "A");
    edit->editTable(inA, NoteTextEdit::TableEdit::DeleteRow);
    CHECK(table->rows() == 3);
    QTextCursor inHeader(doc);
    inHeader.setPosition(table->cellAt(0, 1).firstPosition());
    edit->editTable(inHeader, NoteTextEdit::TableEdit::ColumnRight);
    CHECK(table->columns() == 3);
    CHECK(table->cellAt(0, 2).firstCursorPosition().charFormat().fontWeight() == QFont::Bold);
    edit->editTable(inHeader, NoteTextEdit::TableEdit::RowAbove);  // not above the header
    CHECK(cellText(table, 0, 0) == "Model");
    QTextCursor inNew(doc);
    inNew.setPosition(table->cellAt(1, 2).firstPosition());
    edit->editTable(inNew, NoteTextEdit::TableEdit::DeleteColumn);
    CHECK(table->columns() == 2);
    QTextCursor anywhere(doc);
    anywhere.setPosition(table->cellAt(1, 1).firstPosition());
    edit->editTable(anywhere, NoteTextEdit::TableEdit::DeleteTable);
    bool tableLeft = false;
    for (auto* f : doc->rootFrame()->childFrames())
        tableLeft = tableLeft || qobject_cast<QTextTable*>(f);
    CHECK(!tableLeft);
    CHECK(doc->toPlainText() == "Results\nafter");  // the lines around it stay apart

    // Ctrl+Z after Enter gives back the two typed lines
    edit->moveCursor(QTextCursor::End);
    QTest::keyClick(edit, Qt::Key_Return);
    QTest::keyClicks(edit, "| a | b |");
    QTest::keyClick(edit, Qt::Key_Return);
    QTest::keyClicks(edit, "|---|---|");
    QTest::keyClick(edit, Qt::Key_Return);
    REQUIRE(edit->textCursor().currentTable());
    QTest::keyClick(edit, Qt::Key_Z, Qt::ControlModifier);
    CHECK(!edit->textCursor().currentTable());
    CHECK(doc->toPlainText().endsWith("| a | b |\n|---|---|"));
    // a row of dashes under text that is not a row of cells is no table
    edit->selectAll();
    QTest::keyClick(edit, Qt::Key_Delete);
    QTest::keyClicks(edit, "just words");
    QTest::keyClick(edit, Qt::Key_Return);
    QTest::keyClicks(edit, "|---|");
    QTest::keyClick(edit, Qt::Key_Return);
    CHECK(!edit->textCursor().currentTable());
}

TEST_CASE("notes: a table's cells line up on their first lines, formulas or not; inline formulas are one line")
{
    app();
    Env env;
    auto note = env.library.createNote(
        env.lib, "<div data-schema-version=\"9\"><table><tr><th>Model</th><th>Params</th><th>Acc.</th></tr>"
                 "<tr><td><span class=\"math\">$\\frac{1}{2}$</span>-Net</td><td>25M</td><td><span class=\"math\">$x^2$</span></td></tr>"
                 "<tr><td>plain</td><td>12M</td><td>74.2</td></tr></table><p>after</p></div>");
    NoteEditor editor;
    editor.resize(700, 500);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    auto* edit = editor.findChild<NoteTextEdit*>();
    auto* doc = edit->document();
    QApplication::processEvents();
    QTextTable* table = nullptr;
    for (auto* f : doc->rootFrame()->childFrames())
        table = table ? table : qobject_cast<QTextTable*>(f);
    REQUIRE(table);
    auto baselines = [&](int row) {
        std::vector<qreal> out;
        for (int c = 0; c < table->columns(); ++c) {
            auto block = table->cellAt(row, c).firstCursorPosition().block();
            QRectF r = doc->documentLayout()->blockBoundingRect(block);
            auto line = block.layout()->lineAt(0);
            out.push_back(r.top() + line.y() + line.ascent());
        }
        return out;
    };
    auto even = [&](int row) {
        auto b = baselines(row);
        auto [lo, hi] = std::minmax_element(b.begin(), b.end());
        INFO("row " << row << ": " << b[0] << " " << b[1] << " " << b[2]);
        return *hi - *lo <= 1.0;
    };
    CHECK(even(0));
    CHECK(even(1));  // the fraction made the first cell's line taller
    CHECK(even(2));
    CHECK(doc->availableUndoSteps() == 0);  // opened: nothing to undo
    editor.flush();
    CHECK(jstr(*env.library.item(env.lib, jstr(note, "key")), "note").find("margin") == std::string::npos);

    // a formula typed into a cell of the last row leaves the row's text where it was; undo
    // and redo go through it as through any edit (nothing else is done to the note)
    auto before = baselines(2);
    QTextCursor c(doc);
    c.setPosition(table->cellAt(2, 1).lastPosition());
    edit->setTextCursor(c);
    edit->setFocus();
    QTest::keyClicks(edit, " $\\frac{a}{b}$");
    QTest::keyClick(edit, Qt::Key_Right);
    QApplication::processEvents();
    REQUIRE(countMath(doc) == 3);
    CHECK(even(2));
    CHECK(std::abs(baselines(2)[0] - before[0]) <= 1.0);
    for (int i = 0; i < 20 && countMath(doc) == 3; ++i) {
        QTest::keyClick(edit, Qt::Key_Z, Qt::ControlModifier);
        QApplication::processEvents();
    }
    CHECK(countMath(doc) == 2);
    for (int i = 0; i < 20 && countMath(doc) == 2; ++i) {
        QTest::keyClick(edit, Qt::Key_Y, Qt::ControlModifier);
        QApplication::processEvents();
    }
    CHECK(countMath(doc) == 3);

    // \\ in an inline formula is a space: the formula is one line, as tall as without it
    auto oneLine = renderMath("alpha", false, 16, Qt::black, 1);
    auto broken = renderMath("\\\\alpha", false, 16, Qt::black, 1);
    CHECK(broken.ok);
    CHECK(std::abs(broken.image.height() - oneLine.image.height()) <= 2);
    CHECK(renderMath("\\begin{matrix} a \\\\ b \\end{matrix}", false, 16, Qt::black, 1).image.height() >
          oneLine.image.height() + 8);  // in an environment it stays
}

TEST_CASE("notes: a formula on a later line of a cell is drawn below the line above it")
{
    app();
    Env env;
    auto red = [](const char* latex) {
        return std::string("<span style=\"color: #ff0000\"><span class=\"math\">$") + latex + "$</span></span>";
    };
    // after a <br>, or in a later paragraph
    std::vector<std::string> cells = {"gyp<br>" + red("\\begin{pmatrix}a\\\\b\\end{pmatrix}"),
                                      "gyp<br>" + red("\\displaystyle\\frac{a}{b}"), "gyp<br>" + red("x^2"),
                                      "<p>gyp</p><p>" + red("\\begin{pmatrix}a\\\\b\\end{pmatrix}") + "</p>"};
    std::string row;
    for (auto& cell : cells)
        row += "<td>" + cell + "</td>";
    auto note = env.library.createNote(env.lib, "<div data-schema-version=\"9\"><table><tr><th>A</th><th>B</th>"
                                                "<th>C</th><th>D</th></tr><tr>" + row + "</tr></table></div>");
    NoteEditor editor;
    editor.resize(900, 500);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    auto* doc = editor.findChild<NoteTextEdit*>()->document();
    QApplication::processEvents();
    QTextTable* table = nullptr;
    for (auto* f : doc->rootFrame()->childFrames())
        table = table ? table : qobject_cast<QTextTable*>(f);
    REQUIRE(table);
    REQUIRE(countMath(doc) == 4);
    QImage image(doc->size().toSize(), QImage::Format_ARGB32);
    image.fill(Qt::white);
    {
        QPainter p(&image);
        doc->drawContents(&p);
    }
    for (int c = 0; c < (int)cells.size(); ++c) {
        // the ink of the formula (red), and of "gyp" above it (dark): one below the other
        auto first = table->cellAt(1, c).firstCursorPosition().block();
        QRectF r = doc->documentLayout()->blockBoundingRect(first);
        qreal lineBottom = r.top() + first.layout()->lineAt(0).height();
        int formulaTop = image.height(), textBottom = -1;
        for (int y = 0; y < image.height(); ++y)
            for (int x = int(r.left()); x < int(r.right()) && x < image.width(); ++x) {
                QRgb px = image.pixel(x, y);
                if (qRed(px) > 160 && qGreen(px) < 140 && qBlue(px) < 140)
                    formulaTop = std::min(formulaTop, y);
                else if (qRed(px) < 140 && qGreen(px) < 140 && qBlue(px) < 140 && y <= lineBottom)
                    textBottom = std::max(textBottom, y);
            }
        CAPTURE(cells[c]);
        REQUIRE(formulaTop < image.height());
        REQUIRE(textBottom >= 0);
        CHECK(formulaTop > textBottom);
    }
}

TEST_CASE("notes: Markdown and web tables pasted in are tables, with a header row and lines")
{
    app();
    Env env;
    auto note = env.library.createNote(env.lib, "<p></p>");
    NoteEditor editor;
    editor.resize(700, 500);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    auto* edit = editor.findChild<NoteTextEdit*>();
    edit->setFocus();
    auto tables = [&] {
        std::vector<QTextTable*> out;
        for (auto* f : edit->document()->rootFrame()->childFrames())
            if (auto* t = qobject_cast<QTextTable*>(f))
                out.push_back(t);
        return out;
    };
    QApplication::clipboard()->setText("| x | y |\n|---|:-:|\n| 1 | **2** |\n");
    edit->paste();
    REQUIRE(tables().size() == 1);
    auto* t = tables()[0];
    CHECK(t->rows() == 2);
    CHECK(t->format().headerRowCount() == 1);
    CHECK(t->format().border() == 1);
    CHECK((t->cellAt(1, 1).firstCursorPosition().blockFormat().alignment() & Qt::AlignHCenter));
    edit->moveCursor(QTextCursor::End);
    auto* web = new QMimeData;
    web->setHtml("<table border=\"0\"><tr><th>Name</th><th>Year</th></tr><tr><td>Zotero</td><td>2006</td></tr></table>");
    QApplication::clipboard()->setMimeData(web);
    edit->paste();
    REQUIRE(tables().size() == 2);
    t = tables()[1];
    CHECK(t->format().headerRowCount() == 1);
    CHECK(t->format().border() == 1);
    editor.flush();
    auto html = jstr(*env.library.item(env.lib, jstr(note, "key")), "note");
    INFO(html);
    CHECK(html.find("<th align=\"left\">x</th><th align=\"center\">y</th>") != std::string::npos);
    CHECK(html.find("<td>1</td><td align=\"center\"><strong>2</strong></td>") != std::string::npos);
    CHECK(html.find("<th align=\"center\">Name</th>") != std::string::npos);
    CHECK(html.find("<td>Zotero</td>") != std::string::npos);
}

TEST_CASE("notes: tables keep what is in them and around them, edited, deleted, copied or saved")
{
    app();
    Env env;
    constexpr auto npos = std::string::npos;
    auto noteKey = [&](const char* html) { return qs(jstr(env.library.createNote(env.lib, html), "key")); };
    auto stored = [&](const QString& key) { return jstr(*env.library.item(env.lib, ss(key)), "note"); };
    auto firstTable = [](QTextDocument* doc) {
        QTextTable* t = nullptr;
        for (auto* f : doc->rootFrame()->childFrames())
            t = t ? t : qobject_cast<QTextTable*>(f);
        return t;
    };
    auto cellText = [](QTextTable* t, int r, int c) {
        auto cell = t->cellAt(r, c);
        QTextCursor cur = cell.firstCursorPosition();
        cur.setPosition(cell.lastCursorPosition().position(), QTextCursor::KeepAnchor);
        return cur.selectedText();
    };
    auto alignOf = [](QTextTable* t, int r, int c) {
        return t->cellAt(r, c).firstCursorPosition().blockFormat().alignment() & (Qt::AlignLeft | Qt::AlignRight | Qt::AlignHCenter);
    };
    struct Open {
        NoteEditor editor;
        NoteTextEdit* edit = nullptr;
        QTextDocument* doc = nullptr;
    };
    auto open = [&](const QString& key) {
        auto o = std::make_unique<Open>();
        o->editor.resize(700, 500);
        o->editor.show();
        o->editor.setNote(env.lib, key);
        o->edit = o->editor.findChild<NoteTextEdit*>();
        o->doc = o->edit->document();
        o->edit->setFocus();
        return o;
    };
    // opened, a letter typed at its end, saved
    auto typeAndSave = [&](const QString& key, const char* letter) {
        auto o = open(key);
        o->edit->moveCursor(QTextCursor::End);
        QTest::keyClicks(o->edit, letter);
        o->editor.flush();
        return stored(key);
    };

    SUBCASE("a header typed with a formula and a link keeps them")
    {
        auto key = noteKey("<p></p>");
        auto o = open(key);
        QTest::keyClicks(o->edit, "| n | $T(n)$ | [paper](https://arxiv.org/abs/1) |");
        QTest::keyClick(o->edit, Qt::Key_Return);
        QTest::keyClicks(o->edit, "|---|---|---|");
        QTest::keyClick(o->edit, Qt::Key_Return);
        auto* t = o->edit->textCursor().currentTable();
        REQUIRE(t);
        CHECK(t->columns() == 3);
        o->editor.flush();
        auto html = stored(key);
        INFO(html);
        CHECK(html.find("$T(n)$</span></th>") != npos);
        CHECK(html.find("href=\"https://arxiv.org/abs/1\"") != npos);
    }

    SUBCASE("a table in a header cell: the note's rest once, the header rows of both kept")
    {
        auto count = [](const std::string& html, const std::string& what) {
            size_t n = 0;
            for (auto at = html.find(what); at != npos; at = html.find(what, at + 1))
                ++n;
            return n;
        };
        // its first row a header too, or not
        for (auto [html, innerHeader] : std::vector<std::pair<const char*, int>>{
                 {"<table><tr><th>Head<table><tr><th>B</th></tr><tr><td>c</td></tr></table></th></tr>"
                  "<tr><td>body1</td></tr></table><p>after</p>",
                  1},
                 {"<table><tr><th>Head<table><tr><td>x</td></tr></table></th></tr>"
                  "<tr><td>body1</td></tr></table><p>after</p>",
                  0}}) {
            auto key = noteKey(html);
            for (auto* letter : {"x", "y"}) {  // opened, edited and saved twice
                auto saved = typeAndSave(key, letter);
                INFO(saved);
                CHECK(count(saved, "body1") == 1);
                CHECK(count(saved, "after") == 1);
                CHECK(count(saved, "<table>") == 2);
                CHECK(saved.find("<th align=\"center\">Head") != npos);
            }
            auto o = open(key);
            auto* outer = firstTable(o->doc);
            REQUIRE(outer);
            CHECK(outer->format().headerRowCount() == 1);
            QTextTable* inner = nullptr;
            auto cell = outer->cellAt(0, 0);
            for (auto it = cell.begin(); !it.atEnd(); ++it)
                inner = inner ? inner : qobject_cast<QTextTable*>(it.currentFrame());
            REQUIRE(inner);
            CHECK(inner->format().headerRowCount() == innerHeader);
        }
        // as it reaches the editor
        CHECK(tableHeadersForEditor("<table><tr><th>A<table><tr><th>B</th></tr><tr><td>c</td></tr></table></th></tr>"
                                    "<tr><td>d</td></tr></table>") ==
              "<table><thead><tr><th>A<table><thead><tr><th>B</th></tr></thead><tr><td>c</td></tr></table></th></tr>"
              "</thead><tr><td>d</td></tr></table>");
    }

    SUBCASE("Delete Table leaves the lines around it as they were")
    {
        for (auto [html, gone, kept] : std::vector<std::tuple<const char*, const char*, const char*>>{
                 {"<h2>Results</h2><table><tr><th>a</th></tr><tr><td>1</td></tr></table><p>after</p>", "<h2>after", "<p>after</p>"},
                 {"<ul><li>item</li></ul><table><tr><th>a</th></tr><tr><td>1</td></tr></table><p>after</p>", "after</li>", "<p>after</p>"},
                 {"<p>Intro</p><table><tr><th>a</th></tr><tr><td>1</td></tr></table><h2>Next</h2>", "<strong>Next", "<h2>Next</h2>"}}) {
            auto key = noteKey(html);
            auto o = open(key);
            auto* t = firstTable(o->doc);
            REQUIRE(t);
            QTextCursor in(o->doc);
            in.setPosition(t->cellAt(1, 0).firstPosition());
            o->edit->editTable(in, NoteTextEdit::TableEdit::DeleteTable);
            REQUIRE(!firstTable(o->doc));
            o->editor.flush();
            INFO(stored(key));
            CHECK(stored(key).find(gone) == npos);
            CHECK(stored(key).find(kept) != npos);
        }
    }

    SUBCASE("a table in a cell, saved again and again, gains no lines around it")
    {
        auto key = noteKey("<table><tr><td>text<table><tr><td>in</td></tr></table>tail</td></tr></table><p>end</p>");
        auto first = typeAndSave(key, "x"), second = typeAndSave(key, "y");
        INFO(first << "\n" << second);
        for (auto& html : {first, second})
            CHECK(html.find("text<table><tr><td>in</td></tr></table>tail") != npos);
    }

    SUBCASE("header cells of every header row stay header cells")
    {
        auto key = noteKey("<table><thead><tr><th>Model</th><th colspan=\"2\">Accuracy</th></tr><tr><th></th><th>top-1</th>"
                           "<th>top-5</th></tr></thead><tbody><tr><td>A</td><td>1</td><td>2</td></tr></tbody></table><p>end</p>");
        auto first = typeAndSave(key, "x"), second = typeAndSave(key, "y");
        for (auto& html : {first, second}) {
            INFO(html);
            CHECK(html.find("top-1</th>") != npos);
            CHECK(html.find("top-5</th>") != npos);
            CHECK(html.find("<td>A</td>") != npos);
        }
    }

    SUBCASE("lists, headings and formulas of their own in a cell are kept")
    {
        auto key = noteKey("<table><tr><th>h</th></tr><tr><td><ul><li>one</li><li>two</li></ul><h2>Sub</h2>"
                           "<pre class=\"math\">$$x^2$$</pre></td></tr></table><p>end</p>");
        auto html = typeAndSave(key, "x");
        INFO(html);
        CHECK(html.find("one<br>two") == npos);
        CHECK(html.find("<ul>") != npos);
        CHECK(html.find("<h2>Sub</h2>") != npos);
        CHECK(html.find("<pre class=\"math\">$$x^2$$</pre>") != npos);
    }

    SUBCASE("Insert Table puts a table on a line of its own, where it was asked for")
    {
        for (auto [html, place, around] : std::vector<std::tuple<const char*, int, std::pair<const char*, const char*>>>{
                 {"<p>Hello</p><p>World</p>", 5, {"<p>Hello</p><table>", "</table><p>World</p>"}},
                 {"<p>Hello</p><p>World</p>", 2, {"<p>Hello</p><table>", "</table><p>World</p>"}},
                 {"<p>Hello</p><p>World</p>", -1, {"<p>Hello</p><table>", "</table><p>World</p>"}},  // an empty line
                 {"<p>Hello</p><h2>World</h2>", 5, {"<p>Hello</p><table>", "</table><h2>World</h2>"}},
                 {"<p>Hello</p><ul><li>World</li></ul>", 5, {"<p>Hello</p><table>", "</table><ul><li>World</li></ul>"}},
                 {"<h2>Hello</h2><p>World</p>", 5, {"<h2>Hello</h2><table>", "</table><p>World</p>"}},
                 {"<p>Hello</p>", 5, {"<p>Hello</p><table>", "</table></div>"}}}) {
            auto key = noteKey(html);
            auto o = open(key);
            QTextCursor at(o->doc);
            at.setPosition(std::max(place, 5));
            if (place < 0) {  // Enter after "Hello": the table goes into the line made
                o->edit->setTextCursor(at);
                QTest::keyClick(o->edit, Qt::Key_Return);
                at = o->edit->textCursor();
                REQUIRE(at.block().length() == 1);
            }
            o->edit->insertTable(at, 2);
            auto* t = o->edit->textCursor().currentTable();
            REQUIRE(t);
            QTest::keyClicks(o->edit, "c");
            o->editor.flush();
            auto saved = stored(key);
            INFO(html << " at " << place << ": " << saved);
            CHECK(saved.find(around.first) != npos);
            CHECK(saved.find(around.second) != npos);
            // in a cell: no table in it
            o->edit->insertTable(o->edit->textCursor(), 2);
            CHECK(o->edit->textCursor().currentTable() == t);
            CHECK(t->childFrames().empty());
        }
    }

    SUBCASE("Tab and Shift+Tab go through every cell, beside a cell two rows high too")
    {
        auto o = open(noteKey("<table><tr><td>a</td><td rowspan=\"2\">span</td></tr><tr><td>b</td></tr>"
                              "<tr><td>c</td><td>d</td></tr></table><p>end</p>"));
        auto* t = firstTable(o->doc);
        REQUIRE(t);
        auto at = [&] {
            auto cell = t->cellAt(o->edit->textCursor());
            return std::pair(cell.row(), cell.column());
        };
        o->edit->setTextCursor(t->cellAt(0, 1).firstCursorPosition());
        QTest::keyClick(o->edit, Qt::Key_Tab);
        CHECK(at() == std::pair(1, 0));  // b
        QTest::keyClick(o->edit, Qt::Key_Tab);
        CHECK(at() == std::pair(2, 0));  // c
        QTest::keyClick(o->edit, Qt::Key_Backtab);
        CHECK(at() == std::pair(1, 0));  // b
        QTest::keyClick(o->edit, Qt::Key_Backtab);
        CHECK(at() == std::pair(0, 1));  // span
    }

    SUBCASE("Insert Column Right of a cell two columns wide: after it, the cell as it was")
    {
        auto o = open(noteKey("<table><tr><th colspan=\"2\" align=\"center\">Wide</th><th>c</th></tr>"
                              "<tr><td>1</td><td>2</td><td>3</td></tr></table><p>end</p>"));
        auto* t = firstTable(o->doc);
        REQUIRE(t);
        auto align = alignOf(t, 0, 0);
        QTextCursor in(o->doc);
        in.setPosition(t->cellAt(0, 0).firstPosition());
        o->edit->editTable(in, NoteTextEdit::TableEdit::ColumnRight);
        REQUIRE(t->columns() == 4);
        CHECK(t->cellAt(0, 0).columnSpan() == 2);
        CHECK(alignOf(t, 0, 0) == align);
        CHECK(cellText(t, 1, 1) == "2");
        CHECK(cellText(t, 1, 2) == "");
        CHECK(cellText(t, 1, 3) == "3");
    }

    SUBCASE("body rows copied are body rows where they are pasted")
    {
        auto o = open(noteKey("<table><tr><th>x</th><th>y</th></tr><tr><td>a</td><td>b</td></tr>"
                              "<tr><td>c</td><td>d</td></tr></table><p>end</p>"));
        auto* t = firstTable(o->doc);
        REQUIRE(t);
        QTextCursor cells(o->doc);
        cells.setPosition(t->cellAt(1, 0).firstPosition());
        cells.setPosition(t->cellAt(2, 1).firstPosition(), QTextCursor::KeepAnchor);
        REQUIRE(cells.hasComplexSelection());
        o->edit->setTextCursor(cells);
        o->edit->copy();
        NoteTextEdit other;
        other.resize(500, 300);
        other.show();
        other.paste();
        auto* pasted = firstTable(other.document());
        REQUIRE(pasted);
        CHECK(pasted->rows() == 2);
        CHECK(pasted->format().headerRowCount() == 0);
        CHECK(cellText(pasted, 0, 0) == "a");
        CHECK(pasted->cellAt(0, 0).firstCursorPosition().charFormat().fontWeight() != QFont::Bold);
    }

    SUBCASE("a row put next to the header row is aligned as the body rows")
    {
        auto key = noteKey("<table><tr><th>x</th><th>y</th></tr><tr><td>a</td><td>b</td></tr></table><p>end</p>");
        auto o = open(key);
        auto* t = firstTable(o->doc);
        REQUIRE(t);
        auto body = alignOf(t, 1, 0);
        REQUIRE(body != alignOf(t, 0, 0));  // the header row is centred
        QTextCursor inHeader(o->doc);
        inHeader.setPosition(t->cellAt(0, 0).firstPosition());
        o->edit->editTable(inHeader, NoteTextEdit::TableEdit::RowBelow);
        REQUIRE(t->rows() == 3);
        CHECK(alignOf(t, 1, 0) == body);
        QTextCursor inBody(o->doc);
        inBody.setPosition(t->cellAt(1, 0).firstPosition());
        o->edit->editTable(inBody, NoteTextEdit::TableEdit::RowAbove);
        REQUIRE(t->rows() == 4);
        CHECK(alignOf(t, 1, 0) == body);
        o->editor.flush();
        INFO(stored(key));
        CHECK(stored(key).find("<td align=\"center\">") == npos);
    }
}

TEST_CASE("notes: a hidden editor saves at once; a read-only note takes no shortcuts; Ctrl+Shift+M is a formula")
{
    app();
    Env env;
    auto stored = [&](const QString& key) { return jstr(*env.library.item(env.lib, ss(key)), "note"); };

    // typed in a note's tab, then another tab shown: saved then, before an editor of the same
    // note elsewhere can save what it had over it
    auto key = qs(jstr(env.library.createNote(env.lib, "<p>Start</p>"), "key"));
    {
        NoteEditor editor;
        editor.show();
        editor.setNote(env.lib, key);
        auto* text = editor.findChild<NoteTextEdit*>();
        text->setFocus();
        text->moveCursor(QTextCursor::End);
        QTest::keyClicks(text, " AAA");
        CHECK(stored(key).find("Start AAA") == std::string::npos);  // not yet: saved a moment later
        editor.hide();
        CHECK(stored(key).find("Start AAA") != std::string::npos);
    }

    // in a library one can't edit, keys change nothing
    {
        auto readOnly = qs(jstr(env.library.createNote(env.lib, "<p>Group note</p>"), "key"));
        auto before = stored(readOnly);
        env.library.setLibraryEditable(env.lib, false);
        NoteEditor editor;
        editor.show();
        editor.setNote(env.lib, readOnly);
        auto* text = editor.findChild<NoteTextEdit*>();
        text->setFocus();
        text->selectAll();
        for (auto k : {Qt::Key_B, Qt::Key_I, Qt::Key_U, Qt::Key_M})
            QTest::keyClick(text, k, Qt::ControlModifier);
        QTest::keyClick(text, Qt::Key_M, Qt::ControlModifier | Qt::ShiftModifier);
        CHECK(text->toPlainText() == "Group note");
        CHECK(text->document()->begin().begin().fragment().charFormat().fontWeight() != QFont::Bold);
        editor.flush();
        CHECK(stored(readOnly) == before);
        env.library.setLibraryEditable(env.lib, true);
    }

    // Ctrl+Shift+M starts a display formula, even where the window has it for something else
    // (File > Import...)
    {
        QWidget window;
        auto* text = new NoteTextEdit(&window);
        text->resize(400, 300);
        int imports = 0;
        auto* import = new QAction("Import", &window);
        import->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_M));
        window.addAction(import);
        QObject::connect(import, &QAction::triggered, [&] { ++imports; });
        window.resize(400, 300);
        window.show();
        window.activateWindow();
        REQUIRE(QTest::qWaitForWindowActive(&window));
        text->setFocus();
        QTest::keyClick(text, Qt::Key_M, Qt::ControlModifier | Qt::ShiftModifier);
        CHECK(imports == 0);
        CHECK(text->toPlainText().contains("$$"));
    }
}

namespace {

Json smithPaper(Env& env)
{
    return env.library.createItem(env.lib, Json{{"itemType", "journalArticle"},
                                                 {"title", "A Paper"},
                                                 {"date", "2020"},
                                                 {"creators", Json::array({Json{{"creatorType", "author"},
                                                                                {"firstName", "Ann"},
                                                                                {"lastName", "Smith"}}})}});
}

// Where the first character of `words` is drawn in a note.
QPoint wordsAt(NoteTextEdit* edit, const QString& words)
{
    auto found = edit->document()->find(words);
    REQUIRE(!found.isNull());
    QTextCursor c(edit->document());
    c.setPosition(found.selectionStart() + 1);
    return edit->cursorRect(c).center();
}

} // namespace

TEST_CASE("links: a click on a link in a note opens what it leads to: a note, a PDF at a page and place, an item")
{
    app();
    Env env;
    auto file = env.dir.path / "pages.pdf";
    writeManyPagesPdf(file, 6);
    auto paper = jstr(smithPaper(env), "key");
    auto pdf = jstr(env.library.importAttachment(env.lib, file, paper), "key");
    auto other = jstr(env.library.createNote(env.lib, "<p>Other note</p>"), "key");
    auto toPage = referenceTo(env.library, env.lib, pdf, 4, {}, std::array<double, 4>{72, 150, 300, 200});
    auto toNote = referenceTo(env.library, env.lib, other);
    auto toItem = referenceTo(env.library, env.lib, paper);
    CHECK(toPage.text == "(Smith, 2020, p. 4)");
    auto note = jstr(env.library.createNote(env.lib, "<div data-schema-version=\"9\"><p>See " + referenceHtml(toPage, "a quote") +
                                                         ", then " + referenceHtml(toNote) + ", then " +
                                                         referenceHtml(toItem) + ".</p></div>"),
                     "key");

    MainWindow window;
    window.resize(1400, 900);
    window.show();
    QApplication::processEvents();
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    auto openFirst = [&] {
        window.openNote(env.lib, qs(note));
        QApplication::processEvents();
        auto* edit = tabs->currentWidget()->findChild<NoteTextEdit*>();
        REQUIRE(edit);
        return edit;
    };
    auto click = [&](NoteTextEdit* edit, QPoint at) {
        QTest::mouseClick(edit->viewport(), Qt::LeftButton, {}, at);
        QTest::qWait(50);  // (opened once the click is done)
    };
    auto* edit = openFirst();
    // over one: a hand, and what it opens
    QTest::mouseMove(edit->viewport(), wordsAt(edit, "Other note"));
    CHECK(edit->viewport()->cursor().shape() == Qt::PointingHandCursor);
    CHECK(edit->viewport()->toolTip() == "Click to open “Other note”");
    QTest::mouseMove(edit->viewport(), wordsAt(edit, "See"));
    CHECK(edit->viewport()->cursor().shape() == Qt::IBeamCursor);
    // a selection dragged over one opens nothing
    auto noteTab = tabs->currentIndex();
    drag(edit->viewport(), wordsAt(edit, "then"), wordsAt(edit, "Other note"));
    QTest::qWait(50);
    CHECK(tabs->currentIndex() == noteTab);

    // the note, in its tab
    click(edit, wordsAt(edit, "Other note"));
    auto* opened = qobject_cast<NoteTab*>(tabs->currentWidget());
    REQUIRE(opened);
    CHECK(opened->noteKey() == qs(other));

    // the PDF, at the page and the place on it (once the tab is back where it was left)
    edit = openFirst();
    click(edit, wordsAt(edit, "(Smith, 2020, p. 4)"));
    auto* reader = qobject_cast<ReaderTab*>(tabs->currentWidget());
    REQUIRE(reader);
    CHECK(reader->attachmentKey() == qs(pdf));
    QTest::qWait(100);
    CHECK(reader->view()->currentPage() == 3);
    auto place = reader->view()->pageToViewport(3, {72, 150});
    CHECK(place.y() > 0);
    CHECK(place.y() < reader->view()->viewport()->height() / 2);
    // again, from page 1: there again
    reader->view()->goToPage(0);
    edit = openFirst();
    click(edit, wordsAt(edit, "(Smith, 2020, p. 4)"));
    CHECK(reader->view()->currentPage() == 3);

    // the item, in the library
    edit = openFirst();
    click(edit, wordsAt(edit, "(Smith, 2020)."));
    CHECK(tabs->currentIndex() == 0);
    CHECK(window.findChild<LibraryView*>()->selectedKeys() == QStringList{qs(paper)});

    // one that leads nowhere here: says so
    QString said;
    QTimer::singleShot(100, [&] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            said = box->text();
            box->accept();
        }
    });
    window.openLink(QUrl("ournotes://item/elsewhere/ZZZZZZZZ"));
    CHECK(said.startsWith("What this link leads to is not in your libraries"));
}

TEST_CASE("links: references made in the reader, pasted into a note, added to one; a link pasted alone")
{
    app();
    Env env;
    auto file = env.dir.path / "sample.pdf";
    writeSamplePdf(file);
    auto paper = jstr(smithPaper(env), "key");
    auto pdf = jstr(env.library.importAttachment(env.lib, file, paper), "key");
    auto uid = env.library.library(env.lib)->uid;
    MainWindow window;
    window.resize(1400, 900);
    window.show();
    QApplication::processEvents();
    window.openAttachment(env.lib, qs(pdf));
    QTest::qWait(100);
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    auto* reader = qobject_cast<ReaderTab*>(tabs->currentWidget());
    REQUIRE(reader);
    auto* view = reader->view();
    QTest::mouseDClick(view->viewport(), Qt::LeftButton, {}, charCenter(*view, 8).toPoint());
    REQUIRE(view->selectedText() == "World");

    // Copy Reference: the words in quotes, then where they are from, a link to their place
    QToolButton* copyReference = nullptr;
    QToolButton* addToNote = nullptr;
    for (auto* b : view->findChildren<QToolButton*>()) {
        if (b->toolTip().startsWith("Copy Reference"))
            copyReference = b;
        if (b->toolTip() == "Add to Note")
            addToNote = b;
    }
    REQUIRE(copyReference);
    REQUIRE(addToNote);
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        window.grab().save(dir + "/reader-copy-reference.png");
    copyReference->click();
    auto* copied = QApplication::clipboard()->mimeData();
    CHECK(copied->text() == "“World” (Smith, 2020, p. 1)");
    auto html = copied->html();
    static const QRegularExpression href("href=\"([^\"]+)\"");
    auto url = href.match(html).captured(1).replace("&amp;", "&");
    auto link = parseItemLink(ss(url));
    REQUIRE(link);
    CHECK(link->library == uid);
    CHECK(link->key == pdf);
    CHECK(link->page == 1);
    REQUIRE(link->rect);
    auto& box = view->document()->text(0).chars[8].box;  // (around the word)
    CHECK((*link->rect)[0] <= box.x0 + 0.1);
    CHECK((*link->rect)[3] >= box.y1 - 0.1);
    CHECK(html.contains("(Smith, 2020, p. 1)</a>"));

    // pasted into the note beside the PDF: the same, linked
    auto* noteEditor = reader->findChild<NoteEditor*>();
    REQUIRE(noteEditor);
    QTest::mouseDClick(view->viewport(), Qt::LeftButton, {}, charCenter(*view, 8).toPoint());
    auto* contextTabs = reader->findChild<QTabWidget*>("readerContextTabs");
    REQUIRE(contextTabs);
    contextTabs->setCurrentIndex(0);  // (Info in front)
    addToNote->click();  // (a note made for it, under the paper)
    QApplication::processEvents();
    CHECK(contextTabs->currentIndex() == 1);  // (the note it went into in sight)
    auto* edit = noteEditor->findChild<NoteTextEdit*>();
    REQUIRE(edit);
    auto anchors = [&] {
        QStringList out;
        for (auto block = edit->document()->begin(); block.isValid(); block = block.next())
            for (auto it = block.begin(); !it.atEnd(); ++it)
                if (auto f = it.fragment().charFormat(); f.isAnchor())
                    out << it.fragment().text() + " -> " + f.anchorHref();
        return out;
    };
    CHECK(edit->toPlainText().contains("“World” (Smith, 2020, p. 1)"));
    CHECK(anchors() == QStringList{"(Smith, 2020, p. 1) -> " + url});
    edit->moveCursor(QTextCursor::End);
    edit->paste();  // (Copy Reference's)
    QTest::keyClicks(edit, " and");  // (not more of the link)
    CHECK(anchors().size() == 2);
    CHECK(anchors().back() == "(Smith, 2020, p. 1) -> " + url);
    CHECK(edit->toPlainText().endsWith("(Smith, 2020, p. 1) and"));

    // a link alone (as ournotes-cli link prints it): its words, linked; what is typed next is not
    auto bare = referenceTo(env.library, env.lib, pdf, 1);
    QApplication::clipboard()->setText(qs(bare.url));
    edit->insertPlainText(" ");
    edit->paste();
    QTest::keyClicks(edit, " ok");
    CHECK(anchors().back() == "(Smith, 2020, p. 1) -> " + qs(bare.url));
    CHECK(edit->toPlainText().endsWith("(Smith, 2020, p. 1) ok"));
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        window.grab().save(dir + "/note-references.png");
    // saved as links
    noteEditor->flush();
    auto saved = env.library.children(env.lib, paper, "note");
    REQUIRE(saved.size() == 1);
    CHECK(jstr(saved[0], "note").find("<a href=\"" + bare.url + "\">(Smith, 2020, p. 1)</a> ok") != std::string::npos);
}

TEST_CASE("main window: File > New Note from a note's tab shows the new note in the library")
{
    app();
    Env env;
    auto note = qs(jstr(env.library.createNote(env.lib, "<p>Reading list</p>"), "key"));
    MainWindow window;
    window.resize(1400, 900);
    window.show();
    QApplication::processEvents();
    window.openNote(env.lib, note);
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    REQUIRE(tabs->currentIndex() == 1);
    QAction* newNote = nullptr;
    for (auto* a : window.findChildren<QAction*>())
        if (a->text() == "New Note" && a->shortcut() == QKeySequence("Ctrl+Shift+O"))
            newNote = a;
    REQUIRE(newNote);
    newNote->trigger();
    QApplication::processEvents();
    CHECK(tabs->currentIndex() == 0);
}

TEST_CASE("notes: wide images are scaled to fit without horizontal scrolling")
{
    app();
    NoteTextEdit edit;
    edit.resize(320, 400);
    edit.show();
    QImage big(1000, 400, QImage::Format_RGB32);
    big.fill(Qt::darkCyan);
    edit.document()->addResource(QTextDocument::ImageResource, QUrl("test:big"), big);
    edit.setHtml("<p>Figure:</p><p><img src=\"test:big\" width=\"1000\" height=\"400\"></p>");
    QApplication::processEvents();
    CHECK(edit.horizontalScrollBar()->maximum() == 0);
    CHECK(edit.document()->documentLayout()->documentSize().width() <= edit.viewport()->width() + 1);
    auto snapshots = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR");
    if (!snapshots.isEmpty())
        edit.grab().save(snapshots + "/note-image-fit.png");
}

namespace {

QImage filled(int width, int height, const QColor& color)
{
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(color);
    return image;
}

// A note editor (no note behind it) that keeps the pictures put in it as "test:N" resources.
struct PictureNote {
    NoteTextEdit edit;
    int stored = 0;
    explicit PictureNote(QSize size = {700, 600}, const QString& html = "<p>Text</p>")
    {
        edit.storeImage = [this](const QImage&) { return QString("test:%1").arg(++stored); };
        edit.resize(size);
        edit.setHtml(html);
        edit.show();
        edit.activateWindow();
        REQUIRE(QTest::qWaitForWindowActive(&edit));
        edit.setFocus();
        QApplication::processEvents();
    }
    QTextDocument* doc() { return edit.document(); }
    QToolButton* button(const char* name) { return edit.findChild<QToolButton*>(name); }
    QFrame* bar() { return edit.findChild<QFrame*>("pictureBar"); }
    // the note's lines, a picture as "#"
    QStringList lines()
    {
        QStringList out;
        for (auto block = doc()->begin(); block.isValid(); block = block.next())
            out << block.text().replace(QChar::ObjectReplacementCharacter, '#');
        return out;
    }
    // where its pictures are, in order
    std::vector<int> pictures()
    {
        std::vector<int> out;
        for (auto block = doc()->begin(); block.isValid(); block = block.next())
            for (auto it = block.begin(); !it.atEnd(); ++it)
                if (isPicture(it.fragment().charFormat()))
                    for (int i = 0; i < it.fragment().length(); ++i)
                        out.push_back(it.fragment().position() + i);
        return out;
    }
    QTextImageFormat format(int pos)
    {
        QTextCursor c(doc());
        c.setPosition(pos);
        c.setPosition(pos + 1, QTextCursor::KeepAnchor);
        return c.charFormat().toImageFormat();
    }
    QSizeF storedSize(int pos) { return {format(pos).width(), format(pos).height()}; }
    QRectF shown(int pos) { return edit.pictureRect(pos); }
    void caretAt(int pos)
    {
        QTextCursor c(doc());
        c.setPosition(pos);
        edit.setTextCursor(c);
        QApplication::processEvents();
    }
    void key(Qt::Key key, Qt::KeyboardModifiers mods = {})
    {
        QTest::keyClick(&edit, key, mods);
        QApplication::processEvents();
    }
    void type(const QString& text)
    {
        QTest::keyClicks(&edit, text);
        QApplication::processEvents();
    }
    void click(const char* name)
    {
        button(name)->click();
        QApplication::processEvents();
    }
};

bool similar(const QColor& a, const QColor& b, int tolerance = 60)
{
    return std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue()) < tolerance;
}

// Whether the text cursor is drawn, at 100% or at 150% (Qt then draws one 0 wide a pixel
// wide): where it is, the note looks other than with the focus elsewhere (no cursor drawn).
bool caretDrawn(NoteTextEdit& edit)
{
    auto area = edit.cursorRect().adjusted(-3, -1, 3, 1);
    auto draw = [&](qreal scale) {
        QImage shot(edit.viewport()->size() * scale, QImage::Format_RGB32);
        shot.setDevicePixelRatio(scale);
        edit.viewport()->render(&shot);
        return shot.copy(QRect(area.topLeft() * scale, area.size() * scale));
    };
    QImage focused[] = {draw(1), draw(1.5)};
    edit.clearFocus();
    QApplication::processEvents();
    bool drawn = draw(1) != focused[0] || draw(1.5) != focused[1];
    edit.setFocus();
    QApplication::processEvents();
    return drawn;
}

const QColor kCaptionGray(0x88, 0x88, 0x88);

} // namespace

TEST_CASE("notes: a picture pasted is small, on a line of its own; a click picks it, with buttons and no text cursor")
{
    app();
    PictureNote note({600, 500}, "<p>Above and below</p>");
    auto& edit = note.edit;
    note.caretAt(5);  // "Above| and below"
    auto* mime = new QMimeData;
    mime->setImageData(filled(1200, 800, Qt::darkCyan));
    QApplication::clipboard()->setMimeData(mime);
    edit.paste();
    QApplication::processEvents();
    // the line split around it
    CHECK(note.lines() == QStringList{"Above", "#", " and below"});
    auto pictures = note.pictures();
    REQUIRE(pictures.size() == 1);
    int at = pictures[0];
    // small: within 360 x 240
    CHECK(note.shown(at).size() == QSizeF(360, 240));
    // picked: no text cursor, the buttons by it (neither over it nor out of sight)
    CHECK(edit.pickedPicture() == at);
    CHECK(edit.caretHidden());
    auto* bar = note.bar();
    REQUIRE(bar);
    CHECK(bar->isVisible());
    CHECK(edit.viewport()->rect().contains(bar->geometry()));
    CHECK(!bar->geometry().intersects(note.shown(at).toRect()));
    for (auto* name : {"pictureSmall", "pictureMedium", "pictureLarge", "pictureFit", "pictureOriginal", "pictureCaption",
                       "pictureLeft", "pictureCenter", "pictureRight", "pictureOpen", "pictureDelete"})
        CHECK_MESSAGE(note.button(name)->isVisible(), name);
    CHECK(!note.button("pictureJoin")->isVisible());     // no pictures above it to join
    CHECK(!note.button("pictureOwnLine")->isVisible());  // on its own line already
    // an outline around it
    auto r = note.shown(at);
    auto shot = edit.viewport()->grab().toImage();
    auto accent = edit.palette().color(QPalette::Highlight);
    CHECK(similar(shot.pixelColor(int(std::floor(r.left())) - 1, int(r.center().y())), accent));
    CHECK(similar(shot.pixelColor(int(r.center().x()), int(std::ceil(r.bottom()))), accent));
    CHECK(similar(shot.pixelColor(int(r.center().x()), int(r.center().y())), Qt::darkCyan));
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        edit.grab().save(dir + "/note-picture-picked.png");

    // a click in the text: the text cursor back, the buttons gone
    QTextCursor text(note.doc());
    text.setPosition(2);
    QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, edit.cursorRect(text).center());
    QApplication::processEvents();
    CHECK(edit.pickedPicture() == -1);
    CHECK(!edit.caretHidden());
    CHECK(!bar->isVisible());
    // a click on it picks it
    QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, r.center().toPoint());
    QApplication::processEvents();
    CHECK(edit.pickedPicture() == at);
    CHECK(edit.caretHidden());
    CHECK(bar->isVisible());
    // the cursor going into its line: beside it, not drawn (as high as the picture, it looked
    // odd), the picture not picked
    note.caretAt(2);
    CHECK(edit.pickedPicture() == -1);
    note.key(Qt::Key_Down);
    CHECK(edit.pickedPicture() == -1);
    CHECK(edit.textCursor().position() == at);
    CHECK(edit.caretHidden());
    CHECK(!bar->isVisible());
    CHECK(!caretDrawn(edit));

    // a small one is not made larger
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(100, 50, Qt::red)});
    QApplication::processEvents();
    CHECK(note.lines() == QStringList{"Above", "#", " and below", "#"});
    pictures = note.pictures();
    REQUIRE(pictures.size() == 2);
    CHECK(note.shown(pictures[1]).size() == QSizeF(100, 50));
    CHECK(edit.pickedPicture() == pictures[1]);
    // saved without sizes of their own: small wherever the note is opened
    auto html = documentToNoteHtml(note.doc());
    CHECK(html.contains("<p><img src=\"test:1\"></p>"));
    CHECK(html.contains("<p><img src=\"test:2\"></p>"));
}

TEST_CASE("notes: a picture's buttons make it small, medium, large, as wide as the note, or as large as it is")
{
    app();
    PictureNote note;
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(1200, 800, Qt::darkCyan)});
    QApplication::processEvents();
    int at = note.pictures().at(0);
    REQUIRE(edit.pickedPicture() == at);
    int width = edit.viewport()->width();
    REQUIRE(width < 720);

    note.click("pictureMedium");
    CHECK(note.shown(at).size() == QSizeF(540, 360));
    CHECK(note.storedSize(at) == QSizeF(540, 360));
    CHECK(edit.pickedPicture() == at);  // still picked
    note.click("pictureSmall");
    CHECK(note.shown(at).size() == QSizeF(360, 240));
    // larger than the note is wide: as wide as the note, and large where it is wider
    note.click("pictureLarge");
    CHECK(note.storedSize(at) == QSizeF(720, 480));
    auto large = note.shown(at);
    CHECK(large.right() <= width);
    CHECK(large.width() > width - 30);
    CHECK(large.width() / large.height() == doctest::Approx(1.5).epsilon(0.01));
    note.click("pictureFit");
    auto fit = note.shown(at);
    CHECK(std::abs(fit.width() - large.width()) <= 2);
    CHECK(std::abs(note.storedSize(at).width() - fit.width()) <= 1);
    note.click("pictureOriginal");
    CHECK(note.storedSize(at) == QSizeF(1200, 800));
    CHECK(std::abs(note.shown(at).width() - fit.width()) <= 2);
    edit.resize(1400, 1000);
    QApplication::processEvents();
    // (as large as it is, where the lines are as long: they are no longer than can be read)
    CHECK(note.shown(at).width() == doctest::Approx(std::min(1200.0, edit.viewport()->width() - 2 * edit.document()->documentMargin())).epsilon(0.02));
    CHECK(note.shown(at).width() / note.shown(at).height() == doctest::Approx(1.5).epsilon(0.01));
    // each a step to undo
    edit.undo();
    CHECK(std::abs(note.storedSize(at).width() - fit.width()) <= 1);
    edit.undo();
    CHECK(note.storedSize(at) == QSizeF(720, 480));
}

TEST_CASE("notes: pictures on one line are a row, all as high; one resized resizes the row, never wider than the note")
{
    app();
    PictureNote note;
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(1200, 800, Qt::red), filled(400, 800, Qt::blue)});
    QApplication::processEvents();
    CHECK(note.lines() == QStringList{"Text", "##"});
    auto pictures = note.pictures();
    REQUIRE(pictures.size() == 2);
    CHECK(edit.pickedPicture() == pictures[1]);  // the last one
    // as high as the first is shown alone (small: 240), a little apart
    auto a = note.shown(pictures[0]), b = note.shown(pictures[1]);
    CHECK(a.size() == QSizeF(360, 240));
    CHECK(b.size() == QSizeF(120, 240));
    CHECK(a.top() == b.top());
    CHECK(b.left() - a.right() == doctest::Approx(2 * kPictureGap));
    CHECK(!note.button("pictureOriginal")->isVisible());  // (a row is as high as one of them)
    CHECK(note.button("pictureOwnLine")->isVisible());

    // Medium: the row 360 high, wider than the note: made smaller as a whole, on one line
    note.click("pictureMedium");
    a = note.shown(pictures[0]), b = note.shown(pictures[1]);
    CHECK(a.height() == doctest::Approx(b.height()));
    CHECK(a.height() < 360);
    CHECK(a.top() == doctest::Approx(b.top()));
    CHECK(b.right() <= edit.viewport()->width());
    CHECK(b.right() > edit.viewport()->width() - 30);
    CHECK(a.width() / a.height() == doctest::Approx(1.5).epsilon(0.02));
    CHECK(b.width() / b.height() == doctest::Approx(0.5).epsilon(0.02));
    CHECK(documentToNoteHtml(note.doc())
              .contains("<p><img src=\"test:1\" width=\"540\" height=\"360\"><img src=\"test:2\" width=\"180\" height=\"360\"></p>"));
    // a narrow note: still one line
    edit.resize(360, 600);
    QApplication::processEvents();
    a = note.shown(pictures[0]), b = note.shown(pictures[1]);
    CHECK(a.top() == doctest::Approx(b.top()));
    CHECK(a.height() == doctest::Approx(b.height()));
    CHECK(b.right() <= edit.viewport()->width());

    // a corner dragged: the row as high as that, while it is dragged too
    edit.resize(900, 700);
    QApplication::processEvents();
    edit.pickPicture(pictures[1]);
    QApplication::processEvents();
    b = note.shown(pictures[1]);
    REQUIRE(b.height() == doctest::Approx(360));
    auto corner = b.bottomRight().toPoint();
    QTest::mousePress(edit.viewport(), Qt::LeftButton, {}, corner);
    QTest::mouseMove(edit.viewport(), corner - QPoint(0, 50));
    QApplication::processEvents();
    CHECK(!note.bar()->isVisible());  // (out of the way)
    CHECK(note.shown(pictures[0]).height() == doctest::Approx(310));
    QTest::mouseMove(edit.viewport(), corner - QPoint(0, 100));
    QTest::mouseRelease(edit.viewport(), Qt::LeftButton, {}, corner - QPoint(0, 100));
    QApplication::processEvents();
    CHECK(note.shown(pictures[0]).height() == doctest::Approx(260));
    CHECK(note.shown(pictures[1]).height() == doctest::Approx(260));
    CHECK(note.storedSize(pictures[0]) == QSizeF(390, 260));
    CHECK(note.storedSize(pictures[1]) == QSizeF(130, 260));
    CHECK(edit.pickedPicture() == pictures[1]);
    CHECK(note.bar()->isVisible());
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        edit.grab().save(dir + "/note-picture-row.png");
    // dragged far: as wide as the note, no wider
    corner = note.shown(pictures[1]).bottomRight().toPoint();
    QTest::mousePress(edit.viewport(), Qt::LeftButton, {}, corner);
    QTest::mouseMove(edit.viewport(), corner + QPoint(0, 2000));
    QTest::mouseRelease(edit.viewport(), Qt::LeftButton, {}, corner + QPoint(0, 2000));
    QApplication::processEvents();
    a = note.shown(pictures[0]), b = note.shown(pictures[1]);
    CHECK(a.top() == doctest::Approx(b.top()));
    CHECK(b.right() <= edit.viewport()->width());
    CHECK(b.right() > edit.viewport()->width() - 30);
    // one step to undo
    edit.undo();
    CHECK(note.shown(pictures[0]).height() == doctest::Approx(260));
    CHECK(note.shown(pictures[1]).height() == doctest::Approx(260));
}

TEST_CASE("notes: As wide as the note, clicked again and again: the same row each time")
{
    app();
    // (pictures whose sizes, rounded to whole pixels, are not quite as wide for their height:
    // the row was made by those, a little wider or narrower each time)
    for (int width = 900; width <= 960; width += 3) {
        CAPTURE(width);
        PictureNote note({width, 600});
        auto& edit = note.edit;
        edit.moveCursor(QTextCursor::End);
        edit.insertPictures({filled(1346, 972, Qt::red), filled(1346, 972, Qt::blue), filled(1346, 972, Qt::green),
                             filled(1346, 972, Qt::cyan)});
        QApplication::processEvents();
        auto pictures = note.pictures();
        REQUIRE(pictures.size() == 4);
        edit.pickPicture(pictures[1]);
        note.click("pictureFit");
        auto size = note.storedSize(pictures[1]);
        auto right = note.shown(pictures[3]).right();
        CHECK(right <= edit.viewport()->width());
        CHECK(right > edit.viewport()->width() - 30);
        for (int i = 0; i < 4; ++i) {
            note.click("pictureFit");
            CHECK(edit.pickedPicture() == pictures[1]);
            CHECK(note.storedSize(pictures[1]) == size);
            CHECK(note.shown(pictures[3]).right() == right);
        }
    }
}

TEST_CASE("notes: a picture joins the row above it, goes on a line of its own, is moved and deleted")
{
    app();
    PictureNote note({800, 700});
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red)});
    note.key(Qt::Key_Return);  // (a line under it)
    edit.insertPictures({filled(200, 200, Qt::green)});
    QApplication::processEvents();
    CHECK(note.lines() == QStringList{"Text", "#", "#"});
    auto pictures = note.pictures();
    CHECK(edit.pickedPicture() == pictures[1]);
    CHECK(note.button("pictureJoin")->isVisible());
    CHECK(!note.button("pictureOwnLine")->isVisible());

    note.click("pictureJoin");
    CHECK(note.lines() == QStringList{"Text", "##"});
    pictures = note.pictures();
    CHECK(edit.pickedPicture() == pictures[1]);
    CHECK(note.format(pictures[1]).name() == "test:2");
    CHECK(note.shown(pictures[0]).size() == QSizeF(300, 200));
    CHECK(note.shown(pictures[1]).size() == QSizeF(200, 200));
    CHECK(!note.button("pictureJoin")->isVisible());
    CHECK(note.button("pictureOwnLine")->isVisible());

    // on its own line again, under the row, as large as it was in it
    note.click("pictureOwnLine");
    CHECK(note.lines() == QStringList{"Text", "#", "#"});
    pictures = note.pictures();
    CHECK(edit.pickedPicture() == pictures[1]);
    CHECK(note.storedSize(pictures[1]) == QSizeF(200, 200));

    // dragged before the other: a row, it first
    CHECK(edit.movePicture(pictures[1], pictures[0]));
    CHECK(note.lines() == QStringList{"Text", "##"});
    pictures = note.pictures();
    CHECK(note.format(pictures[0]).name() == "test:2");
    CHECK(edit.pickedPicture() == pictures[0]);
    // dragged into text: on a line of its own there
    CHECK(edit.movePicture(pictures[1], 2));
    CHECK(note.lines() == QStringList{"Te", "#", "xt", "#"});
    pictures = note.pictures();
    CHECK(note.format(pictures[0]).name() == "test:1");
    CHECK(edit.pickedPicture() == pictures[0]);
    // dropped where it is: nothing
    CHECK(!edit.movePicture(pictures[0], pictures[0] + 1));
    CHECK(note.lines() == QStringList{"Te", "#", "xt", "#"});

    // deleted: its line too
    note.key(Qt::Key_Delete);
    CHECK(note.lines() == QStringList{"Te", "xt", "#"});
    CHECK(edit.pickedPicture() == -1);
    CHECK(edit.textCursor().block().text() == "xt");
    CHECK(!edit.caretHidden());
    edit.undo();
    CHECK(note.lines() == QStringList{"Te", "#", "xt", "#"});
    // the button, the last one
    edit.pickPicture(note.pictures().at(1));
    note.click("pictureDelete");
    CHECK(note.lines() == QStringList{"Te", "#", "xt"});
    CHECK(edit.pickedPicture() == -1);
}

TEST_CASE("notes: keys with a picture picked: arrows put the cursor beside it, Enter and typing go under it")
{
    app();
    PictureNote note({800, 600}, "<p>Before</p><p>After</p>");
    auto& edit = note.edit;
    note.caretAt(6);  // "Before|"
    edit.insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::blue)});
    QApplication::processEvents();
    CHECK(note.lines() == QStringList{"Before", "##", "After"});
    auto pictures = note.pictures();
    CHECK(edit.pickedPicture() == pictures[1]);
    // Left: the cursor before it, no longer picked; on from there as in text
    note.key(Qt::Key_Left);
    CHECK(edit.pickedPicture() == -1);
    CHECK(edit.textCursor().position() == pictures[1]);
    CHECK(edit.caretHidden());  // (in their line)
    note.key(Qt::Key_Left);
    CHECK(edit.textCursor().position() == pictures[0]);
    note.key(Qt::Key_Left);  // out of the row: the end of the line above
    CHECK(edit.textCursor().position() == 6);
    CHECK(!edit.caretHidden());
    note.key(Qt::Key_Right);
    CHECK(edit.textCursor().position() == pictures[0]);
    CHECK(edit.pickedPicture() == -1);
    // Right: the cursor after it; End: at the end of their line; Esc: after it
    edit.pickPicture(pictures[0]);
    note.key(Qt::Key_Right);
    CHECK(edit.pickedPicture() == -1);
    CHECK(edit.textCursor().position() == pictures[1]);
    edit.pickPicture(pictures[0]);
    note.key(Qt::Key_End);
    CHECK(edit.pickedPicture() == -1);
    CHECK(edit.textCursor().position() == pictures[1] + 1);
    edit.pickPicture(pictures[0]);
    note.key(Qt::Key_Escape);
    CHECK(edit.pickedPicture() == -1);
    CHECK(edit.textCursor().position() == pictures[0] + 1);
    note.caretAt(pictures[1] + 1);
    note.key(Qt::Key_Right);
    CHECK(edit.textCursor().block().text() == "After");
    note.key(Qt::Key_Up);
    CHECK(edit.textCursor().block() == note.doc()->findBlock(pictures[0]));
    CHECK(edit.pickedPicture() == -1);
    note.key(Qt::Key_Tab);  // (nothing among them)
    CHECK(note.lines() == QStringList{"Before", "##", "After"});

    // Enter: a new line under the row
    edit.pickPicture(pictures[1]);
    note.key(Qt::Key_Return);
    CHECK(note.lines() == QStringList{"Before", "##", "", "After"});
    CHECK(edit.pickedPicture() == -1);
    note.type("x");
    CHECK(note.lines() == QStringList{"Before", "##", "x", "After"});
    // Backspace at the start of a line under pictures picks the last of them (the line is
    // not joined to them)
    note.key(Qt::Key_Home);
    note.key(Qt::Key_Backspace);
    CHECK(note.lines() == QStringList{"Before", "##", "x", "After"});
    CHECK(edit.pickedPicture() == pictures[1]);
    // typed with one picked: on a new line under them
    note.type("y");
    CHECK(note.lines() == QStringList{"Before", "##", "y", "x", "After"});
    // an empty line under them, Backspace: gone, the picture picked
    edit.pickPicture(pictures[1]);
    note.key(Qt::Key_Return);
    CHECK(note.lines() == QStringList{"Before", "##", "", "y", "x", "After"});
    note.key(Qt::Key_Backspace);
    CHECK(note.lines() == QStringList{"Before", "##", "y", "x", "After"});
    CHECK(edit.pickedPicture() == pictures[1]);
    // Delete at the end of the line above them picks the first
    note.caretAt(6);
    note.key(Qt::Key_Delete);
    CHECK(note.lines() == QStringList{"Before", "##", "y", "x", "After"});
    CHECK(edit.pickedPicture() == pictures[0]);

    // copied, cut, and pasted beside the one picked, in its line
    note.key(Qt::Key_C, Qt::ControlModifier);
    auto* copied = QApplication::clipboard()->mimeData();
    REQUIRE(copied->hasImage());
    CHECK(qvariant_cast<QImage>(copied->imageData()).size() == QSize(300, 200));
    CHECK(edit.pickedPicture() == pictures[0]);
    note.key(Qt::Key_X, Qt::ControlModifier);
    CHECK(note.lines() == QStringList{"Before", "#", "y", "x", "After"});
    pictures = note.pictures();
    CHECK(edit.pickedPicture() == pictures[0]);  // the one left
    note.key(Qt::Key_V, Qt::ControlModifier);
    CHECK(note.lines() == QStringList{"Before", "##", "y", "x", "After"});
    pictures = note.pictures();
    CHECK(note.format(pictures[1]).name() == "test:1");  // (after it)
    CHECK(edit.pickedPicture() == pictures[1]);
    // pasted into text: on a line of its own there
    note.caretAt(note.doc()->lastBlock().position() + 2);  // "Af|ter"
    note.key(Qt::Key_V, Qt::ControlModifier);
    CHECK(note.lines() == QStringList{"Before", "##", "y", "x", "Af", "#", "ter"});
    // Backspace deletes it, and its line; the cursor where it was, after "Af"
    note.key(Qt::Key_Backspace);
    CHECK(note.lines() == QStringList{"Before", "##", "y", "x", "Af", "ter"});
    CHECK(edit.textCursor().block().text() == "Af");
    CHECK(edit.textCursor().atBlockEnd());
    // Shift and an arrow with one picked: a selection, as in text
    pictures = note.pictures();
    edit.pickPicture(pictures[0]);
    note.key(Qt::Key_Right, Qt::ShiftModifier);
    CHECK(edit.textCursor().selectionStart() == pictures[0]);
    CHECK(edit.textCursor().selectionEnd() == pictures[0] + 1);
    CHECK(edit.pickedPicture() == -1);
}

TEST_CASE("notes: what an input method writes with a picture picked goes on a line under it")
{
    app();
    PictureNote note;
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red)});
    REQUIRE(edit.pickedPicture() >= 0);
    QInputMethodEvent preedit("zhong", {});  // (shown before it is written)
    QApplication::sendEvent(&edit, &preedit);
    CHECK(edit.pickedPicture() == -1);
    CHECK(note.lines() == QStringList{"Text", "#", ""});
    QInputMethodEvent commit;
    commit.setCommitString(QString::fromUtf8("中文"));
    QApplication::sendEvent(&edit, &commit);
    CHECK(note.lines() == QStringList{"Text", "#", QString::fromUtf8("中文")});
}

TEST_CASE("notes: a caption under pictures: small and gray, saved as <p class=\"caption\">, opened again so")
{
    app();
    Env env;
    PictureNote note;
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red)});
    QApplication::processEvents();
    note.click("pictureCaption");
    CHECK(note.lines() == QStringList{"Text", "#", ""});
    auto caption = note.doc()->lastBlock();
    CHECK(caption.blockFormat().hasProperty(kCaptionProperty));
    CHECK(edit.textCursor().block() == caption);
    CHECK(edit.hasFocus());
    CHECK(edit.pickedPicture() == -1);
    CHECK(!edit.caretHidden());
    note.type("Figure 1");
    caption = note.doc()->lastBlock();
    CHECK(caption.text() == "Figure 1");
    auto f = caption.begin().fragment().charFormat();
    CHECK(f.foreground().color() == kCaptionGray);
    CHECK(f.property(QTextFormat::FontSizeAdjustment).toInt() == -1);
    // Enter: a paragraph under it, no caption
    note.key(Qt::Key_Return);
    note.type("Next");
    CHECK(note.lines() == QStringList{"Text", "#", "Figure 1", "Next"});
    auto next = note.doc()->lastBlock();
    CHECK(!next.blockFormat().hasProperty(kCaptionProperty));
    CHECK(next.begin().fragment().charFormat().foreground().color() != kCaptionGray);
    // the button again: to the end of the caption there
    edit.pickPicture(note.pictures().at(0));
    note.click("pictureCaption");
    CHECK(note.lines() == QStringList{"Text", "#", "Figure 1", "Next"});
    CHECK(edit.textCursor().block().text() == "Figure 1");
    CHECK(edit.textCursor().atBlockEnd());
    // centred: the picture and its caption
    edit.pickPicture(note.pictures().at(0));
    note.click("pictureCenter");
    auto html = documentToNoteHtml(note.doc());
    CHECK(html.contains("<p style=\"text-align: center\"><img src=\"test:1\"></p>"
                        "<p class=\"caption\" style=\"text-align: center\">Figure 1</p><p>Next</p>"));
    CHECK(!html.contains("#888888"));  // (its gray is not the note's)

    // opened again: a caption still, as it was
    NoteTextEdit again;
    again.document()->addResource(QTextDocument::ImageResource, QUrl("test:1"), filled(300, 200, Qt::red));
    again.setHtml(noteHtmlForEditor(html, env.lib, again.document()));
    again.prepareDocument();
    auto block = again.document()->begin().next().next();
    CHECK(block.text() == "Figure 1");
    CHECK(block.blockFormat().hasProperty(kCaptionProperty));
    CHECK(block.begin().fragment().charFormat().anchorNames().isEmpty());
    CHECK(block.begin().fragment().charFormat().foreground().color() == kCaptionGray);
    CHECK(!block.next().blockFormat().hasProperty(kCaptionProperty));
    CHECK(documentToNoteHtml(again.document()) == html);

    // a caption left empty is not kept
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::blue)});
    note.click("pictureCaption");
    CHECK(note.lines() == QStringList{"Text", "#", "Figure 1", "Next", "#", ""});
    html = documentToNoteHtml(note.doc());
    CHECK(html.count("class=\"caption\"") == 1);
    CHECK(html.endsWith("<p><img src=\"test:2\"></p></div>"));
    // a picture deleted: its caption too
    edit.pickPicture(note.pictures().at(0));
    note.click("pictureDelete");
    CHECK(note.lines() == QStringList{"Text", "Next", "#", ""});
    edit.undo();
    CHECK(note.lines() == QStringList{"Text", "#", "Figure 1", "Next", "#", ""});
}

TEST_CASE("notes: undoing what was done to a picture leaves the note where it was")
{
    app();
    QString html;
    for (int i = 0; i < 80; ++i)
        html += QString("<p>Line %1</p>").arg(i);
    PictureNote note({600, 400}, html);
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red)});
    note.key(Qt::Key_Return);  // (a line under it)
    edit.insertPictures({filled(200, 200, Qt::blue)});
    QApplication::processEvents();
    auto bottom = [&] { return edit.verticalScrollBar()->value() > edit.verticalScrollBar()->maximum() / 2; };
    REQUIRE(bottom());
    for (auto* name : {"pictureMedium", "pictureJoin", "pictureCenter", "pictureDelete"}) {
        edit.pickPicture(note.pictures().back());
        QApplication::processEvents();
        REQUIRE(note.button(name)->isVisible());
        note.click(name);
        CHECK_MESSAGE(bottom(), name);
        edit.undo();
        QApplication::processEvents();
        CHECK_MESSAGE(bottom(), name);
        CHECK_MESSAGE(edit.textCursor().blockNumber() > 70, name);
        REQUIRE(note.pictures().size() == 2);
    }
    // out of a row onto a line of its own
    edit.pickPicture(note.pictures().back());
    note.click("pictureJoin");
    edit.pickPicture(note.pictures().back());
    note.click("pictureOwnLine");
    CHECK(bottom());
    edit.undo();
    QApplication::processEvents();
    CHECK(bottom());
    CHECK(edit.textCursor().blockNumber() > 70);
}

TEST_CASE("notes: a picture's buttons wrap in a narrow note; one in a line of text gets a line of its own")
{
    app();
    PictureNote note({200, 500}, "<p>Before <img src=\"test:0\"> after</p>");
    auto& edit = note.edit;
    note.doc()->addResource(QTextDocument::ImageResource, QUrl("test:0"), filled(60, 40, Qt::red));
    note.doc()->markContentsDirty(0, note.doc()->characterCount());
    QApplication::processEvents();
    int at = note.pictures().at(0);
    QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, note.shown(at).center().toPoint());
    QApplication::processEvents();
    REQUIRE(edit.pickedPicture() == at);
    // in a line of text: no caption, no aligning (the line's); a line of its own can be had
    for (auto* name : {"pictureCaption", "pictureLeft", "pictureCenter", "pictureRight", "pictureJoin"})
        CHECK_MESSAGE(!note.button(name)->isVisible(), name);
    for (auto* name : {"pictureSmall", "pictureOriginal", "pictureOwnLine", "pictureOpen", "pictureDelete"})
        CHECK_MESSAGE(note.button(name)->isVisible(), name);
    // within the note, on more rows than one
    auto* bar = note.bar();
    REQUIRE(bar->isVisible());
    CHECK(edit.viewport()->rect().contains(bar->geometry()));
    for (auto* b : bar->findChildren<QToolButton*>())
        if (b->isVisible())
            CHECK_MESSAGE(bar->rect().contains(b->geometry()), b->objectName().toStdString());
    CHECK(bar->height() > 2 * note.button("pictureSmall")->height());
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        edit.grab().save(dir + "/note-picture-narrow.png");
    note.click("pictureOwnLine");
    CHECK(note.lines() == QStringList{"Before ", "#", " after"});
    CHECK(edit.pickedPicture() == note.pictures().at(0));
    CHECK(note.shown(note.pictures().at(0)).size() == QSizeF(60, 40));
    // now a caption can be had
    CHECK(note.button("pictureCaption")->isVisible());
    edit.undo();
    CHECK(note.lines() == QStringList{"Before # after"});
}

TEST_CASE("notes: captions as others write them: an empty one makes no caption of the next line; quotes in its style")
{
    app();
    Env env;
    auto open = [&](const QString& body) {
        auto edit = std::make_unique<NoteTextEdit>();
        edit->document()->addResource(QTextDocument::ImageResource, QUrl("test:1"), filled(300, 200, Qt::red));
        edit->setHtml(noteHtmlForEditor("<div data-schema-version=\"9\"><p><img src=\"test:1\"></p>" + body + "</div>",
                                        env.lib, edit->document()));
        edit->prepareDocument();
        return edit;
    };
    // empty but for tags: no caption, and the line after it none either
    for (auto* empty : {"<span></span>", "<span style=\"color: #ff0000\"> </span>", "<!-- nothing -->", "<br>"}) {
        CAPTURE(empty);
        auto edit = open(QString("<p class=\"caption\">") + empty + "</p><p>b</p>");
        auto html = documentToNoteHtml(edit->document());
        CAPTURE(html.toStdString());
        CHECK(!html.contains("caption"));
        CHECK(html.contains("<p>b</p>"));
    }
    // a style in single quotes with double ones in it: still a caption
    auto edit = open("<p class=\"caption\" style='font-family: \"Times\"'>Figure 2</p><p>b</p>");
    auto html = documentToNoteHtml(edit->document());
    CAPTURE(html.toStdString());
    CHECK(html.contains("<p class=\"caption\">Figure 2</p><p>b</p>"));
}

TEST_CASE("notes: a corner taken and let go where it was changes nothing; an empty caption says what goes there")
{
    app();
    PictureNote note;
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red)});
    QApplication::processEvents();
    int at = note.pictures().at(0);
    int steps = note.doc()->availableUndoSteps();
    auto corner = note.shown(at).bottomRight().toPoint();
    QTest::mousePress(edit.viewport(), Qt::LeftButton, {}, corner);
    QTest::mouseRelease(edit.viewport(), Qt::LeftButton, {}, corner);
    QApplication::processEvents();
    CHECK(note.doc()->availableUndoSteps() == steps);
    CHECK(!note.format(at).hasProperty(QTextFormat::ImageHeight));  // (still none of its own: small)
    CHECK(edit.pickedPicture() == at);
    CHECK(note.bar()->isVisible());

    note.click("pictureCaption");
    auto caret = edit.cursorRect();
    auto base = edit.palette().color(QPalette::Base);
    auto inked = [&] {
        auto shot = edit.viewport()->grab().toImage();
        int n = 0;
        for (int x = caret.right() + 4; x < caret.right() + 120; ++x)
            for (int y = caret.top(); y <= caret.bottom(); ++y)
                n += !similar(shot.pixelColor(x, y), base, 30);
        return n;
    };
    CHECK(inked() > 20);
    note.type("x");
    note.key(Qt::Key_Backspace);
    CHECK(inked() > 20);  // (empty again)
    edit.clearFocus();
    QApplication::processEvents();
    CHECK(inked() == 0);  // (only while it is written in)
}

TEST_CASE("notes: a picture copied is pasted as the same picture in its note, as a copy of its own in another")
{
    app();
    PictureNote one;
    one.edit.moveCursor(QTextCursor::End);
    one.edit.insertPictures({filled(300, 200, Qt::red)});
    QApplication::processEvents();
    one.key(Qt::Key_C, Qt::ControlModifier);
    one.key(Qt::Key_V, Qt::ControlModifier);  // (beside it)
    CHECK(one.lines() == QStringList{"Text", "##"});
    CHECK(one.format(one.pictures().at(1)).name() == "test:1");
    CHECK(one.stored == 1);

    PictureNote other;
    other.edit.storeImage = [](const QImage& image) { return image.size() == QSize(300, 200) ? "other:1" : ""; };
    other.edit.moveCursor(QTextCursor::End);
    other.edit.paste();
    QApplication::processEvents();
    CHECK(other.lines() == QStringList{"Text", "#"});
    REQUIRE(other.pictures().size() == 1);
    CHECK(other.format(other.pictures().at(0)).name() == "other:1");
    CHECK(other.shown(other.pictures().at(0)).size() == QSizeF(300, 200));
}

namespace {

QTextTable* firstTable(QTextDocument* doc)
{
    for (auto* frame : doc->rootFrame()->childFrames())
        if (auto* table = qobject_cast<QTextTable*>(frame))
            return table;
    return nullptr;
}

// A table's cells' text, row by row, a picture as "#".
QStringList cellsOf(QTextTable* table)
{
    QStringList out;
    for (int r = 0; r < table->rows(); ++r)
        for (int c = 0; c < table->columns(); ++c) {
            auto cell = table->cellAt(r, c);
            auto text = cell.firstCursorPosition();
            text.setPosition(cell.lastCursorPosition().position(), QTextCursor::KeepAnchor);
            out << text.selectedText().replace(QChar::ObjectReplacementCharacter, '#');
        }
    return out;
}

} // namespace

TEST_CASE("notes: pictures in a table's cells and next to tables leave the tables whole")
{
    app();
    PictureNote note;
    auto& edit = note.edit;
    auto open = [&](const QString& html) {
        note.doc()->addResource(QTextDocument::ImageResource, QUrl("test:0"), filled(300, 200, Qt::red));
        edit.setHtml(html);
        edit.prepareDocument();
        QApplication::processEvents();
    };
    auto cellCursor = [&](int row, int column) { return firstTable(note.doc())->cellAt(row, column).firstCursorPosition(); };
    const QString rest = "<tr><td>C</td><td>D</td></tr></table>";

    // alone in a cell, deleted: the cell empty, the others as they were; no caption there,
    // no aligning, no line of its own
    open("<table><tr><td><img src=\"test:0\"></td><td>B</td></tr>" + rest + "<p>After</p>");
    edit.pickPicture(note.pictures().at(0));
    QApplication::processEvents();
    for (auto* name : {"pictureCaption", "pictureCenter", "pictureOwnLine", "pictureJoin"})
        CHECK_MESSAGE(!note.button(name)->isVisible(), name);
    note.key(Qt::Key_Delete);
    REQUIRE(firstTable(note.doc()));
    CHECK(cellsOf(firstTable(note.doc())) == QStringList{"", "B", "C", "D"});
    open("<table><tr><td>A</td><td><img src=\"test:0\"></td></tr>" + rest + "<p>After</p>");
    edit.pickPicture(note.pictures().at(0));
    note.key(Qt::Key_Backspace);
    REQUIRE(firstTable(note.doc()));
    CHECK(cellsOf(firstTable(note.doc())) == QStringList{"A", "", "C", "D"});
    // moved out of its cell: the others as they were
    open("<table><tr><td>A</td><td><img src=\"test:0\"></td></tr>" + rest + "<p>After</p>");
    CHECK(edit.movePicture(note.pictures().at(0), note.doc()->lastBlock().position() + 5));
    REQUIRE(firstTable(note.doc()));
    CHECK(cellsOf(firstTable(note.doc())) == QStringList{"A", "", "C", "D"});
    CHECK(note.lines().mid(note.lines().size() - 2) == QStringList{"After", "#"});
    // on the line after a table, deleted: the table there
    open("<table><tr><td>A</td><td>B</td></tr>" + rest + "<p><img src=\"test:0\"></p>");
    edit.pickPicture(note.pictures().at(0));
    note.key(Qt::Key_Delete);
    REQUIRE(firstTable(note.doc()));
    CHECK(cellsOf(firstTable(note.doc())) == QStringList{"A", "B", "C", "D"});
    CHECK(note.pictures().empty());
    // Backspace in an empty first cell after pictures; in an empty cell after one with a
    // picture; on an empty line after a table ending with one: nothing taken
    open("<p><img src=\"test:0\"></p><table><tr><td></td><td>B</td></tr>" + rest + "<p>After</p>");
    edit.setTextCursor(cellCursor(0, 0));
    note.key(Qt::Key_Backspace);
    REQUIRE(firstTable(note.doc()));
    CHECK(cellsOf(firstTable(note.doc())) == QStringList{"", "B", "C", "D"});
    CHECK(note.pictures().size() == 1);
    CHECK(edit.pickedPicture() == -1);
    open("<table><tr><td><img src=\"test:0\"></td><td></td></tr>" + rest + "<p>After</p>");
    edit.setTextCursor(cellCursor(0, 1));
    note.key(Qt::Key_Backspace);
    CHECK(cellsOf(firstTable(note.doc())) == QStringList{"#", "", "C", "D"});
    open("<table><tr><td>A</td><td>B</td></tr><tr><td>C</td><td><img src=\"test:0\"></td></tr></table><p>After</p>");
    note.caretAt(note.doc()->lastBlock().position());
    note.key(Qt::Key_Return);  // (an empty line after the table)
    note.key(Qt::Key_Up);
    REQUIRE(edit.textCursor().block().length() == 1);
    note.key(Qt::Key_Backspace);
    REQUIRE(firstTable(note.doc()));
    CHECK(cellsOf(firstTable(note.doc())) == QStringList{"A", "B", "C", "#"});
    // Delete in an empty last cell before pictures: nothing (the cell not made theirs)
    open("<table><tr><td>A</td><td></td></tr></table><p style=\"text-align: center\"><img src=\"test:0\"></p>");
    edit.setTextCursor(cellCursor(0, 1));
    int steps = note.doc()->availableUndoSteps();
    note.key(Qt::Key_Delete);
    CHECK(note.doc()->availableUndoSteps() == steps);
    CHECK(!(edit.textCursor().blockFormat().alignment() & Qt::AlignHCenter));
    // the join button: not across a table's edge
    open("<p><img src=\"test:0\"></p><table><tr><td><img src=\"test:0\"></td><td>B</td></tr>" + rest);
    edit.pickPicture(note.pictures().at(1));
    QApplication::processEvents();
    CHECK(!note.button("pictureJoin")->isVisible());
    CHECK(!edit.joinPreviousRow());
    CHECK(cellsOf(firstTable(note.doc())) == QStringList{"#", "B", "C", "D"});
    // pasted into a cell: where the cursor is (a cell is one line when saved)
    open("<table><tr><td>A</td><td>B</td></tr>" + rest);
    auto at = cellCursor(0, 0);
    at.movePosition(QTextCursor::EndOfBlock);
    edit.setTextCursor(at);
    edit.insertPictures({filled(100, 50, Qt::blue)});
    CHECK(cellsOf(firstTable(note.doc())) == QStringList{"A#", "B", "C", "D"});
}

TEST_CASE("notes: a caption keeps its words' colours and its formulas; Enter and cutting the picture leave it whole")
{
    app();
    Env env;
    PictureNote note;
    auto& edit = note.edit;
    const QString gray = "#888888";
    note.doc()->addResource(QTextDocument::ImageResource, QUrl("test:0"), filled(300, 200, Qt::red));
    QString body = "<p><img src=\"test:0\"></p><p class=\"caption\">Fig <span style=\"color: #ff2020\">red</span> "
                   "<span class=\"math\">$x$</span></p><p><img src=\"test:0\"></p>"
                   "<p class=\"caption\"><span class=\"math\">$\\alpha$</span><span style=\"color: #ff2020\">-helix</span></p>";
    QString html = "<div data-schema-version=\"9\">" + body + "</div>";
    edit.setHtml(noteHtmlForEditor(html, env.lib, note.doc()));
    edit.prepareDocument();
    QApplication::processEvents();
    // opened as they were (one beginning with a formula too), saved so
    CHECK(note.lines() == QStringList{"#", "Fig red #", "#", "#-helix"});
    CHECK(note.doc()->begin().next().blockFormat().hasProperty(kCaptionProperty));
    CHECK(note.doc()->lastBlock().blockFormat().hasProperty(kCaptionProperty));
    CHECK(documentToNoteHtml(note.doc()) == html);
    // a formula typed in one: not the caption's gray, saved
    edit.pickPicture(note.pictures().at(0));
    note.click("pictureCaption");
    note.type(" $y$");
    CHECK(documentToNoteHtml(note.doc()).contains("$x$</span> <span class=\"math\">$y$</span></p>"));
    CHECK(!documentToNoteHtml(note.doc()).contains(gray));

    // Enter at its start: a paragraph under it, the caption whole
    auto caption = note.doc()->begin().next();
    note.caretAt(caption.position());
    note.key(Qt::Key_Return);
    CHECK(note.lines().mid(0, 3) == QStringList{"#", "Fig red # #", ""});
    CHECK(note.doc()->begin().next().blockFormat().hasProperty(kCaptionProperty));
    CHECK(!edit.textCursor().blockFormat().hasProperty(kCaptionProperty));
    edit.undo();
    // in it: what is after the cursor a paragraph, its own colours kept, not the caption's
    note.caretAt(caption.position() + 3);
    note.key(Qt::Key_Return);
    CHECK(note.lines().mid(0, 3) == QStringList{"#", "Fig", " red # #"});
    auto tail = note.doc()->begin().next().next();
    CHECK(!tail.blockFormat().hasProperty(kCaptionProperty));
    CHECK(!tail.begin().fragment().charFormat().hasProperty(QTextFormat::FontSizeAdjustment));
    CHECK(tail.begin().fragment().charFormat().foreground().color() != QColor(gray));
    CHECK(documentToNoteHtml(note.doc()).contains("<p class=\"caption\">Fig</p><p>&nbsp;<span style=\"color: #ff2020\">red</span>"));
    CHECK(!documentToNoteHtml(note.doc()).contains(gray));  // (the formulas' neither)
    edit.undo();

    // the picture cut: its caption stays, as text
    edit.pickPicture(note.pictures().at(1));
    note.key(Qt::Key_X, Qt::ControlModifier);
    CHECK(note.lines() == QStringList{"#", "Fig red # #", "#-helix"});
    CHECK(!note.doc()->lastBlock().blockFormat().hasProperty(kCaptionProperty));
    CHECK(QApplication::clipboard()->mimeData()->hasImage());
}

TEST_CASE("notes: with a picture picked, text pasted, or typed with Alt or AltGr, goes under it; Ctrl+Backspace deletes it")
{
    app();
    PictureNote note;
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::blue)});
    QApplication::processEvents();
    auto pictures = note.pictures();
    auto* words = new QMimeData;
    words->setText("pasted");
    QApplication::clipboard()->setMimeData(words);
    edit.pickPicture(pictures[0]);
    edit.paste();  // (as from the context menu)
    CHECK(note.lines() == QStringList{"Text", "##", "pasted"});
    edit.pickPicture(pictures[0]);
    note.key(Qt::Key_V, Qt::ControlModifier | Qt::ShiftModifier);  // as plain text
    CHECK(note.lines() == QStringList{"Text", "##", "pasted", "pasted"});
    edit.pickPicture(pictures[0]);
    QKeyEvent altGr(QEvent::KeyPress, Qt::Key_At, Qt::ControlModifier | Qt::AltModifier, "@");  // (Windows)
    QApplication::sendEvent(&edit, &altGr);
    CHECK(note.lines() == QStringList{"Text", "##", "@", "pasted", "pasted"});
    edit.pickPicture(pictures[0]);
    QKeyEvent option(QEvent::KeyPress, Qt::Key_A, Qt::AltModifier, QString::fromUtf8("å"));  // (macOS)
    QApplication::sendEvent(&edit, &option);
    CHECK(note.lines() == QStringList{"Text", "##", QString::fromUtf8("å"), "@", "pasted", "pasted"});
    // Shift+Enter, Ctrl+Enter: a line under it
    edit.pickPicture(pictures[1]);
    note.key(Qt::Key_Return, Qt::ShiftModifier);
    CHECK(note.lines().mid(0, 3) == QStringList{"Text", "##", ""});
    edit.undo();
    edit.pickPicture(pictures[1]);
    note.key(Qt::Key_Return, Qt::ControlModifier);
    CHECK(note.lines().mid(0, 3) == QStringList{"Text", "##", ""});
    edit.undo();
    // Ctrl+Backspace, Ctrl+Delete: the picture, not a word or the line before it
    edit.pickPicture(pictures[0]);
    note.key(Qt::Key_Backspace, Qt::ControlModifier);
    CHECK(note.lines().mid(0, 3) == QStringList{"Text", "#", QString::fromUtf8("å")});
    CHECK(edit.pickedPicture() == note.pictures().at(0));
    note.key(Qt::Key_Delete, Qt::ControlModifier);
    CHECK(note.lines().mid(0, 2) == QStringList{"Text", QString::fromUtf8("å")});
    CHECK(note.pictures().empty());
}

TEST_CASE("notes: dropped while a picture is picked, pictures go where they are dropped; Left leaves one in text")
{
    app();
    TempDir dir;
    filled(100, 80, Qt::blue).save(qpath(dir.path / "drop.png"));
    PictureNote note({700, 600}, "<p>First line</p><p>Second line</p>");
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red)});
    QApplication::processEvents();
    REQUIRE(edit.pickedPicture() >= 0);
    QTextCursor target(note.doc());
    target.setPosition(2);  // "Fi|rst line"
    QPoint at = edit.cursorRect(target).center();
    QMimeData mime;
    mime.setUrls({QUrl::fromLocalFile(qpath(dir.path / "drop.png"))});
    QDragEnterEvent enter(at, Qt::CopyAction, &mime, Qt::LeftButton, {});
    QApplication::sendEvent(edit.viewport(), &enter);
    QDragMoveEvent move(at, Qt::CopyAction, &mime, Qt::LeftButton, {});
    QApplication::sendEvent(edit.viewport(), &move);
    QDropEvent drop(QPointF(at), Qt::CopyAction, &mime, Qt::LeftButton, {});
    QApplication::sendEvent(edit.viewport(), &drop);
    QApplication::processEvents();
    CHECK(note.lines() == QStringList{"Fi", "#", "rst line", "Second line", "#"});
    CHECK(edit.pickedPicture() == note.pictures().at(0));

    // one in a line of text, picked: Left puts the cursor before it, and shows it
    edit.setHtml("<p>ab<img src=\"test:1\">cd</p>");
    QApplication::processEvents();
    edit.pickPicture(2);
    REQUIRE(edit.pickedPicture() == 2);
    note.key(Qt::Key_Left);
    CHECK(edit.pickedPicture() == -1);
    CHECK(!edit.caretHidden());
    CHECK(edit.textCursor().position() == 2);
    note.key(Qt::Key_Left);
    CHECK(edit.textCursor().position() == 1);
}

TEST_CASE("notes: rows: joined pictures as high as the row; a picture not there yet keeps its size; dropped in place, nothing")
{
    app();
    PictureNote note({800, 600});
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red)});
    note.key(Qt::Key_Return);  // (a line under it)
    edit.insertPictures({filled(100, 100, Qt::blue)});
    QApplication::processEvents();
    REQUIRE(note.lines() == QStringList{"Text", "#", "#"});
    REQUIRE(note.button("pictureJoin")->isVisible());
    note.click("pictureJoin");
    REQUIRE(note.lines() == QStringList{"Text", "##"});
    auto pictures = note.pictures();
    REQUIRE(pictures.size() == 2);
    CHECK(note.storedSize(pictures[1]) == QSizeF(200, 200));  // (as it is shown, and saved)
    edit.pickPicture(pictures[0]);
    note.key(Qt::Key_Delete);
    CHECK(note.shown(note.pictures().at(0)).size() == QSizeF(200, 200));  // as it was in the row

    // a picture not there yet (not downloaded): the row saved as it was
    note.doc()->addResource(QTextDocument::ImageResource, QUrl("test:1"), filled(300, 200, Qt::red));
    edit.setHtml("<p><img src=\"test:1\"><img src=\"missing:1\"></p>");
    QApplication::processEvents();
    CHECK(documentToNoteHtml(note.doc()).contains("<p><img src=\"test:1\"><img src=\"missing:1\"></p>"));
    CHECK(note.shown(note.pictures().at(0)).height() == doctest::Approx(200));  // (as high as the one there)

    // alone on its line with a caption, dropped at the end of the line above or the start
    // of its caption: where it is, the caption a caption
    edit.setHtml("<p>Above</p><p><img src=\"test:1\"></p><p>Cap</p>");
    QApplication::processEvents();
    setCaption(note.doc()->lastBlock(), true);
    int at = note.pictures().at(0);
    CHECK(!edit.movePicture(at, at - 1));
    CHECK(!edit.movePicture(at, note.doc()->lastBlock().position()));
    CHECK(note.lines() == QStringList{"Above", "#", "Cap"});
    CHECK(note.doc()->lastBlock().blockFormat().hasProperty(kCaptionProperty));

    // in a list's item: no caption (it would be another item)
    edit.setHtml("<ul><li>one</li></ul>");
    QApplication::processEvents();
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(100, 100, Qt::green)});
    QApplication::processEvents();
    REQUIRE(edit.pickedPicture() >= 0);
    CHECK(!note.button("pictureCaption")->isVisible());
    edit.addCaption();
    CHECK(note.lines() == QStringList{"one", "#"});
}

TEST_CASE("notes: a very wide picture in a narrow note is resized without going wider than the note")
{
    app();
    PictureNote note({300, 400});
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(4000, 100, Qt::red)});
    QApplication::processEvents();
    int at = note.pictures().at(0);
    auto corner = note.shown(at).bottomRight().toPoint();
    QTest::mousePress(edit.viewport(), Qt::LeftButton, {}, corner);
    QTest::mouseMove(edit.viewport(), corner + QPoint(0, 300));
    QTest::mouseRelease(edit.viewport(), Qt::LeftButton, {}, corner + QPoint(0, 300));
    QApplication::processEvents();
    CHECK(note.shown(at).right() <= edit.viewport()->width());
    CHECK(note.storedSize(at).height() <= 16.5);  // (as high as fits, below the least otherwise)
}

TEST_CASE("notes: a click beside pictures puts the cursor there, not drawn; pictures pasted go there, in their line")
{
    app();
    PictureNote note({900, 600});
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::blue)});
    QApplication::processEvents();
    auto* picture = new QMimeData;
    picture->setImageData(filled(100, 200, Qt::green));
    QApplication::clipboard()->setMimeData(picture);
    auto names = [&] {
        QStringList out;
        for (int p : note.pictures())
            out << note.format(p).name();
        return out;
    };
    auto click = [&](QPointF at) {
        QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, at.toPoint());
        QApplication::processEvents();
    };
    auto shown = [&](int i) { return note.shown(note.pictures().at(i)); };
    note.caretAt(2);  // (in text: drawn)
    CHECK(caretDrawn(edit));

    // right of them, in their line: the cursor after the last, none picked, not drawn
    auto b = shown(1);
    click({b.right() + 60, b.center().y()});
    CHECK(edit.pickedPicture() == -1);
    CHECK(edit.textCursor().position() == note.pictures().at(1) + 1);
    CHECK(edit.caretHidden());
    CHECK(!caretDrawn(edit));
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        edit.grab().save(dir + "/note-picture-caret.png");
    // pasted there: in their line, after them, as high
    edit.paste();
    QApplication::processEvents();
    CHECK(note.lines() == QStringList{"Text", "###"});
    CHECK(names() == QStringList{"test:1", "test:2", "test:3"});
    CHECK(edit.pickedPicture() == note.pictures().at(2));
    CHECK(shown(2).height() == doctest::Approx(shown(0).height()));

    // at their left (on the first one's left edge): the cursor before it
    auto a = shown(0);
    click({a.left() + 2, a.center().y()});
    CHECK(edit.pickedPicture() == -1);
    CHECK(edit.textCursor().position() == note.pictures().at(0));
    CHECK(!caretDrawn(edit));
    edit.paste();
    QApplication::processEvents();
    CHECK(names() == QStringList{"test:4", "test:1", "test:2", "test:3"});

    // between two: in the gap, or on the edge of one next to it
    auto left = shown(1), right = shown(2);  // test:1, test:2
    click({(left.right() + right.left()) / 2, left.center().y()});
    CHECK(edit.pickedPicture() == -1);
    CHECK(edit.textCursor().position() == note.pictures().at(2));
    edit.paste();
    QApplication::processEvents();
    CHECK(names() == QStringList{"test:4", "test:1", "test:5", "test:2", "test:3"});
    right = shown(3);  // test:2
    click({right.right() - 2, right.center().y()});
    CHECK(edit.pickedPicture() == -1);
    CHECK(edit.textCursor().position() == note.pictures().at(3) + 1);
    // the mouse there: a text cursor; over the middle of one, an arrow, and a click picks it
    QTest::mouseMove(edit.viewport(), QPoint(int(right.right()) - 2, int(right.center().y())));
    CHECK(edit.viewport()->cursor().shape() == Qt::IBeamCursor);
    QTest::mouseMove(edit.viewport(), right.center().toPoint());
    CHECK(edit.viewport()->cursor().shape() == Qt::ArrowCursor);
    click(right.center());
    CHECK(edit.pickedPicture() == note.pictures().at(3));
    // with one picked, a picture pasted goes right after it
    edit.paste();
    QApplication::processEvents();
    CHECK(names() == QStringList{"test:4", "test:1", "test:5", "test:2", "test:6", "test:3"});
    // all as high, on one line, no wider than the note
    for (int i = 0; i < 6; ++i) {
        CHECK(shown(i).height() == doctest::Approx(shown(0).height()));
        CHECK(shown(i).top() == doctest::Approx(shown(0).top()));
    }
    CHECK(shown(5).right() <= edit.viewport()->width());

    // in the gap right before the one picked (where the cursor is, not shown): no longer picked
    left = shown(2), right = shown(3);
    edit.pickPicture(note.pictures().at(3));
    click({(left.right() + right.left()) / 2, right.center().y()});
    CHECK(edit.pickedPicture() == -1);
    CHECK(edit.textCursor().position() == note.pictures().at(3));

    // a centred line: left of its pictures, the cursor at its start
    note.doc()->addResource(QTextDocument::ImageResource, QUrl("test:1"), filled(300, 200, Qt::red));
    edit.setHtml("<p>Text</p><p style=\"text-align: center\"><img src=\"test:1\" width=\"150\" height=\"100\"></p>");
    QApplication::processEvents();
    a = shown(0);
    REQUIRE(a.left() > 40);
    click({a.left() - 20, a.center().y()});
    CHECK(edit.pickedPicture() == -1);
    CHECK(edit.textCursor().position() == note.pictures().at(0));
    // a double click beside it: the cursor stays, nothing selected
    QTest::mouseDClick(edit.viewport(), Qt::LeftButton, {}, QPoint(int(a.left()) - 20, int(a.center().y())));
    CHECK(!edit.textCursor().hasSelection());
    CHECK(edit.textCursor().position() == note.pictures().at(0));
}

TEST_CASE("notes: keys beside pictures: text goes on a line of its own, Enter breaks their line, Backspace picks")
{
    app();
    PictureNote note({900, 600});
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::blue), filled(100, 200, Qt::green)});
    QApplication::processEvents();
    auto at = [&](int pos) {
        note.caretAt(0);  // (from elsewhere: the cursor may be at the one picked already)
        note.caretAt(pos);
        REQUIRE(edit.pickedPicture() == -1);
    };
    auto pictures = [&] { return note.pictures(); };
    // typed at the end of their line: on a line under it; at its start: above it; between
    // two: under it
    at(pictures()[2] + 1);
    note.type("under");
    CHECK(note.lines() == QStringList{"Text", "###", "under"});
    at(pictures()[0]);
    note.type("over");
    CHECK(note.lines() == QStringList{"Text", "over", "###", "under"});
    at(pictures()[1]);
    QInputMethodEvent typed;  // (an input method's too)
    typed.setCommitString(QString::fromUtf8("中"));
    QApplication::sendEvent(&edit, &typed);
    CHECK(note.lines() == QStringList{"Text", "over", "###", QString::fromUtf8("中"), "under"});
    // pasted text too (from the context menu, say)
    auto* words = new QMimeData;
    words->setText("pasted");
    QApplication::clipboard()->setMimeData(words);
    at(pictures()[2] + 1);
    edit.paste();
    CHECK(note.lines() == QStringList{"Text", "over", "###", "pasted", QString::fromUtf8("中"), "under"});

    // Enter between two: their line in two, the cursor at the second's start
    at(pictures()[1]);
    note.key(Qt::Key_Return);
    CHECK(note.lines() == QStringList{"Text", "over", "#", "##", "pasted", QString::fromUtf8("中"), "under"});
    CHECK(edit.textCursor().position() == pictures()[1]);
    // Backspace at the second's start: the last of the first picked (the lines not joined)
    note.key(Qt::Key_Backspace);
    CHECK(edit.pickedPicture() == pictures()[0]);
    CHECK(note.lines().mid(2, 2) == QStringList{"#", "##"});
    // Enter at its start: a line above it, the cursor still there; what is typed goes on it
    at(pictures()[1]);
    note.key(Qt::Key_Return);
    CHECK(note.lines().mid(2, 3) == QStringList{"#", "", "##"});
    CHECK(edit.textCursor().position() == pictures()[1]);
    note.type("between");
    CHECK(note.lines().mid(2, 3) == QStringList{"#", "between", "##"});
    // Enter at its end: a line under it
    at(pictures()[2] + 1);
    note.key(Qt::Key_Return);
    CHECK(note.lines().mid(4, 2) == QStringList{"##", ""});
    edit.undo();
    CHECK(note.lines().mid(4, 2) == QStringList{"##", "pasted"});

    // Backspace beside one: it picked; again: deleted
    at(pictures()[2] + 1);
    note.key(Qt::Key_Backspace);
    CHECK(edit.pickedPicture() == pictures()[2]);
    note.key(Qt::Key_Backspace);
    CHECK(note.lines().mid(2, 3) == QStringList{"#", "between", "#"});
    // Delete beside one: the one after it picked
    at(pictures()[1]);
    note.key(Qt::Key_Delete);
    CHECK(edit.pickedPicture() == pictures()[1]);
    // at the end of a line of them, Delete: text under it not joined to it; an empty line goes
    at(pictures()[0] + 1);
    note.key(Qt::Key_Delete);
    CHECK(note.lines().mid(2, 2) == QStringList{"#", "between"});
    note.key(Qt::Key_Return);
    CHECK(note.lines().mid(2, 3) == QStringList{"#", "", "between"});
    at(pictures()[0] + 1);
    note.key(Qt::Key_Delete);
    CHECK(note.lines().mid(2, 2) == QStringList{"#", "between"});
    CHECK(edit.textCursor().position() == pictures()[0] + 1);
    // at the start of a line of them, Backspace: an empty line above goes; text above: the
    // cursor to its end (not joined)
    at(pictures()[0]);
    note.key(Qt::Key_Backspace);
    CHECK(note.lines().mid(1, 2) == QStringList{"over", "#"});
    CHECK(edit.textCursor().block().text() == "over");
    CHECK(edit.textCursor().atBlockEnd());
    at(pictures()[0]);
    note.key(Qt::Key_Return);
    at(pictures()[0]);
    note.key(Qt::Key_Backspace);
    CHECK(note.lines().mid(1, 2) == QStringList{"over", "#"});
    CHECK(edit.textCursor().position() == pictures()[0]);
    // Tab among them: nothing
    note.key(Qt::Key_Tab);
    CHECK(note.lines().mid(1, 2) == QStringList{"over", "#"});
}

TEST_CASE("notes: what is dragged over a note is marked where it would go")
{
    app();
    TempDir dir;
    filled(100, 80, Qt::green).save(qpath(dir.path / "drop.png"));
    PictureNote note({900, 600});
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::yellow)});
    note.caretAt(0);  // (none picked: no outline)
    auto pictures = note.pictures();
    auto a = note.shown(pictures[0]), b = note.shown(pictures[1]);
    QPoint gap(int((a.right() + b.left()) / 2), int(a.center().y()));
    auto accent = edit.palette().color(QPalette::Highlight);
    auto marked = [&] {
        auto shot = edit.viewport()->grab().toImage();
        for (int x = int(a.right()); x <= int(b.left()); ++x)
            if (similar(shot.pixelColor(x, gap.y()), accent))
                return true;
        return false;
    };
    QMimeData mime;
    mime.setUrls({QUrl::fromLocalFile(qpath(dir.path / "drop.png"))});
    QDragEnterEvent enter(gap, Qt::CopyAction, &mime, Qt::LeftButton, {});
    QApplication::sendEvent(edit.viewport(), &enter);
    QDragMoveEvent move(gap, Qt::CopyAction, &mime, Qt::LeftButton, {});
    QApplication::sendEvent(edit.viewport(), &move);
    QApplication::processEvents();
    CHECK(marked());
    CHECK(edit.caretHidden());  // (the text's own mark hidden)
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        edit.grab().save(dir + "/note-picture-drop.png");
    QDragLeaveEvent leave;
    QApplication::sendEvent(edit.viewport(), &leave);
    QApplication::processEvents();
    CHECK(!marked());
    // dropped there: between them
    QApplication::sendEvent(edit.viewport(), &enter);
    QApplication::sendEvent(edit.viewport(), &move);
    QDropEvent drop(QPointF(gap), Qt::CopyAction, &mime, Qt::LeftButton, {});
    QApplication::sendEvent(edit.viewport(), &drop);
    QApplication::processEvents();
    CHECK(note.lines() == QStringList{"Text", "###"});
    CHECK(note.format(note.pictures().at(1)).name() == "test:3");
}

TEST_CASE("notes: dropped right before the picture picked, a picture goes there; Home and End go by the line shown")
{
    app();
    TempDir dir;
    filled(100, 80, Qt::green).save(qpath(dir.path / "drop.png"));
    PictureNote note({900, 600});
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::yellow)});
    QApplication::processEvents();
    auto pictures = note.pictures();
    auto a = note.shown(pictures[0]), b = note.shown(pictures[1]);
    edit.pickPicture(pictures[1]);
    QPoint gap(int((a.right() + b.left()) / 2), int(a.center().y()));
    QMimeData mime;
    mime.setUrls({QUrl::fromLocalFile(qpath(dir.path / "drop.png"))});
    QDragEnterEvent enter(gap, Qt::CopyAction, &mime, Qt::LeftButton, {});
    QApplication::sendEvent(edit.viewport(), &enter);
    QDragMoveEvent move(gap, Qt::CopyAction, &mime, Qt::LeftButton, {});
    QApplication::sendEvent(edit.viewport(), &move);
    QDropEvent drop(QPointF(gap), Qt::CopyAction, &mime, Qt::LeftButton, {});
    QApplication::sendEvent(edit.viewport(), &drop);
    QApplication::processEvents();
    QStringList names;
    for (int p : note.pictures())
        names << note.format(p).name();
    CHECK(names == QStringList{"test:1", "test:3", "test:2"});

    // one picked in a long line of text, shown on two: Home and End, that line's start and end
    edit.setHtml("<p>" + QString("word ").repeated(40) + "<img src=\"test:1\" width=\"30\" height=\"20\"> tail</p>");
    edit.resize(300, 600);
    QApplication::processEvents();
    int at = note.pictures().at(0);
    edit.pickPicture(at);
    note.key(Qt::Key_Home);
    CHECK(edit.pickedPicture() == -1);
    CHECK(edit.textCursor().position() > 0);  // (not the paragraph's start)
    CHECK(edit.textCursor().position() <= at);
    edit.pickPicture(at);
    note.key(Qt::Key_End);
    CHECK(edit.pickedPicture() == -1);
    CHECK(edit.textCursor().position() > at);
}

TEST_CASE("notes: text added after pictures (an annotation, say) is not aligned as they are")
{
    app();
    Env env;
    auto note = env.library.createNote(env.lib, "<div data-schema-version=\"9\"><p>Text</p></div>");
    NoteEditor editor;
    editor.resize(700, 500);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    QApplication::processEvents();
    auto* edit = editor.findChild<NoteTextEdit*>();
    edit->moveCursor(QTextCursor::End);
    edit->insertPictures({filled(300, 200, Qt::red)});
    edit->alignPictures(Qt::AlignHCenter);
    editor.appendHtml("<p>added</p>");
    auto last = edit->document()->lastBlock();
    CHECK(last.text() == "added");
    CHECK(!(last.blockFormat().alignment() & Qt::AlignHCenter));
    CHECK(pictureRow(last.previous()).size() == 1);
    // one step to undo
    edit->undo();
    REQUIRE(pictureRow(edit->document()->lastBlock()).size() == 1);
    // after their caption: a paragraph, not more of the caption
    edit->pickPicture(pictureRow(edit->document()->lastBlock()).front());
    edit->addCaption();
    QTest::keyClicks(edit, "Cap");
    editor.appendHtml("<p>more</p>");
    last = edit->document()->lastBlock();
    CHECK(last.text() == "more");
    CHECK(!last.blockFormat().hasProperty(kCaptionProperty));
    CHECK(last.previous().text() == "Cap");
    CHECK(last.previous().blockFormat().hasProperty(kCaptionProperty));
}

TEST_CASE("notes: text pasted or dropped after a picture or a formula is text, not more of it")
{
    app();
    Env env;  // (noteHtmlForEditor)
    PictureNote note({700, 500}, "<p>ab<img src=\"test:0\">cd</p>");
    auto& edit = note.edit;
    note.doc()->addResource(QTextDocument::ImageResource, QUrl("test:0"), filled(120, 80, Qt::red));
    note.doc()->markContentsDirty(0, note.doc()->characterCount());
    QApplication::processEvents();
    auto words = [](const QString& text) {  // (text alone, as a terminal or an editor gives it)
        auto* mime = new QMimeData;
        mime->setData("text/plain", text.toUtf8());
        QApplication::clipboard()->setMimeData(mime);
    };
    auto saved = [&] { return documentToNoteHtml(note.doc()); };
    // on its right edge: the cursor after it; pasted there, the words saved as words
    auto r = note.shown(2);
    QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, QPoint(int(r.right()) - 2, int(r.center().y())));
    REQUIRE(edit.textCursor().position() == 3);
    words("XY");
    edit.paste();
    CHECK(note.pictures().size() == 1);
    CHECK(saved().contains("<p>ab<img src=\"test:0\">XYcd</p>"));
    // with it picked (after it), and from Ctrl+Shift+V
    edit.pickPicture(2);
    edit.paste();
    CHECK(saved().contains("<img src=\"test:0\">XYXYcd</p>"));
    edit.pickPicture(2);
    note.key(Qt::Key_V, Qt::ControlModifier | Qt::ShiftModifier);
    CHECK(saved().contains("<img src=\"test:0\">XYXYXYcd</p>"));
    CHECK(note.pictures().size() == 1);
    // after a formula too
    edit.setHtml(noteHtmlForEditor("<p>a<span class=\"math\">$x$</span>b</p>", env.lib, note.doc()));
    edit.prepareDocument();
    note.caretAt(2);
    words("YZ");
    edit.paste();
    CHECK(saved().contains("<span class=\"math\">$x$</span>YZb</p>"));
}

TEST_CASE("notes: a picture in a table's cell is where it is drawn: a click picks it, no cursor is drawn beside it")
{
    app();
    PictureNote note({700, 600}, "<p>Line 1</p><p>Line 2</p><p>Line 3</p><p>Line 4</p>"
                                 "<table><tr><td><img src=\"test:0\"></td><td>B</td></tr></table><p>After</p>");
    auto& edit = note.edit;
    note.doc()->addResource(QTextDocument::ImageResource, QUrl("test:0"), filled(150, 100, Qt::red));
    note.doc()->markContentsDirty(0, note.doc()->characterCount());
    QApplication::processEvents();
    int at = note.pictures().at(0);
    auto r = note.shown(at);
    auto shot = edit.viewport()->grab().toImage();
    CHECK(similar(shot.pixelColor(r.center().toPoint()), Qt::red));  // (where it is drawn)
    CHECK(similar(shot.pixelColor(int(r.left()) + 2, int(r.top()) + 2), Qt::red));
    QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, r.center().toPoint());
    QApplication::processEvents();
    CHECK(edit.pickedPicture() == at);
    // the cursor after it: not drawn
    note.caretAt(at + 1);
    CHECK(edit.caretHidden());
    CHECK(!caretDrawn(edit));
}

TEST_CASE("notes: clicks at pictures: an input method's text written first, a selection dragged from an edge, a double click beside one")
{
    app();
    PictureNote note({900, 600});
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::blue)});
    QApplication::processEvents();
    auto a = note.shown(note.pictures().at(0)), b = note.shown(note.pictures().at(1));
    // composing (at the end of "Text"), then a click on a picture: nothing composed is left
    note.caretAt(4);
    QInputMethodEvent preedit("zhong", {});
    QApplication::sendEvent(&edit, &preedit);
    REQUIRE(!note.doc()->begin().layout()->preeditAreaText().isEmpty());
    QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, a.center().toPoint());
    CHECK(note.doc()->begin().layout()->preeditAreaText().isEmpty());
    CHECK(edit.pickedPicture() == note.pictures().at(0));
    // pressed on an edge and dragged: a selection, as from beside it
    QPoint from(int(a.right()) - 2, int(a.center().y())), to(int(b.right()) + 40, int(b.center().y()));
    QTest::mousePress(edit.viewport(), Qt::LeftButton, {}, from);
    QTest::mouseMove(edit.viewport(), to);
    QTest::mouseRelease(edit.viewport(), Qt::LeftButton, {}, to);
    CHECK(edit.textCursor().hasSelection());
    CHECK(edit.textCursor().selectionStart() == note.pictures().at(1));
    // one picked, a double click on its edge: the cursor beside it, none picked
    edit.pickPicture(note.pictures().at(1));
    QTest::mouseDClick(edit.viewport(), Qt::LeftButton, {}, QPoint(int(b.right()) - 2, int(b.center().y())));
    CHECK(edit.pickedPicture() == -1);
    CHECK(edit.textCursor().position() == note.pictures().at(1) + 1);
    // a Shift+click in the gap right before the one picked: no longer picked
    edit.pickPicture(note.pictures().at(1));
    QTest::mouseClick(edit.viewport(), Qt::LeftButton, Qt::ShiftModifier, QPoint(int((a.right() + b.left()) / 2), int(b.center().y())));
    CHECK(edit.pickedPicture() == -1);
    // beside a corner of the one picked (not on the corner drawn): the cursor there, not resizing
    edit.pickPicture(note.pictures().at(1));
    int steps = note.doc()->availableUndoSteps();
    QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, QPoint(int(b.right()) + 6, int(b.bottom()) - 3));
    CHECK(edit.pickedPicture() == -1);
    CHECK(edit.textCursor().position() == note.pictures().at(1) + 1);
    CHECK(note.doc()->availableUndoSteps() == steps);
}

TEST_CASE("notes: at pictures, formulas, Ctrl+Backspace and Undo keep out of their line")
{
    app();
    PictureNote note({900, 600});
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::blue)});
    QApplication::processEvents();
    auto pictures = [&] { return note.pictures(); };
    // a formula (Ctrl+M) beside them: on a line of its own
    note.caretAt(0);
    note.caretAt(pictures()[1] + 1);
    note.key(Qt::Key_M, Qt::ControlModifier);
    note.type("x^2");
    note.key(Qt::Key_Escape);
    CHECK(note.lines().mid(0, 2) == QStringList{"Text", "##"});
    CHECK(pictureRow(note.doc()->findBlock(pictures()[0])).size() == 2);
    // a caption, Ctrl+Backspace at its start: the picture picked, the caption not joined to it
    edit.pickPicture(pictures()[0]);
    note.click("pictureCaption");
    note.type("Cap");
    auto caption = note.doc()->findBlock(pictures()[0]).next();
    REQUIRE(caption.text() == "Cap");
    note.caretAt(caption.position());
    note.key(Qt::Key_Backspace, Qt::ControlModifier);
    CHECK(edit.pickedPicture() == pictures()[1]);
    CHECK(note.doc()->findBlock(pictures()[0]).next().text() == "Cap");
    // Ctrl+Delete at the end of the line above them: the first picked
    note.caretAt(4);
    note.key(Qt::Key_Delete, Qt::ControlModifier);
    CHECK(edit.pickedPicture() == pictures()[0]);
    CHECK(note.lines().at(0) == "Text");
    // Undo by its other keys (Alt+Backspace) beside them: undone, nothing picked
    if (QKeySequence::keyBindings(QKeySequence::Undo).contains(QKeySequence(Qt::ALT | Qt::Key_Backspace))) {
        note.caretAt(0);
        note.caretAt(pictures()[1] + 1);
        int before = note.doc()->availableUndoSteps();
        note.key(Qt::Key_Backspace, Qt::AltModifier);
        CHECK(edit.pickedPicture() == -1);
        CHECK(note.doc()->availableUndoSteps() == before - 1);
    }
}

TEST_CASE("notes: typing at pictures: its line and it one step to undo, with the format set for it; input methods")
{
    app();
    PictureNote note({900, 600});
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::blue)});
    QApplication::processEvents();
    int end = note.pictures().at(1) + 1;
    auto at = [&](int pos) {
        note.caretAt(0);
        note.caretAt(pos);
    };
    // bold set (as the note's Ctrl+B does), then typed: bold, on a line under them; one
    // undo: the line gone too
    at(end);
    QTextCharFormat bold;
    bold.setFontWeight(QFont::Bold);
    edit.mergeCurrentCharFormat(bold);
    note.type("x");
    CHECK(note.lines() == QStringList{"Text", "##", "x"});
    CHECK(note.doc()->lastBlock().begin().fragment().charFormat().fontWeight() == QFont::Bold);
    CHECK(!note.doc()->lastBlock().begin().fragment().charFormat().isImageFormat());
    edit.undo();
    CHECK(note.lines() == QStringList{"Text", "##"});
    // an emoji's two halves in one key: on a line under them too
    at(end);
    QKeyEvent emoji(QEvent::KeyPress, 0, Qt::NoModifier, QString::fromUtf8("😀"));
    QApplication::sendEvent(&edit, &emoji);
    CHECK(note.lines() == QStringList{"Text", "##", QString::fromUtf8("😀")});
    edit.undo();
    // an input method: composed, then written: one step to undo with its line
    at(end);
    QInputMethodEvent preedit("zhong", {});
    QApplication::sendEvent(&edit, &preedit);
    CHECK(note.lines() == QStringList{"Text", "##", ""});
    QInputMethodEvent commit;
    commit.setCommitString(QString::fromUtf8("中"));
    QApplication::sendEvent(&edit, &commit);
    CHECK(note.lines() == QStringList{"Text", "##", QString::fromUtf8("中")});
    edit.undo();
    CHECK(note.lines() == QStringList{"Text", "##"});
    // composed, then given up: no line left, the cursor back beside them
    at(end);
    QApplication::sendEvent(&edit, &preedit);
    QInputMethodEvent cancel;
    QApplication::sendEvent(&edit, &cancel);
    CHECK(note.lines() == QStringList{"Text", "##"});
    CHECK(edit.textCursor().position() == end);
    // written, replacing what is before it (as some input methods do): not into their line
    at(end);
    QInputMethodEvent replacing;
    replacing.setCommitString(QString::fromUtf8("é"), -1, 1);
    QApplication::sendEvent(&edit, &replacing);
    CHECK(note.lines() == QStringList{"Text", "##", QString::fromUtf8("é")});
    CHECK(pictureRow(note.doc()->findBlock(note.pictures().at(0))).size() == 2);
}

TEST_CASE("notes: pictures pasted into a line of pictures keep its height; undone and redone, the note stays where it was")
{
    app();
    QString html;
    for (int i = 0; i < 60; ++i)
        html += QString("<p>Line %1</p>").arg(i);
    PictureNote note({700, 400}, html);
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::blue)});
    edit.pickPicture(note.pictures().at(0));
    note.click("pictureMedium");  // (the row 360 high)
    QApplication::processEvents();
    qreal height = note.storedSize(note.pictures().at(0)).height();
    REQUIRE(height == 360);
    auto* picture = new QMimeData;
    picture->setImageData(filled(100, 100, Qt::green));
    QApplication::clipboard()->setMimeData(picture);
    note.caretAt(0);
    note.caretAt(note.pictures().at(0));  // (at the start of the row)
    edit.paste();
    QApplication::processEvents();
    for (int p : note.pictures())
        CHECK(note.storedSize(p).height() == height);
    auto bottom = [&] { return edit.verticalScrollBar()->value() > edit.verticalScrollBar()->maximum() / 2; };
    CHECK(bottom());
    edit.undo();
    QApplication::processEvents();
    CHECK(bottom());
    edit.redo();
    QApplication::processEvents();
    CHECK(bottom());
    CHECK(edit.textCursor().blockNumber() > 50);
    CHECK(note.pictures().size() == 3);
}

TEST_CASE("notes: pasted at pictures: into a caption, under it; links not swallowed; an empty clipboard adds nothing")
{
    app();
    PictureNote note({900, 600});
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red)});
    note.click("pictureCaption");
    note.type("Cap");
    // a picture pasted in the caption: under it, the caption whole
    note.caretAt(note.doc()->lastBlock().position() + 1);  // "C|ap"
    auto* picture = new QMimeData;
    picture->setImageData(filled(100, 100, Qt::green));
    QApplication::clipboard()->setMimeData(picture);
    edit.paste();
    CHECK(note.lines() == QStringList{"Text", "#", "Cap", "#"});
    CHECK(note.doc()->begin().next().next().blockFormat().hasProperty(kCaptionProperty));
    CHECK(!note.doc()->lastBlock().blockFormat().hasProperty(kCaptionProperty));
    // text pasted at them: on a line of its own, it and its line one step to undo
    auto* words = new QMimeData;
    words->setText("words");
    QApplication::clipboard()->setMimeData(words);
    note.caretAt(0);
    note.caretAt(note.pictures().at(1) + 1);
    auto lines = note.lines();
    edit.paste();
    CHECK(note.lines() == lines + QStringList{"words"});
    edit.undo();
    CHECK(note.lines() == lines);
    // a link (an address, not a picture file): its text
    auto* link = new QMimeData;
    link->setUrls({QUrl("https://example.org/page")});
    link->setText("https://example.org/page");
    QApplication::clipboard()->setMimeData(link);
    note.caretAt(4);  // ("Text|")
    edit.paste();
    CHECK(note.lines().at(0) == "Texthttps://example.org/page");
    // Ctrl+Shift+V with no text: nothing, no line made
    auto* none = new QMimeData;
    none->setImageData(filled(10, 10, Qt::black));
    QApplication::clipboard()->setMimeData(none);
    edit.pickPicture(note.pictures().at(0));
    auto before = note.lines();
    note.key(Qt::Key_V, Qt::ControlModifier | Qt::ShiftModifier);
    CHECK(note.lines() == before);
}

TEST_CASE("notes: the only picture of a note, with its caption, deleted: no caption left; read-only switched back")
{
    app();
    PictureNote note({700, 500}, "<p><img src=\"test:0\"></p>");
    auto& edit = note.edit;
    note.doc()->addResource(QTextDocument::ImageResource, QUrl("test:0"), filled(120, 80, Qt::red));
    note.doc()->markContentsDirty(0, note.doc()->characterCount());
    QApplication::processEvents();
    edit.pickPicture(0);
    note.click("pictureCaption");
    note.type("Cap");
    REQUIRE(note.lines() == QStringList{"#", "Cap"});
    edit.pickPicture(0);
    note.key(Qt::Key_Delete);
    REQUIRE(note.doc()->blockCount() == 1);
    CHECK(!note.doc()->begin().blockFormat().hasProperty(kCaptionProperty));
    note.type("plain");
    CHECK(documentToNoteHtml(note.doc()).contains("<p>plain</p>"));

    // the cursor in a line of pictures, read-only and back: hidden again
    edit.setHtml("<p><img src=\"test:0\"></p>");
    note.caretAt(1);
    REQUIRE(edit.caretHidden());
    edit.setReadOnly(true);
    CHECK(!edit.caretHidden());
    edit.setReadOnly(false);
    QApplication::processEvents();
    CHECK(edit.caretHidden());
    CHECK(!caretDrawn(edit));
}

TEST_CASE("notes: pictures copied from another note are this note's own copies")
{
    app();
    Env env;
    auto first = env.library.createNote(env.lib, "<div data-schema-version=\"9\"><p>One</p></div>");
    auto second = env.library.createNote(env.lib, "<div data-schema-version=\"9\"><p>Two</p></div>");
    NoteEditor from, into;
    for (auto* editor : {&from, &into}) {
        editor->resize(700, 500);
        editor->show();
    }
    from.setNote(env.lib, qs(jstr(first, "key")));
    into.setNote(env.lib, qs(jstr(second, "key")));
    QApplication::processEvents();
    auto* edit = from.findChild<NoteTextEdit*>();
    edit->moveCursor(QTextCursor::End);
    edit->insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::blue)});
    from.flush();
    // the row copied (both pictures)
    auto row = edit->document()->lastBlock();
    QTextCursor both(edit->document());
    both.setPosition(row.position());
    both.setPosition(row.position() + 2, QTextCursor::KeepAnchor);
    edit->setTextCursor(both);
    edit->copy();
    auto* target = into.findChild<NoteTextEdit*>();
    target->setFocus();
    target->moveCursor(QTextCursor::End);
    target->paste();
    into.flush();
    auto pasted = pictureRow(target->document()->lastBlock());
    REQUIRE(pasted.size() == 2);
    QStringList names;
    for (int p : pasted) {
        QTextCursor c(target->document());
        c.setPosition(p);
        c.setPosition(p + 1, QTextCursor::KeepAnchor);
        auto name = c.charFormat().toImageFormat().name();
        names << name;
        CHECK(target->document()->resource(QTextDocument::ImageResource, QUrl(name)).isValid());  // (shown)
    }
    // the second note's own attachments, not the first's
    auto ownKeys = env.library.children(env.lib, jstr(second, "key"), "attachment");
    CHECK(ownKeys.size() == 2);
    for (auto& name : names) {
        auto att = env.library.item(env.lib, ss(name.mid(11)));
        REQUIRE(att);
        CHECK(jstr(*att, "parentItem") == jstr(second, "key"));
    }
}

TEST_CASE("notes: typed or pasted under pictures in a long note, the view stays at it")
{
    app();
    QString html;
    for (int i = 0; i < 40; ++i)
        html += QString("<p>Line %1</p>").arg(i);
    PictureNote note({700, 400}, html);
    auto& edit = note.edit;
    note.caretAt(note.doc()->findBlockByNumber(20).position());
    edit.insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::blue)});  // (in the middle)
    QApplication::processEvents();
    int end = note.pictures().at(1) + 1;
    auto visible = [&] {
        auto r = edit.cursorRect();
        return edit.verticalScrollBar()->value() > 0 && r.top() >= 0 && r.bottom() <= edit.viewport()->height();
    };
    note.caretAt(0);
    note.caretAt(end);
    note.type("x");
    CHECK(visible());
    edit.undo();
    auto* words = new QMimeData;
    words->setText("pasted");
    QApplication::clipboard()->setMimeData(words);
    note.caretAt(0);
    note.caretAt(end);
    edit.paste();  // (as from the context menu)
    QApplication::processEvents();
    CHECK(visible());
    edit.undo();
    note.caretAt(0);
    note.caretAt(end);
    note.key(Qt::Key_V, Qt::ControlModifier | Qt::ShiftModifier);
    CHECK(visible());
}

TEST_CASE("notes: an input method's composition dropped or left behind does not reach a line of pictures later")
{
    app();
    PictureNote note({900, 600}, "<p>Text</p>");
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::blue)});
    QApplication::processEvents();
    auto at = [&](int pos) {
        note.caretAt(0);
        note.caretAt(pos);
    };
    auto rowIntact = [&] { return pictureRow(note.doc()->findBlock(note.pictures().at(0))).size() == 2; };
    // composed beside them (a line made under them), then a click on a picture (no input
    // method to write it: dropped)
    at(note.pictures().at(1) + 1);
    QInputMethodEvent preedit("zhong", {});
    QApplication::sendEvent(&edit, &preedit);
    auto a = note.shown(note.pictures().at(0));
    QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, a.center().toPoint());
    // then composed and written beside them again: on a line of its own
    at(note.pictures().at(1) + 1);
    QApplication::sendEvent(&edit, &preedit);
    QInputMethodEvent commit;
    commit.setCommitString(QString::fromUtf8("国"));
    QApplication::sendEvent(&edit, &commit);
    CHECK(rowIntact());
    CHECK(note.lines().contains(QString::fromUtf8("国")));
    // composing when the note is opened again: the new note's pictures not reached either
    at(note.pictures().at(1) + 1);
    QApplication::sendEvent(&edit, &preedit);
    note.doc()->addResource(QTextDocument::ImageResource, QUrl("test:9"), filled(100, 100, Qt::green));
    edit.setHtml("<p>Other</p><p><img src=\"test:9\"></p>");
    QApplication::processEvents();
    at(note.pictures().at(0) + 1);
    QApplication::sendEvent(&edit, &preedit);
    QApplication::sendEvent(&edit, &commit);
    CHECK(note.lines() == QStringList{"Other", "#", QString::fromUtf8("国")});
    // given up after an undo had something to redo: no empty line to redo afterwards
    note.type("");
    at(note.pictures().at(0) + 1);
    QApplication::sendEvent(&edit, &preedit);
    QInputMethodEvent cancel;
    QApplication::sendEvent(&edit, &cancel);
    CHECK(!note.doc()->isRedoAvailable());
}

TEST_CASE("notes: an input method's replacement beside a picture picked replaces text, not the picture")
{
    app();
    PictureNote note({700, 500}, "<p>ab<img src=\"test:0\">cd</p>");
    auto& edit = note.edit;
    note.doc()->addResource(QTextDocument::ImageResource, QUrl("test:0"), filled(120, 80, Qt::red));
    note.doc()->markContentsDirty(0, note.doc()->characterCount());
    QApplication::processEvents();
    edit.pickPicture(2);
    QInputMethodEvent replacing;  // (as the input method saw it: the cursor before the picture)
    replacing.setCommitString(QString::fromUtf8("é"), -1, 1);
    QApplication::sendEvent(&edit, &replacing);
    CHECK(note.pictures().size() == 1);
    CHECK(note.lines() == QStringList{QString::fromUtf8("aé#cd")});
}

TEST_CASE("notes: a formula made at pictures (Ctrl+M) is one step to undo with its line; Ctrl and a keypad key type there too")
{
    app();
    PictureNote note({900, 600}, "<p>Text</p><p>After</p>");
    auto& edit = note.edit;
    note.caretAt(4);
    edit.insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::blue)});
    QApplication::processEvents();
    REQUIRE(note.lines() == QStringList{"Text", "##", "After"});
    note.caretAt(0);
    note.caretAt(note.pictures().at(1) + 1);
    note.key(Qt::Key_M, Qt::ControlModifier);
    note.type("x");
    note.key(Qt::Key_Escape);
    CHECK(note.lines() == QStringList{"Text", "##", "#", "After"});
    edit.undo();
    CHECK(note.lines() == QStringList{"Text", "##", "After"});
    // Ctrl with a keypad key (its text typed, as Qt does): on a line of its own too
    note.caretAt(0);
    note.caretAt(note.pictures().at(1) + 1);
    QKeyEvent keypad(QEvent::KeyPress, Qt::Key_9, Qt::ControlModifier | Qt::KeypadModifier, "9");
    QApplication::sendEvent(&edit, &keypad);
    CHECK(note.lines() == QStringList{"Text", "##", "9", "After"});
}

TEST_CASE("notes: right to left, and at a wrapped line's end, pictures are where they are drawn")
{
    app();
    PictureNote note({700, 500}, QString::fromUtf8("<p dir=\"rtl\">שלום <img src=\"test:0\"> עולם</p>"));
    auto& edit = note.edit;
    note.doc()->addResource(QTextDocument::ImageResource, QUrl("test:0"), filled(100, 60, Qt::red));
    note.doc()->markContentsDirty(0, note.doc()->characterCount());
    QApplication::processEvents();
    int at = note.pictures().at(0);
    auto r = note.shown(at);
    auto shot = edit.viewport()->grab().toImage();
    CHECK(similar(shot.pixelColor(r.center().toPoint()), Qt::red));
    CHECK(similar(shot.pixelColor(int(r.left()) + 2, int(r.center().y())), Qt::red));
    CHECK(similar(shot.pixelColor(int(r.right()) - 2, int(r.center().y())), Qt::red));
    QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, r.center().toPoint());
    CHECK(edit.pickedPicture() == at);

    // the last on a wrapped line, its right edge clicked: the cursor after it
    QString words;
    for (int i = 0; i < 60; ++i)
        words += QString::fromUtf8("字");
    edit.setHtml("<p>" + words.left(20) + "<img src=\"test:0\">" + words + "</p>");
    edit.resize(300, 500);
    QApplication::processEvents();
    at = note.pictures().at(0);
    r = note.shown(at);
    QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, QPoint(int(r.right()) - 2, int(r.center().y())));
    CHECK(edit.pickedPicture() == -1);
    CHECK(edit.textCursor().position() == at + 1);
}

TEST_CASE("notes: Esc while a corner is dragged: the picture shown as it is when let go")
{
    app();
    PictureNote note;
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red)});
    QApplication::processEvents();
    int at = note.pictures().at(0);
    auto r = note.shown(at);
    auto corner = r.bottomRight().toPoint();
    QTest::mousePress(edit.viewport(), Qt::LeftButton, {}, corner);
    QTest::mouseMove(edit.viewport(), corner + QPoint(0, 80));
    note.key(Qt::Key_Escape);
    QTest::mouseRelease(edit.viewport(), Qt::LeftButton, {}, corner + QPoint(0, 80));
    QApplication::processEvents();
    CHECK(note.shown(at) == r);
}

TEST_CASE("notes: dragged over pictures, text is marked where its line will be")
{
    app();
    PictureNote note({900, 600});
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::yellow)});
    note.caretAt(0);
    auto a = note.shown(note.pictures().at(0)), b = note.shown(note.pictures().at(1));
    QPoint gap(int((a.right() + b.left()) / 2), int(a.center().y()));
    QMimeData mime;
    mime.setText("dropped");
    QDragEnterEvent enter(gap, Qt::CopyAction, &mime, Qt::LeftButton, {});
    QApplication::sendEvent(edit.viewport(), &enter);
    QDragMoveEvent move(gap, Qt::CopyAction, &mime, Qt::LeftButton, {});
    QApplication::sendEvent(edit.viewport(), &move);
    QApplication::processEvents();
    auto shot = edit.viewport()->grab().toImage();
    auto accent = edit.palette().color(QPalette::Highlight);
    bool between = false, under = false;
    for (int x = int(a.right()); x <= int(b.left()); ++x)
        between = between || similar(shot.pixelColor(x, gap.y()), accent);
    for (int y = int(b.bottom()); y <= int(b.bottom()) + 8; ++y)
        under = under || similar(shot.pixelColor(int(a.center().x()), y), accent);
    CHECK(!between);  // (it does not go between them)
    CHECK(under);     // (a line of its own under them)
    QDropEvent drop(QPointF(gap), Qt::CopyAction, &mime, Qt::LeftButton, {});
    QApplication::sendEvent(edit.viewport(), &drop);
    CHECK(note.lines() == QStringList{"Text", "##", "dropped"});
}

TEST_CASE("notes: plain text pasted over a selection next to a picture or formula is text")
{
    app();
    Env env;
    PictureNote note;
    auto& edit = note.edit;
    edit.setHtml(noteHtmlForEditor("<p>Then <span class=\"math\">$x^2$</span> grows</p>", env.lib, note.doc()));
    edit.prepareDocument();
    QApplication::processEvents();
    QTextCursor then(note.doc());
    then.setPosition(0);
    then.setPosition(5, QTextCursor::KeepAnchor);  // "Then "
    edit.setTextCursor(then);
    auto* words = new QMimeData;
    words->setData("text/plain", "So ");
    QApplication::clipboard()->setMimeData(words);
    edit.paste();
    CHECK(documentToNoteHtml(note.doc()).contains("<p>So <span class=\"math\">$x^2$</span> grows</p>"));
}

TEST_CASE("notes: pictures put into a line of pictures not downloaded yet keep their size")
{
    app();
    PictureNote note({900, 600}, "<p>Text</p><p><img src=\"missing:1\"></p>");
    auto& edit = note.edit;
    note.caretAt(note.doc()->lastBlock().position() + 1);
    edit.insertPictures({filled(300, 200, Qt::red)});
    QApplication::processEvents();
    auto pictures = note.pictures();
    REQUIRE(pictures.size() == 2);
    CHECK(note.shown(pictures[1]).height() == doctest::Approx(200));
}

TEST_CASE("notes: copied with its picture, a caption is a caption; its words copied alone are plain text")
{
    app();
    Env env;
    PictureNote note;
    auto& edit = note.edit;
    note.doc()->addResource(QTextDocument::ImageResource, QUrl("test:0"), filled(120, 80, Qt::red));
    edit.setHtml(noteHtmlForEditor("<div data-schema-version=\"9\"><p><img src=\"test:0\"></p><p class=\"caption\">Figure 1</p>"
                                   "<p>Below</p></div>",
                                   env.lib, note.doc()));
    edit.prepareDocument();
    QApplication::processEvents();
    // the picture and its caption, copied and pasted on the line below
    QTextCursor both(note.doc());
    both.setPosition(0);
    both.setPosition(note.doc()->begin().next().position() + 8, QTextCursor::KeepAnchor);
    edit.setTextCursor(both);
    edit.copy();
    note.caretAt(note.doc()->lastBlock().position() + 5);  // ("Below|")
    note.key(Qt::Key_Return);
    edit.paste();
    auto html = documentToNoteHtml(note.doc());
    CHECK(html.count("<p class=\"caption\">Figure 1</p>") == 2);
    CHECK(!html.contains("#888888"));
    // a word of it, pasted in a paragraph: no caption's gray
    QTextCursor word(note.doc());
    word.setPosition(note.doc()->begin().next().position());
    word.setPosition(note.doc()->begin().next().position() + 6, QTextCursor::KeepAnchor);  // "Figure"
    edit.setTextCursor(word);
    edit.copy();
    note.caretAt(note.doc()->findBlockByNumber(2).position() + 5);  // ("Below|")
    edit.paste();
    html = documentToNoteHtml(note.doc());
    CHECK(html.contains("<p>BelowFigure</p>"));
    CHECK(!html.contains("#888888"));
}

TEST_CASE("notes: lines pasted into a caption: the first in it, the others paragraphs")
{
    app();
    PictureNote note;
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red)});
    note.click("pictureCaption");
    note.type("Cap");
    auto* lines = new QMimeData;
    lines->setData("text/plain", "one\ntwo");
    QApplication::clipboard()->setMimeData(lines);
    edit.paste();
    auto html = documentToNoteHtml(note.doc());
    CHECK(html.contains("<p class=\"caption\">Capone</p><p>two</p>"));
    edit.undo();
    note.key(Qt::Key_V, Qt::ControlModifier | Qt::ShiftModifier);
    html = documentToNoteHtml(note.doc());
    CHECK(html.contains("<p class=\"caption\">Capone</p><p>two</p>"));
}

TEST_CASE("notes: pasted at pictures: nothing to paste, no line; a formula being typed done first; files that are no pictures as text")
{
    app();
    TempDir dir;
    PictureNote note({900, 600});
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red)});
    QApplication::processEvents();
    auto before = note.lines();
    auto* empty = new QMimeData;
    empty->setData("text/plain", "");
    QApplication::clipboard()->setMimeData(empty);
    note.caretAt(0);
    note.caretAt(note.pictures().at(0) + 1);
    edit.paste();
    CHECK(note.lines() == before);
    // a picture pasted while a formula is typed: the formula done, no "$$" left
    note.caretAt(4);  // ("Text|")
    note.key(Qt::Key_M, Qt::ControlModifier);
    note.type("y");
    auto* picture = new QMimeData;
    picture->setImageData(filled(50, 50, Qt::green));
    QApplication::clipboard()->setMimeData(picture);
    edit.paste();
    edit.clearFocus();
    QApplication::processEvents();
    CHECK(!documentToNoteHtml(note.doc()).contains("$$"));
    CHECK(documentToNoteHtml(note.doc()).contains("$y$"));
    // a picture file that cannot be read: its address, as other files
    std::ofstream(qpath(dir.path / "broken.png").toStdString()) << "\x89PNG\r\n";
    auto* broken = new QMimeData;
    broken->setUrls({QUrl::fromLocalFile(qpath(dir.path / "broken.png"))});
    QApplication::clipboard()->setMimeData(broken);
    note.caretAt(4);
    auto pictures = note.pictures().size();
    edit.paste();
    CHECK(note.pictures().size() == pictures);
    CHECK(note.doc()->toPlainText().contains("broken.png"));
}

TEST_CASE("notes: Add to Note: a paragraph after headings and lists, a quote kept, nothing in a note that cannot be changed")
{
    app();
    Env env;
    auto note = env.library.createNote(env.lib, "<div data-schema-version=\"9\"><h1>Heading</h1></div>");
    NoteEditor editor;
    editor.resize(700, 500);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    QApplication::processEvents();
    auto* edit = editor.findChild<NoteTextEdit*>();
    editor.appendHtml("<p>“A” (Doe, 2020)</p>");
    auto html = documentToNoteHtml(edit->document());
    CHECK(html.contains("<h1>Heading</h1><p>“A” (Doe, 2020)</p>"));
    editor.appendHtml("<blockquote><p>“quoted”</p></blockquote>");
    html = documentToNoteHtml(edit->document());
    CHECK(html.contains("<blockquote><p>“quoted”</p></blockquote>"));
    // with a formula being typed: done, and what is added kept
    edit->setFocus();
    edit->moveCursor(QTextCursor::End);
    edit->insertMath(false);
    QTest::keyClicks(edit, "z");
    editor.appendHtml("<p>after the formula</p>");
    html = documentToNoteHtml(edit->document());
    CHECK(html.contains("$z$"));
    CHECK(html.contains("after the formula"));
    // read only: nothing added, nothing saved
    edit->setReadOnly(true);
    editor.appendHtml("<p>never</p>");
    editor.flush();
    CHECK(!documentToNoteHtml(edit->document()).contains("never"));
}

TEST_CASE("notes: a picture copied with its caption goes on lines of its own; the line it is pasted in stays itself")
{
    app();
    Env env;
    PictureNote note;
    auto& edit = note.edit;
    note.doc()->addResource(QTextDocument::ImageResource, QUrl("test:0"), filled(120, 80, Qt::red));
    QString body = "<p><img src=\"test:0\"></p><p class=\"caption\">Cap</p><p>Hello world</p>";
    for (int at : {6, 0, 11}) {  // ("Hello |world", "|Hello world", "Hello world|")
        edit.setHtml(noteHtmlForEditor("<div data-schema-version=\"9\">" + body + "</div>", env.lib, note.doc()));
        edit.prepareDocument();
        QApplication::processEvents();
        QTextCursor figure(note.doc());
        figure.setPosition(0);
        figure.setPosition(note.doc()->begin().next().position() + 3, QTextCursor::KeepAnchor);
        edit.setTextCursor(figure);
        edit.copy();
        note.caretAt(note.doc()->lastBlock().position() + at);
        edit.paste();
        auto html = documentToNoteHtml(note.doc());
        CAPTURE(at);
        CAPTURE(html.toStdString());
        CHECK(html.count("<p class=\"caption\">Cap</p>") == 2);
        CHECK(!html.contains("CapHello"));
        CHECK(!html.contains("Capworld"));
        CHECK(!html.contains("Hello world<img"));
        CHECK(!html.contains("Hello <img"));
    }
}

TEST_CASE("notes: pictures copied in a note and pasted while a formula is typed go after it")
{
    app();
    PictureNote note({900, 600});
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::blue)});
    QApplication::processEvents();
    auto row = note.doc()->findBlock(note.pictures().at(0));
    QTextCursor both(note.doc());
    both.setPosition(row.position());
    both.setPosition(row.position() + 2, QTextCursor::KeepAnchor);
    edit.setTextCursor(both);
    edit.copy();
    note.caretAt(4);  // ("Text|")
    note.key(Qt::Key_M, Qt::ControlModifier);
    note.type("y");
    edit.paste();
    edit.clearFocus();
    QApplication::processEvents();
    auto html = documentToNoteHtml(note.doc());
    CHECK(html.contains("<span class=\"math\">$y$</span>"));
    CHECK(!html.contains("[image]"));
    CHECK(note.pictures().size() == 4);
}

TEST_CASE("notes: copies carry captions and formulas' colours; an empty caption is not copied; lines pasted over a caption")
{
    app();
    Env env;
    PictureNote note;
    auto& edit = note.edit;
    note.doc()->addResource(QTextDocument::ImageResource, QUrl("test:0"), filled(120, 80, Qt::red));
    auto open = [&](const QString& body) {
        edit.setHtml(noteHtmlForEditor("<div data-schema-version=\"9\">" + body + "</div>", env.lib, note.doc()));
        edit.prepareDocument();
        QApplication::processEvents();
    };
    // a red formula copied and pasted: still red
    open("<p>See <span style=\"color: #ff0000\"><span class=\"math\">$x$</span></span> end</p><p>Here</p>");
    QTextCursor line(note.doc());
    line.setPosition(0);
    line.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    edit.setTextCursor(line);
    edit.copy();
    note.caretAt(note.doc()->lastBlock().position() + 4);
    edit.paste();
    CHECK(documentToNoteHtml(note.doc()).count("<span style=\"color: #ff0000\"><span class=\"math\">$x$</span></span>") == 2);
    // a picture with an empty caption, copied with the line under it: no gray line pasted
    open("<p><img src=\"test:0\"></p><p>Under</p><p>Target</p>");
    edit.pickPicture(0);
    note.click("pictureCaption");  // (left empty)
    QTextCursor three(note.doc());
    three.setPosition(0);
    three.setPosition(note.doc()->findBlockByNumber(2).position() + 5, QTextCursor::KeepAnchor);  // (to "Under")
    edit.setTextCursor(three);
    edit.copy();
    note.caretAt(note.doc()->lastBlock().position() + 6);  // ("Target|")
    note.key(Qt::Key_Return);
    edit.paste();
    note.type("typed");
    CHECK(!documentToNoteHtml(note.doc()).contains("#888888"));
    // two lines pasted over a selection dragged down out of a caption: the second a paragraph
    open("<p><img src=\"test:0\"></p><p class=\"caption\">Figure one</p><p>Below here</p>");
    auto caption = note.doc()->findBlockByNumber(1);
    QTextCursor down(note.doc());
    down.setPosition(caption.position() + 6);                                      // "Figure|"
    down.setPosition(caption.next().position() + 5, QTextCursor::KeepAnchor);      // to "Below|"
    edit.setTextCursor(down);
    auto* lines = new QMimeData;
    lines->setData("text/plain", "one\ntwo");
    QApplication::clipboard()->setMimeData(lines);
    edit.paste();
    auto html = documentToNoteHtml(note.doc());
    CHECK(html.contains("<p class=\"caption\">Figureone</p><p>two here</p>"));
    // LaTeX pasted into an empty caption: a caption still
    open("<p><img src=\"test:0\"></p><p>After</p>");
    edit.pickPicture(0);
    note.click("pictureCaption");
    auto* latex = new QMimeData;
    latex->setData("text/plain", "Figure 1: $\\alpha$-helix");
    QApplication::clipboard()->setMimeData(latex);
    edit.paste();
    CHECK(documentToNoteHtml(note.doc()).contains("<p class=\"caption\">Figure 1: <span class=\"math\">$\\alpha$</span>-helix</p>"));
}

TEST_CASE("notes: at a captioned line of pictures, undone or given up, the cursor is beside them again (not in the caption)")
{
    app();
    PictureNote note({900, 600});
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::blue)});
    note.click("pictureCaption");
    note.type("Cap");
    int end = note.pictures().at(1) + 1;
    note.caretAt(0);
    note.caretAt(end);
    note.type("x");
    edit.undo();
    CHECK(edit.textCursor().position() == end);
    QInputMethodEvent preedit("zhong", {});
    QApplication::sendEvent(&edit, &preedit);
    QInputMethodEvent cancel;
    QApplication::sendEvent(&edit, &cancel);
    CHECK(edit.textCursor().position() == end);
    note.type("y");
    CHECK(note.doc()->findBlock(end).next().text() == "Cap");  // (the caption as it was)
}

TEST_CASE("notes: Ctrl+M over a selection with a picture keeps the picture; Delete while a corner is dragged waits")
{
    app();
    PictureNote note({900, 600});
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red), filled(200, 200, Qt::blue)});
    QApplication::processEvents();
    note.caretAt(0);
    note.caretAt(note.pictures().at(0));
    note.key(Qt::Key_Right, Qt::ShiftModifier);  // (the first selected, as text)
    note.key(Qt::Key_M, Qt::ControlModifier);
    note.key(Qt::Key_Escape);
    CHECK(note.pictures().size() == 2);
    CHECK(!documentToNoteHtml(note.doc()).contains(QChar::ObjectReplacementCharacter));
    // a corner dragged, Delete pressed: nothing deleted; let go: that picture's row resized
    edit.pickPicture(note.pictures().at(1));
    QApplication::processEvents();
    auto b = note.shown(note.pictures().at(1));
    auto corner = b.bottomRight().toPoint();
    QTest::mousePress(edit.viewport(), Qt::LeftButton, {}, corner);
    QTest::mouseMove(edit.viewport(), corner - QPoint(0, 50));
    note.key(Qt::Key_Delete);
    QTest::mouseRelease(edit.viewport(), Qt::LeftButton, {}, corner - QPoint(0, 50));
    QApplication::processEvents();
    CHECK(note.pictures().size() == 2);
    CHECK(note.shown(note.pictures().at(1)).height() == doctest::Approx(b.height() - 50));
}

TEST_CASE("notes: pasted from elsewhere in dark mode, a link's own colour is not kept; Add to Note's first paragraph as close as the others")
{
    app();
    Env env;
    PictureNote note;
    auto& edit = note.edit;
    auto dark = edit.palette();
    dark.setColor(QPalette::Base, QColor(30, 30, 30));
    dark.setColor(QPalette::Text, QColor(230, 230, 230));
    edit.setPalette(dark);
    edit.setHtml("<p>Text</p>");
    auto* web = new QMimeData;
    web->setHtml("<a href=\"https://example.org/\" style=\"color: #0645ad\">link</a>");
    QApplication::clipboard()->setMimeData(web);
    edit.moveCursor(QTextCursor::End);
    edit.paste();
    auto html = documentToNoteHtml(note.doc());
    CHECK(html.contains("<a href=\"https://example.org/\">link</a>"));
    CHECK(!html.contains("#0645ad"));
    auto link = note.doc()->find("link");
    REQUIRE(link.charFormat().isAnchor());
    CHECK(link.charFormat().foreground().color() == edit.palette().link().color());  // (as in a note opened)

    auto added = env.library.createNote(env.lib, "<div data-schema-version=\"9\"><p>Text</p></div>");
    NoteEditor editor;
    editor.resize(700, 500);
    editor.show();
    editor.setNote(env.lib, qs(jstr(added, "key")));
    QApplication::processEvents();
    editor.appendHtml("<p>“A” (Doe, 2020)</p><p>comment</p>");
    auto* text = editor.findChild<NoteTextEdit*>();
    auto block = text->document()->lastBlock().previous();
    REQUIRE(block.text() == "“A” (Doe, 2020)");
    CHECK(block.blockFormat().topMargin() == 0);
    CHECK(block.blockFormat().bottomMargin() == 0);
}

TEST_CASE("notes: a tooltip in a synced note's text is shown as text, its <img> not read; links follow the theme")
{
    app();
    TempDir tmp;
    auto picture = tmp.path / "big.png";
    QImage big(600, 400, QImage::Format_RGB32);
    big.fill(Qt::red);
    REQUIRE(big.save(qpath(picture)));
    NoteTextEdit edit;
    edit.resize(500, 300);
    edit.show();
    auto img = ("<img src=\"" + qpath(picture) + "\">").toHtmlEscaped();
    edit.setHtml("<p><span title=\"" + img + "\">Hover here</span> and <a href=\"https://x.org/\">a link</a></p>");
    QApplication::processEvents();
    auto at = edit.cursorRect(edit.document()->find("ver here")).center();
    QHelpEvent help(QEvent::ToolTip, at, edit.viewport()->mapToGlobal(at));
    QApplication::sendEvent(edit.viewport(), &help);
    QApplication::processEvents();
    CHECK(QToolTip::isVisible());
    CHECK(QToolTip::text().contains("&lt;img"));  // (as text)
    for (auto* w : QApplication::topLevelWidgets())
        if (QString(w->metaObject()->className()) == "QTipLabel" && w->isVisible())
            CHECK(w->height() < 200);  // (not the picture, read from its file: 600 x 400)
    QToolTip::hideText();

    // a link: the theme's link colour, in a dark one and back in the light one
    auto link = [&] { return edit.document()->find("a link").charFormat().foreground().color(); };
    auto light = edit.palette(), dark = light;
    dark.setColor(QPalette::Base, QColor(0x1b, 0x1e, 0x20));
    dark.setColor(QPalette::Text, QColor(0xfc, 0xfc, 0xfc));
    dark.setColor(QPalette::Link, QColor(0x1d, 0x99, 0xf3));
    light.setColor(QPalette::Link, QColor(0x29, 0x80, 0xb9));
    edit.setPalette(light);
    CHECK(link() == QColor(0x29, 0x80, 0xb9));
    edit.setPalette(dark);
    CHECK(link() == QColor(0x1d, 0x99, 0xf3));
    edit.setPalette(light);
    CHECK(link() == QColor(0x29, 0x80, 0xb9));
    // a link made over text whose colour is hidden for contrast: saved without that colour
    QTextCursor c(edit.document());
    c.movePosition(QTextCursor::End);
    QTextCharFormat f;
    f.setAnchor(true);
    f.setAnchorHref("https://y.org/");
    f.setProperty(kOriginalForegroundProperty, QColor(0x20, 0x20, 0x20));
    c.insertText(" another", f);
    auto html = documentToNoteHtml(edit.document());
    CHECK(html.contains("<a href=\"https://y.org/\">"));
    CHECK(!html.contains("#202020"));
}

TEST_CASE("notes: a caption's gray is not saved as its text's colour in a dark theme it is hidden in")
{
    app();
    PictureNote note;
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red)});
    note.click("pictureCaption");
    note.type("Fig. 1");
    auto saved = [&] { return documentToNoteHtml(note.doc()).toStdString(); };
    REQUIRE(saved().find("<p class=\"caption\">Fig. 1</p>") != std::string::npos);
    // Dracula's, Nord's, Arc-Dark's: dark enough for the gray to be hidden as too near to read
    for (auto base : {QColor("#282a36"), QColor("#2e3440"), QColor("#383c4a")}) {
        auto dark = edit.palette();
        dark.setColor(QPalette::Base, base);
        dark.setColor(QPalette::Text, QColor("#f8f8f2"));
        edit.setPalette(dark);
        QApplication::processEvents();
        CAPTURE(base.name().toStdString());
        CAPTURE(saved());
        CHECK(saved().find("<p class=\"caption\">Fig. 1</p>") != std::string::npos);
    }
}

TEST_CASE("notes: LaTeX pasted into an empty caption looks as it is saved: a caption's text, a formula alone too")
{
    app();
    PictureNote note;
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red)});
    note.click("pictureCaption");
    auto* latex = new QMimeData;
    latex->setData("text/plain", "Figure 1: $\\alpha$-helix");
    QApplication::clipboard()->setMimeData(latex);
    edit.paste();
    auto caption = note.doc()->lastBlock();
    REQUIRE(caption.blockFormat().hasProperty(kCaptionProperty));
    CHECK(caption.begin().fragment().charFormat().foreground().color() == kCaptionGray);
    edit.undo();
    auto* display = new QMimeData;
    display->setData("text/plain", "$$E=mc^2$$");
    QApplication::clipboard()->setMimeData(display);
    note.caretAt(note.doc()->lastBlock().position());
    edit.paste();
    INFO(documentToNoteHtml(note.doc()).toStdString());
    CHECK(documentToNoteHtml(note.doc()).contains("<p class=\"caption\">"));
}

TEST_CASE("notes: a figure copied with a table beside it is pasted whole, the table too, and at once")
{
    app();
    // (pasting one that began with an empty line before a table never ended: a watchdog)
    std::atomic<bool> done{false};
    std::thread watchdog([&] {
        for (int i = 0; i < 600 && !done; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (!done) {
            std::fprintf(stderr, "pasting a figure beside a table did not end\n");
            std::_Exit(3);
        }
    });
    QImage image(300, 200, QImage::Format_RGB32);
    image.fill(Qt::darkCyan);
    QString pic = "<img src=\"test:100\" width=\"120\" height=\"80\">";
    QString table = "<table border=\"1\"><tr><td>c1</td><td>c2</td></tr><tr><td>c3</td><td>c4</td></tr></table>";
    auto tables = [](QTextDocument* doc) {
        int n = 0;
        for (auto* f : doc->rootFrame()->childFrames())
            n += qobject_cast<QTextTable*>(f) != nullptr;
        return n;
    };
    auto pictures = [](QTextDocument* doc) {
        int n = 0;
        for (auto block = doc->begin(); block.isValid(); block = block.next())
            n += (int)pictureRow(block).size();
        return n;
    };
    struct Case {
        const char* what;
        QString html;
        int caption;  // its block, or -1
        int fromBlock, fromOffset, toBlock, toOffset;
    };
    // a table's cells are blocks 2..5 (1..4 with nothing before), the empty one after it next
    std::vector<Case> cases = {
        {"a picture's line down to the line after a table", "<p>" + pic + "</p><p>x</p>" + table + "<p>after</p>", -1, 0, 0, 6, 0},
        {"a picture's line down into a table", "<p>" + pic + "</p><p>x</p>" + table + "<p>after</p>", -1, 0, 0, 5, 1},
        {"from in a table down to a caption", "<p>before</p>" + table + "<p>" + pic + "</p><p>Cap text</p><p>after</p>", 7, 1, 1, 7, 8},
        {"from the empty line before a table to a caption",
         "<p>before</p><p></p>" + table + "<p>" + pic + "</p><p>Cap text</p><p>after</p>", 8, 1, 0, 8, 8},
    };
    for (auto& k : cases) {
        CAPTURE(k.what);
        PictureNote from({700, 600}, k.html);
        from.doc()->addResource(QTextDocument::ImageResource, QUrl("test:100"), image);
        if (k.caption >= 0)
            setCaption(from.doc()->findBlockByNumber(k.caption), true);
        QTextCursor sel(from.doc());
        sel.setPosition(from.doc()->findBlockByNumber(k.fromBlock).position() + k.fromOffset);
        sel.setPosition(from.doc()->findBlockByNumber(k.toBlock).position() + k.toOffset, QTextCursor::KeepAnchor);
        from.edit.setTextCursor(sel);
        from.edit.copy();
        PictureNote to({700, 600}, "<p>Target line</p>");
        to.doc()->addResource(QTextDocument::ImageResource, QUrl("test:100"), image);
        to.caretAt(to.doc()->lastBlock().position() + to.doc()->lastBlock().length() - 1);
        to.edit.paste();
        QApplication::processEvents();
        CHECK(tables(to.doc()) == 1);
        CHECK(pictures(to.doc()) == 1);
        CHECK(to.doc()->begin().text() == "Target line");
    }
    // cut, and pasted back in the same note: the table kept
    PictureNote note({700, 600}, "<p>top</p><p>" + pic + "</p><p>x</p>" + table + "<p>after</p>");
    note.doc()->addResource(QTextDocument::ImageResource, QUrl("test:100"), image);
    QTextCursor sel(note.doc());
    sel.setPosition(note.doc()->findBlockByNumber(1).position());
    sel.setPosition(note.doc()->findBlockByNumber(7).position(), QTextCursor::KeepAnchor);
    note.edit.setTextCursor(sel);
    note.edit.cut();
    CHECK(tables(note.doc()) == 0);
    note.caretAt(note.doc()->lastBlock().position() + note.doc()->lastBlock().length() - 1);
    note.edit.paste();
    QApplication::processEvents();
    CHECK(tables(note.doc()) == 1);
    CHECK(pictures(note.doc()) == 1);
    done = true;
    watchdog.join();
}

TEST_CASE("notes: a line of pictures with sizes no picture has is saved with sizes, not past an int's range")
{
    app();
    for (auto* odd : {"<img src=\"b\" width=\"100000000\" height=\"1\">", "<img src=\"b\" width=\"2000000000\" height=\"1\">",
                      "<img src=\"b\" width=\"1\" height=\"1000000000\">"}) {
        CAPTURE(odd);
        NoteTextEdit edit;
        edit.resize(600, 500);
        edit.show();
        edit.setHtml(QString("<p><img src=\"a\" width=\"100\" height=\"100\">") + odd + "</p><p>after</p>");
        edit.prepareDocument();
        QApplication::processEvents();
        auto html = documentToNoteHtml(edit.document());
        CAPTURE(html.toStdString());
        static const QRegularExpression size(R"re((?:width|height)="(-?\d+)")re");
        int n = 0;
        for (auto it = size.globalMatch(html); it.hasNext(); ++n) {
            auto v = it.next().captured(1).toLongLong();
            CHECK(v > 0);
            CHECK(v <= kLargestPictureSide);
        }
        CHECK(n == 4);
        CHECK(html.contains("<p>after</p>"));
    }
}

TEST_CASE("notes: a picture put into a code block goes on a line of its own that is no code")
{
    app();
    // at the end of a code line, in its middle, on an empty one
    for (auto [html, at] : std::vector<std::pair<QString, int>>{{"<pre>int x;</pre><p>after</p>", 6},
                                                                 {"<pre>int x;</pre><p>after</p>", 3},
                                                                 {"<pre>a</pre><pre></pre><p>after</p>", 2}}) {
        CAPTURE(html.toStdString());
        CAPTURE(at);
        PictureNote note({700, 600}, html);
        note.caretAt(at);
        note.edit.insertPictures({filled(300, 200, Qt::red)});
        QApplication::processEvents();
        auto saved = documentToNoteHtml(note.doc()).toStdString();
        CAPTURE(saved);
        CHECK(saved.find("<img src=\"test:1\"") != std::string::npos);  // (inside <pre>: U+FFFC, the picture gone)
        CHECK(saved.find("\xEF\xBF\xBC") == std::string::npos);
        CHECK((saved.find("int") == std::string::npos || saved.find("<pre>int") != std::string::npos));  // (code still)
    }
}

TEST_CASE("notes: picture files pasted or dropped together are one row")
{
    app();
    TempDir dir;
    filled(300, 200, Qt::red).save(qpath(dir.path / "a.png"));
    filled(200, 400, Qt::blue).save(qpath(dir.path / "b.png"));
    PictureNote note;
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    auto* mime = new QMimeData;
    mime->setUrls({QUrl::fromLocalFile(qpath(dir.path / "a.png")), QUrl::fromLocalFile(qpath(dir.path / "b.png"))});
    QApplication::clipboard()->setMimeData(mime);
    edit.paste();
    QApplication::processEvents();
    CHECK(note.lines() == QStringList{"Text", "##"});
    auto pictures = note.pictures();
    REQUIRE(pictures.size() == 2);
    CHECK(note.shown(pictures[0]).size() == QSizeF(300, 200));
    CHECK(note.shown(pictures[1]).size() == QSizeF(100, 200));
    CHECK(edit.pickedPicture() == pictures[1]);
}

TEST_CASE("notes: in a read-only note a picture is picked and opened, not changed")
{
    app();
    PictureNote note;
    auto& edit = note.edit;
    edit.moveCursor(QTextCursor::End);
    edit.insertPictures({filled(300, 200, Qt::red)});
    int at = note.pictures().at(0);
    QString opened;
    edit.openPicture = [&](const QString& name) { opened = name; };
    edit.setReadOnly(true);
    note.caretAt(0);
    auto r = note.shown(at);
    QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, r.center().toPoint());
    QApplication::processEvents();
    CHECK(edit.pickedPicture() == at);
    CHECK(note.bar()->isVisible());
    CHECK(note.button("pictureOpen")->isVisible());
    for (auto* name : {"pictureSmall", "pictureFit", "pictureCaption", "pictureCenter", "pictureDelete"})
        CHECK_MESSAGE(!note.button(name)->isVisible(), name);
    note.key(Qt::Key_Delete);
    note.key(Qt::Key_Backspace);
    note.type("x");
    CHECK(note.lines() == QStringList{"Text", "#"});
    // no corners to drag
    auto corner = r.bottomRight().toPoint();
    QTest::mousePress(edit.viewport(), Qt::LeftButton, {}, corner);
    QTest::mouseMove(edit.viewport(), corner - QPoint(0, 80));
    QTest::mouseRelease(edit.viewport(), Qt::LeftButton, {}, corner - QPoint(0, 80));
    QApplication::processEvents();
    CHECK(note.shown(at).size() == r.size());
    note.click("pictureOpen");
    CHECK(opened == "test:1");
    opened.clear();
    QTest::mouseDClick(edit.viewport(), Qt::LeftButton, {}, r.center().toPoint());
    CHECK(opened == "test:1");
}

TEST_CASE("notes: a row of pictures and its caption are kept when the note is saved and opened again")
{
    app();
    Env env;
    auto note = env.library.createNote(env.lib, "<div data-schema-version=\"9\"><p>Before</p></div>");
    auto key = qs(jstr(note, "key"));
    {
        NoteEditor editor;
        editor.resize(800, 600);
        editor.show();
        editor.setNote(env.lib, key);
        QApplication::processEvents();
        auto* edit = editor.findChild<NoteTextEdit*>();
        edit->setFocus();
        edit->moveCursor(QTextCursor::End);
        edit->insertPictures({filled(600, 400, Qt::red), filled(300, 600, Qt::blue)});
        edit->resizePicture(NoteTextEdit::PictureSize::Small);  // the row 240 high
        edit->addCaption();
        QTest::keyClicks(edit, "Two");
        editor.flush();
    }
    auto saved = qs(jstr(*env.library.item(env.lib, ss(key)), "note"));
    static const QRegularExpression row(R"re(<p>Before</p><p><img data-attachment-key="\w+" width="360" height="240">)re"
                                        R"re(<img data-attachment-key="\w+" width="120" height="240"></p><p class="caption">Two</p>)re");
    CHECK_MESSAGE(row.match(saved).hasMatch(), saved.toStdString());

    NoteEditor editor;
    editor.resize(800, 600);
    editor.show();
    editor.setNote(env.lib, key);
    QApplication::processEvents();
    auto* edit = editor.findChild<NoteTextEdit*>();
    auto block = edit->document()->begin().next();
    auto pictures = pictureRow(block);
    REQUIRE(pictures.size() == 2);
    CHECK(edit->pictureRect(pictures[0]).size() == QSizeF(360, 240));
    CHECK(edit->pictureRect(pictures[1]).size() == QSizeF(120, 240));
    CHECK(block.next().blockFormat().hasProperty(kCaptionProperty));
    CHECK(block.next().text() == "Two");
}

TEST_CASE("item pane: a paper's notes appear in the Notes tab next to Info")
{
    app();
    Env env;
    auto& lib = env.library;
    auto paper = lib.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    auto key = jstr(paper, "key");
    lib.createNote(env.lib, "<p>First thoughts</p>", key);
    lib.createNote(env.lib, "<p>Second: <span class=\"math\">$x^2$</span></p>", key);
    auto bare = lib.createItem(env.lib, Json{{"itemType", "book"}, {"title", "No notes"}});

    ItemPane pane;
    pane.resize(420, 700);
    pane.show();
    pane.showItems(env.lib, {qs(key)});
    auto* tabs = pane.findChild<QTabWidget*>();
    REQUIRE(tabs);
    CHECK(tabs->currentIndex() == 0);  // Info, until Notes is chosen
    CHECK(tabs->tabText(1) == "Notes (2)");
    QApplication::processEvents();
    QTest::mouseClick(tabs->tabBar(), Qt::LeftButton, {}, tabs->tabBar()->tabRect(1).center());
    CHECK(tabs->currentIndex() == 1);
    auto* panel = pane.findChild<ItemNotesPanel*>();
    REQUIRE(panel);
    CHECK(panel->count() == 2);
    CHECK(!panel->editor()->key().isEmpty());

    pane.showItems(env.lib, {qs(jstr(bare, "key"))});
    CHECK(tabs->currentIndex() == 1);  // Notes still, with none to show
    CHECK(tabs->tabText(1) == "Notes");
    auto snapshots = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR");
    pane.showItems(env.lib, {qs(key)});
    QApplication::processEvents();
    if (!snapshots.isEmpty())
        pane.grab().save(snapshots + "/item-pane-notes.png");
}

namespace {

// Answers a confirmation dialog (by object name) once it shows up: with its
// destructive button, or Cancel. *text gets its question.
void answerConfirmation(const QString& name, bool confirm, QString* text)
{
    auto* timer = new QTimer;
    timer->setInterval(10);
    QObject::connect(timer, &QTimer::timeout, [timer, name, confirm, text] {
        for (auto* w : QApplication::topLevelWidgets()) {
            auto* box = qobject_cast<QMessageBox*>(w);
            if (!box || !box->isVisible() || box->objectName() != name)
                continue;
            *text = box->text();
            if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
                box->grab().save(dir + "/" + name + ".png");
            for (auto* b : box->buttons())
                if ((box->buttonRole(b) == QMessageBox::DestructiveRole) == confirm) {
                    b->click();
                    break;
                }
            timer->stop();
            timer->deleteLater();
            return;
        }
    });
    timer->start();
}

void answerTagConfirmation(bool remove, QString* text) { answerConfirmation("confirmRemoveTag", remove, text); }

bool confirmationVisible()
{
    for (auto* w : QApplication::topLevelWidgets())
        if (qobject_cast<QMessageBox*>(w) && w->isVisible())
            return true;
    return false;
}

} // namespace

TEST_CASE("item pane: a long field shows its start")
{
    app();
    Env env;
    auto venue = std::string("Advances in Neural Information Processing Systems");
    auto item = env.library.createItem(
        env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}, {"publicationTitle", venue},
                      {"creators", Json::array({Json{{"creatorType", "author"}, {"firstName", "Ashish"},
                                                     {"lastName", "Vaswani-Shazeer-Parmar-Uszkoreit"}}})}});
    ItemPane pane;
    pane.resize(260, 700);
    pane.show();
    pane.showItems(env.lib, {qs(jstr(item, "key"))});
    QApplication::processEvents();
    int checked = 0;
    for (auto* e : pane.findChildren<QLineEdit*>())
        if (e->text() == qs(venue) || e->text().startsWith("Vaswani")) {
            CHECK(e->cursorPosition() == 0);
            ++checked;
        }
    CHECK(checked == 2);
}

TEST_CASE("item pane: tags are shown as visible chips")
{
    const std::string kLongTag = "Computer Science - Computer Vision and Pattern Recognition and Robotics";
    app();
    Env env;
    auto paper = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"},
                                                      {"title", "Tagged"},
                                                      {"tags", Json::array({Json{{"tag", "robotics"}},
                                                                            Json{{"tag", "humanoid"}, {"type", 1}},
                                                                            Json{{"tag", kLongTag}, {"type", 1}}})}});
    auto key = jstr(paper, "key");
    auto tagsOf = [&] {
        QStringList out;
        for (auto& t : env.library.item(env.lib, key)->value("tags", Json::array()))
            out << qs(jstr(t, "tag"));
        return out;
    };
    ItemPane pane;
    pane.resize(420, 900);
    pane.show();
    pane.showItems(env.lib, {qs(key)});
    pane.findChild<QTabWidget*>()->setCurrentIndex(0);
    QApplication::processEvents();
    QApplication::processEvents();
    TagsBox* tags = nullptr;
    for (auto* t : pane.findChildren<TagsBox*>())
        if (t->isVisible())
            tags = t;
    REQUIRE(tags);
    auto chips = [&] {
        QList<QWidget*> out;
        for (auto* chip : tags->findChildren<QWidget*>("tagChip"))
            if (chip->isVisible())
                out << chip;
        return out;
    };
    CHECK(chips().size() == 3);
    for (auto* chip : chips()) {
        CHECK(chip->height() > 10);
        // chips never stick out of the pane, however long the tag
        CHECK(chip->mapTo(&pane, QPoint(chip->width(), 0)).x() <= pane.width());
        // each has its own remove button inside it
        auto* remove = chip->findChild<QAbstractButton*>("removeTag");
        REQUIRE(remove);
        CHECK(remove->isVisible());
        CHECK(chip->rect().contains(remove->geometry()));
    }
    auto snapshots = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR");
    if (!snapshots.isEmpty())
        tags->grab().save(snapshots + "/tags.png");

    QWidget* robotics = nullptr;
    for (auto* chip : chips())
        if (chip->toolTip() == "robotics")
            robotics = chip;
    REQUIRE(robotics);

    // clicking the tag itself removes nothing and asks nothing
    QTest::mouseClick(robotics, Qt::LeftButton, {}, QPoint(12, robotics->height() / 2));
    QTest::qWait(50);
    CHECK(!confirmationVisible());
    CHECK(tagsOf().contains("robotics"));

    // the remove button asks first; Cancel keeps the tag
    QString question;
    answerTagConfirmation(false, &question);
    QTest::mouseClick(robotics->findChild<QAbstractButton*>("removeTag"), Qt::LeftButton);
    REQUIRE(QTest::qWaitFor([&] { return !question.isEmpty(); }));
    CHECK(question.contains("robotics"));
    QApplication::processEvents();
    CHECK(tagsOf().contains("robotics"));
    CHECK(chips().size() == 3);

    // confirming removes it
    question.clear();
    answerTagConfirmation(true, &question);
    QTest::mouseClick(robotics->findChild<QAbstractButton*>("removeTag"), Qt::LeftButton);
    REQUIRE(QTest::qWaitFor([&] { return !question.isEmpty(); }));
    CHECK(QTest::qWaitFor([&] { return chips().size() == 2; }));
    CHECK(!tagsOf().contains("robotics"));
    CHECK(tagsOf().size() == 2);
    CHECK(chips().size() == 2);
}

namespace {

// The formula source being edited in place (text marked with kMathSourceProperty).
QString mathSource(QTextDocument* doc)
{
    QString out;
    for (auto b = doc->begin(); b.isValid(); b = b.next())
        for (auto it = b.begin(); !it.atEnd(); ++it)
            if (it.fragment().charFormat().property(kMathSourceProperty).toInt())
                out += it.fragment().text();
    return out;
}

// Centre of the n-th formula image in viewport coordinates.
QPoint formulaCenter(NoteTextEdit& edit, int n = 0)
{
    auto* doc = edit.document();
    for (auto b = doc->begin(); b.isValid(); b = b.next())
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            auto f = it.fragment().charFormat();
            if (!f.isImageFormat() || !parseMathResourceName(f.toImageFormat().name(), nullptr, nullptr) || n--)
                continue;
            QTextCursor before(doc), after(doc);
            before.setPosition(it.fragment().position());
            after.setPosition(it.fragment().position() + 1);
            auto r1 = edit.cursorRect(before), r2 = edit.cursorRect(after);
            return QPoint((r1.left() + r2.left()) / 2, r1.center().y());
        }
    return {};
}

} // namespace

TEST_CASE("notes: a formula's source stands on one ground, and is no code")
{
    app();
    Env env;
    NoteEditor editor;
    editor.resize(700, 400);
    editor.show();
    editor.setNote(env.lib, qs(jstr(env.library.createNote(env.lib, "<ul><li>so <span class=\"math\">$x_t$</span></li></ul><blockquote><p>said <code>f(x)</code></p><p>and <code>g</code></p></blockquote>"), "key")));
    QApplication::processEvents();
    auto* edit = editor.findChild<NoteTextEdit*>();
    REQUIRE(edit);
    auto grounds = [&](NoteMark::Kind kind) {
        const auto marks = noteMarks(edit->document());
        return std::count_if(marks.begin(), marks.end(), [&](const NoteMark& m) { return m.kind == kind; });
    };
    auto codeOn = [&] {
        for (auto* a : editor.findChildren<QAction*>())
            if (a->shortcut() == QKeySequence("Ctrl+E"))
                return a->isChecked();
        return true;
    };
    CHECK(grounds(NoteMark::InlineCode) == 2);  // (those in a quote had none)
    CHECK(grounds(NoteMark::FormulaSource) == 0);
    edit->moveCursor(QTextCursor::Start);
    edit->moveCursor(QTextCursor::EndOfBlock);
    QTest::keyClicks(edit, " and $$y^2");
    REQUIRE_FALSE(mathSource(edit->document()).isEmpty());
    QApplication::processEvents();
    CHECK(grounds(NoteMark::FormulaSource) == 1);
    CHECK(grounds(NoteMark::InlineCode) == 2);
    for (auto it = edit->document()->begin().begin(); !it.atEnd(); ++it)
        CHECK_FALSE(it.fragment().charFormat().hasProperty(QTextFormat::BackgroundBrush));  // (it was a second one)
    CHECK_FALSE(codeOn());
    const auto before = mathSource(edit->document());
    QTest::keyClick(edit, Qt::Key_E, Qt::ControlModifier);
    CHECK_FALSE(codeOn());
    CHECK(mathSource(edit->document()) == before);
    CHECK(grounds(NoteMark::FormulaSource) == 1);
}

TEST_CASE("notes: each Enter on an empty line begins another one; in a list or a quote the first ends it")
{
    app();
    Env env;
    auto lines = [&](const char* html, const char* after, int enters) {
        NoteEditor editor;
        editor.resize(600, 400);
        editor.show();
        editor.setNote(env.lib, qs(jstr(env.library.createNote(env.lib, html), "key")));
        auto* edit = editor.findChild<NoteTextEdit*>();
        auto block = edit->document()->begin();
        while (block.isValid() && block.text() != after)
            block = block.next();
        REQUIRE(block.isValid());
        QTextCursor c(block);
        c.movePosition(QTextCursor::EndOfBlock);
        edit->setTextCursor(c);
        const int first = edit->textCursor().blockNumber();
        for (int i = 0; i < enters; ++i)
            QTest::keyClick(edit, Qt::Key_Return);
        QTest::keyClicks(edit, "x");
        CHECK(edit->textCursor().block().text() == "x");
        CHECK(edit->textCursor().block().textList() == nullptr);
        CHECK(edit->textCursor().blockFormat().leftMargin() == 0);
        CHECK(edit->textCursor().blockFormat().headingLevel() == 0);
        const int moved = edit->textCursor().blockNumber() - first;
        // (one step each)
        edit->undo();
        for (int i = 0; i < moved; ++i)
            edit->undo();
        CHECK(edit->textCursor().blockNumber() <= first + 1);
        return moved;
    };
    for (int enters : {1, 2, 3, 5}) {
        CAPTURE(enters);
        CHECK(lines("<h3>Score</h3><pre class=\"math\">$$\\frac{a}{b}$$</pre>", "Score", enters) == enters);
        CHECK(lines("<h1>Score</h1><p>after</p>", "Score", enters) == enters);
        CHECK(lines("<h1>Score</h1><p></p><p>after</p>", "", enters) == enters);
        CHECK(lines("<p>Score</p>", "Score", enters) == enters);
        CHECK(lines("<p>Score</p><pre class=\"math\">$$x$$</pre>", "\xef\xbf\xbc", enters) == enters);
        CHECK(lines("<table><tr><td>Score</td></tr></table><p></p>", "", enters) == enters);
    }
    // Enter, and Enter again to end it
    for (int enters : {2, 3, 5}) {
        CAPTURE(enters);
        CHECK(lines("<ul><li>one</li><li>Score</li></ul>", "Score", enters) == enters - 1);
        CHECK(lines("<blockquote><p>Score</p></blockquote>", "Score", enters) == enters - 1);
    }
}

TEST_CASE("notes: a selection painted in parts leaves no line in its letters")
{
    app();
    const int flash = QApplication::cursorFlashTime();
    QApplication::setCursorFlashTime(0);
    NoteTextEdit edit;
    edit.resize(700, 200);
    edit.setHtml(QString::fromUtf8("<ul><li>想要的（explicit score matching）：<b>bold words</b> and some more <i>of it</i> here</li></ul>"));
    edit.show();
    REQUIRE(QTest::qWaitForWindowExposed(&edit));
    edit.setFocus();
    QApplication::processEvents();
#ifndef OURNOTES_TEST_BACKING_STORE
    MESSAGE("Qt's private headers are not there: the pixels are not compared");
#else
    auto shown = [&] { return edit.backingStore()->handle()->toImage().convertToFormat(QImage::Format_RGB32); };
    int lines = 0;
    for (int from = 0; from < 30; from += 2)
        for (int length : {1, 2, 7}) {
            QTextCursor c(edit.document());
            c.setPosition(from + length);
            c.setPosition(from, QTextCursor::KeepAnchor);
            edit.setTextCursor(c);
            edit.viewport()->update();
            QApplication::processEvents();
            const QImage whole = shown();
            edit.viewport()->update(edit.cursorRect().adjusted(-4, 0, 4, 0));  // (as the cursor blinks)
            QApplication::processEvents();
            lines += shown() != whole;
        }
    CHECK(lines == 0);
#endif
    QApplication::setCursorFlashTime(flash);
}

TEST_CASE("notes: $$ starts a formula that is typed in place")
{
    app();
    NoteTextEdit edit;
    edit.resize(500, 300);
    edit.show();
    QTest::keyClicks(&edit, "Area $$");
    CHECK(countMath(edit.document()) == 0);
    CHECK(mathSource(edit.document()) == "$$");  // an empty inline formula, cursor inside
    QTest::keyClicks(&edit, "\\pi r^2");
    CHECK(mathSource(edit.document()) == "$\\pi r^2$");
    CHECK(documentToNoteHtml(edit.document()).contains("<span class=\"math\">$\\pi r^2$</span>"));
    QTest::keyClicks(&edit, "$ here");  // typing the closing $ finishes the formula
    QStringList latex;
    CHECK(countMath(edit.document(), &latex) == 1);
    CHECK(latex == QStringList{"\\pi r^2"});
    CHECK(mathSource(edit.document()).isEmpty());
    CHECK(edit.toPlainText().endsWith(" here"));
    // the text after the formula is plain text, not formula-formatted
    auto last = edit.document()->lastBlock();
    auto f = (--last.end()).fragment().charFormat();
    CHECK(!f.hasProperty(QTextFormat::ImageName));
    CHECK(f.verticalAlignment() == QTextCharFormat::AlignNormal);

    // a formula typed in place is one undo step: Ctrl+Z gives back the "$$" typed,
    // Ctrl+Y the formula
    edit.clear();
    QTest::keyClicks(&edit, "a $$x$");
    REQUIRE(countMath(edit.document()) == 1);
    QTest::keyClick(&edit, Qt::Key_Z, Qt::ControlModifier);
    CHECK(countMath(edit.document()) == 0);
    CHECK(edit.toPlainText() == "a $$");
    QTest::keyClick(&edit, Qt::Key_Y, Qt::ControlModifier);
    latex.clear();
    CHECK(countMath(edit.document(), &latex) == 1);
    CHECK(latex == QStringList{"x"});

    // on an empty line, $$ starts a centred display formula; $$ ends it and moves on
    edit.clear();
    QTest::keyClicks(&edit, "$$");
    CHECK(mathSource(edit.document()) == "$$$$");
    QTest::keyClicks(&edit, "E=mc^2$$next");
    latex.clear();
    CHECK(countMath(edit.document(), &latex) == 1);
    CHECK(latex == QStringList{"E=mc^2"});
    CHECK((edit.document()->begin().blockFormat().alignment() & Qt::AlignHCenter) != 0);
    CHECK(edit.document()->blockCount() == 2);
    CHECK(edit.document()->lastBlock().text() == "next");
    CHECK((edit.document()->lastBlock().blockFormat().alignment() & Qt::AlignHCenter) == 0);
    CHECK(documentToNoteHtml(edit.document()).contains("<pre class=\"math\">$$E=mc^2$$</pre>"));
    // the display formula and the new line after it go back together
    QTest::keyClick(&edit, Qt::Key_Z, Qt::ControlModifier);  // "next"
    QTest::keyClick(&edit, Qt::Key_Z, Qt::ControlModifier);
    CHECK(countMath(edit.document()) == 0);
    CHECK(edit.document()->blockCount() == 1);
    CHECK(edit.toPlainText() == "$$");
}

TEST_CASE("notes: a formula left empty keeps its signs, and opens again between them")
{
    app();
    NoteTextEdit edit;
    edit.resize(500, 300);
    edit.show();
    const QString formula(QChar::ObjectReplacementCharacter);
    QTest::keyClicks(&edit, "Intro");
    QTest::keyClick(&edit, Qt::Key_Return);
    QTest::keyClicks(&edit, "$$");  // on an empty line: $$|$$
    CHECK(mathSource(edit.document()) == "$$$$");
    QTest::keyClick(&edit, Qt::Key_Up);  // somewhere else: the signs stay, as text
    CHECK(mathSource(edit.document()).isEmpty());
    CHECK(countMath(edit.document()) == 0);
    CHECK(edit.toPlainText() == "Intro\n$$$$");
    CHECK(!documentToNoteHtml(edit.document()).contains("math"));
    // back between them, it is a formula again: typed into and left, rendered
    QTest::keyClick(&edit, Qt::Key_End, Qt::ControlModifier);
    QTest::keyClick(&edit, Qt::Key_Left);
    CHECK(mathSource(edit.document()).isEmpty());  // ($$$|$: not between them)
    QTest::keyClick(&edit, Qt::Key_Left);
    CHECK(mathSource(edit.document()) == "$$$$");
    CHECK(documentToNoteHtml(edit.document()).contains("$$$$"));  // saved as it shows
    QTest::keyClicks(&edit, "a^2");
    QTest::keyClick(&edit, Qt::Key_Up);
    QStringList latex;
    CHECK(countMath(edit.document(), &latex) == 1);
    CHECK(latex == QStringList{"a^2"});
    QTest::keyClick(&edit, Qt::Key_Z, Qt::ControlModifier);  // one step: back to the signs
    CHECK(countMath(edit.document()) == 0);
    CHECK(edit.toPlainText() == "Intro\n$$$$");

    // in a line, $$ is an inline formula, $|$; left empty, "$$" stays; a click between
    // the signs opens it
    edit.clear();
    QTest::keyClicks(&edit, "Area $$");
    CHECK(mathSource(edit.document()) == "$$");
    QTest::keyClick(&edit, Qt::Key_Home);
    CHECK(mathSource(edit.document()).isEmpty());
    CHECK(edit.toPlainText() == "Area $$");
    QTextCursor between(edit.document());
    between.setPosition(6);
    QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, edit.cursorRect(between).center());
    REQUIRE(edit.textCursor().position() == 6);
    CHECK(mathSource(edit.document()) == "$$");
    QTest::keyClicks(&edit, "r$");
    latex.clear();
    CHECK(countMath(edit.document(), &latex) == 1);
    CHECK(latex == QStringList{"r"});
    CHECK(edit.toPlainText() == "Area " + formula);
}

TEST_CASE("notes: pasting into a formula just opened makes it at once")
{
    app();
    NoteTextEdit edit;
    edit.resize(500, 300);
    edit.show();
    QStringList latex;
    QApplication::clipboard()->setText("\\frac{a}{b}");
    QTest::keyClicks(&edit, "$$");
    QTest::keyClick(&edit, Qt::Key_V, Qt::ControlModifier);
    CHECK(countMath(edit.document(), &latex) == 1);
    CHECK(latex == QStringList{"\\frac{a}{b}"});
    CHECK(mathSource(edit.document()).isEmpty());
    CHECK((edit.document()->begin().blockFormat().alignment() & Qt::AlignHCenter) != 0);
    CHECK(edit.textCursor().blockNumber() == 1);  // on the next line, as after typing $$

    // in a line, an inline one; the pasted text's own $ signs are not doubled
    edit.clear();
    QApplication::clipboard()->setText("$x_1$");
    QTest::keyClicks(&edit, "Let $$");
    QTest::keyClick(&edit, Qt::Key_V, Qt::ControlModifier);
    latex.clear();
    CHECK(countMath(edit.document(), &latex) == 1);
    CHECK(latex == QStringList{"x_1"});
    CHECK(edit.toPlainText() == "Let " + QString(QChar::ObjectReplacementCharacter));

    // into a formula already being typed: part of it, still being typed
    edit.clear();
    QApplication::clipboard()->setText("+b");
    QTest::keyClicks(&edit, "Let $$a");
    QTest::keyClick(&edit, Qt::Key_V, Qt::ControlModifier);
    CHECK(countMath(edit.document()) == 0);
    CHECK(mathSource(edit.document()) == "$a+b$");
}

TEST_CASE("notes: a typed $ closes the formula the $$ or $ before it opened")
{
    app();
    NoteTextEdit edit;
    edit.resize(500, 300);
    edit.show();
    const QString formula(QChar::ObjectReplacementCharacter);
    QStringList latex;
    // "$$" before and one $ typed: a display formula; the second $ typed is not text
    edit.setPlainText("Then $$\\sum x");
    edit.moveCursor(QTextCursor::End);
    QTest::keyClicks(&edit, "$");
    CHECK(countMath(edit.document(), &latex) == 1);
    CHECK(latex == QStringList{"\\sum x"});
    QTest::keyClicks(&edit, "$ ok");
    CHECK(edit.toPlainText() == "Then " + formula + " ok");
    CHECK(edit.document()->blockCount() == 1);  // in its line, which is not split

    // the whole line: centred, on a line of its own
    edit.setPlainText("$$z");
    edit.moveCursor(QTextCursor::End);
    QTest::keyClicks(&edit, "$$");
    latex.clear();
    CHECK(countMath(edit.document(), &latex) == 1);
    CHECK(latex == QStringList{"z"});
    CHECK((edit.document()->begin().blockFormat().alignment() & Qt::AlignHCenter) != 0);
    CHECK(edit.document()->blockCount() == 2);
    CHECK(edit.document()->lastBlock().text().isEmpty());

    // "$$x$$" typed in a line: an inline formula, and no $ left over
    edit.clear();
    QTest::keyClicks(&edit, "so $$x$$ then");
    latex.clear();
    CHECK(countMath(edit.document(), &latex) == 1);
    CHECK(latex == QStringList{"x"});
    CHECK(edit.toPlainText() == "so " + formula + " then");
}

TEST_CASE("notes: Backspace at a heading's start shows its #s; the line left, a heading again")
{
    app();
    Env env;
    auto note = env.library.createNote(env.lib, "<h2>Results</h2><p>text</p>");
    NoteEditor editor;
    editor.resize(600, 500);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    auto* edit = editor.findChild<NoteTextEdit*>();
    REQUIRE(edit);
    edit->setFocus();
    auto* doc = edit->document();
    REQUIRE(doc->begin().blockFormat().headingLevel() == 2);
    edit->moveCursor(QTextCursor::Start);
    QTest::keyClick(edit, Qt::Key_Backspace);
    CHECK(doc->begin().text() == "## Results");
    CHECK(doc->begin().blockFormat().headingLevel() == 0);
    CHECK(edit->textCursor().position() == 3);  // after the "## "
    // left unchanged: the same heading
    QTest::keyClick(edit, Qt::Key_Down);
    CHECK(doc->begin().text() == "Results");
    CHECK(doc->begin().blockFormat().headingLevel() == 2);
    // one # less: a level up
    edit->moveCursor(QTextCursor::Start);
    QTest::keyClick(edit, Qt::Key_Backspace);
    edit->moveCursor(QTextCursor::Start);
    QTest::keyClick(edit, Qt::Key_Delete);
    CHECK(doc->begin().text() == "# Results");
    QTest::keyClick(edit, Qt::Key_Down);
    CHECK(doc->begin().text() == "Results");
    CHECK(doc->begin().blockFormat().headingLevel() == 1);
    // the space after the #s deleted: text, as it is
    edit->moveCursor(QTextCursor::Start);
    QTest::keyClick(edit, Qt::Key_Backspace);
    QTest::keyClick(edit, Qt::Key_Backspace);
    CHECK(doc->begin().text() == "#Results");
    QTest::keyClick(edit, Qt::Key_Down);
    CHECK(doc->begin().text() == "#Results");
    CHECK(doc->begin().blockFormat().headingLevel() == 0);
    CHECK(documentToNoteHtml(doc).contains("<p>#Results</p>"));
}

TEST_CASE("notes: a formula's preview is beside its source, not on it, as large as there is room")
{
    app();
    Env env;
    QString tall = "\\begin{aligned} a";
    for (int i = 0; i < 7; ++i)
        tall += QString(" &= \\frac{\\int p(x_t \\mid x_0)\\, p(x_0)\\, dx_%1}{p_t(x_t)} \\\\").arg(i);
    tall += " \\end{aligned}";
    QString around;
    for (int i = 0; i < 12; ++i)
        around += QString("<p>Line %1 of the words around it</p>").arg(i);
    for (const QString& latex : {QString("x^2"), QString("\\frac{a}{b}"), tall})
        for (int high : {260, 420, 700, 1100})
            for (int at : {0, 6, 12}) {  // the lines before it
                NoteTextEdit edit;
                edit.resize(620, high);
                edit.show();
                edit.setFocus();
                auto lines = around.split("</p>", Qt::SkipEmptyParts);
                QString html;
                for (int i = 0; i < lines.size(); ++i)
                    html += (i == at ? "<pre class=\"math\">$$" + latex.toHtmlEscaped() + "$$</pre>" : QString()) + lines[i] + "</p>";
                if (at == 12)
                    html += "<pre class=\"math\">$$" + latex.toHtmlEscaped() + "$$</pre>";
                edit.setHtml(noteHtmlForEditor(html, env.lib, edit.document()));
                edit.prepareDocument();
                QApplication::processEvents();
                QTextCursor c(edit.document()->findBlockByNumber(at));
                edit.setTextCursor(c);
                edit.ensureCursorVisible();
                QApplication::processEvents();
                const auto place = formulaCenter(edit);
                QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, QPoint(place.x(), std::clamp(place.y(), 2, edit.viewport()->height() - 3)));
                INFO(ss(latex.left(20)), " ", high, " ", at);
                REQUIRE_FALSE(mathSource(edit.document()).isEmpty());
                QApplication::processEvents();
                auto* preview = edit.viewport()->findChild<QLabel*>();
                REQUIRE(preview);
                auto apart = [&](bool whole) {
                    QRectF source;
                    for (auto& m : noteMarks(edit.document()))
                        if (m.kind == NoteMark::FormulaSource)
                            source |= m.rect.translated(0, -edit.verticalScrollBar()->value());
                    const QRect r = preview->geometry();
                    if (whole) {
                        CHECK(r.top() >= 0);
                        CHECK(r.bottom() < edit.viewport()->height());
                    }
                    CHECK(r.left() >= 0);
                    CHECK(r.right() < edit.viewport()->width());
                    CHECK_FALSE(r.intersects(edit.cursorRect()));
                    CHECK_FALSE(source.intersects(QRectF(r)));
                };
                REQUIRE(preview->isVisible());
                apart(high >= 420);  // (no room for all of both in a little window)
                QTest::keyClicks(&edit, "+1");
                apart(high >= 420);
                edit.verticalScrollBar()->setValue(edit.verticalScrollBar()->value() + 25);
                if (preview->isVisible() && edit.viewport()->rect().contains(edit.cursorRect()))
                    apart(false);
            }
}

namespace {

// A note with a tall formula among words and other formulas, the tall one open in its source
struct OpenFormula {
    Env env;
    NoteTextEdit edit;
    QString tall = "\\begin{aligned} a_1 &= \\frac{b}{c} + \\frac{d}{e} + \\frac{f}{g} \\\\ &= \\frac{h}{i} + \\frac{j}{k} \\\\ &= \\frac{l}{m} + \\frac{n}{o} \\end{aligned}";
    explicit OpenFormula(bool display, int lines = 6)
    {
        edit.resize(460, 420);
        edit.show();
        edit.setFocus();
        const QString math = display ? "<pre class=\"math\">$$" + tall.toHtmlEscaped() + "$$</pre>"
                                     : "<p style=\"text-align: center\"><span class=\"math\">$\\displaystyle " + tall.toHtmlEscaped() + "$</span></p>";
        QString html = "<p>Words before <span class=\"math\">$p$</span> it</p>" + math;
        for (int i = 0; i < lines; ++i)
            html += QString("<p>Line %1 has <span class=\"math\">$x_%1 + y_%1 + z_%1$</span> and words</p>").arg(i);
        edit.setHtml(noteHtmlForEditor(html, env.lib, edit.document()));
        edit.prepareDocument();
        QApplication::processEvents();
        open();
    }
    QTextBlock line() { return edit.document()->findBlockByNumber(1); }
    void open()
    {
        const auto place = edit.document()->documentLayout()->blockBoundingRect(line());
        QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, QPoint(int(place.center().x()), int(place.center().y()) - edit.verticalScrollBar()->value()));
        QApplication::processEvents();
        REQUIRE(source().contains("aligned"));
    }
    QString source() { return mathSource(edit.document()); }
    QRect ground()  // of the source, as it is seen
    {
        QRectF all;
        for (auto& m : noteMarks(edit.document()))
            if (m.kind == NoteMark::FormulaSource)
                all |= m.rect;
        return all.translated(0, -edit.verticalScrollBar()->value()).toRect();
    }
    void press(QPoint at) { QTest::mousePress(edit.viewport(), Qt::LeftButton, {}, at); }
    void drag(QPoint to)
    {
        QMouseEvent move(QEvent::MouseMove, to, edit.viewport()->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(edit.viewport(), &move);
    }
    void release(QPoint at) { QTest::mouseRelease(edit.viewport(), Qt::LeftButton, {}, at); }
};

} // namespace

TEST_CASE("notes: the click that ends a formula's editing opens nothing, and nothing moves under it")
{
    app();
    for (bool display : {false, true}) {
        OpenFormula note(display);
        auto& edit = note.edit;
        const QString before = documentToNoteHtml(edit.document());
        int closed = 0, others = 0, kept = 0;
        for (int y = 3; y < edit.viewport()->height(); y += 13)
            for (int x = 4; x < edit.viewport()->width(); x += 23)
                for (int slip : {0, 1}) {  // (a hand is not quite still)
                    if (!note.source().contains("aligned")) {
                        QTest::keyClick(&edit, Qt::Key_Escape);
                        edit.verticalScrollBar()->setValue(0);
                        note.open();
                    }
                    edit.verticalScrollBar()->setValue(0);
                    INFO(display, " ", x, " ", y, " ", slip);
                    const bool preview = edit.viewport()->findChild<QLabel*>()->geometry().contains(x, y);
                    const bool on = note.ground().contains(x, y) && !preview;
                    int changes = 0;
                    auto counted = QObject::connect(edit.document(), &QTextDocument::contentsChange, [&](int, int, int) { ++changes; });
                    note.press({x, y});
                    if (slip)
                        note.drag({x + 1, y});
                    CHECK(changes == 0);
                    note.release({x + slip, y});
                    QObject::disconnect(counted);
                    if (changes == 0) {
                        CHECK(note.source().contains("aligned"));
                        CHECK(note.ground().adjusted(-6, -2, 6, 2).contains(x, y));
                        ++kept;
                    } else {
                        CHECK_FALSE(note.source().contains("aligned"));  // (not open again)
                        CHECK(edit.textCursor().selectedText().size() <= 1);
                        ++(note.source().isEmpty() ? closed : others);
                    }
                    if (on && y < note.ground().bottom() - 20)
                        CHECK(changes == 0);
                    if (preview)
                        CHECK(note.source().isEmpty());  // (not a formula hidden under it)
                }
        CHECK(kept > 20);
        CHECK(closed > 100);
        CHECK(others > 5);  // (one clicked on opens, in the same click)
        QTest::keyClick(&edit, Qt::Key_Escape);
        CHECK(documentToNoteHtml(edit.document()) == before);
        CHECK_FALSE(edit.document()->isUndoAvailable());
    }
}

TEST_CASE("notes: a selection begun in a formula's source stays in it, wherever the pointer goes")
{
    app();
    for (bool display : {false, true}) {
        OpenFormula note(display);
        auto& edit = note.edit;
        const QString source = note.source();
        const int signs = display ? 2 : 1;
        const QString inside = source.mid(signs, source.size() - 2 * signs);
        const auto ground = note.ground();
        const QPoint from(ground.center().x(), ground.top() + 8);
        for (QPoint to : {QPoint(ground.right() + 5, ground.bottom() - 5), QPoint(ground.center().x(), ground.bottom() + 40),
                          QPoint(edit.viewport()->width() - 2, edit.viewport()->height() - 2), QPoint(ground.center().x(), -30),
                          QPoint(1, 1), QPoint(-20, ground.top() + 4)}) {
            INFO(display, " ", to.x(), " ", to.y());
            auto c = edit.textCursor();  // (pressed on what is selected, that would be dragged)
            c.clearSelection();
            edit.setTextCursor(c);
            note.press(from);
            const int anchor = edit.textCursor().position();
            for (int i = 1; i <= 8; ++i) {
                note.drag(from + (to - from) * i / 8);
                REQUIRE(note.source() == source);
            }
            note.release(to);
            CHECK(note.source() == source);
            CHECK(edit.textCursor().anchor() == anchor);
            CHECK(edit.textCursor().hasSelection());
            CHECK(inside.contains(edit.textCursor().selectedText()));
            CHECK(edit.viewport()->findChild<QLabel*>()->isVisible());
            if (to.y() > ground.bottom())
                CHECK(inside.endsWith(edit.textCursor().selectedText()));
            if (to.y() < ground.top() && to.x() <= ground.left())
                CHECK(inside.startsWith(edit.textCursor().selectedText()));
        }
        // a line pressed three times: all of the source; by words, dragged out of it
        QTest::mouseDClick(edit.viewport(), Qt::LeftButton, {}, from);
        CHECK(note.source() == source);
        QTest::mousePress(edit.viewport(), Qt::LeftButton, {}, from);
        CHECK(edit.textCursor().selectedText() == inside);
        note.release(from);
        CHECK(note.source() == source);
        // what is selected is typed over; the formula is done as ever
        QTest::keyClicks(&edit, "x");
        CHECK(note.source() == source.left(signs) + "x" + source.right(signs));
        note.press({edit.viewport()->width() - 3, note.ground().center().y()});
        note.release({edit.viewport()->width() - 3, note.ground().center().y()});
        CHECK(note.source().isEmpty());
        QStringList latex;
        countMath(edit.document(), &latex);
        CHECK(latex.value(1) == "x");
        edit.undo();
        latex.clear();
        countMath(edit.document(), &latex);
        CHECK(latex.value(1).contains("aligned"));  // (one step)
    }
}

TEST_CASE("notes: words selected with a formula open: those dragged over, and the formula done")
{
    app();
    for (bool display : {false, true}) {
        OpenFormula note(display);
        auto& edit = note.edit;
        const int last = edit.document()->findBlockByNumber(4).position() + 4;
        auto at = [&](int position) {
            QTextCursor c(edit.document());
            c.setPosition(position);
            return edit.cursorRect(c).center();
        };
        auto picked = [&] { return edit.textCursor().selectedText(); };
        SUBCASE("under it")
        {
            const auto a = at(edit.document()->findBlockByNumber(3).position() + 2), b = at(last);
            note.press(a);
            note.drag((a + b) / 2);
            note.drag(b);
            const auto words = picked();
            CHECK(words.startsWith("ne 1 has"));
            note.release(b);
            CHECK(picked() == words);
            CHECK(note.source().isEmpty());
        }
        SUBCASE("from over it to under it")
        {
            const auto a = at(2), b = at(edit.document()->findBlockByNumber(2).position() + 4);
            note.press(a);
            note.drag((a + b) / 2);
            note.drag(b);
            note.release(b);
            CHECK(picked().startsWith("rds before"));
            CHECK(picked().endsWith("Line"));
            CHECK(picked().count(QChar::ObjectReplacementCharacter) == 2);
            CHECK(note.source().isEmpty());
        }
        SUBCASE("ending in it: all of it")
        {
            const auto a = at(2), b = note.ground().center();
            note.press(a);
            note.drag((a + b) / 2);
            note.drag(b);
            note.release(b);
            CHECK(picked().startsWith("rds before"));
            CHECK(picked().endsWith(QChar::ObjectReplacementCharacter));
            CHECK(picked().count(QChar::ObjectReplacementCharacter) == 2);
            CHECK(note.source().isEmpty());
        }
    }
}

TEST_CASE("notes: with a formula open the note scrolls as it is scrolled, and a change undone leaves it to be closed")
{
    app();
    for (int high : {150, 200, 260, 420}) {
        OpenFormula note(true, 60);
        auto& edit = note.edit;
        edit.resize(460, high);
        QApplication::processEvents();
        auto* bar = edit.verticalScrollBar();
        for (int to = 0; to < 500; to += 7) {
            bar->setValue(to);
            INFO(high, " ", to);
            CHECK(bar->value() == to);  // (not back, to make room for the preview)
        }
        bar->setValue(0);
        // a change undone that leaves the cursor where it is: the next step out of it still ends it
        const QString source = note.source();
        const int in = note.line().position() + 6;
        auto c = edit.textCursor();
        c.setPosition(in);
        c.setPosition(in + 3, QTextCursor::KeepAnchor);
        edit.setTextCursor(c);
        QTextCharFormat bold;
        bold.setFontWeight(QFont::Bold);
        edit.mergeCurrentCharFormat(bold);
        edit.undo();
        CHECK(note.source() == source);
        QTest::keyClick(&edit, Qt::Key_Home, Qt::ControlModifier);
        CHECK(note.source().isEmpty());
    }
}

TEST_CASE("notes: clicking a formula edits it in place with a live preview")
{
    app();
    Env env;
    NoteTextEdit edit;
    edit.resize(500, 300);
    edit.show();
    edit.activateWindow();
    edit.setFocus();
    QString note = "<div data-schema-version=\"9\"><p>Let <span class=\"math\">$x^2$</span> be.</p></div>";
    edit.setHtml(noteHtmlForEditor(note, env.lib, edit.document()));
    edit.prepareDocument();
    QApplication::processEvents();
    auto center = formulaCenter(edit);
    REQUIRE(!center.isNull());

    QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, center);
    CHECK(countMath(edit.document()) == 0);
    CHECK(mathSource(edit.document()) == "$x^2$");
    auto* preview = edit.viewport()->findChild<QLabel*>();
    REQUIRE(preview);
    CHECK(preview->isVisible());
    CHECK(!preview->pixmap().isNull());

    QTest::keyClicks(&edit, "+1");
    CHECK(mathSource(edit.document()) == "$x^2+1$");
    QTest::keyClick(&edit, Qt::Key_Escape);
    QStringList latex;
    CHECK(countMath(edit.document(), &latex) == 1);
    CHECK(latex == QStringList{"x^2+1"});
    CHECK(!preview->isVisible());
    CHECK(edit.toPlainText().endsWith(" be."));

    // moving the cursor out of the formula also renders it
    QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, formulaCenter(edit));
    CHECK(countMath(edit.document()) == 0);
    QTest::keyClick(&edit, Qt::Key_End);
    CHECK(countMath(edit.document()) == 1);

    // changing a formula is one undo step; opening one without changing it is none
    QTest::keyClick(&edit, Qt::Key_Z, Qt::ControlModifier);
    latex.clear();
    CHECK(countMath(edit.document(), &latex) == 1);
    CHECK(latex == QStringList{"x^2"});
    QTest::keyClick(&edit, Qt::Key_Y, Qt::ControlModifier);
    latex.clear();
    CHECK(countMath(edit.document(), &latex) == 1);
    CHECK(latex == QStringList{"x^2+1"});

    // a formula left empty leaves its signs, as text
    QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, formulaCenter(edit));
    for (int i = 0; i < 5; ++i)
        QTest::keyClick(&edit, Qt::Key_Backspace);
    CHECK(mathSource(edit.document()) == "$$");
    QTest::keyClick(&edit, Qt::Key_Return);
    CHECK(countMath(edit.document()) == 0);
    CHECK(mathSource(edit.document()).isEmpty());
    CHECK(edit.toPlainText() == "Let $$ be.");
}

TEST_CASE("appearance: dark mode, formula colour and readable note text")
{
    app();
    Env env;
    CHECK(appearanceFromConfig(env.config) == Appearance::System);

    applyAppearance(Appearance::Dark);
    CHECK(isDarkTheme());
    NoteTextEdit edit;
    edit.resize(400, 200);
    edit.show();
    QString note = "<div data-schema-version=\"9\"><p><span style=\"color: #000000\">Black text</span> "
                   "<span class=\"math\">$\\frac{a}{b}$</span></p><p><span style=\"color: #5fb236\">Green</span></p></div>";
    edit.setHtml(noteHtmlForEditor(note, env.lib, edit.document()));
    edit.prepareDocument();
    QApplication::processEvents();

    // black text from a light theme is shown in the text colour, but saved unchanged
    auto first = edit.document()->begin().begin().fragment().charFormat();
    CHECK(!first.hasProperty(QTextFormat::ForegroundBrush));
    CHECK(documentToNoteHtml(edit.document()).contains("color: #000000"));
    CHECK(!edit.document()->isModified());
    // the colour menu's colours are shown as they are (Green, by HSL lightness near the
    // background, was shown in the text colour)
    auto green = edit.document()->lastBlock().begin().fragment().charFormat();
    CHECK(green.foreground().color() == QColor("#5fb236"));

    // formulas are drawn in the text colour (light on dark) unless a colour is set
    auto brightest = [&](auto pred) {
        auto img = edit.viewport()->grab().toImage();
        auto c = formulaCenter(edit) * img.devicePixelRatio();
        int found = 0;
        for (int y = c.y() - 12; y < c.y() + 12; ++y)
            for (int x = c.x() - 12; x < c.x() + 12; ++x)
                if (img.rect().contains(x, y) && pred(img.pixelColor(x, y)))
                    ++found;
        return found;
    };
    CHECK(brightest([](QColor c) { return c.lightness() > 160; }) > 3);  // (thin strokes, on Windows above all)
    env.config.set("/notes/formulaColor", "#ff0000");
    emit env.context.appearanceChanged();
    QApplication::processEvents();
    // red, not how bright: the thin strokes come out lighter on Windows (few pixels > 180)
    CHECK(brightest([](QColor c) { return c.red() > 120 && c.green() < 60; }) > 3);
    env.config.set("/notes/formulaColor", "");

    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        edit.grab().save(dir + "/note-dark.png");

    // back to light: the original black is shown again
    applyAppearance(Appearance::Light);
    QApplication::processEvents();
    CHECK(!isDarkTheme());
    first = edit.document()->begin().begin().fragment().charFormat();
    CHECK(first.foreground().color() == QColor(Qt::black));

    // the preference switches live and is stored
    SyncController sync;
    PreferencesDialog dlg(&sync);
    auto* combo = dlg.findChild<QComboBox*>("appearance");
    REQUIRE(combo);
    combo->setCurrentIndex(combo->findData("dark"));
    CHECK(env.config.get("/ui/appearance").get<std::string>() == "dark");
    CHECK(isDarkTheme());
    // also windows that were never shown (Qt only updates those with a native window)
    CHECK(dlg.palette().color(QPalette::Window) == QApplication::palette().color(QPalette::Window));
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        dlg.grab().save(dir + "/preferences-dark.png");
    combo->setCurrentIndex(combo->findData("hud"));
    CHECK(env.config.get("/ui/appearance").get<std::string>() == "hud");
    CHECK(isDarkTheme());
    CHECK(QApplication::palette().color(QPalette::Highlight) == themeColors(Theme::Hud).accent);
    CHECK(dlg.palette().color(QPalette::Window) == themeColors(Theme::Hud).sheet);
    combo->setCurrentIndex(combo->findData("system"));
    CHECK(appearanceFromConfig(env.config) == Appearance::System);
}

TEST_CASE("appearance: words are readable on every ground of every theme")
{
    // (WCAG's contrast: 4.5 for text, 3 for what is large, an icon or not to be read closely)
    auto light = [](const QColor& c) {
        auto part = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
        return 0.2126 * part(c.redF()) + 0.7152 * part(c.greenF()) + 0.0722 * part(c.blueF());
    };
    auto contrast = [&](const QColor& a, const QColor& b) {
        double x = light(a), y = light(b);
        return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
    };
    for (auto theme : {Theme::Light, Theme::Dark, Theme::Hud}) {
        const auto& c = themeColors(theme);
        INFO("theme " << int(theme));
        for (auto& ground : {c.paper, c.ground, c.surface, c.sheet, c.raised, c.fill, c.chosen}) {
            INFO("on " << ground.name().toStdString());
            CHECK(contrast(c.ink, ground) >= 7);
            CHECK(contrast(c.soft, ground) >= 4.5);
            CHECK(contrast(c.accent, ground) >= 4);
            CHECK(contrast(c.danger, ground) >= 3.5);
            CHECK(contrast(c.faint, ground) >= 2.5);
        }
        CHECK(contrast(c.overAccent, c.accent) >= 4.5);
        CHECK((light(c.paper) < 0.2) == c.dark);
    }
}

TEST_CASE("appearance: check boxes and radio buttons are whole at every interface scale")
{
    app();
    Env env;
    auto shown = [](QAbstractButton& button, double scale) {
        button.setFixedSize(60, 21);  // (an odd height: the square is not on whole points)
        QImage image(QSize(int(60 * scale + 0.5), int(21 * scale + 0.5)), QImage::Format_RGB32);
        image.setDevicePixelRatio(scale);
        image.fill(button.palette().color(QPalette::Window));
        button.render(&image);
        return image;
    };
    for (auto look : {Appearance::Light, Appearance::Dark, Appearance::Hud}) {
        applyAppearance(look);
        for (double scale : {1.0, 1.1, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0})
            for (bool radio : {false, true})
                for (bool on : {false, true}) {
                    INFO("theme " << int(look) << ", scale " << scale << ", radio button " << radio << ", on " << on);
                    QCheckBox check;
                    QRadioButton choice;
                    QAbstractButton& button = radio ? static_cast<QAbstractButton&>(choice) : check;
                    button.setCheckable(true);
                    button.setChecked(on);
                    auto image = shown(button, scale);
                    const QRgb ground = QColor(button.palette().color(QPalette::Window)).rgb();
                    QRect drawn;
                    for (int y = 0; y < image.height(); ++y)
                        for (int x = 0; x < image.width(); ++x)
                            if (image.pixel(x, y) != ground)
                                drawn |= QRect(x, y, 1, 1);
                    // As wide as high, and as wide as it should be: nothing is cut off
                    CHECK(std::abs(drawn.width() - 16 * scale) <= 1);
                    CHECK(std::abs(drawn.height() - drawn.width()) <= 1);
                    // The left edge looks as the right one does, the upper as the lower
                    int unlike = 0;
                    auto differ = [](QRgb a, QRgb b) {
                        return std::max({std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)), std::abs(qBlue(a) - qBlue(b))}) > 24;
                    };
                    for (int i = 0; i < drawn.height(); ++i)
                        unlike += differ(image.pixel(drawn.left(), drawn.top() + i), image.pixel(drawn.right(), drawn.top() + i));
                    for (int i = 0; i < drawn.width(); ++i)
                        unlike += differ(image.pixel(drawn.left() + i, drawn.top()), image.pixel(drawn.left() + i, drawn.bottom()));
                    CHECK(unlike == 0);
                }
    }
    applyAppearance(Appearance::System);
}

TEST_CASE("appearance: Follow system follows the system turning light or dark")
{
    app();
    Env env;
    int changes = 0;
    QObject::connect(&env.context, &AppContext::appearanceChanged, [&] { ++changes; });
    applyAppearance(Appearance::Dark);
    emit QGuiApplication::styleHints()->colorSchemeChanged(Qt::ColorScheme::Light);
    QApplication::processEvents();
    CHECK(changes == 0);  // Dark chosen: the system's change does not matter
    applyAppearance(Appearance::System);
    QApplication::processEvents();
    changes = 0;
    emit QGuiApplication::styleHints()->colorSchemeChanged(Qt::ColorScheme::Dark);
    QApplication::processEvents();
    CHECK(changes == 1);  // PDF pages, notes and the rest drawn again in the new colours
    // The same look and colours as Light or Dark, whichever the system is, on every platform
    bool dark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    applyAppearance(dark ? Appearance::Dark : Appearance::Light);
    auto chosen = QApplication::palette().color(QPalette::Window);
    applyAppearance(Appearance::System);
    CHECK(dynamic_cast<Look*>(QApplication::style()) != nullptr);
    CHECK(QApplication::palette().color(QPalette::Window) == chosen);
}

TEST_CASE("notes: the toolbar wraps instead of hiding buttons")
{
    app();
    Env env;
    NoteEditor editor;
    editor.resize(230, 400);
    editor.show();
    QApplication::processEvents();
    auto* bar = editor.findChild<WrapToolBar*>();
    REQUIRE(bar);
    QSet<int> rows;
    int buttons = 0;
    for (auto* b : bar->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly)) {
        if (!b->isVisible())
            continue;
        ++buttons;
        rows.insert(b->y());
        CHECK(b->geometry().right() < bar->width());  // nothing sticks out or is cut off
    }
    CHECK(buttons >= 12);  // style, B I U S, lists, quote, link, formula, colour
    CHECK(rows.size() >= 2);
    CHECK(editor.findChild<QToolBar*>() == nullptr);
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        editor.grab().save(dir + "/note-toolbar-wrapped.png");
}

TEST_CASE("notes: a note can be moved to the trash from the list, after asking")
{
    app();
    Env env;
    auto paper = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    auto note = env.library.createNote(env.lib, "<p>Idea: preparation</p>", jstr(paper, "key"));
    ItemNotesPanel panel;
    panel.resize(400, 600);
    panel.show();
    panel.setItem(env.lib, qs(jstr(paper, "key")));
    QApplication::processEvents();
    auto* list = panel.findChild<QListWidget*>();
    REQUIRE(list);
    REQUIRE(list->count() == 1);
    list->setCurrentRow(0);
    list->setFocus();
    auto trashed = [&] { return jbool(*env.library.item(env.lib, jstr(note, "key")), "deleted"); };

    QString question;
    answerConfirmation("confirmTrashNote", false, &question);
    QTest::keyClick(list, Qt::Key_Delete);
    REQUIRE(QTest::qWaitFor([&] { return !question.isEmpty(); }));
    CHECK(question.contains("Idea: preparation"));
    CHECK(!trashed());

    question.clear();
    answerConfirmation("confirmTrashNote", true, &question);
    QTest::keyClick(list, Qt::Key_Delete);
    REQUIRE(QTest::qWaitFor([&] { return !question.isEmpty(); }));
    CHECK(trashed());
    CHECK(QTest::qWaitFor([&] { return list->count() == 0; }));
}

TEST_CASE("notes: a formula with nothing in it takes a line, not all the rest of the note")
{
    app();
    for (const char* tex : {"", "$", " ", "{}", "\\,", "\\quad", "\\phantom{x}", "\\mathrm{}", "%"}) {
        const auto m = measureMath(qs(tex), false, 20, 1.25);
        INFO("'", tex, "' ", m.width, " ", m.ascent, " ", m.descent);
        CHECK(m.width < 160);  // (as its source, where there is nothing to draw)
        CHECK(m.width > 0);
        CHECK(std::abs(m.ascent) < 60);
        CHECK(std::abs(m.descent) < 60);
    }
    Env env;
    NoteEditor editor;
    editor.resize(600, 500);
    editor.show();
    editor.setNote(env.lib, qs(jstr(env.library.createNote(env.lib, "<p><span class=\"math\">$$$</span>x</p><table><tr><td>1</td></tr></table><p><span class=\"math\">$$</span></p><p>end</p>"), "key")));
    QApplication::processEvents();
    auto* doc = editor.findChild<NoteTextEdit*>()->document();
    CHECK(doc->size().height() < 400);
    CHECK(doc->lastBlock().layout()->lineCount() == 1);
}

TEST_CASE("notes: a formula is as large measured as it is drawn; Chinese in it as large as its letters")
{
    app();
    for (const char* tex : {"x_y", "\\sqrt{\\frac{a}{b}}", "\\int_0^1 f(x)\\,dx", "\\boxed{a}", "\\text{中文 ab}", "\\begin{pmatrix}a&b\\\\c&d\\end{pmatrix}", "\\nosuch{", "{"})
        for (qreal dpr : {1.0, 1.25, 2.75}) {
            const auto size = measureMath(qs(tex), true, 21, dpr);
            const auto drawn = renderMath(qs(tex), true, 21, Qt::red, dpr);
            INFO(std::string(tex), " ", dpr);
            CHECK(size.image.isNull());
            CHECK(size.ok == drawn.ok);
            CHECK(size.width == doctest::Approx(drawn.width));
            CHECK(size.ascent == doctest::Approx(drawn.ascent));
            CHECK(size.descent == doctest::Approx(drawn.descent));
            CHECK(drawn.image.width() == doctest::Approx(drawn.width * dpr).epsilon(0.02));
            CHECK(mathDrawn(qs(tex), true, 21, Qt::red, dpr));
            CHECK_FALSE(mathDrawn(qs(tex), true, 21, Qt::blue, dpr));
        }
    // an em wide (it was a third more), in a script as small as the letters there
    if (QFontDatabase::families(QFontDatabase::SimplifiedChinese).isEmpty()) {
        MESSAGE("no font here has Chinese: how wide it is is not looked at");
    } else {
        const auto one = measureMath(QString::fromUtf8("\\text{中文中文中文中文中文}"), false, 40, 1);
        CHECK(one.width > 360);
        CHECK(one.width < 440);
        const auto script = measureMath(QString::fromUtf8("x_{\\text{中文中文中文中文中文}}"), false, 40, 1);
        CHECK(script.width > 240);
        CHECK(script.width < 340);
    }
    // the brace is under what it is of, however wide the words under it are
    const auto high = [](const char* tex) { const auto m = measureMath(qs(tex), true, 40, 1); return m.ascent + m.descent; };
    CHECK(high("\\underbrace{qqqq}_{aaaaaaaaaaaaaaaaaaaa}") == doctest::Approx(high("\\underbrace{qqqq}_{aa}")).epsilon(0.03));
    CHECK(high("\\overbrace{qqqq}^{aaaaaaaaaaaaaaaaaaaa}") == doctest::Approx(high("\\overbrace{qqqq}^{aa}")).epsilon(0.03));
}

TEST_CASE("notes: formulas are neither clipped nor blurred")
{
    app();
    // no ink touches the image's edges (the TeX box leaves out ink outside it)
    for (const char* tex : {"x_y", "g_j", "\\int_0^1 f(x)\\,dx", "\\sqrt{y}", "f^2", "\\frac{a}{b}", "a", "b", "\\mathcal{A}"})
        for (qreal size : {9.0, 17.5, 19.0, 24.0})
            for (qreal dpr : {1.0, 2.0, 3.0}) {
                auto m = renderMath(tex, false, size, Qt::black, dpr);
                REQUIRE(m.ok);
                const QImage& img = m.image;
                QString edges;
                for (int x = 0; x < img.width(); ++x) {
                    if (qAlpha(img.pixel(x, 0)))
                        edges += "top ";
                    if (qAlpha(img.pixel(x, img.height() - 1)))
                        edges += "bottom ";
                }
                for (int y = 0; y < img.height(); ++y) {
                    if (qAlpha(img.pixel(0, y)))
                        edges += "left ";
                    if (qAlpha(img.pixel(img.width() - 1, y)))
                        edges += "right ";
                }
                INFO(std::string(tex), " ", size, " ", dpr);
                CHECK(edges.toStdString() == "");
            }

    // drawn pixel for pixel, at 150 % and with the text between pixels
    const qreal dpr = 1.5;
    QTextDocument doc;
    QFont font;
    font.setPixelSize(16);
    doc.setDefaultFont(font);
    FittedImageHandler::install(&doc, &doc)->setColorSource([] { return QColor(Qt::black); });
    QTextCursor c(&doc);
    c.insertText("a ");
    QTextImageFormat f;
    f.setName(mathResourceName("x_y", false));
    c.insertImage(f);
    c.insertText(" b");
    QImage canvas(450, 120, QImage::Format_ARGB32_Premultiplied);
    canvas.setDevicePixelRatio(dpr);
    canvas.fill(Qt::white);
    {
        QPainter p(&canvas);
        p.translate(10.5, 7.25);
        doc.drawContents(&p);
    }
    QImage formula = renderMath("x_y", false, QFontInfo(font).pixelSize() * 1.2, Qt::black, dpr).image;
    formula.setDevicePixelRatio(1);  // compared in device pixels
    QImage expected(formula.size(), QImage::Format_ARGB32_Premultiplied);
    expected.fill(Qt::white);
    {
        QPainter p(&expected);
        p.drawImage(0, 0, formula);
    }
    auto matchesAt = [&](int x0, int y0) {
        for (int y = 0; y < expected.height(); ++y)
            for (int x = 0; x < expected.width(); ++x)
                if (canvas.pixel(x0 + x, y0 + y) != expected.pixel(x, y))
                    return false;
        return true;
    };
    bool found = false;
    for (int y = 0; y + expected.height() <= canvas.height() && !found; ++y)
        for (int x = 0; x + expected.width() <= canvas.width() && !found; ++x)
            found = matchesAt(x, y);
    CHECK(found);
}

TEST_CASE("notes: text size from the preferences and per view, without touching the note")
{
    app();
    Env env;
    env.config.set("/notes/zoom", 125);
    auto note = env.library.createNote(env.lib, "<h1>Title</h1><p>Text <span class=\"math\">$x_y$</span> here</p>");
    auto stored = [&] { return jstr(*env.library.item(env.lib, jstr(note, "key")), "note"); };
    auto before = stored();
    NoteEditor editor;
    editor.resize(500, 400);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    QApplication::processEvents();
    auto* edit = editor.findChild<NoteTextEdit*>();
    REQUIRE(edit);
    auto* button = editor.findChild<QToolButton*>("noteZoom");
    REQUIRE(button);
    CHECK(editor.zoom() == 125);
    CHECK(button->text() == "125%");
    auto height = [&] {  // (without the page's margins, which stay as they are)
        return edit->document()->documentLayout()->documentSize().height() - 2 * edit->document()->documentMargin();
    };
    double size125 = edit->font().pointSizeF(), height125 = height();

    edit->setFocus();
    QTest::keyClick(edit, Qt::Key_Equal, Qt::ControlModifier);
    CHECK(editor.zoom() == 150);
    CHECK(button->text() == "150%");
    CHECK(edit->font().pointSizeF() == doctest::Approx(size125 * 150 / 125));
    CHECK(height() > height125 * 1.12);  // the heading and the formula grow as well
    QWheelEvent wheel(QPointF(50, 50), edit->viewport()->mapToGlobal(QPointF(50, 50)), {}, QPoint(0, -120),
                      Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(edit->viewport(), &wheel);
    CHECK(editor.zoom() == 125);
    QTest::keyClick(edit, Qt::Key_Minus, Qt::ControlModifier);
    CHECK(editor.zoom() == 110);
    QTest::keyClick(edit, Qt::Key_0, Qt::ControlModifier);
    CHECK(editor.zoom() == 125);
    button->click();
    CHECK(editor.zoom() == 125);
    // a new default applies to open notes
    env.config.set("/notes/zoom", 100);
    emit AppContext::get().appearanceChanged();
    CHECK(editor.zoom() == 100);
    editor.flush();
    CHECK(stored() == before);  // only the view changed

    // the undo history survives, and a heading made here follows the size
    edit->moveCursor(QTextCursor::End);
    QTest::keyClicks(edit, "!");
    editor.setZoom(150);
    CHECK(edit->document()->isUndoAvailable());
    emit editor.findChild<QComboBox*>()->activated(2);
    auto block = edit->textCursor().block();
    CHECK(block.blockFormat().headingLevel() == 2);
    auto cf = block.begin().fragment().charFormat();
    CHECK(!cf.hasProperty(QTextFormat::FontPointSize));
    CHECK(cf.property(QTextFormat::FontSizeAdjustment).toInt() == 2);
    double h150 = height();
    editor.setZoom(100);
    CHECK(height() < h150 * 0.8);
}

TEST_CASE("notes: autosaving keeps the whole undo history")
{
    app();
    Env env;
    auto note = env.library.createNote(env.lib, "<p></p>");
    NoteEditor editor;
    editor.resize(500, 400);
    editor.show();
    editor.setNote(env.lib, qs(jstr(note, "key")));
    auto* edit = editor.findChild<NoteTextEdit*>();
    REQUIRE(edit);
    edit->setFocus();
    // each part is saved (as when typing pauses) before the next is typed
    for (const char* part : {"man ", "$x_y$", " can"}) {
        QTest::keyClicks(edit, part);
        editor.flush();
        QApplication::processEvents();
    }
    REQUIRE(countMath(edit->document()) == 1);
    REQUIRE(jstr(*env.library.item(env.lib, jstr(note, "key")), "note").find("can") != std::string::npos);
    auto full = edit->toPlainText();

    // undo goes back past every save, to the empty note, and redo all the way forward
    for (int i = 0; i < 40 && !edit->toPlainText().isEmpty(); ++i)
        QTest::keyClick(edit, Qt::Key_Z, Qt::ControlModifier);
    CHECK(edit->toPlainText().isEmpty());
    CHECK(countMath(edit->document()) == 0);
    for (int i = 0; i < 40 && edit->document()->isRedoAvailable(); ++i)
        QTest::keyClick(edit, Qt::Key_Y, Qt::ControlModifier);
    CHECK(edit->toPlainText() == full);
    CHECK(countMath(edit->document()) == 1);
}

TEST_CASE("sync history: the last syncs, each object once under the last that changed it")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sync-history.json";
    auto change = [](const std::string& key, const std::string& title, const std::string& action, bool incoming) {
        sync::SyncChange c;
        c.libraryId = 1;
        c.library = "Main";
        c.type = "item";
        c.key = key;
        c.kind = "note";
        c.title = title;
        c.action = action;
        c.incoming = incoming;
        return c;
    };
    auto report = [](std::vector<sync::SyncChange> changes) {
        sync::SyncReport r;
        r.changes = std::move(changes);
        return r;
    };
    {
        sync::SyncHistory h(file);
        h.add("server", report({change("NOTE0001", "a", "added", false), change("BOOK0001", "Book", "added", false)}),
              true, "pushed 2");
        h.add("server", report({change("NOTE0001", "abc", "changed", false)}), true, "pushed 1");
        REQUIRE(h.runs().size() == 2);
        CHECK(h.runs()[0]["changes"].size() == 1);
        CHECK(h.runs()[0]["changes"][0]["title"] == "abc");
        REQUIRE(h.runs()[1]["changes"].size() == 1);  // the note moved up to the last sync
        CHECK(h.runs()[1]["changes"][0]["key"] == "BOOK0001");

        // deleted from here: the title comes from before
        sync::SyncChange gone = change("BOOK0001", "", "deleted", false);
        h.add("server", report({gone}), true, "pushed 1");
        CHECK(h.runs()[0]["changes"][0]["title"] == "Book");
        CHECK(h.runs().size() == 2);  // the first sync has nothing left

        // syncs without changes: only the last is kept; failures stay
        h.add("server", report({}), true, "pulled 0, pushed 0");
        h.addFailure("server", "cannot reach the server");
        h.add("server", report({}), true, "pulled 0, pushed 0");
        REQUIRE(h.runs().size() == 4);
        CHECK(h.runs()[0]["changes"].empty());
        CHECK(h.runs()[1]["ok"] == false);
        CHECK(h.runs()[2]["changes"][0]["action"] == "deleted");
    }
    sync::SyncHistory again(file);  // kept in the file
    REQUIRE(again.runs().size() == 4);
    for (int i = 0; i < 40; ++i)
        again.add("server", report({change("N" + std::to_string(i), "x", "added", true)}), true, "pulled 1");
    CHECK(again.runs().size() == sync::SyncHistory::kMaxRuns);

    SyncHistoryWindow window;
    window.reload(again);
    auto* tree = window.findChild<QTreeWidget*>("syncHistory");
    REQUIRE(tree);
    CHECK(tree->topLevelItemCount() == sync::SyncHistory::kMaxRuns);
    auto* first = tree->topLevelItem(0);
    CHECK(first->text(0).contains("1 received"));
    REQUIRE(first->childCount() == 1);
    CHECK(first->child(0)->text(0).contains("Note"));
    CHECK(first->child(0)->text(1) == "Added");
    CHECK(tree->isColumnHidden(2));  // no other program's changes: no By column

    // ournotes-cli synced what an agent changed
    auto agent = change("BOOK0002", "Renamed", "changed", false);
    agent.by = "ournotes-cli";
    sync::SyncHistory(file, "ournotes-cli").add("server", report({agent}), true, "pushed 1");
    CHECK(again.reload());
    window.reload(again);
    CHECK(!tree->isColumnHidden(2));
    CHECK(tree->topLevelItem(0)->text(0).contains("synced by ournotes-cli"));
    CHECK(tree->topLevelItem(0)->child(0)->text(2) == "ournotes-cli");
    CHECK(tree->topLevelItem(1)->child(0)->text(2).isEmpty());

    // a day's reading time: by its day, not its key
    auto log = change("readingLog_20261107_DEVICE01", "readingLog_20261107_DEVICE01", "changed", false);
    log.type = log.kind = "setting";
    again.add("server", report({log}), true, "pushed 1");
    window.reload(again);
    CHECK(tree->topLevelItem(0)->child(0)->text(0) ==
          "↑ Reading time  " + QLocale().toString(QDate(2026, 11, 7), QLocale::ShortFormat));
    // where one is in a note or a PDF: by its title
    auto place = change("lastNotePlace_NOTE0001", "abc", "changed", true);
    place.type = place.kind = "setting";
    again.add("server", report({place}), true, "pulled 1");
    window.reload(again);
    CHECK(tree->topLevelItem(0)->child(0)->text(0) == "↓ Reading place  “abc”");
}

TEST_CASE("storage window: this computer's disk and libraries, and the sync target's")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto paper = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    env.library.createNote(env.lib, "<p>A note</p>", jstr(paper, "key"));
    env.library.importAttachment(env.lib, file, jstr(paper, "key"));
    StorageWindow window;
    window.show();
    // no target yet
    window.refresh();
    REQUIRE(QTest::qWaitFor([&] { return !window.isLoading(); }, 10000));
    auto* local = window.findChild<QTreeWidget*>("localLibraries");
    REQUIRE(local->topLevelItemCount() == 1);
    CHECK(local->topLevelItem(0)->text(1) == "1");  // items
    CHECK(local->topLevelItem(0)->text(2) == "1");  // notes
    CHECK(local->topLevelItem(0)->text(4) == "1");  // files
    CHECK(local->topLevelItem(0)->text(5).isEmpty());  // none missing
    CHECK(window.findChild<QLabel*>("localFiles")->text().startsWith("1 file,"));
    CHECK(window.findChild<QLabel*>("otherFiles")->text().startsWith("0 files"));
    CHECK(window.findChild<QLabel*>("localDisk")->text().contains("free of"));
    CHECK(window.findChild<QLabel*>("targetState")->text().contains("No sync target"));

    // a folder, synced to
    SyncTarget target;
    target.id = "folder1";
    target.name = "USB stick";
    target.kind = "local";
    target.path = pathString(tmp.path / "folder");
    env.config.upsertTarget(target);
    env.config.setActiveTarget("folder1");
    {
        Library lib(env.library.dataDir());
        sync::LocalTransport transport(tmp.path / "folder");
        REQUIRE(sync::SyncEngine(lib, transport, "folder1").syncAll().errors.empty());
    }
    window.refresh();
    REQUIRE(QTest::qWaitFor([&] { return !window.isLoading(); }, 10000));
    auto* there = window.findChild<QTreeWidget*>("targetLibraries");
    REQUIRE(there->isVisible());
    REQUIRE(there->topLevelItemCount() == 1);
    CHECK(there->topLevelItem(0)->text(1) == "owner");
    CHECK(there->topLevelItem(0)->text(3) == "1");  // items
    CHECK(there->topLevelItem(0)->text(6) == "1");  // files
    CHECK(window.findChild<QLabel*>("server")->text().startsWith("a folder"));
    CHECK_FALSE(window.findChild<QLabel*>("targetTranslated")->isVisible());  // (only a server does that)
    CHECK(window.findChild<QLabel*>("targetDisk")->text().contains("free of"));
    // an attachment whose file is not here: counted apart, named in its tooltip
    env.library.createItem(env.lib, Json{{"itemType", "attachment"},
                                         {"linkMode", "imported_file"},
                                         {"parentItem", jstr(paper, "key")},
                                         {"filename", "Never downloaded.pdf"}});
    window.refresh();
    REQUIRE(QTest::qWaitFor([&] { return !window.isLoading(); }, 10000));
    CHECK(local->topLevelItem(0)->text(4) == "1");
    CHECK(local->topLevelItem(0)->text(5) == "1");
    CHECK(local->topLevelItem(0)->toolTip(5).contains("Never downloaded.pdf"));
    CHECK(window.findChild<QLabel*>("localFiles")->text().contains("1 missing"));
    // the disks' bars filled as far as they are used (once eased in)
    QTest::qWait(1500);
    for (auto* bar : window.findChildren<FancyProgressBar*>())
        CHECK(bar->fraction() > 0);
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        window.grab().save(dir + "/storage-window.png");
}

TEST_CASE("what a server has translated this month, from its status")
{
    CHECK_FALSE(translationAllowance(Json()));
    CHECK_FALSE(translationAllowance(Json{{"version", "0.2.4"}}));
    CHECK_FALSE(translationAllowance(Json{{"translation", nullptr}}));  // (no key)
    auto a = translationAllowance(Json{{"translation", {{"used", 1234}, {"limit", 480000}}}});
    REQUIRE(a);
    CHECK(a->inWords() == "1,234 of 480,000 characters");
    CHECK(a->part() == doctest::Approx(0.00257).epsilon(0.01));
    CHECK(TranslationAllowance{5, 0}.part() == 1);
    CHECK(TranslationAllowance::startsAnew().startsWith("1 "));
}

TEST_CASE("storage window: the server line has the window's width and shows all of its text, also on macOS")
{
    app();
    Env env;
    TempDir tmp;
    SyncTarget target;
    target.id = "folder1";
    target.name = "USB stick";
    target.kind = "local";
    target.path = pathString(tmp.path / "a folder with a rather long name, so that the line is long");
    env.config.upsertTarget(target);
    env.config.setActiveTarget("folder1");
    {
        Library lib(env.library.dataDir());
        sync::LocalTransport transport(target.path);
        REQUIRE(sync::SyncEngine(lib, transport, "folder1").syncAll().errors.empty());
    }
    // macOS's style keeps a form's fields at their size hint: a wrapped label stayed
    // narrow, and lost what did not fit ("ournotesd 0.1.14," and no more)
    struct MacForms : QProxyStyle {
        int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                      QStyleHintReturn* data) const override
        {
            return hint == SH_FormLayoutFieldGrowthPolicy ? QFormLayout::FieldsStayAtSizeHint
                                                          : QProxyStyle::styleHint(hint, option, widget, data);
        }
    } style;
    StorageWindow window;
    for (auto* form : window.findChildren<QFormLayout*>())
        if (form->parentWidget())
            form->parentWidget()->setStyle(&style);
    window.resize(760, 680);
    window.show();
    window.refresh();
    REQUIRE(QTest::qWaitFor([&] { return !window.isLoading(); }, 10000));
    QApplication::processEvents();
    auto* server = window.findChild<QLabel*>("server");
    REQUIRE(server->text().startsWith("a folder"));
    CHECK(server->width() > window.width() / 2);
    CHECK(server->height() >= server->heightForWidth(server->width()));
    for (auto* form : window.findChildren<QFormLayout*>())
        if (form->parentWidget())
            form->parentWidget()->setStyle(nullptr);
}

// macOS's style keeps a form's fields at their size hint (other styles let them grow).
struct MacFormsStyle : QProxyStyle {
    int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget, QStyleHintReturn* data) const override
    {
        return hint == SH_FormLayoutFieldGrowthPolicy ? QFormLayout::FieldsStayAtSizeHint
                                                      : QProxyStyle::styleHint(hint, option, widget, data);
    }
};

TEST_CASE("preferences: the formula colour's hint is one line, also on macOS")
{
    app();
    Env env;
    SyncController sync;
    MacFormsStyle style;
    PreferencesDialog dialog(&sync);
    for (auto* form : dialog.findChildren<QFormLayout*>())
        if (form->parentWidget())
            form->parentWidget()->setStyle(&style);
    dialog.show();
    dialog.showPage(PreferencesDialog::Reading);
    QApplication::processEvents();
    auto* hint = dialog.findChild<QLabel*>("formulaColorHint");
    REQUIRE(hint);
    REQUIRE(hint->isVisible());
    // squeezed beside the colour's menu, it wrapped onto two lines and lost part of the second
    CHECK(hint->width() >= hint->fontMetrics().horizontalAdvance(hint->text()));
    CHECK(hint->height() >= hint->fontMetrics().height());
    for (auto* form : dialog.findChildren<QFormLayout*>())
        if (form->parentWidget())
            form->parentWidget()->setStyle(nullptr);
}

TEST_CASE("main window: what another program changes shows at once; its own sync is not taken for that")
{
    app();
    Env env;
    TempDir tmp;
    SyncTarget target;
    target.id = "folder1";
    target.name = "Shared folder";
    target.kind = "local";
    target.path = pathString(tmp.path / "folder");
    env.config.upsertTarget(target);
    env.config.setActiveTarget("folder1");
    env.config.set("/sync/auto", false);
    auto paper = jstr(env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Before"}}), "key");
    MainWindow window;
    window.resize(1000, 700);
    window.show();
    QApplication::processEvents();
    int elsewhere = 0;
    QObject::connect(&env.context, &AppContext::changedElsewhere, [&] { ++elsewhere; });
    auto* model = window.findChild<ItemsModel*>();
    REQUIRE(model);
    auto shownTitle = [&] {
        for (int r = 0; r < model->rowCount(); ++r)
            if (model->index(r, 0).data().toString() == "After")
                return true;
        return false;
    };
    // ournotes-cli, an agent: another connection to the same database
    {
        Library other(env.library.dataDir());
        other.updateItem(env.lib, paper, [](Json& d) { d["title"] = "After"; });
    }
    CHECK(QTest::qWaitFor([&] { return elsewhere == 1; }, 5000));
    CHECK(QTest::qWaitFor(shownTitle, 3000));
    // the app's sync writes on a connection of its own: not another program's
    auto* sync = window.findChild<SyncController*>();
    REQUIRE(sync);
    bool done = false;
    QObject::connect(sync, &SyncController::finished, [&] { done = true; });
    sync->syncNow();
    REQUIRE(QTest::qWaitFor([&] { return done; }, 20000));
    QTest::qWait(2500);
    CHECK(elsewhere == 1);

    // while the app writes on other connections for long (the full-text index): what it
    // writes is its own, what ournotes-cli writes meanwhile is seen at once
    auto shown = [&](const char* title) {
        return [&, title] {
            for (int r = 0; r < model->rowCount(); ++r)
                if (model->index(r, 0).data().toString() == title)
                    return true;
            return false;
        };
    };
    auto cliRetitles = [&](const char* title) {
        Library cli(env.library.dataDir());
        cli.setOrigin("ournotes-cli");  // as its main() does
        cli.updateItem(env.lib, paper, [&](Json& d) { d["title"] = title; });
    };
    env.context.beginOwnWrites();
    {
        Library own(env.library.dataDir());
        own.updateItem(env.lib, paper, [](Json& d) { d["title"] = "Own"; });
    }
    QTest::qWait(2500);
    CHECK(elsewhere == 1);
    cliRetitles("By an agent");
    CHECK(QTest::qWaitFor([&] { return elsewhere == 2; }, 5000));
    CHECK(QTest::qWaitFor(shown("By an agent"), 3000));
    // just before the app's own writes end: seen after
    cliRetitles("By an agent again");
    env.context.endOwnWrites();
    CHECK(QTest::qWaitFor([&] { return elsewhere == 3; }, 5000));
    CHECK(QTest::qWaitFor(shown("By an agent again"), 3000));
}

TEST_CASE("sync history: filled by the syncs the app runs")
{
    app();
    Env env;
    TempDir folder;
    SyncTarget target;
    target.id = "folder1";
    target.name = "USB stick";
    target.kind = "local";
    target.path = pathString(folder.path);
    env.config.upsertTarget(target);
    env.config.setActiveTarget("folder1");
    env.config.set("/sync/auto", false);
    auto paper = env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Synced Book"}});
    SyncController sync;
    bool done = false;
    QObject::connect(&sync, &SyncController::finished, [&] { done = true; });
    sync.syncNow();
    REQUIRE(QTest::qWaitFor([&] { return done; }, 10000));
    auto& runs = sync.history().runs();
    REQUIRE(runs.size() == 1);
    CHECK(runs[0]["target"] == "USB stick");
    CHECK(runs[0]["ok"] == true);
    bool listed = false;
    for (auto& c : runs[0]["changes"])
        listed |= c["key"] == jstr(paper, "key") && c["title"] == "Synced Book" && c["incoming"] == false;
    CHECK(listed);
    CHECK(fs::exists(env.library.dataDir() / "sync-history.json"));

    // ournotes-cli changes it and syncs while the app runs: its sync shows here soon
    bool changed = false;
    QObject::connect(&sync, &SyncController::historyChanged, [&] { changed = true; });
    {
        Library cli(env.library.dataDir());
        cli.setOrigin("ournotes-cli");
        cli.updateItem(env.lib, jstr(paper, "key"), [](Json& d) { d["title"] = "Renamed by an agent"; });
        auto transport = makeTransport(target);
        sync::SyncEngine engine(cli, *transport, target.id);
        sync::SyncHistory(cli.dataDir() / "sync-history.json", "ournotes-cli")
            .add(target.name, engine.syncAll(), true, "pushed 1");
    }
    REQUIRE(QTest::qWaitFor([&] { return changed; }, 5000));
    REQUIRE(runs.size() == 1);  // the book was the first sync's only change, now under this one
    CHECK(runs[0]["by"] == "ournotes-cli");
    REQUIRE(runs[0]["changes"].size() == 1);
    CHECK(runs[0]["changes"][0]["by"] == "ournotes-cli");
    CHECK(runs[0]["changes"][0]["title"] == "Renamed by an agent");
}

TEST_CASE("sync: what another computer changed shows in the open PDF, beside it and in the item pane")
{
    app();
    Env env;
    TempDir tmp;  // the folder both computers sync through, and the other computer's library
    SyncTarget target;
    target.id = "folder1";
    target.name = "Shared folder";
    target.kind = "local";
    target.path = pathString(tmp.path / "folder");
    env.config.upsertTarget(target);
    env.config.setActiveTarget("folder1");
    env.config.set("/sync/auto", false);
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto paperKey = jstr(env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}}), "key");
    auto noteKey = jstr(env.library.createNote(env.lib, "<p>First words</p>", paperKey), "key");
    auto attKey = jstr(env.library.importAttachment(env.lib, file, paperKey), "key");
    auto annKey = jstr(env.library.createItem(
                           env.lib, Json{{"itemType", "annotation"},
                                         {"parentItem", attKey},
                                         {"annotationType", "highlight"},
                                         {"annotationColor", "#ffd400"},
                                         {"annotationText", "Hello"},
                                         {"annotationComment", ""},
                                         {"annotationPosition", Json{{"pageIndex", 0}, {"rects", Json::array({Json::array({72, 690, 160, 710})})}}}}),
                       "key");
    SyncController sync;
    bool done = false;
    QObject::connect(&sync, &SyncController::finished, [&](bool ok, const QString& summary) {
        INFO(summary.toStdString());
        CHECK(ok);
        done = true;
    });
    auto syncHere = [&] {
        done = false;
        sync.syncNow();
        REQUIRE(QTest::qWaitFor([&] { return done; }, 20000));
        QTest::qWait(100);  // the reloads after it
    };
    Library other(tmp.path / "other");
    auto syncThere = [&] {
        sync::LocalTransport transport(tmp.path / "folder");
        REQUIRE(sync::SyncEngine(other, transport, "folder1").syncAll().errors.empty());
    };
    syncHere();
    syncThere();
    auto there = other.libraryByUid(env.library.library(env.lib)->uid)->id;

    // here, the PDF open: the top note beside it, the paper's info in the other tab
    ReaderTab tab(env.lib, qs(attKey));
    tab.resize(1200, 900);
    tab.show();
    QApplication::processEvents();
    auto* view = tab.view();
    auto* editor = tab.findChild<NoteEditor*>();
    REQUIRE(editor);
    REQUIRE(editor->key() == qs(noteKey));
    auto* noteText = editor->findChild<NoteTextEdit*>();
    auto* info = tab.findChild<InfoEditor*>();
    REQUIRE(info);
    auto title = [&]() -> AutoTextEdit* {
        for (auto* e : info->findChildren<AutoTextEdit*>())
            if (e->toPlainText().startsWith("Paper"))
                return e;
        return nullptr;
    };
    REQUIRE(title());
    CHECK(view->commentBadgeRect(qs(annKey)).isEmpty());
    int notes = tab.findChild<QListWidget*>()->count();
    view->setFocus();  // (with the focus in the info form, it would wait until that is left)

    // there: a comment, the note edited, a new note, the title changed
    other.updateItem(there, annKey, [](Json& d) { d["annotationComment"] = "Why?"; });
    other.updateItem(there, noteKey, [](Json& d) { d["note"] = "<p>First words, and more</p>"; });
    other.createNote(there, "<p>A second note</p>", paperKey);
    other.updateItem(there, paperKey, [](Json& d) { d["title"] = "Paper, retitled"; });
    syncThere();
    syncHere();
    // (reloaded on a timer, which a busy computer runs late)
    CHECK(QTest::qWaitFor([&] { return tab.findChild<QListWidget*>()->count() == notes + 1; }, 5000));
    CHECK(!view->commentBadgeRect(qs(annKey)).isEmpty());
    auto cards = tab.findChildren<AnnotationCard*>();
    REQUIRE(cards.size() == 1);
    CHECK(jstr(cards[0]->data(), "annotationComment") == "Why?");
    CHECK(noteText->toPlainText().toStdString() == "First words, and more");
    CHECK(tab.findChild<QListWidget*>()->count() == notes + 1);
    REQUIRE(title());
    CHECK(title()->toPlainText().toStdString() == "Paper, retitled");

    // a field being typed in here is left alone (it is saved when left)
    title()->setFocus();
    title()->moveCursor(QTextCursor::End);
    QTest::keyClicks(title(), " typed here");
    other.updateItem(there, paperKey, [](Json& d) { d["date"] = "2024"; });
    syncThere();
    syncHere();
    REQUIRE(title());
    CHECK(title()->hasFocus());
    CHECK(title()->toPlainText().toStdString() == "Paper, retitled typed here");
    // left: what was typed is kept, and what came meanwhile shown
    view->setFocus();
    QTest::qWait(100);
    CHECK(jstr(*env.library.item(env.lib, paperKey), "title") == "Paper, retitled typed here");
    bool dateShown = false;
    for (auto* e : info->findChildren<QLineEdit*>())
        dateShown |= e->text() == "2024";
    CHECK(dateShown);
}

TEST_CASE("sync: another computer's push is pulled by itself, at once")
{
    app();
    Env env;
    TempDir tmp;
    SyncTarget target;
    target.id = "folder1";
    target.name = "Shared folder";
    target.kind = "local";
    target.path = pathString(tmp.path / "folder");
    env.config.upsertTarget(target);
    env.config.setActiveTarget("folder1");
    env.config.set("/sync/auto", true);
    auto paperKey = jstr(env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Here"}}), "key");
    SyncController sync;
    CHECK(sync.isWatching());
    int syncs = 0;
    QObject::connect(&sync, &SyncController::finished, [&](bool ok, const QString& summary) {
        INFO(summary.toStdString());
        CHECK(ok);
        ++syncs;
    });
    sync.syncNow();
    REQUIRE(QTest::qWaitFor([&] { return syncs == 1; }, 20000));

    // the other computer: gets it, writes, sends it
    Library other(tmp.path / "other");
    auto syncThere = [&] {
        sync::LocalTransport transport(tmp.path / "folder");
        REQUIRE(sync::SyncEngine(other, transport, "folder1").syncAll().errors.empty());
    };
    syncThere();
    auto there = other.libraryByUid(env.library.library(env.lib)->uid)->id;
    other.updateItem(there, paperKey, [](Json& d) { d["title"] = "Changed there"; });
    syncThere();

    // here, nobody syncing: it comes in a few seconds (a folder is looked at every 3)
    REQUIRE(QTest::qWaitFor([&] { return jstr(*env.library.item(env.lib, paperKey), "title") == "Changed there"; },
                            sync::LocalTransport::kPollSeconds * 1000 + 5000));
    CHECK(QTest::qWaitFor([&] { return syncs == 2; }, 5000));  // (its end is told after what it pulled is in)
    // and its own sync (nothing new) is not taken for another computer's
    QTest::qWait(sync::LocalTransport::kPollSeconds * 1000 + 500);
    CHECK(syncs == 2);

    // off with automatic syncs
    env.config.set("/sync/auto", false);
    sync.reloadSettings();
    CHECK(!sync.isWatching());
}

TEST_CASE("library: a PDF dropped on a collection or an item goes there")
{
    app();
    Env env;
    TempDir tmp;
    auto pdf = tmp.path / "datasheet.pdf";
    writeSamplePdf(pdf);
    auto datasheets = jstr(env.library.createCollection(env.lib, "Datasheet"), "key");
    auto other = jstr(env.library.createCollection(env.lib, "Other"), "key");
    auto book = env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "TMS"}});
    env.library.addToCollection(env.lib, datasheets, {jstr(book, "key")});
    LibraryView view;
    view.resize(1200, 700);
    view.show();
    auto* tree = view.findChild<CollectionTree*>();
    REQUIRE(tree);
    tree->selectScope({env.lib, ScopeKind::Collection, other});
    QApplication::processEvents();

    auto dropOn = [&](QWidget* target, QPoint at) {
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(qpath(pdf))});
        QDragEnterEvent enter(at, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(target, &enter);
        QDragMoveEvent move(at, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(target, &move);
        QDropEvent drop(at, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(target, &drop);
        QApplication::processEvents();
        return drop.isAccepted();
    };
    auto attachments = [&] {
        std::vector<Json> out;
        for (auto& d : env.library.allItems(env.lib))
            if (jstr(d, "itemType") == "attachment")
                out.push_back(d);
        return out;
    };

    // onto a collection that is not the one shown
    QTreeWidgetItem* target = nullptr;
    for (QTreeWidgetItemIterator it(tree); *it; ++it)
        if ((*it)->text(0) == "Datasheet")
            target = *it;
    REQUIRE(target);
    CHECK(dropOn(tree->viewport(), tree->visualItemRect(target).center()));
    auto added = attachments();
    REQUIRE(added.size() == 1);
    CHECK(jstr(added[0], "parentItem").empty());
    CHECK(env.library.collectionItemKeys(env.lib, datasheets).count(jstr(added[0], "key")));
    CHECK(!env.library.collectionItemKeys(env.lib, other).count(jstr(added[0], "key")));

    // onto an item: its attachment
    tree->selectScope({env.lib, ScopeKind::Collection, datasheets});
    QApplication::processEvents();
    auto* items = view.findChild<QTreeView*>("itemsView");
    if (!items)
        for (auto* t : view.findChildren<QTreeView*>())
            if (t != tree && qobject_cast<ItemsModel*>(t->model()))
                items = t;
    REQUIRE(items);
    QModelIndex row;
    for (int r = 0; r < items->model()->rowCount(); ++r)
        if (items->model()->index(r, 0).data().toString() == "TMS")
            row = items->model()->index(r, 0);
    REQUIRE(row.isValid());
    CHECK(dropOn(items->viewport(), items->visualRect(row).center()));
    bool attached = false;
    for (auto& a : attachments())
        attached |= jstr(a, "parentItem") == jstr(book, "key");
    CHECK(attached);
}

TEST_CASE("library: items dragged onto another library or one of its collections are copied there")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto group = env.library.createLibrary("Group");
    auto reading = jstr(env.library.createCollection(group, "Reading"), "key");
    auto paper = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    env.library.importAttachment(env.lib, file, jstr(paper, "key"));
    auto lone = env.library.importAttachment(env.lib, file, "", false, "A PDF on its own");
    LibraryView view;
    view.resize(1200, 700);
    view.show();
    auto* tree = view.findChild<CollectionTree*>();
    tree->selectScope({env.lib, ScopeKind::Library, {}});
    tree->expandAll();
    QApplication::processEvents();
    QTreeView* items = nullptr;
    for (auto* t : view.findChildren<QTreeView*>())
        if (qobject_cast<ItemsModel*>(t->model()))
            items = t;
    REQUIRE(items);
    auto* model = static_cast<ItemsModel*>(items->model());
    auto rowOf = [&](const QString& title) {
        for (int r = 0; r < model->rowCount(); ++r)
            if (model->index(r, 0).data().toString() == title)
                return model->index(r, 0);
        return QModelIndex();
    };
    auto node = [&](const QString& name) -> QTreeWidgetItem* {
        auto found = tree->findItems(name, Qt::MatchExactly | Qt::MatchRecursive);
        return found.size() == 1 ? found[0] : nullptr;
    };
    auto drop = [&](const QModelIndex& row, QTreeWidgetItem* onto) {
        REQUIRE(row.isValid());
        REQUIRE(onto);
        std::unique_ptr<QMimeData> mime(model->mimeData({row}));
        QPoint at = tree->visualItemRect(onto).center();
        QDragEnterEvent enter(at, Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(tree->viewport(), &enter);
        QDragMoveEvent move(at, Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(tree->viewport(), &move);
        CHECK(move.isAccepted());
        QDropEvent dropped(at, Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(tree->viewport(), &dropped);
        QApplication::processEvents();
    };
    auto inGroup = [&](const std::string& title) {
        std::vector<Json> found;
        for (auto& d : env.library.allItems(group))
            if (jstr(d, "title") == title)
                found.push_back(d);
        return found;
    };
    // the paper, with its PDF, onto the other library
    drop(rowOf("Paper"), node("Group"));
    REQUIRE(inGroup("Paper").size() == 1);
    auto copy = inGroup("Paper")[0];
    CHECK(jstr(copy, "key") != jstr(paper, "key"));
    auto pdfs = env.library.children(group, jstr(copy, "key"));
    REQUIRE(pdfs.size() == 1);
    CHECK(env.library.attachmentFileExists(group, pdfs[0]));
    // a PDF on its own, onto a collection of it
    drop(rowOf("A PDF on its own"), node("Reading"));
    REQUIRE(inGroup("A PDF on its own").size() == 1);
    CHECK(inGroup("A PDF on its own")[0]["collections"] == Json::array({reading}));
    CHECK(env.library.attachmentFileExists(group, inGroup("A PDF on its own")[0]));
    // where they came from, they stay
    CHECK(env.library.item(env.lib, jstr(paper, "key")));
    CHECK(env.library.item(env.lib, jstr(lone, "key")));
    CHECK(env.library.children(env.lib, jstr(paper, "key")).size() == 1);

    // a PDF synced, not downloaded (files on demand): downloaded first, then copied with it
    auto usb = tmp.path / "usb";
    SyncTarget target;
    target.id = "usb";
    target.name = "USB stick";
    target.kind = "local";
    target.path = pathString(usb);
    env.config.upsertTarget(target);
    env.config.setActiveTarget("usb");
    env.config.set("/sync/auto", false);
    {
        sync::LocalTransport transport(usb);
        REQUIRE(sync::SyncEngine(env.library, transport, "usb").syncAll().errors.empty());
    }
    auto pdf = env.library.children(env.lib, jstr(paper, "key"))[0];
    fs::remove_all(env.library.attachmentFile(env.lib, pdf).parent_path());
    QStringList said;
    QObject::connect(&view, &LibraryView::statusMessage, [&](const QString& text) { said << text; });
    QString warning;
    QTimer closer;  // answers the message that says why nothing was copied
    QObject::connect(&closer, &QTimer::timeout, [&] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            warning = box->text();
            box->accept();
        }
    });
    closer.start(20);
    // its drive not there: nothing copied, and why
    fs::rename(usb, tmp.path / "usb-away");
    drop(rowOf("Paper"), node("Group"));
    REQUIRE(QTest::qWaitFor([&] { return !warning.isEmpty(); }, 10000));
    CHECK(warning.contains("Nothing was copied"));
    CHECK(warning.contains("paper.pdf"));
    CHECK(inGroup("Paper").size() == 1);
    fs::remove_all(usb);
    fs::rename(tmp.path / "usb-away", usb);
    // there
    said.clear();
    drop(rowOf("Paper"), node("Group"));
    REQUIRE(QTest::qWaitFor([&] { return inGroup("Paper").size() == 2; }, 10000));
    CHECK(said.value(0) == "Downloading 1 file to copy…");
    CHECK(said.value(1).isEmpty());
    for (auto& copy : inGroup("Paper")) {
        auto pdfs = env.library.children(group, jstr(copy, "key"));
        REQUIRE(pdfs.size() == 1);
        CHECK(env.library.attachmentFileExists(group, pdfs[0]));
    }
    CHECK(env.library.attachmentFileExists(env.lib, pdf));
}

TEST_CASE("collections: a drag within four rows of the top or bottom scrolls, faster nearer the edge")
{
    app();
    Env env;
    for (int i = 0; i < 80; ++i)
        env.library.createCollection(env.lib, "Collection " + std::to_string(100 + i));
    env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Paper"}});
    LibraryView view;
    view.resize(1000, 700);
    view.show();
    QApplication::processEvents();
    auto* tree = view.findChild<CollectionTree*>();
    auto* bar = tree->verticalScrollBar();
    REQUIRE(bar->maximum() > 0);
    auto* model = view.findChild<ItemsModel*>();
    REQUIRE(model);
    std::unique_ptr<QMimeData> mime(model->mimeData({model->index(0, 0)}));
    int row = tree->visualItemRect(tree->topLevelItem(0)).height();
    int h = tree->viewport()->height();
    REQUIRE(h > 12 * row);  // the zones are four rows each
    int x = tree->viewport()->width() / 2;
    auto hold = [&](int y, int ms) {  // the scrolling done with the drag held there
        bar->setValue(bar->maximum() / 2);
        QPoint at(x, y);
        QDragEnterEvent enter(at, Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(tree->viewport(), &enter);
        QDragMoveEvent move(at, Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(tree->viewport(), &move);
        int from = bar->value();
        QTest::qWait(ms);
        int scrolled = bar->value() - from;
        QDragLeaveEvent leave;
        QApplication::sendEvent(tree->viewport(), &leave);
        return scrolled;
    };
    int slow = hold(h - row * 7 / 2, 400);  // three and a half rows from the bottom
    int fast = hold(h - row / 3, 400);       // at the very bottom
    CAPTURE(slow);
    CAPTURE(fast);
    CHECK(slow > 0);
    CHECK(fast > 4 * slow);
    CHECK(hold(h - row * 9 / 2, 400) == 0);  // four and a half rows away: not
    CHECK(hold(row * 7 / 2, 400) < 0);      // near the top: up
    // dropped: no more scrolling
    bar->setValue(bar->maximum() / 2);
    QPoint at(x, h - row / 3);
    QDragEnterEvent enter(at, Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(tree->viewport(), &enter);
    QDragMoveEvent move(at, Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(tree->viewport(), &move);
    QTest::qWait(100);
    QDropEvent dropped(at, Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(tree->viewport(), &dropped);
    int after = bar->value();
    QTest::qWait(300);
    CHECK(bar->value() == after);
}

TEST_CASE("library: a PDF item dragged onto an item becomes its attachment, the target lit up")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "tms320.pdf";
    writeSamplePdf(file);
    auto datasheets = jstr(env.library.createCollection(env.lib, "Datasheet"), "key");
    auto book = env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "TMS"}});
    auto pdf = env.library.importAttachment(env.lib, file, "");
    env.library.addToCollection(env.lib, datasheets, {jstr(book, "key"), jstr(pdf, "key")});
    LibraryView view;
    view.resize(1200, 700);
    view.show();
    auto* tree = view.findChild<CollectionTree*>();
    tree->selectScope({env.lib, ScopeKind::Collection, datasheets});
    QApplication::processEvents();
    QTreeView* items = nullptr;
    for (auto* t : view.findChildren<QTreeView*>())
        if (qobject_cast<ItemsModel*>(t->model()))
            items = t;
    REQUIRE(items);
    auto* model = static_cast<ItemsModel*>(items->model());
    auto rowOf = [&](const QString& title) {
        for (int r = 0; r < model->rowCount(); ++r)
            if (model->index(r, 0).data().toString() == title)
                return model->index(r, 0);
        return QModelIndex();
    };
    auto target = rowOf("TMS"), dragged = rowOf(jqs(pdf, "title"));
    REQUIRE(target.isValid());
    REQUIRE(dragged.isValid());
    std::unique_ptr<QMimeData> mime(model->mimeData({dragged}));
    REQUIRE(mime->hasFormat(kItemsMime));
    CHECK(mime->hasUrls());  // its file, for dropping outside the app

    // the window does not import the list's own items as files
    MainWindow window;
    QDragEnterEvent intoWindow(QPoint(10, 10), Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&window, &intoWindow);
    CHECK(!intoWindow.isAccepted());

    QPoint at = items->visualRect(target).center();
    QDragEnterEvent enter(at, Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(items->viewport(), &enter);
    QDragMoveEvent move(at, Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(items->viewport(), &move);
    CHECK(move.isAccepted());
    // lit up like a selected row, at its far end where there is no text
    auto shot = items->viewport()->grab().toImage();
    QRect r = items->visualRect(target);
    QColor lit = shot.pixelColor(QPoint(r.right() - 4, r.center().y()) * shot.devicePixelRatio());
    QColor highlight = items->palette().color(QPalette::Highlight);
    CHECK(std::abs(lit.red() - highlight.red()) + std::abs(lit.green() - highlight.green()) +
              std::abs(lit.blue() - highlight.blue()) < 60);
    QDropEvent drop(at, Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(items->viewport(), &drop);
    QApplication::processEvents();
    CHECK(jstr(*env.library.item(env.lib, jstr(pdf, "key")), "parentItem") == jstr(book, "key"));
    int attachments = 0;
    for (auto& d : env.library.allItems(env.lib))
        attachments += jstr(d, "itemType") == "attachment";
    CHECK(attachments == 1);  // moved, not imported again

    // a collection a drag hovers on is lit up too
    QTreeWidgetItem* coll = nullptr;
    for (QTreeWidgetItemIterator it(tree); *it; ++it)
        if ((*it)->text(0) == "Datasheet")
            coll = *it;
    REQUIRE(coll);
    tree->selectScope({env.lib, ScopeKind::Library, {}});
    QApplication::processEvents();
    std::unique_ptr<QMimeData> bookMime(model->mimeData({rowOf("TMS")}));
    QPoint onColl = tree->visualItemRect(coll).center();
    QDragEnterEvent enterTree(onColl, Qt::CopyAction, bookMime.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(tree->viewport(), &enterTree);
    QDragMoveEvent moveTree(onColl, Qt::CopyAction, bookMime.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(tree->viewport(), &moveTree);
    CHECK(moveTree.isAccepted());
    shot = tree->viewport()->grab().toImage();
    QRect cr = tree->visualItemRect(coll);
    lit = shot.pixelColor(QPoint(cr.right() - 4, cr.center().y()) * shot.devicePixelRatio());
    highlight = tree->palette().color(QPalette::Highlight);
    CHECK(std::abs(lit.red() - highlight.red()) + std::abs(lit.green() - highlight.green()) +
              std::abs(lit.blue() - highlight.blue()) < 60);
    QDragLeaveEvent leave;
    QApplication::sendEvent(tree->viewport(), &leave);
    shot = tree->viewport()->grab().toImage();
    lit = shot.pixelColor(QPoint(cr.right() - 4, cr.center().y()) * shot.devicePixelRatio());
    CHECK(std::abs(lit.red() - highlight.red()) + std::abs(lit.green() - highlight.green()) +
              std::abs(lit.blue() - highlight.blue()) >= 60);
}

TEST_CASE("connector: a page's item is cleaned up to what OurNotes keeps")
{
    auto item = connectorItem(Json{{"itemType", "journalArticle"},
                                   {"title", "  Deep Learning \n"},
                                   {"publicationTitle", "Nature"},
                                   {"websiteTitle", "not a journal article field"},
                                   {"key", "ABCD1234"},
                                   {"creators", Json::array({Json{{"creatorType", "author"}, {"firstName", "Yann"}, {"lastName", "LeCun"}},
                                                             Json{{"creatorType", "nonsense"}, {"name", "OpenAI"}},
                                                             Json{{"firstName", ""}}})},
                                   {"tags", Json::array({"ml", Json{{"tag", "review"}}, ""})}});
    CHECK(item["itemType"] == "journalArticle");
    CHECK(item["title"] == "Deep Learning");
    CHECK(item["publicationTitle"] == "Nature");
    CHECK(!item.contains("websiteTitle"));
    CHECK(!item.contains("key"));
    REQUIRE(item["creators"].size() == 2);
    CHECK(item["creators"][1]["creatorType"] == "author");
    CHECK(item["creators"][1]["name"] == "OpenAI");
    CHECK(item["tags"].size() == 2);
    CHECK(!jstr(item, "accessDate").empty() == schema::hasField("journalArticle", "accessDate"));
    auto page = connectorItem(Json{{"itemType", "spaceship"}, {"url", "https://example.org/a"}});
    CHECK(page["itemType"] == "webpage");
    CHECK(page["title"] == "https://example.org/a");
    CHECK(!jstr(page, "accessDate").empty());
}

TEST_CASE("connector: the browser extension saves pages, and nothing else gets in")
{
    app();
    Env env;
    TempDir tmp;
    auto reading = jstr(env.library.createCollection(env.lib, "Reading"), "key");
    auto other = jstr(env.library.createCollection(env.lib, "Other"), "key");
    ConnectorServer server;
    server.targetScope = [&] { return Scope{env.lib, ScopeKind::Collection, reading}; };
    QStringList lookUp;
    QObject::connect(&server, &ConnectorServer::metadataWanted, [&](qint64, const QStringList& keys) { lookUp = keys; });
    int port = 0;
    for (int p = 23190; p < 23290 && !port; ++p)
        if (server.start(p))
            port = p;
    REQUIRE(port);
    CHECK(!ConnectorServer(nullptr).start(port));  // taken

    // requests block until the GUI thread has done the work: run them aside
    auto call = [&](std::function<httplib::Result(httplib::Client&)> fn) {
        auto f = std::async(std::launch::async, [&] {
            httplib::Client c("127.0.0.1", port);
            c.set_read_timeout(30);
            auto r = fn(c);
            return r ? std::make_pair(r->status, r->body) : std::make_pair(-1, std::string());
        });
        REQUIRE(QTest::qWaitFor([&] { return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }, 30000));
        return f.get();
    };
    httplib::Headers ext{{"Origin", "chrome-extension://abcdefghijklmnop"}, {"X-OurNotes-Connector", "1"}};
    Json page{{"item",
               {{"itemType", "journalArticle"},
                {"title", "Deep Learning"},
                {"creators", Json::array({Json{{"creatorType", "author"}, {"firstName", "Yann"}, {"lastName", "LeCun"}}})},
                {"publicationTitle", "Nature"},
                {"DOI", "10.1038/nature14539"},
                {"url", "https://www.nature.com/articles/nature14539"}}}};
    auto body = page.dump();

    auto [pingStatus, pingBody] = call([&](httplib::Client& c) { return c.Get("/connector/ping", ext); });
    CHECK(pingStatus == 200);
    CHECK(Json::parse(pingBody)["app"] == "OurNotes");

    // web pages, other host names and requests without the header are turned away
    auto count = [&] { return env.library.allItems(env.lib).size(); };
    auto before = count();
    httplib::Headers page1{{"Origin", "https://evil.example"}, {"X-OurNotes-Connector", "1"}};
    CHECK(call([&](httplib::Client& c) { return c.Post("/connector/save", page1, body, "application/json"); }).first == 403);
    httplib::Headers rebound{{"Origin", "chrome-extension://abcdefghijklmnop"}, {"X-OurNotes-Connector", "1"},
                             {"Host", "evil.example:" + std::to_string(port)}};
    CHECK(call([&](httplib::Client& c) { return c.Post("/connector/save", rebound, body, "application/json"); }).first == 403);
    httplib::Headers bare{{"Origin", "chrome-extension://abcdefghijklmnop"}};
    CHECK(call([&](httplib::Client& c) { return c.Post("/connector/save", bare, body, "application/json"); }).first == 400);
    CHECK(count() == before);

    // into the selected collection
    auto [status, savedBody] = call([&](httplib::Client& c) { return c.Post("/connector/save", ext, body, "application/json"); });
    REQUIRE(status == 200);
    auto saved = Json::parse(savedBody);
    auto key = jstr(saved, "key");
    auto item = env.library.item(env.lib, key);
    REQUIRE(item);
    CHECK(jstr(*item, "title") == "Deep Learning");
    CHECK(jstr(*item, "publicationTitle") == "Nature");
    CHECK(env.library.collectionItemKeys(env.lib, reading).count(key));
    CHECK(saved["target"] == std::to_string(env.lib) + "/" + reading);
    bool listed = false;
    for (auto& t : saved["targets"])
        listed |= t["name"] == "Other" && t["depth"] == 1;
    CHECK(listed);

    // its PDF, as the browser fetched it
    auto pdf = tmp.path / "paper.pdf";
    writeSamplePdf(pdf);
    auto bytes = readFile(pdf);
    std::string query = "/connector/attachment?parent=" + key + "&library=" + std::to_string(env.lib) +
                        "&url=https%3A%2F%2Fwww.nature.com%2Fpaper.pdf&title=Deep%20Learning";
    CHECK(call([&](httplib::Client& c) { return c.Post(query, ext, "not a pdf", "application/pdf"); }).first == 415);
    auto [pdfStatus, pdfBody] = call([&](httplib::Client& c) { return c.Post(query, ext, bytes, "application/pdf"); });
    REQUIRE(pdfStatus == 200);
    auto att = env.library.item(env.lib, jstr(Json::parse(pdfBody), "key"));
    REQUIRE(att);
    CHECK(jstr(*att, "parentItem") == key);
    CHECK(jstr(*att, "linkMode") == "imported_url");
    CHECK(jstr(*att, "url") == "https://www.nature.com/paper.pdf");
    CHECK(fs::exists(env.library.attachmentFile(env.lib, *att)));

    // the popup moves it and tags it
    Json move{{"key", key}, {"library", env.lib}, {"target", std::to_string(env.lib) + "/" + other}, {"tags", {"ml", "review"}}};
    CHECK(call([&](httplib::Client& c) { return c.Post("/connector/update", ext, move.dump(), "application/json"); }).first == 200);
    CHECK(env.library.collectionItemKeys(env.lib, other).count(key));
    CHECK(!env.library.collectionItemKeys(env.lib, reading).count(key));
    CHECK(env.library.item(env.lib, key)->value("tags", Json::array()).size() == 2);

    // a PDF tab: the file on its own, its details looked up afterwards
    auto [aloneStatus, aloneBody] = call([&](httplib::Client& c) {
        return c.Post("/connector/attachment?url=https%3A%2F%2Farxiv.org%2Fpdf%2F1234.pdf", ext, bytes, "application/pdf");
    });
    REQUIRE(aloneStatus == 200);
    auto alone = jstr(Json::parse(aloneBody), "key");
    CHECK(jstr(*env.library.item(env.lib, alone), "parentItem").empty());
    CHECK(env.library.collectionItemKeys(env.lib, reading).count(alone));
    CHECK(lookUp == QStringList{qs(alone)});

    // The popup sends nothing until Done: first it asks where things may go (every library
    // that can be changed, and their collections) and where they go unless told
    auto group = env.library.createLibrary("Group", "group");
    auto groupShelf = jstr(env.library.createCollection(group, "Shelf"), "key");
    auto [targetsStatus, targetsBody] = call([&](httplib::Client& c) { return c.Get("/connector/targets", ext); });
    REQUIRE(targetsStatus == 200);
    auto places = Json::parse(targetsBody);
    CHECK(places["target"] == std::to_string(env.lib) + "/" + reading);
    QStringList offered;
    for (auto& t : places["targets"])
        offered << qs(jstr(t, "id"));
    CHECK(offered.contains(qs(std::to_string(env.lib) + "/" + other)));
    CHECK(offered.contains(qs(std::to_string(group))));
    CHECK(offered.contains(qs(std::to_string(group) + "/" + groupShelf)));
    // then, with Done: where the popup says, with its tags (the page's, changed there)
    Json chosen = page;
    chosen["item"]["title"] = "Chosen";
    chosen["item"]["tags"] = Json::array({"from-the-page"});
    chosen["target"] = std::to_string(group) + "/" + groupShelf;
    chosen["tags"] = Json::array({"ml", "exam"});
    auto [chosenStatus, chosenBody] = call([&](httplib::Client& c) { return c.Post("/connector/save", ext, chosen.dump(), "application/json"); });
    REQUIRE(chosenStatus == 200);
    auto into = Json::parse(chosenBody);
    CHECK(into["libraryId"] == group);
    auto put = env.library.item(group, jstr(into, "key"));
    REQUIRE(put);
    CHECK(env.library.collectionItemKeys(group, groupShelf).count(jstr(into, "key")));
    CHECK((*put)["tags"] == Json::array({Json{{"tag", "ml"}}, Json{{"tag", "exam"}}}));
    // a PDF on its own, where the popup says, tagged
    auto [chosenPdfStatus, chosenPdfBody] = call([&](httplib::Client& c) {
        return c.Post("/connector/attachment?url=https%3A%2F%2Fx.org%2Fa.pdf&target=" + std::to_string(group) +
                          "&tags=%5B%22later%22%5D",
                      ext, bytes, "application/pdf");
    });
    REQUIRE(chosenPdfStatus == 200);
    auto chosenPdf = env.library.item(group, jstr(Json::parse(chosenPdfBody), "key"));
    REQUIRE(chosenPdf);
    CHECK((*chosenPdf)["tags"] == Json::array({Json{{"tag", "later"}}}));
    // nowhere that does not exist, nor into a library that cannot be changed
    chosen["target"] = std::to_string(group) + "/NOSUCHCO";
    CHECK(call([&](httplib::Client& c) { return c.Post("/connector/save", ext, chosen.dump(), "application/json"); }).first == 404);
    auto readOnly = env.library.createLibrary("Read only", "group");
    env.library.setLibraryEditable(readOnly, false);
    chosen["target"] = std::to_string(readOnly);
    CHECK(call([&](httplib::Client& c) { return c.Post("/connector/save", ext, chosen.dump(), "application/json"); }).first == 404);
    places = Json::parse(call([&](httplib::Client& c) { return c.Get("/connector/targets", ext); }).second);
    for (auto& t : places["targets"])
        CHECK(jstr(t, "id") != std::to_string(readOnly));
    server.stop();
}

// Answers the next message box (yes: its Yes / OK / destructive button), noting its text.
void answerNextMessageBox(bool yes, QString* text)
{
    auto* timer = new QTimer;
    timer->setInterval(10);
    QObject::connect(timer, &QTimer::timeout, [timer, yes, text] {
        for (auto* w : QApplication::topLevelWidgets()) {
            auto* box = qobject_cast<QMessageBox*>(w);
            if (!box || !box->isVisible())
                continue;
            *text = box->text();
            for (auto* b : box->buttons()) {
                auto role = box->buttonRole(b);
                bool isYes = role == QMessageBox::YesRole || role == QMessageBox::AcceptRole ||
                             role == QMessageBox::DestructiveRole;
                if (isYes == yes) {
                    b->click();
                    break;
                }
            }
            timer->stop();
            timer->deleteLater();
            return;
        }
    });
    timer->start();
}

TEST_CASE("library: Delete on a PDF trashes the PDF, Shift+Delete deletes for good, the trash restores")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "tms.pdf";
    writeSamplePdf(file);
    auto coll = jstr(env.library.createCollection(env.lib, "Datasheet"), "key");
    auto paper = env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "TMS"}});
    auto pdf = env.library.importAttachment(env.lib, file, jstr(paper, "key"));
    auto other = env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Gone for good"}});
    env.library.addToCollection(env.lib, coll, {jstr(paper, "key"), jstr(other, "key")});
    LibraryView view;
    view.resize(1300, 800);
    view.show();
    auto* tree = view.findChild<CollectionTree*>();
    tree->selectScope({env.lib, ScopeKind::Collection, coll});
    QApplication::processEvents();
    QTreeView* items = nullptr;
    for (auto* t : view.findChildren<QTreeView*>())
        if (qobject_cast<ItemsModel*>(t->model()))
            items = t;
    REQUIRE(items);
    auto* model = items->model();
    auto row = [&](const QString& title, const QModelIndex& parent = {}) {
        for (int r = 0; r < model->rowCount(parent); ++r)
            if (model->index(r, 0, parent).data().toString() == title)
                return model->index(r, 0, parent);
        return QModelIndex();
    };
    auto select = [&](const QModelIndex& i) {
        REQUIRE(i.isValid());
        items->setFocus();
        items->selectionModel()->setCurrentIndex(i, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    };
    auto item = [&](const Json& d) { return env.library.item(env.lib, jstr(d, "key")); };

    // Delete on the PDF of an item in a collection: the PDF goes to the trash, the item stays
    items->expand(row("TMS"));
    select(row(jqs(pdf, "title"), row("TMS")));
    QString asked;
    answerNextMessageBox(true, &asked);
    QTest::keyClick(items, Qt::Key_Delete);
    CHECK(asked.contains("trash"));
    CHECK(jbool(*item(pdf), "deleted"));
    CHECK(!jbool(*item(paper), "deleted"));
    CHECK(env.library.collectionItemKeys(env.lib, coll).count(jstr(paper, "key")));

    // Shift+Delete: gone, not in the trash
    QApplication::processEvents();
    select(row("Gone for good"));
    asked.clear();
    answerNextMessageBox(true, &asked);
    QTest::keyClick(items, Qt::Key_Delete, Qt::ShiftModifier);
    CHECK(asked.contains("Permanently"));
    CHECK(!item(other));

    // in the trash: the PDF says whose it is, and the item pane restores it
    tree->selectScope({env.lib, ScopeKind::Trash, {}});
    QApplication::processEvents();
    REQUIRE(model->rowCount() == 1);
    CHECK(model->index(0, 0).data().toString().contains("TMS"));
    select(model->index(0, 0));
    QApplication::processEvents();
    QApplication::processEvents();
    auto* restore = view.findChild<QPushButton*>("restoreFromTrash");
    REQUIRE(restore);
    CHECK(view.findChild<QPushButton*>("deletePermanently"));
    restore->click();
    CHECK(!jbool(*item(pdf), "deleted"));
    CHECK(QTest::qWaitFor([&] { return model->rowCount() == 0; }, 3000));
}

TEST_CASE("main window: only an empty library is deleted, after asking")
{
    app();
    Env env;
    env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Kept"}});
    auto extra = env.library.createLibrary("Extra", "group");
    MainWindow window;
    window.show();
    auto* view = window.findChild<LibraryView*>();
    REQUIRE(view);
    auto ask = [&](int64_t id, const QString& box, bool confirm) {
        QString text;
        answerConfirmation(box, confirm, &text);
        emit view->deleteLibraryRequested(id);
        REQUIRE(QTest::qWaitFor([&] { return !text.isEmpty(); }));
        QApplication::processEvents();
        return text;
    };

    auto text = ask(env.lib, "libraryNotDeletable", false);
    CHECK(text.contains("1 item"));
    CHECK(text.contains("empty the trash"));
    CHECK(env.library.library(env.lib));

    ask(extra, "confirmDeleteLibrary", false);
    CHECK(env.library.library(extra));
    text = ask(extra, "confirmDeleteLibrary", true);
    CHECK(text.contains("Extra"));
    CHECK(!env.library.library(extra));
    CHECK(window.findChild<QTreeWidget*>()->topLevelItemCount() == 1);

    CHECK(ask(env.lib, "libraryNotDeletable", false).contains("only library"));
}

TEST_CASE("main window: a short tab title is shown whole")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "tms.pdf";
    writeSamplePdf(file);
    MainWindow window;
    window.resize(1200, 700);
    auto* strip = window.findChild<QWidget*>("tabStrip");
    REQUIRE(strip);
    QFont f = strip->font();
    f.setPointSizeF(14);  // "TMS" is 40.03 px wide here, which QFontMetrics rounds to 40
    strip->setFont(f);
    window.show();
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "TMS"}});
    window.openAttachment(env.lib, qs(jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key")));
    QApplication::processEvents();
    QApplication::processEvents();
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    auto buttons = strip->findChildren<QWidget*>("tabButton");
    REQUIRE(buttons.size() == tabs->count());
    int index = -1;
    for (int i = 0; i < tabs->count(); ++i)
        if (tabs->tabText(i) == "TMS")
            index = i;
    REQUIRE(index > 0);
    QWidget* tab = nullptr;
    for (auto* b : buttons)  // in tab order, laid out left to right in one row here
        if (!tab || b->x() > tab->x())
            tab = b;
    REQUIRE(tab);
    // the title at its own width looks as it does with room to spare
    QImage natural = tab->grab().toImage();
    int w = tab->width();
    tab->resize(w + 60, tab->height());
    QImage roomy = tab->grab().toImage();
    tab->resize(w, tab->height());
    int x0 = 32, x1 = std::min(natural.width(), w - 32);  // the title's space (icon and close button aside)
    int differing = 0;
    for (int y = 0; y < natural.height(); ++y)
        for (int x = x0; x < x1; ++x)
            differing += natural.pixel(x, y) != roomy.pixel(x, y);
    CHECK(differing == 0);
}

TEST_CASE("reader: keys 1 to 8 pick the tools, but not while typing")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    env.library.createNote(env.lib, "<p>Thoughts</p>", jstr(parent, "key"));
    auto key = jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key");
    ReaderTab tab(env.lib, qs(key));
    tab.resize(1200, 800);
    tab.show();
    QApplication::processEvents();
    auto* view = tab.view();
    view->setFocus();
    QTest::keyClick(view, Qt::Key_2);
    CHECK(view->tool() == ReaderTool::Highlight);
    QTest::keyClick(view, Qt::Key_8);
    CHECK(view->tool() == ReaderTool::Eraser);
    QTest::keyClick(view, Qt::Key_1);
    CHECK(view->tool() == ReaderTool::Select);
    QTest::keyClick(view, Qt::Key_9);
    CHECK(view->tool() == ReaderTool::Picture);
    QTest::keyClick(view, Qt::Key_0);  // not a tool
    CHECK(view->tool() == ReaderTool::Picture);
    QTest::keyClick(view, Qt::Key_1);

    // typed into the note next to the PDF, or into a comment: digits
    auto* note = tab.findChild<NoteTextEdit*>();
    REQUIRE(note);
    note->setFocus();
    QTest::keyClicks(note, "34");
    CHECK(note->toPlainText().contains("34"));
    CHECK(view->tool() == ReaderTool::Select);
    view->setFocus();
    Json highlight;
    QObject::connect(view, &PdfView::annotationCreated, [&](const Json& d) { highlight = d; });
    QTest::keyClick(view, Qt::Key_2);
    drag(view->viewport(), charCenter(*view, 0), charCenter(*view, 4));
    REQUIRE(highlight.is_object());
    view->setAnnotations({highlight});
    QTest::keyClick(view, Qt::Key_1);
    QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, charCenter(*view, 2).toPoint());
    QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, charCenter(*view, 2).toPoint());  // (the first selects it, the second edits its comment)
    auto* bubble = view->commentBubble();
    REQUIRE(bubble->isEditing());
    QTest::keyClicks(bubble->editor(), "page 5");
    CHECK(bubble->editor()->toPlainText() == "page 5");
    CHECK(view->tool() == ReaderTool::Select);
}

TEST_CASE("reader: Ctrl+Space turns no page; keys a comment or a text box has no use for stay in it")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "many.pdf";
    writeManyPagesPdf(file, 5);
    PdfView view;
    view.resize(900, 600);
    view.open(file);
    view.show();
    QApplication::processEvents();
    view.setFocus();
    auto* bar = view.verticalScrollBar();
    REQUIRE(bar->maximum() > 0);
    QTest::keyClick(&view, Qt::Key_Space, Qt::ControlModifier);  // an input method's switch
    CHECK(bar->value() == 0);
    QTest::keyClick(&view, Qt::Key_Space, Qt::ControlModifier | Qt::ShiftModifier);
    CHECK(bar->value() == 0);
    QTest::keyClick(&view, Qt::Key_Space);  // but Space and Shift+Space page
    CHECK(bar->value() > 0);
    QTest::keyClick(&view, Qt::Key_Space, Qt::ShiftModifier);
    CHECK(bar->value() == 0);

    // a comment being typed
    std::vector<Json> anns;
    QObject::connect(&view, &PdfView::annotationCreated, [&](const Json& d) {
        anns.push_back(d);
        view.setAnnotations(anns);
    });
    bool deleted = false;
    QObject::connect(&view, &PdfView::annotationDeleted, [&] { deleted = true; });
    QObject::connect(&view, &PdfView::toolChangeRequested, &view, &PdfView::setTool);  // as ReaderTab does
    QTest::keyClick(&view, Qt::Key_2);
    drag(view.viewport(), charCenter(view, 0), charCenter(view, 4));
    REQUIRE(anns.size() == 1);
    QTest::keyClick(&view, Qt::Key_1);
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, charCenter(view, 2).toPoint());
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, charCenter(view, 2).toPoint());  // (the first selects it, the second edits its comment)
    auto* bubble = view.commentBubble();
    REQUIRE(bubble->isEditing());
    int at = bar->value();
    QTest::keyClick(bubble->editor(), Qt::Key_Space, Qt::ControlModifier);
    QTest::keyClick(bubble->editor(), Qt::Key_Space, Qt::ControlModifier | Qt::ShiftModifier);
    QTest::keyClick(bubble->editor(), Qt::Key_End, Qt::AltModifier);
    QTest::keyClick(bubble->editor(), Qt::Key_Backspace, Qt::ControlModifier | Qt::ShiftModifier);
    CHECK(bar->value() == at);
    CHECK(!deleted);  // (it deleted the annotation being commented)
    CHECK(bubble->isEditing());
    QTest::keyClicks(bubble->editor(), "a b");
    CHECK(bubble->editor()->toPlainText() == "a b");
    QTest::keyClick(bubble->editor(), Qt::Key_Escape);
    CHECK(!bubble->isEditing());

    // a text box being typed
    view.setFocus();
    QTest::keyClick(&view, Qt::Key_5);
    REQUIRE(view.tool() == ReaderTool::Text);
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, (charCenter(view, 0) + QPointF(0, 120)).toPoint());
    auto* box = view.findChild<QPlainTextEdit*>();
    REQUIRE(box);
    at = bar->value();
    QTest::keyClick(box, Qt::Key_Space, Qt::ControlModifier | Qt::ShiftModifier);
    QTest::keyClick(box, Qt::Key_End, Qt::AltModifier);
    QTest::keyClick(box, Qt::Key_Backspace, Qt::ControlModifier | Qt::ShiftModifier);
    CHECK(bar->value() == at);
    CHECK(!deleted);
    QTest::keyClicks(box, "x y");
    CHECK(box->toPlainText() == "x y");
}

TEST_CASE("environment: fcitx gets Qt's ibus plugin to fall back on; the scale set here is not passed on")
{
    app();
    auto keep = [](const char* name) { return std::pair(qEnvironmentVariableIsSet(name), qgetenv(name)); };
    auto put = [](const char* name, const std::pair<bool, QByteArray>& v) {
        if (v.first)
            qputenv(name, v.second);
        else
            qunsetenv(name);
    };
    auto im = keep("QT_IM_MODULE"), ims = keep("QT_IM_MODULES"), scale = keep("QT_SCALE_FACTOR");
#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
    qunsetenv("QT_IM_MODULES");
    qputenv("QT_IM_MODULE", "fcitx");
    chooseInputMethods();
    CHECK(qgetenv("QT_IM_MODULES") == "fcitx;ibus");
    qunsetenv("QT_IM_MODULES");
    qputenv("QT_IM_MODULE", "ibus");  // the user's choice
    chooseInputMethods();
    CHECK(!qEnvironmentVariableIsSet("QT_IM_MODULES"));
    qputenv("QT_IM_MODULE", "fcitx");
    qputenv("QT_IM_MODULES", "wayland;fcitx");  // the user's list
    chooseInputMethods();
    CHECK(qgetenv("QT_IM_MODULES") == "wayland;fcitx");
#endif
    // QT_SCALE_FACTOR set from the settings is gone once Qt has read it
    qunsetenv("QT_SCALE_FACTOR");
    Env env;
    env.config.set("/ui/scale", 175);
    applyInterfaceScale(env.config);
    CHECK(qgetenv("QT_SCALE_FACTOR") == "1.75");
    forgetInterfaceScale();
    CHECK(!qEnvironmentVariableIsSet("QT_SCALE_FACTOR"));
    put("QT_IM_MODULE", im);
    put("QT_IM_MODULES", ims);
    put("QT_SCALE_FACTOR", scale);
}

TEST_CASE("reader: F fits the width, F again the page")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    PdfView view;
    view.resize(900, 600);  // wide: the whole page is smaller than the width
    view.open(file);
    view.show();
    QApplication::processEvents();
    view.fitPage();
    double pageZoom = view.zoom();
    view.fitWidth();
    double widthZoom = view.zoom();
    REQUIRE(pageZoom < widthZoom);
    view.setZoom(1.0);
    view.setFocus();
    QTest::keyClick(&view, Qt::Key_F);
    CHECK(view.isFitWidth());
    CHECK(view.zoom() == doctest::Approx(widthZoom));
    QTest::keyClick(&view, Qt::Key_F);
    CHECK(!view.isFitWidth());
    CHECK(view.zoom() == doctest::Approx(pageZoom));
    QTest::keyClick(&view, Qt::Key_F);
    CHECK(view.isFitWidth());
}

TEST_CASE("reader: in select mode a drag from beside the text selects it")
{
    app();
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    PdfView view;
    view.resize(800, 1000);
    view.open(file);
    view.show();
    QApplication::processEvents();
    REQUIRE(view.tool() == ReaderTool::Select);
    // from the left margin, level with the first line, into it
    QPointF first = charCenter(view, 0);
    QPointF margin = view.pageToViewport(0, {30, 0});
    margin.setY(first.y());
    drag(view.viewport(), margin, charCenter(view, 10));
    REQUIRE(view.hasTextSelection());
    CHECK(view.selectedText().startsWith("Hello"));
    // a click beside the text still selects nothing
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, margin.toPoint());
    CHECK(!view.hasTextSelection());
}

TEST_CASE("main window: Ctrl+Shift+T reopens closed tabs, last closed first, where they were")
{
    app();
    Env env;
    TempDir tmp;
    MainWindow window;
    window.resize(1200, 700);
    window.show();
    std::vector<QString> keys;
    for (int i = 0; i < 3; ++i) {
        auto file = tmp.path / ("paper" + std::to_string(i) + ".pdf");
        writeSamplePdf(file);
        auto parent = env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Paper " + std::to_string(i)}});
        keys.push_back(qs(jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key")));
        window.openAttachment(env.lib, keys.back());
    }
    QApplication::processEvents();
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    REQUIRE(tabs->count() == 4);
    auto titles = [&] {
        QStringList t;
        for (int i = 1; i < tabs->count(); ++i)
            t << tabs->tabText(i);
        return t;
    };
    // H on the page goes back to the library
    auto* reader = qobject_cast<ReaderTab*>(tabs->currentWidget());
    REQUIRE(reader);
    reader->view()->setFocus();
    QTest::keyClick(reader->view(), Qt::Key_H);
    CHECK(tabs->currentIndex() == 0);
    auto before = titles();
    emit tabs->tabCloseRequested(2);  // the middle one
    emit tabs->tabCloseRequested(2);  // then the last
    QApplication::processEvents();
    REQUIRE(tabs->count() == 2);
    QTest::keyClick(&window, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
    QApplication::processEvents();
    CHECK(tabs->count() == 3);
    CHECK(tabs->tabText(tabs->currentIndex()) == before[2]);  // the last closed comes back first
    QTest::keyClick(&window, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
    QApplication::processEvents();
    CHECK(titles() == before);  // each in its place
    QTest::keyClick(&window, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);  // nothing left
    CHECK(tabs->count() == 4);

    // another window starts with nothing to reopen
    MainWindow second;
    second.show();
    auto* secondTabs = second.findChild<QTabWidget*>("mainTabs");
    int count = secondTabs->count();
    QTest::keyClick(&second, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
    CHECK(secondTabs->count() == count);
}

TEST_CASE("item pane: an item's fields are in place when first drawn")
{
    app();
    Env env;
    auto item = env.library.createItem(
        env.lib, Json{{"itemType", "journalArticle"},
                      {"title", "A rather long title that wraps over several lines when the box is narrow, as new boxes are"},
                      {"creators", Json::array({Json{{"creatorType", "author"}, {"firstName", "Ada"}, {"lastName", "Lovelace"}},
                                                Json{{"creatorType", "author"}, {"firstName", "Alan"}, {"lastName", "Turing"}}})},
                      {"abstractNote", std::string(600, 'x')}});
    auto other = env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Short"}});
    ItemPane pane;
    pane.resize(500, 900);
    pane.show();
    pane.showItems(env.lib, {qs(jstr(other, "key"))});
    QApplication::processEvents();
    auto where = [&] {  // the title box's height and the first creator's place
        std::pair<int, int> out{-1, -1};
        for (auto* e : pane.findChildren<AutoTextEdit*>())
            if (e->isVisible() && e->toPlainText().startsWith("A rather long"))
                out.first = e->height();
        for (auto* c : pane.findChildren<QComboBox*>())
            if (c->isVisible() && c->currentText() == "Author:")
                out.second = out.second < 0 ? c->mapTo(&pane, QPoint(0, 0)).y() : std::min(out.second, c->mapTo(&pane, QPoint(0, 0)).y());
        return out;
    };
    pane.showItems(env.lib, {qs(jstr(item, "key"))});
    auto first = where();  // as the next frame would draw it
    for (int i = 0; i < 5; ++i)
        QApplication::processEvents();
    QTest::qWait(50);
    auto settled = where();
    REQUIRE(settled.first > 0);
    CHECK(first == settled);
    // and nothing of the item before is left to be drawn over it
    pane.showItems(env.lib, {qs(jstr(other, "key"))});
    int stale = 0;
    for (auto* e : pane.findChildren<AutoTextEdit*>())
        stale += e->isVisible() && e->toPlainText().startsWith("A rather long");
    CHECK(stale == 0);
}

TEST_CASE("library: moving between items does not change the window's minimum size")
{
    app();
    Env env;
    std::vector<std::string> colls;
    for (int i = 0; i < 8; ++i)
        colls.push_back(jstr(env.library.createCollection(env.lib, "Robotics subject " + std::to_string(i)), "key"));
    auto many = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "In many collections"}});
    auto one = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "In one collection"}});
    for (auto& c : colls)  // a location line each, in the item pane
        env.library.addToCollection(env.lib, c, {jstr(many, "key")});
    env.library.addToCollection(env.lib, colls[0], {jstr(one, "key")});
    // and no note, one, or two (the notes tab beside Info shows the list for two)
    auto noted = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "With a note"}});
    env.library.addToCollection(env.lib, colls[0], {jstr(noted, "key")});
    env.library.createNote(env.lib, "<p>one</p>", jstr(noted, "key"));
    env.library.createNote(env.lib, "<p>first</p>", jstr(many, "key"));
    env.library.createNote(env.lib, "<p>second</p>", jstr(many, "key"));
    MainWindow window;
    window.resize(1200, 600);
    window.show();
    QApplication::processEvents();
    auto* view = window.findChild<LibraryView*>();
    view->findChild<CollectionTree*>()->selectScope({env.lib, ScopeKind::Collection, colls[0]});
    QApplication::processEvents();
    QTreeView* items = nullptr;
    for (auto* t : view->findChildren<QTreeView*>())
        if (qobject_cast<ItemsModel*>(t->model()))
            items = t;
    REQUIRE(items);
    items->setFocus();
    // in the Info tab and in the Notes tab
    std::set<int> heights, widths;
    for (int tab : {0, 1}) {
        view->findChild<ItemPane*>()->findChild<QTabWidget*>()->setCurrentIndex(tab);
        items->setCurrentIndex(items->model()->index(0, 0));
        for (auto k : {Qt::Key_Down, Qt::Key_Down, Qt::Key_Up, Qt::Key_Up, Qt::Key_Down, Qt::Key_Down}) {
            QTest::keyClick(items, k);
            QApplication::processEvents();
            heights.insert(window.minimumSizeHint().height());
            widths.insert(window.minimumSizeHint().width());
        }
    }
    CHECK(heights.size() == 1);
    // (each change of the width made the window a pixel narrower at a 150% scale)
    CHECK(widths.size() == 1);
    CHECK(view->findChild<LocationBox*>());
}

TEST_CASE("the notes of an item, beside its PDF and in the library: whole rows, the last edited first")
{
    app();
    Env env;
    std::string paper = jstr(env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}}), "key");
    TempDir tmp;
    auto file = tmp.path / "in.pdf";
    writeSamplePdf(file);
    auto key = qs(jstr(env.library.importAttachment(env.lib, file, paper), "key"));
    QString longTitle = "A title that is much longer than the pane is wide, so that it cannot be shown whole <b>";
    auto add = [&](const QString& title, const char* when) {
        env.library.createItem(env.lib, Json{{"itemType", "note"}, {"parentItem", paper}, {"dateModified", when},
                                             {"note", "<p>" + ss(title.toHtmlEscaped()) + "</p>"}});
    };
    add("Old", "2024-01-01T00:00:00Z");
    add(longTitle, "2025-01-01T00:00:00Z");
    ReaderTab tab(env.lib, key);
    ItemNotesPanel pane;
    pane.setItem(env.lib, qs(paper));
    for (QWidget* w : {(QWidget*)&tab, (QWidget*)&pane}) {
        w->resize(w == &tab ? 1100 : 320, 800);
        w->show();
        for (auto* tabs : w->findChildren<QTabWidget*>())
            for (int i = 0; i < tabs->count(); ++i)
                if (tabs->tabText(i).startsWith("Notes"))
                    tabs->setCurrentIndex(i);
        QApplication::processEvents();
        auto* list = w->findChild<QListWidget*>("notesList");
        REQUIRE(list);
        REQUIRE(list->isVisible());
        REQUIRE(list->count() == 2);
        CHECK(list->item(0)->text().startsWith("A title"));
        CHECK(list->visualItemRect(list->item(0)).width() <= list->viewport()->width());
        CHECK(list->visualItemRect(list->item(0)).width() > list->viewport()->width() - 8);
        CHECK(list->horizontalScrollBar()->maximum() == 0);
        CHECK(list->item(0)->toolTip().contains("cannot be shown whole"));
    }
}

TEST_CASE("item pane: the fields of every item type fit a narrow pane")
{
    app();
    Env env;
    auto item = jstr(env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}}), "key");
    InfoEditor info;
    // (the widest item type and creator type made the form wider than the pane beside a
    // PDF, and its right edge was cut off)
    // (macOS: its boxes have wider edges)
    int most = 200 + info.fontMetrics().horizontalAdvance("Application Number:");
    for (auto& type : schema::itemTypes()) {
        CAPTURE(type);
        env.library.updateItem(env.lib, item, [&](Json& d) {
            d["itemType"] = type;
            d["creators"] = Json::array({{{"creatorType", schema::creatorTypesFor(type).back()}, {"firstName", "A"}, {"lastName", "B"}}});
        });
        info.setItem(env.lib, qs(item));
        CHECK(info.minimumSizeHint().width() <= most);
    }
}

TEST_CASE("item pane: with nothing selected, how many items there are")
{
    app();
    Env env;
    auto collection = jstr(env.library.createCollection(env.lib, "Few"), "key");
    for (int i = 0; i < 3; ++i) {
        auto item = env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Book " + std::to_string(i)}});
        if (i == 0)
            env.library.addToCollection(env.lib, collection, {jstr(item, "key")});
    }
    LibraryView view;
    view.show();
    auto* tree = view.findChild<CollectionTree*>();
    auto says = [&](const QString& what) {
        auto labels = view.findChild<ItemPane*>()->findChildren<QLabel*>();
        return std::any_of(labels.begin(), labels.end(), [&](auto* l) { return l->isVisible() && l->text() == what; });
    };
    tree->selectScope({env.lib, ScopeKind::Library, {}});
    CHECK(QTest::qWaitFor([&] { return says("3 items in this view"); }));
    tree->selectScope({env.lib, ScopeKind::Collection, collection});
    CHECK(QTest::qWaitFor([&] { return says("1 item in this view"); }));
    env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Another"}, {"collections", Json::array({collection})}});
    CHECK(QTest::qWaitFor([&] { return says("2 items in this view"); }));
}

TEST_CASE("reader: the list of many annotations is filled a few at a time, in order, and at once as far as it is needed")
{
    app();
    Env env;
    std::vector<Json> all;
    for (int i = 0; i < 90; ++i) {
        char key[9];
        std::snprintf(key, sizeof key, "AAAAAA%02d", i);
        all.push_back(Json{{"key", key}, {"itemType", "annotation"}, {"annotationType", "highlight"},
                           {"annotationColor", i % 2 ? "#ff6666" : "#ffd400"}, {"annotationText", "words " + std::to_string(i)},
                           {"annotationPageLabel", "1"}, {"annotationSortIndex", "00000|000000|00000"},
                           {"annotationPosition", {{"pageIndex", 0}, {"rects", Json::array({Json::array({10, 10, 30, 30})})}}}});
    }
    AnnotationSidebar bar;
    bar.resize(260, 500);
    auto cards = [&] {  // as they are from the top
        QStringList keys;
        auto* list = bar.findChild<QScrollArea*>()->widget()->layout();
        for (int i = 0; i < list->count(); ++i)
            if (auto* card = qobject_cast<AnnotationCard*>(list->itemAt(i)->widget()))
                keys << qs(jstr(card->data(), "key"));
        return keys;
    };
    auto first = [&](size_t n) {
        QStringList keys;
        for (size_t i = 0; i < n; ++i)
            keys << qs(jstr(all[i], "key"));
        return keys;
    };
    bar.setAnnotations(all, true);
    CHECK(cards() == first(12));
    QTest::qWait(60);
    CHECK(cards() == first(12));  // (not while it is not seen)
    bar.setSelected("AAAAAA39", true);
    CHECK(cards() == first(40));
    bar.show();
    CHECK(QTest::qWaitFor([&] { return cards() == first(90); }));
    // one more, one changed, one gone, while it is filled
    AnnotationSidebar other;
    other.resize(260, 500);
    other.show();
    other.setAnnotations(all, true);
    all.erase(all.begin() + 3);
    all[50]["annotationComment"] = "changed";
    auto more = all[0];
    more["key"] = "BBBBBBBB";
    all.insert(all.begin() + 1, more);
    other.setAnnotations(all, true);
    other.findChild<QLineEdit*>()->setText("words 7");
    CHECK(QTest::qWaitFor([&] { return other.findChildren<AnnotationCard*>().size() == 90; }));
    QStringList seen;
    for (auto* card : other.findChildren<AnnotationCard*>())
        if (!card->isHidden())
            seen << qs(jstr(card->data(), "annotationText"));
    seen.sort();
    CHECK(seen == QStringList{"words 7", "words 70", "words 71", "words 72", "words 73", "words 74", "words 75", "words 76", "words 77", "words 78", "words 79"});
    auto* list = other.findChild<QScrollArea*>()->widget()->layout();
    int at = 0;
    for (int i = 0; i < list->count(); ++i)
        if (auto* card = qobject_cast<AnnotationCard*>(list->itemAt(i)->widget()))
            CHECK(card->data() == all[at++]);
    CHECK(at == 90);
}

TEST_CASE("reader: a comment's formulas are drawn in the list of annotations, its source edited")
{
    app();
    Env env;
    AnnotationSidebar bar;
    bar.resize(260, 500);
    Json a{{"key", "AAAAAAAA"}, {"itemType", "annotation"}, {"annotationType", "note"}, {"annotationColor", "#ffd400"},
           {"annotationComment", "Is $x^2$ it?"}, {"annotationPageLabel", "1"}, {"annotationSortIndex", "00000|000000|00000"},
           {"annotationPosition", {{"pageIndex", 0}, {"rects", Json::array({Json::array({10, 10, 30, 30})})}}}};
    bar.setAnnotations({a}, true);
    bar.show();
    bar.activateWindow();
    REQUIRE(QTest::qWaitForWindowExposed(&bar));
    auto* card = bar.findChild<AnnotationCard*>();
    REQUIRE(card);
    auto* drawn = card->findChild<QWidget*>("commentFormulas");
    auto* source = card->findChild<AutoTextEdit*>();
    REQUIRE(drawn);
    CHECK(drawn->isVisible());
    CHECK_FALSE(source->isVisible());
    CHECK(drawn->height() > card->fontMetrics().height());
    // the formula is there, not only the words: more of it is ink than without
    auto ink = [&](QWidget* w) {
        auto image = w->grab().toImage();
        auto ground = image.pixelColor(0, 0);
        int n = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                n += std::abs(image.pixelColor(x, y).lightness() - ground.lightness()) > 60;
        return n;
    };
    int with = ink(drawn);
    MathTextView words;
    words.setText("Is  it?");
    words.resize(drawn->size());
    CHECK(with > ink(&words) + 5);
    // clicked: its source
    QSignalSpy changed(&bar, &AnnotationSidebar::changed);
    QTest::mouseClick(drawn, Qt::LeftButton);
    CHECK(QTest::qWaitFor([&] { return source->isVisible() && source->hasFocus(); }));
    CHECK_FALSE(drawn->isVisible());
    // another window in front for a while: it is still being written
    QFocusEvent away(QEvent::FocusOut, Qt::ActiveWindowFocusReason), back(QEvent::FocusIn, Qt::ActiveWindowFocusReason);
    QApplication::sendEvent(source, &away);
    QTest::qWait(30);
    CHECK(source->isVisible());
    QApplication::sendEvent(source, &back);
    QTest::keyClicks(source, " yes");
    bar.findChild<QLineEdit*>()->setFocus();
    REQUIRE(changed.size() == 1);
    CHECK(jstr(changed[0][0].value<on::Json>(), "annotationComment") == "Is $x^2$ it? yes");
    CHECK(QTest::qWaitFor([&] { return drawn->isVisible() && !source->isVisible(); }));
}

TEST_CASE("reader: [ and ] again and again never change the window's minimum size")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto paper = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    env.library.createNote(env.lib, "<p>A note</p>", jstr(paper, "key"));
    env.library.createNote(env.lib, "<p>Another note</p>", jstr(paper, "key"));
    auto att = env.library.importAttachment(env.lib, file, jstr(paper, "key"));
    MainWindow window;
    window.resize(1000, 700);
    window.show();
    window.openAttachment(env.lib, qs(jstr(att, "key")));
    QApplication::processEvents();
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    auto* reader = qobject_cast<ReaderTab*>(tabs->currentWidget());
    REQUIRE(reader);
    auto* view = reader->view();
    view->setFocus();
    QApplication::processEvents();
    QSize size = window.size();
    // (each change of the minimum moved the window's edge at a 150% scale: hiding Info
    // and Notes let the window be less tall)
    std::set<int> widths{window.minimumWidth()}, heights{window.minimumHeight()};
    for (auto key : {Qt::Key_I, Qt::Key_N}) {  // in the Info tab and in the Notes tab
        QTest::keyClick(view, key);
        for (int i = 0; i < 8; ++i) {
            QTest::keyClick(view, i % 4 < 2 ? Qt::Key_BracketLeft : Qt::Key_BracketRight);
            QApplication::processEvents();
            widths.insert(window.minimumWidth());
            heights.insert(window.minimumHeight());
        }
    }
    CHECK(widths.size() == 1);
    CHECK(heights.size() == 1);
    CHECK(window.size() == size);

    // the library's item pane, hidden and shown with its button
    tabs->setCurrentIndex(0);
    QApplication::processEvents();
    auto* paneButton = window.findChild<QToolButton*>("itemPaneToggle");
    REQUIRE(paneButton);
    widths = {window.minimumWidth()};
    heights = {window.minimumHeight()};
    for (int i = 0; i < 8; ++i) {
        paneButton->click();
        QApplication::processEvents();
        widths.insert(window.minimumWidth());
        heights.insert(window.minimumHeight());
    }
    CHECK(widths.size() == 1);
    CHECK(heights.size() == 1);
    CHECK(window.size() == size);
}

TEST_CASE("library: the collections come back as wide as they were, after a small start")
{
    app();
    Env env;
    auto splitOf = [](MainWindow& w) {
        return qobject_cast<QSplitter*>(w.findChild<LibraryView*>()->findChild<ItemPane*>()->parentWidget());
    };
    QByteArray state;
    {
        MainWindow window;
        window.resize(1600, 900);
        window.show();
        QApplication::processEvents();
        splitOf(window)->setSizes({300, 880, 420});
        QApplication::processEvents();
        state = window.findChild<LibraryView*>()->saveState();
    }
    env.config.set("/ui/libraryState", state.toBase64().toStdString());
    env.config.set("/ui/sidePaneWidth", 420);
    // shown small first, as before the window manager gives the window its size
    MainWindow window;
    window.resize(600, 500);
    window.show();
    QApplication::processEvents();
    window.resize(1600, 900);
    QApplication::processEvents();
    auto sizes = splitOf(window)->sizes();
    CHECK(sizes[0] == 300);
    CHECK(sizes[2] == 420);
}

TEST_CASE("main window: the pane beside the PDFs and the library is one width")
{
    app();
    Env env;
    TempDir tmp;
    std::vector<QString> keys;
    for (int i = 0; i < 3; ++i) {
        auto file = tmp.path / ("paper" + std::to_string(i) + ".pdf");
        writeSamplePdf(file);
        auto paper = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper " + std::to_string(i)}});
        keys.push_back(qs(jstr(env.library.importAttachment(env.lib, file, jstr(paper, "key")), "key")));
    }
    MainWindow window;
    window.resize(1500, 900);
    window.show();
    window.openAttachment(env.lib, keys[0]);
    window.openAttachment(env.lib, keys[1]);
    QApplication::processEvents();
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    auto paneWidth = [&](QWidget* tab) {
        QSplitter* split = nullptr;  // the tab's own, whose last widget is the pane
        for (auto* s : tab->findChildren<QSplitter*>())
            if (s->orientation() == Qt::Horizontal && s->count() == 3 && (!split || s->parentWidget() == tab))
                split = s;
        return split ? split->sizes().back() : -1;
    };
    auto* first = tabs->widget(1);
    tabs->setCurrentWidget(first);
    QApplication::processEvents();
    QSplitter* split = nullptr;
    for (auto* s : first->findChildren<QSplitter*>())
        if (s->orientation() == Qt::Horizontal && s->count() == 3)
            split = s;
    REQUIRE(split);
    int before = split->sizes().back();
    auto* handle = split->handle(2);
    QPoint mid(handle->width() / 2, handle->height() / 2);
    QTest::mousePress(handle, Qt::LeftButton, {}, mid);
    QTest::mouseMove(handle, mid - QPoint(40, 0));
    QTest::mouseMove(handle, mid - QPoint(80, 0));
    QTest::mouseRelease(handle, Qt::LeftButton, {}, mid - QPoint(80, 0));
    QApplication::processEvents();
    int width = split->sizes().back();
    REQUIRE(width > before);
    CHECK(env.config.get("/ui/sidePaneWidth", 0).get<int>() == width);
    tabs->setCurrentIndex(2);  // the other PDF
    QApplication::processEvents();
    CHECK(paneWidth(tabs->widget(2)) == width);
    tabs->setCurrentIndex(0);  // the library's item pane
    QApplication::processEvents();
    CHECK(paneWidth(window.findChild<LibraryView*>()) == width);
    window.openAttachment(env.lib, keys[2]);  // opened later
    QApplication::processEvents();
    CHECK(paneWidth(tabs->currentWidget()) == width);
}

TEST_CASE("notes: the list over the note is as high everywhere, and stays so")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto paper = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    env.library.createNote(env.lib, "<p>One</p>", jstr(paper, "key"));
    env.library.createNote(env.lib, "<p>Two</p>", jstr(paper, "key"));  // two: the list shows
    auto key = qs(jstr(env.library.importAttachment(env.lib, file, jstr(paper, "key")), "key"));
    env.config.set("/ui/itemPaneTab", "notes");  // in view beside the PDFs
    auto splitOf = [](QWidget& w) {
        for (auto* s : w.findChildren<QSplitter*>())
            if (s->orientation() == Qt::Vertical && s->findChild<NoteEditor*>() && s->findChild<QListWidget*>())
                return s;
        return static_cast<QSplitter*>(nullptr);
    };
    ReaderTab a(env.lib, key), b(env.lib, key);
    ItemNotesPanel library;
    for (QWidget* w : {static_cast<QWidget*>(&a), static_cast<QWidget*>(&b), static_cast<QWidget*>(&library)}) {
        w->resize(1100, 800);
        w->show();
    }
    library.setItem(env.lib, qs(jstr(paper, "key")));
    QApplication::processEvents();
    auto *sa = splitOf(a), *sb = splitOf(b), *sl = splitOf(library);
    REQUIRE(sa);
    REQUIRE(sb);
    REQUIRE(sl);
    int before = sa->sizes()[0];
    // drag a's handle down
    auto* handle = sa->handle(1);
    QPoint mid(handle->width() / 2, handle->height() / 2);
    QTest::mousePress(handle, Qt::LeftButton, {}, mid);
    QTest::mouseMove(handle, mid + QPoint(0, 40));
    QTest::mouseMove(handle, mid + QPoint(0, 80));
    QTest::mouseRelease(handle, Qt::LeftButton, {}, mid + QPoint(0, 80));
    QApplication::processEvents();
    int after = sa->sizes()[0];
    REQUIRE(after > before);
    CHECK(sb->sizes()[0] == after);  // the other PDF's
    CHECK(sl->sizes()[0] == after);  // and the library's
    CHECK(env.config.get("/ui/notesListHeight", 0).get<int>() == after);
    ReaderTab c(env.lib, key);  // opened later: the same
    c.resize(1100, 800);
    c.show();
    QApplication::processEvents();
    CHECK(splitOf(c)->sizes()[0] == after);
}

TEST_CASE("main window: maximized, its minimum size stays as it is; restored, it follows the contents")
{
    app();
    Env env;
    MainWindow window;
    window.resize(1000, 650);
    window.show();
    QApplication::processEvents();
    int minimum = window.minimumHeight();
    REQUIRE(minimum > 0);
    // a normal window: at once
    window.centralWidget()->setMinimumHeight(minimum + 20);
    QApplication::processEvents();
    CHECK(window.minimumHeight() >= minimum + 20);
    minimum = window.minimumHeight();
    // maximized: not (at 150% KWin shrank the window by a pixel at every change)
    window.showMaximized();
    REQUIRE(QTest::qWaitFor([&] { return window.isMaximized(); }, 3000));
    QApplication::processEvents();
    window.centralWidget()->setMinimumHeight(minimum + 60);
    QApplication::processEvents();
    CHECK(window.minimumHeight() == minimum);
    // restored: the contents' again
    window.showNormal();
    REQUIRE(QTest::qWaitFor([&] { return !window.isMaximized(); }, 3000));
    QApplication::processEvents();
    CHECK(window.minimumHeight() >= minimum + 60);
}

// Papers with their PDFs, in a window with two collections
struct Shelf {
    Env env;
    TempDir tmp;
    std::string first, second, paper, other, note, loose, pdf, otherPdf;
    Shelf()
    {
        app();
        writeSamplePdf(tmp.path / "paper.pdf");
        second = jstr(env.library.createCollection(env.lib, "B later"), "key");
        first = jstr(env.library.createCollection(env.lib, "A first"), "key");
        paper = add("The Paper", {second, first}, Json{{"url", "https://arxiv.org/abs/2410.24221"}});
        other = add("Another", {second}, Json{{"DOI", "10.1000/xyz"}});
        note = jstr(env.library.createNote(env.lib, "<p>On its own</p>"), "key");
        env.library.addToCollection(env.lib, second, {note});
        loose = add("In no collection", {}, Json::object());
        pdf = attach(paper);
        otherPdf = attach(other);
    }
    std::string add(const char* title, const std::vector<std::string>& in, const Json& more)
    {
        Json d{{"itemType", "journalArticle"}, {"title", title}, {"date", "2024-10-31"}, {"collections", in},
               {"creators", Json::array({Json{{"creatorType", "editor"}, {"firstName", "Ed"}, {"lastName", "Itor"}},
                                         Json{{"creatorType", "author"}, {"firstName", "Simar"}, {"lastName", "Kareer"}},
                                         Json{{"creatorType", "author"}, {"firstName", "Danfei"}, {"lastName", "Xu"}}})}};
        for (auto& [k, v] : more.items())
            d[k] = v;
        return jstr(env.library.createItem(env.lib, d), "key");
    }
    std::string attach(const std::string& to) { return jstr(env.library.importAttachment(env.lib, tmp.path / "paper.pdf", to), "key"); }
};

TEST_CASE("main window: back in the library from a tab, its item is selected")
{
    Shelf shelf;
    MainWindow window;
    window.resize(1400, 800);
    window.show();
    QApplication::processEvents();
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    auto* library = window.findChild<LibraryView*>();
    auto* tree = library->findChild<CollectionTree*>();
    const int64_t lib = shelf.env.lib;
    auto at = [&](const std::string& collection) { return library->scope() == Scope{lib, ScopeKind::Collection, collection}; };
    window.openAttachment(lib, qs(shelf.pdf));
    window.openAttachment(lib, qs(shelf.otherPdf));
    window.openNote(lib, qs(shelf.note));
    window.openAttachment(lib, qs(shelf.attach(shelf.loose)));
    QApplication::processEvents();
    REQUIRE(tabs->count() == 5);

    // shown there already: where one was
    tree->selectScope({lib, ScopeKind::Collection, shelf.second});
    for (auto [tab, key] : {std::pair{1, shelf.paper}, {2, shelf.other}, {3, shelf.note}}) {
        tabs->setCurrentIndex(tab);
        tabs->setCurrentIndex(0);
        CHECK(library->selectedKeys() == QStringList{qs(key)});
        CHECK(at(shelf.second));
    }
    // not shown there: the first of its collections, by name; a search that hides it is over
    auto empty = jstr(shelf.env.library.createCollection(lib, "C empty"), "key");
    QApplication::processEvents();
    tree->selectScope({lib, ScopeKind::Collection, empty});
    tabs->setCurrentIndex(1);
    tabs->setCurrentIndex(0);
    CHECK(at(shelf.first));
    CHECK(library->selectedKeys() == QStringList{qs(shelf.paper)});
    auto* search = library->findChild<QLineEdit*>("librarySearch");
    search->setText("Paper");
    REQUIRE(QTest::qWaitFor([&] { return library->itemsView()->model()->rowCount() == 1; }, 3000));
    tabs->setCurrentIndex(2);
    tabs->setCurrentIndex(0);
    CHECK(at(shelf.second));
    CHECK(search->text().isEmpty());
    CHECK(library->selectedKeys() == QStringList{qs(shelf.other)});
    // in none: the library
    tabs->setCurrentIndex(4);
    tabs->setCurrentIndex(0);
    CHECK(library->scope().kind == ScopeKind::Library);
    CHECK(library->selectedKeys() == QStringList{qs(shelf.loose)});
    // the PDF itself selected: it stays so
    library->selectItem(qs(shelf.pdf), lib);
    tabs->setCurrentIndex(1);
    tabs->setCurrentIndex(0);
    CHECK(library->selectedKeys() == QStringList{qs(shelf.pdf)});
    // something else asked for: that; and staying in the library changes nothing
    tabs->setCurrentIndex(1);
    window.selectItem(qs(shelf.other));
    CHECK(tabs->currentIndex() == 0);
    CHECK(library->selectedKeys() == QStringList{qs(shelf.other)});
    // the tab closed, and the library in front
    for (int i = 4; i > 0; --i)
        if (i != 1)
            emit tabs->tabCloseRequested(i);
    tabs->setCurrentIndex(1);
    emit tabs->tabCloseRequested(1);
    CHECK(library->selectedKeys() == QStringList{qs(shelf.paper)});
    // deleted meanwhile: nothing happens
    window.openAttachment(lib, qs(shelf.otherPdf));
    shelf.env.library.eraseItems(lib, {shelf.other});
    tabs->setCurrentIndex(0);
    QApplication::processEvents();
}

TEST_CASE("main window: the status bar names the article in front, and its address can be clicked")
{
    Shelf shelf;
    MainWindow window;
    window.resize(1400, 800);
    window.show();
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    auto* label = window.findChild<QLabel*>("articleInfo");
    REQUIRE(label);
    auto plain = [&] {
        QTextDocument d;
        d.setHtml(label->text());
        return d.toPlainText();
    };
    CHECK(label->text().isEmpty());
    window.openAttachment(shelf.env.lib, qs(shelf.pdf));
    QApplication::processEvents();
    CHECK(plain() == QString::fromUtf8("Simar Kareer \u00b7 2024-10-31 \u00b7 https://arxiv.org/abs/2410.24221"));
    CHECK(label->text().contains("<a href=\"https://arxiv.org/abs/2410.24221\">"));
    CHECK(label->isVisible());
    CHECK(label->mapTo(&window, QPoint(0, 0)).x() < 20);  // (at the left)
    if (auto shots = qEnvironmentVariable("OURNOTES_SHOTS"); !shots.isEmpty())
        window.grab().save(shots + "/article.png");
    window.openAttachment(shelf.env.lib, qs(shelf.otherPdf));
    QApplication::processEvents();
    CHECK(plain().endsWith("https://doi.org/10.1000/xyz"));  // (without an address, its DOI's)
    // changed in the library, it follows; an address that is none is not linked
    shelf.env.library.updateItem(shelf.env.lib, shelf.other, [](Json& d) {
        d.erase("DOI");
        d["url"] = "javascript:alert(1)";
        d["date"] = "2019";
    });
    CHECK(QTest::qWaitFor([&] { return plain() == QString::fromUtf8("Simar Kareer \u00b7 2019"); }, 3000));
    // its date, as much as there is of it, however it is written
    for (auto& written : std::vector<std::pair<const char*, const char*>>{
             {"2024-10-31", "2024-10-31"}, {"2024-10-31 2024-10-31T17:59:59Z", "2024-10-31"}, {"2024-10", "2024-10"},
             {"October 2024", "2024-10"}, {"31 Oct 2024", "2024-10-31"}, {"2024", "2024"}, {"printed in 2024a", "2024"}}) {
        INFO(written.first);
        shelf.env.library.updateItem(shelf.env.lib, shelf.other, [&](Json& d) { d["date"] = written.first; });
        const auto expected = QString::fromUtf8("Simar Kareer \u00b7 ") + written.second;
        CHECK(QTest::qWaitFor([&] { return plain() == expected; }, 3000));
    }
    // a long one neither widens the window nor is it lost: shortened, whole in the link
    const int narrowest = window.minimumWidth();
    const std::string address = "https://example.org/" + std::string(400, 'x');
    shelf.env.library.updateItem(shelf.env.lib, shelf.other, [&](Json& d) { d["url"] = address; });
    CHECK(QTest::qWaitFor([&] { return label->text().contains(qs(address)); }, 3000));
    CHECK(plain().contains(QString::fromUtf8("\u2026")));
    CHECK(window.minimumWidth() == narrowest);
    // a note of its own has none of these; nor has the library
    window.openNote(shelf.env.lib, qs(shelf.note));
    CHECK(label->text().isEmpty());
    tabs->setCurrentIndex(1);
    CHECK_FALSE(label->text().isEmpty());
    tabs->setCurrentIndex(0);
    CHECK(label->text().isEmpty());
}

TEST_CASE("main window: a tab's menu copies the reference")
{
    Shelf shelf;
    MainWindow window;
    window.resize(1400, 800);
    window.show();
    window.openAttachment(shelf.env.lib, qs(shelf.pdf));
    window.openNote(shelf.env.lib, qs(shelf.note));
    QApplication::processEvents();
    auto choose = [&](int tab, const QString& text) {
        QStringList offered;
        QTimer::singleShot(0, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            REQUIRE(menu);
            for (auto* a : menu->actions()) {
                offered << a->text();
                if (a->text() == text)
                    a->trigger();
            }
            menu->close();
        });
        QList<QWidget*> buttons = window.findChildren<QWidget*>("tabButton");
        auto* tabs = window.findChild<QTabWidget*>("mainTabs");
        for (auto* b : buttons)
            if (b->toolTip() == tabs->tabToolTip(tab) && !b->toolTip().isEmpty()) {
                QContextMenuEvent e(QContextMenuEvent::Mouse, QPoint(5, 5), b->mapToGlobal(QPoint(5, 5)));
                QApplication::sendEvent(b, &e);
                return offered;
            }
        FAIL("no such tab");
        return offered;
    };
    CHECK(choose(1, "Copy Reference").contains("Close Tab"));
    auto* copied = QApplication::clipboard()->mimeData();
    CHECK(copied->text() == "(Kareer and Xu, 2024)");
    CHECK(copied->html().contains("ournotes://item/"));
    CHECK(copied->html().contains(qs(shelf.pdf)));
    choose(1, "Copy Link");
    CHECK(QApplication::clipboard()->text().startsWith("ournotes://item/"));
    choose(1, "Copy Bibliography");
    CHECK(QApplication::clipboard()->text().contains("The Paper"));
    CHECK_FALSE(choose(2, "Copy Reference").contains("Copy Bibliography"));
    CHECK(QApplication::clipboard()->text() == "On its own");
}

TEST_CASE("main window: with a PDF open it is no narrower than the toolbar, all of it in sight")
{
    Shelf shelf;
    {  // on a screen narrower than that: the screen's width
        ReaderTab::screenWidth = 700;
        ReaderTab tab(shelf.env.lib, qs(shelf.pdf));
        tab.show();
        CHECK(tab.minimumSizeHint().width() == 700 - 16);
    }
    ReaderTab::screenWidth = 5000;
    struct Back {
        ~Back() { ReaderTab::screenWidth = 0; }
    } back;
    MainWindow window;
    window.resize(1400, 800);
    window.show();
    window.openAttachment(shelf.env.lib, qs(shelf.pdf));
    QApplication::processEvents();
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    auto* reader = qobject_cast<ReaderTab*>(tabs->currentWidget());
    REQUIRE(reader);
    window.resize(200, 300);
    QApplication::processEvents();
    const int narrowest = window.width();
    CHECK(narrowest == window.minimumWidth());
    auto* bar = reader->findChild<QToolBar*>();
    auto* find = reader->findChild<QLineEdit*>("findInDocument");
    auto allThere = [&] {
        for (auto* b : bar->findChildren<QToolButton*>())
            if (b->objectName() == "qt_toolbar_ext_button")
                CHECK_FALSE(b->isVisible());
        for (auto* a : bar->actions())
            if (auto* w = bar->widgetForAction(a); w && a->isVisible()) {
                INFO(a->text().toStdString());
                CHECK(w->isVisible());
                CHECK(bar->rect().contains(w->geometry()));
            }
        CHECK(find->width() == 200);
    };
    allThere();
    // with hits, and zoomed in
    find->setText("e");
    QTest::keyClick(find, Qt::Key_Return);
    QTest::qWait(50);
    for (int i = 0; i < 12; ++i)
        reader->view()->zoomIn();
    QApplication::processEvents();
    allThere();
    CHECK(window.width() == narrowest);
    if (auto shots = qEnvironmentVariable("OURNOTES_SHOTS"); !shots.isEmpty())
        window.grab().save(shots + "/narrow-reader.png");
    // the library too, as narrow
    tabs->setCurrentIndex(0);
    QApplication::processEvents();
    CHECK(window.width() == narrowest);
    if (auto shots = qEnvironmentVariable("OURNOTES_SHOTS"); !shots.isEmpty())
        window.grab().save(shots + "/narrow-library.png");
}

TEST_CASE("reader: Add Note makes a new one beside those there are")
{
    Shelf shelf;
    shelf.env.library.createNote(shelf.env.lib, "<p>First thoughts</p>", shelf.paper);
    ReaderTab tab(shelf.env.lib, qs(shelf.pdf));
    tab.resize(1300, 800);
    tab.show();
    QApplication::processEvents();
    auto* list = tab.findChild<QListWidget*>("notesList");
    auto* editor = tab.findChild<NoteEditor*>();
    auto* add = tab.findChild<QAction*>("addItemNote");
    REQUIRE(add);
    REQUIRE(list->count() == 1);
    const auto was = editor->key();
    REQUIRE(!was.isEmpty());
    tab.findChild<NoteTextEdit*>()->moveCursor(QTextCursor::End);
    tab.findChild<NoteTextEdit*>()->insertPlainText(", and more");  // (kept, though not saved yet)
    add->trigger();
    CHECK(list->count() == 2);
    CHECK(editor->key() != was);
    REQUIRE(list->currentItem());
    CHECK(list->currentItem()->data(Qt::UserRole).toString() == editor->key());
    CHECK(tab.findChild<NoteTextEdit*>()->toPlainText().isEmpty());
    CHECK(shelf.env.library.children(shelf.env.lib, shelf.paper, "note").size() == 2);
    CHECK(jstr(*shelf.env.library.item(shelf.env.lib, ss(was)), "note").find("First thoughts, and more") != std::string::npos);
    // what is typed goes into it
    tab.findChild<NoteTextEdit*>()->insertPlainText("Second thoughts");
    editor->flush();
    CHECK(jstr(*shelf.env.library.item(shelf.env.lib, ss(editor->key())), "note").find("Second thoughts") != std::string::npos);
    add->trigger();
    CHECK(list->count() == 3);
}

TEST_CASE("main window: a PDF's tab is named after its item as it is now")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto paper = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Old title"}});
    auto att = env.library.importAttachment(env.lib, file, jstr(paper, "key"));
    auto lone = env.library.importAttachment(env.lib, file, "", false, "A PDF on its own");
    MainWindow window;
    window.resize(1200, 700);
    window.show();
    window.openAttachment(env.lib, qs(jstr(att, "key")));
    window.openAttachment(env.lib, qs(jstr(lone, "key")));
    QApplication::processEvents();
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    REQUIRE(tabs->count() == 3);
    CHECK(tabs->tabText(1) == "Old title");
    tabs->setCurrentIndex(0);
    // renamed in the library: the item's title, and the PDF on its own
    env.library.updateItem(env.lib, jstr(paper, "key"), [](Json& d) { d["title"] = "New title"; });
    env.library.updateItem(env.lib, jstr(lone, "key"), [](Json& d) {
        d["title"] = "A rather long title for a PDF that has no item of its own";
    });
    CHECK(QTest::qWaitFor([&] { return tabs->tabText(1) == "New title"; }, 2000));
    CHECK(tabs->tabToolTip(1) == "New title");
    CHECK(tabs->tabText(2) == "A rather long title for a PDF that has…");  // shortened, whole in its tooltip
    CHECK(tabs->tabToolTip(2) == "A rather long title for a PDF that has no item of its own");
    QApplication::processEvents();
    bool shown = false;
    for (auto* button : window.findChildren<QWidget*>("tabButton"))
        shown |= button->toolTip() == "New title";
    CHECK(shown);  // in the strip of tabs too
}

TEST_CASE("main window: Ctrl+Shift+Tab goes to the previous tab, also from a note")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto paper = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    env.library.createNote(env.lib, "<p>A note</p>", jstr(paper, "key"));
    auto att = env.library.importAttachment(env.lib, file, jstr(paper, "key"));
    MainWindow window;
    window.resize(1400, 800);
    window.show();
    window.openAttachment(env.lib, qs(jstr(att, "key")));
    QApplication::processEvents();
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    auto* reader = qobject_cast<ReaderTab*>(tabs->currentWidget());
    REQUIRE(reader);
    auto* side = reader->findChild<QTabWidget*>("readerContextTabs");
    REQUIRE(side);
    // as Backtab or as Tab with Shift, whichever the keyboard sends
    for (auto key : {Qt::Key_Backtab, Qt::Key_Tab}) {
        tabs->setCurrentWidget(reader);
        side->setCurrentIndex(1);
        auto* note = side->widget(1)->findChild<NoteTextEdit*>();
        REQUIRE(note);
        note->setFocus();
        QApplication::processEvents();
        QTest::keyClick(note, key, Qt::ControlModifier | Qt::ShiftModifier);
        QApplication::processEvents();
        CHECK(tabs->currentIndex() == 0);  // the library, the tab before
        CHECK(side->currentIndex() == 1);  // still Notes
    }
}

TEST_CASE("main window: many tabs wrap onto more rows")
{
    app();
    Env env;
    TempDir tmp;
    MainWindow window;
    window.resize(900, 700);
    window.show();
    QApplication::processEvents();
    for (int i = 0; i < 8; ++i) {
        auto file = tmp.path / ("paper" + std::to_string(i) + ".pdf");
        writeSamplePdf(file);
        auto parent = env.library.createItem(
            env.lib, Json{{"itemType", "journalArticle"}, {"title", "A rather long paper title number " + std::to_string(i)}});
        window.openAttachment(env.lib, qs(jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key")));
    }
    QApplication::processEvents();
    QApplication::processEvents();
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    REQUIRE(tabs->count() == 9);
    CHECK(!tabs->tabBar()->isVisible());
    auto* strip = window.findChild<QWidget*>("tabStrip");
    REQUIRE(strip);
    auto buttons = strip->findChildren<QWidget*>("tabButton");
    REQUIRE(buttons.size() == 9);
    QSet<int> rows;
    for (auto* b : buttons) {
        CHECK(b->isVisible());
        rows.insert(b->y());
        CHECK(b->geometry().right() < strip->width());
    }
    CHECK(rows.size() >= 2);  // wrapped, not squeezed into one row
    // rows that wrap reach the edge (their tabs share the space). The last one does too
    // when it is mostly full, else its tabs keep their natural widths; which it is
    // depends on the platform's font (on Linux it is nearly full here, on macOS and
    // Windows about half).
    {
        auto* area = buttons.first()->parentWidget();
        int lastRow = *std::max_element(rows.begin(), rows.end());
        for (int row : rows) {
            int right = 0;
            bool natural = true;
            for (auto* b : buttons)
                if (b->y() == row) {
                    right = std::max(right, b->geometry().right());
                    natural = natural && b->width() == b->sizeHint().width();
                }
            if (row != lastRow)
                CHECK(right == area->width() - 1);
            else
                CHECK((right == area->width() - 1 || natural));
        }
    }
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        window.grab().save(dir + "/tabs-wrapped.png");

    // clicking a tab shows it; middle-clicking closes it; the library tab cannot be closed
    auto buttonFor = [&](int index) -> QWidget* {
        auto list = strip->findChildren<QWidget*>("tabButton");
        std::sort(list.begin(), list.end(), [](QWidget* a, QWidget* b) {
            return a->y() != b->y() ? a->y() < b->y() : a->x() < b->x();
        });
        return list.value(index);
    };
    QTest::mouseClick(buttonFor(3), Qt::LeftButton, {}, QPoint(20, buttonFor(3)->height() / 2));
    CHECK(tabs->currentIndex() == 3);
    auto title = tabs->tabText(3);
    QTest::mouseClick(buttonFor(3), Qt::MiddleButton, {}, QPoint(20, 5));
    QApplication::processEvents();
    CHECK(tabs->count() == 8);
    CHECK(tabs->tabText(3) != title);
    QTest::mouseClick(buttonFor(0), Qt::MiddleButton, {}, QPoint(20, 5));
    QApplication::processEvents();
    CHECK(tabs->count() == 8);
    CHECK(tabs->tabText(0) == "Library");

    // dragging a tab onto another moves it
    auto moved = tabs->tabText(5);
    auto* from = buttonFor(5);
    auto* to = buttonFor(2);
    QTest::mousePress(from, Qt::LeftButton, {}, QPoint(20, 10));
    QTest::mouseMove(from, from->mapFromGlobal(to->mapToGlobal(QPoint(20, 10))));
    QTest::mouseRelease(from, Qt::LeftButton, {}, from->mapFromGlobal(to->mapToGlobal(QPoint(20, 10))));
    QApplication::processEvents();
    CHECK(tabs->tabText(2) == moved);
}

TEST_CASE("main window: tabs wrapping onto more rows never resize the window, which fits the screen")
{
    app();
    Env env;
    TempDir tmp;
    MainWindow window;
    window.resize(900, 600);
    window.show();
    QApplication::processEvents();
    QSize size = window.size();
    QSize minimum;  // with reader tabs open
    auto* strip = window.findChild<QWidget*>("tabStrip");
    REQUIRE(strip);
    int oneRow = strip->height();
    for (int i = 0; i < 14; ++i) {
        auto file = tmp.path / ("paper" + std::to_string(i) + ".pdf");
        writeSamplePdf(file);
        auto parent = env.library.createItem(
            env.lib, Json{{"itemType", "journalArticle"}, {"title", "A rather long paper title number " + std::to_string(i)}});
        window.openAttachment(env.lib, qs(jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key")));
        QApplication::processEvents();
        QApplication::processEvents();
        // a wrapping layout asked for its size at no width puts every tab on a row of its
        // own: the window's minimum grew with each tab, and the window with it
        CHECK(window.size() == size);
        if (i == 0)
            minimum = window.minimumSize();
        CHECK(window.minimumSize() == minimum);
    }
    CHECK(strip->height() > 2 * oneRow);  // the tabs did wrap, below them got smaller

    // so the window still fits the screen: maximized, and full screen (which macOS refuses
    // to a window whose minimum size is larger than the screen)
    QRect available = window.screen()->availableGeometry();
    CHECK(window.minimumWidth() <= available.width());
    CHECK(window.minimumHeight() <= available.height());
    window.showMaximized();
    CHECK(QTest::qWaitFor([&] { return window.isMaximized(); }, 3000));
    QApplication::processEvents();
    CHECK(window.frameGeometry().width() <= available.width());
    CHECK(window.frameGeometry().height() <= available.height());
    window.showFullScreen();
    // (on a MacBook with a notch, full screen leaves out the strip beside the camera)
    CHECK(QTest::qWaitFor(
        [&] {
            return window.isFullScreen() && window.width() == window.screen()->geometry().width() &&
                   window.height() >= available.height();
        },
        5000));
    window.showNormal();
    CHECK(QTest::qWaitFor([&] { return !window.isFullScreen(); }, 5000));
}

TEST_CASE("main window: Control-Command-F (F11 elsewhere) enters and leaves full screen")
{
    app();
    Env env;
    MainWindow window;
    window.resize(900, 600);
    window.show();
    window.activateWindow();
    REQUIRE(QTest::qWaitForWindowActive(&window));
#ifdef Q_OS_MACOS
    QKeySequence key(Qt::CTRL | Qt::META | Qt::Key_F);  // Qt's Ctrl is Command, its Meta is Control
#else
    QKeySequence key = QKeySequence::keyBindings(QKeySequence::FullScreen).value(0);
    REQUIRE(!key.isEmpty());
#endif
    QTest::keySequence(&window, key);
    CHECK(QTest::qWaitFor([&] { return window.isFullScreen(); }, 5000));
    QTest::keySequence(&window, key);
    CHECK(QTest::qWaitFor([&] { return !window.isFullScreen(); }, 5000));
}

TEST_CASE("main window: the tabs make room for the title bar macOS slides over a full-screen window")
{
    app();
    Env env;
    MainWindow window;
    window.resize(900, 600);
    window.show();
    QApplication::processEvents();
    auto* strip = window.findChild<QWidget*>("tabStrip");
    REQUIRE(strip);
    int top = strip->mapTo(&window, QPoint(0, 0)).y();
    int height = window.centralWidget()->height();
    // with the pointer at the top of the screen, macOS shows the menu and title bar over the
    // window; the window moves its content below them, and back when they go
    window.setTitleBarOverlap(27);
    QApplication::processEvents();
    CHECK(strip->mapTo(&window, QPoint(0, 0)).y() == top + 27);
    CHECK(window.size() == QSize(900, 600));
    CHECK(window.centralWidget()->height() == height);  // the rest of the window gets shorter
    window.setTitleBarOverlap(0);
    QApplication::processEvents();
    CHECK(strip->mapTo(&window, QPoint(0, 0)).y() == top);
}

TEST_CASE("help: the window of shortcuts, with every one of the menus' in it")
{
    app();
    Env env;
    MainWindow window;
    window.show();
    QAction* help = nullptr;
    QStringList menus;
    for (auto* a : window.findChildren<QAction*>()) {
        if (a->text() == "Keyboard Shortcuts")
            help = a;
        if (auto keys = a->shortcut().toString(QKeySequence::PortableText); keys.startsWith("Ctrl+Shift+") && a->shortcut().count() == 1)
            menus << keys;
    }
    REQUIRE(help);
    help->trigger();
    auto* shortcuts = window.findChild<ShortcutsWindow*>();
    REQUIRE(shortcuts);
    CHECK(shortcuts->isVisible());
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        shortcuts->grab().save(dir + "/shortcuts.png");
    QStringList listed;
    for (auto* w : shortcuts->findChildren<QWidget*>())
        listed << w->accessibleName().split(" / ");
    CHECK(listed.contains("Ctrl+Shift+T"));
    CHECK(menus.size() >= 8);
    for (auto& keys : menus) {
        if (keys == "Ctrl+Shift+Backtab" || keys == "Ctrl+Shift+,")  // (the platform's Previous Tab and Preferences)
            continue;
        CAPTURE(keys.toStdString());
        CHECK(listed.contains(keys));
    }
}

TEST_CASE("main window: no menu item is taken for Quit, Preferences or About because of its text")
{
    app();
    Env env;
    MainWindow window;
    window.resize(900, 600);
    window.show();
    window.setWindowState(Qt::WindowFullScreen);
    QApplication::processEvents();
    auto menus = window.menuBar()->findChildren<QMenu*>();
    for (auto* menu : menus)
        emit menu->aboutToShow();  // the View menu then calls its item "Exit Full Screen"
    // Qt on macOS moves an item into the application menu by the start of its text unless
    // its role says otherwise: "Exit Full Screen" became Quit, with Command-Control-F
    static const QRegularExpression guessed("^(quit|exit|about|config|preference|options|setting|setup)|about$",
                                            QRegularExpression::CaseInsensitiveOption);
    QAction* quit = nullptr;
    for (auto* menu : menus)
        for (auto* action : menu->actions()) {
            QString text = action->text().remove('&');
            if (action->menuRole() == QAction::TextHeuristicRole) {
                INFO(text.toStdString());
                CHECK(!text.contains(guessed));
            }
            if (action->menuRole() == QAction::QuitRole)
                quit = action;
        }
    REQUIRE(quit);
    CHECK(quit->shortcut() == QKeySequence(QKeySequence::Quit));
    window.setWindowState(Qt::WindowNoState);
}

TEST_CASE("windows: Ctrl+W (Command-W) closes any window but the main one, where it closes a tab")
{
    app();
    Env env;
    installCloseShortcuts();
    TempDir tmp;
    MainWindow window;
    window.resize(900, 600);
    window.show();
    for (int i = 0; i < 2; ++i) {
        auto file = tmp.path / ("paper" + std::to_string(i) + ".pdf");
        writeSamplePdf(file);
        auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
        window.openAttachment(env.lib, qs(jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key")));
    }
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    REQUIRE(tabs->count() == 3);
    auto activate = [](QWidget* w) {
        w->show();
        w->raise();
        w->activateWindow();
        return QTest::qWaitForWindowActive(w);
    };

    StorageWindow storage(&window);  // Tools → Storage and Sync Status
    REQUIRE(activate(&storage));
    QTest::keySequence(&storage, QKeySequence("Ctrl+W"));
    CHECK(!storage.isVisible());
    CHECK(tabs->count() == 3);  // not a tab of the main window

    QDialog dialog(&window);  // and the platform's Close (Ctrl+F4 on Windows)
    REQUIRE(activate(&dialog));
    QTest::keySequence(&dialog, QKeySequence(QKeySequence::Close));
    CHECK(!dialog.isVisible());

    // macOS's menu bar takes ⌘W before the front window does, and triggers the main
    // window's Close Tab: that closes the front window then, not a tab
    QAction* closeTab = nullptr;
    for (auto* a : window.findChildren<QAction*>())
        if (a->text() == "Close Tab" && a->shortcut() == QKeySequence("Ctrl+W"))
            closeTab = a;
    REQUIRE(closeTab);
    StorageWindow front(&window);
    REQUIRE(activate(&front));
    closeTab->trigger();
    CHECK(!front.isVisible());
    CHECK(tabs->count() == 3);

    // in the main window it is still Close Tab
    REQUIRE(activate(&window));
    tabs->setCurrentIndex(2);
    QTest::keySequence(&window, QKeySequence("Ctrl+W"));
    CHECK(tabs->count() == 2);
    CHECK(window.isVisible());
}

TEST_CASE("main window: Control-Tab and Control-Shift-Tab switch tabs")
{
    app();
    Env env;
    TempDir tmp;
    MainWindow window;
    window.resize(1200, 800);
    window.show();
    for (int i = 0; i < 2; ++i) {
        auto file = tmp.path / ("paper" + std::to_string(i) + ".pdf");
        writeSamplePdf(file);
        auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
        window.openAttachment(env.lib, qs(jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key")));
    }
    window.activateWindow();
    REQUIRE(QTest::qWaitForWindowActive(&window));
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    REQUIRE(tabs->count() == 3);
    tabs->setCurrentIndex(0);
    QApplication::processEvents();
#ifdef Q_OS_MACOS
    auto control = Qt::MetaModifier;  // the Control key; Qt's Ctrl is Command, and Command-Tab switches applications
#else
    auto control = Qt::ControlModifier;
#endif
    QTest::keyClick(&window, Qt::Key_Tab, control);
    CHECK(tabs->currentIndex() == 1);
    QTest::keyClick(QApplication::focusWidget() ? QApplication::focusWidget() : &window, Qt::Key_Tab, control);
    CHECK(tabs->currentIndex() == 2);
    QTest::keyClick(QApplication::focusWidget() ? QApplication::focusWidget() : &window, Qt::Key_Backtab,
                    control | Qt::ShiftModifier);
    CHECK(tabs->currentIndex() == 1);
}

TEST_CASE("library: with a band picture the list has no stripes, in light and dark mode")
{
    app();
    // macOS's style also paints alternating rows into the empty area below the items, as
    // Finder does; Fusion does not, so make it
    struct EmptyAreaStripes : QProxyStyle {
        int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                      QStyleHintReturn* data) const override
        {
            return hint == SH_ItemView_PaintAlternatingRowColorsForEmptyArea
                       ? 1
                       : QProxyStyle::styleHint(hint, option, widget, data);
        }
    };
    for (auto appearance : {Appearance::Light, Appearance::Dark}) {
        INFO((appearance == Appearance::Light ? "light" : "dark") << " mode");
        applyAppearance(appearance);
        Env env;
        env.config.set("/ui/bandBackground", true);
        auto bands = env.library.dataDir() / "backgrounds" / "bands";
        fs::create_directories(bands);
        QImage picture(100, 2000, QImage::Format_RGB32);  // fitted and centred: the whole height, mid-list
        picture.fill(Qt::red);
        REQUIRE(picture.save(qpath(bands / "band.png")));
        env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "One"}});
        env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Two"}});
        EmptyAreaStripes style;
        LibraryView view;
        view.itemsView()->setStyle(&style);
        view.resize(1200, 700);
        view.show();
        QApplication::processEvents();
        auto* items = view.itemsView();
        REQUIRE(items->model()->rowCount() == 2);
        CHECK(!items->alternatingRowColors());

        QRect first = items->visualRect(items->model()->index(0, 0));
        QRect second = items->visualRect(items->model()->index(1, 0));
        QImage shot = items->viewport()->grab().toImage();
        int x = items->viewport()->width() / 2;
        double dpr = shot.devicePixelRatio();
        auto at = [&](int y) { return shot.pixelColor(int(x * dpr), int(y * dpr)); };
        QColor row = at(first.center().y());
        CHECK(row.red() - row.green() > 8);  // the picture, faintly
        CHECK(at(second.center().y()) == row);
        for (int band = 1; band <= 4; ++band) {
            int y = second.center().y() + band * second.height();
            REQUIRE(y < items->viewport()->height());
            INFO("stripe " << band << " below the items");
            CHECK(at(y) == row);
        }

        // without a picture the rows alternate again
        env.config.set("/ui/bandBackground", false);
        emit AppContext::get().appearanceChanged();
        CHECK(items->alternatingRowColors());
        items->setStyle(nullptr);
    }
    applyAppearance(Appearance::System);
}

// Run at 150% too (ctest: test_gui_scaled), where it failed: a row's edge is inside a pixel
// the row above shares, and repainting only the rows whose selection changed left a line
// of the old highlight behind (and cut one off the new).
TEST_CASE("library: a new selection leaves no line of the old one")
{
    app();
    Env env;
    for (int i = 0; i < 15; ++i)
        env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper " + std::to_string(i)}});
    MainWindow window;
    window.resize(1200, 700);
    window.show();
    QTest::qWait(100);
    std::vector<QTreeView*> views;  // the items, then the collections (a click there changes the items)
    for (auto* t : window.findChild<LibraryView*>()->findChildren<QTreeView*>())
        if (qobject_cast<ItemsModel*>(t->model()))
            views.push_back(t);
    views.push_back(window.findChild<CollectionTree*>());
    REQUIRE(views.size() == 2);
#ifndef OURNOTES_TEST_BACKING_STORE
    MESSAGE("Qt's private headers are not there: the pixels are not compared");
#endif
    // the window's pixels as they are on the screen (painted bit by bit), not drawn anew; a
    // screen grab gives only part of them offscreen when scaled
    auto shown = [&] {
#ifdef OURNOTES_TEST_BACKING_STORE
        return window.backingStore()->handle()->toImage();
#else
        return QImage();
#endif
    };
    for (auto* view : views) {
        if (view == views.back())
            view->expandAll();
        QTest::qWait(100);
        std::vector<QModelIndex> rows;  // as shown
        for (auto i = view->model()->index(0, 0); i.isValid() && rows.size() < 10; i = view->indexBelow(i))
            rows.push_back(i);
        REQUIRE(rows.size() >= 4);
        // one row, then one far from it (drawing a row next to the first would paint over
        // what it left behind)
        for (size_t n : {size_t(1), rows.size() - 1}) {
            QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, view->visualRect(rows[n]).center());
            QTest::qWait(100);
        }
        auto painted = shown().convertToFormat(QImage::Format_RGB32);
        auto fresh = window.grab().toImage().convertToFormat(QImage::Format_RGB32);  // drawn anew
        if (!painted.isNull())
            CHECK(painted == fresh);
    }
}

TEST_CASE("library: Esc in the search clears it and the selection")
{
    app();
    Env env;
    env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Alpha"}});
    env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Beta"}});
    MainWindow window;
    window.resize(1200, 700);
    window.show();
    QApplication::processEvents();
    auto* search = window.findChild<SearchField*>("librarySearch");
    REQUIRE(search);
    QTreeView* items = nullptr;
    for (auto* t : window.findChild<LibraryView*>()->findChildren<QTreeView*>())
        if (qobject_cast<ItemsModel*>(t->model()))
            items = t;
    REQUIRE(items);
    search->setFocus();
    QTest::keyClicks(search, "Alp");
    CHECK(QTest::qWaitFor([&] { return items->model()->rowCount() == 1; }));
    items->setCurrentIndex(items->model()->index(0, 0));
    REQUIRE(items->selectionModel()->hasSelection());
    QTest::keyClick(search, Qt::Key_Escape);
    CHECK(search->text().isEmpty());
    CHECK(items->model()->rowCount() == 2);  // at once
    CHECK(!items->selectionModel()->hasSelection());
}

TEST_CASE("search: Up and Down go through earlier searches, those starting with what was typed")
{
    app();
    Env env;
    SearchField field;
    field.show();
    field.setFocus();
    for (auto s : {"robot", "rocket", "vision"}) {
        QTest::keyClicks(&field, s);
        QTest::keyClick(&field, Qt::Key_Return);  // kept
        field.clear();
    }
    CHECK(field.history() == QStringList{"robot", "rocket", "vision"});
    CHECK(env.config.get("/ui/searchHistory", Json()).dump() == R"(["robot","rocket","vision"])");
    std::vector<QString> seen;
    auto key = [&](Qt::Key k) {
        QTest::keyClick(&field, k);
        seen.push_back(field.text());
    };
    for (auto k : {Qt::Key_Up, Qt::Key_Up, Qt::Key_Up, Qt::Key_Up, Qt::Key_Down, Qt::Key_Down, Qt::Key_Down})
        key(k);
    CHECK(seen == std::vector<QString>{"vision", "rocket", "robot", "robot", "rocket", "vision", ""});
    // with "ro" typed, only those starting with it, and back to "ro"
    seen.clear();
    QTest::keyClicks(&field, "ro");
    for (auto k : {Qt::Key_Up, Qt::Key_Up, Qt::Key_Down, Qt::Key_Down})
        key(k);
    CHECK(seen == std::vector<QString>{"rocket", "robot", "rocket", "ro"});
    // the search just made still in the field (not typed now): Up goes through the others
    field.clear();
    QTest::keyClicks(&field, "vision");
    QTest::keyClick(&field, Qt::Key_Return);
    seen.clear();
    for (auto k : {Qt::Key_Up, Qt::Key_Up, Qt::Key_Down, Qt::Key_Down})
        key(k);
    CHECK(seen == std::vector<QString>{"rocket", "robot", "rocket", "vision"});
    // the next field (the next start) has them too
    SearchField again;
    CHECK(again.history() == QStringList{"robot", "rocket", "vision"});
}

TEST_CASE("reader: Esc in the find clears it and its hits; it has a history of its own")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    auto key = qs(jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key"));
    ReaderTab tab(env.lib, key);
    tab.resize(1200, 900);
    tab.show();
    tab.activateWindow();
    REQUIRE(QTest::qWaitForWindowActive(&tab));
    auto* find = tab.findChild<SearchField*>("findInDocument");
    REQUIRE(find);
    auto status = [&] {
        for (auto* l : tab.findChildren<QLabel*>())
            if (l->text().contains(" of ") || l->text() == "No results")
                return l->text();
        return QString();
    };
    find->setFocus();
    QTest::keyClicks(find, "line");
    QTest::keyClick(find, Qt::Key_Return);
    CHECK(QTest::qWaitFor([&] { return status() == "1 of 1"; }));
    QTest::keyClick(find, Qt::Key_Escape);
    CHECK(find->text().isEmpty());
    CHECK(status().isEmpty());
    CHECK(tab.view()->hasFocus());  // the page keys work again
    // Shift+Enter: backwards
    find->setFocus();
    QTest::keyClicks(find, "o");
    QTest::keyClick(find, Qt::Key_Return);
    CHECK(QTest::qWaitFor([&] { return status().startsWith("1 of "); }));
    QString total = status().mid(5);
    QTest::keyClick(find, Qt::Key_Return, Qt::ShiftModifier);
    CHECK(QTest::qWaitFor([&] { return status() == total + " of " + total; }));
    QTest::keyClick(find, Qt::Key_Escape);
    // Up: the word found before, from the find's own history
    find->setFocus();
    QTest::keyClick(find, Qt::Key_Up);
    QTest::keyClick(find, Qt::Key_Up);
    CHECK(find->text() == "line");
    CHECK(find->history() == QStringList{"line", "o"});
    CHECK(env.config.get("/reader/findHistory", Json()).dump() == R"(["line","o"])");
    CHECK(env.config.get("/ui/searchHistory", Json::array()).empty());
    // Esc in any other field: the keys back on the page
    find->clear();
    for (auto* field : tab.findChildren<QLineEdit*>()) {
        if (!field->isVisible() || field == find)
            continue;
        field->setFocus();
        REQUIRE(field->hasFocus());
        QTest::keyClick(field, Qt::Key_Escape);
        CHECK(tab.view()->hasFocus());
    }
}

TEST_CASE("library: I and N open Info and Notes, Esc on the list selects nothing")
{
    app();
    Env env;
    env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Alpha"}});
    MainWindow window;
    window.resize(1200, 700);
    window.show();
    window.activateWindow();
    REQUIRE(QTest::qWaitForWindowActive(&window));
    QTreeView* items = nullptr;
    for (auto* t : window.findChild<LibraryView*>()->findChildren<QTreeView*>())
        if (qobject_cast<ItemsModel*>(t->model()))
            items = t;
    REQUIRE(items);
    auto* tabs = window.findChild<ItemPane*>()->findChild<QTabWidget*>();
    items->setFocus();
    items->setCurrentIndex(items->model()->index(0, 0));
    QApplication::processEvents();
    QTest::keyClick(items, Qt::Key_N);
    CHECK(tabs->currentIndex() == 1);
    CHECK(env.config.get("/ui/itemPaneTab", "").get<std::string>() == "notes");
    QTest::keyClick(items, Qt::Key_I);
    CHECK(tabs->currentIndex() == 0);
    CHECK(items->hasFocus());
    REQUIRE(items->selectionModel()->hasSelection());
    QTest::keyClick(items, Qt::Key_Escape);
    CHECK(!items->selectionModel()->hasSelection());
}

TEST_CASE("library: Esc in a field gives the keys back to the item list")
{
    app();
    Env env;
    env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Alpha"}});
    MainWindow window;
    window.resize(1200, 700);
    window.show();
    window.activateWindow();
    REQUIRE(QTest::qWaitForWindowActive(&window));
    QTreeView* items = nullptr;
    for (auto* t : window.findChild<LibraryView*>()->findChildren<QTreeView*>())
        if (qobject_cast<ItemsModel*>(t->model()))
            items = t;
    REQUIRE(items);
    items->setCurrentIndex(items->model()->index(0, 0));
    QApplication::processEvents();
    int tried = 0;
    for (auto* field : window.findChild<LibraryView*>()->findChildren<QLineEdit*>()) {
        if (!field->isVisible() || field->isReadOnly())
            continue;
        field->setFocus();
        REQUIRE(field->hasFocus());
        QTest::keyClick(field, Qt::Key_Escape);
        CHECK(items->hasFocus());
        ++tried;
    }
    CHECK(tried >= 2);  // the search, the tag filter, the item's fields
}

TEST_CASE("search: Tab completes from earlier searches, then lists them")
{
    app();
    Env env;
    QWidget window;
    auto* field = new SearchField(&window);
    auto* next = new QLineEdit(&window);
    field->setGeometry(10, 10, 300, 30);
    next->setGeometry(10, 300, 300, 30);
    window.resize(400, 400);
    window.show();
    window.activateWindow();
    REQUIRE(QTest::qWaitForWindowActive(&window));
    for (auto s : {"humanoid robot", "humanoid control", "vision"})
        field->remember(s);
    field->setFocus();
    // one search starting with it: the whole of it
    QTest::keyClicks(field, "vis");
    QTest::keyClick(field, Qt::Key_Tab);
    CHECK(field->text() == "vision");
    CHECK(field->hasFocus());
    // two: as far as both agree
    field->clear();
    QTest::keyClicks(field, "hum");
    QTest::keyClick(field, Qt::Key_Tab);
    CHECK(field->text() == "humanoid ");
    CHECK(!field->isListShown());
    // and Tab again: the list, the latest first, highlighted and in the field
    QTest::keyClick(field, Qt::Key_Tab);
    REQUIRE(field->isListShown());
    CHECK(field->listed() == QStringList{"humanoid control", "humanoid robot"});
    CHECK(field->listedCurrent() == 0);
    CHECK(field->text() == "humanoid control");
    QTest::keyClick(field, Qt::Key_Tab);
    CHECK(field->listedCurrent() == 1);
    CHECK(field->text() == "humanoid robot");
    QTest::keyClick(field, Qt::Key_Tab);  // round again
    CHECK(field->listedCurrent() == 0);
    QTest::keyClick(field, Qt::Key_Tab, Qt::ShiftModifier);
    CHECK(field->text() == "humanoid robot");
    QTest::keyClick(field, Qt::Key_Return);  // taken
    CHECK(!field->isListShown());
    CHECK(field->text() == "humanoid robot");
    // Esc in the list: back to what was typed
    field->clear();
    QTest::keyClicks(field, "humanoid ");
    QTest::keyClick(field, Qt::Key_Tab);
    REQUIRE(field->isListShown());
    QTest::keyClick(field, Qt::Key_Escape);
    CHECK(!field->isListShown());
    CHECK(field->text() == "humanoid ");
    // the one taken with Enter was searched again: the latest now, it comes first
    QTest::keyClick(field, Qt::Key_Tab);
    CHECK(field->listed() == QStringList{"humanoid robot", "humanoid control"});
    // typing goes on from the one shown, without the list
    QTest::keyClicks(field, "s");
    CHECK(!field->isListShown());
    CHECK(field->text() == "humanoid robots");
    // Tab is for completing: after a completion, or with nothing to complete, it stays
    field->clear();
    QTest::keyClicks(field, "vis");
    QTest::keyClick(field, Qt::Key_Tab);
    QTest::keyClick(field, Qt::Key_Tab);
    CHECK(field->text() == "vision");
    CHECK(field->hasFocus());
    field->clear();
    QTest::keyClicks(field, "zzz");
    QTest::keyClick(field, Qt::Key_Tab);
    CHECK(field->text() == "zzz");
    CHECK(field->hasFocus());
    // nothing typed (just after Ctrl+F, say): all of them, the latest first
    field->clear();
    QTest::keyClick(field, Qt::Key_Tab);
    REQUIRE(field->isListShown());
    QStringList latestFirst = field->history();
    std::reverse(latestFirst.begin(), latestFirst.end());
    CHECK(field->listed() == latestFirst);
    CHECK(field->text() == latestFirst.front());
    QTest::keyClick(field, Qt::Key_Escape);  // back to nothing
    CHECK(field->text().isEmpty());
    CHECK(field->hasFocus());
    // Shift+Tab, outside the list, moves on as anywhere else
    QTest::keyClick(field, Qt::Key_Tab, Qt::ShiftModifier);
    CHECK(!field->hasFocus());
    (void)next;
}

TEST_CASE("search: the list opens over a field with no room below it")
{
    app();
    Env env;
    QWidget window;
    auto* top = new SearchField(&window);
    auto* bottom = new SearchField(&window);
    top->setGeometry(10, 10, 300, 30);
    bottom->setGeometry(10, 360, 300, 30);
    window.resize(400, 400);
    window.show();
    window.activateWindow();
    REQUIRE(QTest::qWaitForWindowActive(&window));
    for (auto* f : {top, bottom}) {
        for (auto s : {"one", "two", "three"})
            f->remember(s);
        f->setFocus();
        QTest::keyClick(f, Qt::Key_Tab);  // all of them
        REQUIRE(f->isListShown());
        QWidget* list = nullptr;
        for (auto* w : window.findChildren<QWidget*>("searchHistoryList"))
            if (w->isVisible())
                list = w;
        REQUIRE(list);
        if (f == top)
            CHECK(list->geometry().top() >= f->geometry().bottom());
        else
            CHECK(list->geometry().bottom() <= f->geometry().top());
        CHECK(window.rect().contains(list->geometry()));
        QTest::keyClick(f, Qt::Key_Escape);
    }
}

TEST_CASE("search: the list shows five, PgDn and PgUp go by five, Ctrl+Backspace forgets one")
{
    app();
    Env env;
    QWidget window;
    auto* field = new SearchField(&window);
    field->setGeometry(10, 10, 300, 30);
    window.resize(400, 400);
    window.show();
    window.activateWindow();
    REQUIRE(QTest::qWaitForWindowActive(&window));
    for (int i = 1; i <= 12; ++i)
        field->remember(QString("paper %1").arg(i, 2, 10, QChar('0')));
    field->setFocus();
    QTest::keyClicks(field, "paper ");
    QTest::keyClick(field, Qt::Key_Tab);  // "paper 0" and "paper 1" share "paper " only: the list
    REQUIRE(field->isListShown());
    CHECK(field->listed().size() == 12);
    auto* list = window.findChild<QListWidget*>();
    REQUIRE(list);
    CHECK(list->height() == 5 * list->sizeHintForRow(0));  // five at a time
    CHECK(field->listedCount() == "1/12");
    CHECK(field->text() == "paper 12");  // the latest first
    QTest::keyClick(field, Qt::Key_PageDown);
    CHECK(field->listedCount() == "6/12");
    CHECK(field->text() == "paper 07");
    QTest::keyClick(field, Qt::Key_PageDown);
    QTest::keyClick(field, Qt::Key_PageDown);  // no further than the last
    CHECK(field->listedCount() == "12/12");
    QTest::keyClick(field, Qt::Key_PageUp);
    CHECK(field->listedCount() == "7/12");
    // Ctrl+Backspace: the highlighted one forgotten, the next one highlighted in its place
    QString gone = field->text();
    QTest::keyClick(field, Qt::Key_Backspace, Qt::ControlModifier);
    CHECK(!field->history().contains(gone));
    CHECK(field->listed().size() == 11);
    CHECK(field->listedCount() == "7/11");
    CHECK(field->text() != gone);
    CHECK(env.config.get("/ui/searchHistory", Json()).dump().find(ss(gone)) == std::string::npos);
    QTest::keyClick(field, Qt::Key_Escape);
    field->clear();
    QTest::keyClicks(field, "paper 0");  // 01 … 09, without the one forgotten
    QTest::keyClick(field, Qt::Key_Tab);
    REQUIRE(field->isListShown());
    CHECK(field->listed().size() == 8);
    CHECK(field->listedCount() == "1/8");
    QTest::keyClick(field, Qt::Key_Escape);
    // five or fewer: no count
    field->clear();
    QTest::keyClicks(field, "paper 1");  // 10, 11, 12
    QTest::keyClick(field, Qt::Key_Tab);
    REQUIRE(field->isListShown());
    CHECK(field->listed().size() == 3);
    CHECK(field->listedCount().isEmpty());
    QTest::keyClick(field, Qt::Key_Escape);
    // and the last 1000 kept
    for (int i = 0; i < 1005; ++i)
        field->remember(QString("search %1").arg(i));
    CHECK(field->history().size() == 1000);
    CHECK(field->history().back() == "search 1004");
}

TEST_CASE("search fields: Aa (or Alt+C) matches case, in the library and in a PDF")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto paper = env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Robot Arms"}});
    env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "robot legs"}});
    env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Vision"}});  // (the search applied: 2)
    auto pdf = qs(jstr(env.library.importAttachment(env.lib, file, jstr(paper, "key")), "key"));
    MainWindow window;
    window.resize(1200, 700);
    window.show();
    QApplication::processEvents();
    auto* search = window.findChild<SearchField*>("librarySearch");
    REQUIRE(search);
    auto* button = search->findChild<QAction*>("matchCase");
    REQUIRE(button);
    QTreeView* items = nullptr;
    for (auto* t : window.findChild<LibraryView*>()->findChildren<QTreeView*>())
        if (qobject_cast<ItemsModel*>(t->model()))
            items = t;
    search->setFocus();
    QTest::keyClicks(search, "Robot");
    CHECK(QTest::qWaitFor([&] { return items->model()->rowCount() == 2; }));
    button->trigger();  // as written now
    CHECK(search->caseSensitive());
    CHECK(items->model()->rowCount() == 1);
    CHECK(env.config.get("/ui/searchCaseSensitive", false).get<bool>());
    QTest::keyClick(search, Qt::Key_C, Qt::AltModifier);  // and back
    CHECK(!search->caseSensitive());
    CHECK(items->model()->rowCount() == 2);

    // a PDF's find
    ReaderTab tab(env.lib, pdf);
    tab.resize(1000, 800);
    tab.show();
    auto* find = tab.findChild<SearchField*>("findInDocument");
    REQUIRE(find);
    auto status = [&] {
        for (auto* l : tab.findChildren<QLabel*>())
            if (l->text().contains(" of ") || l->text() == "No results")
                return l->text();
        return QString();
    };
    find->setFocus();
    QTest::keyClicks(find, "hello");
    QTest::keyClick(find, Qt::Key_Return);
    CHECK(QTest::qWaitFor([&] { return status() == "1 of 1"; }));
    find->findChild<QAction*>("matchCase")->trigger();  // the hits again, as written
    CHECK(QTest::qWaitFor([&] { return status() == "No results"; }));
    find->clear();
    QTest::keyClicks(find, "Hello");
    QTest::keyClick(find, Qt::Key_Return);
    CHECK(QTest::qWaitFor([&] { return status() == "1 of 1"; }));
    CHECK(env.config.get("/reader/findCaseSensitive", false).get<bool>());
    // the next PDF opens matching case too
    ReaderTab again(env.lib, pdf);
    CHECK(again.findChild<SearchField*>("findInDocument")->caseSensitive());
}

TEST_CASE("notes: finding in a note never changes the window's minimum size")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto paper = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    auto note = env.library.createNote(env.lib, "<p>Alpha beta alpha</p><p>gamma Alpha</p>", jstr(paper, "key"));
    auto att = env.library.importAttachment(env.lib, file, jstr(paper, "key"));
    MainWindow window;
    window.resize(1000, 700);
    window.show();
    QApplication::processEvents();
    std::set<int> widths, heights;
    auto record = [&] {
        QApplication::processEvents();
        widths.insert(window.minimumWidth());
        heights.insert(window.minimumHeight());
    };
    auto typeAndDelete = [&](NoteEditor* editor) {
        REQUIRE(editor);
        auto* edit = editor->findChild<NoteTextEdit*>();
        edit->setFocus();
        QTest::keyClick(edit, Qt::Key_F, Qt::ControlModifier);
        auto* find = editor->findChild<SearchField*>("findInNote");
        REQUIRE(find->isVisible());
        record();
        // found, then not, then nothing typed, again and again
        for (auto keys : {"al", "alx", "", "gamma", "q", "", "alpha beta", ""}) {
            find->clear();
            QTest::keyClicks(find, keys);
            record();
            QTest::keyClick(find, Qt::Key_Backspace);
            record();
        }
        QTest::keyClick(find, Qt::Key_Escape);
        record();
    };
    // beside a PDF
    window.openAttachment(env.lib, qs(jstr(att, "key")));
    QApplication::processEvents();
    auto* reader = qobject_cast<ReaderTab*>(window.findChild<QTabWidget*>("mainTabs")->currentWidget());
    REQUIRE(reader);
    reader->findChild<QTabWidget*>("readerContextTabs")->setCurrentIndex(1);
    widths.clear();
    heights.clear();
    record();
    typeAndDelete(reader->findChild<NoteEditor*>());
    CHECK(widths.size() == 1);
    CHECK(heights.size() == 1);
    // and in the library's item pane
    window.findChild<QTabWidget*>("mainTabs")->setCurrentIndex(0);
    window.findChild<LibraryView*>()->selectItem(qs(jstr(note, "key")));
    QApplication::processEvents();
    NoteEditor* inPane = nullptr;
    for (auto* e : window.findChild<LibraryView*>()->findChildren<NoteEditor*>())
        if (e->isVisible() && e->key() == qs(jstr(note, "key")))
            inPane = e;
    widths.clear();
    heights.clear();
    record();
    typeAndDelete(inPane);
    CHECK(widths.size() == 1);
    CHECK(heights.size() == 1);
}

TEST_CASE("notes: Ctrl+F finds in the note, in a bar at its bottom that Esc closes")
{
    app();
    Env env;
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Paper"}});
    auto note = env.library.createNote(env.lib, "<p>Alpha beta alpha</p><p>gamma Alpha</p>", jstr(parent, "key"));
    MainWindow window;
    window.resize(1200, 700);
    window.show();
    window.activateWindow();
    REQUIRE(QTest::qWaitForWindowActive(&window));
    window.findChild<LibraryView*>()->selectItem(qs(jstr(note, "key")));
    QApplication::processEvents();
    NoteEditor* editor = nullptr;
    for (auto* e : window.findChildren<NoteEditor*>())
        if (e->isVisible() && e->key() == qs(jstr(note, "key")))
            editor = e;
    REQUIRE(editor);
    auto* edit = editor->findChild<NoteTextEdit*>();
    auto* bar = editor->findChild<QWidget*>("noteFindBar");
    auto* find = editor->findChild<SearchField*>("findInNote");
    auto* status = editor->findChild<QLabel*>("noteFindStatus");
    REQUIRE(bar);
    CHECK(!bar->isVisible());
    edit->setFocus();
    edit->moveCursor(QTextCursor::Start);
    QTest::keyClick(edit, Qt::Key_F, Qt::ControlModifier);  // the note's, not the library's search
    REQUIRE(bar->isVisible());
    CHECK(find->hasFocus());
    CHECK(window.findChild<SearchField*>("librarySearch")->text().isEmpty());
    CHECK(bar->geometry().top() > edit->geometry().bottom() - 1);  // under the note
    QTest::keyClicks(find, "alpha");
    CHECK(status->text() == "1 of 3");
    CHECK(edit->extraSelections().size() == 3);
    CHECK(edit->textCursor().selectedText() == "Alpha");
    QTest::keyClick(find, Qt::Key_Return);
    CHECK(status->text() == "2 of 3");
    QTest::keyClick(find, Qt::Key_Return, Qt::ShiftModifier);
    QTest::keyClick(find, Qt::Key_Return, Qt::ShiftModifier);  // round to the last
    CHECK(status->text() == "3 of 3");
    find->findChild<QAction*>("matchCase")->trigger();
    CHECK(status->text() == "1 of 1");
    CHECK(edit->textCursor().selectedText() == "alpha");
    find->findChild<QAction*>("matchCase")->trigger();
    // Esc: no bar, no marks, the keys back in the note; the word kept for Up
    QTest::keyClick(find, Qt::Key_Escape);
    CHECK(!bar->isVisible());
    CHECK(edit->extraSelections().isEmpty());
    CHECK(edit->hasFocus());
    QTest::keyClick(edit, Qt::Key_F, Qt::ControlModifier);
    QTest::keyClick(find, Qt::Key_Up);
    CHECK(find->text() == "alpha");
    // Esc in the note itself closes the bar as well
    edit->setFocus();
    QTest::keyClick(edit, Qt::Key_Escape);
    CHECK(!bar->isVisible());
    CHECK(edit->hasFocus());
}

TEST_CASE("reader: Ctrl+F in the note beside the PDF finds in the note, on the page in the PDF")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    env.library.createNote(env.lib, "<p>my notes on the paper</p>", jstr(parent, "key"));
    auto pdf = qs(jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key"));
    env.config.set("/ui/itemPaneTab", "notes");
    MainWindow window;
    window.resize(1400, 800);
    window.show();
    window.activateWindow();
    REQUIRE(QTest::qWaitForWindowActive(&window));
    window.openAttachment(env.lib, pdf);
    QApplication::processEvents();
    auto* tab = qobject_cast<ReaderTab*>(window.findChild<QTabWidget*>("mainTabs")->currentWidget());
    REQUIRE(tab);
    auto* edit = tab->findChild<NoteTextEdit*>();
    auto* bar = tab->findChild<QWidget*>("noteFindBar");
    auto* pdfFind = tab->findChild<SearchField*>("findInDocument");
    REQUIRE(edit);
    REQUIRE(bar);
    edit->setFocus();
    QTest::keyClick(edit, Qt::Key_F, Qt::ControlModifier);
    CHECK(bar->isVisible());
    auto* noteFind = tab->findChild<SearchField*>("findInNote");
    CHECK(noteFind->hasFocus());
    QTest::keyClicks(noteFind, "notes");
    QTest::keyClick(noteFind, Qt::Key_F, Qt::ControlModifier);  // again: still the note's
    CHECK(noteFind->hasFocus());
    CHECK(noteFind->selectedText() == "notes");
    CHECK(!pdfFind->hasFocus());
    QTest::keyClick(noteFind, Qt::Key_Escape);
    CHECK(!bar->isVisible());
    tab->view()->setFocus();
    QTest::keyClick(tab->view(), Qt::Key_F, Qt::ControlModifier);
    CHECK(pdfFind->hasFocus());
    CHECK(!bar->isVisible());
}

TEST_CASE("library: sorting by a column keeps the columns' widths")
{
    app();
    Env env;
    for (int i = 0; i < 30; ++i)
        env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper " + std::to_string(i)},
                                             {"date", "202" + std::to_string(i % 7) + "-0" + std::to_string(1 + i % 9)}});
    MainWindow window;
    window.resize(1500, 800);
    window.show();
    QApplication::processEvents();
    QTreeView* items = nullptr;
    for (auto* t : window.findChild<LibraryView*>()->findChildren<QTreeView*>())
        if (qobject_cast<ItemsModel*>(t->model()))
            items = t;
    REQUIRE(items);
    auto* header = items->header();
    header->showSection(ItemsModel::Date);  // with columns hidden on either side of it
    header->showSection(ItemsModel::Notes);
    QApplication::processEvents();
    auto widths = [&] {
        std::vector<int> w;
        for (int c = 0; c < header->count(); ++c)
            w.push_back(header->isSectionHidden(c) ? -1 : header->sectionSize(c));
        return w;
    };
    auto total = [&] {
        int t = 0;
        for (int w : widths())
            t += std::max(0, w);
        return t;
    };
    auto before = widths();
    REQUIRE(total() == items->viewport()->width());
    // the header clicked, as by the mouse: Date, Date again (descending), Creator, Title
    for (int c : {ItemsModel::Date, ItemsModel::Date, ItemsModel::Creator, ItemsModel::Title}) {
        QPoint at(header->sectionViewportPosition(c) + header->sectionSize(c) / 2, header->height() / 2);
        QTest::mouseClick(header->viewport(), Qt::LeftButton, {}, at);
        QApplication::processEvents();
        CHECK(header->sortIndicatorSection() == c);
        CHECK(widths() == before);
        CHECK(total() == items->viewport()->width());  // the last column ends where the list does
    }
}

TEST_CASE("library: columns fill the list, the title column gives way, the item pane can be hidden")
{
    app();
    Env env;
    for (int i = 0; i < 5; ++i)
        env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper " + std::to_string(i)}});
    LibraryView view;
    view.resize(1500, 800);
    view.show();
    QApplication::processEvents();
    auto* items = view.itemsView();
    auto* header = items->header();
    CHECK(items->horizontalScrollBarPolicy() == Qt::ScrollBarAlwaysOff);
    auto total = [&] {
        int sum = 0;
        for (int c = 0; c < header->count(); ++c)
            if (!header->isSectionHidden(c))
                sum += header->sectionSize(c);
        return sum;
    };
    auto otherWidths = [&] {
        std::vector<int> w;
        for (int c = 1; c < header->count(); ++c)
            w.push_back(header->isSectionHidden(c) ? 0 : header->sectionSize(c));
        return w;
    };
    // the last column ends where the list ends
    CHECK(total() == items->viewport()->width());

    QSplitter* splitter = nullptr;
    for (auto* sp : view.findChildren<QSplitter*>())
        if (sp->orientation() == Qt::Horizontal && sp->count() == 3)
            splitter = sp;
    REQUIRE(splitter);
    auto before = otherWidths();
    int title = header->sectionSize(ItemsModel::Title);
    // a wider item pane squeezes only the title column
    splitter->setSizes({240, 700, 560});
    QApplication::processEvents();
    CHECK(total() == items->viewport()->width());
    CHECK(otherWidths() == before);
    CHECK(header->sectionSize(ItemsModel::Title) < title);
    // the list's minimum is not the window's: squeezed by a narrow window, the title
    // column gives way further (dragging the pane's edge stops at 180, below)
    CHECK(view.minimumSizeHint().width() < 700);

    // dragging the item pane's edge far to the left stops at the list's minimum and
    // leaves the collections alone
    {
        int left = splitter->sizes()[0];
        auto* handle = splitter->handle(2);
        QPoint start(handle->width() / 2, handle->height() / 2);
        QTest::mousePress(handle, Qt::LeftButton, {}, start);
        QTest::mouseMove(handle, start - QPoint(300, 0));
        QTest::mouseMove(handle, start - QPoint(1200, 0));
        QTest::mouseRelease(handle, Qt::LeftButton, {}, start - QPoint(1200, 0));
        QApplication::processEvents();
        CHECK(splitter->sizes()[0] == left);
        CHECK(header->sectionSize(ItemsModel::Title) >= 180);
        CHECK(total() == items->viewport()->width());
        // and the collections can still be resized with their own edge
        CHECK(splitter->widget(0)->minimumWidth() < left);
        splitter->setSizes({240, 760, 500});
        QApplication::processEvents();
    }

    // dragging the title's edge trades width with the next column
    int creator = header->sectionSize(ItemsModel::Creator);
    header->resizeSection(ItemsModel::Title, header->sectionSize(ItemsModel::Title) + 40);
    QApplication::processEvents();
    CHECK(header->sectionSize(ItemsModel::Creator) == creator - 40);
    CHECK(total() == items->viewport()->width());

    // hidden item pane: the list reaches the right edge
    auto* toggle = view.findChild<QToolButton*>("itemPaneToggle");
    REQUIRE(toggle);
    CHECK(toggle->isChecked());
    toggle->click();
    QApplication::processEvents();
    CHECK(!view.isItemPaneVisible());
    CHECK(items->mapTo(&view, QPoint(items->width(), 0)).x() == view.width());
    CHECK(total() == items->viewport()->width());
    CHECK(env.config.get("/ui/itemPaneVisible").get<bool>() == false);
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        view.grab().save(dir + "/library-pane-hidden.png");
    toggle->click();
    QApplication::processEvents();
    CHECK(view.isItemPaneVisible());
    CHECK(total() == items->viewport()->width());
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        view.grab().save(dir + "/library-pane-shown.png");
}

TEST_CASE("item pane: the top shows where the item is filed, with links")
{
    app();
    Env env;
    auto& lib = env.library;
    auto robotics = jstr(lib.createCollection(env.lib, "Robotics"), "key");
    auto humanoid = jstr(lib.createCollection(env.lib, "Humanoid", robotics), "key");
    auto mimic = jstr(lib.createCollection(env.lib, "MimicKit", humanoid), "key");
    auto reading = jstr(lib.createCollection(env.lib, "Reading"), "key");
    auto paper = jstr(lib.createItem(env.lib, Json{{"itemType", "journalArticle"},
                                                   {"title", "Filed twice"},
                                                   {"collections", Json::array({mimic, reading})}}),
                      "key");
    auto note = jstr(lib.createNote(env.lib, "<p>About it</p>", paper), "key");
    auto loose = jstr(lib.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Unfiled"}}), "key");
    auto gone = jstr(lib.createItem(env.lib, Json{{"itemType", "book"}, {"title", "Gone"}}), "key");
    lib.trashItems(env.lib, {gone});

    LibraryView view;
    view.resize(1500, 800);
    view.show();
    QApplication::processEvents();
    auto location = [&]() -> LocationBox* {
        for (auto* l : view.findChildren<LocationBox*>())
            if (l->isVisible())
                return l;
        return nullptr;
    };
    auto pathsOf = [&](const QString& key) {
        view.selectItem(key, env.lib);
        QApplication::processEvents();
        auto* l = location();
        return l ? l->paths() : QStringList{};
    };
    QString sep = " › ";
    CHECK(pathsOf(qs(paper)) == QStringList{"My Library" + sep + "Reading",
                                            "My Library" + sep + "Robotics" + sep + "Humanoid" + sep + "MimicKit"});
    CHECK(pathsOf(qs(note)) == pathsOf(qs(paper)));  // a note is where its item is
    CHECK(pathsOf(qs(loose)) == QStringList{"My Library" + sep + "Unfiled Items"});
    CHECK(pathsOf(qs(gone)) == QStringList{"My Library" + sep + "Trash"});

    // renaming a collection shows at once
    auto h = *lib.collection(env.lib, humanoid);
    h["name"] = "Humanoids";
    lib.saveCollection(env.lib, h);
    auto paths = pathsOf(qs(paper));
    CHECK(paths.contains("My Library" + sep + "Robotics" + sep + "Humanoids" + sep + "MimicKit"));
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        location()->grab().save(dir + "/item-location.png");

    // a part of the path shows that collection, with the item selected in it
    QLabel* line = nullptr;
    for (auto* label : location()->findChildren<QLabel*>())
        if (label->text().contains("MimicKit"))
            line = label;
    REQUIRE(line);
    emit line->linkActivated("collection:" + qs(mimic));
    QApplication::processEvents();
    CHECK(view.scope().kind == ScopeKind::Collection);
    CHECK(view.scope().collectionKey == mimic);
    CHECK(view.selectedKeys() == QStringList{qs(paper)});
    // a parent collection, where the item is not listed itself, is simply shown
    line = nullptr;
    for (auto* label : location()->findChildren<QLabel*>())
        if (label->isVisible() && label->text().contains("MimicKit"))
            line = label;
    REQUIRE(line);
    emit line->linkActivated("collection:" + qs(humanoid));
    QApplication::processEvents();
    CHECK(view.scope().kind == ScopeKind::Collection);
    CHECK(view.scope().collectionKey == humanoid);
}

TEST_CASE("main window: a note filed under no item opens in a tab of its own, with nothing beside it")
{
    app();
    Env env;
    auto note = qs(jstr(env.library.createNote(env.lib, "<div data-schema-version=\"9\"><h1>My plan</h1><p>first</p></div>"), "key"));
    auto paper = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "A paper"}});
    auto child = qs(jstr(env.library.createNote(env.lib, "<p>About the paper</p>", jstr(paper, "key")), "key"));
    MainWindow window;
    window.resize(1400, 900);
    window.show();
    window.activateWindow();
    REQUIRE(QTest::qWaitForWindowActive(&window));
    QApplication::processEvents();
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    auto* library = window.findChild<LibraryView*>();
    auto* items = library->itemsView();
    auto* model = static_cast<ItemsModel*>(items->model());
    auto openRow = [&](const QString& key) {
        auto idx = model->indexOfKey(key);
        REQUIRE(idx.isValid());
        items->scrollTo(idx);
        items->setCurrentIndex(idx);
        QApplication::processEvents();
        auto at = items->visualRect(idx).center();
        QTest::mouseClick(items->viewport(), Qt::LeftButton, {}, at);  // a double-click: press, release,
        QTest::mouseDClick(items->viewport(), Qt::LeftButton, {}, at);  // press again
        QApplication::processEvents();
    };

    // double-clicked: a tab with the note's editor, and nothing else
    openRow(note);
    REQUIRE(tabs->count() == 2);
    auto* tab = qobject_cast<NoteTab*>(tabs->currentWidget());
    REQUIRE(tab);
    CHECK(tab->findChildren<NoteEditor*>().size() == 1);
    CHECK(!tab->findChild<AnnotationSidebar*>());
    CHECK(!tab->findChild<InfoEditor*>());
    CHECK(!tab->findChild<QTabWidget*>("readerContextTabs"));
    CHECK(tabs->tabText(1) == "My plan");
    CHECK(tabs->tabToolTip(1) == "My plan");
    CHECK(!tabs->tabIcon(1).isNull());
    auto* text = tab->findChild<NoteTextEdit*>();
    REQUIRE(text);
    CHECK(text->toPlainText().startsWith("My plan"));
    CHECK(text->hasFocus());
    // it needs no more room than the library (the window's minimum follows the tabs' contents)
    CHECK(tab->minimumSizeHint().width() <= library->minimumSizeHint().width());
    CHECK(tab->minimumSizeHint().height() <= library->minimumSizeHint().height());

    // again, or Enter on it: the same tab; a note under an item stays beside it
    tabs->setCurrentIndex(0);
    openRow(note);
    CHECK(tabs->count() == 2);
    CHECK(tabs->currentWidget() == tab);
    tabs->setCurrentIndex(0);
    items->setCurrentIndex(model->indexOfKey(note));
    QTest::keyClick(items, Qt::Key_Return);
    CHECK(tabs->count() == 2);
    CHECK(tabs->currentWidget() == tab);
    tabs->setCurrentIndex(0);
    items->expandAll();
    QApplication::processEvents();
    openRow(child);
    CHECK(tabs->count() == 2);
    CHECK(tabs->currentIndex() == 0);

    // typed in: saved, and the tab is named after the note as it is now
    tabs->setCurrentWidget(tab);
    text->setFocus();
    text->moveCursor(QTextCursor::Start);
    QTest::keyClicks(text, "New ");
    tab->editor()->flush();
    CHECK(jstr(*env.library.item(env.lib, ss(note)), "note").find("New My plan") != std::string::npos);
    REQUIRE(QTest::qWaitFor([&] { return tabs->tabText(1) == "New My plan"; }, 2000));

    // the window's Find finds in the note
    tab->setFocus();
    for (auto* a : window.findChildren<QAction*>())
        if (a->shortcut() == QKeySequence(QKeySequence::Find) && a->text() == "Find")
            a->trigger();
    auto* bar = tab->findChild<QWidget*>("noteFindBar");
    REQUIRE(bar);
    CHECK(bar->isVisible());
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Escape);

    // closed, and back where it was with Ctrl+Shift+T
    emit tabs->tabCloseRequested(1);
    QApplication::processEvents();
    REQUIRE(tabs->count() == 1);
    QTest::keyClick(&window, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
    QApplication::processEvents();
    REQUIRE(tabs->count() == 2);
    tab = qobject_cast<NoteTab*>(tabs->widget(1));
    REQUIRE(tab);
    CHECK(tab->noteKey() == note);

    // deleted for good: its tab closes
    env.library.eraseItems(env.lib, {ss(note)});
    CHECK(QTest::qWaitFor([&] { return tabs->count() == 1; }, 2000));
}

TEST_CASE("main window: a note's tab comes back after a restart, next to a PDF's")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "The paper"}});
    auto pdf = qs(jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key"));
    auto note = qs(jstr(env.library.createNote(env.lib, "<p>Reading list</p>"), "key"));
    {
        MainWindow window;
        window.resize(1400, 900);
        window.show();
        QApplication::processEvents();
        window.openAttachment(env.lib, pdf);
        window.openNote(env.lib, note);
        auto* tabs = window.findChild<QTabWidget*>("mainTabs");
        REQUIRE(tabs->count() == 3);
        window.close();
    }
    MainWindow window;
    window.resize(1400, 900);
    window.show();
    QApplication::processEvents();
    QApplication::processEvents();
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    REQUIRE(tabs->count() == 3);
    CHECK(tabs->currentIndex() == 2);  // the note was the tab shown
    auto* tab = qobject_cast<NoteTab*>(tabs->widget(2));
    REQUIRE(tab);
    CHECK(tab->noteKey() == note);
    CHECK(tabs->tabText(2) == "Reading list");
    CHECK(tab->editor()->key() == note);
    CHECK(tabs->tabText(1) == "The paper");
}

TEST_CASE("main window: Enter on several items opens them top to bottom")
{
    app();
    Env env;
    TempDir tmp;
    QStringList papers;
    for (auto title : {"C third", "A first", "B second"}) {  // listed sorted by title: A, B, C
        auto file = tmp.path / (std::string(title) + ".pdf");
        writeSamplePdf(file);
        auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", title}});
        env.library.importAttachment(env.lib, file, jstr(parent, "key"));
        papers << qs(jstr(parent, "key"));
    }
    MainWindow window;
    window.resize(1400, 900);
    window.show();
    QApplication::processEvents();
    auto* library = window.findChild<LibraryView*>();
    REQUIRE(library);
    auto* items = library->itemsView();
    // selected in the order C, A, B
    auto* model = items->selectionModel();
    for (int i = 0; i < papers.size(); ++i) {
        auto idx = static_cast<ItemsModel*>(items->model())->indexOfKey(papers[i]);
        REQUIRE(idx.isValid());
        model->select(idx, (i == 0 ? QItemSelectionModel::ClearAndSelect : QItemSelectionModel::Select) |
                               QItemSelectionModel::Rows);
    }
    REQUIRE(library->selectedKeys().size() == 3);
    QTest::keyClick(items, Qt::Key_Return);
    QApplication::processEvents();
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    REQUIRE(tabs->count() == 4);
    CHECK(tabs->tabText(1) == "A first");
    CHECK(tabs->tabText(2) == "B second");
    CHECK(tabs->tabText(3) == "C third");
    CHECK(tabs->currentIndex() == 1);  // the first is shown
}

namespace {

// A widget with a given preferred size, free to grow sideways (like a tab).
struct Box : QWidget {
    QSize hint;
    explicit Box(QSize h, QWidget* parent) : QWidget(parent), hint(h)
    {
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }
    QSize sizeHint() const override { return hint; }
};

} // namespace

TEST_CASE("flow layout: justified rows reach the edge; a short last row keeps its widths")
{
    app();
    auto layout = [](std::vector<int> widths) {
        auto* w = new QWidget;
        auto* flow = new FlowLayout(w, 0);
        flow->setJustified(true);
        std::vector<Box*> boxes;
        for (int width : widths) {
            boxes.push_back(new Box(QSize(width, 20), w));
            flow->addWidget(boxes.back());
        }
        flow->setGeometry(QRect(0, 0, 300, flow->heightForWidth(300)));
        return std::pair{std::unique_ptr<QWidget>(w), boxes};
    };
    {
        // 120 + 120 fill a row of 300 (the third does not fit): shared to 150 each; the
        // third alone is a 40 % last row and keeps its 120
        auto [w, b] = layout({120, 120, 120});
        CHECK(b[0]->geometry() == QRect(0, 0, 150, 20));
        CHECK(b[1]->geometry() == QRect(150, 0, 150, 20));
        CHECK(b[2]->geometry() == QRect(0, 20, 120, 20));
    }
    {
        // a last row 73 % full (120 + 100) is filled too, in proportion to the widths
        auto [w, b] = layout({120, 120, 120, 100});
        CHECK(b[2]->geometry().left() == 0);
        CHECK(b[3]->geometry().right() == 299);
        CHECK(b[2]->width() > b[3]->width());
    }
}

TEST_CASE("main window: the tab strip never shows a stray or misplaced tab")
{
    app();
    Env env;
    TempDir tmp;
    QStringList keys;
    for (int i = 0; i < 12; ++i) {
        auto file = tmp.path / ("paper" + std::to_string(i) + ".pdf");
        writeSamplePdf(file);
        auto parent = env.library.createItem(
            env.lib, Json{{"itemType", "journalArticle"}, {"title", "Quite a long paper title, number " + std::to_string(i)}});
        keys << qs(jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key"));
    }
    // what the next frame shows: one round of events after a change
    auto consistent = [](MainWindow& window) {
        auto* tabs = window.findChild<QTabWidget*>("mainTabs");
        QList<QWidget*> shown;
        for (auto* b : window.findChild<QWidget*>("tabStrip")->findChildren<QWidget*>("tabButton"))
            if (b->isVisible())
                shown << b;
        if (shown.size() != tabs->count())
            return false;  // a tab too many (one on its way out) or too few
        auto* area = shown.first()->parentWidget();
        for (int i = 0; i < shown.size(); ++i) {
            auto g = shown[i]->geometry();
            if (g.right() >= area->width() || g.bottom() >= area->height() || g.left() < 0)
                return false;  // outside the strip, or in a row it has no room for yet
            for (int j = i + 1; j < shown.size(); ++j)
                if (g.intersects(shown[j]->geometry()))
                    return false;
        }
        return true;
    };
    {
        MainWindow window;
        window.resize(1000, 700);
        window.show();
        QApplication::processEvents();
        for (auto& k : keys) {
            window.openAttachment(env.lib, k);
            QApplication::processEvents();
            CHECK(consistent(window));
        }
        window.findChild<QTabWidget*>("mainTabs")->setCurrentIndex(5);
        window.close();
    }
    // restarted: the restored tabs, then the selected one loading, then another
    MainWindow window;
    window.resize(1000, 700);
    window.show();
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    CHECK(QTest::qWaitFor([&] { return tabs->count() == 13; }));
    QApplication::processEvents();
    CHECK(consistent(window));
    // Ctrl+Tab: the next one at once; one after the other, only the one where it ends, and one opened meanwhile
    auto loaded = [&] {
        QList<int> which;
        for (int i = 1; i < tabs->count(); ++i)
            if (qobject_cast<ReaderTab*>(tabs->widget(i)))
                which << i;
        return which;
    };
    QAction* next = nullptr;
    for (auto* a : window.findChildren<QAction*>())
        if (a->text() == "Next Tab")
            next = a;
    REQUIRE(next);
    REQUIRE(tabs->currentIndex() == 5);
    CHECK(loaded() == QList<int>{5});
    next->trigger();
    CHECK(loaded() == QList<int>{5, 6});
    for (int i = 0; i < 3; ++i) {
        next->trigger();
        QApplication::processEvents();
        CHECK(consistent(window));
    }
    CHECK(tabs->currentIndex() == 9);
    CHECK(loaded() == QList<int>{5, 6});
    CHECK(QTest::qWaitFor([&] { return loaded().size() > 2; }));
    CHECK(loaded() == QList<int>{5, 6, 9});
    CHECK(tabs->currentWidget()->findChild<PdfView*>()->hasFocus());
    next->trigger();
    next->trigger();
    window.openAttachment(env.lib, keys[tabs->currentIndex() - 1]);
    CHECK(loaded().contains(tabs->currentIndex()));
    for (int i : {8, 2, 11}) {
        tabs->setCurrentIndex(i);  // a pending tab becomes a reader
        QApplication::processEvents();
        CHECK(consistent(window));
    }
    for (int i = 0; i < 4; ++i) {
        emit tabs->tabCloseRequested(tabs->count() - 2);
        QApplication::processEvents();
        CHECK(consistent(window));
    }
}

// The README's screenshot, of a library of well-known papers (nobody's own), one of the
// background pictures behind it, picked at random. Run again
// after changing the look (one command):
//   OURNOTES_SCREENSHOT=docs/images/screenshot.png QT_SCALE_FACTOR=1.25
//   ./build/tests/gui/test_gui -tc="docs: *"
TEST_CASE("docs: the README's screenshot" * doctest::skip(!std::getenv("OURNOTES_SCREENSHOT")))
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    applyAppearance(Appearance::Light);
    QApplication::setFont(QFont("Noto Sans", 10));
    // one of the pictures behind the item list, any (the tests have none built in)
    std::vector<fs::path> pictures;
    auto source = (fs::path(OURNOTES_TEST_DATA_DIR) / ".." / ".." / "..").lexically_normal();
    for (auto& e : fs::directory_iterator(source / "resources" / "bands"))
        if (e.path().extension() == ".jpg" || e.path().extension() == ".png")
            pictures.push_back(e.path());
    REQUIRE(!pictures.empty());
    auto behind = env.library.dataDir() / "backgrounds" / "bands";
    fs::create_directories(behind);
    auto picture = pictures[QRandomGenerator::global()->bounded(int(pictures.size()))];
    fs::copy_file(picture, behind / picture.filename());
    env.config.set("/ui/bandBackground", true);
    env.config.set("/connector/enabled", false);  // no word in the status bar of a running OurNotes's port
    env.config.set("/ui/itemPaneTab", "notes");
    auto& lib = env.library;
    auto collection = [&](const std::string& name, const std::string& parent = {}) {
        return jstr(lib.createCollection(env.lib, name, parent), "key");
    };
    auto ml = collection("Machine Learning");
    auto transformers = collection("Transformers", ml);
    auto generative = collection("Generative Models", ml);
    auto rl = collection("Reinforcement Learning");
    auto vision = collection("Computer Vision");
    auto group = collection("Reading Group");
    // type, title, authors, date, venue, added; filed in `in`, with a PDF or not
    auto paper = [&](const std::string& type, const std::string& title, std::vector<std::string> authors,
                     const std::string& date, const std::string& venue, const std::string& added,
                     std::vector<std::string> in, bool pdf, Json more = Json::object()) {
        Json creators = Json::array();
        for (auto& a : authors) {
            auto space = a.rfind(' ');
            creators.push_back(Json{{"creatorType", "author"}, {"firstName", a.substr(0, space)}, {"lastName", a.substr(space + 1)}});
        }
        Json data{{"itemType", type}, {"title", title}, {"creators", creators}, {"date", date}, {"dateAdded", added}};
        data[type == "conferencePaper" ? "proceedingsTitle"
             : type == "preprint"      ? "repository"
             : type == "book"          ? "publisher"
                                       : "publicationTitle"] = venue;
        for (auto& [k, v] : more.items())
            data[k] = v;
        auto key = jstr(lib.createItem(env.lib, data), "key");
        for (auto& c : in)
            lib.addToCollection(env.lib, c, {key});
        if (pdf)
            lib.importAttachment(env.lib, file, key);
        return key;
    };
    auto attention = paper(
        "conferencePaper", "Attention Is All You Need",
        {"Ashish Vaswani", "Noam Shazeer", "Niki Parmar", "Jakob Uszkoreit", "Llion Jones", "Aidan N. Gomez",
         "Łukasz Kaiser", "Illia Polosukhin"},
        "2017", "Advances in Neural Information Processing Systems", "2026-09-14T09:12:00Z", {transformers, group}, true,
        Json{{"conferenceName", "NeurIPS 2017"},
             {"volume", "30"},
             {"pages", "5998–6008"},
             {"url", "https://arxiv.org/abs/1706.03762"},
             {"abstractNote", "A sequence transduction model built on attention alone, with no recurrence and no "
                              "convolutions: faster to train, and better at translation."}});
    paper("conferencePaper", "Deep Residual Learning for Image Recognition",
          {"Kaiming He", "Xiangyu Zhang", "Shaoqing Ren", "Jian Sun"}, "2016",
          "IEEE Conference on Computer Vision and Pattern Recognition", "2026-08-02T16:40:00Z", {vision}, true);
    paper("preprint", "Auto-Encoding Variational Bayes", {"Diederik P. Kingma", "Max Welling"}, "2013-12-20", "arXiv",
          "2026-07-21T10:05:00Z", {generative}, true);
    auto ddpm = paper("conferencePaper", "Denoising Diffusion Probabilistic Models",
                      {"Jonathan Ho", "Ajay Jain", "Pieter Abbeel"}, "2020",
                      "Advances in Neural Information Processing Systems", "2026-09-30T20:18:00Z", {generative, group}, true);
    paper("conferencePaper", "BERT: Pre-training of Deep Bidirectional Transformers for Language Understanding",
          {"Jacob Devlin", "Ming-Wei Chang", "Kenton Lee", "Kristina Toutanova"}, "2019", "Proceedings of NAACL-HLT",
          "2026-09-15T11:30:00Z", {transformers}, true);
    paper("conferencePaper", "Adam: A Method for Stochastic Optimization", {"Diederik P. Kingma", "Jimmy Ba"}, "2015",
          "International Conference on Learning Representations", "2026-06-11T08:47:00Z", {ml}, true);
    paper("conferencePaper", "Generative Adversarial Nets",
          {"Ian Goodfellow", "Jean Pouget-Abadie", "Mehdi Mirza", "Bing Xu", "David Warde-Farley", "Sherjil Ozair",
           "Aaron Courville", "Yoshua Bengio"},
          "2014", "Advances in Neural Information Processing Systems", "2026-07-21T10:12:00Z", {generative}, true);
    paper("conferencePaper", "ImageNet Classification with Deep Convolutional Neural Networks",
          {"Alex Krizhevsky", "Ilya Sutskever", "Geoffrey E. Hinton"}, "2012",
          "Advances in Neural Information Processing Systems", "2026-08-02T16:31:00Z", {vision}, true);
    paper("preprint", "Playing Atari with Deep Reinforcement Learning",
          {"Volodymyr Mnih", "Koray Kavukcuoglu", "David Silver", "Alex Graves", "Ioannis Antonoglou", "Daan Wierstra",
           "Martin Riedmiller"},
          "2013-12-19", "arXiv", "2026-05-03T14:22:00Z", {rl}, true);
    auto ppo = paper("preprint", "Proximal Policy Optimization Algorithms",
                     {"John Schulman", "Filip Wolski", "Prafulla Dhariwal", "Alec Radford", "Oleg Klimov"}, "2017-07-20",
                     "arXiv", "2026-05-03T14:30:00Z", {rl}, true);
    paper("conferencePaper", "Learning Transferable Visual Models From Natural Language Supervision",
          {"Alec Radford", "Jong Wook Kim", "Chris Hallacy", "Aditya Ramesh", "Gabriel Goh", "Sandhini Agarwal"}, "2021",
          "International Conference on Machine Learning", "2026-10-06T19:02:00Z", {vision, transformers}, true);
    paper("conferencePaper", "An Image is Worth 16x16 Words: Transformers for Image Recognition at Scale",
          {"Alexey Dosovitskiy", "Lucas Beyer", "Alexander Kolesnikov", "Dirk Weissenborn"}, "2021",
          "International Conference on Learning Representations", "2026-10-06T19:10:00Z", {vision, transformers}, true);
    paper("journalArticle", "Dropout: A Simple Way to Prevent Neural Networks from Overfitting",
          {"Nitish Srivastava", "Geoffrey Hinton", "Alex Krizhevsky", "Ilya Sutskever", "Ruslan Salakhutdinov"}, "2014",
          "Journal of Machine Learning Research", "2026-06-11T08:55:00Z", {ml}, false);
    paper("conferencePaper", "Batch Normalization: Accelerating Deep Network Training by Reducing Internal Covariate Shift",
          {"Sergey Ioffe", "Christian Szegedy"}, "2015", "International Conference on Machine Learning",
          "2026-06-11T09:01:00Z", {ml}, true);
    paper("conferencePaper", "Neural Machine Translation by Jointly Learning to Align and Translate",
          {"Dzmitry Bahdanau", "Kyunghyun Cho", "Yoshua Bengio"}, "2015",
          "International Conference on Learning Representations", "2026-09-14T09:20:00Z", {transformers, group}, true);
    paper("journalArticle", "Mastering the game of Go with deep neural networks and tree search",
          {"David Silver", "Aja Huang", "Chris J. Maddison", "Arthur Guez"}, "2016", "Nature", "2026-05-04T21:45:00Z", {rl},
          true);
    paper("conferencePaper", "U-Net: Convolutional Networks for Biomedical Image Segmentation",
          {"Olaf Ronneberger", "Philipp Fischer", "Thomas Brox"}, "2015", "Medical Image Computing and Computer-Assisted Intervention",
          "2026-08-02T16:52:00Z", {vision}, true);
    auto gpt3 = paper("conferencePaper", "Language Models are Few-Shot Learners",
                      {"Tom B. Brown", "Benjamin Mann", "Nick Ryder", "Melanie Subbiah"}, "2020",
                      "Advances in Neural Information Processing Systems", "2026-09-16T13:37:00Z", {transformers}, true);
    paper("journalArticle", "Long Short-Term Memory", {"Sepp Hochreiter", "Jürgen Schmidhuber"}, "1997",
          "Neural Computation", "2026-06-12T10:15:00Z", {ml}, true);
    paper("journalArticle", "A Mathematical Theory of Communication", {"Claude E. Shannon"}, "1948",
          "Bell System Technical Journal", "2026-04-27T18:03:00Z", {group}, true);
    paper("book", "Deep Learning", {"Ian Goodfellow", "Yoshua Bengio", "Aaron Courville"}, "2016", "MIT Press",
          "2026-04-20T12:00:00Z", {ml}, false);
    paper("journalArticle", "Human-level control through deep reinforcement learning",
          {"Volodymyr Mnih", "Koray Kavukcuoglu", "David Silver"}, "2015", "Nature", "2026-05-04T21:50:00Z", {rl}, true);
    lib.createNote(env.lib, "<p>Compare with additive attention (Bahdanau et al.)</p>", attention);
    lib.createNote(env.lib, "<p>Noise schedule: linear, 1000 steps</p>", ddpm);
    lib.createNote(env.lib, "<p>Clipped objective, ε = 0.2</p>", ppo);
    lib.createNote(env.lib, "<p>In-context learning, no gradient updates</p>", gpt3);
    QTest::qWait(1100);  // (the note shown is the last one written, by the second)
    lib.createNote(env.lib,
                   "<h2>Scaled dot-product attention</h2>"
                   "<pre class=\"math\">$$\\mathrm{Attention}(Q,K,V)=\\mathrm{softmax}\\left(\\frac{QK^\\top}{\\sqrt{d_k}}\\right)V$$</pre>"
                   "<p>Scaling by <span class=\"math\">$1/\\sqrt{d_k}$</span> keeps the softmax out of its flat "
                   "regions for large <span class=\"math\">$d_k$</span>.</p>"
                   "<ul><li>8 heads, <span class=\"math\">$d_k=d_v=64$</span></li><li>Positional encodings: sines and "
                   "cosines</li></ul>",
                   attention);
    for (auto& [tag, keys] : std::vector<std::pair<std::string, std::vector<std::string>>>{
             {"transformer", {attention, gpt3}}, {"attention", {attention}}, {"nlp", {attention, gpt3}},
             {"diffusion", {ddpm}}, {"to read", {gpt3, ppo}}, {"classic", {attention}}})
        lib.addTag(env.lib, keys, tag);

    MainWindow window;
    window.resize(1600, 940);
    window.show();
    for (auto& key : {attention, ddpm})
        for (auto& a : lib.children(env.lib, key))
            if (jstr(a, "itemType") == "attachment")
                window.openAttachment(env.lib, qs(jstr(a, "key")));
    window.findChild<QTabWidget*>("mainTabs")->setCurrentIndex(0);
    auto* view = window.findChild<LibraryView*>();
    auto* tree = view->findChild<CollectionTree*>();
    tree->selectScope({env.lib, ScopeKind::Library, {}});
    tree->expandAll();
    view->selectItem(qs(attention), env.lib);
    for (int i = 0; i < 10; ++i) {
        QApplication::processEvents();
        QTest::qWait(50);
    }
    window.grab().save(QString::fromLocal8Bit(std::getenv("OURNOTES_SCREENSHOT")));
}

// --- reading time ------------------------------------------------------------------------------

namespace {

// A ReadingTimer on the test's clock, reading what `shown` says is in front.
struct ReadingClock {
    int64_t now = QDateTime(QDate(2026, 11, 7), QTime(9, 0)).toMSecsSinceEpoch();
    std::optional<ReadingTimer::Target> shown;
    void attach(ReadingTimer& timer)
    {
        timer.clock = [this] { return now; };
        timer.target = [this] { return shown; };
    }
    // Time going by, the timer checking as it does
    void pass(ReadingTimer& timer, int seconds)
    {
        for (int64_t left = seconds * 1000LL; left > 0; left -= ReadingTimer::kCheckEveryMs) {
            now += std::min<int64_t>(left, ReadingTimer::kCheckEveryMs);
            timer.check();
        }
    }
};

std::vector<ReadingSession> writtenSessions(Env& env)
{
    return readingSessions(env.library, env.lib, "19700101", "99991231");
}

} // namespace

TEST_CASE("reading time: three minutes without input count, no more; leaving the PDF ends it there")
{
    app();
    Env env;
    ReadingTimer timer;
    ReadingClock c;
    c.attach(timer);
    auto t0 = c.now / 1000;
    timer.activity();  // the app not in front, or no PDF shown: nothing
    CHECK_FALSE(timer.reading());
    c.shown = ReadingTimer::Target{env.lib, "ATTACH01", "A Paper"};
    timer.activity();
    CHECK(timer.reading());
    c.pass(timer, 90);
    timer.activity();
    c.pass(timer, 100);
    timer.activity();
    c.pass(timer, 179);  // looked at without a touch: read all the while
    CHECK(timer.reading());
    REQUIRE(timer.session());
    CHECK(timer.session()->seconds() == 369);
    c.pass(timer, 600);  // and gone away: up to three minutes after the last input
    CHECK_FALSE(timer.reading());
    auto s = writtenSessions(env);
    REQUIRE(s.size() == 1);
    CHECK(s[0].start == t0);
    CHECK(s[0].end == t0 + 370);
    CHECK(s[0].library == env.library.library(env.lib)->uid);
    CHECK(s[0].attachment == "ATTACH01");
    CHECK(s[0].title == "A Paper");
    CHECK_FALSE(s[0].device.empty());

    // input again: another session; another PDF shown ends it then and there and starts that
    // one's; another program in front ends that
    auto t1 = c.now / 1000;
    timer.activity();
    c.now += 30'000;
    timer.activity();
    c.now += 50'000;
    c.shown->attachmentKey = "ATTACH02";
    timer.activity();
    c.now += 20'000;
    c.shown.reset();
    timer.activity();
    CHECK_FALSE(timer.reading());
    s = writtenSessions(env);
    REQUIRE(s.size() == 3);
    CHECK(s[1].start == t1);
    CHECK(s[1].end == t1 + 80);
    CHECK(s[2].attachment == "ATTACH02");
    CHECK(s[2].seconds() == 20);
    CHECK(timer.secondsOn(QDate(2026, 11, 7)) == 370 + 80 + 20);
}

TEST_CASE("reading time: pages turned every few minutes, nothing touched between; read aloud; the computer asleep")
{
    app();
    Env env;
    ReadingTimer timer;
    ReadingClock c;
    c.attach(timer);
    const auto day = QDate(2026, 11, 7);
    c.shown = ReadingTimer::Target{env.lib, "ATTACH01", "A Paper"};
    // two and a half minutes a page: all of it
    for (int i = 0; i < 4; ++i) {
        timer.activity();
        c.pass(timer, 150);
    }
    CHECK(timer.secondsOn(day) == 600);
    // five a page: three of each
    for (int i = 0; i < 2; ++i) {
        timer.activity();
        c.pass(timer, 300);
    }
    CHECK_FALSE(timer.reading());
    CHECK(timer.secondsOn(day) == 600 + 360);

    // read aloud: throughout, and then as without
    bool aloud = true;
    timer.listening = [&] { return aloud; };
    timer.activity();
    c.pass(timer, 1200);
    CHECK(timer.reading());
    CHECK(timer.secondsOn(day) == 960 + 1200);
    aloud = false;
    c.pass(timer, 600);
    CHECK_FALSE(timer.reading());
    CHECK(timer.secondsOn(day) == 2160 + 180);
    // read aloud behind another window: not
    aloud = true;
    timer.activity();
    c.pass(timer, 100);
    c.shown.reset();
    timer.activity();
    CHECK_FALSE(timer.reading());
    c.pass(timer, 300);
    CHECK_FALSE(timer.reading());
    CHECK(timer.secondsOn(day) == 2340 + 100);

    // the computer slept: up to then
    c.shown = ReadingTimer::Target{env.lib, "ATTACH01", "A Paper"};
    for (bool on : {false, true}) {
        aloud = on;
        const auto before = timer.secondsOn(day);
        timer.activity();
        c.pass(timer, 40);
        c.now += 100'000;
        timer.check();
        CHECK(timer.secondsOn(day) == before + 40);
        timer.stop();
    }
}

TEST_CASE("reading time: a glance is not kept, a long session is written as it goes, the clock set back ends it")
{
    app();
    Env env;
    ReadingTimer timer;
    ReadingClock c;
    c.attach(timer);
    c.shown = ReadingTimer::Target{env.lib, "ATTACH01", "A Paper"};
    timer.activity();
    c.now += 3'000;  // a tab passed through
    c.shown.reset();
    timer.activity();
    CHECK(writtenSessions(env).empty());

    c.shown = ReadingTimer::Target{env.lib, "ATTACH01", "A Paper"};
    c.now += 60'000;
    auto t1 = c.now / 1000;
    timer.activity();
    for (int i = 0; i < 6; ++i) {
        c.pass(timer, 60);
        timer.activity();
    }
    auto s = writtenSessions(env);  // written at five minutes, while it goes on
    REQUIRE(s.size() == 1);
    CHECK(s[0].end == t1 + 300);
    CHECK(timer.reading());
    CHECK(timer.secondsOn(QDate(2026, 11, 7)) == 360);  // (with the session going on)
    c.now += 1000;
    c.now -= 3'600'000;  // the clock set back an hour: ended at the last input, written once
    timer.activity();
    s = writtenSessions(env);
    REQUIRE(s.size() == 1);
    CHECK(s[0].start == t1);
    CHECK(s[0].end == t1 + 360);
    CHECK(timer.reading());  // (and a session from then)

    // the app quits: the session going on ends then, and is written
    c.now += 40'000;
    timer.stop();
    CHECK_FALSE(timer.reading());
    CHECK(writtenSessions(env).size() == 2);
}

TEST_CASE("reading time: the pause set, and nothing counted while it is turned off")
{
    app();
    Env env;
    env.config.set("/reading/idleMinutes", 1);
    ReadingTimer timer;
    ReadingClock c;
    c.attach(timer);
    c.shown = ReadingTimer::Target{env.lib, "ATTACH01", "A Paper"};
    timer.activity();
    c.pass(timer, 30);
    timer.activity();
    c.pass(timer, 70);
    CHECK_FALSE(timer.reading());
    auto s = writtenSessions(env);
    REQUIRE(s.size() == 1);
    CHECK(s[0].seconds() == 90);

    env.config.set("/reading/enabled", false);
    c.now += 1000;
    timer.activity();
    CHECK_FALSE(timer.reading());
}

TEST_CASE("reading time: the user's input counts, typing through an input method too, the app's own events not")
{
    app();
    Env env;
    ReadingTimer timer;
    ReadingClock c;
    c.attach(timer);
    c.shown = ReadingTimer::Target{env.lib, "ATTACH01", "A Paper"};
    QWidget w;
    w.show();
    QMouseEvent move(QEvent::MouseMove, QPointF(5, 5), QPointF(5, 5), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&w, &move);  // sent by the app, not spontaneous
    CHECK_FALSE(timer.reading());
    QTest::keyClick(&w, Qt::Key_A);  // as from the keyboard
    CHECK(timer.reading());
    timer.stop();
    c.now += 60'000;
    QInputMethodEvent typed;
    typed.setCommitString(QString::fromUtf8("字"));
    QCoreApplication::sendEvent(&w, &typed);
    CHECK(timer.reading());
}

TEST_CASE("reading time: a note's tab counts, and one written in beside the library; one passed by in the list does not")
{
    app();
    Env env;
    auto parent = jstr(env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}}), "key");
    auto child = jstr(env.library.createNote(env.lib, "<p>On the paper</p>", parent), "key");
    auto alone = jstr(env.library.createNote(env.lib, "<p>Plan</p>"), "key");
    MainWindow window;
    window.resize(1400, 800);
    window.show();
    window.activateWindow();
    REQUIRE(QTest::qWaitFor([&] { return QApplication::activeWindow() == &window && qApp->applicationState() == Qt::ApplicationActive; }));
    auto* timer = window.findChild<ReadingTimer*>();
    REQUIRE(timer);
    int64_t now = QDateTime::currentMSecsSinceEpoch();
    timer->clock = [&] { return now; };
    timer->activity();
    CHECK_FALSE(timer->reading());  // (the library)

    window.openNote(env.lib, qs(alone));
    timer->activity();
    REQUIRE(timer->reading());
    {  // another window in front: ended at once, and begun again back in this one, without an input
        QWidget other;
        other.show();
        other.activateWindow();
        REQUIRE(QTest::qWaitFor([&] { return QApplication::activeWindow() == &other; }));
        CHECK_FALSE(timer->reading());
        window.activateWindow();
        REQUIRE(QTest::qWaitFor([&] { return QApplication::activeWindow() == &window; }));
        CHECK(timer->reading());
    }
    timer->activity();
    CHECK(timer->session()->note);
    CHECK(timer->session()->attachment == alone);
    CHECK(timer->session()->item == alone);
    CHECK(timer->session()->title == "Plan");
    now += 30'000;
    timer->activity();

    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    tabs->setCurrentIndex(0);
    window.selectItem(qs(child));
    QApplication::processEvents();
    now += 2'000;
    timer->activity();
    CHECK_FALSE(timer->reading());  // (seen beside the list, not read)
    NoteEditor* beside = nullptr;
    for (auto* e : window.findChildren<NoteEditor*>())
        if (e->key() == qs(child) && e->isVisible())
            beside = e;
    REQUIRE(beside);
    beside->focusEditor();
    timer->activity();
    REQUIRE(timer->reading());
    CHECK(timer->session()->attachment == child);
    CHECK(timer->session()->item == parent);  // (the paper's time)
    CHECK(timer->session()->title == "On the paper");
    now += 20'000;
    timer->activity();
    timer->stop();
    auto s = writtenSessions(env);
    REQUIRE(s.size() == 2);
    CHECK(s[0].seconds() >= 30);  // (up to the tab left, or the look after it)
    CHECK(s[0].seconds() <= 32);
    CHECK(s[1].note);
    CHECK(s[1].seconds() == 20);
}

TEST_CASE("reading time: today's at the right of the status bar; the window has the days, a day's sessions, the "
          "papers read most")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Real Title"}});
    auto key = jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key");
    auto uid = env.library.library(env.lib)->uid;
    auto today = QDate::currentDate();
    auto at = [](QDate d, int h, int m) { return QDateTime(d, QTime(h, m)).toSecsSinceEpoch(); };
    auto session = [&](QDate d, int h, int m, int minutes, const std::string& attachment, const std::string& title) {
        ReadingSession s;
        s.start = at(d, h, m);
        s.end = s.start + minutes * 60;
        s.library = uid;
        s.attachment = attachment;
        s.item = attachment == key ? jstr(parent, "key") : attachment;
        s.title = title;
        return s;
    };
    recordReadingSession(env.library, env.lib, readingDay(today), "DEVICE01", "desk",
                         session(today, 9, 0, 30, key, "Old Title"));
    recordReadingSession(env.library, env.lib, readingDay(today), "DEVICE02", "laptop",
                         session(today, 14, 0, 45, "GONE0001", "Gone Paper"));
    recordReadingSession(env.library, env.lib, readingDay(today.addDays(-1)), "DEVICE01", "desk",
                         session(today.addDays(-1), 20, 0, 60, key, "Old Title"));
    // the paper's note, looked away from for a moment; a note under no item, on the phone
    auto child = jstr(env.library.createNote(env.lib, "<p>On the paper</p>", jstr(parent, "key")), "key");
    auto alone = jstr(env.library.createNote(env.lib, "<p>Plan of the week</p><p>more</p>"), "key");
    for (int m : {40, 48}) {
        auto s = session(today, 9, m, 5, child, "On the paper");
        s.item = jstr(parent, "key");
        s.note = true;
        recordReadingSession(env.library, env.lib, readingDay(today), "DEVICE01", "desk", s);
    }
    auto plan = session(today, 9, 55, 15, alone, "Plan");
    plan.note = true;
    recordReadingSession(env.library, env.lib, readingDay(today), "DEVICE03", "phone", plan);

    MainWindow window;
    window.resize(1400, 800);
    window.show();
    QApplication::processEvents();
    auto* button = window.statusBar()->findChild<QToolButton*>("readingTime");
    REQUIRE(button);
    CHECK(button->isVisible());
    CHECK(button->text() == "Read today: 1 h 40 min");
    CHECK(button->mapTo(&window, QPoint(0, 0)).x() > window.width() * 3 / 4);  // at the right
    button->click();
    auto* reading = window.findChild<ReadingWindow*>("readingWindow");
    REQUIRE(reading);
    CHECK(reading->isVisible());
    CHECK(reading->findChild<QLabel*>("readingToday")->text() == "1 h 40 min");
    CHECK(reading->findChild<QLabel*>("readingWeek")->text() == "2 h 40 min");
    // first, what the day's time went to: the most first, a paper's notes with it
    auto* readingTabs = reading->findChild<QTabWidget*>("readingTabs");
    REQUIRE(readingTabs->count() == 3);
    CHECK(readingTabs->currentIndex() == 0);
    CHECK(readingTabs->tabText(0) == "Papers and Notes");
    CHECK(readingTabs->tabText(1) == "Sessions");
    auto* items = reading->findChild<QListWidget*>("readingItems");
    REQUIRE(items->count() == 3);
    CHECK(items->item(0)->text() == "Gone Paper");  // (no longer in the library: as it was)
    CHECK(items->item(1)->text() == "Real Title");  // as it is called now
    CHECK(items->item(2)->text() == "Plan of the week");
    CHECK(items->item(0)->data(Qt::AccessibleTextRole).toString() == "Gone Paper, 45 min, 45%");
    CHECK(items->item(1)->data(Qt::AccessibleTextRole).toString() == "Real Title, 40 min, 40%");
    CHECK(items->item(2)->data(Qt::AccessibleTextRole).toString() == "Plan of the week, 15 min, 15%");
    CHECK(reading->findChild<QLabel*>("readingDayTime")->text() == "1 h 40 min");
    auto* list = reading->findChild<QTreeWidget*>("readingSessions");
    REQUIRE(list->topLevelItemCount() == 4);
    CHECK(list->topLevelItem(0)->text(1) == "30 min");
    CHECK(list->topLevelItem(0)->text(2) == "Real Title");
    CHECK(list->topLevelItem(1)->text(1) == "10 min");  // (two, with a look away between them)
    CHECK(list->topLevelItem(1)->text(2) == "On the paper");
    CHECK(list->topLevelItem(2)->text(2) == "Plan of the week");
    CHECK(list->topLevelItem(2)->text(3) == "phone");
    CHECK(list->topLevelItem(3)->text(2) == "Gone Paper");
    CHECK(list->topLevelItem(3)->text(3) == "laptop");
    CHECK_FALSE(list->isColumnHidden(3));  // (read on several devices)
    auto* papers = reading->findChild<QTreeWidget*>("readingPapers");
    REQUIRE(papers->topLevelItemCount() == 3);
    CHECK(papers->topLevelItem(0)->text(0) == "Real Title");
    CHECK(papers->topLevelItem(0)->text(1) == "1 h 40 min");
    CHECK(papers->topLevelItem(0)->text(2) == "4");
    CHECK(papers->topLevelItem(1)->text(1) == "45 min");
    QTest::qWait(50);
    if (auto dir = qEnvironmentVariable("OURNOTES_SHOTS"); !dir.isEmpty())
        reading->grab().save(dir + "/reading.png");

    // a day picked on the bars; the day before's sessions
    auto* days = reading->findChild<QWidget*>("readingDays");
    QTest::mouseClick(days, Qt::LeftButton, {}, QPoint(days->width() - 3 * days->width() / ReadingWindow::kDays / 2,
                                                       days->height() / 2));
    CHECK(reading->selectedDay() == today.addDays(-1));
    REQUIRE(list->topLevelItemCount() == 1);
    CHECK(reading->findChild<QLabel*>("readingDayTime")->text() == "1 h 0 min");
    REQUIRE(items->count() == 1);
    CHECK(items->item(0)->text() == "Real Title");
    CHECK(list->isColumnHidden(3));
    // a session opens its PDF, and so does the paper; a note its tab
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    emit list->itemActivated(list->topLevelItem(0), 0);
    auto* reader = qobject_cast<ReaderTab*>(tabs->currentWidget());
    REQUIRE(reader);
    CHECK(reader->attachmentKey() == qs(key));
    tabs->setCurrentIndex(0);
    emit items->itemActivated(items->item(0));
    CHECK(tabs->currentWidget() == reader);
    reading->selectDay(today);
    emit items->itemActivated(items->item(2));
    auto* note = qobject_cast<NoteTab*>(tabs->currentWidget());
    REQUIRE(note);
    CHECK(note->noteKey() == qs(alone));

    // not shown in the status bar, when so set
    PreferencesDialog prefs(window.findChild<SyncController*>());
    auto* shown = prefs.findChild<QCheckBox*>("readingInStatusBar");
    REQUIRE(shown);
    shown->setChecked(false);
    CHECK_FALSE(button->isVisible());
    CHECK(env.config.get("/reading/showInStatusBar") == false);
    CHECK(prefs.findChild<QSpinBox*>("readingIdleMinutes")->value() == 3);
    CHECK(ReadingTimer::idleSeconds() == 180);
    prefs.findChild<QSpinBox*>("readingIdleMinutes")->setValue(5);
    CHECK(ReadingTimer::idleSeconds() == 300);
    CHECK(env.library.setting(env.lib, "readingIdleMinutes") == Json(5));  // (synced: on every device)
    shown->setChecked(true);
    CHECK(button->isVisible());
    prefs.findChild<QCheckBox*>("readingEnabled")->setChecked(false);
    CHECK_FALSE(button->isVisible());
    CHECK_FALSE(shown->isEnabled());
}

namespace {

// Google Translate in the tests: what it was asked, and an answer made up.
struct FakeTranslator {
    std::mutex mutex;
    std::vector<std::pair<std::string, std::string>> asked;  // the text, the language
    std::string detected = "en";
    std::string error;
    TranslationPopup::Translator saved = TranslationPopup::translator();

    FakeTranslator()
    {
        TranslationPopup::translator() = [this](const std::string& text, const std::string& target) {
            std::lock_guard lock(mutex);
            asked.emplace_back(text, target);
            if (!error.empty())
                throw std::runtime_error(error);
            formats::Translation t;
            t.text = "[" + target + "] " + text;
            t.source = detected;
            t.target = target;
            t.phonetic = "wɜːld";
            t.dictionary.push_back({"名词", {"世界", "天下"}});
            return t;
        };
    }
    ~FakeTranslator() { TranslationPopup::translator() = saved; }
    size_t count()
    {
        std::lock_guard lock(mutex);
        return asked.size();
    }
    std::pair<std::string, std::string> last()
    {
        std::lock_guard lock(mutex);
        return asked.empty() ? std::pair<std::string, std::string>{} : asked.back();
    }
};

} // namespace

TEST_CASE("translation: the lines of a PDF's text joined into one, a word broken at a line's end mended")
{
    CHECK(TranslationPopup::cleanText("deep neural net-\nworks are\n  used") == "deep neural networks are used");
    CHECK(TranslationPopup::cleanText("Self-\nAttention layers") == "Self-Attention layers");
    CHECK(TranslationPopup::cleanText(QString::fromUtf8("深度\n学习")) == QString::fromUtf8("深度学习"));
    CHECK(TranslationPopup::cleanText(" a\tb \r\n c ") == "a b c");
    bool cut = true;
    CHECK(TranslationPopup::cleanText("short", &cut) == "short");
    CHECK_FALSE(cut);
    auto cleaned = TranslationPopup::cleanText(QString("word ").repeated(2000), &cut);
    CHECK(cut);
    CHECK(cleaned.size() <= TranslationPopup::kMaxCharacters);
    CHECK(cleaned.endsWith("word"));  // (not in a word)
}

TEST_CASE("pdf view: T translates the text selected, shown under it and going with it, until Esc or a click")
{
    app();
    Env env;
    env.config.set("/translate/target", "zh-CN");
    FakeTranslator google;
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    PdfView view;
    view.resize(800, 600);
    view.open(file);
    view.show();
    QApplication::processEvents();
    auto* popup = view.translationPopup();
    QTest::keyClick(&view, Qt::Key_T);  // nothing selected: nothing asked
    CHECK(google.count() == 0);
    CHECK_FALSE(popup->isVisible());

    QTest::mouseDClick(view.viewport(), Qt::LeftButton, {}, charCenter(view, 8).toPoint());
    REQUIRE(view.selectedText() == "World");
    CHECK_FALSE(popup->isVisible());  // (not at once, unless so set)
    QTest::keyClick(&view, Qt::Key_T);
    CHECK(popup->isVisible());
    REQUIRE(QTest::qWaitFor([&] { return !popup->busy(); }, 5000));
    CHECK(google.last() == std::pair<std::string, std::string>{"World", "zh-CN"});
    CHECK(popup->translation() == "[zh-CN] World");
    auto* body = popup->findChild<QTextBrowser*>("translationText");
    REQUIRE(body);
    CHECK(body->toPlainText().contains(QString::fromUtf8("名词")));
    CHECK(body->toPlainText().contains(QString::fromUtf8("世界, 天下")));
    CHECK(body->toPlainText().contains(QString::fromUtf8("/wɜːld/")));
    CHECK(popup->findChild<QLabel*>("translationFrom")->text() == QString::fromUtf8("English  →"));
    CHECK(popup->findChild<QComboBox*>("translationTarget")->currentData() == "zh-CN");
    // under the word, all of it in view, and its text whole (no scroll bar)
    CHECK(popup->y() > charCenter(view, 8).y());
    CHECK(view.viewport()->rect().contains(popup->geometry()));
    CHECK_FALSE(body->verticalScrollBar()->isVisible());
    // it goes with the page (the buttons over the selection gone: right under the word)
    REQUIRE(view.verticalScrollBar()->maximum() > 80);
    view.verticalScrollBar()->setValue(view.verticalScrollBar()->value() + 40);
    int y = popup->y();
    CHECK(y > charCenter(view, 8).y());
    CHECK(y < charCenter(view, 8).y() + 30);
    view.verticalScrollBar()->setValue(view.verticalScrollBar()->value() + 40);
    CHECK(popup->y() == y - 40);
    CHECK(popup->isVisible());
    popup->findChild<QToolButton*>("translationCopy")->click();
    CHECK(QApplication::clipboard()->text() == "[zh-CN] World");
    QTest::keyClick(&view, Qt::Key_Escape);
    CHECK_FALSE(popup->isVisible());
    CHECK_FALSE(view.hasTextSelection());

    // another language chosen in its corner: asked again, and kept for the next time
    view.verticalScrollBar()->setValue(0);
    QTest::mouseDClick(view.viewport(), Qt::LeftButton, {}, charCenter(view, 8).toPoint());
    QTest::keyClick(&view, Qt::Key_T);
    REQUIRE(QTest::qWaitFor([&] { return !popup->busy(); }, 5000));
    auto* to = popup->findChild<QComboBox*>("translationTarget");
    to->setCurrentIndex(to->findData("ja"));
    REQUIRE(QTest::qWaitFor([&] { return !popup->busy(); }, 5000));
    CHECK(google.last().second == "ja");
    CHECK(popup->translation() == "[ja] World");
    CHECK(env.config.get("/translate/target") == "ja");
    CHECK(TranslationPopup::targetLanguage() == "ja");
    // its text clicked (to select some of it), Esc there closes it too, the keys back to the page
    body->setFocus();
    QTest::mouseClick(body->viewport(), Qt::LeftButton, {}, QPoint(5, 5));
    CHECK(popup->isVisible());  // (a click in it is not one on the page)
    QTest::keyClick(body, Qt::Key_Escape);
    CHECK_FALSE(popup->isVisible());
    CHECK(view.hasFocus());
    // a click on the page closes it
    QTest::keyClick(&view, Qt::Key_T);
    REQUIRE(QTest::qWaitFor([&] { return !popup->busy(); }, 5000));
    CHECK(popup->isVisible());
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, view.pageToViewport(0, QPointF(300, 500)).toPoint());
    CHECK_FALSE(popup->isVisible());
}

TEST_CASE("pdf view: a translation from the button over the selection, or at once; text in the language asked: into English")
{
    app();
    Env env;
    env.config.set("/translate/target", "zh-CN");
    FakeTranslator google;
    TempDir tmp;
    auto file = tmp.path / "sample.pdf";
    writeSamplePdf(file);
    PdfView view;
    view.resize(800, 600);
    view.open(file);
    view.show();
    QApplication::processEvents();
    auto* popup = view.translationPopup();
    QTest::mouseDClick(view.viewport(), Qt::LeftButton, {}, charCenter(view, 8).toPoint());
    auto* button = view.findChild<QToolButton*>("translateSelection");
    REQUIRE(button);
    REQUIRE(button->isVisible());
    button->click();
    CHECK_FALSE(button->isVisible());  // (the buttons give way to it)
    REQUIRE(QTest::qWaitFor([&] { return !popup->busy(); }, 5000));
    CHECK(popup->isVisible());
    CHECK(popup->translation() == "[zh-CN] World");

    // the text in Chinese already: into English
    google.detected = "zh-CN";
    QTest::keyClick(&view, Qt::Key_T);
    REQUIRE(QTest::qWaitFor([&] { return !popup->busy(); }, 5000));
    REQUIRE(google.count() == 3);
    CHECK(google.asked[1].second == "zh-CN");
    CHECK(google.asked[2].second == "en");
    CHECK(popup->translation() == "[en] World");
    CHECK(popup->findChild<QLabel*>("translationFrom")->text().startsWith(QString::fromUtf8("中文（简体）")));
    CHECK(popup->findChild<QTextBrowser*>("translationText")->toPlainText().contains("into English"));

    // no answer: why
    google.error = "Could not connect to translate.googleapis.com. Check your internet connection.";
    QTest::keyClick(&view, Qt::Key_T);
    REQUIRE(QTest::qWaitFor([&] { return !popup->busy(); }, 5000));
    CHECK(popup->isVisible());
    CHECK(popup->translation().isEmpty());
    CHECK(popup->error().startsWith("Could not connect"));
    CHECK(popup->findChild<QTextBrowser*>("translationText")->toPlainText().startsWith("Could not connect"));
    google.error.clear();
    google.detected = "en";

    // at once, when so set: under the buttons over the selection
    env.config.set("/translate/auto", true);
    QTest::keyClick(&view, Qt::Key_Escape);
    QTest::mouseDClick(view.viewport(), Qt::LeftButton, {}, charCenter(view, 2).toPoint());
    REQUIRE(view.selectedText() == "Hello");
    REQUIRE(QTest::qWaitFor([&] { return popup->isVisible() && !popup->busy(); }, 5000));
    CHECK(popup->translation() == "[zh-CN] Hello");
    REQUIRE(button->isVisible());
    CHECK(popup->y() >= button->parentWidget()->geometry().bottom());

    // a highlight's text, from its menu's Translate or with T when it is selected
    env.config.set("/translate/auto", false);
    QTest::keyClick(&view, Qt::Key_Escape);
    view.setAnnotations({Json{{"key", "ANNOT001"}, {"annotationType", "highlight"}, {"annotationText", "from OurNotes"},
                              {"annotationColor", "#ffd400"},
                              {"annotationPosition", Json{{"pageIndex", 0}, {"rects", Json::array({Json::array({200, 695, 330, 722})})}}}}});
    view.translateAnnotation("ANNOT001");
    REQUIRE(QTest::qWaitFor([&] { return popup->isVisible() && !popup->busy(); }, 5000));
    CHECK(popup->translation() == "[zh-CN] from OurNotes");
}

TEST_CASE("preferences: the language to translate into, and whether at once")
{
    app();
    Env env;
    SyncController sync;
    PreferencesDialog dialog(&sync);
    auto* to = dialog.findChild<QComboBox*>("translateTarget");
    REQUIRE(to);
    CHECK(to->currentData().toString() == TranslationPopup::targetLanguage());
    to->setCurrentIndex(to->findData("zh-TW"));
    CHECK(env.config.get("/translate/target") == "zh-TW");
    CHECK(TranslationPopup::targetLanguage() == "zh-TW");
    auto* atOnce = dialog.findChild<QCheckBox*>("translateAtOnce");
    REQUIRE(atOnce);
    CHECK_FALSE(atOnce->isChecked());
    CHECK_FALSE(TranslationPopup::translateAtOnce());
    atOnce->setChecked(true);
    CHECK(TranslationPopup::translateAtOnce());
}

int main(int argc, char** argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
#ifdef Q_OS_WIN
    // On Windows the offscreen platform looks for fonts only in Qt's lib/fonts, which
    // does not exist: without fonts every character is a 12-pixel box, and every width
    // the tests check is too large. Use the system's fonts and Windows' UI font.
    if (!qEnvironmentVariableIsSet("QT_QPA_FONTDIR"))
        qputenv("QT_QPA_FONTDIR", (qEnvironmentVariable("WINDIR", "C:/Windows") + "/Fonts").toLocal8Bit());
#endif
    QApplication application(argc, argv);
#ifdef Q_OS_WIN
    QApplication::setFont(QFont("Segoe UI", 9));
#endif
    doctest::Context context(argc, argv);
    return context.run();
}



TEST_CASE("notes: a change made elsewhere to the open note is undone with Ctrl+Z, and saved as it was")
{
    app();
    Env env;
    const std::string coloured = "<div data-schema-version=\"9\"><h1>L04</h1><p><span style=\"color: #ff6666\">max"
                                 "</span> moves to <span style=\"color: #2ea8e5\">Q's output</span></p></div>";
    auto key = qs(jstr(env.library.createNote(env.lib, coloured), "key"));
    auto other = qs(jstr(env.library.createNote(env.lib, "<div data-schema-version=\"9\"><p>Other</p></div>"), "key"));
    NoteEditor editor;
    editor.resize(500, 400);
    editor.show();
    editor.setNote(env.lib, key);
    QApplication::processEvents();
    auto* edit = editor.findChild<NoteTextEdit*>();
    auto stored = [&] { return jstr(*env.library.item(env.lib, ss(key)), "note"); };
    auto shown = [&] { return edit->toPlainText(); };
    CHECK(!edit->canStepBeyond(true));
    // typed here, saved
    edit->setFocus();
    edit->moveCursor(QTextCursor::End);
    QTest::keyClicks(edit, " now");
    editor.flush();
    auto mine = stored();
    REQUIRE(mine.find(" now") != std::string::npos);

    // replaced elsewhere (a chat through MCP): shown, and one step to undo
    const std::string plain = "<div data-schema-version=\"9\"><h1>L04</h1><p><strong>max moves</strong></p></div>";
    env.library.updateItem(env.lib, ss(key), [&](Json& d) { d["note"] = plain; });
    QTest::qWait(50);
    CHECK(shown() == "L04\nmax moves");
    CHECK(edit->canStepBeyond(true));
    CHECK(!edit->canStepBeyond(false));
    {  // (the context menu's Undo and Redo, as NoteTextEdit finds them)
        std::unique_ptr<QMenu> menu(edit->createStandardContextMenu());
        int found = 0;
        for (auto* a : menu->actions())
            found += a->objectName() == "edit-undo" || a->objectName() == "edit-redo";
        CHECK(found == 2);
    }

    QTest::keySequence(edit, QKeySequence::Undo);  // back, colours and all, and saved so
    QTest::qWait(50);
    CHECK(shown().endsWith("Q's output now"));
    CHECK(stored() == mine);
    CHECK(stored().find("color: #ff6666") != std::string::npos);
    QTest::keySequence(edit, QKeySequence::Undo);  // nothing before it (the reload took the typing's steps)
    QTest::qWait(50);
    CHECK(stored() == mine);

    QTest::keySequence(edit, QKeySequence::Redo);  // and again
    QTest::qWait(50);
    CHECK(shown() == "L04\nmax moves");
    CHECK(stored() == plain);
    QTest::keySequence(edit, QKeySequence::Undo);
    QTest::qWait(50);
    CHECK(stored() == mine);

    // typed after undoing it: it is not brought back over what was typed
    edit->moveCursor(QTextCursor::End);
    QTest::keyClicks(edit, "!");
    editor.flush();
    CHECK(!edit->canStepBeyond(false));
    QTest::keySequence(edit, QKeySequence::Redo);
    QTest::qWait(50);
    CHECK(shown().endsWith("now!"));
    QTest::keySequence(edit, QKeySequence::Undo);  // the "!" (the document's own step)
    editor.flush();
    CHECK(shown().endsWith("now"));
    CHECK(stored() == mine);

    // another note opened: the steps were this note's
    env.library.updateItem(env.lib, ss(key), [&](Json& d) { d["note"] = plain; });
    QTest::qWait(50);
    CHECK(edit->canStepBeyond(true));
    editor.setNote(env.lib, other);
    CHECK(!edit->canStepBeyond(true));
    editor.setNote(env.lib, key);
    CHECK(!edit->canStepBeyond(true));
}

TEST_CASE("about: the version, and when it was built, in local time")
{
    app();
    Env env;
    MainWindow window;
    MainWindow::setBuildTime("2026-11-15T04:53:13Z");
    QAction* about = nullptr;
    for (auto* a : window.findChildren<QAction*>())
        if (a->text() == "About OurNotes")
            about = a;
    REQUIRE(about);
    QString text;
    auto take = [&] {  // (modal, but on macOS a window of its own: not modal)
        for (auto* w : QApplication::topLevelWidgets())
            if (auto* box = qobject_cast<QMessageBox*>(w); box && box->isVisible()) {
                text = box->text();
                box->close();
            }
    };
    QTimer::singleShot(100, &window, take);
    about->trigger();
    QApplication::processEvents();
    if (text.isEmpty())
        take();
    auto local = QDateTime::fromString("2026-11-15T04:53:13Z", Qt::ISODate).toLocalTime().toString("yyyy-MM-dd HH:mm");
    INFO(text.toStdString());
    CHECK(text.contains("OurNotes " OURNOTES_VERSION));
    CHECK(text.contains("Built " + local));
    MainWindow::setBuildTime({});  // (not set: no such line)
}

TEST_CASE("notes: a formula pasted across lines (from a chat's HTML) is LaTeX with plain line breaks")
{
    app();
    Env env;
    auto key = qs(jstr(env.library.createNote(env.lib, "<div data-schema-version=\"9\"><p></p></div>"), "key"));
    NoteEditor editor;
    editor.resize(600, 400);
    editor.show();
    editor.setNote(env.lib, key);
    QApplication::processEvents();
    auto* edit = editor.findChild<NoteTextEdit*>();
    // as a chat copies it: the LaTeX source, its lines kept with <br>
    auto* data = new QMimeData;  // (the clipboard's)
    data->setHtml("<p>$$\\nabla_Y \\log p(Y \\mid X,z)<br>= \\nabla_Y \\big\\langle \\phi(X,z),\\, \\mu_\\theta(Y) \\big\\rangle"
                 "<br>= \\Big(\\frac{\\partial \\mu_\\theta(Y)}{\\partial Y}\\Big)^{\\!\\top} \\phi(X,z)$$</p>");
    data->setText("$$\\nabla_Y \\log p(Y \\mid X,z)\n= ...$$");
    QApplication::clipboard()->setMimeData(data);
    edit->setFocus();
    edit->paste();
    QApplication::processEvents();
    QStringList formulas;
    for (auto block = edit->document()->begin(); block.isValid(); block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it)
            if (auto f = it.fragment().charFormat(); f.isImageFormat()) {
                QString latex;
                bool display = false;
                if (parseMathResourceName(f.toImageFormat().name(), &latex, &display))
                    formulas << latex;
            }
    REQUIRE(formulas.size() == 1);
    INFO(formulas[0].toStdString());
    CHECK(!formulas[0].contains(QChar::LineSeparator));
    CHECK(!formulas[0].contains(QChar::ParagraphSeparator));
    CHECK(formulas[0].count('\n') == 2);
    CHECK(renderMath(formulas[0], true, 16, Qt::black, 1).ok);
    // saved so, and a note saved before with such separators in a formula shows it too
    editor.flush();
    auto saved = jstr(*env.library.item(env.lib, ss(key)), "note");
    CHECK(saved.find("\xE2\x80\xA8") == std::string::npos);  // (U+2028 in UTF-8)
    CHECK(renderMath("a" + QString(QChar::LineSeparator) + "= b" + QString(QChar::ParagraphSeparator) + "= c", true, 16,
                     Qt::black, 1)
              .ok);
}

TEST_CASE("notes: a formula with line breaks edited in place keeps them, as line breaks")
{
    app();
    Env env;
    NoteTextEdit edit;
    edit.resize(500, 300);
    edit.show();
    edit.activateWindow();
    edit.setFocus();
    QString note = "<div data-schema-version=\"9\"><p>Before</p><pre class=\"math\">$$a\n= b\n= c$$</pre><p>after</p></div>";
    edit.setHtml(noteHtmlForEditor(note, env.lib, edit.document()));
    edit.prepareDocument();
    QApplication::processEvents();
    QStringList latex;
    REQUIRE(countMath(edit.document(), &latex) == 1);
    CHECK(latex == QStringList{"a\n= b\n= c"});
    int blocks = edit.document()->blockCount();
    QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, formulaCenter(edit));
    CHECK(countMath(edit.document()) == 0);
    CHECK(edit.document()->blockCount() == blocks);  // its lines in its one paragraph
    QTest::keyClicks(&edit, "+1");
    QTest::keyClick(&edit, Qt::Key_Escape);
    latex.clear();
    REQUIRE(countMath(edit.document(), &latex) == 1);
    CHECK(latex == QStringList{"a\n= b\n= c+1"});
    CHECK(documentToNoteHtml(edit.document()).contains("$$a\n= b\n= c+1$$"));
}

TEST_CASE("notes: rich text from another program pastes in the note's own look, what it says kept")
{
    app();
    Env env;
    auto key = qs(jstr(env.library.createNote(env.lib, "<div data-schema-version=\"9\"><p></p></div>"), "key"));
    NoteEditor editor;
    editor.resize(700, 400);
    editor.show();
    editor.setNote(env.lib, key);
    QApplication::processEvents();
    auto* edit = editor.findChild<NoteTextEdit*>();
    // as a browser copies a chat's reply: the page's fonts, colours and spacing on everything
    auto* data = new QMimeData;
    data->setHtml(
        "<meta charset='utf-8'><p style=\"color: rgb(20, 20, 19); font-family: Georgia, serif; font-size: 17px; "
        "font-weight: 400; letter-spacing: -0.2px; line-height: 1.7; text-indent: 12px; text-transform: none; "
        "word-spacing: 2px; background-color: rgb(250, 249, 245);\">Plain <strong style=\"font-weight: 600\">bold</strong> "
        "and <span style=\"font-weight: 500\">medium</span>, <code style=\"background-color: rgb(240, 238, 230); "
        "font-family: monospace\">code()</code>, <span style=\"color: rgb(255, 102, 102)\">red</span>, "
        "<span style=\"background-color: #ffd400\">marked</span>, <span style=\"font-variant: small-caps\">caps</span>"
        "</p><h2 style=\"font-size: 23px; font-weight: 600; font-family: Georgia\">A heading</h2>");
    data->setText("Plain bold and medium, code(), red, marked, caps\nA heading");
    QApplication::clipboard()->setMimeData(data);
    edit->setFocus();
    edit->paste();
    QApplication::processEvents();

    auto formatOf = [&](const QString& word) {
        auto c = edit->document()->find(word);
        REQUIRE(!c.isNull());
        QTextCursor at(edit->document());
        at.setPosition(c.selectionStart() + 1);
        return at.charFormat();
    };
    for (auto* word : {"Plain", "bold", "medium", "code()", "red", "marked", "caps", "heading"}) {
        INFO(word);
        auto f = formatOf(word);
        if (QString(word) == "code()")  // (code: in code's font, as `code` typed is)
            CHECK(f.fontFamilies().toStringList() ==
                  codeFamilies());
        else
            CHECK(!f.hasProperty(QTextFormat::FontFamilies));
        CHECK(!f.hasProperty(QTextFormat::FontPointSize));
        CHECK(!f.hasProperty(QTextFormat::FontPixelSize));
        CHECK(!f.hasProperty(QTextFormat::FontLetterSpacing));
        CHECK(!f.hasProperty(QTextFormat::FontWordSpacing));
        CHECK(!f.hasProperty(QTextFormat::FontCapitalization));
    }
    CHECK(!formatOf("Plain").hasProperty(QTextFormat::ForegroundBrush));  // the page's text and background
    CHECK(!formatOf("Plain").hasProperty(QTextFormat::BackgroundBrush));
    CHECK(!formatOf("Plain").hasProperty(QTextFormat::FontWeight));
    CHECK(formatOf("bold").fontWeight() == QFont::Bold);
    CHECK(!formatOf("medium").hasProperty(QTextFormat::FontWeight));
    CHECK(formatOf("code()").fontFixedPitch());
    CHECK(!formatOf("code()").hasProperty(QTextFormat::BackgroundBrush));
    CHECK(formatOf("red").foreground().color() == QColor("#ff6666"));  // what marks something stays
    CHECK(formatOf("marked").background().color() == QColor("#ffd400"));
    auto first = edit->document()->find("Plain").block().blockFormat();
    CHECK(!first.hasProperty(QTextFormat::LineHeight));
    CHECK(!first.hasProperty(QTextFormat::TextIndent));
    CHECK(edit->document()->find("A heading").block().blockFormat().headingLevel() == 2);

    editor.flush();
    auto saved = jstr(*env.library.item(env.lib, ss(key)), "note");
    INFO(saved);
    CHECK(saved.find("#141413") == std::string::npos);
    CHECK(saved.find("#faf9f5") == std::string::npos);
    CHECK(saved.find("<strong>bold</strong>") != std::string::npos);
    CHECK(saved.find("<code>code()</code>") != std::string::npos);
    CHECK(saved.find("color: #ff6666") != std::string::npos);
    CHECK(saved.find("background-color: #ffd400") != std::string::npos);
    CHECK(saved.find("<h2>A heading</h2>") != std::string::npos);
}

TEST_CASE("reader: a PDF replaced elsewhere is shown at once, at the same page, its marks in place")
{
    app();
    Env env;
    TempDir tmp;
    writeManyPagesPdf(tmp.path / "old.pdf", 5);
    writeManyPagesPdf(tmp.path / "new.pdf", 8);
    writeManyPagesPdf(tmp.path / "short.pdf", 2);
    auto key = jstr(env.library.importAttachment(env.lib, tmp.path / "old.pdf"), "key");
    env.library.createItem(env.lib, Json{{"itemType", "annotation"},
                                         {"parentItem", key},
                                         {"annotationType", "highlight"},
                                         {"annotationPosition",
                                          {{"pageIndex", 3}, {"rects", Json::array({{72, 590, 200, 640}})}}}});
    MainWindow window;
    window.resize(1000, 700);
    window.show();
    window.openAttachment(env.lib, qs(key));
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    auto* reader = qobject_cast<ReaderTab*>(tabs->currentWidget());
    REQUIRE(reader);
    auto* view = reader->view();
    QTest::qWait(50);
    view->goToPage(3);
    QTest::qWait(50);
    REQUIRE(view->currentPage() == 3);
    auto scale = view->zoom();
    {
        Library other(env.library.dataDir());
        other.replaceAttachmentFile(env.lib, key, tmp.path / "new.pdf");
    }
    CHECK(QTest::qWaitFor([&] { return view->pageCount() == 8; }, 5000));
    CHECK(view->currentPage() == 3);
    CHECK(view->zoom() == doctest::Approx(scale));
    CHECK(tabs->currentWidget() == reader);
    bool listed = false;
    for (auto* list : reader->findChildren<QListWidget*>())
        listed = listed || list->count() == 8;  // the thumbnails
    CHECK(listed);
    CHECK(QTest::qWaitFor([&] { return view->renderedPages() > 0; }, 5000));
    CHECK(env.library.annotations(env.lib, key).size() == 1);

    // while another tab is in front: when it is shown again. A shorter one: its last page
    tabs->setCurrentIndex(0);
    env.library.replaceAttachmentFile(env.lib, key, tmp.path / "short.pdf");
    QTest::qWait(100);
    CHECK(view->pageCount() == 8);
    tabs->setCurrentIndex(1);
    QTest::qWait(100);
    CHECK(view->pageCount() == 2);
    CHECK(view->currentPage() == 1);
    CHECK(env.library.annotations(env.lib, key).size() == 1);  // (on a page there is no more)
}

TEST_CASE("main window: = puts the tabs in one row and back, never the window's size or minimum size")
{
    app();
    Env env;
    TempDir tmp;
    writeSamplePdf(tmp.path / "paper.pdf");
    auto window = std::make_unique<MainWindow>();
    window->resize(900, 600);
    window->show();
    QApplication::processEvents();
    for (int i = 0; i < 14; ++i) {
        auto parent = env.library.createItem(
            env.lib, Json{{"itemType", "journalArticle"}, {"title", "A rather long paper title number " + std::to_string(i)}});
        auto att = env.library.importAttachment(env.lib, tmp.path / "paper.pdf", jstr(parent, "key"));
        window->openAttachment(env.lib, qs(jstr(att, "key")));
    }
    QTest::qWait(50);
    auto* tabs = window->findChild<QTabWidget*>("mainTabs");
    auto* strip = window->findChild<QWidget*>("tabStrip");
    auto* more = strip->findChild<QWidget*>("moreTabs");
    REQUIRE(tabs->count() == 15);
    REQUIRE(more);
    auto shown = [&] {  // the tabs seen, left to right
        QList<QWidget*> list;
        for (auto* b : strip->findChildren<QWidget*>("tabButton"))
            if (b->isVisible())
                list << b;
        std::sort(list.begin(), list.end(), [](QWidget* a, QWidget* b) { return a->x() < b->x(); });
        return list;
    };
    auto press = [&](QWidget* w) {
        QTest::keyClick(w, Qt::Key_Equal);
        QApplication::processEvents();
        QApplication::processEvents();
    };
    auto* view = qobject_cast<ReaderTab*>(tabs->currentWidget())->view();
    view->setFocus();
    int allRows = strip->height();
    CHECK(!more->isVisible());
    CHECK(shown().size() == 15);

    // again and again, at several sizes, down to the smallest the window can have
    for (QSize size : {QSize(900, 600), QSize(1300, 800), window->minimumSize()}) {
        window->resize(size);
        QTest::qWait(20);
        auto start = window->size(), minimum = window->minimumSize();
        for (int i = 0; i < 20; ++i) {
            press(view);
            CHECK(window->size() == start);
            CHECK(window->minimumSize() == minimum);
            CHECK(more->isVisible() == (i % 2 == 0));
        }
    }
    window->resize(900, 600);
    QApplication::processEvents();
    CHECK(strip->height() == allRows);

    press(view);
    CHECK(strip->height() < allRows);
    CHECK(tabs->height() > 0);
    auto row = shown();
    REQUIRE(row.size() >= 3);
    CHECK(row.size() < 15);
    for (auto* b : row) {
        CHECK(b->y() == row[0]->y());
        CHECK(b->geometry().right() < b->parentWidget()->width());
    }
    CHECK(row[0]->x() == 0);  // the library, then the button, then the last tabs
    CHECK(more->x() == row[0]->geometry().right() + 1);
    CHECK(row[1]->x() == more->geometry().right() + 1);
    CHECK(row.last()->toolTip() == tabs->tabToolTip(14));
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        window->grab().save(dir + "/tabs-one-row.png");

    // wider, more of them; narrower, fewer: always one row
    auto wide = [&](int width) {
        window->resize(width, 600);
        QApplication::processEvents();
        QApplication::processEvents();
        int y = shown().first()->y();
        for (auto* b : shown()) {
            CHECK(b->y() == y);
            CHECK(b->geometry().right() < b->parentWidget()->width());
        }
        return shown().size();
    };
    auto normal = wide(900);
    CHECK(wide(1500) > normal);
    CHECK(wide(900) == normal);

    // those left out are in the button's list; one chosen there is seen, beside the button
    QTest::mouseClick(more, Qt::LeftButton);
    auto* menu = more->findChild<QMenu*>("moreTabsMenu");
    REQUIRE(menu);
    CHECK(menu->actions().size() == 15 - normal);
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        menu->grab().save(dir + "/tabs-one-row-menu.png");
    menu->actions().at(2)->trigger();
    menu->close();
    QApplication::processEvents();
    QApplication::processEvents();
    CHECK(tabs->currentIndex() == 3);
    CHECK(shown().at(1)->toolTip() == tabs->tabToolTip(3));
    CHECK(shown().last()->toolTip() == tabs->tabToolTip(14));
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        window->grab().save(dir + "/tabs-one-row-chosen.png");

    // beside the library's collections too; in its list of items = expands all, as + does;
    // typed in a field, it is typed
    window->activateWindow();  // (the menu took that, offscreen)
    REQUIRE(QTest::qWaitForWindowActive(window.get()));
    tabs->setCurrentIndex(0);
    QApplication::processEvents();
    QWidget* list = window->findChild<CollectionTree*>();
    REQUIRE(list);
    list->setFocus();
    press(list);
    CHECK(!more->isVisible());
    CHECK(shown().size() == 15);
    QTreeView* itemList = nullptr;
    for (auto* tree : window->findChild<LibraryView*>()->findChildren<QTreeView*>())
        if (tree->model() && tree->isVisible() && !qobject_cast<CollectionTree*>(tree) && tree->model()->rowCount() > 0)
            itemList = tree;
    REQUIRE(itemList);
    itemList->collapseAll();
    itemList->setFocus();
    press(itemList);
    CHECK(!more->isVisible());
    CHECK(itemList->isExpanded(itemList->model()->index(0, 0)));
    window->findChild<LibraryView*>()->focusSearch();
    auto* field = qobject_cast<QLineEdit*>(QApplication::focusWidget());
    REQUIRE(field);
    press(field);
    CHECK(field->text() == "=");
    CHECK(!more->isVisible());
    list->setFocus();
    press(list);
    CHECK(more->isVisible());

    // remembered; and few tabs are all shown, with no button
    window->close();
    window.reset();
    MainWindow again;
    again.resize(900, 600);
    again.show();
    QTest::qWait(100);
    auto* restored = again.findChild<QWidget*>("tabStrip")->findChild<QWidget*>("moreTabs");
    CHECK(restored->isVisible());
    auto* restoredTabs = again.findChild<QTabWidget*>("mainTabs");
    while (restoredTabs->count() > 2)
        emit restoredTabs->tabCloseRequested(1);
    QTest::qWait(50);
    CHECK(!restored->isVisible());
}

TEST_CASE("math text: which $ are formulas, and what of a text box is drawn")
{
    app();
    auto kinds = [](const QString& s) {
        QString out;
        for (auto& r : mathTextRuns(s))
            out += (r.kind == MathTextRun::Text ? "[" : r.kind == MathTextRun::Inline ? "$[" : "$$[") + r.text + "]";
        return out;
    };
    CHECK(kinds("$h_{\\mathrm{int}}$ is it") == "$[h_{\\mathrm{int}}][ is it]");
    CHECK(kinds("a$x$b$y$") == "[a]$[x][b]$[y]");
    CHECK(kinds("costs $5 and $6") == "[costs $5 and $6]");
    CHECK(kinds("$5, then $x$") == "[$5, then ]$[x]");
    CHECK(kinds("\\$a\\$") == "[$a$]");
    CHECK(kinds("one $ alone, $$ too") == "[one $ alone, $$ too]");
    CHECK(kinds("so $$x\n+ y$$ then") == "[so ]$$[x\n+ y][ then]");
    CHECK(kinds("$a\nb$") == "[$a\nb$]");

    QFont font;
    font.setPixelSize(20);
    auto height = [&](const QString& s, qreal width) {
        return drawMathText(nullptr, QRectF(0, 0, width, 10), s, font, Qt::red, 1);
    };
    auto one = height("$x$", 400);
    CHECK(one >= QFontMetricsF(font).height() - 1);
    CHECK(height("$x$ word word word word word word", 80) > 2 * one);
    CHECK(height(QString::fromUtf8("$x$ 只在训练时起作用现在运行时没有用到"), 100) > 2 * one);  // (no spaces to break at)
    CHECK(height("a\n$x$", 400) > 1.5 * one);
    CHECK(height("$\\frac{\\frac{a}{b}}{\\frac{c}{d}}$", 400) > one);

    // drawn inside the box's width, in its colour
    QImage image(300, 200, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    {
        QPainter p(&image);
        drawMathText(&p, QRectF(20, 20, 200, 100), QString::fromUtf8("$h_{\\mathrm{int}}$ 是给力留的 64 个数, $\\hat g$ 只说箱子在哪"),
                     font, QColor("#ff6666"), 1);
    }
    int inside = 0, outside = 0;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (image.pixelColor(x, y) != QColor(Qt::white))
                ++(x >= 17 && x <= 223 ? inside : outside);
    CHECK(inside > 200);
    CHECK(outside == 0);
}

TEST_CASE("pdf view: a text box shows its formulas, and grows for a tall one when written")
{
    app();
    Env env;
    TempDir tmp;
    writeSamplePdf(tmp.path / "paper.pdf");
    PdfView view;
    view.resize(900, 700);
    view.open(tmp.path / "paper.pdf");
    view.show();
    auto box = [](const std::string& text) {
        return Json{{"key", "TEXT2345"},
                    {"itemType", "annotation"},
                    {"annotationType", "text"},
                    {"annotationColor", "#ff6666"},
                    {"annotationComment", text},
                    {"annotationPosition",
                     {{"pageIndex", 0}, {"fontSize", 14}, {"rects", Json::array({{72, 560, 400, 600}})}}}};
    };
    auto picture = [&](const std::string& text) {
        view.setAnnotations({box(text)});
        QTest::qWait(100);
        return view.viewport()->grab().toImage();
    };
    picture("");
    QTest::qWait(500);  // (the page itself rendered)
    auto mathShown = picture("$p_{\\mathrm{sup}}$ \xe7\x8e\xb0\xe5\x9c\xa8 $\\hat g$ here, $5");
    auto source = picture("\\$p_{\\mathrm{sup}}\\$ \xe7\x8e\xb0\xe5\x9c\xa8 here, $5");
    CHECK(mathShown != source);
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        mathShown.save(dir + "/text-math.png");

    view.setAnnotations({box("")});
    Json saved;
    QObject::connect(&view, &PdfView::annotationChanged, [&](const Json& d) { saved = d; });
    view.editTextAnnotation("TEXT2345");
    auto* editor = view.viewport()->findChild<QPlainTextEdit*>();
    REQUIRE(editor);
    {   // typed on the page itself, without a paper of its own: dark pages stay dark
        view.setDarkPages(true);
        QTest::qWaitFor([&] { return view.isSharp(); }, 3000);
        QTest::qWait(200);
        editor->setPlainText("typed");
        const auto shot = view.viewport()->grab().toImage();
        const auto at = [&](QPoint p) { return shot.pixelColor(p * shot.devicePixelRatio()); };
        const auto box = editor->geometry();
        CHECK(at({box.right() - 20, box.center().y()}) == at({box.right() + 20, box.center().y()}));
        CHECK(at({box.right() - 20, box.center().y()}).lightness() < 90);
        if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
            shot.save(dir + "/text-typed.png");
        view.setDarkPages(false);
    }
    editor->setPlainText("$\\frac{\\frac{\\frac{a}{b}}{c}}{\\frac{d}{\\frac{e}{f}}}$");
    view.setTool(ReaderTool::Select);
    QTest::keyClick(editor, Qt::Key_Escape);
    QTest::qWait(20);
    REQUIRE(!saved.is_null());
    auto r = saved["annotationPosition"]["rects"][0];
    CHECK(r[3].get<double>() - r[1].get<double>() > 41);
}

TEST_CASE("pictures for a page: from a file, the clipboard's image, file or path")
{
    app();
    TempDir tmp;
    QImage image(60, 30, QImage::Format_RGB32);
    image.fill(Qt::red);
    auto path = [&](const char* name) { return qpath(tmp.path / name); };
    REQUIRE(image.save(path("a.png")));
    REQUIRE(image.save(path("b.jpg")));
    REQUIRE(image.save(path("c.bmp")));
    std::ofstream(tmp.path / "d.png") << "no picture";

    auto png = pictureFromFile(path("a.png"));
    CHECK(png.bytes.toStdString() == readFile(tmp.path / "a.png"));  // as it is
    CHECK(png.filename == "a.png");
    CHECK(png.size == QSize(60, 30));
    CHECK(pictureFromFile(path("b.jpg")).bytes.toStdString() == readFile(tmp.path / "b.jpg"));
    // a photo the camera marked as turned: upright, and still a JPEG
    QImageWriter turned(path("t.jpg"), "jpeg");
    turned.setTransformation(QImageIOHandler::TransformationRotate90);
    REQUIRE(turned.write(image));
    auto upright = pictureFromFile(path("t.jpg"));
    CHECK(upright.filename == "t.jpg");
    CHECK(upright.size == QSize(30, 60));
    QBuffer kept(&upright.bytes);
    QImageReader reader(&kept);
    CHECK(reader.format() == "jpeg");
    CHECK(reader.transformation() == QImageIOHandler::TransformationNone);
    CHECK(reader.size() == QSize(30, 60));
    auto bmp = pictureFromFile(path("c.bmp"));
    CHECK(bmp.filename == "c.png");
    CHECK(QImage::fromData(bmp.bytes, "PNG").size() == QSize(60, 30));
    QString error;
    CHECK(pictureFromFile(path("d.png"), &error).isNull());
    CHECK(!error.isEmpty());
    CHECK(pictureFromFile(path("none.png")).isNull());

    CHECK(pictureFromMime(nullptr).isNull());
    QMimeData shot;
    shot.setImageData(image);
    CHECK(pictureFromMime(&shot).size == QSize(60, 30));
    CHECK(pictureFromMime(&shot).filename == "picture.png");
    QMimeData copied;  // a file, with a file manager's icon of it beside it
    copied.setUrls({QUrl::fromLocalFile(path("b.jpg"))});
    copied.setImageData(QImage(16, 16, QImage::Format_RGB32));
    CHECK(pictureFromMime(&copied).filename == "b.jpg");
    for (auto& text : {path("a.png"), "\"" + path("a.png") + "\"\n", QUrl::fromLocalFile(path("a.png")).toString()}) {
        CAPTURE(text.toStdString());
        QMimeData named;
        named.setText(text);
        CHECK(pictureFromMime(&named).filename == "a.png");
    }
    for (auto& text : {QString("words"), QString("a.png"), path("none.png"), path("d.png"), QString()}) {
        CAPTURE(text.toStdString());
        QMimeData named;
        named.setText(text);
        CHECK(pictureFromMime(&named).isNull());
    }
}

TEST_CASE("reader: a picture put on the page from the clipboard, moved, resized, undone and redone")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto key = jstr(env.library.importAttachment(env.lib, file), "key");  // (on its own in the library)
    ReaderTab tab(env.lib, qs(key));
    tab.resize(1200, 1000);
    tab.show();
    QTest::qWait(100);
    auto* view = tab.view();
    view->fitPage();
    QImage image(400, 200, QImage::Format_RGB32);
    image.fill(QColor(0, 200, 0));
    QApplication::clipboard()->setImage(image);
    auto annotations = [&] { return env.library.annotations(env.lib, key); };
    auto place = [&](const Json& a) {
        auto r = a["annotationPosition"]["rects"][0];
        auto box = view->document()->pdfToPage(
            0, pdf::Rect{r[0].get<float>(), r[1].get<float>(), r[2].get<float>(), r[3].get<float>()});
        return QRectF(QPointF(box.x0, box.y0), QPointF(box.x1, box.y1)).normalized();
    };
    auto greenAt = [&](QPointF pt) {
        auto c = view->viewport()->grab().toImage();
        auto at = view->pageToViewport(0, pt) * c.devicePixelRatio();
        return c.pixelColor(at.toPoint()) == QColor(0, 200, 0);
    };

    // with another tool, Ctrl+V does nothing
    view->setFocus();
    QTest::keyClick(view, Qt::Key_V, Qt::ControlModifier);
    CHECK(annotations().empty());

    // a click: the menu, the clipboard's picture first
    QTest::keyClick(view, Qt::Key_9);
    REQUIRE(view->tool() == ReaderTool::Picture);
    QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, view->pageToViewport(0, {100, 200}).toPoint());
    auto* menu = view->findChild<QMenu*>("pictureMenu");
    REQUIRE(menu);
    auto* paste = menu->findChild<QAction*>("pastePicture");
    REQUIRE(paste);
    CHECK(paste->isEnabled());
    CHECK(paste->text().contains("400"));
    CHECK(menu->findChild<QAction*>("pictureFromFile"));
    paste->trigger();
    menu->close();
    QTest::qWait(50);
    REQUIRE(annotations().size() == 1);
    auto a = annotations()[0];
    auto annKey = jstr(a, "key");
    auto pictureKey = jstr(a, "annotationPicture");
    CHECK(jstr(a, "annotationType") == "image");
    CHECK(place(a).left() == doctest::Approx(100).epsilon(0.02));
    CHECK(place(a).top() == doctest::Approx(200).epsilon(0.02));
    CHECK(place(a).width() == doctest::Approx(300).epsilon(0.01));  // 400 pixels at 96 an inch
    CHECK(place(a).height() == doctest::Approx(150).epsilon(0.01));
    CHECK(view->tool() == ReaderTool::Select);  // to be moved at once
    CHECK(view->selectedAnnotation() == qs(annKey));
    CHECK(greenAt({250, 275}));
    CHECK(!greenAt({250, 400}));
    auto stored = env.library.annotationPicture(env.lib, a);
    REQUIRE(stored);
    CHECK(QImage(qpath(env.library.attachmentFile(env.lib, *stored))).size() == QSize(400, 200));
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        tab.grab().save(dir + "/picture.png");

    // moved, and resized: its proportions stay
    drag(view->viewport(), view->pageToViewport(0, {250, 275}), view->pageToViewport(0, {270, 375}));
    auto moved = place(annotations()[0]);
    CHECK(moved.top() == doctest::Approx(300).epsilon(0.02));
    CHECK(moved.width() == doctest::Approx(300).epsilon(0.01));
    drag(view->viewport(), view->pageToViewport(0, moved.bottomRight()),
         view->pageToViewport(0, moved.bottomRight() - QPointF(150, 20)));
    auto smaller = place(annotations()[0]);
    CHECK(smaller.width() < moved.width() - 10);
    CHECK(smaller.width() / smaller.height() == doctest::Approx(2).epsilon(0.01));
    CHECK(smaller.top() == doctest::Approx(moved.top()).epsilon(0.01));
    drag(view->viewport(), view->pageToViewport(0, {smaller.left(), smaller.center().y()}),
         view->pageToViewport(0, {smaller.left() + 60, smaller.center().y()}));
    auto edged = place(annotations()[0]);
    CHECK(edged.right() == doctest::Approx(smaller.right()).epsilon(0.01));
    CHECK(edged.width() == doctest::Approx(smaller.width() - 60).epsilon(0.03));
    CHECK(edged.width() / edged.height() == doctest::Approx(2).epsilon(0.01));

    // Ctrl+C copies it
    QApplication::clipboard()->clear();
    view->copySelection();
    CHECK(QApplication::clipboard()->image().size() == QSize(400, 200));

    // deleted, its file goes; undone, it is back; undone to the start and redone too
    auto pictureFile = env.library.attachmentFile(env.lib, *stored);
    QTest::keyClick(view, Qt::Key_Delete);
    CHECK(annotations().empty());
    CHECK(!env.library.item(env.lib, pictureKey));
    CHECK(!fs::exists(pictureFile));
    auto* undo = tab.findChild<QUndoStack*>();
    REQUIRE(undo);
    undo->undo();
    REQUIRE(annotations().size() == 1);
    CHECK(jstr(annotations()[0], "annotationPicture") == pictureKey);
    CHECK(fs::exists(pictureFile));
    CHECK(greenAt(edged.center()));
    while (undo->canUndo())
        undo->undo();
    CHECK(annotations().empty());
    CHECK(!fs::exists(pictureFile));
    undo->redo();
    REQUIRE(annotations().size() == 1);
    CHECK(fs::exists(pictureFile));

    // the library lists the PDF, not the picture
    ItemsModel model;
    Scope scope;
    scope.libraryId = env.lib;
    model.setScope(scope);
    CHECK(model.rowCount({}) == 1);
    CHECK(model.rowCount(model.index(0, 0, {})) == 0);

    // the file not on this computer: said so, and shown once it is there
    auto bytes = readFile(pictureFile);
    fs::remove(pictureFile);
    env.library.notifyRefresh();
    QTest::qWait(100);
    // (a picture shown stays until it is let go; a tab opened now has none)
    ReaderTab second(env.lib, qs(key));
    second.resize(1200, 1000);
    second.show();
    QTest::qWait(100);
    second.view()->fitPage();
    auto centre = place(annotations()[0]).center();
    auto greenIn = [&](ReaderTab& t) {
        auto c = t.view()->viewport()->grab().toImage();
        return c.pixelColor((t.view()->pageToViewport(0, centre + QPointF(40, 30)) * c.devicePixelRatio()).toPoint()) ==
               QColor(0, 200, 0);
    };
    CHECK(!greenIn(second));
    writeFileAtomic(pictureFile, bytes);
    env.library.notifyRefresh();
    CHECK(QTest::qWaitFor([&] { return greenIn(second); }, 3000));
}

TEST_CASE("reader: Ctrl+V with the picture tool pastes on the page, whole; with nothing to paste, nothing")
{
    app();
    TempDir tmp;
    writeSamplePdf(tmp.path / "paper.pdf");
    PdfView view;
    view.resize(900, 1100);
    view.open(tmp.path / "paper.pdf");
    view.show();
    view.fitPage();
    QApplication::processEvents();
    std::vector<Json> made;
    QObject::connect(&view, &PdfView::pictureCreated, [&](const Json& d, const PictureFile&) { made.push_back(d); });
    view.setTool(ReaderTool::Picture);
    QApplication::clipboard()->setText("words");
    QTest::keyClick(&view, Qt::Key_V, Qt::ControlModifier);
    CHECK(made.empty());
    // a large screenshot, at the page's corner: half the page at most, and none of it off the page
    QImage image(3000, 1000, QImage::Format_RGB32);
    image.fill(Qt::blue);
    QApplication::clipboard()->setImage(image);
    QTest::mouseMove(view.viewport(), view.pageToViewport(0, {600, 780}).toPoint());
    QTest::keyClick(&view, Qt::Key_V, Qt::ControlModifier);
    REQUIRE(made.size() == 1);
    auto r = made[0]["annotationPosition"]["rects"][0];
    CHECK(r[2].get<double>() - r[0].get<double>() == doctest::Approx(306).epsilon(0.01));
    CHECK(r[3].get<double>() - r[1].get<double>() == doctest::Approx(102).epsilon(0.01));
    CHECK(r[2].get<double>() <= 612.01);
    CHECK(r[1].get<double>() >= -0.01);
    // not in a library that cannot be changed
    view.setEditable(false);
    view.setTool(ReaderTool::Picture);
    QTest::keyClick(&view, Qt::Key_V, Qt::ControlModifier);
    CHECK(made.size() == 1);
}

TEST_CASE("updates: a newer release is told at each start until reminders are turned off; asked for, always")
{
    app();
    Env env;
    QWidget window;
    window.show();
    UpdateCheck::setReminds(true);
    UpdateCheck updates(&window);
    int asked = 0;
    std::string version = "99.0.0";
    updates.source = [&] {
        ++asked;
        if (version.empty())
            throw std::runtime_error("no network");
        return formats::Release{version, "https://github.com/tz61/OurNotes/releases/tag/v" + version};
    };
    auto notice = [&](bool atStart) -> QMessageBox* {
        QSignalSpy done(&updates, &UpdateCheck::finished);
        atStart ? updates.atStart() : updates.asked();
        if (atStart && !UpdateCheck::reminds())
            QTest::qWait(50);
        else
            REQUIRE((!done.isEmpty() || done.wait(5000)));
        return window.findChild<QMessageBox*>("updateNotice");
    };
    auto close = [&](QMessageBox* box, const char* button) {
        auto* b = button ? box->findChild<QPushButton*>(button) : qobject_cast<QPushButton*>(box->button(QMessageBox::Ok));
        REQUIRE(b);
        b->click();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        CHECK(!window.findChild<QMessageBox*>("updateNotice"));
    };

    auto* box = notice(true);
    REQUIRE(box);
    CHECK(box->text().contains("99.0.0"));
    CHECK(box->informativeText().contains(OURNOTES_VERSION));
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        box->grab().save(dir + "/update.png");
    close(box, "updateLater");
    box = notice(true);  // the next start: again
    REQUIRE(box);
    close(box, "updateNever");
    CHECK(!UpdateCheck::reminds());
    asked = 0;
    CHECK(!notice(true));
    CHECK(asked == 0);  // GitHub is not even asked
    box = notice(false);  // from the Help menu
    REQUIRE(box);
    CHECK(!box->findChild<QPushButton*>("updateNever"));
    close(box, "updateLater");

    // turned on again in Preferences
    {
        SyncController sync;
        PreferencesDialog preferences(&sync);
        auto* remind = preferences.findChild<QCheckBox*>("remindUpdates");
        REQUIRE(remind);
        CHECK(!remind->isChecked());
        remind->click();
    }
    CHECK(UpdateCheck::reminds());

    // none newer, or no network: silent at a start, said when asked for
    for (auto& v : {std::string(OURNOTES_VERSION), std::string("0.0.1"), std::string()}) {
        CAPTURE(v);
        version = v;
        CHECK(!notice(true));
        box = notice(false);
        REQUIRE(box);
        CHECK(box->informativeText().contains("no network") == v.empty());
        close(box, nullptr);
    }
}

// --- reading aloud ----------------------------------------------------------------------------------

TEST_CASE("read aloud: from a word on, sentence by sentence, over the ends of the pages, and the word that is said")
{
    app();
    Env env;
    FakeSpeaker::InTests fake;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writePaperPdf(file);
    auto doc = pdf::Document::open(file);
    ReadAloud reader;
    reader.setDocument(doc.get());
    CHECK(reader.state() == ReadAloud::Off);
    CHECK(!FakeSpeaker::last());  // (no voice is fetched before it is needed)

    auto characterOf = [&](int page, const char* word) {
        auto& text = doc->text(page);
        std::string all;
        for (auto& c : text.chars)
            all += c.c < 0x80 ? (char)c.c : '?';
        return (int)all.find(word);
    };
    REQUIRE(reader.start(0, characterOf(0, "column is read")));
    CHECK(reader.state() == ReadAloud::Reading);
    auto* voice = FakeSpeaker::last();
    REQUIRE(voice);
    CHECK(voice->awake);
    // what comes next is with the voice already; the first from the word on alone
    REQUIRE(voice->texts.size() >= 2);
    CHECK(voice->texts[0].text == "column is read before that of the next one, which goes on up there.");
    CHECK(voice->texts[0].language.startsWith("en"));
    CHECK(voice->texts[0].rate == 1);
    CHECK(voice->texts[1].text == "The second column comes after the first, as one reads it; see for more.");
    CHECK(reader.text() == "column");

    voice->say(3);
    CHECK(reader.text() == "read");
    REQUIRE(reader.word().size() == 1);
    CHECK(reader.word()[0].page == 0);
    CHECK(std::abs(reader.word()[0].box.center().y() - 191) < 6);
    CHECK(reader.sentence().size() == 2);  // its lines
    voice->say(12);
    CHECK(reader.text() == "The");
    CHECK(reader.word()[0].box.left() > 315);  // in the next column

    // the sentence broken by the page's end is said whole, with words on both pages
    while (reader.text() != "next")
        REQUIRE(voice->next());
    CHECK(voice->texts[0].text == "Its last sentence is not yet at its end here, since it goes on and on over to the next page of this paper, where it ends at last.");
    CHECK(reader.word()[0].page == 1);
    std::set<int> pages;
    for (auto& place : reader.sentence())
        pages.insert(place.page);
    CHECK(pages == std::set<int>{0, 1});

    // a word broken at a line's end has two places
    REQUIRE(reader.startAt(0, QPointF(80, 167)));  // "ken word"
    CHECK(reader.text() == "spoken");
    CHECK(reader.word().size() == 2);

    // to the end of the document, once each
    REQUIRE(reader.start(0, 0));
    voice->all = voice->texts;
    voice->say(1000);
    CHECK(reader.state() == ReadAloud::Off);
    CHECK(!voice->awake);
    CHECK(voice->texts.empty());
    CHECK(reader.word().empty());
    CHECK(reader.sentence().empty());
    CHECK(voice->all.size() >= 10);
    CHECK(voice->all.back().text == "This is the end of a very short paper, in one sentence that is as long as others.");

    // a page without text after it: what is next is read; none at all: it is said
    QString failure;
    QObject::connect(&reader, &ReadAloud::failed, [&](const QString& message) { failure = message; });
    auto blank = tmp.path / "blank.pdf";
    writeTextPdf(blank, {{}, {}});
    auto none = pdf::Document::open(blank);
    reader.setDocument(none.get());
    CHECK(!reader.start(0, 0));
    CHECK(!failure.isEmpty());
    CHECK(!reader.isOn());
    reader.setDocument(nullptr);
    CHECK(!reader.start(0, 0));
}

TEST_CASE("read aloud: pause, on by sentences, and how fast")
{
    app();
    Env env;
    FakeSpeaker::InTests fake;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writePaperPdf(file);
    auto doc = pdf::Document::open(file);
    ReadAloud reader;
    reader.setDocument(doc.get());
    REQUIRE(reader.startAt(0, QPointF(80, 191)));  // "All the text"
    auto* voice = FakeSpeaker::last();
    voice->say(6);
    CHECK(reader.text() == "column");

    // a voice that cannot wait within a word: said again from the word on
    reader.pause();
    CHECK(reader.state() == ReadAloud::Paused);
    CHECK(voice->texts.empty());
    CHECK(!voice->awake);
    CHECK(reader.text() == "column");
    reader.toggle();
    CHECK(reader.state() == ReadAloud::Reading);
    REQUIRE(!voice->texts.empty());
    CHECK(voice->texts[0].text.startsWith("column is read"));
    // one that can
    voice->say(2);
    voice->pauses = true;
    const int stops = voice->stops;
    reader.pause();
    CHECK(voice->paused);
    CHECK(voice->stops == stops);
    reader.resume();
    CHECK(!voice->paused);
    voice->say(1);
    CHECK(reader.text() == "read");
    CHECK(voice->stops == stops);

    // sentences: on; back: this one again, or the one before when it has just begun
    reader.step(1);
    CHECK(reader.text() == "The");
    CHECK(voice->texts[0].text.startsWith("The second column"));
    voice->say(7);
    reader.step(-1);
    CHECK(voice->texts[0].text.startsWith("The second column"));
    reader.step(-1);
    CHECK(voice->texts[0].text.startsWith("All the text"));
    reader.step(-1);
    CHECK(voice->texts[0].text.startsWith("Each spoken word"));
    // also while it is paused; then it goes on from there
    voice->say(1);
    reader.pause();
    reader.step(1);
    CHECK(reader.state() == ReadAloud::Paused);
    CHECK(reader.text() == "All");
    reader.resume();
    CHECK(voice->texts[0].text.startsWith("All the text"));
    // the first and the last
    REQUIRE(reader.start(0, 0));
    reader.step(-1);
    CHECK(reader.text() == "A");
    REQUIRE(reader.start(2, 0));
    reader.step(5);
    reader.step(1);
    CHECK(reader.isOn());

    // the speed: for every PDF, or this one's own
    REQUIRE(reader.startAt(0, QPointF(80, 191)));
    voice->say(3);
    int told = 0;
    QObject::connect(&reader, &ReadAloud::speedChanged, [&] { ++told; });
    reader.setSpeed(1.5);
    CHECK(told == 1);
    CHECK(ReadAloud::defaultSpeed() == 1.5);
    CHECK(env.config.get("/readAloud/speed", 0.0) == 1.5);
    REQUIRE(QTest::qWaitFor([&] { return !voice->texts.empty() && voice->texts[0].rate == 1.5; }, 2000));
    CHECK(voice->texts[0].text.startsWith("text of a column"));  // on from the word
    reader.setOwnSpeed(2);
    CHECK(reader.speed() == 2);
    ReadAloud::setDefaultSpeed(1.25);
    CHECK(reader.speed() == 2);
    reader.setSpeed(0.75);
    CHECK(ReadAloud::defaultSpeed() == 1.25);
    CHECK(reader.ownSpeed() == 0.75);
    reader.setOwnSpeed(std::nullopt);
    CHECK(reader.speed() == 1.25);
    reader.setSpeed(20);
    CHECK(reader.speed() == 3);
    CHECK(ReadAloud::speedName(1.25) == QString("1.25") + QChar(0xD7));
    CHECK(ReadAloud::speedName(2) == QString("2") + QChar(0xD7));

    // another PDF that is read ends this one
    auto second = pdf::Document::open(file);
    ReadAloud other;
    other.setDocument(second.get());
    REQUIRE(other.start(0, 0));
    CHECK(reader.state() == ReadAloud::Off);
    CHECK(other.state() == ReadAloud::Reading);
    voice->say(1);
    CHECK(other.text() == "A");
    // its document goes away
    other.setDocument(nullptr);
    CHECK(!other.isOn());
    CHECK(voice->texts.empty());
}

TEST_CASE("read aloud: a voice that does not tell its words, one that is late, one that fails")
{
    app();
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writePaperPdf(file);
    auto doc = pdf::Document::open(file);
    FakeSpeaker::InTests fake;
    QString failure;
    {
        ReadAloud reader;
        reader.setDocument(doc.get());
        QObject::connect(&reader, &ReadAloud::failed, [&](const QString& message) { failure = message; });
        REQUIRE(reader.startAt(0, QPointF(80, 191)));
        auto* voice = FakeSpeaker::last();
        // it has not begun: after a moment that is shown
        CHECK(!reader.isGettingReady());
        CHECK(QTest::qWaitFor([&] { return reader.isGettingReady(); }, 2000));
        CHECK(reader.state() == ReadAloud::Reading);
        const int id = voice->texts[0].id;
        emit voice->started(id);
        CHECK(!reader.isGettingReady());
        // no word is told: the word is where it must be by now
        CHECK(reader.text() == "All");
        CHECK(QTest::qWaitFor([&] { return reader.text() != "All"; }, 4000));
        const auto next = voice->texts[1];
        emit voice->finished(id);
        emit voice->started(next.id);
        CHECK(reader.text() == "The");
        CHECK(reader.sentence().size() == 3);
        // what is told of a text that is no longer wanted does nothing
        reader.step(1);
        emit voice->word(next.id, 4, 6);
        emit voice->finished(next.id);
        CHECK(reader.text() == "Its");

        // it says nothing any more: asked once more, and then it is told
        ReadAloud::patience = 150;
        const int stops = voice->stops;
        voice->say(1);
        CHECK(QTest::qWaitFor([&] { return voice->stops > stops; }, 1500));
        CHECK(reader.isOn());
        REQUIRE(!voice->texts.empty());
        CHECK(voice->texts[0].text.startsWith("Its last"));
        voice->say(2);  // (it goes on)
        CHECK(reader.text() == "last");
        CHECK(QTest::qWaitFor([&] { return !reader.isOn(); }, 3000));
        ReadAloud::patience = 8000;
        CHECK(failure == "The voice does not answer.");
        REQUIRE(reader.startAt(0, QPointF(80, 191)));

        // the system's voice fails: it is told, and that is all
        emit voice->failed("no voice");
        CHECK(failure == "no voice");
        CHECK(!reader.isOn());
    }

    // another voice than the system's (over the network) fails: the system's goes on from the word
    failure.clear();
    Speaker::maker = [] {
        auto other = std::make_unique<FakeSpeaker>();
        other->systems = false;
        return other;
    };
    ReadAloud second;
    second.setDocument(doc.get());
    QObject::connect(&second, &ReadAloud::failed, [&](const QString& message) { failure = message; });
    REQUIRE(second.startAt(0, QPointF(80, 191)));
    auto* online = FakeSpeaker::last();
    REQUIRE(!online->systems);
    online->say(3);
    CHECK(second.text() == "text");
    emit online->failed("the network is gone");
    CHECK(failure.isEmpty());
    CHECK(second.state() == ReadAloud::Reading);
    auto* own = FakeSpeaker::last();
    REQUIRE(own->systems);
    REQUIRE(!own->texts.empty());
    CHECK(own->texts[0].text.startsWith("text of a column"));
    own->say(2);
    CHECK(second.text() == "of");
}

TEST_CASE("read aloud: the language is told by the letters, and Chinese is said by a few of them")
{
    CHECK(ReadAloud::languageOf("The policy is learned.", true, false).startsWith("en"));
    CHECK(ReadAloud::languageOf(QString::fromUtf8("我们提出了 Transformer 模型。"), false, false).startsWith("zh"));
    CHECK(ReadAloud::languageOf(QString::fromUtf8("これは論文です。"), false, false) == "ja-JP");
    CHECK(ReadAloud::languageOf(QString::fromUtf8("결과는 다음과 같다."), false, false) == "ko-KR");
    const auto text = QString::fromUtf8("我们提出了模型，它 works 很好。");
    const auto words = Speaker::words(text);
    REQUIRE(words.size() > 4);
    int end = 0;
    for (auto [offset, length] : words) {
        CHECK(offset >= end);
        CHECK(length > 0);
        CHECK(length <= 6);
        end = offset + length;
    }
    CHECK(end == text.size());
    CHECK(Speaker::words("one two  three.").size() == 3);
}

TEST_CASE("sound: louder than it is by itself without being cut off, softer, and a WAV that goes there and back")
{
    Sound::Samples voice;
    voice.rate = 24000;
    constexpr double kTurn = 2 * 3.14159265358979323846;
    // a second that is loud, and one that is soft, with some loud samples in its middle
    for (int i = 0; i < 48000; ++i)
        voice.values.push_back((int16_t)std::lround((i < 24000 ? 20000 : i > 36000 && i < 36240 ? 30000 : 3000) * std::sin(i * kTurn * 200 / 24000)));
    auto most = [](const Sound::Samples& s, int from, int to) {
        int m = 0;
        for (int i = from; i < to; ++i)
            m = std::max(m, std::abs((int)s.values[(size_t)i]));
        return m;
    };
    CHECK(Sound::atVolume(voice, 1).values == voice.values);
    const auto half = Sound::atVolume(voice, 0.5);
    CHECK(most(half, 0, 24000) == 10000);
    CHECK(half.values.size() == voice.values.size());
    const auto loud = Sound::atVolume(voice, 3);
    REQUIRE(loud.values.size() == voice.values.size());
    CHECK(loud.rate == 24000);
    CHECK(most(loud, 0, 48000) <= 32001);
    CHECK(most(loud, 2000, 22000) >= 31900);
    CHECK(std::abs(most(loud, 25500, 35000) - 9000) <= 2);  // (the soft one is three times as loud)
    CHECK(std::abs(most(loud, 37500, 48000) - 9000) <= 2);  // (and is again after the loud place)
    // Held down, not cut off: what was a sine is one
    double off = 0;
    for (int i = 2000; i < 22000; ++i)
        off = std::max(off, std::abs(loud.values[(size_t)i] - 32000 * std::sin(i * kTurn * 200 / 24000)));
    CHECK(off < 20);
    // Nowhere does it jump: from one sample to the next as the gain times the sound's own steps at most
    for (int i = 1; i < 48000; ++i) {
        const int step = std::abs(voice.values[(size_t)i] - voice.values[(size_t)i - 1]), now = std::abs(loud.values[(size_t)i] - loud.values[(size_t)i - 1]);
        if (now > 3 * step + 120)
            FAIL_CHECK("a jump at " << i);
    }
    const auto wav = Sound::wavOf(loud);
    const auto back = Sound::samplesOf(wav);
    CHECK(back.rate == 24000);
    CHECK(back.values == loud.values);
    // short ones, and none
    for (size_t n : {0, 1, 2, 100, 500}) {
        Sound::Samples brief{24000, std::vector<int16_t>(n, (int16_t)-32768)};
        const auto out = Sound::atVolume(brief, 2);
        CHECK(out.values.size() == n);
        for (auto v : out.values)
            CHECK(v <= -31990);
    }
}

TEST_CASE("read aloud: how loud, one for the program: heard at once with Google's voice, from the word on with the system's")
{
    app();
    Env env;
    int told = 0;
    QObject::connect(&AppContext::get(), &AppContext::readAloudVolumeChanged, [&] { ++told; });
    CHECK(Speaker::volume() == 1);
    Speaker::setVolume(1.5);
    CHECK(told == 1);
    CHECK(env.config.get("/readAloud/volume", 0.0) == 1.5);
    CHECK(Config(env.config.path()).get("/readAloud/volume", 0.0) == 1.5);
    Speaker::setVolume(2, false);  // (being moved: not written yet)
    CHECK(Speaker::volume() == 2);
    CHECK(Config(env.config.path()).get("/readAloud/volume", 0.0) == 1.5);
    Speaker::setVolume(2);
    CHECK(told == 2);
    CHECK(Config(env.config.path()).get("/readAloud/volume", 0.0) == 2);
    Speaker::setVolume(50);
    CHECK(Speaker::volume() == Speaker::kLoudest);
    Speaker::setVolume(0);
    CHECK(Speaker::volume() == Speaker::kSoftest);
    Speaker::setVolume(1.5);
    {
        FakeSound::InTests sounds;
        GoogleSpeaker::maker = [] { return GoogleSpeaker::Access{}; };
        GoogleSpeaker speaker;
        CHECK(speaker.followsVolume());
        CHECK(Speaker::loudest() == Speaker::kLoudest);
        CHECK(FakeSound::last()->volume == 1.5);
        Speaker::setVolume(2.5);
        CHECK(QTest::qWaitFor([&] { return FakeSound::last()->volume == 2.5; }, 2000));
        GoogleSpeaker::setWanted(false);
#ifndef Q_OS_ANDROID
        CHECK(Speaker::loudest() == 1);
#endif
        GoogleSpeaker::setWanted(true);
        GoogleSpeaker::maker = nullptr;
    }
    FakeSpeaker::InTests fake;
    TempDir tmp;
    writePaperPdf(tmp.path / "paper.pdf");
    auto doc = pdf::Document::open(tmp.path / "paper.pdf");
    ReadAloud reader;
    reader.setDocument(doc.get());
    REQUIRE(reader.startAt(0, QPointF(80, 191)));  // "All the text"
    auto* voice = FakeSpeaker::last();
    CHECK(voice->texts[0].volume == 2.5);
    voice->say(3);
    CHECK(reader.text() == "text");
    Speaker::setVolume(0.8);
    Speaker::setVolume(0.6);
    REQUIRE(QTest::qWaitFor([&] { return !voice->texts.empty() && voice->texts[0].volume == 0.6; }, 2000));
    CHECK(voice->texts[0].text.startsWith("text of a column"));
    CHECK(voice->stops <= 3);  // (once for both)
    // paused within a word: said anew from it, at the volume it has then
    voice->pauses = true;
    voice->say(2);
    reader.pause();
    CHECK(voice->paused);
    Speaker::setVolume(0.9);
    reader.resume();
    CHECK(voice->texts[0].volume == 0.9);
    CHECK(voice->texts[0].text.startsWith("of a column"));
}

TEST_CASE("google's voice: sentences are fetched ahead, their words told by the sound's time, and a step back asks nothing")
{
    app();
    Env env;
    FakeSound::InTests sounds;
    FakeVoices google;
    std::atomic<int64_t> counted{0};
    GoogleSpeaker::maker = [&] { return GoogleSpeaker::Access{[&](int64_t n) { counted += n; return std::string("key"); }, [&](int64_t n) { counted -= n; }, [](auto&) { return false; }}; };
    GoogleSpeaker speaker;
    auto* sound = FakeSound::last();
    REQUIRE(sound);
    QStringList told;
    QObject::connect(&speaker, &Speaker::started, [&](int id) { told << QString("started %1").arg(id); });
    QObject::connect(&speaker, &Speaker::word, [&](int id, int offset, int length) { told << QString("%1:%2+%3").arg(id).arg(offset).arg(length); });
    QObject::connect(&speaker, &Speaker::finished, [&](int id) { told << QString("finished %1").arg(id); });
    QObject::connect(&speaker, &Speaker::failed, [&](const QString& m) { told << "failed " + m; });
    auto comes = [&](const QString& what) { return QTest::qWaitFor([&] { return told.contains(what); }, 5000); };

    speaker.say(1, QString::fromUtf8("Caf\xC3\xA9s & bars."), "en-US", 1.25);
    speaker.say(2, "Two more.", "en-US", 1.25);
    CHECK(told.isEmpty());  // (not at once)
    REQUIRE(comes("1:0+5"));
    CHECK(told == QStringList{"started 1", "1:0+5"});
    REQUIRE(QTest::qWaitFor([&] { return google.count() == 2; }, 5000));
    CHECK(sound->played.size() == 1);
    sound->at = 1.2;
    REQUIRE(comes("1:6+1"));
    sound->at = 2.0;
    REQUIRE(comes("1:8+5"));
    // Paused, the time goes on for nobody
    CHECK(speaker.pause());
    CHECK(sound->paused);
    QTest::qWait(60);
    speaker.resume();
    CHECK_FALSE(sound->paused);
    sound->now = Sound::Over;
    REQUIRE(comes("2:0+3"));
    CHECK(told.mid(4) == QStringList{"finished 1", "started 2", "2:0+3"});
    CHECK(google.bodies[0]["voice"]["name"] == "en-US-Wavenet-F");
    CHECK(google.bodies[0]["audioConfig"]["speakingRate"] == 1.25);
    CHECK(counted == 13 + 4 + 15 + 9 + 15);

    // Back to the first: it is there
    speaker.stop();
    CHECK(sound->now == Sound::Over);
    told.clear();
    speaker.say(3, QString::fromUtf8("Caf\xC3\xA9s & bars."), "en-US", 1.25);
    REQUIRE(comes("started 3"));
    CHECK(google.count() == 2);
    // At another speed it is another sound
    speaker.stop();
    speaker.say(4, "Two more.", "en-US", 2);
    REQUIRE(comes("started 4"));
    CHECK(google.count() == 3);
    // Nothing is told of what was stopped, though it comes
    google.holds = true;
    speaker.stop();
    told.clear();
    speaker.say(5, "Never heard.", "en-US", 1);
    QTest::qWait(60);
    speaker.stop();
    google.holds = false;
    QTest::qWait(150);
    CHECK(told.isEmpty());
}

TEST_CASE("google's voice: a key that is not good any more is asked for anew, once; a limit that is reached is told")
{
    app();
    Env env;
    FakeSound::InTests sounds;
    FakeVoices google;
    google.good = "new";
    std::atomic<int> anew{0};
    std::atomic<int64_t> counted{0};
    std::atomic<bool> full{false};
    GoogleSpeaker::maker = [&] {
        return GoogleSpeaker::Access{[&](int64_t n) {
                                         if (full)
                                             throw Error("Used up for this month.");
                                         counted += n;
                                         return std::string(anew > 0 ? "new" : "old");
                                     },
                                     [&](int64_t n) { counted -= n; },
                                     [&](const std::string& key) {
                                         ++anew;
                                         return key == "old";
                                     }};
    };
    GoogleSpeaker speaker;
    int began = 0;
    QString failure;
    QObject::connect(&speaker, &Speaker::started, [&](int id) { began = id; });
    QObject::connect(&speaker, &Speaker::failed, [&](const QString& m) { failure = m; });
    speaker.say(1, "One.", "en-US", 1);
    REQUIRE(QTest::qWaitFor([&] { return began == 1; }, 5000));
    CHECK(anew == 1);
    CHECK(counted == 4 + 15);  // (once: what Google refused is given back)
    speaker.stop();
    speaker.say(2, "Two.", "en-US", 1);
    REQUIRE(QTest::qWaitFor([&] { return began == 2; }, 5000));
    CHECK(anew == 1);  // (the new one is remembered)
    speaker.stop();
    google.good = "other";
    speaker.say(3, "Three.", "en-US", 1);
    REQUIRE(QTest::qWaitFor([&] { return !failure.isEmpty(); }, 5000));
    CHECK(failure.contains("API key not valid"));
    CHECK_FALSE(failure.contains("new\""));
    failure.clear();
    full = true;
    speaker.say(4, "Four.", "en-US", 1);
    REQUIRE(QTest::qWaitFor([&] { return !failure.isEmpty(); }, 5000));
    CHECK(failure == "Used up for this month.");
    failure.clear();
    speaker.say(5, "Salve.", "la", 1);
    REQUIRE(QTest::qWaitFor([&] { return !failure.isEmpty(); }, 5000));
    CHECK(failure.contains("no voice"));
}

TEST_CASE("google's voice: read with if there is a key and the settings want it, and the voices that were chosen")
{
    app();
    Env env;
    FakeSound::InTests sounds;
    Speaker::systemsMaker = [] { return std::make_unique<FakeSpeaker>(); };
    CHECK(Speaker::shared()->isSystems());  // (no server)
    CHECK_FALSE(GoogleSpeaker::isAvailable());
    GoogleSpeaker::maker = [] { return GoogleSpeaker::Access{}; };
    CHECK_FALSE(Speaker::shared()->isSystems());
    GoogleSpeaker::setWanted(false);
    CHECK(Speaker::shared()->isSystems());
    GoogleSpeaker::setWanted(true);
    CHECK_FALSE(Speaker::shared()->isSystems());
    CHECK(GoogleSpeaker::voiceFor("en-US") == "en-US-Wavenet-F");
    GoogleSpeaker::setVoiceFor("en-US", "en-US-Wavenet-D");
    CHECK(GoogleSpeaker::voiceFor("en-NZ") == "en-US-Wavenet-D");
    CHECK(GoogleSpeaker::voiceFor("zh-CN") == "cmn-CN-Wavenet-A");
    GoogleSpeaker::setVoiceFor("en-US", {});
    CHECK(GoogleSpeaker::voiceFor("en-US") == "en-US-Wavenet-F");
    CHECK(GoogleSpeaker::voiceFor("la").isEmpty());
    // One for English of whatever country
    GoogleSpeaker::setVoiceFor("en", "en-GB-Wavenet-B");
    CHECK(GoogleSpeaker::voiceFor("en-US") == "en-GB-Wavenet-B");
    GoogleSpeaker::setVoiceFor("en", "de-DE-Wavenet-H");  // (written by hand: not one of that language)
    CHECK(GoogleSpeaker::voiceFor("en-US") == "en-US-Wavenet-F");
    const auto languages = GoogleSpeaker::languages();
    CHECK(languages.size() > 35);
    CHECK(languages[0].name == "English");
    CHECK(languages[1].name == "Chinese");
    for (auto& l : languages) {
        CHECK_FALSE(l.name.isEmpty());
        CHECK_FALSE(GoogleSpeaker::voices(l.code).empty());
        CHECK_FALSE(GoogleSpeaker::sampleOf(l.code).isEmpty());
    }
    CHECK(GoogleSpeaker::voices("en")[0].name == "US A, male");
    CHECK(GoogleSpeaker::voices("it")[0].name == "E, female");
    CHECK(GoogleSpeaker::voices("cmn").size() == 7);
    GoogleSpeaker::maker = nullptr;
    Speaker::systemsMaker = nullptr;
}

TEST_CASE("google's voice: with the key of the server that is synced with, which counts for all its devices")
{
    app();
    Env env;
    TempDir dir;
    FakeSound::InTests sounds;
    Speaker::systemsMaker = [] { return std::make_unique<FakeSpeaker>(); };
    test::Ournotesd server(dir.path);
    FakeVoices google;
    auto& config = AppContext::get().config();
    config.upsertTarget(server.target());
    config.setActiveTarget("t");
    int told = 0;
    QObject guard;
    QObject::connect(&AppContext::get(), &AppContext::googleVoicesChanged, &guard, [&] { ++told; });

    GoogleSpeaker::look();
    REQUIRE(QTest::qWaitFor([&] { return told == 1; }, 5000));
    CHECK_FALSE(GoogleSpeaker::isAvailable());
    CHECK(Speaker::shared()->isSystems());
    server.google->setKey("key");
    GoogleSpeaker::look();
    REQUIRE(QTest::qWaitFor([&] { return told == 2; }, 5000));
    CHECK(GoogleSpeaker::isAvailable());

    auto speaker = Speaker::shared();
    REQUIRE_FALSE(speaker->isSystems());
    int began = 0;
    QString failure;
    QObject::connect(speaker.get(), &Speaker::started, &guard, [&](int id) { began = id; });
    QObject::connect(speaker.get(), &Speaker::failed, &guard, [&](const QString& m) { failure = m; });
    auto reads = [&](int id, const QString& text) {
        failure.clear();
        speaker->stop();
        speaker->say(id, text, "en-US", 1);
        REQUIRE(QTest::qWaitFor([&] { return began == id || !failure.isEmpty(); }, 5000));
        return began == id;
    };
    CHECK(reads(1, "One."));
    CHECK(server.google->used(sync::GoogleUse::Speech) == 4 + 15);
    CHECK(server.google->used(sync::GoogleUse::Translate) == 0);
    // Another key, given to the server by another device: this one goes on with it by itself
    google.good = "another";
    server.google->setKey("another");
    CHECK(reads(2, "Two."));
    CHECK(google.keys.back() == "another");
    CHECK(server.google->used(sync::GoogleUse::Speech) == 2 * (4 + 15));
    // The month's are used up
    server.google->setLimit(sync::GoogleUse::Speech, 40);
    CHECK_FALSE(reads(3, "Three."));
    CHECK(failure.contains("40"));
    CHECK(server.google->used(sync::GoogleUse::Speech) == 2 * (4 + 15));
    server.google->setLimit(sync::GoogleUse::Speech, 4000);
    // One that Google does not take is not counted
    google.good = "yet another";
    CHECK_FALSE(reads(4, "Four."));
    CHECK(failure.contains("API key not valid"));
    CHECK(server.google->used(sync::GoogleUse::Speech) == 2 * (4 + 15));
    // None any more
    server.google->setKey("");
    CHECK_FALSE(reads(5, "Five."));
    CHECK(failure.contains("no key"));
    REQUIRE(QTest::qWaitFor([&] { return told == 3; }, 5000));
    CHECK_FALSE(GoogleSpeaker::isAvailable());
    // Signed out: nothing is asked of that server any more
    CHECK_FALSE(speaker->isStale());
    config.removeTarget("t");
    CHECK(speaker->isStale());
    CHECK_FALSE(GoogleSpeaker::isAvailable());
    Speaker::systemsMaker = nullptr;
}

TEST_CASE("preferences: with which voice PDFs are read aloud, and a few words to hear it by")
{
    app();
    Env env;
    FakeSound::InTests sounds;
    {
        PreferencesDialog none(nullptr);
        auto* with = none.findChild<QComboBox*>("readAloudVoice");
        REQUIRE(with);
        CHECK(with->currentIndex() == 0);
        CHECK(with->itemText(1).contains("once your server has a key"));
        CHECK(none.findChild<QComboBox*>("readAloudVoices")->isHidden());
    }
    FakeVoices google;
    GoogleSpeaker::maker = [] { return GoogleSpeaker::Access{[](int64_t) { return std::string("key"); }, [](int64_t) {}, [](auto&) { return false; }}; };
    PreferencesDialog dialog(nullptr);
    auto* with = dialog.findChild<QComboBox*>("readAloudVoice");
    auto* language = dialog.findChild<QComboBox*>("readAloudLanguage");
    auto* voice = dialog.findChild<QComboBox*>("readAloudVoices");
    auto* hear = dialog.findChild<QToolButton*>("readAloudTry");
    REQUIRE((with && language && voice && hear));
    CHECK(with->currentIndex() == 1);
    CHECK_FALSE(voice->isHidden());
    CHECK(voice->currentText() == "US F, female");
    voice->setCurrentIndex(voice->findText("UK B, male"));
    emit voice->activated(voice->currentIndex());
    CHECK(GoogleSpeaker::voiceFor("en-US") == "en-GB-Wavenet-B");
    REQUIRE(QTest::qWaitFor([&] { return FakeSound::last() && FakeSound::last()->played.size() == 1; }, 5000));
    CHECK(google.bodies.back()["voice"]["name"] == "en-GB-Wavenet-B");
    CHECK(hear->toolTip() == "Stop");
    FakeSound::last()->now = Sound::Over;
    REQUIRE(QTest::qWaitFor([&] { return hear->toolTip() == "Hear this voice"; }, 5000));
    language->setCurrentIndex(language->findText("Chinese"));
    CHECK(voice->count() == 7);
    CHECK(voice->currentText() == "Mainland A, female");
    with->setCurrentIndex(0);
    CHECK_FALSE(GoogleSpeaker::isWanted());
    CHECK(voice->isHidden());
}

TEST_CASE("preferences: closed while a voice is heard, being fetched or speaking")
{
    app();
    Env env;
    FakeSound::InTests sounds;
    FakeVoices google;
    GoogleSpeaker::maker = [] { return GoogleSpeaker::Access{[](int64_t) { return std::string("key"); }, [](int64_t) {}, [](auto&) { return false; }}; };
    for (const bool speaking : {false, true}) {
        CAPTURE(speaking);
        google.holds = !speaking;
        SyncController controller;
        auto dialog = std::make_unique<PreferencesDialog>(&controller);
        dialog->show();
        auto* hear = dialog->findChild<QToolButton*>("readAloudTry");
        REQUIRE(hear);
        hear->click();
        CHECK(hear->toolTip() == "Stop");
        if (speaking)
            REQUIRE(QTest::qWaitFor([&] { return FakeSound::last() && FakeSound::last()->played.size() == 1; }, 5000));
        auto* sample = dialog->findChild<VoiceTrial*>();
        REQUIRE(sample);
        // (nothing of a window that is going away is told: its parts are gone by then)
        int told = 0;
        QObject::connect(sample, &VoiceTrial::changed, qApp, [&] { ++told; });
        dialog->close();
        dialog.reset();
        CHECK(told == 0);
        CHECK(FakeSound::last() == nullptr);
        google.holds = false;
        QTest::qWait(50);
    }
}

TEST_CASE("sound: the samples of a WAV file, and files that are none")
{
    struct Open : Sound {  // (what they share)
        using Sound::samplesOf;
        using Sound::Samples;
    };
    auto number = [](uint32_t n, int bytes) {
        std::string s;
        for (; bytes > 0; --bytes, n >>= 8)
            s += (char)(n & 0xFF);
        return s;
    };
    auto wav = [&](int channels, int bits, const std::string& data) {
        const auto format = number(1, 2) + number((uint32_t)channels, 2) + number(24000, 4) + number(24000u * (uint32_t)channels * 2, 4) + number((uint32_t)channels * 2, 2) + number((uint32_t)bits, 2);
        return "RIFF" + number(0, 4) + "WAVE" + "LIST" + number(3, 4) + "abc" + '\0' + "fmt " + number(16, 4) + format + "data" + number((uint32_t)data.size(), 4) + data;
    };
    auto one = Open::samplesOf(wav(1, 16, number(5, 2) + number(0xFFFF, 2)));
    CHECK(one.rate == 24000);
    CHECK(one.values == std::vector<int16_t>{5, -1});
    CHECK(Open::samplesOf(wav(2, 16, number(5, 2) + number(7, 2) + number(6, 2) + number(8, 2))).values == std::vector<int16_t>{5, 6});
    CHECK(Open::samplesOf(wav(1, 8, "abcd")).values.empty());
    CHECK(Open::samplesOf(wav(1, 16, "")).rate == 0);
    CHECK(Open::samplesOf("RIFFxxxxWAVEdata\xFF\xFF\xFF\x7F").values.empty());
    CHECK(Open::samplesOf("").values.empty());
}

TEST_CASE("reader: a PDF is read aloud with the mouse and the keys, and the page goes along")
{
    app();
    Env env;
    FakeSpeaker::InTests fake;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writePaperPdf(file);
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "A Paper to Be Read Aloud"}});
    auto key = qs(jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key"));
    const auto snapshots = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR");
    {
        ReaderTab tab(env.lib, key);
        tab.resize(1500, 700);
        tab.show();
        QTest::qWait(50);
        auto* view = tab.view();
        auto* reader = view->readAloud();
        auto* bar = tab.findChild<ReadAloudBar*>("readAloudBar");
        REQUIRE(bar);
        CHECK(!bar->isVisible());
        auto* button = tab.findChild<QAction*>("readAloud");
        REQUIRE(button);
        int along = 0;
        QObject::connect(&tab, &ReaderTab::readAlong, [&] { ++along; });

        // the button in the toolbar: from the first sentence in sight on
        view->goToPage(0);
        button->trigger();
        CHECK(button->isChecked());
        CHECK(reader->state() == ReadAloud::Reading);
        CHECK(bar->isVisible());
        CHECK(view->viewport()->rect().contains(bar->geometry()));
        CHECK(reader->text() == "A");
        auto* voice = FakeSpeaker::last();
        REQUIRE(voice);
        voice->say(15);
        CHECK(along > 0);
        QTest::qWait(30);
        if (!snapshots.isEmpty()) {
            view->grab().save(snapshots + "/read-aloud.png");
            tab.grab().save(snapshots + "/read-aloud-tab.png");
        }
        // the word is marked: the page there is another colour than without
        const auto word = view->pageToViewport(0, reader->word()[0].box.center()).toPoint();
        auto around = [&] {
            const auto image = view->viewport()->grab(QRect(word - QPoint(3, 3), QSize(7, 7))).toImage();
            int blue = 0;
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x)
                    blue += qBlue(image.pixel(x, y)) - qRed(image.pixel(x, y)) > 25;
            return blue;
        };
        CHECK(around() > 10);

        // Space pauses and goes on; it does not turn the page meanwhile
        view->setFocus();
        const int at = view->verticalScrollBar()->value();
        QTest::keyClick(view, Qt::Key_Space);
        CHECK(reader->state() == ReadAloud::Paused);
        CHECK(view->verticalScrollBar()->value() == at);
        auto* play = bar->findChild<QToolButton*>("readAloudPlay");
        play->click();
        CHECK(reader->state() == ReadAloud::Reading);
        bar->findChild<QToolButton*>("readAloudOn")->click();
        CHECK(reader->state() == ReadAloud::Reading);

        // a click on a word: on from there; also when it was paused, and on a highlight
        auto click = [&](int page, QPointF where) { QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, view->pageToViewport(page, where).toPoint()); };
        QTest::keyClick(view, Qt::Key_Space);
        click(0, {330, 159});  // "for more."
        CHECK(reader->text() == "for");
        CHECK(reader->state() == ReadAloud::Reading);
        env.library.createItem(env.lib, Json{{"itemType", "annotation"},
                                             {"parentItem", ss(key)},
                                             {"annotationType", "highlight"},
                                             {"annotationText", "All the text"},
                                             {"annotationColor", "#ffd400"},
                                             {"annotationSortIndex", "00000|000200|00186"},
                                             {"annotationPosition", {{"pageIndex", 0}, {"rects", Json::array({{72, 595, 280, 608}})}}}});
        CHECK(QTest::qWaitFor([&] {  // (until the reader has it)
            click(0, {80, 191});
            return !view->selectedAnnotation().isEmpty();
        }));
        CHECK(reader->text() == "All");
        click(0, {80, 191});
        CHECK(!view->commentBubble()->isEditing());
        // on the margin: nothing
        click(0, {30, 500});
        CHECK(reader->text() == "All");

        // the page goes along with the voice, until it is scrolled away from it
        while (reader->word().empty() || reader->word()[0].page != 1)
            REQUIRE(voice->next());
        auto inSight = [&] {
            const auto place = reader->word().at(0);
            return QRectF(view->viewport()->rect()).contains(view->pageToViewport(place.page, place.box.center()));
        };
        CHECK(QTest::qWaitFor(inSight, 2000));
        QTest::qWait(400);
        view->verticalScrollBar()->setValue(0);
        CHECK(!inSight());
        voice->say(3);
        QTest::qWait(100);
        CHECK(view->verticalScrollBar()->value() == 0);
        // the bar's buttons bring it back
        bar->findChild<QToolButton*>("readAloudOn")->click();
        CHECK(QTest::qWaitFor(inSight, 2000));
        QTest::qWait(400);

        // zoomed in, a word at the side comes into sight as well
        view->setZoom(4);
        click(0, {-1, -1});
        REQUIRE(reader->startAt(0, {330, 135}));
        view->verticalScrollBar()->setValue(0);
        view->horizontalScrollBar()->setValue(0);
        bar->findChild<QToolButton*>("readAloudBack")->click();
        bar->findChild<QToolButton*>("readAloudOn")->click();
        CHECK(QTest::qWaitFor(inSight, 2000));
        QTest::qWait(400);
        // so far that its column does not fit: the word stays in the middle, and the page glides, never jumps
        auto off = [&] {  // from the middle, or as near to it as the edges of the document let it be
            const auto place = reader->word().at(0);
            const QPointF to = view->pageToViewport(place.page, place.box.center()) - QPointF(view->viewport()->width() / 2.0, bar->y() / 2.0);
            auto one = [](double way, QScrollBar* b) { return way > 0 ? std::min(way, double(b->maximum() - b->value())) : std::max(way, double(b->minimum() - b->value())); };
            return std::hypot(one(to.x(), view->horizontalScrollBar()), one(to.y(), view->verticalScrollBar()));
        };
        const auto column = reader->column();
        REQUIRE(column.page == 0);
        const double wide = view->viewport()->width();
        CHECK(column.box.width() > 150);
        CHECK(column.box.width() < 300);  // (half the page: the paper has two)
        while (view->pageToViewport(0, column.box.topRight()).x() - view->pageToViewport(0, column.box.topLeft()).x() < 1.5 * wide)
            view->setZoom(view->zoom() * 1.25);
        bar->findChild<QToolButton*>("readAloudBack")->click();
        CHECK(QTest::qWaitFor([&] { return off() < 3; }, 3000));
        double most = 0;
        QPointF last(view->horizontalScrollBar()->value(), view->verticalScrollBar()->value());
        const QPointF began = last;
        for (int i = 0; i < 12; ++i) {
            voice->say(1);
            for (int k = 0; k < 6; ++k) {
                QTest::qWait(16);
                const QPointF now(view->horizontalScrollBar()->value(), view->verticalScrollBar()->value());
                most = std::max(most, std::hypot(now.x() - last.x(), now.y() - last.y()));
                last = now;
            }
        }
        CHECK(QTest::qWaitFor([&] { return off() < 3; }, 3000));
        CHECK(last != began);
        CHECK(most < view->viewport()->width() * 0.5);
        // moved by hand it stays for a while, and is in the middle again after that
        view->verticalScrollBar()->setValue(view->verticalScrollBar()->value() - 60);
        const int stays = view->verticalScrollBar()->value();
        voice->say(1);
        QTest::qWait(150);
        CHECK(view->verticalScrollBar()->value() == stays);
        QTest::qWait(2500);
        voice->say(1);
        CHECK(QTest::qWaitFor([&] { return off() < 3; }, 3000));
        // a column that fits both ways is not moved while its words are said
        const double all = std::min(wide / column.box.width(), bar->y() / column.box.height()) * 0.8;
        view->setZoom(view->zoom() * all * column.box.width() / (view->pageToViewport(0, column.box.topRight()).x() - view->pageToViewport(0, column.box.topLeft()).x()));
        bar->findChild<QToolButton*>("readAloudBack")->click();
        QTest::qWait(1200);
        CHECK(inSight());
        const QPointF rests(view->horizontalScrollBar()->value(), view->verticalScrollBar()->value());
        for (int i = 0; i < 6 && reader->column().box == column.box; ++i) {
            voice->say(1);
            QTest::qWait(60);
            CHECK(QPointF(view->horizontalScrollBar()->value(), view->verticalScrollBar()->value()) == rests);
        }
        view->fitWidth();

        // selected text: from its first word on
        reader->stop();
        CHECK(!bar->isVisible());
        CHECK(!button->isChecked());
        view->goToPage(0);
        drag(view->viewport(), view->pageToViewport(0, {106, 179}), view->pageToViewport(0, {200, 179}));
        REQUIRE(view->hasTextSelection());
        QTest::keyClick(view, Qt::Key_R);
        CHECK(reader->isOn());
        CHECK(!view->hasTextSelection());
        CHECK(voice->texts[0].text.startsWith("while"));  // (the citation is not read)
        // with a tool in hand Esc puts that down, and it is read on; R ends it with any tool
        for (auto [key, tool] : {std::pair{Qt::Key_2, ReaderTool::Highlight}, {Qt::Key_3, ReaderTool::Underline}, {Qt::Key_7, ReaderTool::Ink}}) {
            QTest::keyClick(view, key);
            REQUIRE(view->tool() == tool);
            CHECK(reader->isOn());
            QTest::keyClick(view, Qt::Key_Escape);
            CHECK(view->tool() == ReaderTool::Select);
            CHECK(reader->isOn());
            CHECK(reader->text() == "while");
        }
        QTest::keyClick(view, Qt::Key_2);
        QTest::keyClick(view, Qt::Key_R);
        CHECK(!reader->isOn());
        CHECK(view->tool() == ReaderTool::Highlight);
        QTest::keyClick(view, Qt::Key_R);
        CHECK(reader->isOn());
        QTest::keyClick(view, Qt::Key_Escape);
        CHECK(reader->isOn());
        // so is a translation closed first
        {
            FakeTranslator google;
            drag(view->viewport(), view->pageToViewport(0, {106, 179}), view->pageToViewport(0, {200, 179}));
            REQUIRE(view->hasTextSelection());
            QTest::keyClick(view, Qt::Key_T);
            auto* popup = view->translationPopup();
            REQUIRE(QTest::qWaitFor([&] { return popup->isVisible() && !popup->busy(); }, 5000));
            CHECK(reader->isOn());
            QTest::keyClick(view, Qt::Key_Escape);
            CHECK(!popup->isVisible());
            CHECK(reader->isOn());
        }
        // Esc ends it, and a click is a click again
        QTest::keyClick(view, Qt::Key_Escape);
        CHECK(!reader->isOn());
        click(0, {330, 159});
        CHECK(!reader->isOn());
        // on where it was ended
        QTest::keyClick(view, Qt::Key_R);
        CHECK(reader->text() == "while");
        QTest::keyClick(view, Qt::Key_R);
        CHECK(!reader->isOn());

        // the page's menu
        QString chosen;
        QTimer::singleShot(100, [&] {
            if (auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget()))
                for (auto* a : menu->actions())
                    if (a->objectName() == "readAloudFromHere") {
                        chosen = a->text();
                        a->trigger();
                    }
            while (auto* popup = QApplication::activePopupWidget())
                popup->close();
        });
        const auto place = view->pageToViewport(0, {330, 135}).toPoint();
        QContextMenuEvent menu(QContextMenuEvent::Mouse, place, view->viewport()->mapToGlobal(place));
        QApplication::sendEvent(view->viewport(), &menu);
        CHECK(chosen == "Read Aloud from Here");
        CHECK(reader->text() == "The");
        CHECK(reader->isOn());

        // the speed of this PDF, in the bar's menu
        auto* speeds = bar->findChild<QToolButton*>("readAloudSpeed")->menu();
        emit speeds->aboutToShow();
        auto entry = [&](const QString& text) -> QAction* {
            for (auto* a : speeds->actions())
                if (a->text() == text)
                    return a;
            return nullptr;
        };
        REQUIRE(entry("For This PDF Only"));
        CHECK(entry(ReadAloud::speedName(1))->isChecked());
        entry("For This PDF Only")->trigger();
        entry(ReadAloud::speedName(2))->trigger();
        CHECK(reader->speed() == 2);
        CHECK(ReadAloud::defaultSpeed() == 1);
        CHECK(bar->findChild<QToolButton*>("readAloudSpeed")->text() == ReadAloud::speedName(2));

        // how loud: of every PDF
        auto* louder = bar->findChild<QToolButton*>("readAloudVolume")->menu();
        REQUIRE(louder);
        louder->popup(bar->mapToGlobal(QPoint(0, 40)));
        QTest::qWait(50);
        auto* slider = louder->findChild<QSlider*>("volume");
        REQUIRE(slider);
        CHECK(slider->isVisible());
        CHECK(slider->maximum() == 20);  // (the system's voice: not louder than it is)
        CHECK(slider->value() == 20);
        if (!snapshots.isEmpty())
            louder->grab().save(snapshots + "/read-aloud-volume.png");
        slider->setValue(12);
        CHECK(Speaker::volume() == doctest::Approx(0.6));
        CHECK(louder->findChild<QLabel*>("volumeSaid")->text() == "60%");
        CHECK(reader->isOn());
        CHECK(QTest::qWaitFor([&] { return !FakeSpeaker::last()->texts.empty() && FakeSpeaker::last()->texts[0].volume == doctest::Approx(0.6); }, 2000));
        louder->close();
        Speaker::setVolume(1);
    }  // (closed while it reads)
    CHECK(!FakeSpeaker::last());
    {
        ReaderTab tab(env.lib, key);
        CHECK(tab.view()->readAloud()->ownSpeed() == 2);
        // the file is replaced meanwhile
        tab.resize(1000, 700);
        tab.show();
        QTest::qWait(50);
        REQUIRE(tab.view()->readAloud()->start(0, 0));
        tab.view()->reopen(file);
        CHECK(!tab.view()->readAloud()->isOn());
        REQUIRE(tab.view()->readAloud()->start(0, 0));
        CHECK_THROWS(tab.view()->reopen(tmp.path / "none.pdf"));
        CHECK(tab.view()->readAloud()->start(0, 0));
        // dark pages
        tab.view()->setDarkPages(true);
        FakeSpeaker::last()->say(12);
        QTest::qWaitFor([&] { return tab.view()->isSharp(); }, 3000);
        QTest::qWait(400);
        if (!snapshots.isEmpty())
            tab.view()->grab().save(snapshots + "/read-aloud-dark.png");
        // no voice: said in a window, with what to do about it
        emit FakeSpeaker::last()->failed("There is no voice. sudo apt install one");
        auto* box = tab.findChild<QMessageBox*>();
        REQUIRE(box);
        CHECK(box->text().contains("apt install"));
        CHECK(!tab.view()->readAloud()->isOn());
        box->close();
    }
}

TEST_CASE("preferences: how fast PDFs are read aloud")
{
    app();
    Env env;
    SyncController sync;
    PreferencesDialog preferences(&sync);
    auto* box = preferences.findChild<QComboBox*>("readAloudSpeed");
    REQUIRE(box);
    CHECK(box->currentText() == ReadAloud::speedName(1));
    ReadAloud reader;
    int told = 0;
    QObject::connect(&reader, &ReadAloud::speedChanged, [&] { ++told; });
    box->setCurrentText(ReadAloud::speedName(1.5));
    CHECK(reader.speed() == 1.5);
    CHECK(told == 1);
}

TEST_CASE("preferences: how loud PDFs are read aloud, as far as the voice that is chosen gets")
{
    app();
    Env env;
    FakeSound::InTests sounds;
    GoogleSpeaker::maker = [] { return GoogleSpeaker::Access{[](int64_t) { return std::string("key"); }, [](int64_t) {}, [](auto&) { return false; }}; };
    SyncController sync;
    PreferencesDialog preferences(&sync);
    auto* slider = preferences.findChild<QSlider*>("volume");
    auto* said = preferences.findChild<QLabel*>("volumeSaid");
    auto* with = preferences.findChild<QComboBox*>("readAloudVoice");
    REQUIRE((slider && said && with));
    CHECK(said->text() == "100%");
    CHECK(slider->maximum() == 60);
    slider->setValue(45);
    CHECK(said->text() == "225%");
    CHECK(Speaker::volume() == 2.25);
    CHECK(Config(env.config.path()).get("/readAloud/volume", 0.0) == 2.25);
    with->setCurrentIndex(0);  // the system's own: at its loudest; what was chosen is kept for Google's
    CHECK(slider->maximum() == 20);
    CHECK(said->text() == "100%");
    CHECK(Speaker::volume() == 2.25);
    with->setCurrentIndex(1);
    CHECK(slider->value() == 45);
    CHECK(said->text() == "225%");
    GoogleSpeaker::maker = nullptr;
}

extern const unsigned char on_tex_commands[];
extern const std::size_t on_tex_commands_size;

TEST_CASE("formulas: what the check without drawing knows is what is drawn")
{
    auto check = [](const std::string& tex) {
        auto p = formulaProblems("<p><span class=\"math\">$" + htmlEscape(tex) + "$</span></p>");
        return p.empty() ? std::string() : p[0];
    };
    auto drawn = [](const std::string& tex) { return renderMath(QString::fromStdString(tex), true, 16, Qt::black, 1); };
    // (a command that it does not know is drawn as its name in red, in a formula that is black)
    auto red = [](const MathImage& m) {
        for (int y = 0; y < m.image.height(); ++y)
            for (int x = 0; x < m.image.width(); ++x)
                if (auto c = m.image.pixelColor(x, y); c.alpha() > 100 && c.red() > 120 && c.green() < 60 && c.blue() < 60)
                    return true;
        return false;
    };
    for (auto tex : {"x^2", "\\frac{a}{b}", "\\begin{aligned} a &= b \\\\ c &= d \\end{aligned}", "\\begin{cases} a & b \\\\ c & d \\end{cases}",
                     "\\left( \\frac{a}{b} \\right)", "\\mathbb{E}_{x \\sim p}[f(x)]", "\\operatorname{softmax}(z)", "\\lVert x \\rVert_2", "\\boldsymbol{x}",
                     "\\underbrace{a}_{b}", "\\text{if } x", "\\begin{bmatrix} 1 & 2 \\end{bmatrix}", "a &= b \\\\ &= c",
                     "\\begin{align*} a &= b \\nonumber \\\\[6pt] &= c \\\\[2\\jot] &= d \\end{align*}", "\\begin{equation} a \\label{x} \\end{equation}",
                     "\\begin{gather*} a \\\\ b \\end{gather*}", "\\begin{flalign*} a &= b \\end{flalign*}"}) {
        CAPTURE(tex);
        CHECK(check(tex).empty());
        CHECK(drawn(tex).ok);
        CHECK_FALSE(red(drawn(tex)));
    }
    for (auto tex : {"\\bm{x}", "\\nosuchthing", "\\begin{nosuch*} a \\end{nosuch*}", "\\mathbbm{1}", "a \\coloneqq b", "\\frac{a}{b"}) {
        CAPTURE(tex);
        CHECK_FALSE(check(tex).empty());
        CHECK((!drawn(tex).ok || red(drawn(tex))));
    }
    // each command of the list is one that is known (some want something after them, and say that)
    const std::string all((const char*)on_tex_commands, on_tex_commands_size);
    int count = 0;
    for (auto& name : split(all.substr(0, all.find('\n')), ' ')) {
        auto m = drawn("\\" + name + "{a}{b}{c}");
        INFO(name, ": ", m.error.toStdString());
        static const std::set<std::string> coloured = {"color", "textcolor", "red", "begin", "end", "right"};  // (or want more than this)
        if (m.ok && !coloured.count(name))
            CHECK_FALSE(red(m));
        ++count;
    }
    CHECK(count > 900);
}

TEST_CASE("a link clicked in another program goes to the OurNotes that is open")
{
    TempDir dir;
    const QString link = "ournotes://item/zotero-user-1/ABCD2345?page=3";
    CHECK(LinkHandler::isLink(link));
    for (auto other : {"https://example.org", "ournotes://login?server=x", "/home/me/a.pdf", "ournotes:", ""})
        CHECK_FALSE(LinkHandler::isLink(other));
    CHECK_FALSE(LinkHandler::handOver({link}, dir.path / "data"));  // none is open
    LinkHandler open(dir.path / "data");
    QStringList came;
    QObject::connect(&open, &LinkHandler::opened, [&](const QUrl& url) { came << url.toString(QUrl::FullyEncoded); });
    // from another program (here another thread: it waits for the answer)
    auto handOver = [&](const QStringList& links, const fs::path& data) {
        std::atomic<int> took{-1};
        std::thread t([&] { took = LinkHandler::handOver(links, data); });
        for (int i = 0; i < 500 && took < 0; ++i)
            QTest::qWait(10);
        t.join();
        QTest::qWait(20);
        return took == 1;
    };
    CHECK(handOver({link}, dir.path / "data"));
    CHECK(came == QStringList{link});
    CHECK_FALSE(handOver({link}, dir.path / "another"));  // (another library's)
    CHECK(handOver({link, "https://example.org", link}, dir.path / "data"));
    CHECK(came.size() == 3);  // (what is no link is passed over)
    {
        LinkHandler second(dir.path / "data");  // a second window of the same library leaves them to the first
        CHECK(handOver({link}, dir.path / "data"));
        CHECK(came.size() == 4);
    }
    CHECK(handOver({link}, dir.path / "data"));
    CHECK(came.size() == 5);
}

// --- some of a formula ----------------------------------------------------------------------------

namespace {

struct FormulaNote {
    Env env;
    NoteEditor editor;
    NoteTextEdit* edit = nullptr;
    explicit FormulaNote(const QString& html, int width = 700)
    {
        editor.resize(width, 460);
        editor.show();
        editor.setNote(env.lib, qs(jstr(env.library.createNote(env.lib, ss(html)), "key")));
        edit = editor.findChild<NoteTextEdit*>();
        edit->setFocus();
        QApplication::processEvents();
    }
    static QString inLine(const QString& latex) { return "<span class=\"math\">$" + latex.toHtmlEscaped() + "$</span>"; }
    std::vector<int> formulas() const
    {
        std::vector<int> out;
        for (auto block = edit->document()->begin(); block.isValid(); block = block.next())
            for (auto it = block.begin(); !it.atEnd(); ++it)
                if (it.fragment().charFormat().isImageFormat())
                    out.push_back(it.fragment().position());
        return out;
    }
    QString latex(int i = 0) const
    {
        QString out;
        QTextCursor c(edit->document());
        c.setPosition(formulas().at(size_t(i)) + 1);
        parseMathResourceName(c.charFormat().toImageFormat().name(), &out, nullptr);
        return out;
    }
    // The middle of a part of the i-th formula, given by its LaTeX there
    QPoint at(const QString& sign, int i = 0, double across = 0.5) const
    {
        const int pos = formulas().at(size_t(i));
        bool display = false;
        QString all;
        QTextCursor c(edit->document());
        c.setPosition(pos + 1);
        parseMathResourceName(c.charFormat().toImageFormat().name(), &all, &display);
        const qreal size = QFontInfo(edit->font()).pixelSize() * 1.2, dpr = edit->devicePixelRatioF();
        MathParts parts(all);
        REQUIRE(parts.locate(display, size, dpr));
        const int from = int(all.indexOf(sign));
        REQUIRE(from >= 0);
        const auto rects = parts.rects({from, from + int(sign.size())});
        REQUIRE(!rects.empty());
        edit->grab();  // (where it is drawn is known then to the pixel)
        const auto place = edit->formulaRect(pos);
        const auto& r = rects.front();
        return QPointF(place.left() + r.left() + r.width() * across, place.top() + r.center().y()).toPoint();
    }
    void drag(QPoint from, QPoint to, Qt::KeyboardModifiers with = {})
    {
        QTest::mousePress(edit->viewport(), Qt::LeftButton, with, from);
        for (int i = 1; i <= 6; ++i) {
            const auto here = from + (to - from) * i / 6;
            QMouseEvent move(QEvent::MouseMove, here, edit->viewport()->mapToGlobal(here), Qt::NoButton, Qt::LeftButton, with);
            QApplication::sendEvent(edit->viewport(), &move);
        }
        QTest::mouseRelease(edit->viewport(), Qt::LeftButton, with, to);
    }
    QString copied()
    {
        edit->copy();
        return QApplication::clipboard()->text();
    }
    void choose(const char* action)
    {
        for (auto* a : editor.findChildren<QAction*>())
            if (a->text() == action)
                return a->trigger();
        FAIL("no such action");
    }
};

} // namespace

TEST_CASE("a formula's parts: any two points of it take LaTeX that is whole, the same both ways, and it can be coloured and taken out")
{
    app();
    const QStringList formulas{
        "E = m c^2", "\\mathbb{E}[x_0 \\mid x_t] = \\frac{x_t + \\sigma_t^2 \\nabla \\log p_t(x_t)}{\\alpha_t}", "\\begin{aligned} a &= b + c \\\\ &= \\frac{d}{e} \\end{aligned}",
        "\\sum_{i=1}^{n} \\left( x_i - \\bar{x} \\right)^2", "\\sqrt{a + \\sqrt[3]{b}} + f'(x)", "A = \\begin{pmatrix} 1 & 2 \\\\ 3 & 4 \\end{pmatrix} v",
        "f(x) = \\begin{cases} x^2 & x > 0 \\\\ 0 & \\text{otherwise} \\end{cases}", "\\underbrace{a + b}_{\\text{noise}} + \\overline{x + y}", "\\textcolor{red}{a + b} + c",
        "{\\color{red} a + b} + \\color{blue} c + d", "\\int_0^\\infty e^{-x^2} dx = \\frac{\\sqrt{\\pi}}{2}", "a \\over b + c", "\\hat{\\epsilon}_\\theta(x_t, t) \\approx 10^{-3}",
        "x &= y + 1 \\\\ z &= 2", "\\frac12 + x^\\alpha_\\beta y_\\mathrm{max}", "\\colorbox{yellow}{x + y} + \\fcolorbox{red}{yellow}{z}", "\\overset{d}{=} \\stackrel{?}{\\to} \\xrightarrow{n \\to \\infty} \\Big\\{ a \\Big\\}",
        "\\displaystyle \\sum\\limits_{k} a_k, \\quad k \\in \\{1, \\dots, n\\}"};
    QRandomGenerator random(7);
    int tried = 0;
    for (auto& tex : formulas) {
        CAPTURE(ss(tex));
        const auto m = renderMath(tex, true, 40, Qt::black, 1);
        REQUIRE(m.ok);
        MathParts parts(tex);
        REQUIRE(parts.locate(true, 40, 1));
        const auto signs = mathSigns(tex, true, 40, 1).size();
        const auto whole = parts.between(std::nullopt, std::nullopt);
        REQUIRE(whole);
        CHECK(parts.whole(*whole));
        const auto red = parts.colored(*whole, "red");
        CHECK(mathSigns(red.latex, true, 40, 1).size() == signs);
        const auto none = MathParts(red.latex).colored(red.part, "");
        CHECK_FALSE(none.latex.contains("textcolor"));
        for (int i = 0; i < 60; ++i) {
            auto point = [&] { return QPointF(random.bounded(int(m.width) + 20) - 10, random.bounded(int(m.ascent + m.descent) + 10) - 5); };
            const auto a = point(), b = point();
            const auto part = parts.between(a, b), back = parts.between(b, a);
            REQUIRE(part.has_value() == back.has_value());
            if (!part)
                continue;
            ++tried;
            CHECK(*part == *back);
            const auto taken = parts.copied(*part), rest = parts.without(*part);
            INFO("part: ", ss(taken));
            CHECK(renderMath(taken, true, 40, Qt::black, 1).ok);
            if (!parts.whole(*part) && !mathSigns(rest, true, 40, 1).empty())
                CHECK(renderMath(rest, true, 40, Qt::black, 1).ok);
            const auto blue = parts.colored(*part, "blue");
            INFO("coloured: ", ss(blue.latex));
            CHECK(mathSigns(blue.latex, true, 40, 1).size() == signs);
            CHECK(!parts.rects(*part).empty());
            const auto again = parts.around(part->from, part->to);
            REQUIRE(again);
            CHECK(*again == *part);
        }
    }
    CHECK(tried > 500);
    // \operatorname*: its name upright, without the star
    CHECK(mathSigns("\\operatorname*{arg\\,max}_{x} f", true, 40, 1).size() == mathSigns("\\operatorname{arg\\,max}_{x} f", true, 40, 1).size());
    CHECK(measureMath("\\operatorname*{arg\\,max} f", true, 40, 1).width == doctest::Approx(measureMath("\\operatorname{arg\\,max} f", true, 40, 1).width).epsilon(0.05));
    // a colour from an operator on, or up to one, moves nothing
    auto wide = [](const char* tex) { return measureMath(tex, true, 40, 1).width; };
    for (auto [plain, one, other] : {std::tuple("m(x) - u", "m(x) \\textcolor{blue}{- u}", "\\textcolor{blue}{m(x) -} u"), {"a + b \\cdot c", "a \\textcolor{red}{+ b} \\cdot c", "a + \\textcolor{red}{b \\cdot} c"},
                                     {"(-x)", "(\\textcolor{red}{-x})", "(\\textcolor{red}{-}x)"}, {"a = b", "a \\textcolor{red}{= b}", "\\textcolor{red}{a =} b"}, {"-x", "\\textcolor{red}{-x}", "\\textcolor{red}{-}x"}}) {
        CAPTURE(one);
        CAPTURE(other);
        CHECK(std::abs(wide(plain) - wide(one)) <= 1);
        CHECK(std::abs(wide(plain) - wide(other)) <= 1);
    }
    // what cannot be read is one thing, or none; nothing goes on for ever
    for (auto tex : {"", "}", "{", "\\", "\\left(", "\\begin{aligned} a", "a } b", "\\frac", "^", "_{", "\\end{x}", "\\textcolor", "\\textcolor{red}", "&", "\\right)", "x^", "%"}) {
        CAPTURE(tex);
        MathParts parts(tex);
        parts.locate(true, 20, 1);
        parts.between(QPointF(1, 1), QPointF(30, 5));
        parts.around(0, 1);
        parts.colored({0, 1}, "red");
    }
    MathParts deep(QString("{").repeated(3000) + "x" + QString("}").repeated(3000));
    deep.colored({0, 6001}, "red");
    MathParts long_(QString("\\sqrt").repeated(3000) + "x");
    long_.around(0, 5);
}

TEST_CASE("notes: dragging over a formula selects what is passed of it, from either side, and that is copied")
{
    FormulaNote note("<p>Mean " + FormulaNote::inLine("\\hat m = \\mathbb{E}[y] + \\frac{u + v}{w}") + " here</p><pre class=\"math\">$$\\begin{aligned} p &amp;= q + r \\\\ &amp;= s \\end{aligned}$$</pre><p>end</p>");
    auto* edit = note.edit;
    const auto before = documentToNoteHtml(edit->document());
    const int f = note.formulas()[0];
    // to the right, to the left
    note.drag(note.at("\\mathbb{E}", 0, 0.2), note.at("]", 0, 0.9));
    CHECK(note.copied() == "$\\mathbb{E}[y]$");
    CHECK(edit->textCursor().anchor() == f);
    CHECK(edit->textCursor().position() == f + 1);
    CHECK(QApplication::clipboard()->mimeData()->html().contains("<span class=\"math\">$\\mathbb{E}[y]$</span>"));
    note.drag(note.at("]", 0, 0.9), note.at("\\mathbb{E}", 0, 0.2));
    CHECK(note.copied() == "$\\mathbb{E}[y]$");
    CHECK(edit->textCursor().position() == f);
    // in a numerator, and out of it: the fraction
    note.drag(note.at("v", 0, 0.9), note.at("u", 0, 0.1));
    CHECK(note.copied() == "$u + v$");
    note.drag(note.at("v", 0, 0.9), note.at("+", 0, 0.1));
    CHECK(note.copied() == "$+ \\frac{u + v}{w}$");
    // from the words after it, and before it
    note.drag(note.at("w") + QPoint(60, 0), note.at("+", 0, 0.1));
    CHECK(note.copied().startsWith("$+ \\frac{u + v}{w}$ h"));
    CHECK(note.copied().size() < 30);
    note.drag(QPoint(4, note.at("]").y()), note.at("\\hat m", 0, 0.9));
    CHECK(note.copied() == "Mean $\\hat m$");
    // from one to another
    note.drag(note.at("\\frac{u + v}{w}", 0, 0.3), note.at("q", 1, 0.9));
    CHECK(note.copied() == "$\\frac{u + v}{w}$ here\n$$p = q$$");
    CHECK(edit->formulaParts().size() == 2);
    // of several lines
    note.drag(note.at("s", 1, 0.9), note.at("q", 1, 0.1));
    CHECK(note.copied() == "$$\\begin{aligned} & q + r \\\\ &= s \\end{aligned}$$");
    note.drag(note.at("p", 1, 0.1), note.at("r", 1, 0.9));
    CHECK(note.copied() == "$p = q + r$");
    // all of it is the formula; with Shift, on from where it began
    note.drag(note.at("p", 1, 0.1), note.at("s", 1, 0.9));
    CHECK(edit->formulaParts().empty());
    CHECK(note.copied() == "$$\\begin{aligned} p &= q + r \\\\ &= s \\end{aligned}$$");
    note.drag(note.at("\\mathbb{E}", 0, 0.2), note.at("[", 0, 0.9));
    CHECK(note.copied() == "$\\mathbb{E}[$");
    QTest::mouseClick(edit->viewport(), Qt::LeftButton, Qt::ShiftModifier, note.at("]", 0, 0.9));
    CHECK(note.copied() == "$\\mathbb{E}[y]$");
    CHECK(documentToNoteHtml(edit->document()) == before);
    CHECK_FALSE(edit->document()->isUndoAvailable());
    // a key that moves the cursor: nothing is selected in part
    QTest::keyClick(edit, Qt::Key_Right);
    CHECK(edit->formulaParts().empty());
    // pasted, it is a formula
    auto c = edit->textCursor();
    note.drag(note.at("v", 0, 0.9), note.at("u", 0, 0.1));
    edit->copy();
    c.movePosition(QTextCursor::End);
    edit->setTextCursor(c);
    edit->paste();
    CHECK(note.latex(2) == "u + v");
    // a click opens it still, also one that slips
    edit->undo();
    for (int slip : {0, 2, 5}) {
        const auto at = note.at("\\mathbb{E}");
        QTest::mousePress(edit->viewport(), Qt::LeftButton, {}, at);
        const auto to = at + QPoint(0, slip);
        QMouseEvent move(QEvent::MouseMove, to, edit->viewport()->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(edit->viewport(), &move);
        QTest::mouseRelease(edit->viewport(), Qt::LeftButton, {}, to);
        CHECK(edit->writesFormula());
        QTest::keyClick(edit, Qt::Key_Escape);
        CHECK_FALSE(edit->writesFormula());
    }
    CHECK(documentToNoteHtml(edit->document()) == before);
}

TEST_CASE("notes: some of a formula selected is deleted, cut, typed over, and one step to undo; the rest of it stays")
{
    const QString tex = "x = \\alpha a + \\frac{b}{c}";
    FormulaNote note("<p>So " + FormulaNote::inLine(tex) + " and " + FormulaNote::inLine("u + v") + " it</p>");
    auto* edit = note.edit;
    const auto before = documentToNoteHtml(edit->document());
    auto undone = [&] {
        edit->undo();
        CHECK(ss(documentToNoteHtml(edit->document())) == ss(before));
        CHECK_FALSE(edit->document()->isUndoAvailable());
    };
    for (auto key : {Qt::Key_Delete, Qt::Key_Backspace}) {
        note.drag(note.at("\\frac{b}{c}", 0, 0.9), note.at("+", 0, 0.1));
        QTest::keyClick(edit, key);
        CHECK(note.latex() == "x = \\alpha a");
        CHECK(edit->toPlainText().startsWith("So "));
        undone();
    }
    note.drag(note.at("\\alpha", 0, 0.1), note.at("\\alpha", 0, 0.95));
    QTest::keyClick(edit, Qt::Key_X, Qt::ControlModifier);
    CHECK(QApplication::clipboard()->text() == "$\\alpha$");
    CHECK(note.latex() == "x = a + \\frac{b}{c}");
    undone();
    // typed over: in its source
    note.drag(note.at("\\alpha", 0, 0.1), note.at("\\alpha", 0, 0.95));
    QTest::keyClicks(edit, "k");
    CHECK(edit->toPlainText().contains("$x = k a + \\frac{b}{c}$"));
    QTest::keyClick(edit, Qt::Key_Escape);
    CHECK(note.latex() == "x = k a + \\frac{b}{c}");
    undone();
    // Enter: its source, the same selected; text pasted takes its place
    note.drag(note.at("\\frac{b}{c}", 0, 0.9), note.at("\\frac{b}{c}", 0, 0.1));
    QTest::keyClick(edit, Qt::Key_Return);
    CHECK(edit->textCursor().selectedText() == "\\frac{b}{c}");
    QTest::keyClick(edit, Qt::Key_Escape);
    CHECK(documentToNoteHtml(edit->document()) == before);
    note.drag(note.at("\\frac{b}{c}", 0, 0.9), note.at("\\frac{b}{c}", 0, 0.1));
    QApplication::clipboard()->setText("$z^2$");
    edit->paste();
    QTest::keyClick(edit, Qt::Key_Escape);
    CHECK(note.latex() == "x = \\alpha a + z^2");
    undone();
    // Chinese typed over it
    note.drag(note.at("\\alpha", 0, 0.1), note.at("\\alpha", 0, 0.95));
    QInputMethodEvent words;
    words.setCommitString(QString::fromUtf8("字"));
    QCoreApplication::sendEvent(edit, &words);
    CHECK(edit->toPlainText().contains(QString::fromUtf8("$x = 字 a")));
    QTest::keyClick(edit, Qt::Key_Escape);
    undone();
    // the context menu's Cut and Copy LaTeX
    auto menu = [&](const char* wanted) {
        bool found = false;
        QTimer::singleShot(0, edit, [&] {
            auto* shown = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if (!shown)
                return;
            for (auto* a : shown->actions())
                if (a->objectName() == wanted || a->text() == wanted) {
                    found = true;
                    a->trigger();
                }
            shown->close();
        });
        const auto at = note.at("=");
        QContextMenuEvent e(QContextMenuEvent::Mouse, at, edit->viewport()->mapToGlobal(at));
        QApplication::sendEvent(edit->viewport(), &e);
        CHECK(found);
    };
    note.drag(note.at("\\frac{b}{c}", 0, 0.9), note.at("+", 0, 0.1));
    menu("Copy LaTeX");
    CHECK(QApplication::clipboard()->text() == "+ \\frac{b}{c}");
    menu("edit-cut");
    CHECK(QApplication::clipboard()->text() == "$+ \\frac{b}{c}$");
    CHECK(note.latex() == "x = \\alpha a");
    undone();
    // from one to the other: the words between them too
    note.drag(note.at("v", 1, 0.9), note.at("\\frac{b}{c}", 0, 0.5));
    CHECK(edit->formulaParts().size() == 1);  // (all of the second)
    note.drag(note.at("u", 1, 0.9), note.at("\\frac{b}{c}", 0, 0.5));
    CHECK(edit->formulaParts().size() == 2);
    QTest::keyClicks(edit, "Q");
    CHECK(note.latex(0) == "x = \\alpha a +");
    CHECK(note.latex(1) == "+ v");
    CHECK(edit->document()->toPlainText() == QString("So ") + QChar(QChar::ObjectReplacementCharacter) + "Q" + QChar(QChar::ObjectReplacementCharacter) + " it");
    while (edit->document()->isUndoAvailable())
        edit->undo();
    CHECK(documentToNoteHtml(edit->document()) == before);
    // with another formula open: that one done, this selected
    QTest::mouseClick(edit->viewport(), Qt::LeftButton, {}, note.at("u", 1));
    REQUIRE(edit->writesFormula());
    note.drag(note.at("\\alpha", 0, 0.1), note.at("\\frac{b}{c}", 0, 0.9));
    CHECK_FALSE(edit->writesFormula());
    CHECK(note.copied() == "$\\alpha a + \\frac{b}{c}$");
}

TEST_CASE("notes: the colour button colours what is selected of a formula, and its source")
{
    FormulaNote note("<p>So " + FormulaNote::inLine("E = m c^2") + " and more</p>");
    auto* edit = note.edit;
    const auto before = documentToNoteHtml(edit->document());
    note.drag(note.at("m", 0, 0.1), note.at("m", 0, 0.9));
    note.choose("Text: Red");
    CHECK(note.latex() == "E = \\textcolor{red}{m} c^2");
    CHECK(note.copied() == "$\\textcolor{red}{m}$");  // (selected still)
    note.choose("Text: Purple");
    CHECK(note.latex() == "E = \\textcolor{violet}{m} c^2");
    note.choose("Highlight: Green");  // (nothing: that is of words)
    CHECK(note.latex() == "E = \\textcolor{violet}{m} c^2");
    note.choose("Clear formatting");
    CHECK(note.latex() == "E = m c^2");
    while (edit->document()->isUndoAvailable())
        edit->undo();
    CHECK(documentToNoteHtml(edit->document()) == before);
    // of one of its colour, in the middle: the rest keeps it
    note.drag(note.at("E", 0, 0.1), note.at("m", 0, 0.9));
    note.choose("Text: Blue");
    CHECK(note.latex() == "\\textcolor{blue}{E = m} c^2");
    note.drag(note.at("=", 0, 0.1), note.at("=", 0, 0.9));
    note.choose("Clear formatting");
    CHECK(note.latex() == "\\textcolor{blue}{E }=\\textcolor{blue}{ m} c^2");
    while (edit->document()->isUndoAvailable())
        edit->undo();
    // words with it: both, in one step
    note.drag(note.at("c^2") + QPoint(50, 0), note.at("m", 0, 0.1));
    note.choose("Text: Red");
    CHECK(note.latex() == "E = \\textcolor{red}{m c^2}");
    CHECK(documentToNoteHtml(edit->document()).contains("<span style=\"color: #ff6666\"> a"));
    edit->undo();
    CHECK(documentToNoteHtml(edit->document()) == before);
    // the source: what is selected as it is LaTeX, or what is typed next
    QTest::mouseClick(edit->viewport(), Qt::LeftButton, {}, note.at("m"));
    REQUIRE(edit->writesFormula());
    auto c = edit->textCursor();
    const int start = int(edit->toPlainText().indexOf('$')) + 1;
    c.setPosition(start + 6);
    c.setPosition(start + 8, QTextCursor::KeepAnchor);  // ("c^": with its 2)
    edit->setTextCursor(c);
    note.choose("Text: Green");
    CHECK(edit->toPlainText().contains("$E = m \\textcolor{green}{c^2}$"));
    CHECK(edit->textCursor().selectedText() == "\\textcolor{green}{c^2}");
    note.choose("Clear formatting");
    CHECK(edit->toPlainText().contains("$E = m c^2$"));
    c = edit->textCursor();
    c.setPosition(start + 1);
    edit->setTextCursor(c);
    note.choose("Text: Orange");
    QTest::keyClicks(edit, "_0");
    CHECK(edit->toPlainText().contains("$E\\textcolor{orange}{_0} = m c^2$"));
    QTest::keyClick(edit, Qt::Key_Escape);
    CHECK(note.latex() == "E\\textcolor{orange}{_0} = m c^2");
    // the format of words and formulas cleared: a formula stays one
    edit->selectAll();
    note.choose("Text: Red");
    note.choose("Clear formatting");
    CHECK(note.formulas().size() == 1);
    CHECK(edit->toPlainText().startsWith("So "));
}

TEST_CASE("notes: only what is selected of a formula is shown so, all of one as clearly")
{
    FormulaNote note("<p>So " + FormulaNote::inLine("a + b + c + d + e + f") + " and</p>");
    auto* edit = note.edit;
    const auto ground = edit->palette().color(QPalette::Active, QPalette::Highlight);
    auto shown = [&](QPoint at) {
        const auto image = edit->viewport()->grab().toImage();
        return image.pixelColor(QPoint(int(at.x() * image.devicePixelRatio()), int(at.y() * image.devicePixelRatio())));
    };
    // (above the signs, in their line)
    auto over = [&](const char* sign) { return QPoint(note.at(sign).x(), note.at("a").y() - 8); };
    CHECK(shown(over("c")) != ground);
    note.drag(note.at("d", 0, 0.9), note.at("b", 0, 0.1));
    REQUIRE(note.copied() == "$b + c + d$");
    CHECK(shown(over("b")) == ground);
    CHECK(shown(over("c")) == ground);
    CHECK(shown(over("d")) == ground);
    CHECK(shown(over("a")) != ground);
    CHECK(shown(over("f")) != ground);
    edit->selectAll();
    CHECK(shown(over("f")) == ground);
    // its signs in the colour of words selected
    const auto image = edit->viewport()->grab().toImage();
    const auto ink = edit->palette().color(QPalette::Active, QPalette::HighlightedText);
    int clear = 0;
    for (int x = int(note.at("a", 0, 0).x() * image.devicePixelRatio()); x < int(note.at("f", 0, 1).x() * image.devicePixelRatio()); ++x)
        for (int y = 0; y < int((note.at("a").y() + 12) * image.devicePixelRatio()); ++y) {
            const auto p = image.pixelColor(x, y);
            clear += std::abs(p.red() - ink.red()) + std::abs(p.green() - ink.green()) + std::abs(p.blue() - ink.blue()) < 60;
        }
    CHECK(clear > 10);
}

TEST_CASE("formulas: LaTeX's colours, by any of their names, and none that cannot be read")
{
    app();
    auto name = [](const QString& written, const QString& model = {}) {
        const auto c = latexColor(written, model);
        return c ? ss(c->name()) : std::string("none");
    };
    CHECK(name("red") == "#ff0000");
    CHECK(name("teal") == "#008080");
    CHECK(name("ForestGreen") == "#009b55");
    CHECK(name("forestgreen") == "#228b22");
    CHECK(name("red!50!blue") == "#800080");
    CHECK(name("red!20") == "#ffcccc");
    CHECK(name("#f80") == "#ff8800");
    CHECK(name("FF8800", "HTML") == "#ff8800");
    CHECK(name("255, 136, 0", "RGB") == "#ff8800");
    CHECK(name("1,0.5,0", "rgb") == "#ff8000");
    CHECK(name("0.5", "gray") == "#808080");
    CHECK(name("0,1,1,0", "cmyk") == "#ff0000");
    for (auto none : {"nosuch", "", "red!x", "1,2", "#12", "red!50!nosuch"})
        CHECK(name(none) == "none");

    const QColor pale("#eceef3"), dark("#15171c");
    CHECK(drawnColors("a + b", pale) == "a + b");
    CHECK(drawnColors("\\textcolor{red}{x} y", pale) == "\\textcolor{#ff6666}{x} y");  // (as words are red here)
    CHECK(drawnColors("\\textcolor{#ff0000}{x} y", pale) == "\\textcolor{#ff0000}{x} y");
    CHECK(drawnColors("\\textcolor[HTML]{FF8800}{x}", pale) == "\\textcolor{#ff8800}{x}");
    CHECK(drawnColors("{\\color{red} a} b", pale) == "{\\textcolor{#ff6666}{ a}} b");
    CHECK(drawnColors("a \\color{red} b & c \\\\ d", pale) == "a \\textcolor{#ff6666}{ b }& c \\\\ d");
    CHECK(drawnColors("\\left( \\color{red} a \\right) b", pale) == "\\left( \\textcolor{#ff6666}{ a }\\right) b");
    CHECK(drawnColors("\\textcolor{red}{a &= b}", pale) == "\\textcolor{#ff6666}{a }&\\textcolor{#ff6666}{= b}");
    CHECK(drawnColors("\\definecolor{mine}{HTML}{22AA88}\\textcolor{mine}{x}", pale) == "\\textcolor{#22aa88}{x}");
    // no such colour, or black on dark: as the words
    CHECK(drawnColors("\\textcolor{nosuch}{x}", pale) == "\\textcolor{#eceef3}{x}");
    CHECK(drawnColors("\\textcolor{black}{x}", pale) == "\\textcolor{#eceef3}{x}");
    CHECK(drawnColors("\\textcolor{white}{x}", dark) == "\\textcolor{#15171c}{x}");
    // too dark on dark, too pale on white: of the same hue, lighter or darker
    auto shown = [&](const char* tex, const QColor& words) { return QColor(drawnColors(tex, words).mid(11, 7)); };
    CHECK(shown("\\textcolor{#0000ff}{x}", pale).lightness() > 160);
    CHECK(shown("\\textcolor{#0000ff}{x}", pale).hslHue() == 240);
    CHECK(shown("\\textcolor{#0000ff}{x}", dark) == QColor("#0000ff"));
    CHECK(shown("\\textcolor{#ffff00}{x}", dark).lightness() < 90);
    CHECK(shown("\\textcolor{#ffff00}{x}", pale) == QColor("#ffff00"));
    // the colours of the menu: as words have them, on both
    for (auto& known : schema::kAnnotationColors) {
        const QColor own{QString(known.hex)};
        const auto tex = ss("\\textcolor{" + latexNameOf(own) + "}{x}");
        CAPTURE(tex);
        CHECK(shown(tex.c_str(), pale) == own);
        CHECK(shown(tex.c_str(), dark) == own);
        CHECK(latexColor(latexNameOf(own)).has_value());  // (a name LaTeX has too)
    }
    // on a box: words that are read on it
    CHECK(drawnColors("\\colorbox{yellow}{x}", pale) == "\\colorbox{#ffd400}{\\textcolor{#15171c}{x}}");
    CHECK(drawnColors("\\colorbox{yellow}{x}", dark) == "\\colorbox{#ffd400}{x}");
    // all of it is drawn, as wide as without its colours
    for (auto tex : {"\\textcolor{red}{a &= b} \\\\ c &= d", "E = {\\color{red} m} c^2", "\\frac{\\color{teal} a}{b}"}) {
        QString plain(tex);
        plain.replace("\\textcolor{red}{a &= b}", "a &= b").replace("\\color{red}", "").replace("\\color{teal}", "");
        CHECK(renderMath(tex, true, 24, pale, 1).ok);
        CHECK(measureMath(tex, true, 24, 1).width == doctest::Approx(measureMath(plain, true, 24, 1).width).epsilon(0.03));
    }
}

TEST_CASE("notes: a formula higher than the window stays where it is while it is selected from")
{
    QString rows;
    for (int i = 0; i < 9; ++i)
        rows += QString("a_%1 &amp;= \\frac{b}{c} + \\frac{d}{e} \\\\ ").arg(i);
    FormulaNote note("<p>w</p><pre class=\"math\">$$\\begin{aligned} " + rows + " z &amp;= 0 \\end{aligned}$$</pre><p>end</p>");
    auto* edit = note.edit;
    note.editor.resize(700, 230);
    QApplication::processEvents();
    auto* bar = edit->verticalScrollBar();
    REQUIRE(edit->document()->size().height() > 1.5 * edit->viewport()->height());
    int selected = 0;
    for (int at = 30; at < bar->maximum() - 30; at += 25) {
        edit->setTextCursor(QTextCursor(edit->document()));
        bar->setValue(at);
        const int middle = edit->viewport()->width() / 2;
        for (int side : {-1, 1}) {
            note.drag(QPoint(middle + 22 * side, 20), QPoint(middle - 22 * side, edit->viewport()->height() - 15));
            CHECK(bar->value() == at);
            selected += int(edit->formulaParts().size());
        }
    }
    CHECK(selected > 6);
}

TEST_CASE("notes: what is copied of a line is words of it wherever it is, and of a formula only what is selected")
{
    const QString tex = "s(x) = \\nabla_x \\log p(x)", math = FormulaNote::inLine(tex), red = "<span style=\"color: #ff6666\">" + math + "</span>";
    for (const QString& shown : {math, red})
        for (const QString& place : {QString("<p>Def: %1 and</p>"), QString("<ul><li>Def: %1 and</li><li>two</li></ul>"), QString("<ul><li>one<ol><li>Def: %1 and</li></ol></li></ul>"),
                                     QString("<h3>Def: %1 and</h3>"), QString("<blockquote><p>Def: %1 and</p></blockquote>"), QString("<table><tr><td>Def: %1 and</td><td>b</td></tr></table>"),
                                     QString("<ul><li>%1</li></ul>")}) {
            CAPTURE(ss(place));
            FormulaNote note("<h2>Head</h2>" + place.arg(shown) + "<p>tail</p>");
            auto* edit = note.edit;
            const auto rest = documentToNoteHtml(edit->document()).section("</h2>", 1);
            auto paste = [&] {  // at the end of the heading; what is there then
                QTextCursor c(edit->document());
                c.movePosition(QTextCursor::EndOfBlock);
                edit->setTextCursor(c);
                edit->paste();
                const auto html = documentToNoteHtml(edit->document());
                CHECK(ss(html.section("</h2>", 1)) == ss(rest));  // (nothing else changed, no item of a list made)
                edit->undo();
                static const QRegularExpression styles("</?span style[^>]*>|</span>(?=</span>)");
                return html.section("<h2>", 1).section("</h2>", 0, 0).remove(styles).replace("</span></span>", "</span>");
            };
            note.drag(note.at("p(x)", 0, 0.95), note.at("\\nabla_x", 0, 0.1));
            CHECK(ss(note.copied()) == "$\\nabla_x \\log p(x)$");
            CHECK(ss(paste()) == ss("Head" + FormulaNote::inLine("\\nabla_x \\log p(x)")));
            QTextCursor c(edit->document());
            c.setPosition(note.formulas().front());
            c.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
            edit->setTextCursor(c);
            CHECK(ss(note.copied()) == ss("$" + tex + "$"));
            CHECK(ss(paste()) == ss("Head" + math));
            if (place.contains("Def")) {
                c.setPosition(note.formulas().front() - 4);  // (within "Def", in whatever font: further left is out of the table)
                note.drag(edit->cursorRect(c).center(), note.at("s(x)", 0, 0.95));
                CHECK(note.copied().endsWith(": $s(x)$"));
                CHECK(note.copied().size() < 14);
                CHECK(paste().endsWith(": " + FormulaNote::inLine("s(x)")));
            }
        }
    // several items are items still, their text without an empty line before it
    FormulaNote note("<p>w</p><ul><li>one " + math + "</li><li>two</li></ul><p>tail</p>");
    auto c = note.edit->textCursor();
    c.setPosition(2);
    c.setPosition(note.formulas().front() + 5, QTextCursor::KeepAnchor);
    note.edit->setTextCursor(c);
    CHECK(ss(note.copied()) == ss("one $" + tex + "$\ntwo"));
    CHECK(QApplication::clipboard()->mimeData()->html().count("<li>") == 2);
}

TEST_CASE("notes: of two formulas beside each other, the one clicked on is opened, and the other stays")
{
    const QString a = "\\nabla_x \\log p(x)", b = "s(x) = \\nabla_x \\log p(x)", c = "\\frac{k}{m} + n + r + t";
    FormulaNote note("<h2>1. Score" + FormulaNote::inLine(a) + FormulaNote::inLine(b) + FormulaNote::inLine(c) + "</h2><p>and</p>");
    auto* edit = note.edit;
    const auto before = documentToNoteHtml(edit->document());
    const QStringList all{a, b, c};
    const QChar sign(QChar::ObjectReplacementCharacter);
    auto line = [&](int open) {
        QString out = "1. Score";
        for (int i = 0; i < 3; ++i)
            out += i == open ? "$" + all[i] + "$" : QString(sign);
        return out;
    };
    auto middle = [&](int i) {  // of the i-th, one of them being its source
        QTextCursor c(edit->document());
        const auto text = edit->document()->begin().text();
        int from = 8;
        for (int k = 0; k < i; ++k)
            from = text[from] == sign ? from + 1 : int(text.indexOf('$', from + 1)) + 1;
        c.setPosition(from);
        const auto left = edit->cursorRect(c);
        c.setPosition(from + 1);
        return QPoint((left.left() + edit->cursorRect(c).left()) / 2, left.center().y());
    };
    for (int first = 0; first < 3; ++first)
        for (int second = 0; second < 3; ++second) {
            if (first == second)
                continue;
            CAPTURE(first);
            CAPTURE(second);
            QTest::mouseClick(edit->viewport(), Qt::LeftButton, {}, middle(first));
            CHECK(ss(edit->document()->begin().text()) == ss(line(first)));
            QTest::mouseClick(edit->viewport(), Qt::LeftButton, {}, middle(second));
            CHECK(ss(edit->document()->begin().text()) == ss(line(second)));
            QTest::keyClick(edit, Qt::Key_Escape);
            CHECK(ss(documentToNoteHtml(edit->document())) == ss(before));
            CHECK_FALSE(edit->document()->isUndoAvailable());
            // changed before the other is clicked on: kept
            QTest::mouseClick(edit->viewport(), Qt::LeftButton, {}, middle(first));
            QTest::keyClicks(edit, "+1");
            QTest::mouseClick(edit->viewport(), Qt::LeftButton, {}, middle(second));
            CHECK(ss(edit->document()->begin().text()) == ss(line(second)));
            QTest::keyClick(edit, Qt::Key_Escape);
            CHECK(note.formulas().size() == 3);
            CHECK(note.latex(first) == all[first] + "+1");
            CHECK(note.latex(second) == all[second]);
            edit->undo();
            CHECK(ss(documentToNoteHtml(edit->document())) == ss(before));
            edit->document()->clearUndoRedoStacks();
            // some of the second selected while the first is open
            QTest::mouseClick(edit->viewport(), Qt::LeftButton, {}, middle(first));
            const auto here = middle(second);
            note.drag(here - QPoint(10, 0), here + QPoint(25, 0));
            CHECK(edit->toPlainText().count(sign) == 3);
            CHECK(ss(documentToNoteHtml(edit->document())) == ss(before));
            if (!edit->formulaParts().empty())
                CHECK(edit->formulaParts().front().at == 8 + second);
        }
}

TEST_CASE("notes: undone, the cursor is where the change was, and what a colour was taken from is selected still")
{
    QString html = "<h2>Head</h2>";
    for (int i = 0; i < 8; ++i)
        html += QString("<p>Line %1 has %2 and words</p>").arg(i).arg(FormulaNote::inLine(QString("x_%1 = m c").arg(i)));
    FormulaNote note(html + "<table><tr><th>a</th><th>b</th></tr><tr><td>c</td><td>d</td></tr></table><p>end</p>");
    auto* edit = note.edit;
    const auto before = documentToNoteHtml(edit->document());
    auto line = [&](int n) { return edit->document()->findBlockByNumber(n).position(); };
    auto select = [&](int a, int b) {
        QTextCursor c(edit->document());
        c.setPosition(a);
        c.setPosition(b, QTextCursor::KeepAnchor);
        edit->setTextCursor(c);
    };
    auto undo = [&] { QTest::keyClick(edit, Qt::Key_Z, Qt::ControlModifier); };
    auto redo = [&] { QTest::keyClick(edit, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier); };
    const int at = line(6);
    // words: another colour can be given at once
    for (auto action : {"Text: Red", "Highlight: Green", "Bold"}) {
        CAPTURE(action);
        select(at + 4, at);
        note.choose(action);
        const auto after = documentToNoteHtml(edit->document());
        CHECK(after != before);
        undo();
        CHECK(ss(documentToNoteHtml(edit->document())) == ss(before));
        CHECK(edit->textCursor().anchor() == at + 4);
        CHECK(edit->textCursor().position() == at);
        redo();
        CHECK(documentToNoteHtml(edit->document()) == after);
        CHECK(edit->textCursor().selectedText() == "Line");
        undo();
    }
    // some of a formula, coloured twice
    note.drag(note.at("m c", 5, 0.95), note.at("m c", 5, 0.05));
    REQUIRE(note.copied() == "$m c$");
    note.choose("Text: Red");
    note.choose("Text: Blue");
    CHECK(note.latex(5) == "x_5 = \\textcolor{blue}{m c}");
    undo();
    CHECK(note.latex(5) == "x_5 = \\textcolor{red}{m c}");
    CHECK(note.copied() == "$\\textcolor{red}{m c}$");
    undo();
    CHECK(note.latex(5) == "x_5 = m c");
    CHECK(note.copied() == "$m c$");
    redo();
    CHECK(note.copied() == "$\\textcolor{red}{m c}$");
    undo();
    note.choose("Text: Green");
    CHECK(note.latex(5) == "x_5 = \\textcolor{green}{m c}");
    undo();
    CHECK(note.copied() == "$m c$");
    CHECK(ss(documentToNoteHtml(edit->document())) == ss(before));
    // what is elsewhere: there
    select(at, at + 4);
    note.choose("Text: Red");
    select(line(1), line(1) + 4);
    undo();
    CHECK(edit->textCursor().position() == at + 4);
    CHECK_FALSE(edit->textCursor().hasSelection());
    // lists, quotes, tables
    for (auto action : {"Bulleted list", "Numbered list", "Block quote"}) {
        CAPTURE(action);
        select(at + 2, at + 2);
        note.choose(action);
        undo();
        CHECK(edit->textCursor().position() == at + 2);
    }
    edit->insertTable(edit->textCursor());
    undo();
    CHECK(edit->textCursor().position() == at + 2);
    auto cell = edit->document()->rootFrame()->childFrames().front()->lastCursorPosition();
    edit->setTextCursor(cell);
    const int inTable = cell.position();
    for (auto change : {NoteTextEdit::TableEdit::RowBelow, NoteTextEdit::TableEdit::ColumnLeft, NoteTextEdit::TableEdit::DeleteRow}) {
        edit->editTable(edit->textCursor(), change);
        undo();
        CHECK(edit->textCursor().position() == inTable);
    }
    CHECK(ss(documentToNoteHtml(edit->document())) == ss(before));
}

TEST_CASE("notes: the format of a formula cleared: its colour, and those in it; of some of it, only there")
{
    const QString tex = "\\textcolor{red}{a} + {\\color{blue} b} + \\frac{\\textcolor[HTML]{FF8800}{c}}{d}";
    FormulaNote note("<p>So <span style=\"color: #5fb236\">" + FormulaNote::inLine(tex) + "</span> it</p>");
    auto* edit = note.edit;
    const auto before = documentToNoteHtml(edit->document());
    const int at = note.formulas().front();
    auto c = edit->textCursor();
    c.setPosition(at);
    c.setPosition(at + 1, QTextCursor::KeepAnchor);
    edit->setTextCursor(c);
    note.choose("Clear formatting");
    CHECK_FALSE(note.latex().contains("color"));
    CHECK(renderMath(note.latex(), false, 20, Qt::black, 1).ok);
    CHECK_FALSE(documentToNoteHtml(edit->document()).contains("color"));
    QTest::keyClick(edit, Qt::Key_Z, Qt::ControlModifier);
    CHECK(ss(documentToNoteHtml(edit->document())) == ss(before));
    CHECK(edit->textCursor().selectedText().size() == 1);
    note.drag(note.at("a", 0, 0.05), note.at("a", 0, 0.95));
    note.choose("Clear formatting");
    CHECK(note.latex() == "a + {\\color{blue} b} + \\frac{\\textcolor[HTML]{FF8800}{c}}{d}");
    CHECK(documentToNoteHtml(edit->document()).contains("color: #5fb236"));
    CHECK(withoutColors("x + y") == "x + y");
    CHECK(withoutColors("\\alpha\\textcolor{red}{b}^2") == "\\alpha b^2");
}

TEST_CASE("notes: a formula stays one whatever is done to the words selected with it")
{
    const QString line = "<p>Words " + FormulaNote::inLine("x^2") + " and more " + FormulaNote::inLine("y") + "</p>";
    for (const QString& html : {line, "<ul><li>" + line.mid(3, line.size() - 7) + "</li><li>two</li></ul>", line + line})
        for (auto action : {"Heading 1", "Heading 3", "Paragraph", "Bold", "Italic", "Underline", "Strikethrough", "Code", "Bulleted list", "Numbered list", "Block quote", "Text: Red",
                            "Highlight: Green", "Clear formatting"})
            for (bool backwards : {false, true}) {
                CAPTURE(action);
                FormulaNote note(html);
                auto* edit = note.edit;
                const auto formulas = note.formulas();
                auto c = edit->textCursor();
                const int from = 2, to = int(edit->document()->toPlainText().size()) - (backwards ? 1 : 0);
                c.setPosition(backwards ? to : from);
                c.setPosition(backwards ? from : to, QTextCursor::KeepAnchor);
                edit->setTextCursor(c);
                const auto before = documentToNoteHtml(edit->document());
                for (int twice = 0; twice < 2; ++twice) {  // (on, and off again)
                    if (auto* style = note.editor.findChild<QComboBox*>(); style->findText(action) >= 0) {
                        style->setCurrentIndex(style->findText(action));
                        emit style->activated(style->currentIndex());
                    } else {
                        note.choose(action);
                    }
                    CHECK(note.formulas().size() == formulas.size());
                    CHECK(note.latex(0) == "x^2");
                    CHECK(note.latex(1) == "y");
                    CHECK_FALSE(documentToNoteHtml(edit->document()).contains(QChar::ObjectReplacementCharacter));
                }
                while (edit->document()->isUndoAvailable())
                    edit->undo();
                CHECK(ss(documentToNoteHtml(edit->document())) == ss(before));
            }
}

TEST_CASE("a formula's parts: all of a numerator or a script is that, shown so, also with the pointer a little too far")
{
    app();
    const QString tex = "q \\propto \\exp\\Big(-\\frac{\\|x_t - \\sqrt{a_t}\\, x_{t-1}\\|^2}{2\\beta_t}\\Big) + \\sum_{i=1}^{n} z_i^k + \\underbrace{u / v}_{\\text{mean}} + \\left( r s \\right)";
    MathParts parts(tex);
    REQUIRE(parts.locate(true, 34, 1));
    auto box = [&](const QString& of, int nth = 0) {
        int at = -1;
        for (int i = 0; i <= nth; ++i)
            at = int(tex.indexOf(of, at + 1));
        REQUIRE(at >= 0);
        const auto rects = parts.rects({at, at + int(of.size())});
        REQUIRE(rects.size() == 1);
        return rects.front();
    };
    auto taken = [&](const QPointF& a, const QPointF& b) {
        const auto one = parts.between(a, b), back = parts.between(b, a);
        REQUIRE(one.has_value() == back.has_value());
        CHECK((!one || *one == *back));
        return one ? ss(parts.copied(*one)) : std::string();
    };
    const QString numerator = "\\|x_t - \\sqrt{a_t}\\, x_{t-1}\\|^2", denominator = "2\\beta_t", fraction = "\\frac{" + numerator + "}{" + denominator + "}";
    const auto over = box(numerator), under = box(denominator), all = box(fraction), two = box("2");
    // shown where it is, not as all of the fraction
    CHECK(over.bottom() < under.top());
    CHECK(over.height() < all.height() * 0.6);
    CHECK(two.width() < 15);
    CHECK(two.left() > over.right() - 16);
    CHECK(box("t-1").height() < over.height() * 0.6);
    const qreal y = over.center().y(), low = under.center().y();
    for (qreal before : {1.0, -3.0})
        for (qreal after : {-1.0, 2.0, 5.0})
            for (qreal lower : {0.0, over.height() / 2 + 1}) {
                CAPTURE(after);
                CAPTURE(lower);
                CHECK(taken({over.left() + before, y}, {over.right() + after, y + lower}) == ss(numerator));
            }
    CHECK(taken({under.left() - 8, low}, {under.right() + 20, low}) == ss(denominator));
    CHECK(taken({over.left() + 20, y}, {under.center().x(), low}) == ss(fraction));
    CHECK(taken({all.left() + 2, (over.bottom() + under.top()) / 2}, {all.right() + 2, (over.bottom() + under.top()) / 2 + 1}) == ss(fraction));  // (along its line)
    CHECK(taken({over.left() + 1, y}, {box("\\Big)").right(), y}) == ss(fraction + "\\Big)"));
    // the exponent, from either side of it; with what it is at
    CHECK(taken({two.left() - 1, two.center().y()}, {two.right() + 1, two.center().y()}) == "2");
    CHECK(taken({two.right() + 4, two.center().y()}, {two.left() - 1, two.center().y()}) == "2");
    CHECK(taken({two.left() - 12, y}, {two.right() + 1, y}) == "\\|^2");
    const auto script = box("t-1");
    CHECK(taken({script.left() - 1, script.center().y()}, {script.right() + 1, script.center().y()}) == "t-1");
    // what is under a sum, and over it; two scripts at one letter
    const auto from = box("i=1"), to = box("n", 0);
    CHECK(taken({from.left() - 3, from.center().y()}, {from.right() + 2, from.center().y()}) == "i=1");
    CHECK(taken({from.left(), from.center().y()}, {box("\\sum_{i=1}^{n}").right(), box("\\sum_{i=1}^{n}").top() + 2}) == "\\sum_{i=1}^{n}");
    const auto z = box("z_i^k"), index = box("i", 2), power = box("k", 0);
    CHECK(taken({index.left() - 1, index.center().y() + 2}, {index.right() + 2, index.center().y() + 2}) == "i");
    CHECK(taken({z.left(), z.center().y()}, {z.right(), z.center().y()}) == "z_i^k");
    CHECK(taken({power.left() - 1, power.center().y() - 2}, {power.right() + 2, power.center().y() - 2}) == "k");
    // over a brace; in brackets, and with one of them
    const auto mean = box("u / v");
    CHECK(taken({mean.left() - 1, mean.center().y()}, {mean.right() + 2, mean.bottom() + 1}) == "u / v");
    const auto inside = box("r s");
    CHECK(taken({inside.left() - 1, inside.center().y()}, {inside.right() + 1, inside.center().y()}) == "r s");
    CHECK(taken({inside.left() + 1, inside.center().y()}, {inside.right() + 30, inside.center().y()}) == "\\left( r s \\right)");
}

TEST_CASE("notes: a numerator at a formula's end is selected with the pointer beside the formula, until a word is passed")
{
    for (const QString& after : {QString(), QString(" and words")}) {
        FormulaNote note("<p>So " + FormulaNote::inLine("y = \\frac{u + v + w}{k}") + after + "</p><p>end</p>");
        const auto end = note.at("w", 0, 1), start = note.at("u", 0, 0);
        note.drag(start, end + QPoint(5, 0));
        CHECK(note.copied() == "$u + v + w$");
        note.drag(end + QPoint(4, 0), start);
        CHECK(note.copied() == "$u + v + w$");
        note.drag(end + QPoint(4, 0), note.at("y", 0, 0));
        CHECK(note.copied() == "$y = \\frac{u + v + w}{k}$");
        if (!after.isEmpty()) {
            note.drag(start, end + QPoint(25, 0));
            CHECK(note.copied().startsWith("$\\frac{u + v + w}{k}$ a"));
        } else {  // (nothing there to pass)
            note.drag(start, end + QPoint(150, 0));
            CHECK(note.copied() == "$u + v + w$");
        }
    }
}

namespace {

// A note of many parts, long and with all that has a height of its own
std::string longNote()
{
    std::string html;
    for (int i = 1; i <= 12; ++i) {
        html += "<h2>" + std::to_string(i) + " Part</h2>";
        for (int k = 1; k <= 4; ++k) {
            html += "<h3>" + std::to_string(i) + "." + std::to_string(k) + "</h3><p>Words that go on for a while, with a formula "
                    "<span class=\"math\">$x_" + std::to_string(k) + " = \\frac{a}{b}$</span> in them, 中文 too, and more after it "
                    "to fill the line and the next one, as a long note has, whatever the window's width is by then.</p>";
            html += k % 2 ? "<ul><li>one, of several</li><li>two, which is longer than the first and may need another line</li></ul>"
                          : "<pre class=\"math\">$$\\sum_{i=1}^{n} \\frac{x_i}{y_i}$$</pre>";
        }
        html += "<table><tr><th>h</th><th>of a table</th></tr><tr><td>a</td><td>words in it, some more of them</td></tr></table>";
    }
    return html;
}

} // namespace

TEST_CASE("notes: the headings beside a note are there with it, in a narrow window too")
{
    Env env;
    auto key = qs(env.library.createNote(env.lib, longNote())["key"].get<std::string>());
    NoteEditor note;
    note.resize(1100, 700);
    note.setNote(env.lib, key);
    note.show();
    auto* outline = note.findChild<QListWidget*>("noteOutline");
    auto* edit = note.findChild<NoteTextEdit*>();
    REQUIRE(outline);
    CHECK(outline->isVisible());  // (at once, nothing waited for)
    CHECK(outline->count() == 60);
    CHECK(edit->x() >= outline->width());
    const int letter = QFontInfo(edit->font()).pixelSize();
    // full screen and back, and a window at half of it
    for (int width : {1470, 1100, 1920, 800, 1450}) {
        CAPTURE(width);
        note.resize(width, 700);
        CHECK(outline->isVisible());
        CHECK(outline->width() < width / 3);
        CHECK(edit->width() >= 34 * letter);
        CHECK(outline->width() + edit->width() == width);
    }
    note.resize(460, 700);  // (beside a PDF: no room)
    CHECK_FALSE(outline->isVisible());
    CHECK(edit->width() == 460);
    // larger letters need room, too: it goes, and comes, as they do
    note.resize(1100, 700);
    CHECK(outline->isVisible());
    note.setZoom(300);
    CHECK_FALSE(outline->isVisible());
    CHECK(edit->width() == 1100);
    note.setZoom(100);
    CHECK(outline->isVisible());
    // another note, with nothing to show there
    note.setNote(env.lib, qs(env.library.createNote(env.lib, "<h2>One</h2><p>a</p>")["key"].get<std::string>()));
    CHECK_FALSE(outline->isVisible());
}

TEST_CASE("notes: the text zoomed, or the window made wider or narrower, what one is at stays where it is")
{
    Env env;
    auto key = qs(env.library.createNote(env.lib, longNote())["key"].get<std::string>());
    NoteEditor note;
    note.resize(1100, 700);
    note.setNote(env.lib, key);
    note.show();
    QTest::qWait(100);
    auto* edit = note.findChild<NoteTextEdit*>();
    auto* bar = edit->verticalScrollBar();
    auto at = [&](const char* words, int more = 0) {
        auto c = edit->document()->find(words);
        REQUIRE_FALSE(c.isNull());
        QTextCursor out(edit->document());
        out.setPosition(c.selectionStart() + more);
        return out;
    };
    auto top = [&](const QTextCursor& c) { return edit->cursorRect(c).top(); };
    auto wheel = [&](QPoint where, int notches) {
        QWheelEvent e(where, edit->viewport()->mapToGlobal(where), {}, {0, 120 * notches}, Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(edit->viewport(), &e);
    };
    auto changes = [&](const std::function<void()>& check) {
        for (int zoom : {110, 125, 150, 200, 100, 75, 50, 100}) {
            CAPTURE(zoom);
            note.setZoom(zoom);
            check();
            QTest::qWait(5);  // (what is put off: tables, the rest of the text)
            check();
        }
        for (int width : {1470, 900, 700, 560, 1920, 1100}) {
            CAPTURE(width);
            note.resize(width, 700);
            check();
            QTest::qWait(5);
            check();
        }
    };
    SUBCASE("the text cursor in sight")
    {
        const auto here = at("8.3", 1);
        edit->setTextCursor(here);
        bar->setValue(bar->value() + top(here) - 300);
        const int scroll = bar->value();
        REQUIRE(top(here) == 300);
        changes([&] { CHECK(std::abs(top(here) - 300) <= 1); });
        CHECK(std::abs(bar->value() - scroll) <= 1);  // (and back as it was)
        // full screen, and back: less high, it is still seen
        bar->setValue(bar->value() + top(here) - 600);
        note.resize(700, 420);
        CHECK(edit->cursorRect(here).bottom() <= edit->viewport()->height());
        note.resize(1100, 700);
        CHECK(std::abs(top(here) - 600) <= 1);
    }
    SUBCASE("the text cursor left behind: what is at the top")
    {
        edit->setTextCursor(at("2.1"));
        const auto here = at("8.3");
        bar->setValue(bar->value() + top(here) - 4);
        const int scroll = bar->value();
        changes([&] { CHECK(std::abs(top(here) - 4) <= 1); });
        CHECK(std::abs(bar->value() - scroll) <= 1);
    }
    SUBCASE("with the wheel, what is under the pointer")
    {
        const auto here = at("8.3");
        edit->setTextCursor(at("2.1"));
        bar->setValue(bar->value() + top(here) - 400);
        const QPoint pointer(edit->cursorRect(here).left() + 3, edit->cursorRect(here).center().y());
        for (int notches : {1, 1, 1, -2, -3, 2}) {
            const int before = top(here);
            wheel(pointer, notches);
            CHECK(std::abs(top(here) - before) <= 2);
        }
        CHECK(note.zoom() == 100);
    }
    SUBCASE("its beginning and its end")
    {
        edit->setTextCursor(QTextCursor(edit->document()));
        bar->setValue(0);
        changes([&] { CHECK(bar->value() <= 1); });
        const auto last = [&] { QTextCursor c(edit->document()); c.movePosition(QTextCursor::End); return c; }();
        edit->setTextCursor(last);
        bar->setValue(bar->maximum());
        changes([&] {
            CHECK(edit->cursorRect(last).top() >= 0);
            CHECK(edit->cursorRect(last).bottom() <= edit->viewport()->height());
        });
    }
    SUBCASE("scrolled in between, it is what is seen then")
    {
        edit->setTextCursor(at("2.1"));
        const auto one = at("5.2"), two = at("9.2");
        bar->setValue(bar->value() + top(one) - 4);
        note.setZoom(150);
        CHECK(std::abs(top(one) - 4) <= 1);
        bar->setValue(bar->value() + top(two) - 4);
        note.setZoom(100);
        CHECK(std::abs(top(two) - 4) <= 1);
    }
}

TEST_CASE("library: Continue Reading has what was read last, PDFs and notes of their own, and opens it where it was left")
{
    Shelf shelf;
    auto& lib = shelf.env.library;
    writeManyPagesPdf(shelf.tmp.path / "long.pdf", 9);
    const auto longPaper = shelf.add("A long paper", {}, Json::object());
    const auto longPdf = jstr(lib.importAttachment(shelf.env.lib, shelf.tmp.path / "long.pdf", longPaper), "key");
    const auto under = jstr(lib.createNote(shelf.env.lib, "<p>On the paper</p>", longPaper), "key");
    const auto own = jstr(lib.createNote(shelf.env.lib, longNote()), "key");
    MainWindow window;
    window.setProperty("shortestRead", 0);
    window.resize(1400, 800);
    window.show();
    QApplication::processEvents();
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    auto* library = window.findChild<LibraryView*>();
    auto* recent = library->continueReading();
    auto* cards = recent->findChild<QListWidget*>("continueReadingCards");
    auto keys = [&] {
        std::string out;
        for (auto& r : recent->read())
            out += (out.empty() ? "" : " ") + r.key;
        return out;
    };
    auto click = [&](int row) {
        QTest::mouseClick(cards->viewport(), Qt::LeftButton, {}, cards->visualItemRect(cards->item(row)).center());
        QTest::qWait(30);
    };
    library->collectionTree()->selectScope({shelf.env.lib, ScopeKind::Library, {}});
    CHECK_FALSE(recent->isVisible());  // (nothing read yet)

    window.openAttachment(shelf.env.lib, qs(longPdf), 3);
    REQUIRE(QTest::qWaitFor([&] { return window.findChild<ReaderTab*>() && window.findChild<ReaderTab*>()->view()->currentPage() == 3; }));
    tabs->setCurrentIndex(0);
    CHECK(recent->isVisible());  // (at once)
    CHECK(keys() == longPdf);
    CHECK(cards->count() == 1);
    CHECK(recent->about(0) == QString::fromUtf8("Kareer and Xu \u00b7 page 4 of 9"));
    CHECK(recent->read()[0].title == "A long paper");
    // a note under no item, scrolled; one under the paper is the paper's
    window.openNote(shelf.env.lib, qs(own));
    auto* note = window.findChild<NoteTab*>()->editor();
    QTest::qWait(50);
    auto* bar = note->findChild<NoteTextEdit*>()->verticalScrollBar();
    bar->setValue(1500);
    const int place = note->place();
    CHECK(place > 100);
    window.openNote(shelf.env.lib, qs(under));
    tabs->setCurrentIndex(0);
    CHECK(keys() == own + " " + longPdf);
    CHECK(recent->about(0) == QString::fromUtf8("Note \u00b7 today"));
    CHECK(recent->read()[0].title == "1 Part");
    CHECK(recent->read()[0].words.startsWith("1.1"));
    // its tab is gone to, or, closed, opened there again
    click(0);
    CHECK(tabs->currentWidget() == note->parentWidget());
    CHECK(bar->value() == 1500);
    emit tabs->tabCloseRequested(tabs->currentIndex());
    tabs->setCurrentIndex(0);
    QTest::qWait(20);
    click(0);
    auto* again = qobject_cast<NoteTab*>(tabs->currentWidget());
    REQUIRE(again);
    REQUIRE(again->noteKey() == qs(own));
    CHECK(again->editor()->place() == place);
    QTest::qWait(100);
    CHECK(again->editor()->place() == place);
    CHECK(std::abs(again->editor()->findChild<NoteTextEdit*>()->verticalScrollBar()->value() - 1500) < 30);
    tabs->setCurrentIndex(0);
    click(1);
    REQUIRE(qobject_cast<ReaderTab*>(tabs->currentWidget()));
    CHECK(qobject_cast<ReaderTab*>(tabs->currentWidget())->view()->currentPage() == 3);
    tabs->setCurrentIndex(0);
    CHECK(keys() == longPdf + " " + own);
    // its cover comes
    REQUIRE(QTest::qWaitFor([&] { return !recent->cover(0, {40, 53}).isNull(); }));
    if (qEnvironmentVariableIsSet("OURNOTES_SHOTS"))
        window.grab().save(qEnvironmentVariable("OURNOTES_SHOTS") + "/continue-reading.png");

    // read on another device: known by the time it was read there, and its pages with its cover
    ReadingSession there;
    there.start = QDateTime::currentSecsSinceEpoch() + 100;
    there.end = there.start + 60;
    there.library = lib.library(shelf.env.lib)->uid;
    there.attachment = there.item = shelf.pdf;
    recordReadingSession(lib, shelf.env.lib, readingDay(QDate::currentDate()), "PHONE", "Phone", there);
    lib.setSetting(shelf.env.lib, "lastPageIndex_" + shelf.pdf, 0);
    REQUIRE(QTest::qWaitFor([&] { return keys() == shelf.pdf + " " + longPdf + " " + own; }));
    REQUIRE(QTest::qWaitFor([&] { return recent->pages(0) > 0; }));
    CHECK(recent->about(0) == QString("Kareer and Xu \u00b7 page 1 of %1").arg(recent->pages(0)));
    CHECK(recent->read()[0].pages == 0);

    // over the whole library alone
    library->collectionTree()->selectScope({shelf.env.lib, ScopeKind::Collection, shelf.first});
    CHECK_FALSE(recent->isVisible());
    library->collectionTree()->selectScope({shelf.env.lib, ScopeKind::Library, {}});
    CHECK(recent->isVisible());
    auto* search = library->findChild<QLineEdit*>("librarySearch");
    search->setText("paper");
    CHECK(QTest::qWaitFor([&] { return !recent->isVisible(); }));
    search->clear();
    CHECK(QTest::qWaitFor([&] { return recent->isVisible(); }));
    // folded, and as it was left the next time
    auto* heading = recent->findChild<QAbstractButton*>("continueReadingHeading");
    const int high = recent->height();
    heading->click();
    CHECK_FALSE(cards->isVisible());
    CHECK(QTest::qWaitFor([&] { return recent->height() < high; }));
    CHECK(recent->isVisible());
    CHECK(recent->height() < high / 3);
    CHECK(shelf.env.config.get("/ui/continueReadingFolded", false) == Json(true));
    ContinueReading next;
    CHECK_FALSE(next.findChild<QAbstractButton*>("continueReadingHeading")->isChecked());
    heading->click();
    CHECK(cards->isVisible());
    // deleted: not in it any more
    lib.trashItems(shelf.env.lib, {own}, true);
    CHECK(QTest::qWaitFor([&] { return keys() == shelf.pdf + " " + longPdf; }));
}

TEST_CASE("library: a tab only passed by is not in Continue Reading")
{
    Shelf shelf;
    MainWindow window;
    window.resize(1200, 800);
    window.show();
    QApplication::processEvents();
    window.openNote(shelf.env.lib, qs(shelf.note));
    QTest::qWait(30);
    window.findChild<QTabWidget*>("mainTabs")->setCurrentIndex(0);
    auto* recent = window.findChild<ContinueReading*>();
    recent->refresh();
    CHECK(recent->read().empty());
    CHECK_FALSE(recent->isVisible());
}

namespace {

// A note whose displayed formulas are looked at by their numbers
struct NumberedNote : FormulaNote {
    using FormulaNote::FormulaNote;
    static QString own(const QString& latex) { return "<pre class=\"math\">$$" + latex.toHtmlEscaped() + "$$</pre>"; }
    // "a (1) b (-)": each formula, and its number as it is shown
    std::string numbers() const
    {
        std::string out;
        for (int i = 0; i < int(formulas().size()); ++i) {
            const auto tag = readFormulaTag(ss(latex(i)));
            out += (out.empty() ? "" : " ") + tag.body + " " + (tag.tagged ? shownFormulaNumber(tag) : "-");
        }
        return out;
    }
    std::string html() const { return ss(documentToNoteHtml(edit->document())); }
    void caret(int position)
    {
        QTextCursor c(edit->document());
        c.setPosition(position);
        edit->setTextCursor(c);
    }
    int words(const char* what) { return edit->document()->find(what).selectionStart(); }
};

} // namespace

TEST_CASE("formula numbers: counted down the note, and again with whatever is done, in the same step")
{
    NumberedNote note("<p>top</p>" + NumberedNote::own("a") + "<p>one</p>" + NumberedNote::own("b") + "<p>two</p>" + NumberedNote::own("c \\tag{7}") + "<p>three</p>" +
                      NumberedNote::own("d") + "<p>end " + NumberedNote::inLine("e") + "</p>");
    const auto before = note.html();
    CHECK(note.numbers() == "a - b - c (7) d - e -");
    // one, another before it, all
    note.edit->numberFormula(note.formulas()[1], true);
    CHECK(note.numbers() == "a - b (1) c (7) d - e -");
    CHECK(note.html().find("$$b \\tag{1{}}$$") != std::string::npos);
    note.edit->numberFormula(note.formulas()[0], true);
    CHECK(note.numbers() == "a (1) b (2) c (7) d - e -");
    note.edit->numberFormula(note.formulas()[1], false);
    CHECK(note.numbers() == "a (1) b - c (7) d - e -");
    note.choose("Number All Formulas on Lines of Their Own");
    CHECK(note.numbers() == "a (1) b (2) c (7) d (3) e -");
    const auto all = note.html();
    // undone one by one, and done again
    for (auto& was : {"a (1) b - c (7) d - e -", "a (1) b (2) c (7) d - e -", "a - b (1) c (7) d - e -", "a - b - c (7) d - e -"}) {
        note.edit->undo();
        CHECK(note.numbers() == was);
    }
    CHECK(note.html() == before);
    CHECK_FALSE(note.edit->document()->isUndoAvailable());
    for (int i = 0; i < 4; ++i) {
        REQUIRE(note.edit->document()->isRedoAvailable());
        note.edit->redo();
    }
    CHECK(note.html() == all);
    // one taken out: one step with the others' numbers, the cursor where it was
    const int at = note.formulas()[0];
    note.caret(at + 1);
    QTest::keyClick(note.edit, Qt::Key_Backspace);
    CHECK(note.numbers() == "b (1) c (7) d (2) e -");
    note.edit->undo();
    CHECK(note.html() == all);
    CHECK(note.edit->textCursor().position() == at + 1);
    note.edit->redo();
    CHECK(note.numbers() == "b (1) c (7) d (2) e -");
    note.edit->undo();
    // moved: cut and pasted further down
    QTextCursor c(note.edit->document());
    c.setPosition(at);
    c.setPosition(at + 1, QTextCursor::KeepAnchor);
    note.edit->setTextCursor(c);
    note.edit->cut();
    CHECK(note.numbers() == "b (1) c (7) d (2) e -");
    note.caret(note.words("three") + 5);
    QTest::keyClick(note.edit, Qt::Key_Return);
    note.edit->paste();
    CHECK(note.numbers() == "b (1) c (7) a (2) d (3) e -");
    // copied: another one
    note.caret(note.words("top") + 3);
    QTest::keyClick(note.edit, Qt::Key_Return);
    note.edit->paste();
    CHECK(note.numbers() == "a (1) b (2) c (7) a (3) d (4) e -");
    // none of those counted; the one by hand stays
    note.choose("Remove the Numbers");
    CHECK(note.numbers() == "a - b - c (7) a - d - e -");
    note.edit->undo();
    CHECK(note.numbers() == "a (1) b (2) c (7) a (3) d (4) e -");
    // the bars know what there is to do
    QMenu* menu = note.editor.findChild<QToolButton*>("noteFormula")->menu();
    emit menu->aboutToShow();
    for (auto* a : menu->actions()) {
        if (a->text() == "Number All Formulas on Lines of Their Own")
            CHECK_FALSE(a->isEnabled());
        if (a->text() == "Remove the Numbers")
            CHECK(a->isEnabled());
    }
}

TEST_CASE("formula numbers: one in single dollars that is a paragraph by itself has one, and is a displayed one then")
{
    const auto in = [](const char* latex) { return NumberedNote::inLine(latex); };
    NumberedNote note("<p>words " + in("w") + "</p><p>" + in("\\displaystyle a = \\frac{b}{c}") + "</p><p>" + in("d") + in("e") + "</p><ul><li>" + in("l") + "</li></ul><h2>" + in("h") +
                      "</h2><table><tr><td>" + in("t") + "</td></tr></table>" + NumberedNote::own("f") + "<p><span style=\"color: #ff6666\">" + in("\\displaystyle g") + "</span></p><blockquote><p>" + in("q") + "</p></blockquote><p>end</p>");
    const auto before = note.html();
    CHECK(note.numbers() == "w - \\displaystyle a = \\frac{b}{c} - d - e - l - h - t - f - \\displaystyle g - q -");
    note.choose("Number All Formulas on Lines of Their Own");
    CHECK(note.numbers() == "w - a = \\frac{b}{c} (1) d - e - l - h - t - f (2) g (3) q (4)");
    const auto html = note.html();
    for (auto* part : {"<pre class=\"math\">$$a = \\frac{b}{c} \\tag{1{}}$$</pre>", "<pre class=\"math\" style=\"color: #ff6666\">$$g \\tag{3{}}$$</pre>", "<pre class=\"math\">$$q \\tag{4{}}$$</pre>",
                       "<p>words <span class=\"math\">$w$</span></p>"}) {
        CAPTURE(part);
        CHECK(html.find(part) != std::string::npos);
    }
    note.edit->undo();
    CHECK(note.html() == before);
    // one of them, where it is in the menu
    CHECK(canHaveNumber(note.edit->document()->findBlock(note.formulas()[1])));
    for (int other : {0, 2, 4, 5, 6})
        CHECK_FALSE(canHaveNumber(note.edit->document()->findBlock(note.formulas()[size_t(other)])));
    note.edit->numberFormula(note.formulas()[1], true);
    CHECK(note.numbers() == "w - a = \\frac{b}{c} (1) d - e - l - h - t - f - \\displaystyle g - q -");
    note.edit->undo();
    CHECK(note.html() == before);
    // written with one that is to be counted
    note.caret(note.words("end") + 3);
    QTest::keyClick(note.edit, Qt::Key_Return);
    QTest::keyClicks(note.edit, "$n = 1 \\tag{}$");
    note.caret(0);
    CHECK(note.html().find("<pre class=\"math\">$$n = 1 \\tag{1{}}$$</pre>") != std::string::npos);
}

TEST_CASE("notes: $…$ written on a line by itself is $$…$$ once the line is left")
{
    NumberedNote note("<p>top</p><p>end</p>");
    const auto before = note.html();
    auto type = [&](const char* text) {
        note.caret(note.words("top") + 3);
        QTest::keyClick(note.edit, Qt::Key_Return);
        QTest::keyClicks(note.edit, text);
    };
    auto back = [&] {
        while (note.edit->document()->isUndoAvailable())
            note.edit->undo();
        CHECK(note.html() == before);
    };
    const std::string single = "<p><span class=\"math\">$a = b$</span></p>", own = "<pre class=\"math\">$$a = b$$</pre>";
    // Enter; it is a step of its own, and stays undone
    type("$a = b$");
    CHECK(note.html().find(single) != std::string::npos);
    QTest::keyClick(note.edit, Qt::Key_Return);
    CHECK(note.html().find(own) != std::string::npos);
    CHECK((note.edit->textCursor().blockFormat().alignment() & Qt::AlignHCenter) == 0);
    note.edit->undo();
    CHECK(note.html().find(single) != std::string::npos);
    QTest::keyClicks(note.edit, "x");
    note.caret(0);
    CHECK(note.html().find(single) != std::string::npos);
    back();
    // the cursor put elsewhere, with the keys or the mouse; the note left
    type("$a = b$");
    QTest::keyClick(note.edit, Qt::Key_Down);
    CHECK(note.html().find(own) != std::string::npos);
    back();
    type("$a = b$");
    QTest::mouseClick(note.edit->viewport(), Qt::LeftButton, {}, note.edit->cursorRect(QTextCursor(note.edit->document())).center());
    CHECK(note.html().find(own) != std::string::npos);
    back();
    type("$a = b$");
    note.editor.hide();
    CHECK(note.html().find(own) != std::string::npos);
    note.editor.show();
    note.edit->setFocus();
    back();
    // words beside it, before or after: as it is; and what was there before is let be
    for (auto* text : {"$a = b$ words", "so $a = b$", "$a = b$, $c$"}) {
        CAPTURE(text);
        type(text);
        QTest::keyClick(note.edit, Qt::Key_Return);
        CHECK(note.html().find("$$") == std::string::npos);
        back();
    }
    // in a list and in a table as well
    type("- $a = b$");
    note.caret(0);
    CHECK(note.html().find("<li><span class=\"math\">$a = b$</span></li>") != std::string::npos);
    back();
    // by the button; and numbered, where new ones are
    type("");
    note.edit->insertMath(false);
    QTest::keyClicks(note.edit, "a = b");
    note.caret(0);
    CHECK(note.html().find(own) != std::string::npos);
    back();
    note.env.config.set("/notes/numberFormulas", true);
    type("$a = b$");
    QTest::keyClick(note.edit, Qt::Key_Return);
    CHECK(note.html().find("$$a = b \\tag{1{}}$$") != std::string::npos);
    note.edit->undo();
    CHECK(note.html().find(single) != std::string::npos);
    back();
}

TEST_CASE("notes: $…$ that was there on a line by itself is let be")
{
    const std::string single = "<p><span class=\"math\">$a = b$</span></p>";
    NumberedNote old("<p>top</p><p>" + NumberedNote::inLine("a = b") + "</p><p>end</p>");
    old.caret(old.formulas()[0] + 1);
    old.caret(0);
    CHECK(old.html().find(single) != std::string::npos);
}

TEST_CASE("formula numbers: written in the source, by hand or to be counted, and taken out there")
{
    NumberedNote note("<p>top</p>" + NumberedNote::own("a = b") + "<p>mid</p>" + NumberedNote::own("c = d \\tag{1{}}") + "<p>end</p>");
    auto open = [&](int i) {
        QTest::mouseClick(note.edit->viewport(), Qt::LeftButton, {}, note.at(i ? "d" : "b", i, 0.8));
        REQUIRE(note.edit->writesFormula());
    };
    auto close = [&] {
        note.caret(0);
        CHECK_FALSE(note.edit->writesFormula());
    };
    open(1);  // (its source has the number, as it is stored)
    CHECK(note.edit->document()->toPlainText().contains("$$c = d \\tag{1{}}$$"));
    close();
    CHECK_FALSE(note.edit->document()->isUndoAvailable());
    open(0);
    QTextCursor c(note.edit->document());
    c.setPosition(note.words("a = b$$") + 5);
    note.edit->setTextCursor(c);
    QTest::keyClicks(note.edit, " \\tag{}");
    CHECK(note.numbers() == "c = d (1)");  // (it waits while one is written)
    close();
    CHECK(note.numbers() == "a = b (1) c = d (2)");
    note.edit->undo();
    CHECK(note.numbers() == "a = b - c = d (1)");
    note.edit->redo();
    CHECK(note.numbers() == "a = b (1) c = d (2)");
    // by hand: as it is
    open(0);
    c = note.edit->document()->find("\\tag{1{}}");
    REQUIRE_FALSE(c.isNull());
    note.edit->setTextCursor(c);
    QTest::keyClicks(note.edit, "\\tag{3.1}");
    close();
    CHECK(note.numbers() == "a = b (3.1) c = d (1)");
    // taken out
    open(1);
    c = note.edit->document()->find("\\tag{1{}}");
    REQUIRE_FALSE(c.isNull());
    note.edit->setTextCursor(c);
    QTest::keyClick(note.edit, Qt::Key_Delete);
    close();
    CHECK(note.numbers() == "a = b (3.1) c = d -");
    // several lines: the number is none of them
    open(1);
    c = note.edit->document()->find("= d");
    REQUIRE_FALSE(c.isNull());
    note.edit->setTextCursor(c);
    QTest::keyClicks(note.edit, "&= d \\\\ &= e \\tag{}");
    close();
    CHECK(note.numbers() == "a = b (3.1) \\begin{aligned} c &= d \\\\ &= e \\end{aligned} (1)");
}

TEST_CASE("formula numbers: new ones have one where that is wanted")
{
    NumberedNote note("<p>top</p>" + NumberedNote::own("a \\tag{1{}}") + "<p>end</p>");
    for (bool on : {false, true}) {
        CAPTURE(on);
        note.env.config.set("/notes/numberFormulas", on);
        note.caret(note.words("end") + 3);
        QTest::keyClick(note.edit, Qt::Key_Return);
        note.edit->insertMath(true);
        QTest::keyClicks(note.edit, "n");
        note.caret(0);
        CHECK(note.numbers() == (on ? "a (1) n (2)" : "a (1) n -"));
        note.edit->undo();
        CHECK(note.numbers() == "a (1)");
        note.caret(note.words("end") + 3);
        QTest::keyClick(note.edit, Qt::Key_Return);
        QTest::keyClicks(note.edit, "$$m$$");
        note.caret(0);
        CHECK(note.numbers() == (on ? "a (1) m (2)" : "a (1) m -"));
        while (note.edit->document()->isUndoAvailable())
            note.edit->undo();
        CHECK(note.numbers() == "a (1)");
        // one in a line has none, nor one that was there and is only changed
        note.caret(note.words("end") + 3);
        QTest::keyClicks(note.edit, " $k$");
        note.caret(0);
        CHECK(note.numbers() == "a (1) k -");
        while (note.edit->document()->isUndoAvailable())
            note.edit->undo();
        CHECK(note.numbers() == "a (1)");
    }
}

TEST_CASE("formula numbers: opened with others, shown as they are to be, and saved with the next change")
{
    Env env;
    const std::string html = "<div data-schema-version=\"9\"><p>top</p><pre class=\"math\">$$a \\tag{4{}}$$</pre><p>mid</p><pre class=\"math\">$$b \\tag{}$$</pre><p>end</p></div>";
    auto key = jstr(env.library.createNote(env.lib, html), "key");
    NoteEditor editor;
    editor.show();
    editor.setNote(env.lib, qs(key));
    auto* edit = editor.findChild<NoteTextEdit*>();
    CHECK(ss(documentToNoteHtml(edit->document())).find("$$a \\tag{1{}}$$") != std::string::npos);
    CHECK(ss(documentToNoteHtml(edit->document())).find("$$b \\tag{2{}}$$") != std::string::npos);
    editor.flush();
    CHECK(jstr(*env.library.item(env.lib, key), "note") == html);  // (only read)
    CHECK_FALSE(edit->document()->isUndoAvailable());
    edit->setFocus();
    QTest::keyClicks(edit, "x");
    editor.flush();
    CHECK(jstr(*env.library.item(env.lib, key), "note").find("$$b \\tag{2{}}$$") != std::string::npos);
}

TEST_CASE("formula numbers: at the end of the line, or under a formula that leaves no room; it is neither selected nor copied with some of it")
{
    const QString lone = "E = mc^2", wide = "p_\\theta(x_{0:T}) = p(x_T) \\prod_{t=1}^{T} p_\\theta(x_{t-1} \\mid x_t), \\quad q(x_t \\mid x_{t-1}) = \\mathcal{N}(x_t; \\sqrt{1-\\beta_t} x_{t-1}, \\beta_t I)";
    NumberedNote without("<p>top</p>" + NumberedNote::own(lone) + NumberedNote::own(wide) + "<p>end</p>", 700);
    NumberedNote with("<p>top</p>" + NumberedNote::own(lone + " \\tag{1{}}") + NumberedNote::own(wide + " \\tag{2{}}") + "<p>end</p>", 700);  // (its settings are those in use)
    auto shot = [](NumberedNote& note) {
        note.caret(0);
        return note.edit->viewport()->grab().toImage().convertToFormat(QImage::Format_RGB32);
    };
    auto ink = [](const QImage& image, QRect in) {
        QRect out;
        const QRgb ground = image.pixel(image.width() - 1, image.height() - 1);
        for (int y = std::max(0, in.top()); y <= std::min(image.height() - 1, in.bottom()); ++y)
            for (int x = std::max(0, in.left()); x <= std::min(image.width() - 1, in.right()); ++x)
                if (qAbs(qGray(image.pixel(x, y)) - qGray(ground)) > 60)
                    out |= QRect(x, y, 1, 1);
        return out;
    };
    for (int width : {700, 420}) {
        CAPTURE(width);
        for (auto* note : {&with, &without}) {
            note->editor.resize(width, 460);
            QApplication::processEvents();
        }
        const auto a = shot(with), b = shot(without);
        const auto rect = with.edit->formulaRect(with.formulas()[0]).toRect(), same = without.edit->formulaRect(without.formulas()[0]).toRect();
        CHECK(std::abs(rect.left() - same.left()) <= 4);  // (where it is without)
        CHECK(std::abs(rect.top() - same.top()) <= 1);  // (rounded)
        CHECK(rect.size() == same.size());
        const auto number = ink(a, QRect(rect.right() + 20, rect.top() - 4, a.width(), rect.height() + 8));
        CHECK(number.width() > 8);
        CHECK(number.right() > with.edit->viewport()->width() - 40);
        CHECK(ink(b, QRect(rect.right() + 20, rect.top() - 4, a.width(), rect.height() + 8)).isEmpty());
        // the wide one: beside it with 700, under it with 420, and never on it
        const auto broad = with.edit->formulaRect(with.formulas()[1]).toRect();
        const auto beside = ink(a, QRect(broad.right() + 2, broad.top(), a.width(), broad.height())), under = ink(a, QRect(a.width() - 60, broad.bottom() + 1, 60, 30));
        CHECK(beside.isEmpty() == (width == 420));
        CHECK(under.isEmpty() == (width == 700));
    }
    with.editor.resize(700, 460);
    QApplication::processEvents();
    // beside it nothing is opened; on its number it is
    const auto rect = with.edit->formulaRect(with.formulas()[0]).toRect();
    QTest::mouseClick(with.edit->viewport(), Qt::LeftButton, {}, QPoint(rect.left() - 60, rect.center().y()));
    CHECK_FALSE(with.edit->writesFormula());
    CHECK(with.edit->textCursor().position() == with.formulas()[0]);
    QTest::mouseClick(with.edit->viewport(), Qt::LeftButton, {}, QPoint(with.edit->viewport()->width() - 26, rect.center().y()));
    CHECK(with.edit->writesFormula());
    with.caret(0);
    QTest::mouseClick(with.edit->viewport(), Qt::LeftButton, {}, rect.center());
    CHECK(with.edit->writesFormula());
    with.caret(0);
    // some of it: without the number; coloured, or taken out, it keeps its own
    without.editor.resize(700, 460);
    QApplication::processEvents();
    for (auto* note : {&with, &without})
        note->drag(note->at("m", 0, 0.0), note->at("c", 0, 0.9));
    CHECK(ss(with.copied()) == "$mc^2$");
    CHECK(ss(without.copied()) == "$mc^2$");
    with.choose("Text: Red");
    CHECK(ss(with.latex(0)) == "E = \\textcolor{red}{mc^2} \\tag{1{}}");
    with.edit->undo();
    with.drag(with.at("m", 0, 0.0), with.at("m", 0, 1.0));
    QTest::keyClick(with.edit, Qt::Key_Delete);
    CHECK(ss(with.latex(0)) == "E = c^2 \\tag{1{}}");
    with.edit->undo();
    CHECK(ss(with.latex(0)) == "E = mc^2 \\tag{1{}}");
}

TEST_CASE("references: a link that says a formula's number, whatever that is by then; followed, and back")
{
    std::string filler;
    for (int i = 0; i < 25; ++i)
        filler += "<p>Words between them, line " + std::to_string(i) + "</p>";
    NumberedNote note("<h2>First part</h2><p>top</p>" + NumberedNote::own("a") + qs(filler) + "<h2>Second part</h2>" + NumberedNote::own("b") + "<p>see </p><p>end</p>");
    auto* edit = note.edit;
    const auto before = note.html();
    auto see = [&] { return edit->document()->find("see").block(); };
    auto put = [&] {
        note.caret(see().position() + see().length() - 1);
    };
    // to one that has no number yet: it has one then; one step
    put();
    edit->referToFormula(note.formulas()[1]);
    CHECK(note.numbers() == "a - b (1)");
    CHECK(ss(see().text()).substr(0, 7) == "see (1)");
    QTest::keyClicks(edit, " on");  // (what is typed next is no link)
    CHECK(see().text().endsWith("(1) on"));
    CHECK(note.html().find("?formula=") != std::string::npos);
    CHECK(note.html().find("\">(1)</a> on</p>") != std::string::npos);
    while (edit->document()->isUndoAvailable())
        edit->undo();
    CHECK(note.html() == before);
    put();
    edit->referToFormula(note.formulas()[1]);
    // another before it, in the same step
    edit->numberFormula(note.formulas()[0], true);
    CHECK(note.numbers() == "a (1) b (2)");
    CHECK(see().text().endsWith("(2)"));
    edit->undo();
    CHECK(note.numbers() == "a - b (1)");
    CHECK(see().text().endsWith("(1)"));
    edit->redo();
    CHECK(see().text().endsWith("(2)"));
    // Backspace after it, or Delete before it, takes all of it
    for (bool back : {true, false}) {
        CAPTURE(back);
        note.caret(see().position() + (back ? see().length() - 1 : 4));
        QTest::keyClick(edit, back ? Qt::Key_Backspace : Qt::Key_Delete);
        CHECK(ss(see().text()) == "see ");
        edit->undo();
        CHECK(see().text().endsWith("(2)"));
    }
    QTextCursor c(edit->document());
    // cut: it says so; pasted elsewhere, it is that one again
    c.setPosition(note.formulas()[1]);
    c.setPosition(note.formulas()[1] + 1, QTextCursor::KeepAnchor);
    edit->setTextCursor(c);
    edit->cut();
    CHECK(see().text().endsWith("(?)"));
    note.caret(note.words("top") + 3);
    QTest::keyClick(edit, Qt::Key_Return);
    edit->paste();
    CHECK(note.numbers() == "b (1) a (2)");
    CHECK(see().text().endsWith("(1)"));
    // a copy of it is another
    note.caret(note.words("end") + 3);
    QTest::keyClick(edit, Qt::Key_Return);
    edit->paste();
    CHECK(note.numbers() == "b (1) a (2) b (3)");
    CHECK(see().text().endsWith("(1)"));
    note.caret(note.words("top"));
    edit->paste();
    CHECK(note.html().find("$b$</span>top</p>") != std::string::npos);  // (beside words, it is none of them)
    edit->undo();
    // saved and opened again it is the same; changed elsewhere, it is set right as it is opened
    const auto kept = note.html();
    QTextDocument again;
    again.setDefaultStyleSheet(noteStyleSheet());
    again.setProperty(kNoteLinkProperty, edit->document()->property(kNoteLinkProperty));
    again.setHtml(noteHtmlForEditor(qs(kept), note.env.lib, &again));
    prepareNote(&again);
    CHECK(ss(documentToNoteHtml(&again)) == kept);
    auto other = kept;
    other.replace(other.find(">(1)</a>"), 8, ">(9)</a>");
    again.setHtml(noteHtmlForEditor(qs(other), note.env.lib, &again));
    prepareNote(&again);
    CHECK(ss(documentToNoteHtml(&again)) == kept);
    CHECK(settleNoteFormulas(kept, ss(edit->document()->property(kNoteLinkProperty).toString())) == kept);

    // followed by a click; Ctrl+Left leads back, Ctrl+Right there again, until one goes on otherwise
    note.editor.resize(700, 300);
    put();
    edit->ensureCursorVisible();
    QApplication::processEvents();
    const int from = edit->verticalScrollBar()->value(), caret = edit->textCursor().position();
    CHECK(from > 100);
    QTextCursor link(edit->document());
    link.setPosition(see().position() + 5);
    const auto spot = edit->cursorRect(link).center() + QPoint(2, 0);
    REQUIRE(edit->anchorAt(spot).contains("?formula="));
    QTest::mouseClick(edit->viewport(), Qt::LeftButton, {}, spot);
    QApplication::processEvents();
    CHECK(edit->textCursor().position() == note.formulas()[0]);
    CHECK(edit->verticalScrollBar()->value() < 60);
    QTest::keyClick(edit, Qt::Key_Left, Qt::ControlModifier);
    CHECK(std::abs(edit->verticalScrollBar()->value() - from) < 30);
    QTest::keyClick(edit, Qt::Key_Right, Qt::ControlModifier);
    CHECK(edit->textCursor().position() == note.formulas()[0]);
    QTest::keyClick(edit, Qt::Key_Left, Qt::ControlModifier);
    note.caret(caret);
    QTest::keyClick(edit, Qt::Key_Home);
    QTest::keyClick(edit, Qt::Key_Right, Qt::ControlModifier);  // (by a word)
    CHECK(edit->textCursor().positionInBlock() == 4);
    // a heading
    note.caret(note.words("end"));
    edit->referToHeading("First part");
    CHECK(note.html().find("?heading=First%20part\">First part</a>") != std::string::npos);
    CHECK(edit->followHere(linkToHeading(edit->document(), "First part")));
    CHECK(edit->textCursor().block().text() == "First part");
    CHECK(edit->canGoBack());
    CHECK_FALSE(edit->followHere("https://example.org"));
    CHECK_FALSE(edit->followHere("ournotes://item/other/ABCD2345?formula=k3"));
    // in a menu, as they look
    QMenu menu;
    edit->fillFormulas(&menu);
    auto* list = menu.findChild<QListWidget*>("formulaChoice");
    REQUIRE(list);
    CHECK(list->count() == 3);
    list->grab();
    put();
    emit list->itemClicked(list->item(1));
    QApplication::processEvents();
    CHECK(see().text().endsWith("(2)"));
}

TEST_CASE("references: from another note, and in a tab opened at the place")
{
    Env env;
    auto html = [](const std::string& body) { return "<div data-schema-version=\"9\">" + body + "</div>"; };
    std::string lines;
    for (int i = 0; i < 60; ++i)
        lines += "<p>line " + std::to_string(i) + "</p>";
    const auto there = jstr(env.library.createNote(env.lib, html("<p>There</p>" + lines + "<pre class=\"math\">$$x \\tag{1{}}$$</pre><pre class=\"math\">$$y \\tag{2{}\\vphantom{k3}}$$</pre><h2>Its end</h2><p>e</p>" + lines)), "key");
    const auto url = "ournotes://item/" + env.library.library(env.lib)->uid + "/" + there;
    const auto here = jstr(env.library.createNote(env.lib, html("<p>Here <a href=\"" + url + "?formula=k3\">(7)</a></p>")), "key");
    MainWindow window;
    window.resize(1000, 500);
    window.show();
    window.openNote(env.lib, qs(here));
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    auto edit = [&] { return tabs->currentWidget()->findChild<NoteTextEdit*>(); };
    CHECK(edit()->toPlainText() == "Here (2)");  // (as it is there)
    window.openLink(QUrl(qs(url + "?formula=k3")));
    QApplication::processEvents();
    REQUIRE(qobject_cast<NoteTab*>(tabs->currentWidget())->noteKey() == qs(there));
    auto seen = [&](const QString& words) {
        const auto r = edit()->cursorRect(edit()->textCursor());
        return r.top() >= 0 && r.bottom() <= edit()->viewport()->height() && (words.isEmpty() || edit()->textCursor().block().text() == words);
    };
    CHECK(seen({}));
    CHECK(edit()->textCursor().position() == placeOfLink(edit()->document(), qs(url + "?formula=k3")));
    window.openLink(QUrl(qs(url + "?heading=its%20end")));
    QApplication::processEvents();
    CHECK(tabs->count() == 3);
    CHECK(seen("Its end"));
}

TEST_CASE("references, numbers: what is done in a formula's menu leaves the note where it is, the text cursor far away")
{
    std::string filler;
    for (int i = 0; i < 60; ++i)
        filler += "<p>line " + std::to_string(i) + "</p>";
    NumberedNote note("<p>top</p>" + qs(filler) + NumberedNote::own("a \\tag{1{}}") + NumberedNote::own("b") + "<p>after</p>" + qs(filler));
    auto* edit = note.edit;
    auto* bar = edit->verticalScrollBar();
    note.caret(0);
    auto look = [&] {
        note.caret(0);
        bar->setValue(bar->value() + edit->cursorRect([&] { QTextCursor c(edit->document()); c.setPosition(note.formulas()[0]); return c; }()).top() - 120);
        QApplication::processEvents();
        return bar->value();
    };
    const int seen = look();
    REQUIRE(seen > 300);
    auto still = [&] {
        QTest::qWait(20);
        CHECK(std::abs(bar->value() - seen) <= 3);
    };
    // copied: the number, linked; the note and the text cursor stay
    edit->copyReference(note.formulas()[0]);
    still();
    CHECK(edit->textCursor().position() == 0);
    CHECK(QApplication::clipboard()->text() == "(1)");
    CHECK(QApplication::clipboard()->mimeData()->html().contains("?formula="));
    // the name it has for that is no step of its own to undo after another
    note.caret(note.words("after"));
    QTest::keyClicks(edit, "x");
    const int steps = edit->document()->availableUndoSteps();
    look();
    edit->copyReference(note.formulas()[1]);  // (this one gets a number: that is one)
    still();
    CHECK(note.numbers() == "a (1) b (2)");
    CHECK(edit->document()->availableUndoSteps() > steps);
    edit->undo();
    CHECK(note.numbers() == "a (1) b -");
    still();
    // numbered, and undone
    look();
    edit->numberFormula(note.formulas()[1], true);
    still();
    CHECK(edit->textCursor().position() == 0);
    edit->undo();
    still();
    look();
    edit->numberFormulas(true);
    still();
    edit->undo();
    still();
    CHECK(note.numbers() == "a (1) b -");
    // pasted: what was copied leads there
    edit->copyReference(note.formulas()[0]);
    note.caret(note.words("top") + 3);
    edit->paste();
    CHECK(edit->document()->begin().text() == "top(1)");
}

TEST_CASE("reading time: a PDF read aloud in front counts by itself; paused, in another tab or behind a window it does not")
{
    app();
    FakeSpeaker::InTests fake;
    Env env;
    TempDir tmp;
    auto file = tmp.path / "paper.pdf";
    writeSamplePdf(file);
    auto parent = env.library.createItem(env.lib, Json{{"itemType", "journalArticle"}, {"title", "Paper"}});
    auto key = jstr(env.library.importAttachment(env.lib, file, jstr(parent, "key")), "key");
    MainWindow window;
    window.resize(1200, 800);
    window.show();
    window.activateWindow();
    REQUIRE(QTest::qWaitFor([&] { return QApplication::activeWindow() == &window && qApp->applicationState() == Qt::ApplicationActive; }));
    auto* timer = window.findChild<ReadingTimer*>();
    REQUIRE(timer);
    ReadingClock c;
    timer->clock = [&] { return c.now; };
    const auto day = QDate(2026, 11, 7);
    window.openAttachment(env.lib, qs(key));
    auto* tabs = window.findChild<QTabWidget*>("mainTabs");
    auto* reader = qobject_cast<ReaderTab*>(tabs->currentWidget());
    REQUIRE(reader);
    timer->activity();
    REQUIRE(timer->reading());
    auto* aloud = reader->view()->readAloud();
    REQUIRE(aloud->start(0, 0));
    FakeSpeaker::last()->say(0);
    REQUIRE(aloud->state() == ReadAloud::Reading);
    CHECK(timer->listening());
    c.pass(*timer, 1200);  // twenty minutes, nothing touched
    CHECK(timer->reading());
    CHECK(timer->secondsOn(day) == 1200);
    aloud->pause();
    CHECK_FALSE(timer->listening());
    c.pass(*timer, 600);
    CHECK_FALSE(timer->reading());
    CHECK(timer->secondsOn(day) == 1200 + 180);
    // the library in front, and another window: at once
    aloud->resume();
    timer->activity();
    c.pass(*timer, 60);
    tabs->setCurrentIndex(0);
    CHECK_FALSE(timer->reading());
    CHECK_FALSE(timer->listening());
    tabs->setCurrentWidget(reader);
    CHECK(timer->reading());
    c.pass(*timer, 60);
    QWidget other;
    other.show();
    other.activateWindow();
    REQUIRE(QTest::qWaitFor([&] { return QApplication::activeWindow() == &other; }));
    CHECK_FALSE(timer->reading());
    c.pass(*timer, 600);
    CHECK(timer->secondsOn(day) == 1380 + 120);
    aloud->stop();
}

TEST_CASE("math text: runs put together are taken apart as they were")
{
    using R = MathTextRun;
    const std::vector<std::vector<R>> cases = {
        {{R::Text, "1. Score: "}, {R::Inline, "\\nabla_x \\log p"}, {R::Text, " of it"}},
        {{R::Inline, "x"}, {R::Text, "2 is no formula's end"}},
        {{R::Text, "costs $5 and $6, "}, {R::Inline, "y_1"}},
        {{R::Text, "a backslash \\"}, {R::Inline, "z"}},
    };
    for (auto& runs : cases) {
        const auto text = asMathText(runs);
        CAPTURE(ss(text));
        auto back = mathTextRuns(text);
        REQUIRE(back.size() == runs.size());
        for (size_t i = 0; i < runs.size(); ++i) {
            CHECK(back[i].kind == runs[i].kind);
            CHECK(back[i].text.remove(QChar(0x2060)) == runs[i].text);
        }
    }
    // two side by side stay two
    auto two = mathTextRuns(asMathText({{R::Inline, "a"}, {R::Inline, "b"}}));
    CHECK(std::count_if(two.begin(), two.end(), [](auto& r) { return r.kind == R::Inline; }) == 2);
}

TEST_CASE("notes: a heading's formulas are drawn beside the note, and in the list of headings to link to")
{
    app();
    Env env;
    const std::string html =
        "<h1>Title</h1><p>a</p>"
        "<h2>1. Score <span class=\"math\">$\\nabla_x \\log p(x)$</span></h2><p>b</p>"
        "<h3>6.2 With <span class=\"math\">$\\epsilon$</span> written anew</h3><p>c</p>"
        "<h3>6.3 A tall one <span class=\"math\">$\\frac{\\frac{a}{b}}{\\sum_{i=1}^{n} x_i}$</span></h3><p>d</p>"
        "<h3>6.4 One that is far too long for the room there is beside a note, whatever <span class=\"math\">$E=mc^2$</span></h3><p>e</p>"
        "<h3>7 costs $5 &amp; more</h3><p>f</p>";
    auto key = qs(jstr(env.library.createNote(env.lib, html), "key"));
    NoteEditor note;
    note.resize(1100, 700);
    note.setNote(env.lib, key);
    note.show();
    auto* outline = note.findChild<NoteOutline*>();
    REQUIRE(outline);
    REQUIRE(outline->isVisible());
    REQUIRE(outline->count() == 6);
    const auto& headings = outline->headings();
    CHECK(headings[0].drawn.isEmpty());
    CHECK(headings[1].text == "1. Score \\nabla_x \\log p(x)");  // (the words a link leads to)
    CHECK(headings[1].drawn == "1. Score $\\nabla_x \\log p(x)$");
    CHECK(headings[2].drawn == "6.2 With $\\epsilon$ written anew");
    CHECK(headings[5].drawn.isEmpty());
    // each row alike high, whatever is in it; the ink of a row stays in it
    const int high = outline->sizeHintForRow(0);
    for (int i = 0; i < outline->count(); ++i)
        CHECK(outline->visualItemRect(outline->item(i)).height() == high);
    // drawn: as wide as its letters and its formula, not as its source
    auto inked = [](const QString& text, QSizeF size, bool line) {
        QImage image(size.toSize(), QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter p(&image);
        QFont font = QApplication::font();
        if (line)
            drawMathLine(&p, QRectF({}, size), text, font, Qt::black, 1);
        else
            p.drawText(QRectF({}, size), Qt::AlignLeft | Qt::AlignVCenter, text);
        p.end();
        QRect all;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (qGray(image.pixel(x, y)) < 128)
                    all |= QRect(x, y, 1, 1);
        return all;
    };
    const auto drawn = inked(headings[1].drawn, {600, 30}, true), source = inked(headings[1].text, {600, 30}, false);
    CHECK(drawn.width() > 60);
    CHECK(drawn.width() < source.width() * 0.9);
    // words without a formula: where they would be without this
    const auto plain = inked("Plain words", {600, 30}, true), as = inked("Plain words", {600, 30}, false);
    CHECK(std::abs(plain.top() - as.top()) <= 1);
    CHECK(std::abs(plain.width() - as.width()) <= 1);
    // a tall one is made as low as the row
    const auto tall = inked(headings[3].drawn, {600, 24}, true);
    CHECK(tall.top() >= 0);
    CHECK(tall.height() <= 24);
    CHECK(tall.top() > 0);
    CHECK(tall.bottom() < 23);
    // no room: cut, within its width, with the sign for it
    for (int width : {30, 80, 120, 200, 300}) {
        CAPTURE(width);
        const auto cut = inked(headings[4].drawn, {qreal(width), 30}, true);
        CHECK(cut.right() < width);
        CHECK(cut.width() > width / 3);
    }
    // the list to choose one from, to link to it
    auto* edit = note.findChild<NoteTextEdit*>();
    QMenu menu;
    edit->fillHeadings(&menu);
    auto* list = menu.findChild<QListWidget*>("headingChoice");
    REQUIRE(list);
    REQUIRE(list->count() == 6);
    auto cursor = edit->textCursor();
    cursor.movePosition(QTextCursor::End);
    edit->setTextCursor(cursor);
    emit list->itemClicked(list->item(2));
    emit list->itemActivated(list->item(2));  // (one click is both, on some desktops)
    QTest::qWait(30);
    CHECK(edit->document()->lastBlock().text() == "f6.2 With \\epsilon written anew");
    if (std::getenv("OURNOTES_SCREENSHOT")) {
        QTest::qWait(300);
        note.grab().save(QString::fromLocal8Bit(std::getenv("OURNOTES_SCREENSHOT")));
    }
}

TEST_CASE("notes: one made larger or smaller opens so the next time; the others as the preferences say")
{
    app();
    Env env;
    auto make = [&](const char* html) { return qs(jstr(env.library.createNote(env.lib, html), "key")); };
    const auto a = make("<h1>A</h1><p>one</p>"), b = make("<p>two</p>"), c = make("<p>three</p>");
    {
        NoteEditor note;
        note.setNote(env.lib, a);
        CHECK(note.zoom() == 100);
        note.findChild<NoteTextEdit*>()->zoomBy(1);
        note.findChild<NoteTextEdit*>()->zoomBy(1);
        CHECK(note.zoom() == 125);
        // another in the same place: its own size, not that one's
        note.setNote(env.lib, b);
        CHECK(note.zoom() == 100);
        CHECK(note.findChild<QToolButton*>("noteZoom")->text() == "100%");
        note.findChild<NoteTextEdit*>()->zoomBy(-1);
        CHECK(note.zoom() == 90);
        note.setNote(env.lib, a);
        CHECK(note.zoom() == 125);
        CHECK(note.findChild<QToolButton*>("noteZoom")->text() == "125%");
    }
    // written, for the next start of the program
    Config kept(env.config.path());
    CHECK(kept.get("/notes/zooms", Json::array()).size() == 2);
    {
        NoteTab tab(env.lib, a);
        CHECK(tab.editor()->zoom() == 125);
        NoteTab other(env.lib, b), third(env.lib, c);
        CHECK(other.editor()->zoom() == 90);
        CHECK(third.editor()->zoom() == 100);
        // the preferences' size is that of those without one
        env.config.set("/notes/zoom", 150);
        emit AppContext::get().appearanceChanged();
        CHECK(tab.editor()->zoom() == 125);
        CHECK(third.editor()->zoom() == 150);
        // the percentage clicked: as those again, from now on
        tab.editor()->findChild<QToolButton*>("noteZoom")->click();
        CHECK(tab.editor()->zoom() == 150);
    }
    CHECK_FALSE(NoteEditor::zoomOf(a));
    CHECK(NoteEditor::zoomOf(b) == 90);
    // and the note itself is not touched
    CHECK(jstr(*env.library.item(env.lib, ss(a)), "note") == "<h1>A</h1><p>one</p>");
}

TEST_CASE("notes: a place in one is found again in it, written in since or not")
{
    app();
    Env env;
    QTextDocument doc;
    auto show = [&](const std::string& html) {
        doc.setHtml(noteHtmlForEditor(QString::fromStdString(html), env.lib, &doc));
        prepareNote(&doc);
    };
    auto at = [&](const char* words, int more = 0) {
        const auto c = doc.find(words);
        REQUIRE_FALSE(c.isNull());
        return c.selectionStart() + more;
    };
    SUBCASE("anywhere in it, the very letter")
    {
        show(longNote());
        for (auto b = doc.begin(); b.isValid(); b = b.next())
            for (int letter : {0, 1, 7, b.length() - 1})
                if (letter < b.length() && b.length() > 1) {
                    CAPTURE(b.text().toStdString());
                    CHECK(positionOfNotePlace(&doc, notePlaceAt(&doc, b.position() + letter)) == b.position() + letter);
                }
    }
    SUBCASE("more put in above it, or taken out")
    {
        show(longNote());
        const auto place = notePlaceAt(&doc, at("8.3") + 20);  // (in the paragraph, which begins as all the others do)
        const auto words = doc.findBlock(at("8.3") + 20).text();
        CHECK(jstr(place, "heading") == "8.3");
        show("<p>new</p><p>and new</p><h2>0 Part</h2><p>Words that go on</p>" + longNote());
        int now = positionOfNotePlace(&doc, place);
        CHECK(doc.findBlock(now).text() == words);
        CHECK(doc.findBlock(now).previous().text() == "8.3");
        CHECK(now - doc.findBlock(now).position() == jint(place, "letter"));
        show(longNote().substr(longNote().find("<h2>5 Part")));
        now = positionOfNotePlace(&doc, place);
        CHECK(doc.findBlock(now).previous().text() == "8.3");
    }
    SUBCASE("a formula by its LaTeX, whatever its number is by then")
    {
        show("<p>a</p><pre class=\"math\">$$x\\tag{1{}}$$</pre><p>b</p><pre class=\"math\">$$y\\tag{2{}}$$</pre><p>c</p>");
        const auto place = notePlaceAt(&doc, at("b") + 2);
        CHECK(jstr(place, "words") == "$y$");
        show("<p>a</p><pre class=\"math\">$$z\\tag{1{}}$$</pre><p>new</p><pre class=\"math\">$$x\\tag{2{}}$$</pre><p>b</p>"
             "<pre class=\"math\">$$y\\tag{3{}}$$</pre><p>c</p>");
        CHECK(positionOfNotePlace(&doc, place) == at("b") + 2);
    }
    SUBCASE("the paragraph written anew, or the note much shorter: about there, and never past its end")
    {
        show("<p>one</p><p>two</p><p>three and more</p><p>four</p>");
        const auto place = notePlaceAt(&doc, at("more"));
        show("<p>one</p><p>two</p><p>3</p><p>four</p>");
        CHECK(doc.findBlock(positionOfNotePlace(&doc, place)).text() == "3");
        show("<p>one</p>");
        CHECK(positionOfNotePlace(&doc, place) <= doc.characterCount() - 1);
        show("");
        CHECK(positionOfNotePlace(&doc, place) == 0);
    }
    SUBCASE("an empty line: what follows it; its beginning; what is no place")
    {
        show("<p>one</p><p></p><p></p><p>two</p>");
        CHECK(positionOfNotePlace(&doc, notePlaceAt(&doc, at("one") + 5)) == at("two"));
        CHECK(positionOfNotePlace(&doc, notePlaceAt(&doc, 0)) == 0);
        for (auto& odd : {Json(), Json(3), Json("x"), Json::array(), Json::object(), Json{{"block", -4}, {"words", "?"}, {"letter", -9}},
                          Json{{"block", 1e12}, {"words", "?"}, {"letter", 1e12}}, Json{{"block", "a"}, {"words", 3}, {"letter", nullptr}}}) {
            CAPTURE(odd.dump());
            const int p = positionOfNotePlace(&doc, odd);
            CHECK(p >= 0);
            CHECK(p < doc.characterCount());
        }
        // cut in the middle of nothing: a letter of two halves is whole or not there
        std::string smiles;
        for (int i = 0; i < 50; ++i)
            smiles += "\xF0\x9F\x99\x82";
        for (const char* before : {"", "x"}) {
            show("<p>one</p><p>" + (before + smiles) + "</p>");
            const auto place = notePlaceAt(&doc, 6);
            CHECK(Json::parse(place.dump()) == place);
            CHECK(positionOfNotePlace(&doc, place) == 6);
        }
    }
}

TEST_CASE("notes: one opens where it was left, in a window of any width and at any text size")
{
    app();
    Env env;
    const auto long1 = qs(jstr(env.library.createNote(env.lib, longNote()), "key"));
    const auto short1 = qs(jstr(env.library.createNote(env.lib, "<p>short</p>"), "key"));
    auto kept = [&](const QString& key) { return env.library.setting(env.lib, "lastNotePlace_" + ss(key)); };
    auto edit = [](NoteEditor& n) { return n.findChild<NoteTextEdit*>(); };
    auto heading = [&](NoteEditor& n) {  // the last one that is at the top or above
        auto b = edit(n)->document()->findBlock(n.place());
        while (b.isValid() && b.blockFormat().headingLevel() != 3)
            b = b.previous();
        return b.text();
    };
    auto to = [&](NoteEditor& n, const char* words) {
        const auto c = edit(n)->document()->find(words);
        auto* bar = edit(n)->verticalScrollBar();
        bar->setValue(bar->value() + edit(n)->cursorRect(c).top());
    };
    Json place;
    {
        NoteEditor note;
        note.resize(1000, 700);
        note.show();
        note.setNote(env.lib, long1);
        QTest::qWait(30);
        CHECK(edit(note)->verticalScrollBar()->value() == 0);
        note.hide();
        CHECK(kept(long1).is_null());  // (nothing moved)
        note.show();
        to(note, "7.2");
        CHECK(kept(long1).is_null());
        // written once one stays there
        CHECK(QTest::qWaitFor([&] { return !kept(long1).is_null(); }, 4000));
        CHECK(jstr(kept(long1), "words") == "7.2");
        // and at once when another is shown in its place
        to(note, "8.3");
        note.setNote(env.lib, short1);
        CHECK(jstr(kept(long1), "words") == "8.3");
        CHECK(kept(short1).is_null());
        note.setNote(env.lib, long1);
        CHECK(heading(note) == "8.3");
        CHECK(edit(note)->textCursor().position() == note.place());  // (what is typed is typed there)
        place = kept(long1);
    }
    CHECK(kept(long1) == place);
    // in others, opened before they are shown, and made wider and narrower: there, and nothing written
    for (int width : {1500, 420, 800})
        for (int zoom : {100, 175}) {
            CAPTURE(width);
            CAPTURE(zoom);
            env.config.set("/notes/zoom", zoom);
            NoteEditor note;
            note.setNote(env.lib, long1);
            note.resize(width, 640);
            note.show();
            QTest::qWait(30);
            CHECK(heading(note) == "8.3");
            CHECK(std::abs(edit(note)->cursorRect(edit(note)->document()->find("8.3")).top()) <= 2);
            note.resize(1100, 700);
            QTest::qWait(10);
            CHECK(heading(note) == "8.3");
            note.hide();
            CHECK(kept(long1) == place);
        }
    env.config.set("/notes/zoom", 100);
    // read on elsewhere: there
    {
        auto other = place;
        other["words"] = other["heading"] = "3.1";
        env.library.setSetting(env.lib, "lastNotePlace_" + ss(long1), other);
        NoteEditor note;
        note.resize(900, 640);
        note.show();
        note.setNote(env.lib, long1);
        CHECK(heading(note) == "3.1");
        // a heading gone to, a link followed, and back: each is a move
        note.follow(linkToHeading(edit(note)->document(), "9.4"));
        note.hide();
        CHECK(jstr(kept(long1), "heading") != "3.1");
        note.show();
        // its end, which is not at the top: seen again
        edit(note)->verticalScrollBar()->setValue(edit(note)->verticalScrollBar()->maximum());
        note.hide();
        note.show();
        note.setNote(env.lib, short1);
        note.setNote(env.lib, long1);
        CHECK(edit(note)->verticalScrollBar()->value() >= edit(note)->verticalScrollBar()->maximum() - 40);
        // back at its beginning: there
        edit(note)->verticalScrollBar()->setValue(0);
        note.setNote(env.lib, short1);
        note.setNote(env.lib, long1);
        CHECK(edit(note)->verticalScrollBar()->value() == 0);
        // changed elsewhere while it is open: it stays, and is written in where one is
        to(note, "5.1");
        note.flush();
        env.library.saveNote(env.lib, *env.library.item(env.lib, ss(long1)), "<p>more</p>" + longNote());
        QTest::qWait(20);
        note.setNote(env.lib, short1);
        note.setNote(env.lib, long1);
        CHECK(heading(note) == "5.1");
    }
    // the note is not touched by it, and one that is gone keeps nothing
    CHECK(jstr(*env.library.item(env.lib, ss(long1)), "note") == "<p>more</p>" + longNote());
    {
        NoteEditor note;
        note.resize(900, 640);
        note.show();
        note.setNote(env.lib, long1);
        to(note, "2.1");
        const auto before = kept(long1);
        env.library.eraseItems(env.lib, {ss(long1)});
        note.hide();
        CHECK(kept(long1) == before);
    }
}
