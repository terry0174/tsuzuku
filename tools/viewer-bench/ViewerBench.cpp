#include "ViewerBench.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace tsuzuku::viewer_bench {

namespace {

constexpr quint64 kSeed = 0x243F6A8885A308D3ull;

quint64 Mix(quint64 hash, quint64 value)
{
    hash ^= value;
    hash *= 0x9E3779B97F4A7C15ull;
    return hash ^ (hash >> 29);
}

bool SameGrid(const Signature& a, const Signature& b)
{
    return a.width == b.width && a.height == b.height && !a.hashes.empty() &&
           a.hashes.size() == b.hashes.size() && a.brightness.size() == b.brightness.size();
}

// A whole number of at least minimum; nothing otherwise.
std::optional<int> ToNumber(const QString& text, int minimum)
{
    bool ok = false;
    const int value = text.toInt(&ok);
    if (!ok || value < minimum) {
        return std::nullopt;
    }
    return value;
}

struct TestInfo {
    Test test;
    const char* name;
};

constexpr TestInfo kTests[] = {
    {Test::Open, "open"}, {Test::Turn, "turn"},         {Test::Hold, "hold"},
    {Test::Last, "last"}, {Test::Thumbnails, "thumbs"},
};

QJsonObject SetDotted(QJsonObject object, const QStringList& parts, qsizetype index,
                      const QString& value)
{
    const QString& name = parts.at(index);
    if (index == parts.size() - 1) {
        object.insert(name, value);
    } else {
        object.insert(name, SetDotted(object.value(name).toObject(), parts, index + 1, value));
    }
    return object;
}

QString Ms(double value, int width)
{
    return QStringLiteral("%1").arg(value, width, 'f', 0);
}

// MiB, or "-" when not measured.
QString Mib(double value)
{
    return value < 0 ? QStringLiteral("-") : Ms(value, 0);
}

QJsonArray ToArray(const QList<double>& values)
{
    QJsonArray array;
    for (const double value : values) {
        array.append(value);
    }
    return array;
}

QJsonObject StatsJson(const Stats& stats)
{
    return {{QStringLiteral("count"), stats.count},
            {QStringLiteral("median"), stats.median},
            {QStringLiteral("p90"), stats.p90},
            {QStringLiteral("min"), stats.minimum},
            {QStringLiteral("max"), stats.maximum}};
}

}  // namespace

// ---------------------------------------------------------------------------
// Frames

Signature SignatureOf(const uchar* bits, int width, int height, qsizetype stride)
{
    Signature signature;
    if (bits == nullptr || width <= 0 || height <= 0) {
        return signature;
    }
    signature.width = width;
    signature.height = height;
    signature.columns = (width + kCellPixels - 1) / kCellPixels;
    signature.rows = (height + kCellPixels - 1) / kCellPixels;
    signature.hashes.assign(static_cast<size_t>(signature.columns) * signature.rows, kSeed);
    const int block_pixels =
        kCellPixels * std::max(1, static_cast<int>(std::lround(static_cast<double>(height) /
                                                               kBlocksDown / kCellPixels)));
    signature.block_pixels = block_pixels;
    signature.block_columns = (width + block_pixels - 1) / block_pixels;
    signature.block_rows = (height + block_pixels - 1) / block_pixels;
    const size_t blocks = static_cast<size_t>(signature.block_columns) * signature.block_rows;
    std::vector<quint64> sums(blocks, 0);
    std::vector<quint64> counts(blocks, 0);

    for (int y = 0; y < height; ++y) {
        const uchar* line = bits + static_cast<qsizetype>(y) * stride;
        quint64* hashes = signature.hashes.data() + static_cast<size_t>(y / kCellPixels) *
                                                        static_cast<size_t>(signature.columns);
        for (int column = 0; column < signature.columns; ++column) {
            const int first = column * kCellPixels;
            const int pixels = std::min(width - first, kCellPixels);
            const uchar* at = line + static_cast<qsizetype>(first) * 4;
            quint64 hash = hashes[column];
            int i = 0;
            for (; i + 1 < pixels; i += 2) {  // two pixels at a time, without the unused bytes
                quint64 two = 0;
                std::memcpy(&two, at + static_cast<qsizetype>(i) * 4, sizeof(two));
                hash = Mix(hash, two & 0x00FFFFFF00FFFFFFull);
            }
            if (i < pixels) {
                quint32 one = 0;
                std::memcpy(&one, at + static_cast<qsizetype>(i) * 4, sizeof(one));
                hash = Mix(hash, one & 0x00FFFFFFu);
            }
            hashes[column] = hash;
        }
        if (y % 2 != 0) {
            continue;  // the brightness from every other line and pixel: enough, and quicker
        }
        const size_t block_row =
            static_cast<size_t>(y / block_pixels) * static_cast<size_t>(signature.block_columns);
        for (int block = 0; block < signature.block_columns; ++block) {
            const int first = block * block_pixels;
            const int last = std::min(width, first + block_pixels);
            quint64 sum = 0;
            quint64 count = 0;
            for (int x = first; x < last; x += 2) {
                const uchar* pixel = line + static_cast<qsizetype>(x) * 4;
                sum += (pixel[2] * 77u + pixel[1] * 150u + pixel[0] * 29u) >> 8;  // B, G, R
                ++count;
            }
            sums[block_row + static_cast<size_t>(block)] += sum;
            counts[block_row + static_cast<size_t>(block)] += count;
        }
    }
    signature.brightness.resize(blocks);
    for (size_t i = 0; i < blocks; ++i) {
        signature.brightness[i] =
            counts[i] == 0 ? 0 : static_cast<double>(sums[i]) / static_cast<double>(counts[i]);
    }
    return signature;
}

