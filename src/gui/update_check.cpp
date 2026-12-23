#include "gui/update_check.h"

#include <thread>
#include <utility>

#include <QApplication>
#include <QDesktopServices>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QUrl>

#include "gui/app_context.h"
#include "gui/common.h"
#include "ournotes/version.h"

namespace on::gui {

UpdateCheck::UpdateCheck(QWidget* parent) : QObject(parent), window_(parent) {}

bool UpdateCheck::reminds() { return AppContext::get().config().get("/updates/remind", true).get<bool>(); }

void UpdateCheck::setReminds(bool on)
{
    auto& config = AppContext::get().config();
    config.set("/updates/remind", on);
    config.save();
}

void UpdateCheck::atStart()
{
    if (reminds())
        check(false);
}

void UpdateCheck::asked() { check(true); }

void UpdateCheck::check(bool asked)
{
    asked_ = asked_ || asked;
    if (running_)
        return;
    running_ = true;
    QPointer<UpdateCheck> self(this);
    std::thread([self, source = source] {
        formats::Release release;
        QString error;
        try {
            release = source();
        } catch (const std::exception& e) {
            error = qs(e.what());
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, release, error] {
                if (!self)
                    return;
                self->running_ = false;
                self->show(release, error, std::exchange(self->asked_, false));
                emit self->finished();
            },
            Qt::QueuedConnection);
    }).detach();
}

void UpdateCheck::show(const formats::Release& release, const QString& error, bool asked)
{
    bool newer = error.isEmpty() && formats::isNewerVersion(release.version, OURNOTES_VERSION);
    if (!asked && (!newer || !reminds()))  // (turned off meanwhile)
        return;
    auto* box = new QMessageBox(window_);
    box->setObjectName("updateNotice");
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setWindowTitle(tr("OurNotes Updates"));
    box->setTextFormat(Qt::PlainText);
    if (!newer) {
        box->setIcon(error.isEmpty() ? QMessageBox::Information : QMessageBox::Warning);
        box->setText(error.isEmpty() ? tr("OurNotes %1 is the latest version.").arg(OURNOTES_VERSION)
                                     : tr("Could not look for updates."));
        box->setInformativeText(error);
        box->addButton(QMessageBox::Ok);
        box->open();
        return;
    }
    box->setIcon(QMessageBox::Information);
    box->setText(tr("OurNotes %1 is available.").arg(qs(release.version)));
    box->setInformativeText(tr("This is version %1.").arg(OURNOTES_VERSION));
    auto* open = box->addButton(tr("Open Download Page"), QMessageBox::AcceptRole);
    open->setObjectName("openRelease");
    auto* later = box->addButton(tr("Later"), QMessageBox::RejectRole);
    later->setObjectName("updateLater");
    if (reminds()) {
        auto* never = box->addButton(tr("Don't Remind Me Again"), QMessageBox::DestructiveRole);
        never->setObjectName("updateNever");
        never->setToolTip(tr("Can be turned on again in Preferences, under General."));
        connect(never, &QPushButton::clicked, box, [] { setReminds(false); });
    }
    box->setDefaultButton(open);
    box->setEscapeButton(later);
    connect(open, &QPushButton::clicked, box, [page = release.page] { QDesktopServices::openUrl(QUrl(qs(page))); });
    box->open();
}

} // namespace on::gui
