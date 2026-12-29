#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <functional>
#include <future>
#include <memory>

#ifndef Q_OS_WIN
#include <QLockFile>
#endif

#include "core/SingleInstance.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace tsuzuku {

namespace {

using ForwardResult = SingleInstance::ForwardResult;
using Role = SingleInstance::Role;

// A name no running Tsuzuku uses.
QString TestName()
{
    return QStringLiteral("tsuzuku-test-") + QUuid::createUuid().toString(QUuid::Id128);
}

QStringList Absolute(const QStringList& paths)
{
    QStringList absolute;
    for (const QString& path : paths) {
        absolute << QFileInfo(path).absoluteFilePath();
    }
    return absolute;
}

// Forward() waits for the answer, which the instance listening in this
// (the main) thread gives from the event loop: it runs on another thread.
std::future<ForwardResult> ForwardLater(const QString& name, const QStringList& paths,
                                        int timeout_ms = SingleInstance::kAnswerTimeoutMs)
{
    return std::async(std::launch::async, [name, paths, timeout_ms] {
        SingleInstance client(name);
        return client.Forward(paths, timeout_ms);
    });
}

// Puts XDG_ACTIVATION_TOKEN back as it was.
auto RestoredToken()
{
    const bool was_set = qEnvironmentVariableIsSet("XDG_ACTIVATION_TOKEN");
    const QByteArray value = qgetenv("XDG_ACTIVATION_TOKEN");
    return qScopeGuard([was_set, value] {
        if (was_set) {
            qputenv("XDG_ACTIVATION_TOKEN", value);
        } else {
            qunsetenv("XDG_ACTIVATION_TOKEN");
        }
    });
}

// Processes events until the future is ready.
template <typename T>
bool WaitFor(std::future<T>& result)
{
    return QTest::qWaitFor(
        [&result] { return result.wait_for(std::chrono::seconds(0)) == std::future_status::ready; },
        10000);
}

// Does what the test says between the attempts of Start(), instead of waiting.
class TestInstance : public SingleInstance {
public:
    using SingleInstance::SingleInstance;

    std::function<void()> on_retry;
    int retries = 0;
    // The time Start() goes by, in ms, which each retry moves on by
    // kRetryDelayMs, as the wait would; -1: the real time.
    qint64 clock_ms = -1;

protected:
    void WaitBeforeRetry() override
    {
        ++retries;
        if (clock_ms >= 0) {
            clock_ms += kRetryDelayMs;
        }
        if (on_retry) {
            on_retry();
        }
    }

    qint64 NowMs() const override { return clock_ms >= 0 ? clock_ms : SingleInstance::NowMs(); }
};

// Holds the name as another program does while it starts or closes,
// without a server: the mutex on Windows, the lock file elsewhere.
class HeldName {
public:
    explicit HeldName(const QString& name)
#ifndef Q_OS_WIN
        : lock_(SingleInstance::LockFilePathFor(name))
#endif
    {
#ifdef Q_OS_WIN
        // The mutex of the server's name, this session's (M31.5's code review).
        const QString mutex_name = QStringLiteral("Local\\") + SingleInstance::ServerNameFor(name);
        mutex_ = CreateMutexW(nullptr, FALSE, reinterpret_cast<const wchar_t*>(mutex_name.utf16()));
#else
        lock_.setStaleLockTime(0);
        lock_.tryLock(0);
#endif
    }
    ~HeldName() { Release(); }
    HeldName(const HeldName&) = delete;
    HeldName& operator=(const HeldName&) = delete;

    bool IsHeld() const
    {
#ifdef Q_OS_WIN
        return mutex_ != nullptr;
#else
        return lock_.isLocked();
#endif
    }
    void Release()
    {
#ifdef Q_OS_WIN
        if (mutex_ != nullptr) {
            CloseHandle(mutex_);
            mutex_ = nullptr;
        }
#else
        lock_.unlock();
#endif
    }

private:
#ifdef Q_OS_WIN
    HANDLE mutex_ = nullptr;
#else
    QLockFile lock_;
#endif
};

}  // namespace

