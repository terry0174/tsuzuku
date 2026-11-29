#include "Viewers.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <functional>

namespace tsuzuku::viewer_bench {

namespace {

// In each copy, so that only a copy made here is ever removed.
const QString kMark = QStringLiteral(".tsuzuku-viewer-bench");

// Copies the files under from that keep says to keep into to, with their
// folders.
bool CopyFiles(const QString& from, const QString& to,
               const std::function<bool(const QString& relative)>& keep, QString* error)
{
    const QDir source(from);
    QDirIterator files(from, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const QString path = files.next();
        const QString relative = source.relativeFilePath(path);
        if (!keep(relative)) {
            continue;
        }
        const QString target = QDir(to).filePath(relative);
        if (!QDir().mkpath(QFileInfo(target).absolutePath()) || !QFile::copy(path, target)) {
            *error = QStringLiteral("cannot copy %1 to %2")
                         .arg(QDir::toNativeSeparators(path), QDir::toNativeSeparators(target));
            return false;
        }
    }
    return true;
}

// Whether every file under the folder is one of the suffixes, and there is one.
bool HasOnly(const QString& folder, const QStringList& suffixes)
{
    QDirIterator files(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    bool any = false;
    while (files.hasNext()) {
        if (!suffixes.contains(QFileInfo(files.next()).suffix(), Qt::CaseInsensitive)) {
            return false;
        }
        any = true;
    }
    return any;
}

bool WriteFile(const QString& path, const QByteArray& bytes, QString* error)
{
    QFile file(path);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !file.open(QIODevice::WriteOnly) ||
        file.write(bytes) != bytes.size()) {
        *error = QStringLiteral("cannot write %1").arg(QDir::toNativeSeparators(path));
        return false;
    }
    return true;
}

QByteArray ReadFile(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool PrepareTsuzuku(const QString& source, const QString& copy, QString* error)
{
    if (!QFileInfo::exists(QDir(source).filePath(QStringLiteral("tsuzuku.exe")))) {
        *error = QStringLiteral("no tsuzuku.exe in %1").arg(QDir::toNativeSeparators(source));
        return false;
    }
    // The program and what it loads: the DLLs beside it, and the folders of
    // nothing but DLLs and translations (Qt's plugins, translations), not
    // the build's folders.
    QStringList folders;
    for (const QFileInfo& folder : QDir(source).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (HasOnly(folder.absoluteFilePath(), {QStringLiteral("dll"), QStringLiteral("qm")})) {
            folders << folder.fileName() + QLatin1Char('/');
        }
    }
    const auto keep = [&folders](const QString& relative) {
        if (!relative.contains(QLatin1Char('/'))) {
            return relative.compare(QLatin1String("tsuzuku.exe"), Qt::CaseInsensitive) == 0 ||
                   relative.endsWith(QLatin1String(".dll"), Qt::CaseInsensitive);
        }
        for (const QString& folder : folders) {
            if (relative.startsWith(folder)) {
                return true;
            }
        }
        return false;
    };
    return CopyFiles(source, copy, keep, error) &&
           WriteFile(QDir(copy).filePath(QStringLiteral("portable.ini")),
                     QByteArray("; Portable: the settings are in the data folder beside it "
                                "(tsuzuku-viewer-bench).\n"),
                     error);
}

bool PrepareMangaMeeya(const QString& source, const QString& copy, QString* error)
{
    if (!QFileInfo::exists(QDir(source).filePath(QStringLiteral("MangaMeeyaCE.exe")))) {
        *error = QStringLiteral("no MangaMeeyaCE.exe in %1").arg(QDir::toNativeSeparators(source));
        return false;
    }
    if (!CopyFiles(source, copy, [](const QString&) { return true; }, error)) {
        return false;
    }
    // One page at a time (PageMode: 0 one page, 1 two, 2 automatic).
    const QString settings = QDir(copy).filePath(QStringLiteral("MangaMeeyaCE.ini"));
    return WriteFile(settings,
                     WithIniValue(ReadFile(settings), QStringLiteral("ViewMode"),
                                  QStringLiteral("PageMode"), QStringLiteral("0")),
                     error);
}

QString HoneyviewProgramFolder(const QString& source)
{
    for (const QString& folder : {QDir(source).filePath(QStringLiteral("App/Honeyview")), source}) {
        if (QFileInfo::exists(QDir(folder).filePath(QStringLiteral("Honeyview32.exe"))) ||
            QFileInfo::exists(QDir(folder).filePath(QStringLiteral("Honeyview.exe")))) {
            return folder;
        }
    }
    return {};
}

bool PrepareHoneyview(const QString& source, const QString& copy, QString* error)
{
    const QString program_folder = HoneyviewProgramFolder(source);
    if (program_folder.isEmpty()) {
        *error = QStringLiteral("no App\\Honeyview\\Honeyview32.exe in %1")
                     .arg(QDir::toNativeSeparators(source));
        return false;
    }
    if (!CopyFiles(program_folder, copy, [](const QString&) { return true; }, error)) {
        return false;
    }
    const QString setting = QDir(copy).filePath(QStringLiteral("setting.ini"));
    const QString portable = QDir(source).filePath(QStringLiteral("Data/Honeyview/setting.ini"));
    const QString config = QDir(copy).filePath(QStringLiteral("config.ini"));
    static const QRegularExpression installed(
        QStringLiteral("^\\s*is_portable\\s*=\\s*0\\s*$"),
        QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
    QByteArray settings;
    if (QFileInfo::exists(portable)) {
        // The Portable one's settings, as its launcher puts them beside it.
        settings = ReadFile(portable);
    } else if (QString::fromUtf8(ReadFile(config)).contains(installed)) {
        // An installed one keeps them in the registry: the copy keeps them
        // beside it (portable), so that measuring changes nothing of them.
        if (!WriteFile(config,
                       WithIniValue(ReadFile(config), QStringLiteral("config"),
                                    QStringLiteral("is_portable"), QStringLiteral("1")),
                       error)) {
            return false;
        }
        settings = IniFromValues(QStringLiteral("setting"),
                                 RegistryValues(QStringLiteral("Software\\Honeyview")));
    } else {
        settings = ReadFile(setting);
    }
    // One page at a time, fitted in the window, as the others: the view of
    // folders (N) and of archives (A): 0 the original size, 1 fitted, 2 to
    // the width, 3 and 4 Smart Double page (left to right, right to left).
    for (const QString& key : {QStringLiteral("nStretchModeN"), QStringLiteral("nStretchModeA")}) {
        settings = WithIniValue(settings, QStringLiteral("setting"), key, QStringLiteral("1"));
    }
    return WriteFile(setting, settings, error);
}

QString ProgramIn(Viewer viewer, const QString& copy)
{
    switch (viewer) {
        case Viewer::Tsuzuku:
            return QDir(copy).filePath(QStringLiteral("tsuzuku.exe"));
        case Viewer::MangaMeeya:
            return QDir(copy).filePath(QStringLiteral("MangaMeeyaCE.exe"));
        case Viewer::Honeyview:
            break;
    }
    const QString program = QDir(copy).filePath(QStringLiteral("Honeyview32.exe"));
    return QFileInfo::exists(program) ? program
                                      : QDir(copy).filePath(QStringLiteral("Honeyview.exe"));
}

Keys Key(WORD key)
{
    Keys keys;
    keys.key = key;
    return keys;
}

}  // namespace

std::optional<ViewerSetup> PrepareCopy(Viewer viewer, const QString& source, const QString& work,
                                       const QString& name, QString* error)
{
    ViewerSetup setup;
    setup.viewer = viewer;
    setup.name = name;
    setup.source = QDir(source).absolutePath();
    setup.folder = QDir(QDir(work).absolutePath()).filePath(name);
    if (!QDir(setup.source).exists()) {
        *error =
            QStringLiteral("%1: no folder %2").arg(name, QDir::toNativeSeparators(setup.source));
        return std::nullopt;
    }
    QDir copy(setup.folder);
    if (copy.exists()) {
        if (!QFileInfo::exists(copy.filePath(kMark))) {
            *error = QStringLiteral("%1 is not a copy made by this tool: choose another --work")
                         .arg(QDir::toNativeSeparators(setup.folder));
            return std::nullopt;
        }
        if (!copy.removeRecursively()) {
            *error = QStringLiteral("cannot remove the earlier copy %1 (is it running?)")
                         .arg(QDir::toNativeSeparators(setup.folder));
            return std::nullopt;
        }
    }
    if (!WriteFile(copy.filePath(kMark), QByteArray("made by tsuzuku-viewer-bench\n"), error)) {
        return std::nullopt;
    }
    bool copied = false;
    switch (viewer) {
        case Viewer::Tsuzuku:
            copied = PrepareTsuzuku(setup.source, setup.folder, error);
            break;
        case Viewer::MangaMeeya:
            copied = PrepareMangaMeeya(setup.source, setup.folder, error);
            break;
        case Viewer::Honeyview:
            copied = PrepareHoneyview(setup.source, setup.folder, error);
            break;
    }
    if (!copied) {
        *error = name + QStringLiteral(": ") + *error;
        return std::nullopt;
    }
    setup.program = ProgramIn(viewer, setup.folder);
    setup.version = FileVersion(setup.program);
    return setup;
}

QString SourceProgram(Viewer viewer, const QString& source)
{
    QString program;
    switch (viewer) {
        case Viewer::Tsuzuku:
            program = QDir(source).filePath(QStringLiteral("tsuzuku.exe"));
            break;
        case Viewer::MangaMeeya:
            program = QDir(source).filePath(QStringLiteral("MangaMeeyaCE.exe"));
            break;
        case Viewer::Honeyview: {
            const QString folder = HoneyviewProgramFolder(source);
            if (!folder.isEmpty()) {
                program = ProgramIn(viewer, folder);
            }
            break;
        }
    }
    return QFileInfo::exists(program) ? program : QString();
}

QStringList ProgramNames(Viewer viewer)
{
    switch (viewer) {
        case Viewer::Tsuzuku:
            return {};  // the copy is portable: a Tsuzuku already open is another
        case Viewer::MangaMeeya:
            return {QStringLiteral("MangaMeeyaCE.exe")};
        case Viewer::Honeyview:
            break;
    }
    return {QStringLiteral("Honeyview32.exe"), QStringLiteral("Honeyview.exe"),
            QStringLiteral("HoneyviewPortable.exe")};
}

QStringList OpenArguments(Viewer /*viewer*/, const QString& path)
{
    return {QDir::toNativeSeparators(path)};
}

bool HasThumbnailMode(Viewer viewer)
{
    return viewer != Viewer::Honeyview;
}

QStringList ThumbnailArguments(Viewer viewer, const QString& folder, const QString& first_image)
{
    if (viewer == Viewer::MangaMeeya) {
        return {QStringLiteral("/viewmode"), QStringLiteral("1"),
                QDir::toNativeSeparators(first_image)};
    }
    return {QDir::toNativeSeparators(folder)};
}

bool SetThumbnailStart(const ViewerSetup& setup, bool thumbnails, QString* error)
{
    if (setup.viewer != Viewer::Tsuzuku) {
        return true;
    }
    const QString settings = QDir(setup.folder).filePath(QStringLiteral("data/settings.json"));
    return WriteFile(
        settings,
        WithJsonValue(ReadFile(settings), QStringLiteral("viewer.open_folder_mode"),
                      thumbnails ? QStringLiteral("thumbnail") : QStringLiteral("preview")),
        error);
}

Keys FullScreenKeys(Viewer viewer)
{
    if (viewer == Viewer::Tsuzuku) {
        return Key(VK_F11);
    }
    Keys keys = Key(VK_RETURN);  // Alt+Enter
    keys.held = {VK_MENU};
    return keys;
}

Keys NextPageKeys()
{
    return Key(VK_RIGHT);
}

Keys FirstPageKeys()
{
    return Key(VK_HOME);
}

Keys LastPageKeys()
{
    return Key(VK_END);
}

}  // namespace tsuzuku::viewer_bench
