// The AVIF images of the test set. The project's libavif only decodes, so
// they are encoded with libavif's own avifenc (--avifenc); without it, the
// files already in the set are kept and listed again.

#include <QColorSpace>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QProcess>
#include <QTemporaryDir>
#include <QTransform>

#include "Generator.h"
#include "Transforms.h"

namespace tsuzuku::test_images {

namespace {

struct AvifCase {
    Case test_case;
    QList<QImage> frames;   // the source images (more than one: a sequence)
    QStringList arguments;  // avifenc options besides the files
};

// An image sequence has movie headers (mvhd, tkhd, mdhd) with the time it was
// made: zeroed, so that the file is the same every time.
QByteArray WithoutTimestamps(QByteArray avif)
{
    for (const char* type : {"mvhd", "tkhd", "mdhd"}) {
        for (qsizetype at = avif.indexOf(type); at >= 0; at = avif.indexOf(type, at + 4)) {
            // After the type: version (1 byte), flags (3), then the creation
            // and modification times, 4 bytes each (8 in version 1).
            const qsizetype times = at + 8;
            const qsizetype length = avif.at(at + 4) == 1 ? 16 : 8;
            if (times + length <= avif.size()) {
                avif.replace(times, length, QByteArray(length, '\0'));
            }
        }
    }
    return avif;
}

// Encodes with avifenc in a temporary folder; one thread, so the output is the
// same every time.
QByteArray Encode(const QString& avifenc, const QTemporaryDir& temp, const AvifCase& item,
                  QString* error)
{
    const QString name = QFileInfo(item.test_case.file).completeBaseName();
    QStringList arguments = item.arguments;
    arguments << QStringLiteral("--jobs") << QStringLiteral("1") << QStringLiteral("--speed")
              << QStringLiteral("6");
    for (qsizetype i = 0; i < item.frames.size(); ++i) {
        const QString source = temp.filePath(QStringLiteral("%1-%2.png").arg(name).arg(i));
        if (!item.frames[i].save(source, "PNG")) {
            *error = QStringLiteral("cannot write %1").arg(source);
            return {};
        }
        arguments << source;
    }
    const QString output = temp.filePath(name + QStringLiteral(".avif"));
    arguments << output;
    QProcess process;
    process.start(avifenc, arguments);
    if (!process.waitForFinished(60000) || process.exitCode() != 0) {
        *error =
            QStringLiteral("avifenc failed for %1: %2")
                .arg(item.test_case.file, QString::fromLocal8Bit(process.readAllStandardError()));
        return {};
    }
    QFile file(output);
    return file.open(QIODevice::ReadOnly) ? WithoutTimestamps(file.readAll()) : QByteArray();
}

}  // namespace

bool AddAvifCases(Generator& generator)
{
    const QImage rgb = MakePattern(PatternKind::Rgb);
    const QImage rgba = MakePattern(PatternKind::Rgba);
    const QString rgb_reference = Generator::ReferenceFor(PatternKind::Rgb);
    const QColorSpace p3(QColorSpace::DisplayP3);
    const QImage p3_pixels = StoredInColorSpace(rgb, p3);
    const QStringList lossy{QStringLiteral("-d"),  QStringLiteral("8"),  QStringLiteral("-y"),
                            QStringLiteral("444"), QStringLiteral("-q"), QStringLiteral("90")};

    QTemporaryDir temp;
    const QString icc_file = temp.filePath(QStringLiteral("display-p3.icc"));
    {
        QFile icc(icc_file);
        if (!icc.open(QIODevice::WriteOnly) || icc.write(p3.iccProfile()) <= 0) {
            return false;
        }
    }

    // irot turns anticlockwise, then imir mirrors (axis 0: top and bottom
    // exchanged, as EXIF 4; axis 1: left and right, as EXIF 2). The sources
    // are stored the other way, so that applying them shows upright.
    struct Turned {
        QString name;
        int exif;  // the same transform as an EXIF orientation
        QStringList arguments;
    };
    const QList<Turned> turned{
        {QStringLiteral("irot-1"), 8, {QStringLiteral("--irot"), QStringLiteral("1")}},
        {QStringLiteral("irot-2"), 3, {QStringLiteral("--irot"), QStringLiteral("2")}},
        {QStringLiteral("irot-3"), 6, {QStringLiteral("--irot"), QStringLiteral("3")}},
        {QStringLiteral("imir-0"), 4, {QStringLiteral("--imir"), QStringLiteral("0")}},
        {QStringLiteral("imir-1"), 2, {QStringLiteral("--imir"), QStringLiteral("1")}},
        {QStringLiteral("irot-1-imir-1"),
         7,
         {QStringLiteral("--irot"), QStringLiteral("1"), QStringLiteral("--imir"),
          QStringLiteral("1")}},
        {QStringLiteral("irot-3-imir-1"),
         5,
         {QStringLiteral("--irot"), QStringLiteral("3"), QStringLiteral("--imir"),
          QStringLiteral("1")}},
    };

    QList<AvifCase> items{
        {{"avif/8bit.avif", rgb_reference, "lossy", {}, {}, "8-bit, 4:4:4"}, {rgb}, lossy},
        {{"avif/8bit-420.avif", rgb_reference, "lossy", {}, {}, "8-bit, 4:2:0"},
         {rgb},
         {QStringLiteral("-d"), QStringLiteral("8"), QStringLiteral("-y"), QStringLiteral("420"),
          QStringLiteral("-q"), QStringLiteral("90")}},
        {{"avif/10bit.avif", rgb_reference, "lossy", {}, {}, "10-bit, 4:4:4"},
         {rgb},
         {QStringLiteral("-d"), QStringLiteral("10"), QStringLiteral("-y"), QStringLiteral("444"),
          QStringLiteral("-q"), QStringLiteral("90")}},
        {{"avif/lossless.avif", rgb_reference, "exact", {}, {}, "lossless"},
         {rgb},
         {QStringLiteral("--lossless")}},
        {{"avif/alpha.avif",
          Generator::ReferenceFor(PatternKind::Rgba),
          "lossy",
          {},
          {},
          "with alpha (lossless alpha)"},
         {rgba},
         lossy + QStringList{QStringLiteral("--qalpha"), QStringLiteral("100")}},
        {{"avif/icc-display-p3.avif",
          rgb_reference,
          "lossy",
          {},
          {},
          "Display P3 colours with its profile"},
         {p3_pixels},
         lossy + QStringList{QStringLiteral("--icc"), icc_file}},
        {{"avif/cicp-display-p3.avif",
          rgb_reference,
          "lossy",
          {},
          {},
          "Display P3 colours declared by CICP 12/13/6"},
         {p3_pixels},
         lossy + QStringList{QStringLiteral("--cicp"), QStringLiteral("12/13/6")}},
        {{"avif/sequence.avif",
          rgb_reference,
          "lossy",
          {},
          {},
          "two frames of 1/30 second (avifenc's default), looping"},
         {rgb, rgb.transformed(QTransform().rotate(180))},
         lossy},
    };
    for (const Turned& item : turned) {
        items.append({{QStringLiteral("avif/%1.avif").arg(item.name),
                       rgb_reference,
                       "lossy",
                       {},
                       {},
                       QStringLiteral("stored turned, with %1").arg(item.arguments.join(u' '))},
                      {StoredForOrientation(rgb, item.exif)},
                      lossy + item.arguments});
    }

    const Case truncated{"broken/avif-truncated.avif",
                         {},
                         {},
                         {},
                         "corrupt",
                         "cut halfway: libavif cannot decode part of an image"};
    const Case corrupt{"broken/avif-corrupt.avif",         {}, {}, {}, "corrupt",
                       "an AVIF file type box, then noise"};

    // The frames of the sequence as decoded (M12): avifenc gives 30 frames a
    // second, and the sequence loops forever.
    const QList<CaseFrame> sequence{{rgb_reference, 33}, {Generator::TurnedReference(), 33}};
    const auto is_sequence = [](const AvifCase& item) {
        return item.frames.size() > 1;
    };

    const QString avifenc = generator.GetAvifenc();
    if (avifenc.isEmpty()) {
        for (const AvifCase& item : items) {
            if (!(is_sequence(item) ? generator.AddExistingAnimation(item.test_case, sequence, 0)
                                    : generator.AddExisting(item.test_case))) {
                return false;
            }
        }
        return generator.AddExisting(truncated) && generator.AddExisting(corrupt);
    }
    QByteArray first;
    for (const AvifCase& item : items) {
        QString error;
        const QByteArray bytes = Encode(avifenc, temp, item, &error);
        if (bytes.isEmpty() ||
            !(is_sequence(item) ? generator.AddAnimation(item.test_case, bytes, sequence, 0)
                                : generator.Add(item.test_case, bytes))) {
            return false;
        }
        if (first.isEmpty()) {
            first = bytes;
        }
    }
    QByteArray box(
        "\x00\x00\x00\x1C"
        "ftypavif\x00\x00\x00\x00"
        "avifmif1miaf",
        28);
    return generator.Add(truncated, first.left(first.size() / 2)) &&
           generator.Add(corrupt, box + QByteArray(64, '\x44'));
}

}  // namespace tsuzuku::test_images
