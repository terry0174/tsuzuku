#pragma once

#include <QString>
#include <QStringList>

#include <optional>

namespace tsuzuku {

// How long the start takes (docs/milestones/M19.5-quality.md, 效能的對照): the
// steps of the start with the time since the process was created, in the
// debug log (--verbose), so that a slow start shows where its time goes:
// loading the libraries before main(), Qt, the settings and the log, the
// window, its first paint and the first page.
namespace StartupTimeline {

// Milliseconds since this process was created; nothing when the system does
// not tell (the steps are then from the first one).
std::optional<double> ProcessAgeMs();

// Notes a step. Logged at once when the log has started (LogStarted()),
// kept until then. The first step (main()) starts the clock.
void Mark(const QString& step);

// The same, but only the first time (e.g. the first page shown).
void MarkOnce(const QString& step);

// The log has started: the steps kept are logged, the later ones at once.
void LogStarted();

// The steps so far, e.g. "main at 85.2 ms", for the tests.
QStringList GetSteps();

// Forgets the steps and the clock, for the tests.
void Reset();

}  // namespace StartupTimeline

}  // namespace tsuzuku
