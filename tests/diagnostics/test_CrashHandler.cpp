#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

#include <cstring>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// After windows.h, which it needs.
#include <dbghelp.h>
#endif

#include "diagnostics/CrashHandler.h"

namespace tsuzuku {

namespace {

// The child process of the tests: crashes as asked, with the handler
// installed, its dumps and log in dir.
int CrashChild(const QString& kind, const QString& dir)
{
#ifdef Q_OS_WIN
    // Should the handler fail, no window of Windows' error reporting.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
    const std::optional<CrashHandler::CrashKind> crash = CrashHandler::ParseKind(kind);
    if (!crash) {
        return 2;
    }
    QFile log(dir + QStringLiteral("/test.log"));
    if (!log.open(QIODevice::WriteOnly)) {
        return 3;
    }
    log.write("the first line\n");
    log.flush();  // kept open, as the logger keeps its file
    if (!CrashHandler::Install(dir, log.fileName())) {
        return 4;
    }
    CrashHandler::Crash(*crash);
}

}  // namespace

class TestCrashHandler : public QObject {
    Q_OBJECT

private slots:
    void parseKind_names_giveTheKinds();
    void takeLastCrash_noMarker_isEmpty();
#ifdef Q_OS_WIN
    void crash_eachKind_leavesADumpAndALastLogLine_data();
    void crash_eachKind_leavesADumpAndALastLogLine();
    void install_moreDumpsThanKept_deletesTheOldest();
    void install_again_isFineAndUninstallUndoesIt();
#else
    void install_notOnWindows_saysWhy();
#endif
};

void TestCrashHandler::parseKind_names_giveTheKinds()
{
    using Kind = CrashHandler::CrashKind;
    QCOMPARE(CrashHandler::ParseKind(QStringLiteral("access")), Kind::AccessViolation);
    QCOMPARE(CrashHandler::ParseKind(QStringLiteral("stack")), Kind::StackOverflow);
    QCOMPARE(CrashHandler::ParseKind(QStringLiteral("abort")), Kind::Abort);
    QCOMPARE(CrashHandler::ParseKind(QStringLiteral("exception")), Kind::Exception);
    QCOMPARE(CrashHandler::ParseKind(QStringLiteral("other")), std::nullopt);
}

void TestCrashHandler::takeLastCrash_noMarker_isEmpty()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(CrashHandler::TakeLastCrash(dir.path()).isEmpty());
}

#ifdef Q_OS_WIN

void TestCrashHandler::crash_eachKind_leavesADumpAndALastLogLine_data()
{
    QTest::addColumn<QString>("kind");
    QTest::addColumn<quint32>("code");
    QTest::addColumn<QString>("reason");

    QTest::newRow("access violation")
        << QStringLiteral("access") << quint32(0xC0000005) << QStringLiteral("access violation");
    QTest::newRow("stack overflow")
        << QStringLiteral("stack") << quint32(0xC00000FD) << QStringLiteral("stack overflow");
    QTest::newRow("abort") << QStringLiteral("abort") << quint32(0xE0000001)
                           << QStringLiteral("abort()");
    QTest::newRow("C++ exception") << QStringLiteral("exception") << quint32(0xE06D7363)
                                   << QStringLiteral("C++ exception nothing caught");
}

