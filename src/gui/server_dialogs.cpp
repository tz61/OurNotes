#include "gui/server_dialogs.h"

#include <QClipboard>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QLayout>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

#include "gui/common.h"
#include "gui/signing_in.h"
#include "gui/translation.h"
#include "sync/http_transport.h"

namespace on::gui {

namespace {

QLabel* wrapped(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setWordWrap(true);
    return label;
}

} // namespace

void fitHeight(QWidget* window)
{
    auto* layout = window->layout();
    if (!layout)
        return;
    layout->activate();
    const int width = std::max({window->isVisible() ? window->width() : 0, window->minimumWidth(), layout->totalMinimumSize().width()});
    const int height = layout->hasHeightForWidth() ? layout->totalHeightForWidth(width) : layout->totalSizeHint().height();
    window->resize(width, std::max(window->isVisible() ? window->height() : 0, height));
}

// --- a code for another device ----------------------------------------------------------------

SignInCodeDialog::SignInCodeDialog(const SyncTarget& target, QWidget* parent) : QDialog(parent), target_(target)
{
    setWindowTitle(tr("Sign In Another Device"));
    auto* v = new QVBoxLayout(this);
    v->setSpacing(10);
    auto* how = wrapped(tr("Scan this with the phone's camera, or in OurNotes there: Settings, Scan a Code. On another computer, "
                           "paste the link where a server is added."), this);
    v->addWidget(how);
    picture_ = new QLabel(this);
    picture_->setObjectName("signInPicture");
    picture_->setAlignment(Qt::AlignCenter);
    picture_->setFixedSize(300, 300);
    v->addWidget(picture_, 0, Qt::AlignHCenter);
    left_ = new QLabel(this);
    left_->setObjectName("signInLeft");
    left_->setAlignment(Qt::AlignCenter);
    v->addWidget(left_);
    auto* row = new QHBoxLayout;
    link_ = new QLineEdit(this);
    link_->setObjectName("signInLinkMade");
    link_->setReadOnly(true);
    copy_ = new QPushButton(tr("Copy Link"), this);
    row->addWidget(link_, 1);
    row->addWidget(copy_);
    v->addLayout(row);
    about_ = wrapped({}, this);
    about_->setObjectName("signInAbout");
    about_->setTextFormat(Qt::PlainText);
    v->addWidget(about_);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    again_ = buttons->addButton(tr("New Code"), QDialogButtonBox::ActionRole);
    again_->setObjectName("signInAgain");
    v->addWidget(buttons);
    clock_ = new QTimer(this);
    clock_->setInterval(1000);
    connect(clock_, &QTimer::timeout, this, &SignInCodeDialog::tick);
    connect(copy_, &QPushButton::clicked, this, [this] { QGuiApplication::clipboard()->setText(link_->text()); });
    connect(again_, &QPushButton::clicked, this, &SignInCodeDialog::make);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    setMinimumWidth(440);
    make();
    fitHeight(this);
}

void SignInCodeDialog::make()
{
    clock_->stop();
    picture_->clear();
    picture_->setText(tr("Asking the server…"));
    left_->clear();
    link_->clear();
    copy_->setEnabled(false);
    again_->setEnabled(false);
    about_->clear();
    inBackground<SignInCode>(this, [target = target_] { return makeSignInCode(target); }, [this](SignInCode code) { take(code); });
}

void SignInCodeDialog::take(const SignInCode& code)
{
    again_->setEnabled(true);
    if (!code.error.isEmpty()) {
        picture_->clear();
        about_->setText(code.error);
        fitHeight(this);
        return;
    }
    link_->setText(code.link);
    link_->setCursorPosition(0);
    copy_->setEnabled(true);
    // as many whole pixels a module as fit
    const double ratio = devicePixelRatioF();
    const int most = (int)(picture_->width() * ratio), modules = qrImage(code.link, 1).width();
    auto pixels = QPixmap::fromImage(qrImage(code.link, std::max(1, most / std::max(1, modules))));
    pixels.setDevicePixelRatio(ratio);
    picture_->setPixmap(pixels);
    about_->setText((code.warning.isEmpty() ? QString() : code.warning + "\n\n") +
                    tr("Whoever has this code or link can sign in to %1 as %2 until then, once. The device gets a token of its own, "
                       "which the server lists and can take back by itself.").arg(qs(target_.url), qs(target_.username)));
    until_ = QDateTime::currentMSecsSinceEpoch() + code.seconds * 1000LL;
    clock_->start();
    tick();
    fitHeight(this);
}

void SignInCodeDialog::tick()
{
    const auto left = (until_ - QDateTime::currentMSecsSinceEpoch() + 999) / 1000;
    if (left <= 0) {
        clock_->stop();
        picture_->clear();
        link_->clear();
        copy_->setEnabled(false);
        left_->setText(tr("This code is too old now."));
        return;
    }
    left_->setText(tr("Good for one device, for %1:%2").arg(left / 60).arg(left % 60, 2, 10, QChar('0')));
}

// --- the key for Google -------------------------------------------------------------------------

GoogleKeyDialog::GoogleKeyDialog(const SyncTarget& target, QWidget* parent) : QDialog(parent), target_(target)
{
    setWindowTitle(tr("Key for Google"));
    auto* v = new QVBoxLayout(this);
    v->setSpacing(10);
    auto* what = wrapped(tr("With a key of Google Cloud on %1, all devices signed in to it translate with Google and have papers read "
                            "aloud in its voices. One key does for both: enable the Cloud Translation API and the Cloud "
                            "Text-to-Speech API for it. The key given last is the one all devices use.").arg(qs(target.url).toHtmlEscaped()), this);
    v->addWidget(what);
    state_ = wrapped({}, this);
    state_->setObjectName("googleKeyState");
    state_->setTextFormat(Qt::PlainText);
    v->addWidget(state_);
    used_ = wrapped({}, this);
    used_->setObjectName("googleKeyUsed");
    used_->setTextFormat(Qt::PlainText);
    v->addWidget(used_);
    auto* row = new QHBoxLayout;
    key_ = new QLineEdit(this);
    key_->setObjectName("googleKey");
    key_->setEchoMode(QLineEdit::Password);
    key_->setPlaceholderText(tr("Paste a key"));
    set_ = new QPushButton(tr("Use This Key"), this);
    set_->setObjectName("googleKeySet");
    row->addWidget(key_, 1);
    row->addWidget(set_);
    v->addLayout(row);
    said_ = wrapped({}, this);
    said_->setObjectName("googleKeySaid");
    said_->setTextFormat(Qt::PlainText);
    v->addWidget(said_);
    v->addStretch();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    remove_ = buttons->addButton(tr("Remove the Key…"), QDialogButtonBox::DestructiveRole);
    remove_->setObjectName("googleKeyRemove");
    for (auto* b : buttons->buttons())
        if (auto* p = qobject_cast<QPushButton*>(b))
            p->setAutoDefault(false);
    v->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(set_, &QPushButton::clicked, this, &GoogleKeyDialog::set);
    connect(remove_, &QPushButton::clicked, this, &GoogleKeyDialog::remove);
    connect(key_, &QLineEdit::textChanged, this, [this] { set_->setEnabled(!key_->text().trimmed().isEmpty()); });
    connect(key_, &QLineEdit::returnPressed, this, &GoogleKeyDialog::set);
    set_->setEnabled(false);
    remove_->setEnabled(false);
    setMinimumWidth(500);
    look();
    fitHeight(this);
}

void GoogleKeyDialog::look()
{
    state_->setText(tr("Asking the server…"));
    struct Seen {
        Json status;
        QString error;
    };
    inBackground<Seen>(
        this,
        [t = target_] {
            Seen s;
            try {
                if (auto status = sync::HttpTransport(t.url, t.token, t.verifyTls).status())
                    s.status = *status;
            } catch (const std::exception& e) {
                s.error = qs(e.what());
            }
            return s;
        },
        [this](Seen s) {
            const auto state = googleKeyState(s.status);
            state_->setText(!s.error.isEmpty() ? s.error
                            : state            ? state->inWords
                                               : tr("This server cannot keep a key for all devices yet: it takes ournotesd 0.3.8 or later."));
            QStringList used;
            if (auto a = translationAllowance(s.status))
                used << tr("Translated this month: %1").arg(a->inWords());
            if (auto a = speechAllowance(s.status))
                used << tr("Read aloud this month: %1").arg(a->inWords());
            used_->setText(used.join('\n'));
            used_->setVisible(!used.isEmpty());
            remove_->setEnabled(state && state->there);
            key_->setEnabled(state.has_value());
            fitHeight(this);
        });
}

void GoogleKeyDialog::waits(bool on)
{
    key_->setEnabled(!on);
    set_->setEnabled(!on && !key_->text().trimmed().isEmpty());
    remove_->setEnabled(!on);
}

void GoogleKeyDialog::set()
{
    const auto key = ss(key_->text().trimmed());
    if (key.empty() || !set_->isEnabled())
        return;
    waits(true);
    said_->setText(tr("Google is asked whether it takes the key…"));
    struct Answer {
        QString said;
        bool taken = false;
    };
    inBackground<Answer>(
        this,
        [t = target_, key] {
            Answer a;
            try {
                a.said = googleKeyAnswer(sync::HttpTransport(t.url, t.token, t.verifyTls).setGoogleKey(key));
                a.taken = true;
            } catch (const std::exception& e) {
                a.said = QObject::tr("Nothing was changed. %1").arg(qs(e.what()));
            }
            return a;
        },
        [this](Answer a) {
            if (a.taken)
                key_->clear();
            waits(false);
            said_->setText(a.said);
            fitHeight(this);
            googleKeyChanged();
            look();
        });
}

void GoogleKeyDialog::remove()
{
    if (QMessageBox::question(this, windowTitle(), tr("Remove the key from the server? Every device signed in to it does without from then on. "
                                                      "At Google it stays valid until you delete it there.")) != QMessageBox::Yes)
        return;
    waits(true);
    inBackground<QString>(
        this,
        [t = target_] {
            try {
                sync::HttpTransport(t.url, t.token, t.verifyTls).removeGoogleKey();
            } catch (const std::exception& e) {
                return qs(e.what());
            }
            return QString();
        },
        [this](QString error) {
            waits(false);
            said_->setText(error);
            googleKeyChanged();
            look();
        });
}

} // namespace on::gui
