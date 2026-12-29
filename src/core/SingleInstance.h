#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

class QLocalServer;
class QLocalSocket;
class QLockFile;

namespace tsuzuku {

// Only one program per data location (docs/project_plan.md, 開啟方式; docs/
// milestones/M6-thumbnail-mode.md, 只開一個視窗): a new start hands what it
// was asked to open to the program already running, which opens it, and
// ends. The portable and the installed program keep their data apart, so
// their names differ and both can run.
class SingleInstance : public QObject {
    Q_OBJECT

public:
    // How long a new start waits in all for the running program: for its
    // answer, and for the name to be listened on or free. Past it (the
    // program is stuck), the start says so and ends (docs/milestones/
    // M24-core-fixes.md; it opened its own window before, after 3 s).
    static constexpr int kAnswerTimeoutMs = 10000;
    // Another start of the same moment, or a program that is closing, can
    // hold the name for a moment without listening: Start() tries again
    // kRetryDelayMs apart, at most this many times in all, within the time
    // above.
    static constexpr int kStartAttempts = 50;
    static constexpr int kRetryDelayMs = 200;

    enum class ForwardResult {
        Answered,      // the running program took the paths
        NotListening,  // none listens, or it closed the connection without answering
        NoAnswer,      // the paths were sent but not answered in time
    };

    // What a start does, after Start().
    enum class Role {
        Forwarded,  // the running program took the paths: this start ends
        Primary,    // none runs: this one opens its window and takes later starts
        Busy,       // one runs but does not answer: this start says so
                    // (BusyText()) and ends, without a second window that
                    // would save over what the running one saves
        Alone,      // the name cannot be taken here, and no program holds it
                    // (a lock file another account left, the system refusing
                    // the name): this one opens its own window, and takes
                    // no requests
    };

    // name: NameFor() of the data location (any name in tests).
    explicit SingleInstance(QString name, QObject* parent = nullptr);
    ~SingleInstance() override;

    // The name for the folder of the settings: the same folder, written in
    // any way, gives the same name.
    // by_identity: the folder known by what the system numbers it (a
    // portable copy started from paths written otherwise: a link, subst, a
    // share; M31.5, 現況 2.21), its path when it cannot be.
    static QString NameFor(const QString& config_dir, bool by_identity = false);
    // What the server of name listens on (Windows: a pipe of this session's;
    // Linux: a socket in the user's runtime folder), and where the lock file
    // of name is (Linux, macOS): for tests, whose stand-ins take the name as
    // a program would.
    static QString ServerNameFor(const QString& name);
    static QString LockFilePathFor(const QString& name);

    // Hands paths to the running program, or else takes the name, within
    // timeout_ms in all. Paths that got no answer are not sent again, and
    // the running program leaves them alone once this start gave up: they
    // are not opened twice. Blocks; it uses no event loop.
    Role Start(const QStringList& paths, int timeout_ms = kAnswerTimeoutMs);

    // What a start that is Busy says, in the interface's language: Tsuzuku
    // runs but does not respond; and what to do when it stays so (end it in
    // the system's task manager).
    static QString BusyText();
    static QString BusyAdvice();

    // Hands paths (made absolute here) to the program that listens and waits
    // for its answer, at most timeout_ms. Without paths it only comes to the
    // front. The token this start was given to bring a window to the front
    // with goes too, if it has one (XDG_ACTIVATION_TOKEN, Wayland: M19), with
    // paths or without. Blocks; it uses no event loop.
    ForwardResult Forward(const QStringList& paths, int timeout_ms = kAnswerTimeoutMs);
    // Takes the requests of later starts (OpenRequested()), from this user
    // only; false when another program holds the name already.
    bool Listen();

signals:
    // A later start asked to open paths (absolute); none: just come to the
    // front. activation_token: the one that start was given, to come to the
    // front with (PassActivationToken()); empty when it had none.
    void OpenRequested(const QStringList& paths, const QString& activation_token);

protected:
    // Between two attempts of Start().
    virtual void WaitBeforeRetry();
    // The time Start() goes by, in ms (a steady clock; tests their own).
    virtual qint64 NowMs() const;

private:
    void OnNewConnection();
    void OnReadyRead(QLocalSocket* socket);

    QString name_;
    QLocalServer* server_ = nullptr;
    // What holds the name, as a second QLocalServer of the same name would
    // listen too. Windows: a named mutex that only one program can create,
    // released by Windows when the program ends, also in a crash. Elsewhere:
    // a lock file, free once the process that made it is gone.
    void* mutex_ = nullptr;
    std::unique_ptr<QLockFile> lock_;
    // Listen() failed last, and not because another program holds the name.
    bool name_unavailable_ = false;
};

}  // namespace tsuzuku
