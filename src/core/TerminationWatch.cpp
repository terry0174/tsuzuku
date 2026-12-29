#include "core/TerminationWatch.h"

#include <QSocketNotifier>

#ifndef Q_OS_WIN
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <iterator>
#endif

namespace tsuzuku {

#ifndef Q_OS_WIN
namespace {

constexpr int kSignals[] = {SIGTERM, SIGINT, SIGHUP};

// Where the handler writes the number of the signal, for the event loop to
// read: a handler may do little more than write (async-signal-safe).
int pair[2] = {-1, -1};

// What each signal had before the watch, put back after it; and whether the
// watch took it: not one the program was started with ignored (nohup's
// SIGHUP, a shell's background job's SIGINT: M31.5's code review).
struct sigaction previous[std::size(kSignals)];
bool taken[std::size(kSignals)] = {};

void OnSignal(int signal_number)
{
    const int saved = errno;
    const auto byte = static_cast<unsigned char>(signal_number);
    [[maybe_unused]] const ssize_t written = ::write(pair[0], &byte, 1);
    errno = saved;
}

}  // namespace
#endif

TerminationWatch::TerminationWatch(QObject* parent) : QObject(parent)
{
#ifndef Q_OS_WIN
    if (pair[0] >= 0 || ::socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0) {
        return;  // another watch already, or none to be had
    }
    notifier_ = new QSocketNotifier(pair[1], QSocketNotifier::Read, this);
    connect(notifier_, &QSocketNotifier::activated, this, [this] {
        unsigned char byte = 0;
        if (::read(pair[1], &byte, 1) == 1) {
            emit Requested(byte);
        }
    });
    struct sigaction action{};
    action.sa_handler = OnSignal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESTART;
    for (std::size_t i = 0; i < std::size(kSignals); ++i) {
        taken[i] = ::sigaction(kSignals[i], nullptr, &previous[i]) == 0 &&
                   previous[i].sa_handler != SIG_IGN &&
                   ::sigaction(kSignals[i], &action, nullptr) == 0;
    }
#endif
}

TerminationWatch::~TerminationWatch()
{
#ifndef Q_OS_WIN
    if (notifier_ == nullptr) {
        return;
    }
    // What was there before: by default, such a signal ends the program
    // again.
    for (std::size_t i = 0; i < std::size(kSignals); ++i) {
        if (taken[i]) {
            ::sigaction(kSignals[i], &previous[i], nullptr);
            taken[i] = false;
        }
    }
    delete notifier_;
    notifier_ = nullptr;
    ::close(pair[0]);
    ::close(pair[1]);
    pair[0] = -1;
    pair[1] = -1;
#endif
}

}  // namespace tsuzuku
