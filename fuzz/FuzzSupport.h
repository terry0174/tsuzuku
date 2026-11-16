#pragma once

#include <QByteArrayView>
#include <QCoreApplication>

#include <cstddef>
#include <cstdint>

// libFuzzer calls this once before the inputs. Qt's image plugins (GIF, TIFF)
// are found through the application object; Qt's messages about broken
// images are silenced, as they would flood the fuzzer's output.
extern "C" int LLVMFuzzerInitialize(int* argc, char*** argv)
{
    static int arguments = *argc;
    static QCoreApplication app(arguments, *argv);
    qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString&) {});
    return 0;
}

namespace tsuzuku {

inline QByteArrayView FuzzInput(const uint8_t* data, size_t size)
{
    return QByteArrayView(reinterpret_cast<const char*>(data), static_cast<qsizetype>(size));
}

}  // namespace tsuzuku