double ChangedShare(const Signature& a, const Signature& b)
{
    if (!SameGrid(a, b)) {
        return 1;
    }
    size_t changed = 0;
    for (size_t i = 0; i < a.hashes.size(); ++i) {
        changed += a.hashes[i] != b.hashes[i] ? 1 : 0;
    }
    return static_cast<double>(changed) / static_cast<double>(a.hashes.size());
}

int ChangedBlocks(const Signature& a, const Signature& b, double levels)
{
    if (!SameGrid(a, b)) {
        return static_cast<int>(std::max(a.brightness.size(), b.brightness.size()));
    }
    int changed = 0;
    for (size_t i = 0; i < a.brightness.size(); ++i) {
        changed += std::abs(a.brightness[i] - b.brightness[i]) > levels ? 1 : 0;
    }
    return changed;
}

bool IsSame(const Signature& a, const Signature& b, const Thresholds& thresholds)
{
    return ChangedShare(a, b) <= thresholds.same_share;
}

bool IsOtherPage(const Signature& a, const Signature& b, const Thresholds& thresholds)
{
    return ChangedBlocks(a, b, thresholds.page_levels) >= thresholds.page_blocks;
}

QRect ChangedCells(const Signature& a, const Signature& b)
{
    if (!SameGrid(a, b)) {
        return {};
    }
    QRect box;
    for (int row = 0; row < a.rows; ++row) {
        for (int column = 0; column < a.columns; ++column) {
            const size_t i = static_cast<size_t>(row) * static_cast<size_t>(a.columns) +
                             static_cast<size_t>(column);
            if (a.hashes[i] != b.hashes[i]) {
                const int left = column * kCellPixels;
                const int top = row * kCellPixels;
                box = box.united(QRect(left, top, std::min(kCellPixels, a.width - left),
                                       std::min(kCellPixels, a.height - top)));
            }
        }
    }
    return box;
}

// ---------------------------------------------------------------------------
// Waiting for a viewer to finish drawing

ScreenWatch::ScreenWatch(Signature before, Thresholds thresholds, WatchSettings settings)
    : before_(std::move(before)), thresholds_(thresholds), settings_(settings)
{
}

void ScreenWatch::Add(qint64 ms, Signature signature)
{
    if (ms < 0 && frames_.isEmpty()) {
        before_ = std::move(signature);  // drawn just before the action
        return;
    }
    frames_.append(
        {std::max<qint64>(ms, frames_.isEmpty() ? 0 : frames_.last().ms), std::move(signature)});
    if (anchor_ < 0 ||
        !IsSame(frames_.at(anchor_).signature, frames_.last().signature, thresholds_)) {
        anchor_ = frames_.size() - 1;
    }
}

bool ScreenWatch::HasChanged() const
{
    return !frames_.isEmpty() && !IsSame(frames_.last().signature, before_, thresholds_);
}

