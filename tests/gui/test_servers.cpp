// Signing in with a code, the key for Google and what it is used for, in the desktop's windows.
#include <doctest.h>

#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QTest>
#include <QTimer>

#include "../core/test_helpers.h"
#include "../sync/served.h"
#include "core/login_link.h"
#include "core/qr_code.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/look.h"
#include "gui/preferences.h"
#include "gui/server_dialogs.h"
#include "gui/signing_in.h"
#include "gui/storage_window.h"
#include "gui/sync_controller.h"
#include "gui/theme.h"
#include "gui/translation.h"

using namespace on;
using namespace on::gui;
using on::test::FakeGoogle;
using on::test::Ournotesd;

namespace {

struct Place {
    TempDir dir;
    Config config{dir.path / "config.json"};
    Library library{dir.path / "data"};
    AppContext context{config, library};
    Place() { config.set("/sync/auto", false); }
};

void snapshot(QWidget& w, const char* name)
{
    if (auto dir = qEnvironmentVariable("OURNOTES_TEST_SNAPSHOT_DIR"); !dir.isEmpty())
        w.grab().save(dir + "/" + name + ".png");
}

QString codeIn(const QImage& picture)
{
    auto gray = picture.convertToFormat(QImage::Format_Grayscale8);
    auto text = qr::decode(gray.constBits(), gray.width(), gray.height(), (int)gray.bytesPerLine());
    return text ? qs(*text) : QString();
}

template <typename T>
T* in(QWidget& w, const char* name)
{
    auto* found = w.findChild<T*>(name);
    REQUIRE(found);
    return found;
}

// What is done in the window that opens (and runs its own event loop) next
void whenOpen(std::function<void(QDialog&)> act)
{
    QTimer::singleShot(50, qApp, [act = std::move(act)] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) {
            whenOpen(act);
            return;
        }
        act(*dialog);
    });
}

QPushButton* ok(QDialog& d)
{
    auto* box = d.findChild<QDialogButtonBox*>();
    REQUIRE(box);
    return box->button(QDialogButtonBox::Ok);
}

} // namespace

TEST_CASE("a code for another device: a QR code, its link, and a new one")
{
    Place place;
    TempDir served;
    Ournotesd server(served.path);
    SignInCodeDialog dialog(server.target("laptop"));
    dialog.QWidget::show();
    auto* link = in<QLineEdit>(dialog, "signInLinkMade");
    auto* picture = in<QLabel>(dialog, "signInPicture");
    CHECK(picture->text().contains("Asking"));
    REQUIRE(QTest::qWaitFor([&] { return !link->text().isEmpty(); }, 5000));
    auto parsed = parseLoginLink(ss(link->text()));
    REQUIRE(parsed);
    CHECK(parsed->server == server.web.url);
    CHECK(parsed->user == "ada");
    CHECK(codeIn(picture->pixmap().toImage()) == link->text());
    CHECK(in<QLabel>(dialog, "signInLeft")->text().contains(":"));
    auto about = in<QLabel>(dialog, "signInAbout")->text();
    CHECK(about.contains("no other device"));  // (127.0.0.1)
    CHECK(about.contains("as ada"));
    snapshot(dialog, "sign-in-code");
    auto first = link->text();
    in<QPushButton>(dialog, "signInAgain")->click();
    REQUIRE(QTest::qWaitFor([&] { return !link->text().isEmpty() && link->text() != first; }, 5000));
    // it signs in, and is a device of its own
    auto target = signInWith(*parseLoginLink(ss(link->text())), "phone");
    CHECK(target.username == "ada");
    CHECK(server.store.tokens("ada").size() == 2);
    // a server that is not there, one that knows this device no more
    auto gone = server.target();
    gone.token = "bogus";
    SignInCodeDialog refused(gone);
    REQUIRE(QTest::qWaitFor([&] { return !in<QLabel>(refused, "signInAbout")->text().isEmpty(); }, 5000));
    CHECK(in<QLabel>(refused, "signInAbout")->text().contains("token"));
    CHECK(in<QLineEdit>(refused, "signInLinkMade")->text().isEmpty());
}

