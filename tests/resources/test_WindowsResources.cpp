// The resources of the Windows executable (docs/milestones/
// M20-packaging-release.md, 程式的圖示): its icon, for Explorer, the shortcuts
// and Qt's windows, and its version, for the file's properties.

#include <QList>
#include <QString>
#include <QStringList>
#include <QTest>

#include <string>
#include <vector>

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace tsuzuku {

namespace {

const QString kExecutable = QStringLiteral(TSUZUKU_EXE);

// The executable's version information; empty when it has none.
std::vector<char> VersionInfo()
{
    const std::wstring path = kExecutable.toStdWString();
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    std::vector<char> data(size);
    if (size == 0 || !GetFileVersionInfoW(path.c_str(), 0, size, data.data())) {
        return {};
    }
    return data;
}

// A value of the version information in US English, the language it is
// written in; empty when missing.
QString VersionString(const std::vector<char>& info, const QString& name)
{
    const std::wstring key = (QStringLiteral("\\StringFileInfo\\040904B0\\") + name).toStdWString();
    void* value = nullptr;
    UINT length = 0;  // in characters, with the ending null
    if (info.empty() || !VerQueryValueW(info.data(), key.c_str(), &value, &length) || length == 0) {
        return {};
    }
    return QString::fromWCharArray(static_cast<const wchar_t*>(value),
                                   static_cast<qsizetype>(length) - 1);
}

}  // namespace

class TestWindowsResources : public QObject {
    Q_OBJECT

private slots:
    void executable_version_isTheProgramsVersion();
    void executable_names_sayTsuzuku();
    void executable_icon_isThereInEachSize();
};

void TestWindowsResources::executable_version_isTheProgramsVersion()
{
    const std::vector<char> info = VersionInfo();
    QVERIFY(!info.empty());
    QCOMPARE(VersionString(info, QStringLiteral("FileVersion")), QStringLiteral(TSUZUKU_VERSION));
    QCOMPARE(VersionString(info, QStringLiteral("ProductVersion")),
             QStringLiteral(TSUZUKU_VERSION));
    // The numbers, as Explorer sorts and compares them.
    void* value = nullptr;
    UINT length = 0;
    QVERIFY(VerQueryValueW(info.data(), L"\\", &value, &length));
    const auto* fixed = static_cast<const VS_FIXEDFILEINFO*>(value);
    const QStringList parts = QStringLiteral(TSUZUKU_VERSION).split(QLatin1Char('.'));
    QCOMPARE(parts.size(), 3);
    QCOMPARE(HIWORD(fixed->dwFileVersionMS), parts[0].toUShort());
    QCOMPARE(LOWORD(fixed->dwFileVersionMS), parts[1].toUShort());
    QCOMPARE(HIWORD(fixed->dwFileVersionLS), parts[2].toUShort());
    QCOMPARE(fixed->dwProductVersionMS, fixed->dwFileVersionMS);
    QCOMPARE(fixed->dwProductVersionLS, fixed->dwFileVersionLS);
}

void TestWindowsResources::executable_names_sayTsuzuku()
{
    const std::vector<char> info = VersionInfo();
    // The file description is the name Task Manager shows.
    QCOMPARE(VersionString(info, QStringLiteral("FileDescription")), QStringLiteral("Tsuzuku"));
    QCOMPARE(VersionString(info, QStringLiteral("ProductName")), QStringLiteral("Tsuzuku"));
    QCOMPARE(VersionString(info, QStringLiteral("OriginalFilename")),
             QStringLiteral("tsuzuku.exe"));
    QVERIFY(VersionString(info, QStringLiteral("LegalCopyright"))
                .startsWith(QStringLiteral("Copyright")));
}

void TestWindowsResources::executable_icon_isThereInEachSize()
{
    const std::wstring path = kExecutable.toStdWString();
    const HMODULE module = LoadLibraryExW(
        path.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    QVERIFY(module != nullptr);
    // Qt gives its windows the icon named IDI_ICON1 as their class's icon.
    // Its directory lists the sizes of resources/windows/tsuzuku.ico.
    const HRSRC group = FindResourceW(module, L"IDI_ICON1", MAKEINTRESOURCEW(14));  // RT_GROUP_ICON
    QVERIFY(group != nullptr);
    const auto* directory =
        static_cast<const unsigned char*>(LockResource(LoadResource(module, group)));
    QVERIFY(directory != nullptr);
    const int count = directory[4] | (directory[5] << 8);
    QList<int> sides;
    for (int i = 0; i < count; ++i) {
        const int width = directory[6 + 14 * i];  // each entry is 14 bytes; 256 is 0
        sides.append(width == 0 ? 256 : width);
    }
    QCOMPARE(sides, (QList<int>{16, 20, 24, 32, 40, 48, 64, 256}));
    // The system reads them: the bitmaps and the PNG of the largest.
    for (const int side : {16, 256}) {
        const auto icon =
            static_cast<HICON>(LoadImageW(module, L"IDI_ICON1", IMAGE_ICON, side, side, 0));
        QVERIFY2(icon != nullptr, qPrintable(QString::number(side)));
        DestroyIcon(icon);
    }
    FreeLibrary(module);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestWindowsResources)
#include "test_WindowsResources.moc"
