#include <QFileInfo>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSignalSpy>
#include <QTest>
#include <QUuid>

#include <future>

#include "core/SingleInstance.h"

namespace tsuzuku {

namespace {

// A name no running Tsuzuku uses.
QString TestName()
{
    return QStringLiteral("tsuzuku-test-") + QUuid::createUuid().toString(QUuid::Id128);
}

// Forward() waits for the answer, which the instance listening in this
// (the main) thread gives from the event loop: it runs on another thread.
std::future<bool> ForwardLater(const QString& name, const QStringList& paths,
                               int timeout_ms = SingleInstance::kAnswerTimeoutMs)
{
    return std::async(std::launch::async, [name, paths, timeout_ms] {
        SingleInstance client(name);
        return client.Forward(paths, timeout_ms);
    });
}

// Processes events until the future is ready.
bool WaitFor(std::future<bool>& result)
{
    return QTest::qWaitFor(
        [&result] { return result.wait_for(std::chrono::seconds(0)) == std::future_status::ready; },
        10000);
}

}  // namespace

class TestSingleInstance : public QObject {
    Q_OBJECT

private slots:
    void forward_toTheRunningOne_handsOverAbsolutePathsAndIsAnswered();
    void forward_withoutPaths_asksToComeToTheFront();
    void forward_noneRunning_returnsFalse();
    void forward_noAnswer_returnsFalseAfterTheTimeout();
    void listen_whileAnotherListens_fails();
    void nameFor_dataFolders_sameFolderSameName();
};

void TestSingleInstance::forward_toTheRunningOne_handsOverAbsolutePathsAndIsAnswered()
{
    const QString name = TestName();
    SingleInstance server(name);
    QVERIFY(server.Listen());
    QSignalSpy requested(&server, &SingleInstance::OpenRequested);
    const QString absolute = QFileInfo(QStringLiteral("D:/漫畫/作品A")).absoluteFilePath();
    std::future<bool> forwarded =
        ForwardLater(name, {QStringLiteral("relative/001.jpg"), QStringLiteral("D:/漫畫/作品A")});
    QVERIFY(WaitFor(forwarded));
    QVERIFY(forwarded.get());
    QCOMPARE(requested.count(), 1);
    QCOMPARE(
        requested[0][0].toStringList(),
        (QStringList{QFileInfo(QStringLiteral("relative/001.jpg")).absoluteFilePath(), absolute}));
}

void TestSingleInstance::forward_withoutPaths_asksToComeToTheFront()
{
    const QString name = TestName();
    SingleInstance server(name);
    QVERIFY(server.Listen());
    QSignalSpy requested(&server, &SingleInstance::OpenRequested);
    std::future<bool> forwarded = ForwardLater(name, {});
    QVERIFY(WaitFor(forwarded));
    QVERIFY(forwarded.get());
    QCOMPARE(requested.count(), 1);
    QVERIFY(requested[0][0].toStringList().isEmpty());
}

void TestSingleInstance::forward_noneRunning_returnsFalse()
{
    SingleInstance client(TestName());
    QVERIFY(!client.Forward({QStringLiteral("D:/a.jpg")}));
}

void TestSingleInstance::forward_noAnswer_returnsFalseAfterTheTimeout()
{
    // A program that takes the connection but never answers (stuck, or
    // closing): the new start opens its own window instead.
    const QString name = TestName();
    QLocalServer silent;
    QVERIFY(silent.listen(name));
    std::future<bool> forwarded = ForwardLater(name, {QStringLiteral("D:/a.jpg")}, 200);
    QVERIFY(WaitFor(forwarded));
    QVERIFY(!forwarded.get());
}

void TestSingleInstance::listen_whileAnotherListens_fails()
{
    const QString name = TestName();
    SingleInstance first(name);
    SingleInstance second(name);
    QVERIFY(first.Listen());
    QVERIFY(!second.Listen());
}

void TestSingleInstance::nameFor_dataFolders_sameFolderSameName()
{
    const QString name =
        SingleInstance::NameFor(QStringLiteral("C:/Users/a/AppData/Local/Tsuzuku"));
    QCOMPARE(SingleInstance::NameFor(QStringLiteral("C:/Users/a/AppData/Local/Tsuzuku")), name);
    // Portable and installed: different folders, different names.
    QVERIFY(SingleInstance::NameFor(QStringLiteral("E:/Tsuzuku/data")) != name);
    QVERIFY(name.startsWith(QLatin1String("tsuzuku-")));
#ifdef Q_OS_WIN
    // The same folder written otherwise.
    QCOMPARE(SingleInstance::NameFor(QStringLiteral("c:\\users\\A\\AppData\\Local\\Tsuzuku\\")),
             name);
#endif
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestSingleInstance)
#include "test_SingleInstance.moc"
