#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>

#include "MakeNotices.h"

namespace tsuzuku {

namespace {

void WriteFile(const QString& path, const QByteArray& content)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
}

// A port as vcpkg installs it: share/<port>/vcpkg.spdx.json, and its
// copyright file unless copyright is null.
void WritePort(const QString& installed, const QString& port, const QString& version,
               const QString& license, const char* copyright)
{
    const QString dir = installed + QStringLiteral("/share/") + port;
    WriteFile(dir + QStringLiteral("/vcpkg.spdx.json"),
              QStringLiteral("{\"packages\": ["
                             "{\"SPDXID\": \"SPDXRef-port\", \"name\": \"%1\", \"versionInfo\": "
                             "\"%2\", \"licenseConcluded\": \"%3\"},"
                             "{\"SPDXID\": \"SPDXRef-binary\", \"name\": \"%1:x64\", "
                             "\"versionInfo\": \"abc\", \"licenseConcluded\": \"%3\"}]}")
                  .arg(port, version, license)
                  .toUtf8());
    if (copyright != nullptr) {
        WriteFile(dir + QStringLiteral("/copyright"), copyright);
    }
}

// An SBOM of qtbase as Qt installs it: Qt's own packages, the third-party
// code inside it (attributions, bundled libraries), and its build tools and
// test library, which the program does not have.
const QByteArray kQtBaseSbom = R"({
  "hasExtractedLicensingInfos": [
    {"licenseId": "LicenseRef-Odd", "extractedText": "The odd license."}
  ],
  "packages": [
    {"name": "qtbase", "versionInfo": "6.12.0", "licenseConcluded": "NOASSERTION"},
    {"name": "Core", "versionInfo": "6.12.0", "licenseConcluded": "LicenseRef-Qt-Commercial OR LGPL-3.0-only"},
    {"name": "moc", "versionInfo": "6.12.0", "licenseConcluded": "GPL-3.0-only"},
    {"name": "Core_Attribution_tinycbor", "versionInfo": "7.0", "licenseConcluded": "MIT",
     "copyrightText": "Copyright (c) 2015 Intel Corporation"},
    {"name": "BundledZLIB", "versionInfo": "1.3.2", "licenseConcluded": "Zlib",
     "copyrightText": "(C) 1995-2026 Jean-loup Gailly and Mark Adler"},
    {"name": "Gui_Attribution_grayraster", "versionInfo": "unknown", "licenseConcluded": "FTL OR GPL-2.0-only",
     "copyrightText": "Copyright (C) 2000-2026 by David Turner"},
    {"name": "Gui_Attribution_odd", "versionInfo": "1", "licenseConcluded": "LicenseRef-Odd",
     "copyrightText": "NOASSERTION"},
    {"name": "Test_Attribution_catch2", "versionInfo": "2.13", "licenseConcluded": "BSL-1.0",
     "copyrightText": "Catch2 authors"},
    {"name": "Bootstrap_Attribution_pcre2", "versionInfo": "10.48", "licenseConcluded": "BSD-3-Clause",
     "copyrightText": "University of Cambridge"}
  ]
})";

// The same zlib in another module: listed once.
const QByteArray kQtSvgSbom = R"({
  "packages": [
    {"name": "Svg", "versionInfo": "6.12.0", "licenseConcluded": "LicenseRef-Qt-Commercial OR LGPL-3.0-only"},
    {"name": "BundledZLIB", "versionInfo": "1.3.2", "licenseConcluded": "Zlib",
     "copyrightText": "(C) 1995-2026 Jean-loup Gailly and Mark Adler"}
  ]
})";

QStringList Names(const QList<Notice>& notices)
{
    QStringList names;
    for (const Notice& notice : notices) {
        names << notice.name;
    }
    return names;
}

}  // namespace

class TestMakeNotices : public QObject {
    Q_OBJECT

private slots:
    void readVcpkgNotices_ports_areReadWithoutTheBuildTools();
    void readVcpkgNotices_noLicenseInThePort_isLeftToItsText();
    void readVcpkgNotices_portWithoutCopyright_isAnError();
    void readQtNotices_thirdPartyCode_isListedWithoutToolsAndTests();
    void readQtNotices_missingModule_isAnError();
    void makeNotices_text_hasQtThePackagesAndTheLicenseTexts();
    void makeNotices_missingLicenseText_isAnError();
    void readComponents_file_isReadRelativeToTheList();
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    void makeNotices_thisBuild_coversEveryPortAndLicense();
#endif
};

