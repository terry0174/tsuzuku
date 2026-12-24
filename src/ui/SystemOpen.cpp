#include "ui/SystemOpen.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QUrl>

#include <utility>

#include "diagnostics/LogCategories.h"

namespace tsuzuku {

namespace {

// Set by the tests only; used from the main thread.
SystemOpen::Opener& TestOpener()
{
    static SystemOpen::Opener opener;
    return opener;
}

std::function<bool()>& TestHasOpener()
{
    static std::function<bool()> has_opener;
    return has_opener;
}

}  // namespace

bool SystemOpen::Open(QWidget* parent, const QString& path, const QString& failure)
{
    return OpenUrl(parent, QUrl::fromLocalFile(path), QDir::toNativeSeparators(path), failure);
}

bool SystemOpen::OpenWeb(QWidget* parent, const QUrl& url, const QString& failure)
{
    return OpenUrl(parent, url, url.toString(), failure);
}

bool SystemOpen::OpenUrl(QWidget* parent, const QUrl& url, const QString& place,
                         const QString& failure)
{
    const Opener& opener = TestOpener();
    // Not only what openUrl() answers: on Wayland it is true before Qt has
    // tried, and without a program to open it, Qt fails later (M21-02). It
    // is called all the same: Qt may know a way not looked for here (the
    // portal of a sandbox).
    const bool has_opener = HasOpener();
    if ((opener ? opener(url) : QDesktopServices::openUrl(url)) && has_opener) {
        return true;
    }
    qCWarning(lcUi).noquote() << "Cannot open with the system's program:" << place;

    // A warning as the others (Cannot Paste...). All in the main text, plain
    // (a folder may be named like a tag) and selectable: the informative
    // text of a message box cannot be selected.
    QMessageBox box(QMessageBox::Warning, tr("Cannot Open"), QString(), QMessageBox::Ok, parent);
    box.setTextFormat(Qt::PlainText);
    box.setText(QStringLiteral("%1\n\n%2\n%3")
                    .arg(failure,
                         tr("No program was found to open it, or opening it failed. It is here:"),
                         place));
    box.setTextInteractionFlags(Qt::TextSelectableByMouse);
    // Copies and closes, as every button of a message box closes it.
    QPushButton* copy = box.addButton(tr("&Copy Location"), QMessageBox::ActionRole);
    box.setDefaultButton(QMessageBox::Ok);
    // Esc and the window's close button: with an action button beside OK, a
    // message box has no escape button of its own, and ignores both.
    box.setEscapeButton(QMessageBox::Ok);
    box.exec();
    if (box.clickedButton() == copy) {
        QGuiApplication::clipboard()->setText(place);
    }
    return false;
}

bool SystemOpen::HasOpener()
{
    if (TestHasOpener()) {
        return TestHasOpener()();
    }
    if (TestOpener()) {
        return true;  // a test's: the system's programs are not its concern
    }
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    // What Qt 6.12 tries (QDesktopUnixServices::openDocument()): the desktop
    // portal, then the first of these programs it finds (the KDE and GNOME
    // ones on those desktops only; any of them is taken here).
    if (!QStandardPaths::locate(
             QStandardPaths::GenericDataLocation,
             QStringLiteral("dbus-1/services/org.freedesktop.portal.Desktop.service"))
             .isEmpty()) {
        return true;
    }
    for (const char* program : {"xdg-open", "kde-open", "kde-open5", "gnome-open", "google-chrome",
                                "firefox", "mozilla", "opera"}) {
        if (!QStandardPaths::findExecutable(QString::fromLatin1(program)).isEmpty()) {
            return true;
        }
    }
    return false;
#else
    return true;  // Windows and macOS open files themselves
#endif
}

void SystemOpen::SetOpenerForTesting(Opener opener)
{
    TestOpener() = std::move(opener);
}

void SystemOpen::SetHasOpenerForTesting(std::function<bool()> has_opener)
{
    TestHasOpener() = std::move(has_opener);
}

}  // namespace tsuzuku
