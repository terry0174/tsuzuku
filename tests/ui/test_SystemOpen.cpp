// Opening a file or folder with the system's program, and the message when
// that fails (ui/SystemOpen.h; docs/milestones/M21-post-1.0-fixes.md, M20-R4).

#include <QApplication>
#include <QClipboard>
#include <QDeadlineTimer>
#include <QDir>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QTest>
#include <QTimer>
#include <QUrl>

#include <functional>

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

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestSystemOpen)
#include "test_SystemOpen.moc"
