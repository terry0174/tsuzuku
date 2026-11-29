#include "MakeNotices.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <utility>

namespace tsuzuku {

namespace {

// Owners of third-party code in Qt that the program does not have: the
// tools of Qt's build, Qt Test and the SQLite plugin.
const QStringList kExcludedQtOwners{QStringLiteral("Bootstrap"), QStringLiteral("Test"),
                                    QStringLiteral("TestInternalsPrivate"),
                                    QStringLiteral("QSQLiteDriverPlugin")};
const QString kAttribution = QStringLiteral("_Attribution_");
const QString kBundled = QStringLiteral("Bundled");
constexpr int kWidth = 72;       // of the rules between the parts
constexpr int kTitleWidth = 44;  // of the names in the contents

std::optional<QString> ReadText(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    return QString::fromUtf8(file.readAll());
}

std::optional<QJsonDocument> ReadJson(const QString& path, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot read %1").arg(QDir::toNativeSeparators(path));
        return std::nullopt;
    }
    QJsonParseError parse{};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parse);
    if (document.isNull()) {
        *error = QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(path), parse.errorString());
        return std::nullopt;
    }
    return document;
}

// A value an SBOM gives, or nothing for what it does not know.
QString Known(const QString& value)
{
    const QString trimmed = value.trimmed();
    if (trimmed.isEmpty() || trimmed == QLatin1String("NOASSERTION") ||
        trimmed == QLatin1String("NONE") || trimmed == QLatin1String("unknown") ||
        trimmed.startsWith(QLatin1String("LicenseRef-vcpkg-null"))) {
        return {};
    }
    return trimmed;
}

// vcpkg's own tools, used to build the ports and not in the program.
bool IsBuildTool(const QString& port)
{
    return port.startsWith(QLatin1String("vcpkg-")) || port == QLatin1String("pkgconf");
}

// The licenses an SPDX expression asks for: those of its first alternative
// (A OR B: A). With parentheses, all of them, as the alternatives are less
// plain.
QStringList NeededLicenses(const QString& expression)
{
    static const QRegularExpression kOr(QStringLiteral("\\s+OR\\s+"));
    static const QRegularExpression kSeparators(QStringLiteral("[\\s()]+"));
    const QString chosen =
        expression.contains(QLatin1Char('(')) ? expression : expression.split(kOr).first();
    QStringList ids;
    for (const QString& token : chosen.split(kSeparators, Qt::SkipEmptyParts)) {
        if (token != QLatin1String("AND") && token != QLatin1String("OR") &&
            token != QLatin1String("WITH") && !ids.contains(token)) {
            ids << token;
        }
    }
    return ids;
}

bool ByName(const Notice& a, const Notice& b)
{
    const int order = QString::compare(a.name, b.name, Qt::CaseInsensitive);
    return order != 0 ? order < 0 : a.version < b.version;
}

QString Title(const Notice& notice)
{
    return notice.version.isEmpty() ? notice.name : notice.name + QLatin1Char(' ') + notice.version;
}

QString Rule(char c)
{
    return QString(kWidth, QLatin1Char(c)) + QLatin1Char('\n');
}

QString ContentsLine(const Notice& notice)
{
    const QString license =
        notice.license.isEmpty() ? QStringLiteral("(see its text)") : notice.license;
    return QStringLiteral("  ") + Title(notice).leftJustified(kTitleWidth) + QLatin1Char(' ') +
           license + QLatin1Char('\n');
}

}  // namespace

QStringList ShippedQtModules()
{
#ifdef Q_OS_LINUX
    return {QStringLiteral("qtbase"), QStringLiteral("qtsvg"), QStringLiteral("qtimageformats"),
            QStringLiteral("qtwayland")};
#else
    return {QStringLiteral("qtbase"), QStringLiteral("qtsvg"), QStringLiteral("qtimageformats")};
#endif
}

