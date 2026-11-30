#include "ui/SystemOpen.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QMessageBox>
#include <QPushButton>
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

}  // namespace

bool SystemOpen::Open(QWidget* parent, const QString& path, const QString& failure)
{
    const QUrl url = QUrl::fromLocalFile(path);
    const Opener& opener = TestOpener();
    if (opener ? opener(url) : QDesktopServices::openUrl(url)) {
        return true;
    }
    const QString place = QDir::toNativeSeparators(path);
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

void SystemOpen::SetOpenerForTesting(Opener opener)
{
    TestOpener() = std::move(opener);
}

}  // namespace tsuzuku
