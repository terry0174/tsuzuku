// Skeleton entry point for checking the build setup: shows the versions of the
// linked libraries, the AV1 decoder libavif will use, and the image formats Qt
// can read (GIF, BMP, TIFF go through Qt). Replaced by the main window in phase 1.

#include <QApplication>
#include <QByteArray>
#include <QImageReader>
#include <QLabel>
#include <QString>
#include <QStringList>

#include <archive.h>
#include <avif/avif.h>
#include <jconfig.h>
#include <jxl/decode.h>
#include <png.h>
#include <turbojpeg.h>
#include <webp/decode.h>
#include <zip.h>

namespace {

// libjpeg-turbo and libjxl pack versions as major * 1000000 + minor * 1000 + patch.
QString UnpackDecimalVersion(unsigned long version)
{
    return QStringLiteral("%1.%2.%3")
        .arg(version / 1000000)
        .arg(version / 1000 % 1000)
        .arg(version % 1000);
}

QString BuildReport()
{
    // Creating a TurboJPEG handle checks that the library actually works.
    tjhandle jpeg = tj3Init(TJINIT_DECOMPRESS);
    const bool jpeg_ready = jpeg != nullptr;
    if (jpeg_ready) {
        tj3Destroy(jpeg);
    }

    const int webp = WebPGetDecoderVersion();  // 0xMMmmpp
    const char* av1_decoder = avifCodecName(AVIF_CODEC_CHOICE_AUTO, AVIF_CODEC_FLAG_CAN_DECODE);

    QStringList qt_formats;
    for (const QByteArray& format : QImageReader::supportedImageFormats()) {
        qt_formats << QString::fromLatin1(format);
    }

    const QStringList lines{
        QStringLiteral("Tsuzuku " TSUZUKU_VERSION),
        QStringLiteral("Qt %1").arg(QString::fromLatin1(qVersion())),
        QString(),
        QStringLiteral("libjpeg-turbo %1%2")
            .arg(UnpackDecimalVersion(LIBJPEG_TURBO_VERSION_NUMBER),
                 jpeg_ready ? QString() : QStringLiteral(" (TurboJPEG init FAILED)")),
        QStringLiteral("libpng %1").arg(QString::fromLatin1(png_get_libpng_ver(nullptr))),
        QStringLiteral("libwebp %1.%2.%3").arg(webp >> 16).arg((webp >> 8) & 0xff).arg(webp & 0xff),
        QStringLiteral("libavif %1, AV1 decoder: %2")
            .arg(QString::fromLatin1(avifVersion()),
                 av1_decoder ? QString::fromLatin1(av1_decoder) : QStringLiteral("MISSING")),
        QStringLiteral("libjxl %1").arg(UnpackDecimalVersion(JxlDecoderVersion())),
        QStringLiteral("libzip %1").arg(QString::fromLatin1(zip_libzip_version())),
        QString::fromLatin1(archive_version_details()),
        QString(),
        QStringLiteral("Qt image formats: %1").arg(qt_formats.join(QStringLiteral(", "))),
    };
    return lines.join(QLatin1Char('\n'));
}

}  // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);

    QLabel report(BuildReport());
    report.setWindowTitle(QStringLiteral("Tsuzuku"));
    report.setMargin(16);
    report.setTextInteractionFlags(Qt::TextSelectableByMouse);
    report.show();
    return app.exec();
}
