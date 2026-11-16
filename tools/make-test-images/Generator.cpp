#include "Generator.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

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
    return true;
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
