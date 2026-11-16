#include <QCoreApplication>
#include <QSignalSpy>
#include <QTest>
#include <QThread>

#include <memory>
#include <vector>

#include "diagnostics/ErrorCenter.h"
#include "diagnostics/LoadError.h"

namespace tsuzuku {

namespace {

LoadError MakeError(const QString& name)
{
    LoadError error;
    error.path = VfsPath{QStringLiteral("D:/漫畫/作品A/") + name, QString()};
    error.stage = LoadError::Stage::Decode;
    error.reason = LoadError::Reason::Corrupt;
    error.detected_format = QStringLiteral("JPEG");
    error.decoder = QStringLiteral("libjpeg-turbo 3.2.1");
    error.message = QStringLiteral("Premature end of JPEG file");
    error.time = QDateTime::currentDateTime();
    return error;
}

}  // namespace

class TestErrorCenter : public QObject {
    Q_OBJECT

private slots:
    void report_oneError_isListedAndSignalled();
    void report_fromBackgroundThreads_keepsEveryError();
    void clear_beforeSignalsArrive_dropsThem();
    void toLogString_decodeError_hasPathStageReasonAndMessage();
    void toLogString_readError_hasTheVfsReason();
};

void TestErrorCenter::report_oneError_isListedAndSignalled()
{
    ErrorCenter center;
    QSignalSpy reported(&center, &ErrorCenter::ErrorReported);

    center.Report(MakeError(QStringLiteral("001.jpg")));

    QCOMPARE(center.GetErrors().size(), 1);
    QCOMPARE(center.GetErrors().first().path.host, QStringLiteral("D:/漫畫/作品A/001.jpg"));
    // Delivered through the event loop of the center's thread.
    QVERIFY(reported.wait());
    QCOMPARE(reported.count(), 1);
    QCOMPARE(reported.first().first().value<LoadError>().message,
             QStringLiteral("Premature end of JPEG file"));
}

void TestErrorCenter::report_fromBackgroundThreads_keepsEveryError()
{
    ErrorCenter center;
    QSignalSpy reported(&center, &ErrorCenter::ErrorReported);
    constexpr int kThreads = 4;
    constexpr int kPerThread = 25;

    std::vector<std::unique_ptr<QThread>> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back(QThread::create([&center, t] {
            for (int i = 0; i < kPerThread; ++i) {
                center.Report(MakeError(QStringLiteral("%1-%2.jpg").arg(t).arg(i)));
            }
        }));
        threads.back()->start();
    }
    for (const auto& thread : threads) {
        QVERIFY(thread->wait());
    }

    QCOMPARE(center.GetErrors().size(), kThreads * kPerThread);
    QTRY_COMPARE(reported.count(), kThreads * kPerThread);
}

void TestErrorCenter::clear_beforeSignalsArrive_dropsThem()
{
    // Errors of the previous location must not reach the views after the
    // location changed.
    ErrorCenter center;
    QSignalSpy reported(&center, &ErrorCenter::ErrorReported);
    center.Report(MakeError(QStringLiteral("001.jpg")));
    center.Report(MakeError(QStringLiteral("002.jpg")));

    center.Clear();
    QCoreApplication::processEvents();

    QVERIFY(center.GetErrors().isEmpty());
    QCOMPARE(reported.count(), 0);

    // Errors reported after the clear arrive as usual.
    center.Report(MakeError(QStringLiteral("003.jpg")));
    QVERIFY(reported.wait());
    QCOMPARE(reported.count(), 1);
}

void TestErrorCenter::toLogString_decodeError_hasPathStageReasonAndMessage()
{
    const QString line = MakeError(QStringLiteral("001.jpg")).ToLogString();
    for (const char* part : {"decode", "corrupt", "001.jpg", "JPEG", "libjpeg-turbo 3.2.1",
                             "Premature end of JPEG file"}) {
        QVERIFY2(line.contains(QLatin1String(part), Qt::CaseInsensitive), qPrintable(line));
    }
}

void TestErrorCenter::toLogString_readError_hasTheVfsReason()
{
    LoadError error;
    error.path = VfsPath{QStringLiteral("D:/漫畫/私人/001.jpg"), QString()};
    error.stage = LoadError::Stage::Read;
    error.reason = LoadError::Reason::ReadFailed;
    error.read_error =
        VfsError{VfsError::Kind::AccessDenied, error.path, QStringLiteral("Access is denied.")};
    const QString line = error.ToLogString();
    for (const char* part : {"read", "access denied", "Access is denied."}) {
        QVERIFY2(line.contains(QLatin1String(part), Qt::CaseInsensitive), qPrintable(line));
    }
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestErrorCenter)
#include "test_ErrorCenter.moc"