TEST_CASE("a server added with a link: what it does is said, and nothing is done before Sign In")
{
    Place place;
    TempDir served;
    Ournotesd server(served.path);
    SyncController sync;
    PreferencesDialog prefs(&sync);
    prefs.showPage(PreferencesDialog::Sync);
    prefs.show();
    CHECK_FALSE(in<QPushButton>(prefs, "signInAnother")->isEnabled());
    CHECK_FALSE(in<QPushButton>(prefs, "googleKeyOfServer")->isEnabled());
    const auto link = loginLinkUrl({server.web.url, "ada", server.store.createLoginCode("ada"), true});
    QPushButton* add = nullptr;
    for (auto* b : prefs.findChildren<QPushButton*>())
        if (b->text().startsWith("Add Server"))
            add = b;
    REQUIRE(add);
    whenOpen([&](QDialog& d) {
        auto* field = in<QLineEdit>(d, "signInLink");
        auto* url = in<QLineEdit>(d, "serverUrl");
        auto* about = in<QLabel>(d, "signInLinkAbout");
        CHECK(about->isHidden());
        field->setText("ournotes://login?server=https://a.org");
        CHECK(about->text().contains("damaged"));
        CHECK_FALSE(ok(d)->isEnabled());
        field->clear();
        CHECK(ok(d)->isEnabled());
        CHECK(url->isEnabled());
        url->setText(qs(link));  // (into the wrong place)
        CHECK(url->text() == qs(server.web.url));
        CHECK(field->text() == qs(link));
        CHECK(in<QLineEdit>(d, "serverUser")->text() == "ada");
        CHECK_FALSE(in<QLineEdit>(d, "serverPassword")->isEnabled());
        CHECK(about->text().contains(qs(server.web.url) + " as ada"));
        CHECK(about->text().contains("Your library here"));
        CHECK(about->text().contains("not encrypted"));
        QTest::qWait(300);
        snapshot(d, "sign-in-with-link");
        CHECK(server.store.tokens("ada").empty());  // (nothing yet)
        ok(d)->click();
    });
    add->click();
    auto t = place.config.activeTarget();
    REQUIRE(t);
    CHECK(t->url == server.web.url);
    CHECK(server.store.userForToken(t->token) == "ada");
    CHECK(in<QListWidget>(prefs, "syncTargets")->count() == 1);
    CHECK(in<QPushButton>(prefs, "signInAnother")->isEnabled());
    CHECK(in<QPushButton>(prefs, "googleKeyOfServer")->isEnabled());
    QTest::qWait(300);
    snapshot(prefs, "sync-page");
    // used up: said, the window stays
    whenOpen([&](QDialog& d) {
        in<QLineEdit>(d, "signInLink")->setText(qs(link));
        whenOpen([&](QDialog& box) {
            auto* message = qobject_cast<QMessageBox*>(&box);
            REQUIRE(message);
            CHECK(message->text().contains("has been used"));
            box.accept();
            QTimer::singleShot(50, &d, [&d] { d.reject(); });
        });
        ok(d)->click();
    });
    add->click();
    CHECK(place.config.targets().size() == 1);
}

TEST_CASE("a link whose server takes it for another user signs nobody in")
{
    TempDir served;
    Ournotesd server(served.path);
    server.store.createUser("bob", "pw");
    LoginLink link{server.web.url, "ada", server.store.createLoginCode("bob"), true};
    CHECK_THROWS_WITH(signInWith(link, "phone"), doctest::Contains("another user"));
    CHECK(server.store.tokens("bob").empty());
}

TEST_CASE("the words for a link: where to, as whom, and what is not as it should be")
{
    LoginLink link{"https://example.org:8642", "ada", "0123456789abcdef", true};
    CHECK(signInQuestion(link).contains("https://example.org:8642 as ada"));
    CHECK(signInWarning(link).isEmpty());
    link.verifyTls = false;
    CHECK(signInWarning(link).contains("certificate"));
    link.server = "http://localhost:8642";
    CHECK(signInWarning(link).contains("not encrypted"));
    CHECK(signInWarning(link).contains("device itself"));
}

TEST_CASE("the key for Google of a server: given, told apart for its two uses, removed; never shown")
{
    Place place;
    FakeGoogle google;
    TempDir served;
    Ournotesd server(served.path);
    GoogleKeyDialog dialog(server.target());
    dialog.show();
    auto* state = in<QLabel>(dialog, "googleKeyState");
    auto* key = in<QLineEdit>(dialog, "googleKey");
    auto* set = in<QPushButton>(dialog, "googleKeySet");
    auto* said = in<QLabel>(dialog, "googleKeySaid");
    REQUIRE(QTest::qWaitFor([&] { return state->text() == "There is no key."; }, 5000));
    CHECK_FALSE(in<QPushButton>(dialog, "googleKeyRemove")->isEnabled());
    CHECK(key->echoMode() == QLineEdit::Password);
    CHECK_FALSE(set->isEnabled());
    key->setText("a-mistyped-key");
    set->click();
    REQUIRE(QTest::qWaitFor([&] { return said->text().startsWith("Nothing was changed"); }, 10000));
    CHECK_FALSE(server.google->configured());
    CHECK(key->text() == "a-mistyped-key");
    key->setText(" good-key-1 ");
    set->click();
    REQUIRE(QTest::qWaitFor([&] { return state->text().startsWith("There is a key, since "); }, 10000));
    CHECK(said->text() == "Translation: the key works.\nReading aloud: the key works.");
    CHECK(key->text().isEmpty());
    CHECK(server.google->key() == "good-key-1");
    server.google->count(sync::GoogleUse::Speech, 1234);
    GoogleKeyDialog again(server.target());
    again.show();
    REQUIRE(QTest::qWaitFor([&] { return in<QLabel>(again, "googleKeyUsed")->text().contains("1,234 of 3,200,000 characters"); }, 5000));
    CHECK(in<QLabel>(again, "googleKeyUsed")->text().contains("12 of 400,000 characters"));
    for (auto* l : again.findChildren<QLabel*>())
        CHECK_FALSE(l->text().contains("good-key-1"));
    QTest::qWait(200);
    snapshot(again, "google-key");
    whenOpen([](QDialog& box) {
        auto* message = qobject_cast<QMessageBox*>(&box);
        REQUIRE(message);
        message->button(QMessageBox::Yes)->click();
    });
    in<QPushButton>(again, "googleKeyRemove")->click();
    REQUIRE(QTest::qWaitFor([&] { return in<QLabel>(again, "googleKeyState")->text() == "There is no key."; }, 5000));
    CHECK_FALSE(server.google->configured());
}

