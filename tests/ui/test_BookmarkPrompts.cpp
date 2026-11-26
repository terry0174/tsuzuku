#include <QApplication>
#include <QMessageBox>
#include <QTest>
#include <QTimer>

#include <functional>
#include <utility>

#include "ui/BookmarkPrompts.h"

namespace tsuzuku {

class TestBookmarkPrompts : public QObject {
    Q_OBJECT

private slots:
    void showInformation_htmlInTheText_shownAsWritten();
    void showWarning_htmlInTheText_shownAsWritten();
    void confirmDeleteFolder_htmlInTheName_shownAsWritten();

private:
    // The message box show opens, as it is shown: its text format and its
    // text; then cancelled.
    static std::pair<Qt::TextFormat, QString> Shown(const std::function<void()>& show);
};

std::pair<Qt::TextFormat, QString> TestBookmarkPrompts::Shown(const std::function<void()>& show)
{
    Qt::TextFormat format = Qt::AutoText;
    QString text;
    // It waits in a loop of its own: looked at and closed from there.
    QTimer closer;
    closer.setInterval(10);
    QObject::connect(&closer, &QTimer::timeout, [&format, &text, &closer] {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (box == nullptr) {
            return;
        }
        closer.stop();
        format = box->textFormat();
        text = box->text();
        box->reject();
    });
    closer.start();
    show();
    return {format, text};
}

void TestBookmarkPrompts::showInformation_htmlInTheText_shownAsWritten()
{
    // The user's names in it (a folder, a file): "<b>連載</b>" is shown as
    // written, not in bold (review of M18-07; as the file actions' messages).
    BookmarkPrompts prompts;
    const QString text =
        QStringLiteral("Imported from a&lt;b.json into “<b>連載</b>”.\n\nBookmarks: 1");
    const auto [format, shown] = Shown(
        [&prompts, &text] { prompts.ShowInformation(nullptr, QStringLiteral("Import"), text); });
    QCOMPARE(format, Qt::PlainText);
    QCOMPARE(shown, text);
}

void TestBookmarkPrompts::showWarning_htmlInTheText_shownAsWritten()
{
    BookmarkPrompts prompts;
    const QString text = QStringLiteral("<i>a</i>.json is not a JSON file.");
    const auto [format, shown] =
        Shown([&prompts, &text] { prompts.ShowWarning(nullptr, QStringLiteral("Import"), text); });
    QCOMPARE(format, Qt::PlainText);
    QCOMPARE(shown, text);
}

void TestBookmarkPrompts::confirmDeleteFolder_htmlInTheName_shownAsWritten()
{
    BookmarkPrompts prompts;
    bool deleted = true;
    const auto [format, shown] = Shown([&prompts, &deleted] {
        deleted = prompts.ConfirmDeleteFolder(nullptr, QStringLiteral("<b>連載</b>"));
    });
    QVERIFY(!deleted);  // cancelled
    QCOMPARE(format, Qt::PlainText);
    QVERIFY2(shown.contains(QStringLiteral("<b>連載</b>")), qPrintable(shown));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestBookmarkPrompts)
#include "test_BookmarkPrompts.moc"
