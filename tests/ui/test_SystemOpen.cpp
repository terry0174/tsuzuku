// Opening a file or folder with the system's program, and the message when
// that fails (ui/SystemOpen.h; docs/milestones/M21-post-1.0-fixes.md, M20-R4).

#include <QApplication>
#include <QClipboard>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUrl>

#include <functional>
#include <utility>

#include "ui/SystemOpen.h"

namespace tsuzuku {

class TestSystemOpen : public QObject {
    Q_OBJECT

private slots:
    void cleanup();
    void open_opened_showsNoMessage();
    void open_notOpened_saysWhereItIs();
    void open_copyLocation_putsItOnTheClipboard();
    void open_escape_closesTheMessage();
    void open_reportedButNoProgramToOpenIt_saysWhereItIs();
    void openWeb_opened_asksForTheAddress();
    void openWeb_notOpened_saysTheAddress();
    void hasOpener_programsOrPortal_lookedForOnLinux();

private:
    // Runs run, which shows a message box: look is given it while it is
    // shown, then the button whose text is press (OK when empty) is clicked.
    // Whether a message box was shown.
    static bool WithMessageBox(const std::function<void()>& run,
                               const std::function<void(QMessageBox&)>& look,
                               const QString& press = {});
};

bool TestSystemOpen::WithMessageBox(const std::function<void()>& run,
                                    const std::function<void(QMessageBox&)>& look,
                                    const QString& press)
{
    bool shown = false;
    // It waits in a loop of its own: looked at and closed from there.
    QTimer closer;
    closer.setInterval(10);
    QObject::connect(&closer, &QTimer::timeout, [&] {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (box == nullptr) {
            return;
        }
        closer.stop();
        shown = true;
        if (look) {
            look(*box);
        }
        QAbstractButton* button = box->button(QMessageBox::Ok);
        for (QAbstractButton* each : box->buttons()) {
            if (!press.isEmpty() && each->text() == press) {
                button = each;
            }
        }
        button->click();
    });
    closer.start();
    run();
    return shown;
}

void TestSystemOpen::cleanup()
{
    SystemOpen::SetOpenerForTesting({});
    SystemOpen::SetHasOpenerForTesting({});
}

void TestSystemOpen::open_opened_showsNoMessage()
{
    QList<QUrl> asked;
    SystemOpen::SetOpenerForTesting([&asked](const QUrl& url) {
        asked << url;
        return true;
    });
    const QString path = QDir::temp().filePath(QStringLiteral("logs"));

    const bool shown = WithMessageBox(
        [&path] {
            QVERIFY(SystemOpen::Open(nullptr, path, QStringLiteral("Not shown.")));
            QCoreApplication::processEvents();  // a message box would be shown by now
        },
        {});

    QVERIFY(!shown);
    QCOMPARE(asked, QList<QUrl>{QUrl::fromLocalFile(path)});
}

void TestSystemOpen::open_notOpened_saysWhereItIs()
{
    // No program to open it (WSL): the first line says what, then where it is,
    // as written (a folder named like a tag) and selectable.
    SystemOpen::SetOpenerForTesting([](const QUrl&) { return false; });
    const QString path = QDir::temp().filePath(QStringLiteral("<b>logs</b>"));
    QString title;
    QString text;
    Qt::TextFormat format = Qt::AutoText;
    Qt::TextInteractionFlags flags;
    bool opened = true;
    QTest::ignoreMessage(
        QtWarningMsg, QRegularExpression(QStringLiteral("Cannot open with the system's program")));

    const bool shown = WithMessageBox(
        [&] {
            opened = SystemOpen::Open(nullptr, path,
                                      QStringLiteral("The log folder could not be opened."));
        },
        [&](QMessageBox& box) {
            title = box.windowTitle();
            text = box.text();
            format = box.textFormat();
            flags = box.textInteractionFlags();
        });

    QVERIFY(shown);
    QVERIFY(!opened);
#ifndef Q_OS_MACOS
    // A message box on macOS has no title: QMessageBox::setWindowTitle() does
    // nothing there (the macOS guidelines; CI's macOS, M21).
    QCOMPARE(title, QStringLiteral("Cannot Open"));
#endif
    QVERIFY2(text.startsWith(QStringLiteral("The log folder could not be opened.\n")),
             qPrintable(text));
    QVERIFY2(text.endsWith(QStringLiteral("\n") + QDir::toNativeSeparators(path)),
             qPrintable(text));
    QCOMPARE(format, Qt::PlainText);
    QVERIFY(flags.testFlag(Qt::TextSelectableByMouse));
}

void TestSystemOpen::open_copyLocation_putsItOnTheClipboard()
{
    SystemOpen::SetOpenerForTesting([](const QUrl&) { return false; });
    const QString path = QDir::temp().filePath(QStringLiteral("LICENSE.txt"));
    QGuiApplication::clipboard()->clear();
    QTest::ignoreMessage(
        QtWarningMsg, QRegularExpression(QStringLiteral("Cannot open with the system's program")));

    const bool shown = WithMessageBox(
        [&path] {
            SystemOpen::Open(nullptr, path, QStringLiteral("The license could not be opened."));
        },
        {}, QStringLiteral("&Copy Location"));

    QVERIFY(shown);
    QCOMPARE(QGuiApplication::clipboard()->text(), QDir::toNativeSeparators(path));
}

void TestSystemOpen::open_escape_closesTheMessage()
{
    // Esc closes it, and so does the window's close button (the same escape
    // button): with OK and an action button only, a message box has none of
    // its own (M21 code review). On macOS Esc clicks the button with an
    // animation, after it (QMessageBox::keyPressEvent(); CI's macOS, M21):
    // the message is waited for, and closed by the test only when Esc has
    // not closed it long after.
    SystemOpen::SetOpenerForTesting([](const QUrl&) { return false; });
    bool escaped = false;
    bool forced = false;
    QDeadlineTimer deadline;
    QTimer closer;  // the message waits in a loop of its own
    closer.setInterval(10);
    QObject::connect(&closer, &QTimer::timeout, [&escaped, &forced, &deadline] {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (box == nullptr) {
            return;
        }
        if (!escaped) {
            escaped = true;
            deadline.setRemainingTime(5000);
            QTest::keyClick(box, Qt::Key_Escape);
        } else if (deadline.hasExpired()) {
            forced = true;  // not closed by Esc: not to wait forever
            box->button(QMessageBox::Ok)->click();
        }
    });
    closer.start();
    QTest::ignoreMessage(
        QtWarningMsg, QRegularExpression(QStringLiteral("Cannot open with the system's program")));

    SystemOpen::Open(nullptr, QDir::temp().filePath(QStringLiteral("logs")),
                     QStringLiteral("The log folder could not be opened."));

    QVERIFY(escaped);
    QVERIFY(!forced);
}

void TestSystemOpen::open_reportedButNoProgramToOpenIt_saysWhereItIs()
{
    // On Wayland Qt reports success at once and opens only later, once the
    // compositor has given it an activation token, failing then in its log
    // alone (WSLg, M21-02): with no program to open it, the message is shown
    // all the same.
    SystemOpen::SetOpenerForTesting([](const QUrl&) { return true; });
    SystemOpen::SetHasOpenerForTesting([] { return false; });
    const QString path = QDir::temp().filePath(QStringLiteral("logs"));
    QString text;
    bool opened = true;
    QTest::ignoreMessage(
        QtWarningMsg, QRegularExpression(QStringLiteral("Cannot open with the system's program")));

    const bool shown = WithMessageBox(
        [&] {
            opened = SystemOpen::Open(nullptr, path,
                                      QStringLiteral("The log folder could not be opened."));
        },
        [&text](QMessageBox& box) { text = box.text(); });

    QVERIFY(shown);
    QVERIFY(!opened);
    QVERIFY2(text.endsWith(QStringLiteral("\n") + QDir::toNativeSeparators(path)),
             qPrintable(text));
}

void TestSystemOpen::openWeb_opened_asksForTheAddress()
{
    // The user guide (docs/milestones/M30-startup-history.md, 設計重點 2.2):
    // in the browser, as it is.
    QList<QUrl> asked;
    SystemOpen::SetOpenerForTesting([&asked](const QUrl& url) {
        asked << url;
        return true;
    });
    const QUrl url(QStringLiteral("https://example.com/guide.md"));

    const bool shown = WithMessageBox(
        [&url] {
            QVERIFY(SystemOpen::OpenWeb(nullptr, url, QStringLiteral("Not shown.")));
            QCoreApplication::processEvents();
        },
        {});

    QVERIFY(!shown);
    QCOMPARE(asked, QList<QUrl>{url});
}

void TestSystemOpen::openWeb_notOpened_saysTheAddress()
{
    SystemOpen::SetOpenerForTesting([](const QUrl&) { return false; });
    const QUrl url(QStringLiteral("https://example.com/guide.md"));
    QString text;
    QTest::ignoreMessage(
        QtWarningMsg, QRegularExpression(QStringLiteral("Cannot open with the system's program")));

    const bool shown = WithMessageBox(
        [&] {
            QVERIFY(!SystemOpen::OpenWeb(nullptr, url,
                                         QStringLiteral("The user guide could not be opened.")));
        },
        [&text](QMessageBox& box) { text = box.text(); });

    QVERIFY(shown);
    QVERIFY2(text.startsWith(QStringLiteral("The user guide could not be opened.\n")),
             qPrintable(text));
    QVERIFY2(text.endsWith(QStringLiteral("\nhttps://example.com/guide.md")), qPrintable(text));
}

void TestSystemOpen::hasOpener_programsOrPortal_lookedForOnLinux()
{
    // As Qt looks for a program (QDesktopUnixServices): the desktop portal's
    // D-Bus service, xdg-open (or the desktop's own, or a browser); WSL has
    // none of them. Looked for in an empty PATH and data folders here.
    // Windows and macOS open files themselves.
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("bin")));
    QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("share/dbus-1/services")));
    const auto keep = [](const char* name) {
        return std::pair<bool, QByteArray>(qEnvironmentVariableIsSet(name), qgetenv(name));
    };
    const auto path = keep("PATH");
    const auto data_dirs = keep("XDG_DATA_DIRS");
    const auto data_home = keep("XDG_DATA_HOME");
    const auto restore = qScopeGuard([&] {
        for (const auto& [name, value] :
             {std::pair{"PATH", path}, std::pair{"XDG_DATA_DIRS", data_dirs},
              std::pair{"XDG_DATA_HOME", data_home}}) {
            if (value.first) {
                qputenv(name, value.second);
            } else {
                qunsetenv(name);
            }
        }
    });
    qputenv("PATH", QFile::encodeName(dir.filePath(QStringLiteral("bin"))));
    qputenv("XDG_DATA_DIRS", QFile::encodeName(dir.filePath(QStringLiteral("share"))));
    qputenv("XDG_DATA_HOME", QFile::encodeName(dir.filePath(QStringLiteral("home"))));
    const auto create = [](const QString& file) {
        QFile created(file);
        QVERIFY(created.open(QIODevice::WriteOnly));
        created.write("#!/bin/sh\n");
        created.close();
        QVERIFY(created.setPermissions(created.permissions() | QFileDevice::ExeOwner));
    };

    QVERIFY(!SystemOpen::HasOpener());  // as in WSL
    const QString portal = dir.filePath(
        QStringLiteral("share/dbus-1/services/org.freedesktop.portal.Desktop.service"));
    create(portal);
    QVERIFY(SystemOpen::HasOpener());
    QVERIFY(QFile::remove(portal));
    QVERIFY(!SystemOpen::HasOpener());
    create(dir.filePath(QStringLiteral("bin/xdg-open")));
    QVERIFY(SystemOpen::HasOpener());
#else
    QVERIFY(SystemOpen::HasOpener());
#endif
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestSystemOpen)
#include "test_SystemOpen.moc"