bool ScreenWatch::IsSettled(qint64 now_ms) const
{
    if (!HasChanged()) {
        return false;
    }
    if (settings_.needs_other_page &&
        !IsOtherPage(frames_.last().signature, before_, thresholds_)) {
        return false;
    }
    return now_ms - frames_.at(anchor_).ms >= settings_.quiet_ms;
}

bool ScreenWatch::IsFinished(qint64 now_ms, bool ready) const
{
    return now_ms >= settings_.timeout_ms || (ready && IsSettled(now_ms));
}

WatchResult ScreenWatch::Result(qint64 now_ms, bool ready) const
{
    WatchResult result;
    result.frames = static_cast<int>(frames_.size());
    result.last = frames_.isEmpty() ? before_ : frames_.last().signature;
    if (anchor_ >= 0) {
        result.changed_ms = frames_.at(anchor_).ms;
    }
    result.changed_share = ChangedShare(result.last, before_);
    for (const Frame& frame : frames_) {
        result.frame_changes.append({frame.ms, ChangedShare(frame.signature, result.last)});
    }
    result.changed_blocks = ChangedBlocks(result.last, before_, thresholds_.page_levels);
    for (qsizetype i = 1; i < frames_.size(); ++i) {
        if (frames_.at(i).ms >= now_ms - 1000) {
            result.changing = result.changing.united(
                ChangedCells(frames_.at(i - 1).signature, frames_.at(i).signature));
        }
    }
    qsizetype first_change = -1;
    for (qsizetype i = 0; i < frames_.size(); ++i) {
        if (!IsSame(frames_.at(i).signature, before_, thresholds_)) {
            first_change = i;
            result.first_change_ms = frames_.at(i).ms;
            break;
        }
    }
    if (!ready || !IsSettled(now_ms)) {
        result.outcome =
            first_change < 0 ? WatchResult::Outcome::NoChange : WatchResult::Outcome::TimedOut;
        return result;
    }
    // Drawn: from the first frame after which the screen stays as it ends.
    qsizetype done = frames_.size() - 1;
    while (done > first_change &&
           IsSame(frames_.at(done - 1).signature, result.last, thresholds_)) {
        --done;
    }
    result.outcome = WatchResult::Outcome::Done;
    result.done_ms = frames_.at(done).ms;
    return result;
}

QString DescribeBox(const QRect& box, int width, int height)
{
    if (box.isEmpty() || width <= 0 || height <= 0) {
        return QStringLiteral("nowhere");
    }
    return QStringLiteral("x %1-%2 %, y %3-%4 %")
        .arg(box.left() * 100 / width)
        .arg((box.right() + 1) * 100 / width)
        .arg(box.top() * 100 / height)
        .arg((box.bottom() + 1) * 100 / height);
}

QString DescribeFailure(const WatchResult& result)
{
    QString text;
    switch (result.outcome) {
        case WatchResult::Outcome::Done:
            return QStringLiteral("drawn in %1 ms").arg(result.done_ms);
        case WatchResult::Outcome::NoChange:
            text = QStringLiteral("nothing changed");
            break;
        case WatchResult::Outcome::TimedOut:
            text = QStringLiteral("the last change at %1 ms (%2 frames)")
                       .arg(result.changed_ms)
                       .arg(result.frames);
            break;
    }
    text += QStringLiteral("; the end against before: %1 % of the cells, %2 blocks")
                .arg(qRound(result.changed_share * 100))
                .arg(result.changed_blocks);
    if (!result.changing.isEmpty() && result.last.width > 0 && result.last.height > 0) {
        text += QStringLiteral("; changing in the last second at ") +
                DescribeBox(result.changing, result.last.width, result.last.height);
    }
    return text;
}

QString DescribeFrames(const WatchResult& result)
{
    QStringList frames;
    for (const auto& [ms, share] : result.frame_changes) {
        frames << QStringLiteral("%1:%2").arg(ms).arg(qRound(share * 100));
    }
    return frames.join(QLatin1Char(' '));
}

PageCounter::PageCounter(Signature first, Thresholds thresholds)
    : current_(std::move(first)), thresholds_(thresholds)
{
}

void PageCounter::Add(const Signature& signature)
{
    if (IsOtherPage(signature, current_, thresholds_)) {
        ++count_;
        current_ = signature;
    }
}

void PageTable::Add(Signature signature)
{
    pages_.append(std::move(signature));
}

