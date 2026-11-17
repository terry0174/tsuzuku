#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

class QLocalServer;
class QLocalSocket;

namespace tsuzuku {

// Only one program per data location (docs/project_plan.md, 開啟方式; docs/
// milestones/M6-thumbnail-mode.md, 只開一個視窗): a new start hands what it
// was asked to open to the program already running, which opens it, and
// ends. The portable and the installed program keep their data apart, so
// their names differ and both can run.
class SingleInstance : public QObject {
    Q_OBJECT

public:
    // How long a new start waits for the running program to answer; past
    // it (the program is stuck or closing), it opens its own window.
    static constexpr int kAnswerTimeoutMs = 3000;

    // name: NameFor() of the data location (any name in tests).
    explicit SingleInstance(QString name, QObject* parent = nullptr);
    ~SingleInstance() override;

    // The name for the folder of the settings: the same folder, written in
    // any way, gives the same name.
    static QString NameFor(const QString& config_dir);

    // Hands paths (made absolute here) to the program that listens: true
    // once it answered. Without paths it only comes to the front. False when
    // none listens, or it did not answer within timeout_ms. Blocks; it uses
    // no event loop.
    bool Forward(const QStringList& paths, int timeout_ms = kAnswerTimeoutMs);

    // Takes the requests of later starts (OpenRequested()), from this user
    // only; false when another program listens already.
    bool Listen();

signals:
    // A later start asked to open paths (absolute); none: just come to the front.
    void OpenRequested(const QStringList& paths);

private:
    void OnNewConnection();
    void OnReadyRead(QLocalSocket* socket);

    QString name_;
    QLocalServer* server_ = nullptr;
    // Windows: a named mutex that only one program can create, as a second
    // QLocalServer of the same name would listen too. Released by Windows
    // when the program ends, also in a crash.
    void* mutex_ = nullptr;
};

}  // namespace tsuzuku