class TestSingleInstance : public QObject {
    Q_OBJECT

private slots:
    void forward_toTheRunningOne_handsOverAbsolutePathsAndIsAnswered();
    void forward_withoutPaths_asksToComeToTheFront();
    void forward_activationTokenOfThisStart_handedOverWithThePaths();
    void forward_noActivationToken_noneHandedOver();
    void forward_noneRunning_isNotListening();
    void forward_noAnswer_isNoAnswerAfterTheTimeout();
    void forward_closedWithoutAnswer_isNotListening();
    void start_noneRunning_isPrimaryAndTakesLaterStarts();
    void start_oneRunning_forwardsThePaths();
    void start_noAnswer_isBusyAndThePathsAreNotOpenedLater();
    void start_nameHeldForAMoment_triesAgainAndIsPrimary();
    void start_closingProgram_triesAgainAndIsPrimary();
    void start_nameHeldThroughout_isBusyAfterTheAttempts();
    void start_nameHeldThroughout_isBusyOnceTheTimeIsUp();
    void start_nameUnavailable_isAloneAtOnce();
    void busyText_saysWhatToDo();
    void listen_whileAnotherListens_fails();
    void nameFor_dataFolders_sameFolderSameName();
    void nameFor_portableFolderByAnotherPath_sameName();
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
    void listen_nameInTheRuntimeFolder_notTheTemporaryOne();
#endif
#ifdef Q_OS_WIN
    void serverNameFor_windows_thisSessionsOwn();
#endif
};

void TestSingleInstance::forward_toTheRunningOne_handsOverAbsolutePathsAndIsAnswered()
{
    const QString name = TestName();
    SingleInstance server(name);
    QVERIFY(server.Listen());
    QSignalSpy requested(&server, &SingleInstance::OpenRequested);
    const QStringList paths{QStringLiteral("relative/001.jpg"), QStringLiteral("D:/漫畫/作品A")};
    std::future<ForwardResult> forwarded = ForwardLater(name, paths);
    QVERIFY(WaitFor(forwarded));
    QCOMPARE(forwarded.get(), ForwardResult::Answered);
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested[0][0].toStringList(), Absolute(paths));
}

void TestSingleInstance::forward_withoutPaths_asksToComeToTheFront()
{
    const QString name = TestName();
    SingleInstance server(name);
    QVERIFY(server.Listen());
    QSignalSpy requested(&server, &SingleInstance::OpenRequested);
    std::future<ForwardResult> forwarded = ForwardLater(name, {});
    QVERIFY(WaitFor(forwarded));
    QCOMPARE(forwarded.get(), ForwardResult::Answered);
    QCOMPARE(requested.count(), 1);
    QVERIFY(requested[0][0].toStringList().isEmpty());
}

void TestSingleInstance::forward_activationTokenOfThisStart_handedOverWithThePaths()
{
    // M19 (P2): on Wayland the desktop gives the start it launches a token
    // to bring a window to the front with (XDG_ACTIVATION_TOKEN); the
    // running program, in the background, needs it to come to the front.
    const auto restore = RestoredToken();
    qputenv("XDG_ACTIVATION_TOKEN", "token-1234");
    const QString name = TestName();
    SingleInstance server(name);
    QVERIFY(server.Listen());
    QSignalSpy requested(&server, &SingleInstance::OpenRequested);
    std::future<ForwardResult> forwarded = ForwardLater(name, {QStringLiteral("a.jpg")});
    QVERIFY(WaitFor(forwarded));
    QCOMPARE(forwarded.get(), ForwardResult::Answered);
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested[0].size(), 2);
    QCOMPARE(requested[0][0].toStringList(), Absolute({QStringLiteral("a.jpg")}));
    QCOMPARE(requested[0][1].toString(), QStringLiteral("token-1234"));
}

void TestSingleInstance::forward_noActivationToken_noneHandedOver()
{
    // Launched from a terminal, as a rule: none.
    const auto restore = RestoredToken();
    qunsetenv("XDG_ACTIVATION_TOKEN");
    const QString name = TestName();
    SingleInstance server(name);
    QVERIFY(server.Listen());
    QSignalSpy requested(&server, &SingleInstance::OpenRequested);
    std::future<ForwardResult> forwarded = ForwardLater(name, {});
    QVERIFY(WaitFor(forwarded));
    QCOMPARE(forwarded.get(), ForwardResult::Answered);
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested[0].size(), 2);
    QVERIFY(requested[0][1].toString().isEmpty());
}