std::optional<int> PageTable::Find(const Signature& signature, const Thresholds& thresholds) const
{
    std::optional<int> found;
    double fewest = 2;
    for (qsizetype i = 0; i < pages_.size(); ++i) {
        const double share = ChangedShare(pages_.at(i), signature);
        if (share <= thresholds.same_page_share && share < fewest) {
            found = static_cast<int>(i);
            fewest = share;
        }
    }
    return found;
}

std::optional<int> PageFromTitle(const QString& title)
{
    static const QRegularExpression page(QStringLiteral("\\[(\\d+)(?:,\\d+)?/\\d+\\]"));
    const QRegularExpressionMatch match = page.match(title);
    if (!match.hasMatch()) {
        return std::nullopt;
    }
    return match.captured(1).toInt();
}

// ---------------------------------------------------------------------------
// Statistics

Stats StatsOf(QList<double> values)
{
    Stats stats;
    stats.count = static_cast<int>(values.size());
    if (values.isEmpty()) {
        return stats;
    }
    std::sort(values.begin(), values.end());
    const qsizetype count = values.size();
    stats.median = count % 2 != 0 ? values.at(count / 2)
                                  : (values.at(count / 2 - 1) + values.at(count / 2)) / 2;
    const qsizetype rank = (9 * count + 9) / 10;  // ceil(0.9 * count), from 1
    stats.p90 = values.at(rank - 1);
    stats.minimum = values.first();
    stats.maximum = values.last();
    return stats;
}

// ---------------------------------------------------------------------------
// Holding a key

int RepeatDelayMs(int setting)
{
    return 250 * (std::clamp(setting, 0, 3) + 1);
}

double RepeatIntervalMs(int setting)
{
    const double per_second = 2.5 + std::clamp(setting, 0, 31) * (30.0 - 2.5) / 31.0;
    return 1000.0 / per_second;
}

QList<qint64> RepeatTimes(int delay_ms, double interval_ms, int duration_ms)
{
    QList<qint64> times;
    if (duration_ms <= 0) {
        return times;
    }
    times.append(0);
    if (interval_ms <= 0) {
        return times;
    }
    for (double at = delay_ms; at < duration_ms; at += interval_ms) {
        times.append(std::llround(at));
    }
    return times;
}

// ---------------------------------------------------------------------------
// The viewers' settings

QByteArray WithIniValue(const QByteArray& file, const QString& section, const QString& key,
                        const QString& value)
{
    enum class Encoding { Utf16, Utf8WithMark, Utf8 };
    Encoding encoding = Encoding::Utf8;
    QString text;
    if (file.startsWith("\xFF\xFE")) {
        encoding = Encoding::Utf16;
        text = QString::fromUtf16(reinterpret_cast<const char16_t*>(file.constData() + 2),
                                  (file.size() - 2) / 2);
    } else if (file.startsWith("\xEF\xBB\xBF")) {
        encoding = Encoding::Utf8WithMark;
        text = QString::fromUtf8(file.mid(3));
    } else {
        text = QString::fromUtf8(file);
    }
    const QString end_of_line =
        text.contains(QLatin1String("\r\n")) ? QStringLiteral("\r\n") : QStringLiteral("\n");
    QStringList lines = text.split(end_of_line);
    const QString header = QLatin1Char('[') + section + QLatin1Char(']');

    qsizetype start = -1;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        if (lines.at(i).trimmed().compare(header, Qt::CaseInsensitive) == 0) {
            start = i;
            break;
        }
    }
    const QString entry = key + QLatin1Char('=') + value;
    if (start < 0) {
        // At the end; before the empty piece a final line break leaves.
        const qsizetype at =
            !lines.isEmpty() && lines.last().isEmpty() ? lines.size() - 1 : lines.size();
        lines.insert(at, header);
        lines.insert(at + 1, entry);
    } else {
        qsizetype end = start + 1;
        while (end < lines.size() && !lines.at(end).trimmed().startsWith(QLatin1Char('['))) {
            ++end;
        }
        bool found = false;
        for (qsizetype i = start + 1; i < end; ++i) {
            const QString& line = lines.at(i);
            const qsizetype equals = line.indexOf(QLatin1Char('='));
            if (equals <= 0 || line.trimmed().startsWith(QLatin1Char(';'))) {
                continue;
            }
            if (line.left(equals).trimmed().compare(key, Qt::CaseInsensitive) == 0) {
                // Kept as written: "Key=1" or "Key = 1".
                const bool spaced =
                    equals + 1 < line.size() && line.at(equals + 1) == QLatin1Char(' ');
                lines[i] =
                    line.left(equals + 1) + (spaced ? QStringLiteral(" ") : QString()) + value;
                found = true;
                break;
            }
        }
        if (!found) {
            qsizetype at = end;
            while (at - 1 > start && lines.at(at - 1).trimmed().isEmpty()) {
                --at;  // after the section's last line, before the empty ones
            }
            lines.insert(at, entry);
        }
    }

    const QString result = lines.join(end_of_line);
    switch (encoding) {
        case Encoding::Utf16: {
            QByteArray bytes("\xFF\xFE", 2);
            bytes.append(reinterpret_cast<const char*>(result.utf16()), result.size() * 2);
            return bytes;
        }
        case Encoding::Utf8WithMark:
            return QByteArray("\xEF\xBB\xBF") + result.toUtf8();
        case Encoding::Utf8:
            break;
    }
    return result.toUtf8();
}

