#include "mobile/share.h"

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniObject>
#endif

namespace on::mobile {

#ifndef Q_OS_IOS  // (ios/share.mm)
bool shareFile([[maybe_unused]] const QString& file)
{
#ifdef Q_OS_ANDROID
    return QJniObject::callStaticMethod<jboolean>("org/ournotes/ShareActivity", "send",
                                                  "(Landroid/content/Context;Ljava/lang/String;)Z",
                                                  QNativeInterface::QAndroidApplication::context().object(),
                                                  QJniObject::fromString(file).object<jstring>());
#else
    return false;
#endif
}
#endif

} // namespace on::mobile