void TestSingleInstance::forward_noneRunning_isNotListening()
{
    SingleInstance client(TestName());
    QCOMPARE(client.Forward({QStringLiteral("D:/a.jpg")}), ForwardResult::NotListening);
}

void TestSingleInstance::forward_noAnswer_isNoAnswerAfterTheTimeout()
{
    // A program that takes the connection but never answers (stuck).
    const QString name = TestName();
    QLocalServer silent;
    QVERIFY(silent.listen(SingleInstance::ServerNameFor(name)));
    std::future<ForwardResult> forwarded = ForwardLater(name, {QStringLiteral("D:/a.jpg")}, 200);
    QVERIFY(WaitFor(forwarded));
    QCOMPARE(forwarded.get(), ForwardResult::NoAnswer);
}

void TestSingleInstance::forward_closedWithoutAnswer_isNotListening()
{
    // A program that is closing: it drops the connection without answering.
    const QString name = TestName();
    QLocalServer closing;
    QVERIFY(closing.listen(SingleInstance::ServerNameFor(name)));
    connect(&closing, &QLocalServer::newConnection, &closing, [&closing] {
        while (QLocalSocket* socket = closing.nextPendingConnection()) {
            socket->abort();
            socket->deleteLater();
        }
    });
    std::future<ForwardResult> forwarded = ForwardLater(name, {QStringLiteral("D:/a.jpg")});
    QVERIFY(WaitFor(forwarded));
    QCOMPARE(forwarded.get(), ForwardResult::NotListening);
}

void TestSingleInstance::start_noneRunning_isPrimaryAndTakesLaterStarts()
{
    const QString name = TestName();
    SingleInstance first(name);
    QCOMPARE(first.Start({}), Role::Primary);
    QSignalSpy requested(&first, &SingleInstance::OpenRequested);
    std::future<ForwardResult> forwarded = ForwardLater(name, {QStringLiteral("D:/a.jpg")});
    QVERIFY(WaitFor(forwarded));
    QCOMPARE(forwarded.get(), ForwardResult::Answered);
    QCOMPARE(requested.count(), 1);
}

void TestSingleInstance::start_oneRunning_forwardsThePaths()
{
    const QString name = TestName();
    SingleInstance server(name);
    QVERIFY(server.Listen());
    QSignalSpy requested(&server, &SingleInstance::OpenRequested);
    const QStringList paths{QStringLiteral("D:/漫畫/作品A")};
    std::future<Role> started = std::async(std::launch::async, [name, paths] {
        SingleInstance client(name);
        return client.Start(paths);
    });
    QVERIFY(WaitFor(started));
    QCOMPARE(started.get(), Role::Forwarded);
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested[0][0].toStringList(), Absolute(paths));
}

void TestSingleInstance::start_noAnswer_isBusyAndThePathsAreNotOpenedLater()
{
    // The running program is busy (its event loop does not run here) while
    // a start waits: the start gives up and does not send its paths again;
    // it says so and ends (M24: it opened its own window before). When the
    // running program gets to the request, it leaves it alone: the paths
    // are not opened later.
    const QString name = TestName();
    SingleInstance running(name);
    QVERIFY(running.Listen());
    QSignalSpy requested(&running, &SingleInstance::OpenRequested);
    {
        TestInstance late(name);
        QCOMPARE(late.Start({QStringLiteral("D:/a.jpg")}, 200), Role::Busy);
        QCOMPARE(late.retries, 0);
    }
    // The requests are taken in order: by the answer to a start that
    // waits, the one of the start that gave up has been left alone.
    const QStringList paths{QStringLiteral("D:/b.jpg")};
    std::future<ForwardResult> forwarded = ForwardLater(name, paths);
    QVERIFY(WaitFor(forwarded));
    QCOMPARE(forwarded.get(), ForwardResult::Answered);
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested[0][0].toStringList(), Absolute(paths));
}

