#include "Generator.h"

#include "Cases.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTransform>

namespace tsuzuku::test_images {

Generator::Generator(const QString& root) : root_(root) {}

QString Generator::ReferenceFor(PatternKind kind)
{
    switch (kind) {
        case PatternKind::Rgb:
            return QStringLiteral("reference/pattern-rgb.png");
        case PatternKind::Rgba:
            return QStringLiteral("reference/pattern-rgba.png");
        case PatternKind::Cutout:
            return QStringLiteral("reference/pattern-cutout.png");
        case PatternKind::Gray:
            break;
    }
    return QStringLiteral("reference/pattern-gray.png");
}

bool Generator::WriteReferences()
{
    for (const PatternKind kind :
         {PatternKind::Rgb, PatternKind::Rgba, PatternKind::Gray, PatternKind::Cutout}) {
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        if (!MakePattern(kind).save(&buffer, "PNG")) {
            error_ = QStringLiteral("cannot encode %1").arg(ReferenceFor(kind));
            return false;
        }
        if (!Write(ReferenceFor(kind), bytes)) {
            return false;
        }
    }
    return AddReference(TurnedReference(),
                        MakePattern(PatternKind::Rgb).transformed(QTransform().rotate(180)));
}

bool Generator::AddExisting(const Case& test_case)
{
    if (!QFileInfo::exists(root_.filePath(test_case.file))) {
        error_ = QStringLiteral("%1 is missing: generate it with --avifenc").arg(test_case.file);
        return false;
    }
    return Add(test_case, QByteArray(), false);
}

bool Generator::Add(const Case& test_case, const QByteArray& bytes)
{
    return Add(test_case, bytes, true);
}

bool Generator::AddAnimation(const Case& test_case, const QByteArray& bytes,
                             const QList<CaseFrame>& frames, int plays)
{
    if (!Add(test_case, bytes, true)) {
        return false;
    }
    SetAnimation(frames, plays);
    return true;
}

bool Generator::AddExistingAnimation(const Case& test_case, const QList<CaseFrame>& frames,
                                     int plays)
{
    if (!AddExisting(test_case)) {
        return false;
    }
    SetAnimation(frames, plays);
    return true;
}

bool Generator::AddDrawnAnimation(Case test_case, const QByteArray& bytes,
                                  const QList<QImage>& frames, const QList<int>& delays_ms,
                                  int plays)
{
    QString name = test_case.file.left(test_case.file.lastIndexOf(QLatin1Char('.')));
    name.replace(QLatin1Char('/'), QLatin1Char('-'));
    QList<CaseFrame> listed;
    for (qsizetype i = 0; i < frames.size(); ++i) {
        const QString reference = QStringLiteral("reference/%1-%2.png").arg(name).arg(i + 1);
        if (!AddReference(reference, frames.at(i))) {
            return false;
        }
        listed.append({reference, delays_ms.at(i)});
    }
    test_case.reference = listed.first().reference;
    return AddAnimation(test_case, bytes, listed, plays);
}

void Generator::SetAnimation(const QList<CaseFrame>& frames, int plays)
{
    QJsonArray list;
    for (const CaseFrame& frame : frames) {
        list.append(QJsonObject{{QStringLiteral("reference"), frame.reference},
                                {QStringLiteral("delay"), frame.delay_ms}});
    }
    QJsonObject object = cases_.last().toObject();
    object.insert(QStringLiteral("frames"), list);
    object.insert(QStringLiteral("plays"), plays);
    cases_.replace(cases_.size() - 1, object);
}

bool Generator::AddReference(const QString& relative, const QImage& image)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "PNG")) {
        error_ = QStringLiteral("cannot encode %1").arg(relative);
        return false;
    }
    return Write(relative, bytes);
}

bool Generator::Add(const Case& test_case, const QByteArray& bytes, bool write)
{
    if (write && !Write(test_case.file, bytes)) {
        return false;
    }
    QJsonObject object{{QStringLiteral("file"), test_case.file}};
    const auto add = [&object](const char* key, const QString& value) {
        if (!value.isEmpty()) {
            object.insert(QLatin1String(key), value);
        }
    };
    add("reference", test_case.reference);
    add("compare", test_case.compare);
    add("warning", test_case.warning);
    add("error", test_case.error);
    add("description", test_case.description);
    cases_.append(object);
    return true;
}

bool Generator::WriteManifest() const
{
    const QJsonObject manifest{{QStringLiteral("version"), 1}, {QStringLiteral("images"), cases_}};
    QSaveFile file(root_.filePath(QStringLiteral("manifest.json")));
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(QJsonDocument(manifest).toJson(QJsonDocument::Indented));
    return file.commit();
}

bool WriteFileTo(const QString& path, const QByteArray& bytes, QString* error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        *error = QStringLiteral("cannot write %1: %2").arg(path, file.errorString());
        return false;
    }
    return true;
}

bool Generator::Write(const QString& relative, const QByteArray& bytes)
{
    const QString path = root_.filePath(relative);
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        error_ = QStringLiteral("cannot create the folder of %1").arg(path);
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        error_ = QStringLiteral("cannot write %1: %2").arg(path, file.errorString());
        return false;
    }
    return true;
}

}  // namespace tsuzuku::test_images
