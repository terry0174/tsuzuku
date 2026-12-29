#include "core/RunningMark.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <sddl.h>

#include <string>
#endif

namespace tsuzuku {

namespace {

#ifdef Q_OS_WIN
// A mutex of the name that every user may look for (SYNCHRONIZE, all that
// the uninstaller's check asks for): an administrator removing an
// installation for all users finds the one another user's program holds.
// Not owned: only that it exists counts. Null when it cannot be made.
HANDLE MakeMutex(const QString& name)
{
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof attributes;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:(A;;0x00100000;;;WD)", SDDL_REVISION_1, &descriptor, nullptr)) {
        attributes.lpSecurityDescriptor = descriptor;
    }
    const std::wstring wide = name.toStdWString();
    const HANDLE mutex = CreateMutexExW(&attributes, wide.c_str(), 0, SYNCHRONIZE);
    if (descriptor != nullptr) {
        LocalFree(descriptor);
    }
    return mutex;
}
#endif

}  // namespace

QString RunningMark::Name()
{
    return QStringLiteral("TsuzukuRunning");
}

RunningMark::RunningMark(const QString& name)
{
#ifdef Q_OS_WIN
    local_ = MakeMutex(name);
    global_ = MakeMutex(QStringLiteral("Global\\") + name);
#else
    Q_UNUSED(name);
#endif
}

RunningMark::~RunningMark()
{
#ifdef Q_OS_WIN
    if (local_ != nullptr) {
        CloseHandle(local_);
    }
    if (global_ != nullptr) {
        CloseHandle(global_);
    }
#endif
}

}  // namespace tsuzuku
