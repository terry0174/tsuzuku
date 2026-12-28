#include <memory>

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextDocument>
#include <QTimer>
#include <QUrl>

#include "core/AppPaths.h"
#include "diagnostics/EnvironmentInfo.h"
#include "ui/AboutDialog.h"
#include "ui/Appearance.h"
#include "ui/SystemOpen.h"

namespace tsuzuku {

class TestAboutDialog : public QObject {
    Q_OBJECT

private slots:
    void init();
    void report_listsVersionsModeAndFolders();
    void hideHome_folderInIt_writtenFromItsVariable();
    void license_links_reachedWithTheKeyboard();
    void report_missingFilenameEncodings_listsThem();
    void title_showsVersion();
    void copy_putsReportOnClipboard();
    void license_filesBesideTheProgram_areLinked();
    void license_filesInShareDoc_areLinked();
    void license_noFiles_isTheSentenceOnly();
    void license_largeFont_leavesTheReportItsRoom();
    void license_folderNameLikeAnEntity_linksToTheFile();
    void license_linkActivated_opensTheFile();
    void license_fileNotOpened_saysWhichAndWhere();

private:
    static EnvironmentInfo FakeEnvironment();
    static void WriteFile(const QString& path);
    static QString Href(const QString& path);
    static QStringList Links(const QString& html);

    std::unique_ptr<QTemporaryDir> dir_;
    AppPaths paths_;
};

void TestAboutDialog::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
    QFile marker(dir_->filePath(QStringLiteral("portable.ini")));
    QVERIFY(marker.open(QIODevice::WriteOnly));
    marker.close();
    paths_ = AppPaths::Resolve(dir_->path());
}

EnvironmentInfo TestAboutDialog::FakeEnvironment()
{
    EnvironmentInfo environment;
    environment.app_version = QStringLiteral("9.8.7");
    environment.qt_version = QStringLiteral("6.12.0");
    environment.os = QStringLiteral("Test OS");
    environment.libraries = {{QStringLiteral("libfoo"), QStringLiteral("1.2.3")}};
    environment.av1_decoder = QStringLiteral("dav1d");
    environment.qt_image_formats = {QStringLiteral("gif"), QStringLiteral("bmp")};
    return environment;
}

void TestAboutDialog::WriteFile(const QString& path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
}

QString TestAboutDialog::Href(const QString& path)
{
    return QStringLiteral("href=\"%1\"")
        .arg(QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded));
}

QStringList TestAboutDialog::Links(const QString& html)
{
    // As the label reads them: Qt's HTML parser decodes the entities in the
    // attribute.
    QTextDocument document;
    document.setHtml(html);
    QStringList links;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextCharFormat format = it.fragment().charFormat();
            if (format.isAnchor() && !links.contains(format.anchorHref())) {
                links << format.anchorHref();
            }
        }
    }
    return links;
}

void TestAboutDialog::hideHome_folderInIt_writtenFromItsVariable()
{
    // R3-U09 (M31.5): the report, copied into a report of a problem, had the
    // folders' full paths, the user's name in them. The home folder written
    // as the system's variable for it; the paths still lead to the folders.
#ifdef Q_OS_WIN
    const QString home = QStringLiteral("C:/Users/Someone");
    QCOMPARE(
        AboutDialog::HideHome(
            QStringLiteral("Data folder: C:\\Users\\Someone\\AppData\\Roaming\\Tsuzuku"), home),
        QStringLiteral("Data folder: %USERPROFILE%\\AppData\\Roaming\\Tsuzuku"));
    QCOMPARE(AboutDialog::HideHome(QStringLiteral("Log folder: c:\\users\\someone\\logs"), home),
             QStringLiteral("Log folder: %USERPROFILE%\\logs"));
    // Not a folder in it: as it is.
    QCOMPARE(AboutDialog::HideHome(QStringLiteral("Data folder: C:\\Users\\Someone2\\x"), home),
             QStringLiteral("Data folder: C:\\Users\\Someone2\\x"));
#else
    const QString home = QStringLiteral("/home/someone");
    QCOMPARE(AboutDialog::HideHome(
                 QStringLiteral("Data folder: /home/someone/.local/share/tsuzuku"), home),
             QStringLiteral("Data folder: ~/.local/share/tsuzuku"));
    QCOMPARE(AboutDialog::HideHome(QStringLiteral("Data folder: /home/someone2/x"), home),
             QStringLiteral("Data folder: /home/someone2/x"));
#endif
}

