#pragma once

#include <QByteArray>
#include <QDir>
#include <QImage>
#include <QJsonArray>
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

// Writes the files of the set and collects their cases.
class Generator {
public:
    explicit Generator(const QString& root);

    // The reference images: pattern-rgb.png, pattern-rgba.png, pattern-gray.png,
    // pattern-cutout.png.
    bool WriteReferences();

    // Writes bytes to the relative path (folders are created) and lists the case.
    bool Add(const Case& test_case, const QByteArray& bytes);

    // Lists a case whose file is already in the set (written before, by a
    // tool not available now); fails if it is missing.
    bool AddExisting(const Case& test_case);

    // libavif's avifenc, to encode the AVIF images; empty to keep those in the set.
    void SetAvifenc(const QString& path) { avifenc_ = path; }
    QString GetAvifenc() const { return avifenc_; }

    // The root of the set, e.g. for temporary files next to it.
    QString GetRoot() const { return root_.path(); }

    // manifest.json: every case added, in order.
    bool WriteManifest() const;

    static QString ReferenceFor(PatternKind kind);

    // The message of the last failure, for main().
    QString GetError() const { return error_; }

private:
    bool Add(const Case& test_case, const QByteArray& bytes, bool write);
    bool Write(const QString& relative, const QByteArray& bytes);

    QDir root_;
    QJsonArray cases_;
    QString avifenc_;
    QString error_;
};

}  // namespace tsuzuku::test_images