void TestSingleInstance::start_nameHeldForAMoment_triesAgainAndIsPrimary()
{
    // Another start of the same moment took the name but does not listen
    // yet, or a closing program still holds it: tried again, this start
    // takes the name once it is free.
    const QString name = TestName();
    HeldName held(name);
    QVERIFY(held.IsHeld());
    TestInstance start(name);
    start.on_retry = [&held] {
        held.Release();
    };
    QCOMPARE(start.Start({QStringLiteral("D:/a.jpg")}), Role::Primary);
    QCOMPARE(start.retries, 1);
}

void TestSingleInstance::start_closingProgram_triesAgainAndIsPrimary()
{
    // A program that is closing drops the connection without answering,
    // then lets the name go: not busy, this start takes the name (as
    // before M24).
    const QString name = TestName();
    auto held = std::make_unique<HeldName>(name);
    QVERIFY(held->IsHeld());
    QLocalServer closing;
    QVERIFY(closing.listen(SingleInstance::ServerNameFor(name)));
    connect(&closing, &QLocalServer::newConnection, &closing, [&closing, &held] {
        while (QLocalSocket* socket = closing.nextPendingConnection()) {
            socket->abort();
            socket->deleteLater();
        }
        closing.close();
        held.reset();
    });
    std::future<Role> started = std::async(std::launch::async, [name] {
        SingleInstance start(name);
        return start.Start({QStringLiteral("D:/a.jpg")});
    });
    QVERIFY(WaitFor(started));
    QCOMPARE(started.get(), Role::Primary);
}

void TestSingleInstance::start_nameHeldThroughout_isBusyAfterTheAttempts()
{
    const QString name = TestName();
    HeldName held(name);
    QVERIFY(held.IsHeld());
    TestInstance start(name);
    QCOMPARE(start.Start({QStringLiteral("D:/a.jpg")}), Role::Busy);
    QCOMPARE(start.retries, SingleInstance::kStartAttempts - 1);
}

void TestSingleInstance::start_nameHeldThroughout_isBusyOnceTheTimeIsUp()
{
    // Held without listening for longer than a start waits in all (M24:
    // about 10 s, the attempts included): busy then, whatever attempts are
    // left. Tried at 0, 200 and 400 ms, by the test's clock.
    const QString name = TestName();
    HeldName held(name);
    QVERIFY(held.IsHeld());
    TestInstance start(name);
    start.clock_ms = 0;
    QCOMPARE(start.Start({QStringLiteral("D:/a.jpg")}, 500), Role::Busy);
    QCOMPARE(start.retries, 3);
}

void TestSingleInstance::start_nameUnavailable_isAloneAtOnce()
{
    // The name cannot be taken, and no program holds it (a lock file another
    // account left, the system refusing the name): no Tsuzuku to wait for,
    // so this start opens its own window as before M24, at once (code
    // review: it said that Tsuzuku did not respond, at every start).
    const QString name = TestName();
#ifdef Q_OS_WIN
    // An object of another kind with the name: Windows refuses the mutex.
    const QString object_name = QStringLiteral("Local\\") + SingleInstance::ServerNameFor(name);
    const HANDLE other =
        CreateEventW(nullptr, FALSE, FALSE, reinterpret_cast<const wchar_t*>(object_name.utf16()));
    QVERIFY(other != nullptr);
    const auto close = qScopeGuard([other] { CloseHandle(other); });
#else
    // The lock file of a program that has ended, which cannot be removed (as
    // another account's): here the test holds its removal up.
    const QString lock_path = SingleInstance::LockFilePathFor(name);
    {
        QFile stale(lock_path);
        QVERIFY(stale.open(QIODevice::WriteOnly));
        stale.write("2147483646\ntsuzuku\n\n");  // a process number none has
    }
    QLockFile removing(lock_path + QStringLiteral(".rmlock"));
    QVERIFY(removing.tryLock(0));
    const auto remove = qScopeGuard([&removing, lock_path] {
        removing.unlock();
        QFile::remove(lock_path);
    });
#endif
    TestInstance start(name);
    QCOMPARE(start.Start({QStringLiteral("D:/a.jpg")}), Role::Alone);
    QCOMPARE(start.retries, 0);
}