std::optional<QList<Notice>> ReadVcpkgNotices(const QString& installed_dir, QString* error)
{
    const QDir share(installed_dir + QStringLiteral("/share"));
    if (!share.exists()) {
        *error =
            QStringLiteral("no vcpkg ports in %1").arg(QDir::toNativeSeparators(installed_dir));
        return std::nullopt;
    }
    QList<Notice> notices;
    for (const QString& port : share.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString spdx = share.filePath(port + QStringLiteral("/vcpkg.spdx.json"));
        // Folders without it are the CMake packages of ports.
        if (IsBuildTool(port) || !QFileInfo::exists(spdx)) {
            continue;
        }
        const auto document = ReadJson(spdx, error);
        if (!document) {
            return std::nullopt;
        }
        QJsonObject package;
        for (const QJsonValue& value :
             document->object().value(QStringLiteral("packages")).toArray()) {
            if (value.toObject().value(QStringLiteral("SPDXID")).toString() ==
                QLatin1String("SPDXRef-port")) {
                package = value.toObject();
            }
        }
        const auto copyright = ReadText(share.filePath(port + QStringLiteral("/copyright")));
        if (package.isEmpty() || !copyright) {
            *error = QStringLiteral("the port %1 has no %2")
                         .arg(port, package.isEmpty() ? QStringLiteral("SPDX package")
                                                      : QStringLiteral("copyright file"));
            return std::nullopt;
        }
        Notice notice;
        notice.name = package.value(QStringLiteral("name")).toString(port);
        // Without the port's revision (3.2.1#1).
        notice.version = Known(package.value(QStringLiteral("versionInfo")).toString())
                             .section(QLatin1Char('#'), 0, 0);
        notice.license = Known(package.value(QStringLiteral("licenseConcluded")).toString());
        notice.text = copyright->trimmed();
        notices << notice;
    }
    std::sort(notices.begin(), notices.end(), ByName);
    return notices;
}

std::optional<QtNotices> ReadQtNotices(const QString& sbom_dir, const QString& version,
                                       const QStringList& modules, QString* error)
{
    QtNotices qt;
    qt.version = version;
    QSet<QString> seen;
    for (const QString& module : modules) {
        const auto document = ReadJson(
            QDir(sbom_dir).filePath(QStringLiteral("%1-%2.spdx.json").arg(module, version)), error);
        if (!document) {
            return std::nullopt;
        }
        const QJsonObject root = document->object();
        for (const QJsonValue& value :
             root.value(QStringLiteral("hasExtractedLicensingInfos")).toArray()) {
            const QJsonObject info = value.toObject();
            qt.extracted_texts.insert(
                info.value(QStringLiteral("licenseId")).toString(),
                info.value(QStringLiteral("extractedText")).toString().trimmed());
        }
        for (const QJsonValue& value : root.value(QStringLiteral("packages")).toArray()) {
            const QJsonObject package = value.toObject();
            const QString name = package.value(QStringLiteral("name")).toString();
            // Third-party code: attributions (Core_Attribution_tinycbor) and
            // bundled libraries (BundledZLIB); not Qt's own.
            QString owner;
            QString component;
            if (const qsizetype at = name.indexOf(kAttribution); at > 0) {
                owner = name.left(at);
                component = name.mid(at + kAttribution.size());
            } else if (name.startsWith(kBundled) && name.size() > kBundled.size()) {
                owner = name;
                component = name.mid(kBundled.size());
            } else {
                continue;
            }
            if (kExcludedQtOwners.contains(owner)) {
                continue;
            }
            Notice notice;
            notice.name = component;
            notice.version = Known(package.value(QStringLiteral("versionInfo")).toString());
            notice.license = Known(package.value(QStringLiteral("licenseConcluded")).toString());
            notice.text = Known(package.value(QStringLiteral("copyrightText")).toString());
            const QString key =
                QStringList{notice.name, notice.version, notice.license, notice.text}.join(
                    QLatin1Char('\n'));
            if (seen.contains(key)) {
                continue;  // the same code in another module
            }
            seen.insert(key);
            for (const QString& id : NeededLicenses(notice.license)) {
                if (!qt.license_ids.contains(id)) {
                    qt.license_ids << id;
                }
            }
            qt.components << notice;
        }
    }
    std::sort(qt.components.begin(), qt.components.end(), ByName);
    return qt;
}