void TestMakeNotices::readVcpkgNotices_ports_areReadWithoutTheBuildTools()
{
    QTemporaryDir dir;
    const QString installed = dir.path();
    WritePort(installed, QStringLiteral("zlib"), QStringLiteral("1.4"), QStringLiteral("Zlib"),
              "zlib's copyright");
    WritePort(installed, QStringLiteral("libjpeg-turbo"), QStringLiteral("3.2.1#1"),
              QStringLiteral("BSD-3-Clause AND IJG"), "libjpeg-turbo's copyright");
    WritePort(installed, QStringLiteral("vcpkg-cmake"), QStringLiteral("2024"),
              QStringLiteral("MIT"), "vcpkg's");
    WritePort(installed, QStringLiteral("pkgconf"), QStringLiteral("2.5"), QStringLiteral("ISC"),
              "pkgconf's");
    WriteFile(installed + QStringLiteral("/share/WebP/WebPConfig.cmake"), "a CMake package");

    QString error;
    const auto notices = ReadVcpkgNotices(installed, &error);
    QVERIFY2(notices.has_value(), qPrintable(error));
    QCOMPARE(Names(*notices),
             (QStringList{QStringLiteral("libjpeg-turbo"), QStringLiteral("zlib")}));
    const Notice& jpeg = notices->at(0);
    QCOMPARE(jpeg.version, QStringLiteral("3.2.1"));  // without the port's revision
    QCOMPARE(jpeg.license, QStringLiteral("BSD-3-Clause AND IJG"));
    QCOMPARE(jpeg.text, QStringLiteral("libjpeg-turbo's copyright"));
}

void TestMakeNotices::readVcpkgNotices_noLicenseInThePort_isLeftToItsText()
{
    QTemporaryDir dir;
    WritePort(dir.path(), QStringLiteral("libyuv"), QStringLiteral("1916"),
              QStringLiteral("LicenseRef-vcpkg-null"),
              "Copyright 2011 The LibYuv Project Authors.");
    QString error;
    const auto notices = ReadVcpkgNotices(dir.path(), &error);
    QVERIFY2(notices.has_value(), qPrintable(error));
    QCOMPARE(notices->size(), 1);
    QVERIFY(notices->at(0).license.isEmpty());
    QCOMPARE(notices->at(0).text, QStringLiteral("Copyright 2011 The LibYuv Project Authors."));
}

void TestMakeNotices::readVcpkgNotices_portWithoutCopyright_isAnError()
{
    QTemporaryDir dir;
    WritePort(dir.path(), QStringLiteral("libzip"), QStringLiteral("1.12.1"),
              QStringLiteral("BSD-3-Clause"), nullptr);
    QString error;
    QVERIFY(!ReadVcpkgNotices(dir.path(), &error).has_value());
    QVERIFY2(error.contains(QStringLiteral("libzip")), qPrintable(error));
}

void TestMakeNotices::readQtNotices_thirdPartyCode_isListedWithoutToolsAndTests()
{
    QTemporaryDir dir;
    WriteFile(dir.filePath(QStringLiteral("qtbase-6.12.0.spdx.json")), kQtBaseSbom);
    WriteFile(dir.filePath(QStringLiteral("qtsvg-6.12.0.spdx.json")), kQtSvgSbom);
    QString error;
    const auto qt = ReadQtNotices(dir.path(), QStringLiteral("6.12.0"),
                                  {QStringLiteral("qtbase"), QStringLiteral("qtsvg")}, &error);
    QVERIFY2(qt.has_value(), qPrintable(error));
    QCOMPARE(qt->version, QStringLiteral("6.12.0"));
    // Sorted by name; zlib once; not Qt Test's catch2, nor the build tools' pcre2.
    QCOMPARE(Names(qt->components),
             (QStringList{QStringLiteral("grayraster"), QStringLiteral("odd"),
                          QStringLiteral("tinycbor"), QStringLiteral("ZLIB")}));
    const Notice& grayraster = qt->components.at(0);
    QVERIFY(grayraster.version.isEmpty());  // "unknown"
    QCOMPARE(grayraster.license, QStringLiteral("FTL OR GPL-2.0-only"));
    QVERIFY(grayraster.text.contains(QStringLiteral("David Turner")));
    // The licenses whose texts are needed: the first of alternatives.
    QStringList ids = qt->license_ids;
    ids.sort();
    QCOMPARE(ids, (QStringList{QStringLiteral("FTL"), QStringLiteral("LicenseRef-Odd"),
                               QStringLiteral("MIT"), QStringLiteral("Zlib")}));
    QCOMPARE(qt->extracted_texts.value(QStringLiteral("LicenseRef-Odd")),
             QStringLiteral("The odd license."));
}