QByteArray IniFromValues(const QString& section, const QList<std::pair<QString, QString>>& values)
{
    QStringList lines{QLatin1Char('[') + section + QLatin1Char(']')};
    for (const auto& [name, value] : values) {
        lines << name + QStringLiteral(" = ") + value;
    }
    const QString text = lines.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
    QByteArray bytes("\xFF\xFE", 2);
    bytes.append(reinterpret_cast<const char*>(text.utf16()), text.size() * 2);
    return bytes;
}

QByteArray WithJsonValue(const QByteArray& file, const QString& dotted_key, const QString& value)
{
    const QJsonObject root = QJsonDocument::fromJson(file).object();  // broken: empty
    const QStringList parts = dotted_key.split(QLatin1Char('.'));
    return QJsonDocument(SetDotted(root, parts, 0, value)).toJson(QJsonDocument::Indented);
}

// ---------------------------------------------------------------------------
// Options

QString NameOf(Viewer viewer)
{
    switch (viewer) {
        case Viewer::Tsuzuku:
            return QStringLiteral("Tsuzuku");
        case Viewer::MangaMeeya:
            return QStringLiteral("MangaMeeyaCE");
        case Viewer::Honeyview:
            return QStringLiteral("Honeyview");
    }
    return {};
}

QString NameOf(Data data)
{
    return data == Data::Folder ? QStringLiteral("folder") : QStringLiteral("zip");
}

QString NameOf(Test test)
{
    for (const TestInfo& info : kTests) {
        if (info.test == test) {
            return QLatin1String(info.name);
        }
    }
    return {};
}

QString Usage()
{
    return QStringLiteral(
        "Usage: tsuzuku-viewer-bench --data <test folder> [options]\n"
        "\n"
        "Compares how fast Tsuzuku, MangaMeeyaCE and Honeyview show the pages of the\n"
        "same test data (docs/milestones/M19.5-quality.md). It starts each viewer on\n"
        "this computer's screen, presses its keys and watches the screen (Desktop\n"
        "Duplication) to see when each page has been drawn; the frames are compared in\n"
        "memory and not saved. The viewers run from copies in the work folder, so\n"
        "their own folders and settings stay as they are.\n"
        "\n"
        "It needs the screen and the keyboard for a while: do not use the mouse or the\n"
        "keyboard meanwhile. It stops when they are used.\n"
        "\n"
        "Data (scripts/make-test-folders.ps1): 1000-images (opened at 0001.jpg) and\n"
        "archive-pages.zip in the test folder.\n"
        "\n"
        "Tests, for each viewer and data:\n"
        "  open    start the viewer on the data until the first page is drawn\n"
        "  turn    the next page (Right) every 0.5 s, or once drawn if slower\n"
        "  hold    Right held down, as the keyboard repeats it\n"
        "  last    the last page (End) from the first (Home)\n"
        "  thumbs  start in the thumbnail mode on the folder (not Honeyview)\n"
        "\n"
        "Options:\n"
        "  --data <folder>        the test folder (required)\n"
        "  --tsuzuku <folder>     tsuzuku.exe's folder (default: this tool's)\n"
        "  --mangameeya <folder>  MangaMeeyaCE.exe's folder (not measured without it)\n"
        "  --honeyview <folder>   Honeyview's folder: the Portable one (with\n"
        "                         App\\Honeyview) or the installed one; again for another\n"
        "                         version (not measured without it)\n"
        "  --work <folder>        the copies and the results (default:\n"
        "                         ..\\scratch\\viewer-bench from this tool's folder)\n"
        "  --tests <a,b,...>      the tests to run (default: all)\n"
        "  --turns <n>            pages to turn (100)\n"
        "  --repeat <n>           runs of open, last and thumbs (5)\n"
        "  --holds <n>            runs of hold (3)\n"
        "  --hold-s <n>           seconds to hold the key (3: within the pages turned)\n"
        "  --start-s <n>          seconds to wait before starting (10)\n"
        "  --quick                fewer runs, to try it: 20 pages, 2 runs, 1 hold of 1 s\n"
        "  --prepare-only         make the copies and stop\n"
        "  --verbose-log          Tsuzuku writes its debug log (--verbose): the steps of\n"
        "                         its start and each page's time, in its copy's\n"
        "                         data\\logs\n"
        "  --help                 this text\n"
        "\n"
        "The results are in the work folder's results\\<date-time>: summary.txt and\n"
        "results.json (each run's numbers).\n"
        "\n"
        "Exit code: 0 done, 1 some tests failed, 2 wrong arguments, 3 could not run,\n"
        "4 stopped (the mouse or the keyboard was used).\n");
}

