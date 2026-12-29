#include "core/SingleInstance.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QStandardPaths>
#include <QThread>

#include <algorithm>
#include <utility>

#include "core/FileTransfer.h"
#include "diagnostics/LogCategories.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <signal.h>  // kill()

#include <cerrno>
#endif

namespace tsuzuku {

namespace {

// A request is {"version": 1, "paths": [...]} and a newline, with
// "activation_token" when the start has one; the answer is "ok" and a
// newline, given before the paths are opened.
constexpr int kProtocolVersion = 1;
// The token a desktop gives a program it launches, to bring a window to the
// front with (Wayland's xdg-activation).
constexpr char kActivationToken[] = "XDG_ACTIVATION_TOKEN";
constexpr char kAnswer[] = "ok\n";
// How long the answer may take to get to a start that waits for it.
constexpr int kAnswerWriteMs = 1000;

// What the server listens on for name. Windows: the name and this session,
// as a pipe's name is every session's (the user signed in twice, by remote
// desktops, has a program in each; M31.5's code review); the mutex that
// holds it is the session's. Linux: the socket file in the user's runtime
// folder (XDG_RUNTIME_DIR), only theirs, which every start of theirs finds
// whatever its TMPDIR (M31.5, 現況 2.18); macOS, name in the temporary
// folder Qt picks, the user's own there. A socket's path holds 107 bytes.
QString ServerName(const QString& name)
{
#ifdef Q_OS_WIN
    DWORD session = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &session)) {
        return name;
    }
    return QStringLiteral("%1-%2").arg(name).arg(session);
#else
#ifndef Q_OS_MACOS
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (!runtime.isEmpty()) {
        const QString path = QDir(runtime).filePath(name);
        if (QFile::encodeName(path).size() < 100) {
            return path;
        }
    }
#endif
    return name;
#endif
}

#ifndef Q_OS_WIN
// The lock file that holds the name, next to the socket file (Qt puts the
// socket of a plain name in the temporary folder).
QString LockFilePath(const QString& server_name)
{
    return server_name.contains(u'/')
               ? server_name + QStringLiteral(".lock")
               : QDir::temp().filePath(server_name + QStringLiteral(".lock"));
}

// Whether the lock file that tryLock() did not take is held by a program
// that runs, to be waited for (code review). Not when the file cannot be
// made, nor when its program has ended but the file cannot be removed (as
// another account's, left behind: Qt takes a stale lock over only when it
// can remove it).
bool IsHeldByARunningProgram(const QLockFile& lock)
{
    if (lock.error() != QLockFile::LockFailedError) {
        return false;
    }
    qint64 pid = 0;
    if (!lock.getLockInfo(&pid, nullptr, nullptr)) {
        return true;  // made but not written yet: another start of the moment
    }
    return ::kill(static_cast<pid_t>(pid), 0) == 0 || errno != ESRCH;
}
#endif

// What a request asks: its paths, none when it has none (or is not a
// request), and the token of the start that sent it.
struct Request {
    QStringList paths;
    QString activation_token;
};

Request RequestOf(const QByteArray& line)
{
    const QJsonObject object = QJsonDocument::fromJson(line).object();
    Request request;
    for (const QJsonValue& path : object.value(QStringLiteral("paths")).toArray()) {
        if (path.isString()) {
            request.paths << path.toString();
        }
    }
    request.activation_token = object.value(QStringLiteral("activation_token")).toString();
    return request;
}

}  // namespace

SingleInstance::SingleInstance(QString name, QObject* parent)
    : QObject(parent), name_(ServerName(name))
{
}

SingleInstance::~SingleInstance()
{
    // No longer listening before the name is free: on Unix, closing removes
    // the socket file, which could be the next program's by then.
    delete server_;
    server_ = nullptr;
#ifdef Q_OS_WIN
    if (mutex_ != nullptr) {
        CloseHandle(mutex_);
    }
#endif
    // lock_ (Unix) is released after this.
}

QString SingleInstance::ServerNameFor(const QString& name)
{
    return ServerName(name);
}

QString SingleInstance::LockFilePathFor(const QString& name)
{
#ifdef Q_OS_WIN
    Q_UNUSED(name);
    return {};  // a mutex holds the name
#else
    return LockFilePath(ServerName(name));
#endif
}