void TestAboutDialog::license_links_reachedWithTheKeyboard()
{
    // R3-U09 (M31.5): the license's two links only took a click; Tab now
    // goes to them and Enter opens them.
    const AboutDialog dialog(FakeEnvironment(), paths_);
    const auto* license = dialog.findChild<QLabel*>(QStringLiteral("license"));
    QVERIFY(license != nullptr);
    QVERIFY(license->textInteractionFlags().testFlag(Qt::LinksAccessibleByKeyboard));
}

void TestAboutDialog::report_listsVersionsModeAndFolders()
{
    const AboutDialog dialog(FakeEnvironment(), paths_);
    const QString report = dialog.GetReport();
    for (const QString& expected : {
             QStringLiteral("Tsuzuku 9.8.7"),
             QStringLiteral("Qt 6.12.0"),
             QStringLiteral("libfoo 1.2.3"),
             QStringLiteral("dav1d"),
             QStringLiteral("gif, bmp"),
             QStringLiteral("portable"),
             // The home folder written from its variable (R3-U09, M31.5).
             AboutDialog::HideHome(QDir::toNativeSeparators(paths_.GetSettingsFile()),
                                   QDir::homePath()),
             AboutDialog::HideHome(QDir::toNativeSeparators(paths_.GetLogDir()), QDir::homePath()),
         }) {
        QVERIFY2(report.contains(expected), qPrintable(expected + QStringLiteral("\n") + report));
    }
}

void TestAboutDialog::report_missingFilenameEncodings_listsThem()
{
    // Names in archives in them cannot be read (M24); none: not a word.
    EnvironmentInfo environment = FakeEnvironment();
    QVERIFY(!AboutDialog(environment, paths_)
                 .GetReport()
                 .contains(QStringLiteral("File name encodings")));
    environment.missing_filename_encodings = {QStringLiteral("Shift-JIS"), QStringLiteral("Big5")};
    const QString report = AboutDialog(environment, paths_).GetReport();
    QVERIFY2(report.contains(QStringLiteral("File name encodings not available: Shift-JIS, Big5")),
             qPrintable(report));
}

void TestAboutDialog::title_showsVersion()
{
    const AboutDialog dialog(FakeEnvironment(), paths_);
    QCOMPARE(dialog.findChild<QLabel*>(QStringLiteral("title"))->text(),
             QStringLiteral("Tsuzuku 9.8.7"));
}

void TestAboutDialog::copy_putsReportOnClipboard()
{
    AboutDialog dialog(FakeEnvironment(), paths_);
    QGuiApplication::clipboard()->clear();
    dialog.findChild<QPushButton*>(QStringLiteral("copyButton"))->click();
    QCOMPARE(QGuiApplication::clipboard()->text(), dialog.GetReport());
}

void TestAboutDialog::license_filesBesideTheProgram_areLinked()
{
    // The Windows packages (docs/milestones/M20-packaging-release.md): the
    // license and the third-party notices beside the executable.
    const QString license = dir_->filePath(QStringLiteral("LICENSE.txt"));
    const QString notices = dir_->filePath(QStringLiteral("THIRD-PARTY-NOTICES.txt"));
    WriteFile(license);
    WriteFile(notices);
    const AboutDialog dialog(FakeEnvironment(), paths_, dir_->path());
    const auto* label = dialog.findChild<QLabel*>(QStringLiteral("license"));
    QVERIFY(label != nullptr);
    QVERIFY(label->text().contains(QStringLiteral("GNU GPL, version 3 or later")));
    QVERIFY2(label->text().contains(Href(license)), qPrintable(label->text()));
    QVERIFY2(label->text().contains(Href(notices)), qPrintable(label->text()));
}

void TestAboutDialog::license_filesInShareDoc_areLinked()
{
    // The Linux package: the executable in usr/bin, the files in
    // usr/share/doc/tsuzuku.
    const QString bin = dir_->filePath(QStringLiteral("usr/bin"));
    QVERIFY(QDir().mkpath(bin));
    const QString notices =
        dir_->filePath(QStringLiteral("usr/share/doc/tsuzuku/THIRD-PARTY-NOTICES.txt"));
    WriteFile(notices);
    const AboutDialog dialog(FakeEnvironment(), paths_, bin);
    const QString text = dialog.findChild<QLabel*>(QStringLiteral("license"))->text();
    QVERIFY2(text.contains(Href(notices)), qPrintable(text));
    QCOMPARE(text.count(QStringLiteral("<a ")), 1);  // no LICENSE.txt there: no link to it
}