std::optional<QList<Notice>> ReadComponents(const QString& list_path, QString* error)
{
    const auto document = ReadJson(list_path, error);
    if (!document) {
        return std::nullopt;
    }
    if (!document->isArray()) {
        *error = QStringLiteral("%1 is not a list").arg(QDir::toNativeSeparators(list_path));
        return std::nullopt;
    }
    const QDir base = QFileInfo(list_path).absoluteDir();
    QList<Notice> notices;
    for (const QJsonValue& value : document->array()) {
        const QJsonObject item = value.toObject();
        const QString file = base.filePath(item.value(QStringLiteral("file")).toString());
        const auto text = QFileInfo(file).isFile() ? ReadText(file) : std::nullopt;
        if (!text) {
            *error = QStringLiteral("cannot read %1").arg(QDir::toNativeSeparators(file));
            return std::nullopt;
        }
        Notice notice;
        notice.name = item.value(QStringLiteral("name")).toString();
        notice.version = item.value(QStringLiteral("version")).toString();
        notice.license = item.value(QStringLiteral("license")).toString();
        notice.text = text->trimmed();
        notices << notice;
    }
    return notices;
}

std::optional<QString> MakeNotices(const QtNotices& qt, const QList<Notice>& packages,
                                   const QString& licenses_dir, QString* error)
{
    const QDir licenses(licenses_dir);
    const auto missing = [&](const QString& id) {
        *error = QStringLiteral("no text of the license %1 in %2")
                     .arg(id, QDir::toNativeSeparators(licenses_dir));
        return std::nullopt;
    };
    const auto lgpl = ReadText(licenses.filePath(QStringLiteral("LGPL-3.0-only.txt")));
    if (!lgpl) {
        return missing(QStringLiteral("LGPL-3.0-only"));
    }
    QStringList ids = qt.license_ids;
    ids.sort();
    QList<std::pair<QString, QString>> texts;
    for (const QString& id : ids) {
        QString text = qt.extracted_texts.value(id);
        if (text.isEmpty()) {
            const auto file = ReadText(licenses.filePath(id + QStringLiteral(".txt")));
            if (!file) {
                return missing(id);
            }
            text = file->trimmed();
        }
        texts.append({id, text});
    }
    QList<Notice> sorted = packages;
    std::sort(sorted.begin(), sorted.end(), ByName);
    Notice qt_notice;
    qt_notice.name = QStringLiteral("Qt");
    qt_notice.version = qt.version;
    qt_notice.license = QStringLiteral("LGPL-3.0-only");

    QString out = QStringLiteral(
        "Third-party software in Tsuzuku\n"
        "===============================\n"
        "\n"
        "Tsuzuku is free software under the GNU General Public License, version 3\n"
        "or (at your option) any later version; see LICENSE. It includes the\n"
        "following software, each under its own license, as given below.\n"
        "\n");
    out += ContentsLine(qt_notice);
    for (const Notice& notice : sorted) {
        out += ContentsLine(notice);
    }
    out += QLatin1Char('\n');

    out += Rule('=') + Title(qt_notice) + QStringLiteral("\nLicense: LGPL-3.0-only\nSource: ") +
           QStringLiteral("https://download.qt.io/archive/qt/%1/%2/single/")
               .arg(qt.version.section(QLatin1Char('.'), 0, 1), qt.version) +
           QStringLiteral(
               "\n\n"
               "Tsuzuku uses the Qt libraries under the GNU Lesser General Public\n"
               "License, version 3, as shared libraries, which can be replaced by other\n"
               "builds of the same version. The license follows; the GNU General Public\n"
               "License it refers to is in LICENSE.\n\n");
    out += lgpl->trimmed() + QStringLiteral("\n\n");
    out += QStringLiteral(
        "Qt includes the following third-party code. The texts of the licenses\n"
        "they name are at the end of this file.\n\n");
    for (const Notice& component : qt.components) {
        out += Rule('-') + Title(component) + QLatin1Char('\n');
        if (!component.license.isEmpty()) {
            out += QStringLiteral("License: ") + component.license + QLatin1Char('\n');
        }
        if (!component.text.isEmpty()) {
            out += component.text + QLatin1Char('\n');
        }
        out += QLatin1Char('\n');
    }

    for (const Notice& notice : sorted) {
        out += Rule('=') + Title(notice) + QLatin1Char('\n');
        if (!notice.license.isEmpty()) {
            out += QStringLiteral("License: ") + notice.license + QLatin1Char('\n');
        }
        out += QLatin1Char('\n') + notice.text + QStringLiteral("\n\n");
    }

    out += Rule('=') +
           QStringLiteral("License texts\n\nThe licenses named by the third-party code in Qt.\n\n");
    for (const auto& [id, text] : texts) {
        out += Rule('-') + id + QStringLiteral("\n\n") + text + QStringLiteral("\n\n");
    }
    return out;
}

}  // namespace tsuzuku