QString SingleInstance::NameFor(const QString& config_dir, bool by_identity)
{
    // The folder by its identity, which a link or another drive letter does
    // not change; by its path when it cannot be had.
    QByteArray key = by_identity ? FileTransfer::ItemIdentity(config_dir) : QByteArray();
    if (key.isEmpty()) {
        QString folder = QDir::cleanPath(QDir::fromNativeSeparators(config_dir));
#ifdef Q_OS_WIN
        folder = folder.toLower();  // the same folder, whatever the case
#endif
        key = folder.toUtf8();
    }
    const QByteArray hash = QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex();
    return QStringLiteral("tsuzuku-") + QString::fromLatin1(hash.left(16));
}

SingleInstance::Role SingleInstance::Start(const QStringList& paths, int timeout_ms)
{
    const qint64 end = NowMs() + timeout_ms;
    for (int attempt = 0; attempt < kStartAttempts; ++attempt) {
        if (attempt > 0) {
            if (NowMs() >= end) {
                break;
            }
            WaitBeforeRetry();
        }
        // What is left of the time: a program that takes the connection and
        // never answers takes it all, once.
        const int left = static_cast<int>(std::clamp<qint64>(end - NowMs(), 1, timeout_ms));
        switch (Forward(paths, left)) {
            case ForwardResult::Answered:
                return Role::Forwarded;
            case ForwardResult::NoAnswer:
                return Role::Busy;  // sent already: not again
            case ForwardResult::NotListening:
                break;
        }
        if (Listen()) {
            return Role::Primary;
        }
        if (name_unavailable_) {
            return Role::Alone;  // no program to wait for (code review)
        }
    }
    return Role::Busy;
}

QString SingleInstance::BusyText()
{
    return QCoreApplication::translate("SingleInstance", "Tsuzuku is running but not responding.");
}

QString SingleInstance::BusyAdvice()
{
#if defined(Q_OS_WIN)
    return QCoreApplication::translate(
        "SingleInstance",
        "Try again in a moment. If it keeps not responding, end Tsuzuku in the Task Manager, "
        "then start it again.");
#elif defined(Q_OS_MACOS)
    return QCoreApplication::translate(
        "SingleInstance",
        "Try again in a moment. If it keeps not responding, quit Tsuzuku in Activity Monitor, "
        "then start it again.");
#else
    return QCoreApplication::translate(
        "SingleInstance",
        "Try again in a moment. If it keeps not responding, end Tsuzuku in the system monitor, "
        "then start it again.");
#endif
}

void SingleInstance::WaitBeforeRetry()
{
    QThread::msleep(kRetryDelayMs);
}

qint64 SingleInstance::NowMs() const
{
    return QDeadlineTimer::current().deadline();
}

SingleInstance::ForwardResult SingleInstance::Forward(const QStringList& paths, int timeout_ms)
{
    QLocalSocket socket;
    socket.connectToServer(name_);
    if (!socket.waitForConnected(timeout_ms)) {
        return ForwardResult::NotListening;
    }
#ifdef Q_OS_WIN
    // A pipe of the name in another session (another account's, which took
    // the name): not this user's program, not handed the paths (M31.5,
    // 現況 2.18).
    ULONG server_session = 0;
    DWORD own_session = 0;
    if (GetNamedPipeServerSessionId(reinterpret_cast<HANDLE>(socket.socketDescriptor()),
                                    &server_session) &&
        ProcessIdToSessionId(GetCurrentProcessId(), &own_session) &&
        server_session != own_session) {
        qCWarning(lcApp).noquote()
            << "The name" << name_ << "is another session's: not handed over";
        return ForwardResult::NotListening;
    }
    // Windows lets only the program in front bring a window to the front:
    // this start, which the user just launched, lets the running one.
    AllowSetForegroundWindow(ASFW_ANY);
#endif
    QJsonArray absolute;
    for (const QString& path : paths) {
        absolute.append(QFileInfo(path).absoluteFilePath());  // from this start's folder
    }
    QJsonObject request{{QStringLiteral("version"), kProtocolVersion},
                        {QStringLiteral("paths"), absolute}};
    // The running program, in the background, needs it to come to the
    // front on Wayland (M19); this start shows no window of its own.
    if (const QString token = qEnvironmentVariable(kActivationToken); !token.isEmpty()) {
        request.insert(QStringLiteral("activation_token"), token);
    }
    socket.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
    // Closed without an answer: a program that is closing.
    const auto failed = [&socket] {
        return socket.state() == QLocalSocket::ConnectedState ? ForwardResult::NoAnswer
                                                              : ForwardResult::NotListening;
    };
    const QDeadlineTimer deadline(timeout_ms);
    if (!socket.waitForBytesWritten(static_cast<int>(deadline.remainingTime()))) {
        return failed();
    }
    QByteArray answer;
    while (!answer.contains('\n')) {
        if (deadline.hasExpired() ||
            !socket.waitForReadyRead(static_cast<int>(deadline.remainingTime()))) {
            return failed();
        }
        answer += socket.readAll();
    }
    return answer == kAnswer ? ForwardResult::Answered : ForwardResult::NoAnswer;
}

