// Checks that every linked library reports a version and works at run time.
// A failure here usually means a broken build or deployment rather than a bug
// in EnvironmentInfo itself.

#include <QGuiApplication>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QStringList>
#include <QTest>

#include "archive/FilenameDecoder.h"
#include "diagnostics/EnvironmentInfo.h"

namespace tsuzuku {

class TestEnvironmentInfo : public QObject {
    Q_OBJECT

private slots:
    void collect_reportsAppAndQtVersions();
    void collect_withAGuiApplication_reportsThePlatform();
    void collect_reportsEveryLinkedLibrary();
    void collect_usesDav1dForAv1();
    void collect_turboJpegIsReady();
    void collect_qtReadsGifBmpTiff();
    void toText_listsEveryLibrary();
    void collect_everyFilenameEncoding_noneMissing();
#ifndef Q_OS_WIN
    void collect_noConverter_listsTheEncoding();
#endif
};

void TestEnvironmentInfo::collect_reportsAppAndQtVersions()
{
    const EnvironmentInfo info = EnvironmentInfo::Collect();
    QCOMPARE(info.app_version, QStringLiteral(TSUZUKU_VERSION));
    QCOMPARE(info.qt_version, QString::fromLatin1(qVersion()));
    QVERIFY(!info.os.isEmpty());
}

void TestEnvironmentInfo::collect_withAGuiApplication_reportsThePlatform()
{
    // Qt's platform: on Linux X11 or Wayland, which behave apart (M19,
    // 待確認問題 4); in the tests offscreen.
    const EnvironmentInfo info = EnvironmentInfo::Collect();
    QCOMPARE(info.platform, QGuiApplication::platformName());
    QVERIFY(!info.platform.isEmpty());
    QVERIFY(info.ToText().contains(QStringLiteral("Platform: ") + info.platform));
}

void TestEnvironmentInfo::collect_reportsEveryLinkedLibrary()
{
    const EnvironmentInfo info = EnvironmentInfo::Collect();
    const QRegularExpression version_pattern(QStringLiteral(R"(^\d+\.\d+\.\d+)"));
    // stb_image_resize2 numbers its versions major.minor (2.51), read from
    // its header when the project is configured.
    const QString stb_image_resize = QStringLiteral("stb_image_resize2");
    const QRegularExpression stb_version_pattern(QStringLiteral(R"(^\d+\.\d+$)"));

    QStringList names;
    for (const LibraryVersion& library : info.libraries) {
        names << library.name;
        const QRegularExpression& pattern =
            library.name == stb_image_resize ? stb_version_pattern : version_pattern;
        QVERIFY2(pattern.match(library.version).hasMatch(),
                 qPrintable(library.name + QStringLiteral(": ") + library.version));
    }
    const QStringList expected{
        QStringLiteral("libjpeg-turbo"), QStringLiteral("libpng"), QStringLiteral("libwebp"),
        QStringLiteral("libavif"),       QStringLiteral("libjxl"), QStringLiteral("libzip"),
        QStringLiteral("libarchive"),    stb_image_resize,
    };
    QCOMPARE(names, expected);
}

void TestEnvironmentInfo::collect_usesDav1dForAv1()
{
    QCOMPARE(EnvironmentInfo::Collect().av1_decoder, QStringLiteral("dav1d"));
}

void TestEnvironmentInfo::collect_turboJpegIsReady()
{
    QVERIFY(EnvironmentInfo::Collect().turbojpeg_ready);
}

void TestEnvironmentInfo::collect_qtReadsGifBmpTiff()
{
    // GIF, BMP and TIFF are decoded by Qt; TIFF needs the Qt Image Formats module.
    const QStringList formats = EnvironmentInfo::Collect().qt_image_formats;
    for (const char* format : {"gif", "bmp", "tiff"}) {
        QVERIFY2(formats.contains(QLatin1String(format)), format);
    }
}

void TestEnvironmentInfo::toText_listsEveryLibrary()
{
    const EnvironmentInfo info = EnvironmentInfo::Collect();
    const QString text = info.ToText();
    QVERIFY(text.contains(QStringLiteral("Tsuzuku ") + info.app_version));
    for (const LibraryVersion& library : info.libraries) {
        QVERIFY2(text.contains(library.name + QLatin1Char(' ') + library.version),
                 qPrintable(library.name));
    }
    QVERIFY(text.contains(QStringLiteral("AV1 decoder: dav1d")));
}

void TestEnvironmentInfo::collect_everyFilenameEncoding_noneMissing()
{
    const EnvironmentInfo info = EnvironmentInfo::Collect();
    QVERIFY2(info.missing_filename_encodings.isEmpty(),
             qPrintable(info.missing_filename_encodings.join(QStringLiteral(", "))));
    QVERIFY(!info.ToText().contains(QStringLiteral("File name encodings")));
}

#ifndef Q_OS_WIN
void TestEnvironmentInfo::collect_noConverter_listsTheEncoding()
{
    // A system without the converter (a minimal Fedora without
    // glibc-gconv-extra, M24): the log at startup and About tell.
    FilenameDecoder::PretendMissingForTesting(FilenameDecoder::Encoding::Big5);
    const auto restore =
        qScopeGuard([] { FilenameDecoder::PretendMissingForTesting(std::nullopt); });
    const EnvironmentInfo info = EnvironmentInfo::Collect();
    QCOMPARE(info.missing_filename_encodings, QStringList{QStringLiteral("Big5")});
    QVERIFY(info.ToText().contains(QStringLiteral("File name encodings missing: Big5")));
}
#endif

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestEnvironmentInfo)
#include "test_EnvironmentInfo.moc"
