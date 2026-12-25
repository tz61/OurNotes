#include "gui/signing_in.h"

#include <QDateTime>
#include <QLocale>
#include <QObject>
#include <QStringList>

#include "core/qr_code.h"
#include "core/util.h"
#include "gui/common.h"
#include "sync/http_transport.h"

namespace on::gui {

QString signInQuestion(const LoginLink& link)
{
    return QObject::tr("Sign in to %1 as %2? Go on only if you, or someone you trust, has just made this code.")
        .arg(qs(link.server), qs(link.user));
}

QString signInWarning(const LoginLink& link)
{
    QStringList out;
    if (startsWith(link.server, "http://"))
        out << QObject::tr("The connection is not encrypted: others in the same network can read what is synced.");
    else if (!link.verifyTls)
        out << QObject::tr("The server's certificate is one of its own making and is not checked: someone on the way to it could pose as the server.");
    if (isThisComputer(link.server))
        out << QObject::tr("This address leads to the device itself, not to another computer.");
    return out.join(' ');
}

SyncTarget signInWith(const LoginLink& link, const std::string& device)
{
    auto in = sync::HttpTransport::loginWithCode(link.server, link.code, device, link.verifyTls);
    if (in.username != link.user) {
        try {
            sync::HttpTransport(link.server, in.token, link.verifyTls).logout();
        } catch (const std::exception&) {
        }
        throw Error("The link is for " + link.user + ", but the server takes it for another user.");
    }
    SyncTarget t;
    t.kind = "remote";
    t.url = link.server;
    t.name = hostOf(link.server);
    t.username = in.username;
    t.token = in.token;
    t.verifyTls = link.verifyTls;
    return t;
}

SignInCode makeSignInCode(const SyncTarget& target)
{
    SignInCode out;
    try {
        auto code = sync::HttpTransport(target.url, target.token, target.verifyTls).loginCode();
        auto address = serverAddress(target.url);
        if (!address)
            throw Error("The server's address does not fit into a code: " + target.url);
        out.link = qs(loginLinkUrl({*address, code.username, code.code, target.verifyTls}));
        out.seconds = code.seconds;
        if (isThisComputer(*address))
            out.warning = QObject::tr("This computer reaches the server as %1, which no other device does: sign in there with "
                                      "the address it has in the network.").arg(qs(*address));
    } catch (const std::exception& e) {
        out.error = qs(e.what());
    }
    return out;
}

QImage qrImage(const QString& text, int modulePixels)
{
    qr::Code code;
    try {
        code = qr::encode(ss(text));
    } catch (const std::exception&) {
        return {};
    }
    const int m = std::max(1, modulePixels), side = (code.size + 2 * qr::kBorder) * m;
    QImage image(side, side, QImage::Format_Grayscale8);
    image.fill(Qt::white);
    for (int y = 0; y < side; ++y) {
        auto* line = image.scanLine(y);
        for (int x = 0; x < side; ++x)
            if (code.dark(x / m - qr::kBorder, y / m - qr::kBorder))
                line[x] = 0;
    }
    return image;
}

std::optional<GoogleKeyState> googleKeyState(const Json& status)
{
    if (!status.is_object() || !status.contains("googleKey"))
        return std::nullopt;
    GoogleKeyState out;
    auto& key = status["googleKey"];
    if (!key.is_object()) {
        out.inWords = QObject::tr("There is no key.");
        return out;
    }
    out.there = true;
    auto since = QDateTime::fromSecsSinceEpoch(isoToEpoch(jstr(key, "since")));
    out.inWords = jstr(key, "since").empty() ? QObject::tr("There is a key.")
                                             : QObject::tr("There is a key, since %1.").arg(QLocale(QLocale::English).toString(since.date(), "d MMMM yyyy"));
    return out;
}

QString googleKeyAnswer(const Json& answer)
{
    auto line = [&](const QString& what, const char* name) {
        const auto said = answer.is_object() && answer.contains(name) ? answer[name] : Json();
        const bool works = said.is_object() && jbool(said, "works");
        return works ? QObject::tr("%1: the key works.").arg(what)
                     : QObject::tr("%1: it does not work yet. %2").arg(what, said.is_object() ? jqs(said, "why") : QString()).trimmed();
    };
    return line(QObject::tr("Translation"), "translate") + '\n' + line(QObject::tr("Reading aloud"), "speech");
}

} // namespace on::gui
