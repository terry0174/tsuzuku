#include "archive/FilenameDecoder.h"

#include <QtGlobal>

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <optional>
#include <utility>

#include "diagnostics/LogCategories.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <iconv.h>

#include <atomic>
#include <cstdint>
#endif

namespace tsuzuku {

namespace {

// What a character costs a guess (Detect()): characters that file names
// hardly ever have cost a lot, rarely used ones a little.
constexpr int kInvalidCost = 10;       // bytes that cannot be decoded
constexpr int kPrivateUseCost = 5;     // user-defined areas: no real text
constexpr int kControlCost = 5;        // control characters
constexpr int kHalfwidthKanaCost = 3;  // Big5 and GBK read as Shift-JIS give many
constexpr int kRareCost = 1;           // outside the common characters of the encoding

// Detecting from more names would not change the result, only take longer.
constexpr qsizetype kMaxNamesToDetect = 1000;

int CostOf(char32_t c)
{
    if (c == 0xFFFD) {
        return kInvalidCost;
    }
    if (c >= 0xE000 && c <= 0xF8FF) {
        return kPrivateUseCost;
    }
    if (c >= 0xFF61 && c <= 0xFF9F) {
        return kHalfwidthKanaCost;
    }
    if (c < 0x20 || (c >= 0x7F && c < 0xA0)) {
        return kControlCost;
    }
    return 0;
}

bool IsLeadByte(FilenameDecoder::Encoding encoding, uchar byte)
{
    switch (encoding) {
        case FilenameDecoder::Encoding::ShiftJis:
            return (byte >= 0x81 && byte <= 0x9F) || (byte >= 0xE0 && byte <= 0xFC);
        case FilenameDecoder::Encoding::Big5:
        case FilenameDecoder::Encoding::Gbk:
        case FilenameDecoder::Encoding::EucKr:
            return byte >= 0x81 && byte <= 0xFE;
        case FilenameDecoder::Encoding::Utf8:
            break;
    }
    return false;
}

bool IsTrailByte(FilenameDecoder::Encoding encoding, uchar byte)
{
    switch (encoding) {
        case FilenameDecoder::Encoding::ShiftJis:
            return (byte >= 0x40 && byte <= 0x7E) || (byte >= 0x80 && byte <= 0xFC);
        case FilenameDecoder::Encoding::Big5:
            return (byte >= 0x40 && byte <= 0x7E) || (byte >= 0xA1 && byte <= 0xFE);
        case FilenameDecoder::Encoding::Gbk:
            return (byte >= 0x40 && byte <= 0x7E) || (byte >= 0x80 && byte <= 0xFE);
        case FilenameDecoder::Encoding::EucKr:  // with Windows' extension
            return (byte >= 0x41 && byte <= 0x5A) || (byte >= 0x61 && byte <= 0x7A) ||
                   (byte >= 0x81 && byte <= 0xFE);
        case FilenameDecoder::Encoding::Utf8:
            break;
    }
    return false;
}

// Whether a double-byte character is among the commonly used ones of the
// encoding, from the layout of its standard: punctuation, kana and the first
// level of kanji in Shift-JIS (JIS X 0208), punctuation and the frequently
// used characters in Big5, punctuation and the first level of hanzi in GBK
// (GB 2312), symbols and the Hangul syllables of EUC-KR (KS X 1001; not its
// hanja, nor Windows' extension of rarer syllables). Text read in a wrong
// encoding lands mostly elsewhere.
bool IsCommon(FilenameDecoder::Encoding encoding, uint code)
{
    switch (encoding) {
        case FilenameDecoder::Encoding::ShiftJis:
            return (code >= 0x8140 && code <= 0x84BE) || (code >= 0x889F && code <= 0x9872);
        case FilenameDecoder::Encoding::Big5:
            return (code >= 0xA140 && code <= 0xA3BF) || (code >= 0xA440 && code <= 0xC67E);
        case FilenameDecoder::Encoding::Gbk:
            if ((code & 0xFF) < 0xA1) {
                return false;  // the extensions of GBK beyond GB 2312
            }
            return (code >= 0xA1A1 && code <= 0xA3FE) || (code >= 0xB0A1 && code <= 0xD7F9);
        case FilenameDecoder::Encoding::EucKr:
            if ((code & 0xFF) < 0xA1) {
                return false;  // Windows' extension beyond KS X 1001
            }
            return (code >= 0xA1A1 && code <= 0xACFE) || (code >= 0xB0A1 && code <= 0xC8FE);
        case FilenameDecoder::Encoding::Utf8:
            break;
    }
    return true;
}

// The bytes of the character at raw[i]: 2 for a lead byte with a trail
// byte, 0 for a lead byte without one (it cannot be decoded), 1 otherwise.
// Single bytes that an encoding may lack (0x80, 0xA0 and 0xFD-0xFF in
// Shift-JIS) are left to the converter.
qsizetype CharacterLength(FilenameDecoder::Encoding encoding, QByteArrayView raw, qsizetype i)
{
    if (!IsLeadByte(encoding, static_cast<uchar>(raw[i]))) {
        return 1;
    }
    return i + 1 < raw.size() && IsTrailByte(encoding, static_cast<uchar>(raw[i + 1])) ? 2 : 0;
}

// The double-byte characters of raw outside the common ones of encoding.
int CountRare(QByteArrayView raw, FilenameDecoder::Encoding encoding)
{
    int rare = 0;
    for (qsizetype i = 0; i < raw.size(); ++i) {
        const auto lead = static_cast<uchar>(raw[i]);
        if (!IsLeadByte(encoding, lead) || i + 1 >= raw.size()) {
            continue;
        }
        const auto trail = static_cast<uchar>(raw[i + 1]);
        if (!IsTrailByte(encoding, trail)) {
            continue;  // not a character: its cost is the replacement's
        }
        if (!IsCommon(encoding, (uint(lead) << 8) | trail)) {
            ++rare;
        }
        ++i;
    }
    return rare;
}

// ETen's extension of Big5 before the kana (C6A1-C6E6): circled and
// parenthesized numbers, small Roman numerals, radicals and Japanese marks,
// the long vowel mark of katakana (C6E3) among them, as the WHATWG Encoding
// Standard's index of Big5 gives them (docs/milestones/M33.5-bug-fixes.md).
constexpr std::array<char16_t, 70> kBig5EtenSymbols{
    0x2460, 0x2461, 0x2462, 0x2463, 0x2464, 0x2465, 0x2466, 0x2467, 0x2468, 0x2469, 0x2474, 0x2475,
    0x2476, 0x2477, 0x2478, 0x2479, 0x247A, 0x247B, 0x247C, 0x247D, 0x2170, 0x2171, 0x2172, 0x2173,
    0x2174, 0x2175, 0x2176, 0x2177, 0x2178, 0x2179, 0x4E36, 0x4E3F, 0x4E85, 0x4EA0, 0x5182, 0x5196,
    0x51AB, 0x52F9, 0x5338, 0x5369, 0x53B6, 0x590A, 0x5B80, 0x5DDB, 0x2F33, 0x5E7F, 0x5EF4, 0x5F50,
    0x5F61, 0x6534, 0x65E0, 0x7592, 0x7676, 0x8FB5, 0x96B6, 0x00A8, 0x02C6, 0x30FD, 0x30FE, 0x309D,
    0x309E, 0x3003, 0x4EDD, 0x3005, 0x3006, 0x3007, 0x30FC, 0xFF3B, 0xFF3D, 0x273D,
};

// ETen's extension of Big5 up to the kana (C6A1-C7F2: the symbols above,
// then hiragana, then katakana from C77B), which Windows' code page 950 gives
// as characters of the private use area and glibc not at all: the characters
// on every system (docs/milestones/M31-bug-fixes.md, M33.5-bug-fixes.md).
std::optional<char16_t> Big5EtenCharacter(uchar lead, uchar trail)
{
    const bool low = trail >= 0x40 && trail <= 0x7E;
    const bool high = trail >= 0xA1 && trail <= 0xFE;
    if (lead < 0xA1 || (!low && !high)) {
        return std::nullopt;
    }
    // Its place in the code space, 157 codes a lead byte.
    const int index = (lead - 0xA1) * 157 + (low ? trail - 0x40 : trail - 0xA1 + 63);
    constexpr int kSymbols = (0xC6 - 0xA1) * 157 + (0xA1 - 0xA1 + 63);  // C6A1
    constexpr int kHiragana = kSymbols + int(kBig5EtenSymbols.size());  // C6E7
    constexpr int kKatakana = kHiragana + 83;                           // C77B
    if (index >= kSymbols && index < kHiragana) {
        return kBig5EtenSymbols[static_cast<std::size_t>(index - kSymbols)];
    }
    if (index >= kHiragana && index < kKatakana) {
        return static_cast<char16_t>(0x3041 + index - kHiragana);
    }
    if (index >= kKatakana && index < kKatakana + 86) {
        return static_cast<char16_t>(0x30A1 + index - kKatakana);
    }
    return std::nullopt;
}

// GBK's characters that Windows' code page 936 gives from the private use
// area, though GB18030 gives them real ones (glibc's GB18030 2.39): the euro
// sign (A2E3), the vertical forms of punctuation, ḿ and ǹ, the
// ideographic description characters, the radicals and characters of
// FE50-FEA0. Generated from the two systems' tables; glibc's GBK has none of
// them (docs/milestones/M31-bug-fixes.md, code review).
constexpr std::array<std::pair<quint16, char16_t>, 100> kGbkPrivateUseCharacters = {{
    {0xA2E3, 0x20AC}, {0xA6D9, 0xFE10}, {0xA6DA, 0xFE12}, {0xA6DB, 0xFE11}, {0xA6DC, 0xFE13},
    {0xA6DD, 0xFE14}, {0xA6DE, 0xFE15}, {0xA6DF, 0xFE16}, {0xA6EC, 0xFE17}, {0xA6ED, 0xFE18},
    {0xA6F3, 0xFE19}, {0xA8BC, 0x1E3F}, {0xA8BF, 0x01F9}, {0xA989, 0x303E}, {0xA98A, 0x2FF0},
    {0xA98B, 0x2FF1}, {0xA98C, 0x2FF2}, {0xA98D, 0x2FF3}, {0xA98E, 0x2FF4}, {0xA98F, 0x2FF5},
    {0xA990, 0x2FF6}, {0xA991, 0x2FF7}, {0xA992, 0x2FF8}, {0xA993, 0x2FF9}, {0xA994, 0x2FFA},
    {0xA995, 0x2FFB}, {0xFE50, 0x2E81}, {0xFE54, 0x2E84}, {0xFE55, 0x3473}, {0xFE56, 0x3447},
    {0xFE57, 0x2E88}, {0xFE58, 0x2E8B}, {0xFE59, 0x9FB4}, {0xFE5A, 0x359E}, {0xFE5B, 0x361A},
    {0xFE5C, 0x360E}, {0xFE5D, 0x2E8C}, {0xFE5E, 0x2E97}, {0xFE5F, 0x396E}, {0xFE60, 0x3918},
    {0xFE61, 0x9FB5}, {0xFE62, 0x39CF}, {0xFE63, 0x39DF}, {0xFE64, 0x3A73}, {0xFE65, 0x39D0},
    {0xFE66, 0x9FB6}, {0xFE67, 0x9FB7}, {0xFE68, 0x3B4E}, {0xFE69, 0x3C6E}, {0xFE6A, 0x3CE0},
    {0xFE6B, 0x2EA7}, {0xFE6D, 0x9FB8}, {0xFE6E, 0x2EAA}, {0xFE6F, 0x4056}, {0xFE70, 0x415F},
    {0xFE71, 0x2EAE}, {0xFE72, 0x4337}, {0xFE73, 0x2EB3}, {0xFE74, 0x2EB6}, {0xFE75, 0x2EB7},
    {0xFE77, 0x43B1}, {0xFE78, 0x43AC}, {0xFE79, 0x2EBB}, {0xFE7A, 0x43DD}, {0xFE7B, 0x44D6},
    {0xFE7C, 0x4661}, {0xFE7D, 0x464C}, {0xFE7E, 0x9FB9}, {0xFE80, 0x4723}, {0xFE81, 0x4729},
    {0xFE82, 0x477C}, {0xFE83, 0x478D}, {0xFE84, 0x2ECA}, {0xFE85, 0x4947}, {0xFE86, 0x497A},
    {0xFE87, 0x497D}, {0xFE88, 0x4982}, {0xFE89, 0x4983}, {0xFE8A, 0x4985}, {0xFE8B, 0x4986},
    {0xFE8C, 0x499F}, {0xFE8D, 0x499B}, {0xFE8E, 0x49B7}, {0xFE8F, 0x49B6}, {0xFE90, 0x9FBA},
    {0xFE92, 0x4CA3}, {0xFE93, 0x4C9F}, {0xFE94, 0x4CA0}, {0xFE95, 0x4CA1}, {0xFE96, 0x4C77},
    {0xFE97, 0x4CA2}, {0xFE98, 0x4D13}, {0xFE99, 0x4D14}, {0xFE9A, 0x4D15}, {0xFE9B, 0x4D16},
    {0xFE9C, 0x4D17}, {0xFE9D, 0x4D18}, {0xFE9E, 0x4D19}, {0xFE9F, 0x4DAE}, {0xFEA0, 0x9FBB},
}};

// The real character of GBK's lead and trail bytes when Windows gives it
// from the private use area (kGbkPrivateUseCharacters); the same on every
// system.
std::optional<char16_t> GbkPrivateUseCharacter(uchar lead, uchar trail)
{
    const quint16 code = static_cast<quint16>((lead << 8) | trail);
    const auto at =
        std::lower_bound(kGbkPrivateUseCharacters.cbegin(), kGbkPrivateUseCharacters.cend(), code,
                         [](const std::pair<quint16, char16_t>& entry, quint16 value) {
                             return entry.first < value;
                         });
    if (at == kGbkPrivateUseCharacters.cend() || at->first != code) {
        return std::nullopt;
    }
    return at->second;
}

// Whether text has a character of the private use area: a user-defined
// character (EUDC), nothing to show (spec 4.3).
bool HasPrivateUse(QStringView text)
{
    return std::any_of(text.cbegin(), text.cend(),
                       [](QChar c) { return c.unicode() >= 0xE000 && c.unicode() <= 0xF8FF; });
}

// Decodes text from bytes as Qt does for UTF-8: anything invalid becomes
// U+FFFD.
QString DecodeUtf8(QByteArrayView raw, bool* complete)
{
    if (complete != nullptr) {
        *complete = FilenameDecoder::IsUtf8(raw);
    }
    return QString::fromUtf8(raw);
}

}  // namespace

#ifdef Q_OS_WIN

struct FilenameDecoder::Converter {};

namespace {

UINT CodePageOf(FilenameDecoder::Encoding encoding)
{
    switch (encoding) {
        case FilenameDecoder::Encoding::ShiftJis:
            return 932;
        case FilenameDecoder::Encoding::Big5:
            return 950;
        case FilenameDecoder::Encoding::Gbk:
            return 936;
        case FilenameDecoder::Encoding::EucKr:
            return 949;
        case FilenameDecoder::Encoding::Utf8:
            break;
    }
    return CP_UTF8;
}

// Converts bytes that must all be valid; false when some are not.
bool Convert(UINT code_page, QByteArrayView raw, QString* text)
{
    const int size = MultiByteToWideChar(code_page, MB_ERR_INVALID_CHARS, raw.data(),
                                         static_cast<int>(raw.size()), nullptr, 0);
    if (size <= 0) {
        return false;
    }
    text->resize(size);
    MultiByteToWideChar(code_page, MB_ERR_INVALID_CHARS, raw.data(), static_cast<int>(raw.size()),
                        reinterpret_cast<wchar_t*>(text->data()), size);
    return true;
}

}  // namespace

FilenameDecoder::FilenameDecoder(Encoding encoding) : encoding_(encoding) {}

FilenameDecoder::~FilenameDecoder() = default;

bool FilenameDecoder::IsAvailable(Encoding encoding)
{
    return encoding == Encoding::Utf8 || IsValidCodePage(CodePageOf(encoding)) != FALSE;
}

QString FilenameDecoder::Decode(QByteArrayView raw, bool* complete) const
{
    if (encoding_ == Encoding::Utf8) {
        return DecodeUtf8(raw, complete);
    }
    const UINT code_page = CodePageOf(encoding_);
    QString text;
    // At once, unless something comes out of the private use area: a
    // user-defined character, or Big5's kana (docs/milestones/
    // M31-bug-fixes.md).
    if (raw.isEmpty() || (Convert(code_page, raw, &text) && !HasPrivateUse(text))) {
        if (complete != nullptr) {
            *complete = true;
        }
        return text;
    }
    // Character by character, as on the other platforms: a lead byte with a
    // trail byte is one character, its two bytes U+FFFD when it cannot be
    // decoded or is a user-defined one; another byte that cannot be, U+FFFD.
    bool valid = true;
    text.clear();
    for (qsizetype i = 0; i < raw.size();) {
        const qsizetype length = CharacterLength(encoding_, raw, i);
        if (length == 2 && encoding_ == Encoding::Big5) {
            if (const std::optional<char16_t> eten =
                    Big5EtenCharacter(static_cast<uchar>(raw[i]), static_cast<uchar>(raw[i + 1]))) {
                text += QChar(*eten);
                i += 2;
                continue;
            }
        }
        if (length == 2 && encoding_ == Encoding::Gbk) {
            if (const std::optional<char16_t> real = GbkPrivateUseCharacter(
                    static_cast<uchar>(raw[i]), static_cast<uchar>(raw[i + 1]))) {
                text += QChar(*real);
                i += 2;
                continue;
            }
        }
        const qsizetype bytes = length == 2 ? 2 : 1;
        QString character;
        if (length > 0 && Convert(code_page, raw.sliced(i, length), &character) &&
            !HasPrivateUse(character)) {
            text += character;
        } else {
            text += QString(bytes, QChar::ReplacementCharacter);
            valid = false;
        }
        i += bytes;
    }
    if (complete != nullptr) {
        *complete = valid;
    }
    return text;
}

#else

namespace {

// What iconv_open() returns when it fails.
iconv_t NoHandle()
{
    return reinterpret_cast<iconv_t>(static_cast<std::intptr_t>(-1));
}

}  // namespace

struct FilenameDecoder::Converter {
    iconv_t handle = NoHandle();
};

namespace {

// Converts one character, appending it to *utf8 as UTF-8: false when iconv
// cannot convert it, or only by putting something in its place (a count of
// such conversions above 0).
bool ConvertCharacter(iconv_t handle, QByteArrayView character, QByteArray* utf8)
{
    iconv(handle, nullptr, nullptr, nullptr, nullptr);  // the initial state
    char* in = const_cast<char*>(character.data());
    size_t in_left = static_cast<size_t>(character.size());
    char buffer[16];
    char* out = buffer;
    size_t out_left = sizeof(buffer);
    const size_t result = iconv(handle, &in, &in_left, &out, &out_left);
    const QByteArray converted(buffer, out - buffer);
    if (result != 0 || in_left != 0 || converted.isEmpty() || converted == "\xEF\xBF\xBD") {
        return false;
    }
    // A user-defined character (EUDC), as some converters give: nothing to
    // show (docs/milestones/M31-bug-fixes.md).
    if (HasPrivateUse(QString::fromUtf8(converted))) {
        return false;
    }
    utf8->append(converted);
    return true;
}

// The iconv names of an encoding, best first: glibc has no CP950, and the
// plain Shift_JIS of some versions maps 0x5C to the yen sign.
std::array<const char*, 2> IconvNamesOf(FilenameDecoder::Encoding encoding)
{
    switch (encoding) {
        case FilenameDecoder::Encoding::ShiftJis:
            return {"CP932", "SHIFT_JIS"};
        case FilenameDecoder::Encoding::Big5:
            return {"CP950", "BIG5"};
        case FilenameDecoder::Encoding::Gbk:
            return {"CP936", "GBK"};
        case FilenameDecoder::Encoding::EucKr:
            return {"CP949", "UHC"};
        case FilenameDecoder::Encoding::Utf8:
            break;
    }
    return {"UTF-8", "UTF-8"};
}

// The encoding the tests take as having no converter; -1 for none.
std::atomic<int> g_pretend_missing{-1};
// Whether each encoding (by its value) was told of as missing: once.
std::array<std::atomic<bool>, 5> g_told_missing{};

// A converter from encoding to UTF-8, by the first of its names that iconv
// knows; NoHandle() when it knows none.
iconv_t OpenConverter(FilenameDecoder::Encoding encoding)
{
    if (static_cast<int>(encoding) == g_pretend_missing.load()) {
        return NoHandle();
    }
    for (const char* name : IconvNamesOf(encoding)) {
        const iconv_t handle = iconv_open("UTF-8", name);
        if (handle != NoHandle()) {
            return handle;
        }
    }
    return NoHandle();
}

}  // namespace

FilenameDecoder::FilenameDecoder(Encoding encoding)
    : encoding_(encoding), converter_(std::make_unique<Converter>())
{
    if (encoding_ == Encoding::Utf8) {
        return;
    }
    converter_->handle = OpenConverter(encoding_);
    if (converter_->handle == NoHandle() &&
        !g_told_missing[static_cast<std::size_t>(encoding_)].exchange(true)) {
        // The names would be wrong without a word (M24): what is missing.
        const std::array<const char*, 2> names = IconvNamesOf(encoding_);
        QString message = QStringLiteral(
                              "No converter for file names in %1 (iconv knows neither %2 nor %3): "
                              "only the ASCII characters of such names in archives can be read")
                              .arg(DisplayNameOf(encoding_), QString::fromLatin1(names[0]),
                                   QString::fromLatin1(names[1]));
#ifdef Q_OS_LINUX
        message += QStringLiteral("; Fedora has the converters in the package glibc-gconv-extra");
#endif
        qCWarning(lcArchive).noquote() << message;
    }
}

bool FilenameDecoder::IsAvailable(Encoding encoding)
{
    if (encoding == Encoding::Utf8) {
        return true;
    }
    const iconv_t handle = OpenConverter(encoding);
    if (handle == NoHandle()) {
        return false;
    }
    iconv_close(handle);
    return true;
}

void FilenameDecoder::PretendMissingForTesting(std::optional<Encoding> encoding)
{
    g_pretend_missing = encoding ? static_cast<int>(*encoding) : -1;
    for (std::atomic<bool>& told : g_told_missing) {
        told = false;
    }
}

FilenameDecoder::~FilenameDecoder()
{
    if (converter_ && converter_->handle != NoHandle()) {
        iconv_close(converter_->handle);
    }
}

QString FilenameDecoder::Decode(QByteArrayView raw, bool* complete) const
{
    if (encoding_ == Encoding::Utf8) {
        return DecodeUtf8(raw, complete);
    }
    // Character by character, each converted alone: how iconv tells of a
    // byte it cannot decode differs between systems. glibc's stops there
    // (EILSEQ); that of macOS 14 and later puts something in its place and
    // counts it, which would pass for a name decoded completely. Each byte
    // that cannot be decoded becomes U+FFFD, as on Windows. Without a
    // converter on this system, only ASCII can be read.
    bool valid = true;
    QByteArray utf8;
    utf8.reserve(raw.size() * 3);
    const iconv_t handle = converter_->handle;
    for (qsizetype i = 0; i < raw.size();) {
        if (static_cast<uchar>(raw[i]) < 0x80) {
            utf8 += raw[i];
            ++i;
            continue;
        }
        const qsizetype length = CharacterLength(encoding_, raw, i);
        if (length == 2 && encoding_ == Encoding::Big5) {
            if (const std::optional<char16_t> eten =
                    Big5EtenCharacter(static_cast<uchar>(raw[i]), static_cast<uchar>(raw[i + 1]))) {
                utf8 += QString(QChar(*eten)).toUtf8();
                i += 2;
                continue;
            }
        }
        if (length == 2 && encoding_ == Encoding::Gbk) {
            if (const std::optional<char16_t> real = GbkPrivateUseCharacter(
                    static_cast<uchar>(raw[i]), static_cast<uchar>(raw[i + 1]))) {
                utf8 += QString(QChar(*real)).toUtf8();
                i += 2;
                continue;
            }
        }
        if (length > 0 && handle != NoHandle() &&
            ConvertCharacter(handle, raw.sliced(i, length), &utf8)) {
            i += length;
            continue;
        }
        // A lead byte with a trail byte is one character: its two bytes
        // U+FFFD (its 0x5C never a backslash), as on Windows (docs/
        // milestones/M31-bug-fixes.md).
        const qsizetype bytes = length == 2 ? 2 : 1;
        for (qsizetype k = 0; k < bytes; ++k) {
            utf8 += "\xEF\xBF\xBD";
        }
        valid = false;
        i += bytes;
    }
    if (complete != nullptr) {
        *complete = valid;
    }
    return QString::fromUtf8(utf8);
}

#endif

QList<qsizetype> FilenameDecoder::SeparatorPositions(QByteArrayView raw) const
{
    QList<qsizetype> positions;
    for (qsizetype i = 0; i < raw.size();) {
        const auto byte = static_cast<uchar>(raw[i]);
        if (byte < 0x80 || encoding_ == Encoding::Utf8) {
            // ASCII is a character of its own; the other bytes of UTF-8
            // are never '/' or '\'.
            if (byte == '/' || byte == '\\') {
                positions.append(i);
            }
            ++i;
            continue;
        }
        // As Decode() goes: a lead byte with a trail byte is one character,
        // decoded or not (docs/milestones/M31-bug-fixes.md); a lead byte
        // alone, one byte.
        i += std::max<qsizetype>(CharacterLength(encoding_, raw, i), 1);
    }
    return positions;
}

bool FilenameDecoder::IsUtf8(QByteArrayView raw)
{
    const qsizetype size = raw.size();
    for (qsizetype i = 0; i < size;) {
        const auto lead = static_cast<uchar>(raw[i]);
        if (lead < 0x80) {
            ++i;
            continue;
        }
        int length = 0;
        char32_t code = 0;
        char32_t minimum = 0;
        if ((lead & 0xE0) == 0xC0) {
            length = 2;
            code = lead & 0x1F;
            minimum = 0x80;
        } else if ((lead & 0xF0) == 0xE0) {
            length = 3;
            code = lead & 0x0F;
            minimum = 0x800;
        } else if ((lead & 0xF8) == 0xF0) {
            length = 4;
            code = lead & 0x07;
            minimum = 0x10000;
        } else {
            return false;
        }
        if (i + length > size) {
            return false;
        }
        for (int k = 1; k < length; ++k) {
            const auto next = static_cast<uchar>(raw[i + k]);
            if ((next & 0xC0) != 0x80) {
                return false;
            }
            code = (code << 6) | (next & 0x3F);
        }
        // Overlong forms, surrogates and values past Unicode are invalid.
        if (code < minimum || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) {
            return false;
        }
        i += length;
    }
    return true;
}

FilenameDecoder::Encoding FilenameDecoder::Detect(const QList<QByteArray>& names,
                                                  Encoding preferred)
{
    // Korean last: its syllables are common hanzi in GBK (M17-03).
    std::array<Encoding, 4> order = {Encoding::Big5, Encoding::Gbk, Encoding::ShiftJis,
                                     Encoding::EucKr};
    if (preferred != Encoding::Utf8) {
        // preferred first, the others after it in their order.
        std::array<Encoding, 4> reordered = {preferred, preferred, preferred, preferred};
        std::size_t next = 1;
        for (const Encoding encoding : order) {
            if (encoding != preferred) {
                reordered[next++] = encoding;
            }
        }
        order = reordered;
    }

    QList<QByteArray> legacy;
    for (const QByteArray& name : names) {
        if (!IsUtf8(name)) {
            legacy.append(name);
            if (legacy.size() >= kMaxNamesToDetect) {
                break;
            }
        }
    }

    Encoding best = order[0];
    int best_cost = std::numeric_limits<int>::max();
    for (const Encoding encoding : order) {
        const FilenameDecoder decoder(encoding);
        int cost = 0;
        for (const QByteArray& name : legacy) {
            for (const char32_t c : decoder.Decode(name).toUcs4()) {
                cost += CostOf(c);
            }
            cost += kRareCost * CountRare(name, encoding);
        }
        if (cost < best_cost) {  // a tie keeps the earlier one in order
            best = encoding;
            best_cost = cost;
        }
    }
    return best;
}

std::optional<FilenameDecoder::Encoding> FilenameDecoder::FromName(QStringView name)
{
    for (const Encoding encoding :
         {Encoding::ShiftJis, Encoding::Big5, Encoding::Gbk, Encoding::EucKr}) {
        if (name.compare(NameOf(encoding), Qt::CaseInsensitive) == 0) {
            return encoding;
        }
    }
    return std::nullopt;
}

QString FilenameDecoder::NameOf(Encoding encoding)
{
    switch (encoding) {
        case Encoding::ShiftJis:
            return QStringLiteral("cp932");
        case Encoding::Big5:
            return QStringLiteral("cp950");
        case Encoding::Gbk:
            return QStringLiteral("cp936");
        case Encoding::EucKr:
            return QStringLiteral("cp949");
        case Encoding::Utf8:
            break;
    }
    return QStringLiteral("utf-8");
}

QString FilenameDecoder::DisplayNameOf(Encoding encoding)
{
    switch (encoding) {
        case Encoding::ShiftJis:
            return QStringLiteral("Shift-JIS");
        case Encoding::Big5:
            return QStringLiteral("Big5");
        case Encoding::Gbk:
            return QStringLiteral("GBK");
        case Encoding::EucKr:
            return QStringLiteral("EUC-KR");
        case Encoding::Utf8:
            break;
    }
    return QStringLiteral("UTF-8");
}

}  // namespace tsuzuku