void TestCrashHandler::crash_eachKind_leavesADumpAndALastLogLine()
{
    // docs/milestones/M10-progress-diagnostics.md, 當機傾印.
    QFETCH(QString, kind);
    QFETCH(quint32, code);
    QFETCH(QString, reason);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QProcess child;
    child.start(QCoreApplication::applicationFilePath(),
                {QStringLiteral("--crash-child"), kind, dir.path()});
    QVERIFY(child.waitForFinished(60'000));

    // The program ended with the crash's code: no window waited.
    QCOMPARE(quint32(child.exitCode()), code);
    const QStringList dumps =
        QDir(dir.path()).entryList({QStringLiteral("tsuzuku-*.dmp")}, QDir::Files);
    QCOMPARE(dumps.size(), 1);
    QFile dump(dir.filePath(dumps.first()));
    QVERIFY(dump.open(QIODevice::ReadOnly));
    QByteArray data = dump.readAll();
    QVERIFY(data.startsWith("MDMP"));
    // The exception, on the thread that crashed.
    PMINIDUMP_DIRECTORY directory = nullptr;
    void* stream = nullptr;
    ULONG size = 0;
    QVERIFY(MiniDumpReadDumpStream(data.data(), ExceptionStream, &directory, &stream, &size));
    QVERIFY(size >= sizeof(MINIDUMP_EXCEPTION_STREAM));
    const auto* exception = static_cast<const MINIDUMP_EXCEPTION_STREAM*>(stream);
    QCOMPARE(quint32(exception->ExceptionRecord.ExceptionCode), code);
    QVERIFY(exception->ThreadId != 0);

    // The log: what it had, then why it crashed and where the dump is.
    QFile log(dir.filePath(QStringLiteral("test.log")));
    QVERIFY(log.open(QIODevice::ReadOnly));
    const QStringList lines = QString::fromUtf8(log.readAll()).trimmed().split(u'\n');
    QCOMPARE(lines.size(), 2);
    QCOMPARE(lines[0], QStringLiteral("the first line"));
    QVERIFY2(lines[1].contains(QStringLiteral("[critical] tsuzuku.app")), qPrintable(lines[1]));
    QVERIFY2(lines[1].contains(QStringLiteral("Crashed: ")), qPrintable(lines[1]));
    QVERIFY2(lines[1].contains(reason), qPrintable(lines[1]));
    QVERIFY2(lines[1].contains(QStringLiteral("0x%1").arg(code, 8, 16, QLatin1Char('0')),
                               Qt::CaseInsensitive),
             qPrintable(lines[1]));
    QVERIFY2(lines[1].endsWith(QStringLiteral("minidump written to ") + dumps.first()),
             qPrintable(lines[1]));

    // The next start is told, once.
    QCOMPARE(CrashHandler::TakeLastCrash(dir.path()), dumps.first());
    QVERIFY(CrashHandler::TakeLastCrash(dir.path()).isEmpty());
}

void TestCrashHandler::install_moreDumpsThanKept_deletesTheOldest()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    for (int day = 1; day <= 7; ++day) {
        QFile dump(dir.filePath(
            QStringLiteral("tsuzuku-202611%1-120000.dmp").arg(day, 2, 10, QLatin1Char('0'))));
        QVERIFY(dump.open(QIODevice::WriteOnly));
    }

    QString error;
    QVERIFY2(CrashHandler::Install(dir.path(), QString(), 5, &error), qPrintable(error));
    CrashHandler::Uninstall();

    QCOMPARE(QDir(dir.path()).entryList({QStringLiteral("tsuzuku-*.dmp")}, QDir::Files),
             (QStringList{QStringLiteral("tsuzuku-20261103-120000.dmp"),
                          QStringLiteral("tsuzuku-20261104-120000.dmp"),
                          QStringLiteral("tsuzuku-20261105-120000.dmp"),
                          QStringLiteral("tsuzuku-20261106-120000.dmp"),
                          QStringLiteral("tsuzuku-20261107-120000.dmp")}));
}

void TestCrashHandler::install_again_isFineAndUninstallUndoesIt()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const LPTOP_LEVEL_EXCEPTION_FILTER before = SetUnhandledExceptionFilter(nullptr);
    SetUnhandledExceptionFilter(before);

    QVERIFY(CrashHandler::Install(dir.path(), QString()));
    QVERIFY(CrashHandler::IsInstalled());
    QVERIFY(CrashHandler::Install(dir.path(), QString()));
    CrashHandler::Uninstall();

    QVERIFY(!CrashHandler::IsInstalled());
    QCOMPARE(SetUnhandledExceptionFilter(before), before);
}

#else

void TestCrashHandler::install_notOnWindows_saysWhy()
{
    // The system's crash reports (docs/project_plan.md, 當機處理).
    QTemporaryDir dir;
    QString error;
    QVERIFY(!CrashHandler::Install(dir.path(), QString(), CrashHandler::kDumpsKept, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!CrashHandler::IsInstalled());
}

#endif

}  // namespace tsuzuku

int main(int argc, char* argv[])
{
    if (argc == 4 && std::strcmp(argv[1], "--crash-child") == 0) {
        return tsuzuku::CrashChild(QString::fromLocal8Bit(argv[2]),
                                   QString::fromLocal8Bit(argv[3]));
    }
    QCoreApplication app(argc, argv);
    tsuzuku::TestCrashHandler test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "test_CrashHandler.moc"
