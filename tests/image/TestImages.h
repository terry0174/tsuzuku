#pragma once

#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QMetaType>
#include <QString>

namespace tsuzuku {

// The test image set (tests/images, made by tools/make-test-images; see its
// README.md) and its manifest.json.
struct TestImage {
    QString file;       // relative to the set
    QString reference;  // relative to the set; empty for expected errors
    QString compare;    // "exact", "lossy" or "partial"
    QString warning;    // a word the warnings must contain, if any
    QString error;      // the expected LoadError reason, if any
};

inline QString TestImagesDir()
{
    return QStringLiteral(TSUZUKU_SOURCE_DIR "/tests/images");
}

inline QString TestImagePath(const QString& relative)
{
    return QDir(TestImagesDir()).filePath(relative);
}

inline QByteArray ReadTestImage(const QString& relative)
{
    QFile file(TestImagePath(relative));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// A reference image, decoded by Qt (they are plain 8-bit PNG files).
inline QImage LoadReference(const QString& relative)
{
    return QImage(TestImagePath(relative));
}

// A frame of an animation of the set (manifest.json, frames): the reference
// of the whole canvas after it, and how long it is shown as the file says.
struct TestFrame {
    QString reference;
    int delay_ms = 0;
};

// An animation of the set (docs/milestones/M12-animation.md): its image (the
// first frame, as the decoders give it), every frame as decoded, and how many
// times it plays as the file says, 0 for forever.
struct TestAnimation {
    TestImage image;
    QList<TestFrame> frames;
    int plays = 0;
};

// The images of the manifest whose file starts with prefix (e.g. "jpeg/").
inline QList<TestImage> LoadTestImages(const QString& prefix = QString())
{
    QFile file(TestImagePath(QStringLiteral("manifest.json")));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QList<TestImage> images;
    const QJsonArray entries =
        QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("images")).toArray();
    for (const QJsonValue& value : entries) {
        const QJsonObject entry = value.toObject();
        TestImage image{entry.value(QStringLiteral("file")).toString(),
                        entry.value(QStringLiteral("reference")).toString(),
                        entry.value(QStringLiteral("compare")).toString(),
                        entry.value(QStringLiteral("warning")).toString(),
                        entry.value(QStringLiteral("error")).toString()};
        if (image.file.startsWith(prefix)) {
            images.append(image);
        }
    }
    return images;
}

// The animations of the manifest: the images with frames.
inline QList<TestAnimation> LoadTestAnimations()
{
    QFile file(TestImagePath(QStringLiteral("manifest.json")));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QList<TestAnimation> animations;
    const QJsonArray entries =
        QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("images")).toArray();
    for (const QJsonValue& value : entries) {
        const QJsonObject entry = value.toObject();
        const QJsonArray frames = entry.value(QStringLiteral("frames")).toArray();
        if (frames.isEmpty()) {
            continue;
        }
        TestAnimation animation;
        animation.image.file = entry.value(QStringLiteral("file")).toString();
        animation.image.reference = entry.value(QStringLiteral("reference")).toString();
        animation.image.compare = entry.value(QStringLiteral("compare")).toString();
        animation.image.warning = entry.value(QStringLiteral("warning")).toString();
        animation.plays = entry.value(QStringLiteral("plays")).toInt();
        for (const QJsonValue& frame : frames) {
            animation.frames.append({frame.toObject().value(QStringLiteral("reference")).toString(),
                                     frame.toObject().value(QStringLiteral("delay")).toInt()});
        }
        animations.append(animation);
    }
    return animations;
}

}  // namespace tsuzuku

// For data-driven tests (QTest::addColumn<TestImage>). Declared here, before
// any use: GCC and Clang refuse a declaration after the type was used.
Q_DECLARE_METATYPE(tsuzuku::TestImage)
Q_DECLARE_METATYPE(tsuzuku::TestAnimation)
