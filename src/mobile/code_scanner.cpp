#include "mobile/code_scanner.h"

#include <QJSEngine>
#include <QUrl>

#include "mobile/link_inbox.h"

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>

#include "core/login_link.h"
#include "core/qr_code.h"
#endif

namespace on::mobile {

CodeScanner& CodeScanner::get()
{
    static CodeScanner scanner;
    return scanner;
}

CodeScanner* CodeScanner::create(QQmlEngine*, QJSEngine*)
{
    QJSEngine::setObjectOwnership(&get(), QJSEngine::CppOwnership);
    return &get();
}

std::function<void()>& CodeScanner::instead()
{
    static std::function<void()> f;
    return f;
}

#ifdef Q_OS_ANDROID

// Of a picture of the camera's, its brightness: the sign-in link in a code in it, or null
static jstring read(JNIEnv* env, jclass, jobject pixels, jint width, jint height, jint stride)
{
    const auto* gray = static_cast<const uint8_t*>(env->GetDirectBufferAddress(pixels));
    const auto size = env->GetDirectBufferCapacity(pixels);
    if (!gray || width <= 0 || height <= 0 || stride < width || size < (jlong)stride * (height - 1) + width)
        return nullptr;
    auto text = qr::decode(gray, width, height, stride);
    return text && isLoginLink(*text) && parseLoginLink(*text) ? env->NewStringUTF(text->c_str()) : nullptr;
}

bool CodeScanner::there() const
{
    return instead() || QJniObject::callStaticMethod<jboolean>("org/ournotes/ScanActivity", "hasCamera", "(Landroid/content/Context;)Z",
                                                               QNativeInterface::QAndroidApplication::context().object());
}

void CodeScanner::scan()
{
    if (instead())
        return instead()();
    static const bool ready = QJniEnvironment().registerNativeMethods(
        "org/ournotes/ScanActivity", {{"read", "(Ljava/nio/ByteBuffer;III)Ljava/lang/String;", reinterpret_cast<void*>(read)}});
    if (ready)
        QJniObject::callStaticMethod<void>("org/ournotes/ScanActivity", "open", "(Landroid/content/Context;)V",
                                           QNativeInterface::QAndroidApplication::context().object());
}

#elif defined(Q_OS_IOS)

bool CodeScanner::there() const { return instead() || hasCamera(); }

void CodeScanner::scan()
{
    if (instead())
        return instead()();
    scanWithCamera([this](const QString& link, const QString& error) {
        if (!link.isEmpty())
            LinkInbox::get().open(QUrl(link));
        else if (!error.isEmpty())
            emit failed(error);
    });
}

#else

bool CodeScanner::there() const { return (bool)instead(); }

void CodeScanner::scan()
{
    if (instead())
        instead()();
}

#endif

} // namespace on::mobile