std::optional<Options> ParseArguments(const QStringList& arguments, QString* error)
{
    Options options;
    bool quick = false;
    std::optional<int> turns;
    std::optional<int> repeat;
    std::optional<int> holds;
    std::optional<int> hold_s;
    for (qsizetype i = 0; i < arguments.size(); ++i) {
        const QString& argument = arguments.at(i);
        if (argument == QLatin1String("--help")) {
            options.help = true;
            return options;
        }
        if (argument == QLatin1String("--quick")) {
            quick = true;
            continue;
        }
        if (argument == QLatin1String("--prepare-only")) {
            options.prepare_only = true;
            continue;
        }
        if (argument == QLatin1String("--verbose-log")) {
            options.verbose_log = true;
            continue;
        }
        static const QStringList with_value{
            QStringLiteral("--data"),       QStringLiteral("--tsuzuku"),
            QStringLiteral("--mangameeya"), QStringLiteral("--honeyview"),
            QStringLiteral("--work"),       QStringLiteral("--tests"),
            QStringLiteral("--turns"),      QStringLiteral("--repeat"),
            QStringLiteral("--holds"),      QStringLiteral("--hold-s"),
            QStringLiteral("--start-s")};
        if (!with_value.contains(argument)) {
            *error = argument.startsWith(QLatin1String("--"))
                         ? QStringLiteral("unknown option %1").arg(argument)
                         : QStringLiteral("unexpected argument %1").arg(argument);
            return std::nullopt;
        }
        if (i + 1 >= arguments.size()) {
            *error = QStringLiteral("%1 needs a value").arg(argument);
            return std::nullopt;
        }
        const QString value = arguments.at(++i);
        if (argument == QLatin1String("--data")) {
            options.data = value;
        } else if (argument == QLatin1String("--tsuzuku")) {
            options.tsuzuku = value;
        } else if (argument == QLatin1String("--mangameeya")) {
            options.mangameeya = value;
        } else if (argument == QLatin1String("--honeyview")) {
            options.honeyview.append(value);
        } else if (argument == QLatin1String("--work")) {
            options.work = value;
        } else if (argument == QLatin1String("--tests")) {
            options.tests.clear();
            for (const QString& name : value.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
                const auto info = std::find_if(
                    std::begin(kTests), std::end(kTests), [&name](const TestInfo& test) {
                        return name.trimmed() == QLatin1String(test.name);
                    });
                if (info == std::end(kTests)) {
                    *error = QStringLiteral("unknown test %1 (open, turn, hold, last, thumbs)")
                                 .arg(name);
                    return std::nullopt;
                }
                if (!options.tests.contains(info->test)) {
                    options.tests.append(info->test);
                }
            }
            if (options.tests.isEmpty()) {
                *error = QStringLiteral("--tests needs at least one test");
                return std::nullopt;
            }
        } else {
            const int minimum = argument == QLatin1String("--start-s") ? 0 : 1;
            const std::optional<int> number = ToNumber(value, minimum);
            if (!number) {
                *error = QStringLiteral("%1 takes a whole number of at least %2, not %3")
                             .arg(argument)
                             .arg(minimum)
                             .arg(value);
                return std::nullopt;
            }
            if (argument == QLatin1String("--turns")) {
                turns = number;
            } else if (argument == QLatin1String("--repeat")) {
                repeat = number;
            } else if (argument == QLatin1String("--holds")) {
                holds = number;
            } else if (argument == QLatin1String("--hold-s")) {
                hold_s = number;
            } else {
                options.start_s = *number;
            }
        }
    }
    if (options.data.isEmpty()) {
        *error = QStringLiteral("--data <test folder> is needed");
        return std::nullopt;
    }
    if (options.tests.isEmpty()) {
        for (const TestInfo& info : kTests) {
            options.tests.append(info.test);
        }
    }
    if (quick) {
        options.turns = 20;
        options.repeat = 2;
        options.holds = 1;
        options.hold_s = 1;
    }
    options.turns = turns.value_or(options.turns);
    options.repeat = repeat.value_or(options.repeat);
    options.holds = holds.value_or(options.holds);
    options.hold_s = hold_s.value_or(options.hold_s);
    return options;
}

