#include <memory>

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>

#include "core/AppPaths.h"
#include "diagnostics/EnvironmentInfo.h"
#include "ui/AboutDialog.h"

namespace tsuzuku {

class TestAboutDialog : public QObject {
    Q_OBJECT

private slots:
    void init();
    void report_listsVersionsModeAndFolders();
    void title_showsVersion();
    void copy_putsReportOnClipboard();

private:
    static EnvironmentInfo FakeEnvironment();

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
             QDir::toNativeSeparators(paths_.GetSettingsFile()),
             QDir::toNativeSeparators(paths_.GetLogDir()),
         }) {
        QVERIFY2(report.contains(expected), qPrintable(expected + QStringLiteral("\n") + report));
    }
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

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestAboutDialog)
#include "test_AboutDialog.moc"
