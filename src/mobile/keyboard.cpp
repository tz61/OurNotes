#include "mobile/keyboard.h"

#include <QGuiApplication>
#include <QInputMethod>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTransform>

namespace on::mobile {

Keyboard& Keyboard::get()
{
    static Keyboard k;
    return k;
}

Keyboard* Keyboard::create(QQmlEngine*, QJSEngine*)
{
    QJSEngine::setObjectOwnership(&get(), QJSEngine::CppOwnership);
    return &get();
}

void Keyboard::setHeight(qreal height)
{
    if (told_ && height == height_)
        return;
    told_ = true;
    height_ = height;
    emit heightChanged();
    // The page is laid out anew now. Where the text being written is, Qt would learn with the
    // next frame only: too late, it looks for the cursor at once.
    auto* window = qGuiApp ? qobject_cast<QQuickWindow*>(QGuiApplication::focusWindow()) : nullptr;
    if (auto* item = window ? window->activeFocusItem() : nullptr) {
        auto at = item->mapToScene({0, 0});
        QGuiApplication::inputMethod()->setInputItemTransform(QTransform::fromTranslate(at.x(), at.y()));
    }
}

#ifndef Q_OS_IOS
void Keyboard::watch() {}
#endif

} // namespace on::mobile