bool SingleInstance::Listen()
{
    name_unavailable_ = false;
#ifdef Q_OS_WIN
    // Only one program of this user's session gets the mutex (a second
    // QLocalServer of the same name would just add a pipe instance).
    if (mutex_ == nullptr) {
        const QString mutex_name = QStringLiteral("Local\\") + name_;
        HANDLE mutex =
            CreateMutexW(nullptr, FALSE, reinterpret_cast<const wchar_t*>(mutex_name.utf16()));
        if (mutex == nullptr) {
            // Access denied: the mutex of a program this one may not open
            // (run as administrator), which holds the name.
            name_unavailable_ = GetLastError() != ERROR_ACCESS_DENIED;
            return false;
        }
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(mutex);
            return false;
        }
        mutex_ = mutex;
    }
#else
    // Only one program gets the lock file. The socket file cannot tell: with
    // UserAccessOption, Qt makes it elsewhere and renames it into place,
    // over the one of a program that listens already. A program that ended,
    // also in a crash, leaves the lock file, which is free once its process
    // is gone (not by its age: the program may run for days).
    if (lock_ == nullptr) {
        auto lock = std::make_unique<QLockFile>(LockFilePath(name_));
        lock->setStaleLockTime(0);
        if (!lock->tryLock(0)) {
            name_unavailable_ = !IsHeldByARunningProgram(*lock);
            return false;
        }
        lock_ = std::move(lock);
    }
#endif
    if (server_ == nullptr) {
        server_ = new QLocalServer(this);
        server_->setSocketOptions(QLocalServer::UserAccessOption);
        connect(server_, &QLocalServer::newConnection, this, &SingleInstance::OnNewConnection);
    }
#ifndef Q_OS_WIN
    // With the name held, a socket file still there was left by a program
    // that crashed.
    QLocalServer::removeServer(name_);
#endif
    if (!server_->listen(name_)) {
        name_unavailable_ = true;  // with the name held: the system refused
        return false;
    }
    return true;
}

void SingleInstance::OnNewConnection()
{
    while (QLocalSocket* socket = server_->nextPendingConnection()) {
        connect(socket, &QLocalSocket::readyRead, this, [this, socket] { OnReadyRead(socket); });
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        OnReadyRead(socket);  // what has arrived already
    }
}

void SingleInstance::OnReadyRead(QLocalSocket* socket)
{
    if (!socket->canReadLine()) {
        return;  // the rest is on its way
    }
    const Request request = RequestOf(socket->readLine());
    const QStringList& paths = request.paths;
    // Answered first, so that the other start does not wait for the opening.
    // A start that gave up waiting has closed its end and opens its own
    // window: the answer does not get there, and the paths are not opened
    // here. (On Windows such a request does not even arrive.)
    socket->write(kAnswer);
    if (!socket->waitForBytesWritten(kAnswerWriteMs)) {
        qCInfo(lcApp).noquote() << "Another start gave up waiting and opened its own window; "
                                   "not opened here:"
                                << (paths.isEmpty() ? QStringLiteral("(no path)")
                                                    : paths.join(QStringLiteral("; ")));
        socket->abort();
        return;
    }
    socket->disconnectFromServer();
    emit OpenRequested(paths, request.activation_token);
}

}  // namespace tsuzuku
