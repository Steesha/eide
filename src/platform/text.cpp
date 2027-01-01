#include "../rt.hpp"
#ifdef Q_OS_WIN
#include <qt_windows.h>
#elif defined(Q_OS_MACOS)
#include <CoreFoundation/CoreFoundation.h>
#else
#include <unicode/utrans.h>
#include <memory>
#endif

using namespace e::rt;
namespace {
QString convertScript(const QString &input, bool traditional) {
    if (input.isEmpty())
        return {};
#ifdef Q_OS_WIN
    auto flags = traditional ? LCMAP_TRADITIONAL_CHINESE : LCMAP_SIMPLIFIED_CHINESE;
    auto src = reinterpret_cast<const wchar_t *>(input.utf16());
    auto length = LCMapStringEx(L"zh-CN", flags, src, input.size(), nullptr, 0, nullptr, nullptr, 0);
    if (length <= 0)
        return input;
    QString out(length, Qt::Uninitialized);
    if (!LCMapStringEx(L"zh-CN", flags, src, input.size(), reinterpret_cast<wchar_t *>(out.data()), length,
                       nullptr, nullptr, 0))
        return input;
    return out;
#elif defined(Q_OS_MACOS)
    auto buffer = CFStringCreateMutable(nullptr, 0);
    if (!buffer)
        return input;
    CFStringAppendCharacters(buffer, input.utf16(), input.size());
    auto id = traditional ? CFSTR("Simplified-Traditional") : CFSTR("Traditional-Simplified");
    auto result = CFStringTransform(buffer, nullptr, id, false) ? QString::fromCFString(buffer) : input;
    CFRelease(buffer);
    return result;
#else
    auto id =
        traditional ? QStringLiteral("Simplified-Traditional") : QStringLiteral("Traditional-Simplified");
    UErrorCode status = U_ZERO_ERROR;
    std::unique_ptr<UTransliterator, decltype(&utrans_close)> tr(
        utrans_openU(reinterpret_cast<const UChar *>(id.utf16()), id.size(), UTRANS_FORWARD, nullptr, 0,
                     nullptr, &status),
        utrans_close);
    if (U_FAILURE(status))
        return input;
    auto output = input;
    int32_t length = output.size(), limit = length;
    utrans_transUChars(tr.get(), reinterpret_cast<UChar *>(output.data()), &length, output.size(), 0,
                       &limit, &status);
    if (status == U_BUFFER_OVERFLOW_ERROR && length > input.size()) {
        output = input;
        output.resize(length);
        length = limit = input.size();
        status = U_ZERO_ERROR;
        utrans_transUChars(tr.get(), reinterpret_cast<UChar *>(output.data()), &length, output.size(), 0,
                           &limit, &status);
    }
    return U_SUCCESS(status) ? output.left(length) : input;
#endif
}
} // namespace

static QTextCodec *encoding(const Object *name) {
    auto codec = QTextCodec::codecForName(bytes(name));
    if (!codec)
        error("系统不支持字符编码 " + str(name));
    return codec;
}
extern "C" Object *e_os_script(Object *data, i32 traditional) {
    return text(convertScript(str(data), traditional != 0));
}
extern "C" Object *e_os_encode(Object *data, Object *name) {
    return new Text(encoding(name)->fromUnicode(str(data)));
}
extern "C" Object *e_os_decode(Object *data, Object *name) {
    auto codec = encoding(name);
    return text(codec == QTextCodec::codecForName("GB18030") ? e::gb18030::decode(codec, bytes(data))
                                                             : codec->toUnicode(bytes(data)));
}