int EstimatedMinutes(const Options& options, int viewers)
{
    double seconds = 0;
    const int runs = options.repeat + 1;  // and a first run to warm up
    for (const Test test : options.tests) {
        switch (test) {
            case Test::Open:
                seconds += 2.0 * viewers * runs * 5;
                break;
            case Test::Turn:
                seconds += 2.0 * viewers * (options.turns * 0.7 + 15);
                break;
            case Test::Hold:
                seconds += 2.0 * viewers * options.holds * (options.hold_s + 5);
                break;
            case Test::Last:
                seconds += 2.0 * viewers * options.repeat * 4;
                break;
            case Test::Thumbnails:
                seconds += std::min(viewers, 2) * runs * 8;
                break;
        }
    }
    return std::max(1, static_cast<int>(std::ceil(seconds / 60)));
}

// ---------------------------------------------------------------------------
// The report

QString NameOf(const Measurement& measurement)
{
    return measurement.name.isEmpty() ? NameOf(measurement.viewer) : measurement.name;
}

QStringList FormatSummary(const QList<Measurement>& measurements)
{
    const QString row = QStringLiteral("%1 %2 %3 %4  %5  %6  %7");
    QStringList lines;
    lines << row.arg(QStringLiteral("Viewer"), -16)
                 .arg(QStringLiteral("Data"), -6)
                 .arg(QStringLiteral("Test"), -6)
                 .arg(QStringLiteral("Runs"), 4)
                 .arg(QStringLiteral("First change ms"), -15)
                 .arg(QStringLiteral("Drawn ms"), -15)
                 .arg(QStringLiteral("Other"));
    lines << row.arg(QString(), -16)
                 .arg(QString(), -6)
                 .arg(QString(), -6)
                 .arg(QString(), 4)
                 .arg(QStringLiteral("median   p90"), -15)
                 .arg(QStringLiteral("median   p90"), -15)
                 .arg(QString())
                 .trimmed()
                 .prepend(QString(16 + 1 + 6 + 1 + 6 + 1 + 4 + 2, QLatin1Char(' ')));
    QStringList notes;
    for (const Measurement& measurement : measurements) {
        const Stats first = StatsOf(measurement.first_ms);
        const Stats done = StatsOf(measurement.done_ms);
        const int runs =
            static_cast<int>(std::max({measurement.done_ms.size(), measurement.first_ms.size(),
                                       measurement.pages.size()})) +
            measurement.failures;
        const auto pair = [](const Stats& stats) {
            return stats.count == 0
                       ? QStringLiteral("%1").arg(QStringLiteral("-"), -15)
                       : QStringLiteral("%1 %2   ").arg(Ms(stats.median, 6)).arg(Ms(stats.p90, 5));
        };
        QStringList other;
        if (measurement.test == Test::Hold && !measurement.pages.isEmpty()) {
            QList<double> pages;
            for (const int count : measurement.pages) {
                pages.append(count);
            }
            QList<double> advanced;
            for (const int count : measurement.advanced) {
                if (count >= 0) {
                    advanced.append(count);
                }
            }
            other << QStringLiteral("went on %1 pages for %2 key-downs, showed %3")
                         .arg(advanced.isEmpty() ? QStringLiteral("?")
                                                 : Ms(StatsOf(advanced).median, 0))
                         .arg(measurement.key_downs)
                         .arg(Ms(StatsOf(pages).median, 0));
            if (!measurement.after_ms.isEmpty()) {
                other << QStringLiteral("settled %1 ms after letting go")
                             .arg(Ms(StatsOf(measurement.after_ms).median, 0));
            }
        }
        if (measurement.peak_commit_mb >= 0) {
            other << QStringLiteral(
                         "MiB committed: %1 at most, %2 after turning; working set: "
                         "%3, %4")
                         .arg(Mib(measurement.peak_commit_mb), Mib(measurement.end_commit_mb),
                              Mib(measurement.peak_working_set_mb),
                              Mib(measurement.end_working_set_mb));
        }
        if (measurement.failures > 0) {
            other << QStringLiteral("%1 of %2 runs did not finish")
                         .arg(measurement.failures)
                         .arg(runs);
        }
        lines << row.arg(NameOf(measurement), -16)
                     .arg(NameOf(measurement.data), -6)
                     .arg(NameOf(measurement.test), -6)
                     .arg(runs, 4)
                     .arg(pair(first))
                     .arg(pair(done))
                     .arg(other.join(QStringLiteral("; ")))
                     .trimmed();
        QStringList seen;
        for (const QString& note : measurement.notes) {
            if (seen.contains(note)) {
                continue;
            }
            seen << note;
            const qsizetype times = measurement.notes.count(note);
            notes << QStringLiteral("%1 %2 %3: %4%5")
                         .arg(NameOf(measurement), NameOf(measurement.data),
                              NameOf(measurement.test), note,
                              times > 1 ? QStringLiteral(" (%1 times)").arg(times) : QString());
        }
    }
    if (!notes.isEmpty()) {
        lines << QString() << QStringLiteral("Notes:") << notes;
    }
    return lines;
}

