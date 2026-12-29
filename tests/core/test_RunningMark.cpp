#include <QCoreApplication>
#include <QTest>

#include <memory>
#include <string>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "core/RunningMark.h"

namespace tsuzuku {

namespace {

// Whether a mutex of the name is there, as the uninstaller looks for it
// (Inno Setup's CheckForMutexes(): OpenMutex for SYNCHRONIZE).
bool MutexThere(const QString& name)
{
    const std::wstring wide = name.toStdWString();
    const HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, wide.c_str());
    if (mutex == nullptr) {
        return false;
    }
    CloseHandle(mutex);
    return true;
}

// A name of this test's own: not the program's, which a Tsuzuku running on
// this computer holds.
QString TestName()
{
    return QStringLiteral("TsuzukuRunningTest-%1").arg(QCoreApplication::applicationPid());
}

}  // namespace

// The installed program's mark for the uninstaller (docs/milestones/
// M31.5-ui-platform-fixes.md, 現況 2.8): Windows.
class TestRunningMark : public QObject {
    Q_OBJECT

private slots:
    void mark_whileHeld_foundInThisSessionAndEvery();
    void mark_secondOne_sameMarkKeptWhileEitherHolds();
};

void TestRunningMark::mark_whileHeld_foundInThisSessionAndEvery()
{
    const QString name = TestName();
    QVERIFY(!MutexThere(name));
    {
        RunningMark mark(name);
        QVERIFY(mark.IsHeld());
        QVERIFY(MutexThere(name));
        QVERIFY(MutexThere(QStringLiteral("Global\\") + name));
    }
    QVERIFY(!MutexThere(name));
    QVERIFY(!MutexThere(QStringLiteral("Global\\") + name));
}

void TestRunningMark::mark_secondOne_sameMarkKeptWhileEitherHolds()
{
    // Another user's program of an installation for all users makes the
    // same global mark: it opens the one there, which stays while either
    // runs.
    const QString name = TestName();
    auto first = std::make_unique<RunningMark>(name);
    {
        RunningMark second(name);
        QVERIFY(second.IsHeld());
    }
    QVERIFY(MutexThere(QStringLiteral("Global\\") + name));
    first.reset();
    QVERIFY(!MutexThere(QStringLiteral("Global\\") + name));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestRunningMark)
#include "test_RunningMark.moc"