void TestMakeNotices::readQtNotices_missingModule_isAnError()
{
    QTemporaryDir dir;
    WriteFile(dir.filePath(QStringLiteral("qtbase-6.12.0.spdx.json")), kQtBaseSbom);
    QString error;
    QVERIFY(!ReadQtNotices(dir.path(), QStringLiteral("6.12.0"),
                           {QStringLiteral("qtbase"), QStringLiteral("qtwayland")}, &error)
                 .has_value());
    QVERIFY2(error.contains(QStringLiteral("qtwayland")), qPrintable(error));
}

void TestMakeNotices::makeNotices_text_hasQtThePackagesAndTheLicenseTexts()
{
    QTemporaryDir dir;
    WriteFile(dir.filePath(QStringLiteral("sbom/qtbase-6.12.0.spdx.json")), kQtBaseSbom);
    const QString licenses = dir.filePath(QStringLiteral("licenses"));
    WriteFile(licenses + QStringLiteral("/LGPL-3.0-only.txt"), "GNU LESSER GENERAL PUBLIC LICENSE");
    WriteFile(licenses + QStringLiteral("/MIT.txt"), "MIT License text");
    WriteFile(licenses + QStringLiteral("/Zlib.txt"), "zlib License text");
    WriteFile(licenses + QStringLiteral("/FTL.txt"), "The FreeType Project LICENSE");
    QString error;
    const auto qt = ReadQtNotices(dir.filePath(QStringLiteral("sbom")), QStringLiteral("6.12.0"),
                                  {QStringLiteral("qtbase")}, &error);
    QVERIFY2(qt.has_value(), qPrintable(error));
    const QList<Notice> packages{
        {QStringLiteral("libzip"), QStringLiteral("1.12.1"), QStringLiteral("BSD-3-Clause"),
         QStringLiteral("Copyright (C) 1999-2024 Dieter Baron and Thomas Klausner")}};

    const auto text = MakeNotices(*qt, packages, licenses, &error);
    QVERIFY2(text.has_value(), qPrintable(error));
    // In order: the program's license, Qt and its LGPL, Qt's third-party code,
    // the packages, the license texts.
    const QStringList expected{
        QStringLiteral("GNU General Public License"),
        QStringLiteral("Qt 6.12.0"),
        QStringLiteral("GNU LESSER GENERAL PUBLIC LICENSE"),
        QStringLiteral("tinycbor 7.0"),
        QStringLiteral("Copyright (c) 2015 Intel Corporation"),
        QStringLiteral("libzip 1.12.1"),
        QStringLiteral("Dieter Baron"),
        QStringLiteral("The FreeType Project LICENSE"),
        QStringLiteral("The odd license."),
        QStringLiteral("MIT License text"),
        QStringLiteral("zlib License text"),
    };
    qsizetype from = 0;
    for (const QString& part : expected) {
        const qsizetype at = text->indexOf(part, from);
        QVERIFY2(at >= 0, qPrintable(part));
        from = at + part.size();
    }
    // Not what the program does not have. GPL-2.0-only, the alternative not
    // taken, has no text in the folder, and none was needed.
    QVERIFY(!text->contains(QStringLiteral("catch2")));
}