QJsonObject ToJson(const QList<Measurement>& measurements, const QJsonObject& environment)
{
    QJsonArray array;
    for (const Measurement& measurement : measurements) {
        QJsonArray pages;
        for (const int count : measurement.pages) {
            pages.append(count);
        }
        QJsonObject object{
            {QStringLiteral("viewer"), NameOf(measurement)},
            {QStringLiteral("data"), NameOf(measurement.data)},
            {QStringLiteral("test"), NameOf(measurement.test)},
            {QStringLiteral("first_ms"), ToArray(measurement.first_ms)},
            {QStringLiteral("done_ms"), ToArray(measurement.done_ms)},
            {QStringLiteral("first"), StatsJson(StatsOf(measurement.first_ms))},
            {QStringLiteral("done"), StatsJson(StatsOf(measurement.done_ms))},
            {QStringLiteral("failures"), measurement.failures},
            {QStringLiteral("notes"), QJsonArray::fromStringList(measurement.notes)},
        };
        if (measurement.test == Test::Hold) {
            object.insert(QStringLiteral("pages"), pages);
            QJsonArray advanced;
            for (const int count : measurement.advanced) {
                advanced.append(count);
            }
            object.insert(QStringLiteral("advanced"), advanced);
            object.insert(QStringLiteral("after_ms"), ToArray(measurement.after_ms));
            object.insert(QStringLiteral("key_downs"), measurement.key_downs);
        }
        if (!measurement.titles.isEmpty()) {
            object.insert(QStringLiteral("titles"), QJsonArray::fromStringList(measurement.titles));
        }
        if (!measurement.frames.isEmpty()) {
            object.insert(QStringLiteral("frames"), QJsonArray::fromStringList(measurement.frames));
        }
        if (measurement.peak_commit_mb >= 0) {
            object.insert(QStringLiteral("memory_mib"),
                          QJsonObject{
                              {QStringLiteral("peak_commit"), measurement.peak_commit_mb},
                              {QStringLiteral("peak_working_set"), measurement.peak_working_set_mb},
                              {QStringLiteral("end_commit"), measurement.end_commit_mb},
                              {QStringLiteral("end_working_set"), measurement.end_working_set_mb},
                          });
        }
        array.append(object);
    }
    return {{QStringLiteral("environment"), environment}, {QStringLiteral("measurements"), array}};
}

}  // namespace tsuzuku::viewer_bench
