#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QRect>
#include <QString>
#include <QStringList>

#include <optional>
#include <utility>
#include <vector>

namespace tsuzuku::viewer_bench {

// The viewer comparison tool (docs/milestones/M19.5-quality.md, 效能的對照):
// runs Tsuzuku, MangaMeeyaCE and Honeyview on the same test data, presses
// their keys and watches the screen to see when each page has been drawn.
// This part has no screen, processes or keys: what is kept of a frame, when a
// viewer has finished drawing, the statistics, the settings files, the
// options and the report, so that tests/tools/test_ViewerBench.cpp can check
// them.

// ---------------------------------------------------------------------------
// Frames

// The side of a cell of a Signature, in pixels.
inline constexpr int kCellPixels = 40;
// The brightness blocks: whole cells, about a ninth of the screen's height
// (120 pixels on 1080 lines, 240 on 2160), so that a page drawn again with
// another filter keeps its brightness (its dots only move a little), while
// the next page of the test data does not, whatever the screen.
inline constexpr int kBlocksDown = 9;

// What is kept of a frame: the screen cut into cells with a hash of each
// cell's pixels (any change), and into larger blocks with their mean
// brightness (another page or the same one drawn again).
struct Signature {
    int width = 0;
    int height = 0;
    int columns = 0;  // cells
    int rows = 0;
    std::vector<quint64> hashes;  // row by row
    int block_pixels = 0;         // the side of a block
    int block_columns = 0;
    int block_rows = 0;
    std::vector<double> brightness;  // 0-255, row by row

    bool IsEmpty() const { return hashes.empty(); }
};

// The signature of an image of 32-bit pixels, B, G, R and an unused byte in
// memory (the desktop's), width x height, its lines stride bytes apart.
Signature SignatureOf(const uchar* bits, int width, int height, qsizetype stride);

// The share of the cells (0-1) whose pixels differ; 1 when the sizes differ.
double ChangedShare(const Signature& a, const Signature& b);

// The blocks whose brightness differs by more than levels; all of them when
// the sizes differ.
int ChangedBlocks(const Signature& a, const Signature& b, double levels);

struct Thresholds {
    // Two frames are the same when at most this share of their cells differ:
    // a page number, a progress bar or a blinking cursor may change.
    double same_share = 0.02;
    // Two frames show different pages when at least page_blocks blocks
    // changed their brightness by more than page_levels.
    double page_levels = 10;
    int page_blocks = 3;
    // A screen shows one of the pages turned when at most this share of the
    // cells differ (a message over it); the test data's pages differ in 14 %
    // or more of a full screen's cells.
    double same_page_share = 0.08;
};

bool IsSame(const Signature& a, const Signature& b, const Thresholds& thresholds);
bool IsOtherPage(const Signature& a, const Signature& b, const Thresholds& thresholds);

// Where two frames of the same screen differ: the box around the cells that
// do, in pixels; empty when none does (or the sizes differ).
QRect ChangedCells(const Signature& a, const Signature& b);

// A box on a screen in percent of it, for the notes: "x 91-100 %, y 96-100 %".
QString DescribeBox(const QRect& box, int width, int height);

// ---------------------------------------------------------------------------
// Waiting for a viewer to finish drawing

struct WatchSettings {
    int quiet_ms = 500;      // the screen stays the same this long: finished
    int timeout_ms = 10000;  // given up after this long
    // Turning pages: finished only once another page shows (a viewer may
    // first draw something else, e.g. a page number). Otherwise any change.
    bool needs_other_page = true;
};

struct WatchResult {
    enum class Outcome {
        Done,      // the screen changed and then stayed the same
        NoChange,  // nothing changed until the timeout
        TimedOut,  // it changed, but kept changing (or showed no other page)
    };
    Outcome outcome = Outcome::NoChange;
    qint64 first_change_ms = -1;  // the first frame not the same as before
    qint64 done_ms = -1;          // the first frame from which the screen stays as at the end
    int frames = 0;
    Signature last;  // the screen at the end (before, when nothing changed)
    // Where it stood at the end, to tell why it did not finish:
    qint64 changed_ms = -1;    // the last change, more than the small ones
    double changed_share = 0;  // the screen at the end against before: the cells that differ
    int changed_blocks = 0;    // and the blocks of another brightness
    QRect changing;            // where it changed from frame to frame in the last second
    // Each frame: when, and the share of its cells that differ from the
    // screen at the end (how far from drawn it was).
    QList<std::pair<qint64, double>> frame_changes;
};

// Watches the frames after an action (a key, starting a viewer). Times are
// milliseconds from the action.
class ScreenWatch {
public:
    ScreenWatch(Signature before, Thresholds thresholds, WatchSettings settings);