void TestAboutDialog::license_noFiles_isTheSentenceOnly()
{
    // A build that was not packaged.
    const AboutDialog dialog(FakeEnvironment(), paths_, dir_->path());
    const QString text = dialog.findChild<QLabel*>(QStringLiteral("license"))->text();
    QVERIFY(text.contains(QStringLiteral("version 3 or later")));
    QVERIFY(!text.contains(QStringLiteral("<a ")));
}

void TestAboutDialog::license_largeFont_leavesTheReportItsRoom()
{
    // At the largest font the license line wraps: it is shown whole, and the
    // report keeps room for several lines.
    WriteFile(dir_->filePath(QStringLiteral("LICENSE.txt")));
    WriteFile(dir_->filePath(QStringLiteral("THIRD-PARTY-NOTICES.txt")));
    ApplyFontSize(32);
    {
        AboutDialog dialog(FakeEnvironment(), paths_, dir_->path());
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        const auto* label = dialog.findChild<QLabel*>(QStringLiteral("license"));
        QVERIFY2(label->height() >= label->heightForWidth(label->width()),
                 qPrintable(QStringLiteral("%1 < %2")
                                .arg(label->height())
                                .arg(label->heightForWidth(label->width()))));
        const auto* report = dialog.findChild<QPlainTextEdit*>(QStringLiteral("report"));
        QVERIFY2(report->viewport()->height() >= 4 * report->fontMetrics().height(),
                 qPrintable(QString::number(report->viewport()->height())));
    }
    ApplyFontSize(0);
}

void TestAboutDialog::license_folderNameLikeAnEntity_linksToTheFile()
{
    // The program unpacked into a folder whose name reads as an HTML entity
    // (M20 code review): the link still opens the file.
    const QString folder = dir_->filePath(QStringLiteral("a&amp;b"));
    const QString license = QDir(folder).filePath(QStringLiteral("LICENSE.txt"));
    WriteFile(license);
    const AboutDialog dialog(FakeEnvironment(), paths_, folder);
    const QStringList links = Links(dialog.findChild<QLabel*>(QStringLiteral("license"))->text());
    QCOMPARE(links.size(), 1);
    QCOMPARE(QFileInfo(QUrl(links.first()).toLocalFile()).canonicalFilePath(),
             QFileInfo(license).canonicalFilePath());
}

void TestAboutDialog::license_linkActivated_opensTheFile()
{
    // With the system's program, in its text editor, through SystemOpen
    // (M20-R4, docs/milestones/M21-post-1.0-fixes.md).
    const QString license = dir_->filePath(QStringLiteral("LICENSE.txt"));
    const QString notices = dir_->filePath(QStringLiteral("THIRD-PARTY-NOTICES.txt"));
    WriteFile(license);
    WriteFile(notices);
    QList<QUrl> opened;
    SystemOpen::SetOpenerForTesting([&opened](const QUrl& url) {
        opened << url;
        return true;
    });
    const auto reset = qScopeGuard([] { SystemOpen::SetOpenerForTesting({}); });
    const AboutDialog dialog(FakeEnvironment(), paths_, dir_->path());
    auto* label = dialog.findChild<QLabel*>(QStringLiteral("license"));

    for (const QString& link : Links(label->text())) {
        emit label->linkActivated(link);
    }

    QCOMPARE(opened, (QList<QUrl>{QUrl::fromLocalFile(license), QUrl::fromLocalFile(notices)}));
}

void TestAboutDialog::license_fileNotOpened_saysWhichAndWhere()
{
    // No program to open it (WSL): which file could not be opened, and
    // where it is.
    const QString notices = dir_->filePath(QStringLiteral("THIRD-PARTY-NOTICES.txt"));
    WriteFile(notices);
    SystemOpen::SetOpenerForTesting([](const QUrl&) { return false; });
    const auto reset = qScopeGuard([] { SystemOpen::SetOpenerForTesting({}); });
    const AboutDialog dialog(FakeEnvironment(), paths_, dir_->path());
    auto* label = dialog.findChild<QLabel*>(QStringLiteral("license"));
    QString text;
    QTimer closer;  // the message waits in a loop of its own
    closer.setInterval(10);
    QObject::connect(&closer, &QTimer::timeout, [&text, &closer] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            closer.stop();
            text = box->text();
            box->accept();
        }
    });
    closer.start();
    QTest::ignoreMessage(
        QtWarningMsg, QRegularExpression(QStringLiteral("Cannot open with the system's program")));

    emit label->linkActivated(Links(label->text()).first());

    QVERIFY2(text.startsWith(QStringLiteral("The third-party notices could not be opened.\n")),
             qPrintable(text));
    QVERIFY2(text.endsWith(QDir::toNativeSeparators(notices)), qPrintable(text));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestAboutDialog)
#include "test_AboutDialog.moc"
