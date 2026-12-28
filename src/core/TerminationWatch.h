#pragma once

#include <QObject>

class QSocketNotifier;

namespace tsuzuku {

// The system asking the program to end (Linux, macOS: SIGTERM at logout or
// shutdown, SIGINT from a terminal, SIGHUP when it closes), as closing the
// window: the window's place, the location and the page are saved (M31.5,
// 現況 2.6). Watched from its making to its end, one at a time. Windows ends
// programs with window messages, which Qt turns into closing: nothing here.
class TerminationWatch : public QObject {
    Q_OBJECT

public:
    explicit TerminationWatch(QObject* parent = nullptr);
    ~TerminationWatch() override;
    TerminationWatch(const TerminationWatch&) = delete;
    TerminationWatch& operator=(const TerminationWatch&) = delete;

signals:
    // The system asked with signal_number (SIGTERM, SIGINT or SIGHUP).
    void Requested(int signal_number);

private:
    QSocketNotifier* notifier_ = nullptr;
};

}  // namespace tsuzuku
