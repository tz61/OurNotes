#include "mobile/link_inbox.h"

#include <QDesktopServices>
#include <QUrl>

#include <utility>

namespace on::mobile {

LinkInbox& LinkInbox::get()
{
    static LinkInbox inbox;
    return inbox;
}

// (Info.plist and AndroidManifest.xml say that the app takes them)
void LinkInbox::watch() { QDesktopServices::setUrlHandler("ournotes", this, "open"); }

QString LinkInbox::take() { return std::exchange(last_, {}); }

void LinkInbox::open(const QUrl& url)
{
    last_ = url.toString(QUrl::FullyEncoded);
    emit came();
}

} // namespace on::mobile