    // A frame shown ms after the action; frames come in the order shown. A
    // frame shown before the action is still the screen before it.
    void Add(qint64 ms, Signature signature);

    // Whether the waiting is over at now_ms (also when ready is false: the
    // caller's own condition, e.g. the window is there, is not met yet).
    bool IsFinished(qint64 now_ms, bool ready = true) const;

    WatchResult Result(qint64 now_ms, bool ready = true) const;

private:
    struct Frame {
        qint64 ms = 0;
        Signature signature;
    };

    bool HasChanged() const;
    bool IsSettled(qint64 now_ms) const;

    Signature before_;
    Thresholds thresholds_;
    WatchSettings settings_;
    QList<Frame> frames_;
    qsizetype anchor_ = -1;  // the frame the screen has stayed the same as since
};

// Why a watch did not finish, for the notes: when it last changed and
// where, and how the screen at the end differs from before.
QString DescribeFailure(const WatchResult& result);

// The frames of a watch for the results: "ms:%" for each, the percent of the
// screen still to change, e.g. "341:100 358:62 590:0" (a window opening,
// then its page drawn).
QString DescribeFrames(const WatchResult& result);

// Counts the pages a run of frames shows: a frame counts when it shows
// another page than the last one counted, so that a page drawn again (more
// smoothly) does not count twice.
class PageCounter {
public:
    PageCounter(Signature first, Thresholds thresholds);
    void Add(const Signature& signature);
    int GetCount() const { return count_; }

private:
    Signature current_;
    Thresholds thresholds_;
    int count_ = 0;
};

// The screens of the pages turned, in order from the first page, to tell
// which page a screen shows: the one with the fewest cells that differ, at
// most Thresholds::same_page_share of them (a message over the page).
class PageTable {
public:
    void Add(Signature signature);
    int GetSize() const { return static_cast<int>(pages_.size()); }
    // The page's index (0: the first page); nothing when it is none of them.
    std::optional<int> Find(const Signature& signature, const Thresholds& thresholds) const;

private:
    QList<Signature> pages_;
};

// The page a viewer's window title shows, as Honeyview's "0005.jpg [5/1000]"
// or "[5,6/1000]" (two pages: the first); nothing when it shows none.
std::optional<int> PageFromTitle(const QString& title);

// ---------------------------------------------------------------------------
// Statistics

struct Stats {
    int count = 0;
    double median = 0;
    double p90 = 0;  // the nearest rank: the value 90 % of them are at most
    double minimum = 0;
    double maximum = 0;
};

Stats StatsOf(QList<double> values);

// ---------------------------------------------------------------------------
// Holding a key

// Windows' keyboard settings: the delay before a held key repeats
// (SPI_GETKEYBOARDDELAY, 0-3: 250-1000 ms) and how fast it repeats
// (SPI_GETKEYBOARDSPEED, 0-31: about 2.5-30 a second).
int RepeatDelayMs(int setting);
double RepeatIntervalMs(int setting);

// When a key held for duration_ms sends a key-down, in ms from pressing it:
// 0, then after the delay every interval.
QList<qint64> RepeatTimes(int delay_ms, double interval_ms, int duration_ms);

// ---------------------------------------------------------------------------
// The viewers' settings

// The INI file's bytes with key in section set to value (added to the
// section, or with the section at the end, when missing), in the file's
// encoding (UTF-16 LE with its byte order mark, otherwise UTF-8) and line
// endings. Names compare without case.
QByteArray WithIniValue(const QByteArray& file, const QString& section, const QString& key,
                        const QString& value);

// An INI file of the values in a section, as Honeyview writes its settings:
// UTF-16 LE with its byte order mark, "name = value", CRLF.
QByteArray IniFromValues(const QString& section, const QList<std::pair<QString, QString>>& values);

// Tsuzuku's settings file (JSON) with a value at a dotted key, e.g.
// "viewer.open_folder_mode"; an empty or broken file is taken as empty.
QByteArray WithJsonValue(const QByteArray& file, const QString& dotted_key, const QString& value);

// ---------------------------------------------------------------------------
// Options

enum class Viewer { Tsuzuku, MangaMeeya, Honeyview };
enum class Data { Folder, Zip };  // 1000-images, archive-pages.zip
enum class Test {
    Open,        // starting the viewer with the data until the first page
    Turn,        // the next page every 0.5 s (or once drawn, if slower)
    Hold,        // the next page held down
    Last,        // the last page from the first
    Thumbnails,  // starting in the thumbnail mode (Tsuzuku, MangaMeeyaCE)
};

QString NameOf(Viewer viewer);  // e.g. "MangaMeeyaCE"
QString NameOf(Data data);      // "folder", "zip"
QString NameOf(Test test);      // "open", "turn", ...

struct Options {
    QString data;           // the test folder of scripts/make-test-folders.ps1
    QString tsuzuku;        // tsuzuku.exe's folder; empty: the tool's own
    QString mangameeya;     // MangaMeeyaCE.exe's folder; empty: not measured
    QStringList honeyview;  // Honeyview's folders (Portable or installed); none: not measured
    QString work;           // the copies and the results; empty: the default
    QList<Test> tests;      // in the order run; all by default
    int turns = 100;        // pages turned (Turn)
    int repeat = 5;         // runs of Open, Last and Thumbnails
    int holds = 3;          // runs of Hold
    // Seconds each: the key-downs stay within the pages turned (100 at most
    // 30 a second), so that the page reached is known.
    int hold_s = 3;
    int start_s = 10;           // the countdown before starting
    bool prepare_only = false;  // make the copies and stop
    // Tsuzuku writes its debug log (--verbose): the steps of its start and
    // each page's time, to see where a slow test's time goes.
    bool verbose_log = false;
    bool help = false;
};

QString Usage();

// The options from the arguments, without the program name; nothing, with
// the reason in error, when they are wrong. --quick sets fewer runs.
std::optional<Options> ParseArguments(const QStringList& arguments, QString* error);

// About how long the measurement takes, in minutes, for the countdown.
int EstimatedMinutes(const Options& options, int viewers);

// ---------------------------------------------------------------------------
// The report

struct Measurement {
    Viewer viewer = Viewer::Tsuzuku;
    QString name;  // the viewer as reported, e.g. "Honeyview 5.53"; empty: its kind's
    Data data = Data::Folder;
    Test test = Test::Open;
    QList<double> first_ms;  // each run: the first change on the screen
    QList<double> done_ms;   // each run: drawn (the screen as it stays)
    QList<int> pages;        // Hold, each run: the pages shown while held
    QList<int> advanced;     // Hold, each run: the pages it went on (-1: not known)
    // Turn: the window's title at the first page, after the first pages
    // turned and back at the first (a viewer may show the file's name).
    QStringList titles;
    // Open, Thumbnails: each run's frames (DescribeFrames()).
    QStringList frames;
    QList<double> after_ms;  // Hold, each run: still changing after letting go
    int key_downs = 0;       // Hold: the key-downs sent in each run
    int failures = 0;        // runs that did not finish
    QStringList notes;       // what went wrong, or what to know
    // Turn: the process's memory in MiB, at the most during the session
    // (turning, holding, the last page) and after turning the pages; -1:
    // not measured.
    double peak_commit_mb = -1;
    double peak_working_set_mb = -1;
    double end_commit_mb = -1;
    double end_working_set_mb = -1;
};

// The viewer's name in the report.
QString NameOf(const Measurement& measurement);

// The report's lines: a table of the medians and p90s, then the notes (each
// once, with how many times).
QStringList FormatSummary(const QList<Measurement>& measurements);

// Everything, each run's numbers too, with what the run was about
// (environment: the screen, the viewers' versions, the options).
QJsonObject ToJson(const QList<Measurement>& measurements, const QJsonObject& environment);

}  // namespace tsuzuku::viewer_bench