void TestSingleInstance::busyText_saysWhatToDo()
{
    QVERIFY(SingleInstance::BusyText().contains(QStringLiteral("not responding")));
#ifdef Q_OS_WIN
    QVERIFY(SingleInstance::BusyAdvice().contains(QStringLiteral("Task Manager")));
#else
    QVERIFY(!SingleInstance::BusyAdvice().isEmpty());
#endif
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

void TestSingleInstance::nameFor_portableFolderByAnotherPath_sameName()
{
    // A portable copy started by another path to its folder (a link, a
    // drive of subst, a share): one program, by the folder's identity
    // (M31.5, 現況 2.21: two wrote the same data).
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString data = dir.filePath(QStringLiteral("Tsuzuku/data"));
    QVERIFY(QDir().mkpath(data));
    const QString link = dir.filePath(QStringLiteral("link"));
#ifdef Q_OS_WIN
    QCOMPARE(QProcess::execute(QStringLiteral("cmd.exe"),
                               {QStringLiteral("/c"), QStringLiteral("mklink"),
                                QStringLiteral("/J"), QDir::toNativeSeparators(link),
                                QDir::toNativeSeparators(dir.filePath(QStringLiteral("Tsuzuku")))}),
             0);
    const auto remove = qScopeGuard([&link] { QDir().rmdir(link); });
#else
    QVERIFY(QFile::link(dir.filePath(QStringLiteral("Tsuzuku")), link));
#endif
    const QString name = SingleInstance::NameFor(data, true);
    QCOMPARE(SingleInstance::NameFor(link + QStringLiteral("/data"), true), name);
    QVERIFY(name.startsWith(QLatin1String("tsuzuku-")));
    // Another folder, another name.
    const QString other = dir.filePath(QStringLiteral("other"));
    QVERIFY(QDir().mkpath(other));
    QVERIFY(SingleInstance::NameFor(other, true) != name);
}

#ifdef Q_OS_WIN
void TestSingleInstance::serverNameFor_windows_thisSessionsOwn()
{
    // Windows' pipes are for every session; the user signed in twice (two
    // remote desktops) had a start connect to the other session's program,
    // which it does not hand the paths to, and then say the program does
    // not answer (M31.5's code review). Each session has a name of its own.
    DWORD session = 0;
    QVERIFY(ProcessIdToSessionId(GetCurrentProcessId(), &session));
    QCOMPARE(SingleInstance::ServerNameFor(QStringLiteral("tsuzuku-test")),
             QStringLiteral("tsuzuku-test-%1").arg(session));
}
#endif

#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
void TestSingleInstance::listen_nameInTheRuntimeFolder_notTheTemporaryOne()
{
    // Linux: the lock file and the socket in the user's own runtime folder
    // (XDG_RUNTIME_DIR), not in the temporary one, which starts with another
    // TMPDIR do not share and other accounts can write in (M31.5, 現況 2.18).
    QTemporaryDir runtime;
    QTemporaryDir temp;
    QVERIFY(runtime.isValid() && temp.isValid());
    const QByteArray runtime_before = qgetenv("XDG_RUNTIME_DIR");
    const QByteArray temp_before = qgetenv("TMPDIR");
    const auto restore = qScopeGuard([&runtime_before, &temp_before] {
        qputenv("XDG_RUNTIME_DIR", runtime_before);
        qputenv("TMPDIR", temp_before);
    });
    qputenv("XDG_RUNTIME_DIR", QFile::encodeName(runtime.path()));
    qputenv("TMPDIR", QFile::encodeName(temp.path()));
    const QString name = TestName();
    SingleInstance instance(name);
    QVERIFY(instance.Listen());
    const QStringList in_runtime =
        QDir(runtime.path()).entryList({name + QStringLiteral("*")}, QDir::Files | QDir::System);
    QVERIFY2(in_runtime.size() == 2, qPrintable(in_runtime.join(u' ')));  // the lock and the socket
    QVERIFY(QDir(temp.path())
                .entryList({name + QStringLiteral("*")}, QDir::Files | QDir::System)
                .isEmpty());
    QCOMPARE(SingleInstance::LockFilePathFor(name),
             QDir(runtime.path()).filePath(name + QStringLiteral(".lock")));
}
#endif

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestSingleInstance)
#include "test_SingleInstance.moc"