void TestMakeNotices::makeNotices_missingLicenseText_isAnError()
{
    QTemporaryDir dir;
    WriteFile(dir.filePath(QStringLiteral("sbom/qtbase-6.12.0.spdx.json")), kQtBaseSbom);
    const QString licenses = dir.filePath(QStringLiteral("licenses"));
    WriteFile(licenses + QStringLiteral("/LGPL-3.0-only.txt"), "LGPL");
    WriteFile(licenses + QStringLiteral("/MIT.txt"), "MIT");
    WriteFile(licenses + QStringLiteral("/Zlib.txt"), "zlib");
    QString error;
    const auto qt = ReadQtNotices(dir.filePath(QStringLiteral("sbom")), QStringLiteral("6.12.0"),
                                  {QStringLiteral("qtbase")}, &error);
    QVERIFY2(qt.has_value(), qPrintable(error));
    QVERIFY(!MakeNotices(*qt, {}, licenses, &error).has_value());
    QVERIFY2(error.contains(QStringLiteral("FTL")), qPrintable(error));
}

void TestMakeNotices::readComponents_file_isReadRelativeToTheList()
{
    QTemporaryDir dir;
    WriteFile(dir.filePath(QStringLiteral("third_party/stb/LICENSE")), "stb's license");
    WriteFile(dir.filePath(QStringLiteral("third_party/notices.json")),
              R"([{"name": "stb_image_resize2", "version": "2.51", "license": "MIT OR Unlicense",
                   "file": "stb/LICENSE"}])");
    QString error;
    const auto components =
        ReadComponents(dir.filePath(QStringLiteral("third_party/notices.json")), &error);
    QVERIFY2(components.has_value(), qPrintable(error));
    QCOMPARE(components->size(), 1);
    QCOMPARE(components->at(0).name, QStringLiteral("stb_image_resize2"));
    QCOMPARE(components->at(0).version, QStringLiteral("2.51"));
    QCOMPARE(components->at(0).license, QStringLiteral("MIT OR Unlicense"));
    QCOMPARE(components->at(0).text, QStringLiteral("stb's license"));

    WriteFile(dir.filePath(QStringLiteral("third_party/missing.json")),
              R"([{"name": "x", "version": "1", "license": "MIT", "file": "none"}])");
    QVERIFY(!ReadComponents(dir.filePath(QStringLiteral("third_party/missing.json")), &error)
                 .has_value());
}

#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
void TestMakeNotices::makeNotices_thisBuild_coversEveryPortAndLicense()
{
    // The packages' notices from this build's vcpkg and Qt (docs/milestones/
    // M20-packaging-release.md): resources/licenses has every text Qt's
    // third-party code names, and every port is listed.
    QString error;
    const auto ports = ReadVcpkgNotices(QStringLiteral(TSUZUKU_VCPKG_INSTALLED_DIR), &error);
    QVERIFY2(ports.has_value(), qPrintable(error));
    for (const char* port : {"libarchive", "libavif", "libjpeg-turbo", "libjxl", "libpng",
                             "libwebp", "libzip", "dav1d", "zlib"}) {
        QVERIFY2(Names(*ports).contains(QString::fromLatin1(port)), port);
    }
    const auto qt = ReadQtNotices(QStringLiteral(TSUZUKU_QT_SBOM_DIR),
                                  QStringLiteral(TSUZUKU_QT_VERSION), ShippedQtModules(), &error);
    QVERIFY2(qt.has_value(), qPrintable(error));
    QList<Notice> packages = *ports;
    const auto components =
        ReadComponents(QStringLiteral(TSUZUKU_SOURCE_DIR "/third_party/notices.json"), &error);
    QVERIFY2(components.has_value(), qPrintable(error));
    packages += *components;
    // The Linux package's own (scripts/package-linux.sh), read everywhere.
    const auto linux_components = ReadComponents(
        QStringLiteral(TSUZUKU_SOURCE_DIR "/third_party/notices-linux.json"), &error);
    QVERIFY2(linux_components.has_value(), qPrintable(error));
    packages += *linux_components;
    const auto text = MakeNotices(*qt, packages,
                                  QStringLiteral(TSUZUKU_SOURCE_DIR "/resources/licenses"), &error);
    QVERIFY2(text.has_value(), qPrintable(error));
    QVERIFY(text->contains(QStringLiteral("stb_image_resize2")));
    QVERIFY(text->contains(QStringLiteral("adwaita window decoration")));
}
#endif

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestMakeNotices)
#include "test_MakeNotices.moc"
