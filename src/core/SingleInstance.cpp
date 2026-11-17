#include "core/SingleInstance.h"

#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>

#include <utility>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace tsuzuku {

namespace {

// A request is {"version": 1, "paths": [...]} and a newline; the answer is
// "ok" and a newline, given before the paths are opened.
constexpr int kProtocolVersion = 1;
constexpr char kAnswer[] = "ok\n";

#ifndef Q_OS_WIN
// How long to try a socket file left behind before taking it over.
constexpr int kStaleProbeMs = 200;
#endif

}  // namespace

SingleInstance::SingleInstance(QString name, QObject* parent)
    : QObject(parent), name_(std::move(name))
{
}

SingleInstance::~SingleInstance()
{
#ifdef Q_OS_WIN
    if (mutex_ != nullptr) {
        CloseHandle(mutex_);
    }
#endif
}

QString SingleInstance::NameFor(const QString& config_dir)
{
    QString folder = QDir::cleanPath(QDir::fromNativeSeparators(config_dir));
#ifdef Q_OS_WIN
    folder = folder.toLower();  // the same folder, whatever the case
#endif
    const QByteArray hash =
        QCryptographicHash::hash(folder.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QStringLiteral("tsuzuku-") + QString::fromLatin1(hash.left(16));
}

bool SingleInstance::Forward(const QStringList& paths, int timeout_ms)
{
    QLocalSocket socket;
    socket.connectToServer(name_);
    if (!socket.waitForConnected(timeout_ms)) {
        return false;
    }
#ifdef Q_OS_WIN
    // Windows lets only the program in front bring a window to the front:
    // this start, which the user just launched, lets the running one.
    AllowSetForegroundWindow(ASFW_ANY);
#endif
    QJsonArray absolute;
    for (const QString& path : paths) {
        absolute.append(QFileInfo(path).absoluteFilePath());  // from this start's folder
    }
    const QJsonObject request{{QStringLiteral("version"), kProtocolVersion},
                              {QStringLiteral("paths"), absolute}};
    socket.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
    const QDeadlineTimer deadline(timeout_ms);
    if (!socket.waitForBytesWritten(static_cast<int>(deadline.remainingTime()))) {
        return false;
    }
    QByteArray answer;
    while (!answer.contains('\n')) {
        if (deadline.hasExpired() ||
            !socket.waitForReadyRead(static_cast<int>(deadline.remainingTime()))) {
            return false;
        }
        answer += socket.readAll();
    }
    return answer == kAnswer;
}

bool SingleInstance::Listen()
{
#ifdef Q_OS_WIN
    // Only one program of this user's session gets the mutex (a second
    // QLocalServer of the same name would just add a pipe instance).
    if (mutex_ == nullptr) {
        const QString mutex_name = QStringLiteral("Local\\") + name_;
        HANDLE mutex =
            CreateMutexW(nullptr, FALSE, reinterpret_cast<const wchar_t*>(mutex_name.utf16()));
        if (mutex == nullptr) {
            return false;
        }
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(mutex);
            return false;
        }
        mutex_ = mutex;
    }
#endif
    if (server_ == nullptr) {
        server_ = new QLocalServer(this);
        server_->setSocketOptions(QLocalServer::UserAccessOption);
        connect(server_, &QLocalServer::newConnection, this, &SingleInstance::OnNewConnection);
    }
    if (server_->listen(name_)) {
        return true;
    }
#ifndef Q_OS_WIN
    // A program that ended without closing leaves its socket file: when
    // nothing answers it, it is free.
    if (server_->serverError() == QAbstractSocket::AddressInUseError) {
        QLocalSocket probe;
        probe.connectToServer(name_);
        if (!probe.waitForConnected(kStaleProbeMs)) {
            QLocalServer::removeServer(name_);
            return server_->listen(name_);
        }
    }
#endif
    return false;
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
    const QJsonObject request = QJsonDocument::fromJson(socket->readLine()).object();
    QStringList paths;
    for (const QJsonValue& path : request.value(QStringLiteral("paths")).toArray()) {
        if (path.isString()) {
            paths << path.toString();
        }
    }
    // Answered first, so that the other start does not wait for the opening.
    socket->write(kAnswer);
    socket->flush();
    socket->disconnectFromServer();
    emit OpenRequested(paths);
}

}  // namespace tsuzuku
