#include "mobile/server_side.h"

#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QPainter>

#include <algorithm>
#include <cmath>

#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/signing_in.h"
#include "gui/translation.h"
#include "sync/http_transport.h"

namespace on::mobile {

using gui::qs;
using gui::ss;

static std::optional<SyncTarget> serverInUse()
{
    auto* ctx = gui::AppContext::tryGet();
    auto t = ctx ? ctx->config().activeTarget() : std::nullopt;
    return t && t->kind == "remote" ? t : std::nullopt;
}

// --- a code for another device ------------------------------------------------------------------

SignInCode::SignInCode(QObject* parent) : QObject(parent)
{
    clock_.setInterval(1000);
    connect(&clock_, &QTimer::timeout, this, [this] {
        if (QDateTime::currentMSecsSinceEpoch() >= until_) {
            clock_.stop();
            link_.clear();
            emit changed();
        }
        emit leftChanged();
    });
}

QString SignInCode::left() const
{
    const auto left = (until_ - QDateTime::currentMSecsSinceEpoch() + 999) / 1000;
    return link_.isEmpty() || left <= 0 ? QString() : QString("%1:%2").arg(left / 60).arg(left % 60, 2, 10, QChar('0'));
}

void SignInCode::setUntil(qint64 msecsSinceEpoch)
{
    until_ = msecsSinceEpoch;
    emit leftChanged();
}

void SignInCode::make()
{
    auto server = serverInUse();
    if (busy_ || !server)
        return;
    clock_.stop();
    link_ = error_ = warning_ = QString();
    busy_ = true;
    emit changed();
    gui::inBackground<gui::SignInCode>(
        this, [server = *server] { return gui::makeSignInCode(server); },
        [this](gui::SignInCode code) {
            busy_ = false;
            link_ = code.link;
            error_ = code.error;
            warning_ = code.warning;
            until_ = QDateTime::currentMSecsSinceEpoch() + code.seconds * 1000LL;
            if (!link_.isEmpty())
                clock_.start();
            emit changed();
            emit leftChanged();
        });
}

void SignInCode::copy()
{
    if (!link_.isEmpty())
        QGuiApplication::clipboard()->setText(link_);
}

QrPicture::QrPicture(QQuickItem* parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(false);
    setOpaquePainting(true);
}

void QrPicture::setText(const QString& text)
{
    if (text == text_)
        return;
    text_ = text;
    modules_ = text.isEmpty() ? QImage() : gui::qrImage(text, 1);
    update();
    emit textChanged();
}

void QrPicture::paint(QPainter* painter)
{
    // (in the screen's own pixels: a module that is a part of one wider than the next is harder to read)
    const auto t = painter->transform();
    const double scale = std::max(0.01, std::hypot(t.m11(), t.m12()));
    const QRectF all = boundingRect();
    painter->fillRect(all, Qt::white);
    if (modules_.isNull())
        return;
    const int module = std::max(1, (int)std::floor(std::min(all.width(), all.height()) * scale / modules_.width()));
    const double side = module * modules_.width() / scale;
    const double x = std::round((all.width() - side) / 2 * scale) / scale, y = std::round((all.height() - side) / 2 * scale) / scale;
    painter->setRenderHint(QPainter::SmoothPixmapTransform, false);
    painter->drawImage(QRectF(x, y, side, side), modules_);
}

// --- the key for Google ---------------------------------------------------------------------------

void GoogleKey::ask()
{
    auto server = serverInUse();
    const auto turn = ++turn_;
    if (!server) {
        known_ = there_ = false;
        state_.clear();
        emit changed();
        return;
    }
    gui::inBackground<std::optional<gui::GoogleKeyState>>(
        this,
        [server = *server]() -> std::optional<gui::GoogleKeyState> {
            try {
                if (auto status = sync::HttpTransport(server.url, server.token, server.verifyTls).status())
                    return gui::googleKeyState(*status);
            } catch (const std::exception&) {  // (out of reach: nothing is said of it)
            }
            return std::nullopt;
        },
        [this, turn](std::optional<gui::GoogleKeyState> state) {
            if (turn != turn_)
                return;
            known_ = state.has_value();
            there_ = state && state->there;
            state_ = state ? state->inWords : QString();
            emit changed();
        });
}

void GoogleKey::done(const QString& answer)
{
    busy_ = false;
    answer_ = answer;
    gui::googleKeyChanged();
    emit changed();
    ask();
}

void GoogleKey::give(const QString& key)
{
    auto server = serverInUse();
    if (busy_ || !server || key.trimmed().isEmpty())
        return;
    busy_ = true;
    answer_.clear();
    emit changed();
    struct Answer {
        QString said;
        bool taken = false;
    };
    gui::inBackground<Answer>(
        this,
        [server = *server, key = ss(key.trimmed())] {
            Answer a;
            try {
                a.said = gui::googleKeyAnswer(sync::HttpTransport(server.url, server.token, server.verifyTls).setGoogleKey(key));
                a.taken = true;
            } catch (const std::exception& e) {
                a.said = QObject::tr("Nothing was changed. %1").arg(qs(e.what()));
            }
            return a;
        },
        [this](Answer a) {
            done(a.said);
            emit given(a.taken);
        });
}

void GoogleKey::remove()
{
    auto server = serverInUse();
    if (busy_ || !server)
        return;
    busy_ = true;
    emit changed();
    gui::inBackground<QString>(
        this,
        [server = *server] {
            try {
                sync::HttpTransport(server.url, server.token, server.verifyTls).removeGoogleKey();
            } catch (const std::exception& e) {
                return qs(e.what());
            }
            return QString();
        },
        [this](QString error) { done(error); });
}

void GoogleKey::forgetAnswer()
{
    if (answer_.isEmpty())
        return;
    answer_.clear();
    emit changed();
}

} // namespace on::mobile
