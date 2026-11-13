#include <memory>
#include <thread>
#include <vector>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>

#include "diagnostics/LogCategories.h"
#include "diagnostics/Logger.h"

namespace tsuzuku {

class TestLogger : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void start_createsLogFileAndWritesMessages();
    void start_keepsNewestFiles();
    void start_twiceInOneSecond_usesSeparateFiles();
    void start_unwritableFolder_fails();
    void level_info_skipsDebugMessages();
    void level_debug_writesDebugMessages();
    void level_warning_skipsInfoMessages();
    void threads_writeWholeLines();

private:
    LoggerOptions Options(LogLevel level = LogLevel::Info) const;
    static QString ReadCurrentFile();

    std::unique_ptr<QTemporaryDir> dir_;
};

// One log line: time, level, category, thread and message.
const QRegularExpression kLinePattern(QStringLiteral(
    R"(^\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d{3} \[(\w+)\] ([\w.]+) \(thread \d+\): (.*)$)"));

void TestLogger::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
}

void TestLogger::cleanup()
{
    Logger::Stop();
}

LoggerOptions TestLogger::Options(LogLevel level) const
{
    LoggerOptions options;
    options.log_dir = dir_->filePath(QStringLiteral("logs"));
    options.level = level;
    options.echo = false;  // keep the test output clean
    return options;
}

QString TestLogger::ReadCurrentFile()
{
    QFile file(Logger::GetCurrentFile());
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(file.readAll());
}

void TestLogger::start_createsLogFileAndWritesMessages()
{
    QString error;
    QVERIFY2(Logger::Start(Options(), &error), qPrintable(error));

    const QFileInfo file(Logger::GetCurrentFile());
    QCOMPARE(file.absolutePath(),
             QFileInfo(dir_->filePath(QStringLiteral("logs"))).absoluteFilePath());
    QVERIFY2(QRegularExpression(QStringLiteral(R"(^tsuzuku-\d{8}-\d{6}(-\d+)?\.log$)"))
                 .match(file.fileName())
                 .hasMatch(),
             qPrintable(file.fileName()));

    qCInfo(lcApp) << "hello 漫畫";
    qCWarning(lcVfs) << "careful";
    const QString text = ReadCurrentFile();

    const QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    QCOMPARE(lines.size(), 2);
    const QRegularExpressionMatch info = kLinePattern.match(lines[0]);
    QVERIFY2(info.hasMatch(), qPrintable(lines[0]));
    QCOMPARE(info.captured(1), QStringLiteral("info"));
    QCOMPARE(info.captured(2), QStringLiteral("tsuzuku.app"));
    QCOMPARE(info.captured(3), QStringLiteral("hello 漫畫"));
    const QRegularExpressionMatch warning = kLinePattern.match(lines[1]);
    QVERIFY2(warning.hasMatch(), qPrintable(lines[1]));
    QCOMPARE(warning.captured(1), QStringLiteral("warning"));
    QCOMPARE(warning.captured(2), QStringLiteral("tsuzuku.vfs"));
}

void TestLogger::start_keepsNewestFiles()
{
    const QString log_dir = dir_->filePath(QStringLiteral("logs"));
    QVERIFY(QDir().mkpath(log_dir));
    for (int i = 0; i < 12; ++i) {
        QFile old(log_dir +
                  QStringLiteral("/tsuzuku-20260101-0000%1.log").arg(i, 2, 10, QLatin1Char('0')));
        QVERIFY(old.open(QIODevice::WriteOnly));
    }
    QFile unrelated(log_dir + QStringLiteral("/notes.txt"));
    QVERIFY(unrelated.open(QIODevice::WriteOnly));
    unrelated.close();

    LoggerOptions options = Options();
    options.max_files = 5;
    QVERIFY(Logger::Start(options));

    const QStringList logs =
        QDir(log_dir).entryList({QStringLiteral("tsuzuku-*.log")}, QDir::Files, QDir::Name);
    const QStringList expected{
        QStringLiteral("tsuzuku-20260101-000008.log"),
        QStringLiteral("tsuzuku-20260101-000009.log"),
        QStringLiteral("tsuzuku-20260101-000010.log"),
        QStringLiteral("tsuzuku-20260101-000011.log"),
        QFileInfo(Logger::GetCurrentFile()).fileName(),
    };
    QCOMPARE(logs, expected);
    QVERIFY(QFile::exists(log_dir + QStringLiteral("/notes.txt")));
}

void TestLogger::start_twiceInOneSecond_usesSeparateFiles()
{
    QVERIFY(Logger::Start(Options()));
    const QString first = Logger::GetCurrentFile();
    Logger::Stop();
    QVERIFY(Logger::Start(Options()));
    const QString second = Logger::GetCurrentFile();
    QVERIFY(first != second);
    QVERIFY(QFile::exists(first));
    QVERIFY(QFile::exists(second));
}

void TestLogger::start_unwritableFolder_fails()
{
    // A file where the log folder should be.
    const QString blocked = dir_->filePath(QStringLiteral("logs"));
    QFile file(blocked);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();

    QString error;
    QVERIFY(!Logger::Start(Options(), &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(Logger::GetCurrentFile().isEmpty());
}

void TestLogger::level_info_skipsDebugMessages()
{
    QVERIFY(Logger::Start(Options(LogLevel::Info)));
    qCDebug(lcApp) << "hidden";
    qCInfo(lcApp) << "shown";
    const QString text = ReadCurrentFile();
    QVERIFY(text.contains(QStringLiteral("shown")));
    QVERIFY(!text.contains(QStringLiteral("hidden")));
}

void TestLogger::level_debug_writesDebugMessages()
{
    QVERIFY(Logger::Start(Options(LogLevel::Debug)));
    qCDebug(lcImage) << "details";
    QVERIFY(ReadCurrentFile().contains(QStringLiteral("[debug] tsuzuku.image")));
}

void TestLogger::level_warning_skipsInfoMessages()
{
    QVERIFY(Logger::Start(Options(LogLevel::Warning)));
    qCInfo(lcApp) << "hidden";
    qCWarning(lcApp) << "shown";
    const QString text = ReadCurrentFile();
    QVERIFY(text.contains(QStringLiteral("shown")));
    QVERIFY(!text.contains(QStringLiteral("hidden")));
}

void TestLogger::threads_writeWholeLines()
{
    QVERIFY(Logger::Start(Options()));
    constexpr int kThreads = 8;
    constexpr int kMessages = 200;
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([t] {
            for (int i = 0; i < kMessages; ++i) {
                qCInfo(lcCache, "thread %d message %d", t, i);
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }

    const QStringList lines = ReadCurrentFile().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    QCOMPARE(lines.size(), kThreads * kMessages);
    for (const QString& line : lines) {
        QVERIFY2(kLinePattern.match(line).hasMatch(), qPrintable(line));
    }
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestLogger)
#include "test_Logger.moc"
