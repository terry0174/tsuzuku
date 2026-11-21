#pragma once

#include <QByteArray>
#include <QDir>
#include <QImage>
#include <QJsonArray>
#include <QList>
#include <QString>

#include "Pattern.h"

namespace tsuzuku::test_images {

// One image of the set, as listed in manifest.json.
struct Case {
    QString file;       // relative to the set, e.g. "jpeg/orientation-6.jpg"
    QString reference;  // the expected result, e.g. "reference/pattern-rgb.png"
    // How the result is compared with the reference:
    //   "exact"   every channel of every pixel within 2 (colour conversion rounds)
    //   "lossy"   the quadrant colours within a tolerance, and a small mean difference
    //   "partial" decodes with the reference's size, the content is not compared
    QString compare;
    QString warning;      // a word the decoding warnings must contain, if any
    QString error;        // the expected LoadError reason, e.g. "corrupt"; no reference then
    QString description;  // what the case checks, for README-like listings
};

// A frame of an animation as it is decoded (docs/milestones/M12-animation.md):
// the whole canvas after it, and how long it is shown.
struct CaseFrame {
    QString reference;  // e.g. "reference/qt-animation-3.png", compared as the case says
    int delay_ms = 0;   // as the file says; players show very short ones longer
};

// Writes the files of the set and collects their cases.
class Generator {
public:
    explicit Generator(const QString& root);

    // The reference images: pattern-rgb.png, pattern-rgba.png, pattern-gray.png,
    // pattern-cutout.png, and pattern-rgb-180.png (the second frame of the
    // animations of two frames).
    bool WriteReferences();

    // Writes bytes to the relative path (folders are created) and lists the case.
    bool Add(const Case& test_case, const QByteArray& bytes);

    // Lists a case whose file is already in the set (written before, by a
    // tool not available now); fails if it is missing.
    bool AddExisting(const Case& test_case);

    // An animation: its frames as decoded, from the first (whose reference
    // is the case's), and how many times it plays as the file says, 0 for
    // forever. Of a truncated animation, the frames before the cut.
    bool AddAnimation(const Case& test_case, const QByteArray& bytes,
                      const QList<CaseFrame>& frames, int plays);
    // The same for a file already in the set (AddExisting()).
    bool AddExistingAnimation(const Case& test_case, const QList<CaseFrame>& frames, int plays);
    // An animation whose frames, as decoded, are drawn here: writes the
    // reference of each, named after the file ("qt/animation.gif" gives
    // "reference/qt-animation-1.png"), the first as the case's.
    bool AddDrawnAnimation(Case test_case, const QByteArray& bytes, const QList<QImage>& frames,
                           const QList<int>& delays_ms, int plays);

    // Writes an expected result as an 8-bit PNG to the relative path, e.g.
    // a frame of an animation ("reference/qt-animation-3.png").
    bool AddReference(const QString& relative, const QImage& image);

    // libavif's avifenc, to encode the AVIF images; empty to keep those in the set.
    void SetAvifenc(const QString& path) { avifenc_ = path; }
    QString GetAvifenc() const { return avifenc_; }

    // The root of the set, e.g. for temporary files next to it.
    QString GetRoot() const { return root_.path(); }

    // manifest.json: every case added, in order.
    bool WriteManifest() const;

    static QString ReferenceFor(PatternKind kind);
    // The RGB pattern turned half a turn.
    static QString TurnedReference() { return QStringLiteral("reference/pattern-rgb-180.png"); }

    // The message of the last failure, for main().
    QString GetError() const { return error_; }

private:
    bool Add(const Case& test_case, const QByteArray& bytes, bool write);
    // The frames and plays of the case listed last.
    void SetAnimation(const QList<CaseFrame>& frames, int plays);
    bool Write(const QString& relative, const QByteArray& bytes);

    QDir root_;
    QJsonArray cases_;
    QString avifenc_;
    QString error_;
};

}  // namespace tsuzuku::test_images
