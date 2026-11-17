#include "ui/FileClipboard.h"

#include <QByteArray>
#include <QClipboard>
#include <QGuiApplication>
#include <QList>
#include <QMimeData>
#include <QUrl>
#include <QtEndian>

#include <utility>

namespace tsuzuku {

namespace {

// Explorer's mark of what a paste of the files does, a DWORD of DROPEFFECT_
// flags, by the name Qt gives the clipboard formats of Windows.
const QString kDropEffectFormat =
    QStringLiteral("application/x-qt-windows-mime;value=\"Preferred DropEffect\"");
constexpr quint32 kDropEffectCopy = 1;
constexpr quint32 kDropEffectMove = 2;
#ifdef Q_OS_WIN
constexpr quint32 kDropEffectLink = 4;
#endif

// GNOME's file manager: "copy" or "cut", then a URL for each file, a line
// each.
const QString kGnomeFormat = QStringLiteral("x-special/gnome-copied-files");
// KDE's file manager: "1" when the files were cut.
const QString kKdeCutFormat = QStringLiteral("application/x-kde-cutselection");

}  // namespace

QMimeData* MakeFilesMimeData(const QStringList& paths, bool cut)
{
    auto* data = new QMimeData;
    QList<QUrl> urls;
    urls.reserve(paths.size());
    for (const QString& path : paths) {
        urls << QUrl::fromLocalFile(path);
    }
    data->setUrls(urls);
#ifdef Q_OS_WIN
    // As Explorer marks them.
    QByteArray effect(sizeof(quint32), Qt::Uninitialized);
    qToLittleEndian<quint32>(cut ? kDropEffectMove : kDropEffectCopy | kDropEffectLink,
                             effect.data());
    data->setData(kDropEffectFormat, effect);
#else
    // Finder has no way to mark files cut: there they are copied.
    QByteArray gnome(cut ? "cut" : "copy");
    for (const QUrl& url : std::as_const(urls)) {
        gnome += '\n' + url.toEncoded();
    }
    data->setData(kGnomeFormat, gnome);
    if (cut) {
        data->setData(kKdeCutFormat, QByteArrayLiteral("1"));
    }
#endif
    return data;
}

ClipboardFiles ReadFilesMimeData(const QMimeData* data)
{
    ClipboardFiles files;
    if (data == nullptr) {
        return files;
    }
    QList<QUrl> urls = data->urls();
    const QList<QByteArray> gnome = data->data(kGnomeFormat).split('\n');
    if (urls.isEmpty()) {
        for (qsizetype i = 1; i < gnome.size(); ++i) {
            const QByteArray url = gnome[i].trimmed();
            if (!url.isEmpty()) {
                urls << QUrl::fromEncoded(url);
            }
        }
    }
    for (const QUrl& url : std::as_const(urls)) {
        if (url.isLocalFile()) {
            files.paths << url.toLocalFile();
        }
    }
    if (files.paths.isEmpty()) {
        return files;
    }
    const QByteArray effect = data->data(kDropEffectFormat);
    if (effect.size() >= qsizetype(sizeof(quint32))) {
        const auto flags = qFromLittleEndian<quint32>(effect.constData());
        files.cut = (flags & kDropEffectMove) != 0 && (flags & kDropEffectCopy) == 0;
    } else {
        files.cut = gnome.first().trimmed() == "cut" || data->data(kKdeCutFormat) == "1";
    }
    return files;
}

SystemClipboard::~SystemClipboard()
{
    QObject::disconnect(connection_);
}

void SystemClipboard::SetFiles(const QStringList& paths, bool cut)
{
    QGuiApplication::clipboard()->setMimeData(MakeFilesMimeData(paths, cut));
}

ClipboardFiles SystemClipboard::GetFiles() const
{
    return ReadFilesMimeData(QGuiApplication::clipboard()->mimeData());
}

void SystemClipboard::Clear()
{
    QGuiApplication::clipboard()->clear();
}

void SystemClipboard::SetOnChanged(std::function<void()> changed)
{
    QObject::disconnect(connection_);
    if (changed) {
        connection_ = QObject::connect(QGuiApplication::clipboard(), &QClipboard::dataChanged,
                                       std::move(changed));
    }
}

}  // namespace tsuzuku
