#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QList>
#include <QString>
#include <QStringView>

#include <memory>
#include <optional>

namespace tsuzuku {

// Decodes the file names in archives (docs/project_plan.md, 檔名編碼). ZIP
// archives made on Japanese, Chinese or Korean Windows store the names in the
// system's code page without saying which one; Detect() guesses it from all
// the names of an archive. Windows converts with MultiByteToWideChar(), macOS
// and Linux with iconv. A decoder is not thread-safe: use one per thread.
class FilenameDecoder {
public:
    enum class Encoding {
        Utf8,
        ShiftJis,  // code page 932: Japanese
        Big5,      // code page 950: traditional Chinese
        Gbk,       // code page 936: simplified Chinese
        // Code page 949: Korean, EUC-KR with Windows' extension, which
        // browsers read for EUC-KR too (M17-03).
        EucKr,
    };

    explicit FilenameDecoder(Encoding encoding);
    ~FilenameDecoder();
    FilenameDecoder(const FilenameDecoder&) = delete;
    FilenameDecoder& operator=(const FilenameDecoder&) = delete;

    Encoding GetEncoding() const { return encoding_; }

    // raw, in this decoder's encoding. Bytes that are not valid in it become
    // U+FFFD, and *complete (when given) is set to false; otherwise to true.
    QString Decode(QByteArrayView raw, bool* complete = nullptr) const;

    // The positions in raw of the bytes '/' and '\' that Decode() decodes as
    // characters of their own, where the parts of a path end: in Shift-JIS,
    // Big5 and GBK, '\' can also be the second byte of a character.
    QList<qsizetype> SeparatorPositions(QByteArrayView raw) const;

    // Whether raw is valid UTF-8 (plain ASCII is).
    static bool IsUtf8(QByteArrayView raw);

    // The most likely encoding of names that are not UTF-8, all from one
    // archive: the one in which they decode with the fewest characters that
    // file names hardly ever have (undecodable bytes, private use characters,
    // control characters, half-width katakana) and the fewest rarely used
    // ones. Names in UTF-8 are not counted. Ties go to preferred, then to Big5,
    // GBK, Shift-JIS and EUC-KR, in this order: names that decode equally
    // well as Big5 and GBK are taken as Big5 unless GBK is preferred. Korean
    // names in EUC-KR are as common hanzi in GBK (the same bytes): they are
    // taken for GBK unless EUC-KR is preferred.
    static Encoding Detect(const QList<QByteArray>& names, Encoding preferred);

    // The names in settings.json (archive.fallback_filename_encoding):
    // "cp932", "cp950", "cp936" and "cp949", ignoring case; nothing for
    // others. NameOf() gives "utf-8" for Utf8, which is not a setting.
    static std::optional<Encoding> FromName(QStringView name);
    static QString NameOf(Encoding encoding);

    // The name for the user: "Shift-JIS", "Big5", "GBK", "EUC-KR" or "UTF-8".
    static QString DisplayNameOf(Encoding encoding);

    // Whether names in encoding can be decoded on this system: Windows has
    // its code page, iconv a converter for it (a minimal Fedora has none
    // without glibc-gconv-extra: docs/milestones/M24-core-fixes.md). Always
    // for UTF-8. Without it, a decoder reads only ASCII, and says so in the
    // log once (macOS, Linux).
    static bool IsAvailable(Encoding encoding);

#ifndef Q_OS_WIN
    // Tests: encoding has no converter, as on such a system (none: as the
    // system has them); each one missing is told of once again.
    static void PretendMissingForTesting(std::optional<Encoding> encoding);
#endif

private:
    struct Converter;  // the platform's converter, if it needs one

    Encoding encoding_;
    std::unique_ptr<Converter> converter_;
};

}  // namespace tsuzuku