TEST_CASE("translated by Google, asked from here with the server's key; by the server where that does not go")
{
    Place place;
    FakeGoogle google;
    TempDir served;
    std::atomic<int> byServer{0};
    Ournotesd server(served.path, [&](const std::string&, const std::string& text, const std::string& target) {
        ++byServer;
        return sync::GoogleTranslation{target + " of " + text + " by the server", "en"};
    });
    place.config.upsertTarget(server.target());
    place.config.setActiveTarget("t");
    auto otherwise = [](const std::string& text, const std::string&) {
        formats::Translation t;
        t.text = text + " otherwise";
        return t;
    };
    auto ask = [&] { return usualTranslate(otherwise)("motion", "zh-CN"); };
    const auto used = [&] { return server.google->used(sync::GoogleUse::Translate); };
    googleKeyChanged();
    CHECK(ask().text == "motion otherwise");  // no key
    server.google->setKey("good-key-1");
    googleKeyChanged();
    auto t = ask();
    CHECK(t.text == "zh-CN of motion");
    CHECK(t.source == "en");
    CHECK(t.target == "zh-CN");
    CHECK(google.translated == 1);
    CHECK(byServer == 0);
    CHECK(used() == 6);  // (counted there)
    // another key on the server: seen at once
    {
        std::lock_guard lock(google.mutex);
        google.good = "good-key-2";
    }
    server.google->setKey("good-key-2");
    CHECK(ask().text == "zh-CN of motion");
    CHECK(byServer == 0);
    // the key is for the server's address alone: it does it, and this device does not try each time
    google.fromHere = false;
    CHECK(ask().text == "zh-CN of motion by the server");
    CHECK(used() == 18);  // (once for it, not twice)
    google.fromHere = true;
    CHECK(ask().text == "zh-CN of motion by the server");
    CHECK(byServer == 2);
    googleKeyChanged();
    CHECK(ask().text == "zh-CN of motion");
    // Google has a bad moment here: this one is the server's
    google.away = true;
    CHECK(ask().text == "zh-CN of motion by the server");
    google.away = false;
    CHECK(ask().text == "zh-CN of motion");
    // the month's are used up
    server.google->setLimit(sync::GoogleUse::Translate, used() + 3);
    CHECK(ask().text == "motion otherwise");
    auto fails = [](const std::string&, const std::string&) -> formats::Translation { throw Error("no"); };
    CHECK_THROWS_WITH(usualTranslate(fails)("motion", "zh-CN"), doctest::Contains("are used up for this month"));
    googleKeyChanged();
}

TEST_CASE("storage window: what was read aloud this month, beside what was translated")
{
    CHECK_FALSE(speechAllowance(Json{{"translation", {{"used", 1}, {"limit", 2}}}}));
    auto a = speechAllowance(Json{{"speech", {{"used", 800000}, {"limit", 3200000}}}});
    REQUIRE(a);
    CHECK(a->part() == doctest::Approx(0.25));
    CHECK(a->inWords() == "800,000 of 3,200,000 characters");
    Place place;
    TempDir served;
    Ournotesd server(served.path);
    server.google->setKey("good-key-1");
    server.google->count(sync::GoogleUse::Speech, 800000);
    place.config.upsertTarget(server.target());
    place.config.setActiveTarget("t");
    StorageWindow window;
    window.show();
    window.refresh();
    auto* spoken = in<QLabel>(window, "targetSpoken");
    REQUIRE(QTest::qWaitFor([&] { return spoken->text().startsWith("800,000 of 3,200,000 characters this month"); }, 10000));
    CHECK(spoken->isVisible());
    QTest::qWait(300);
    snapshot(window, "storage-speech");
}
