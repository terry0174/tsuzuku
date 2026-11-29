#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace tsuzuku {

// A piece of third-party software in the packages (docs/milestones/
// M20-packaging-release.md, 授權), with its license.
struct Notice {
    QString name;
    QString version;  // empty when unknown
    QString license;  // an SPDX expression; empty when only the text says
    QString text;     // the copyright notices and the license, as written
};

// Qt and the third-party code inside it, from the SBOMs Qt installs
// (<prefix>/sbom/<module>-<version>.spdx.json).
struct QtNotices {
    QString version;
    QList<Notice> components;  // text: their copyright notices only
    // The licenses the components name (the first of alternatives), for
    // their texts; the texts of Qt's own LicenseRef- licenses.
    QStringList license_ids;
    QHash<QString, QString> extracted_texts;
};

// The Qt modules whose libraries and plugins the packages hold: qtbase (Core,
// Gui, Widgets, Network), qtsvg, qtimageformats, and on Linux qtwayland.
QStringList ShippedQtModules();

// The ports installed by vcpkg in installed_dir (vcpkg_installed/<triplet>):
// share/<port>/vcpkg.spdx.json and copyright. vcpkg's build tools
// (vcpkg-*, pkgconf) are left out. Nothing, and a reason, when one cannot be
// read.
std::optional<QList<Notice>> ReadVcpkgNotices(const QString& installed_dir, QString* error);

// The third-party code of the Qt modules (qtbase...), without what is not in
// the program (the build tools and Qt Test). Nothing, and a reason, when an
// SBOM cannot be read.
std::optional<QtNotices> ReadQtNotices(const QString& sbom_dir, const QString& version,
                                       const QStringList& modules, QString* error);

// The software listed in a JSON file, [{"name", "version", "license",
// "file"}...], with the text of each file, relative to the list's folder
// (third_party/notices.json; the system libraries of the Linux package).
// Nothing, and a reason, when the list or a file cannot be read.
std::optional<QList<Notice>> ReadComponents(const QString& list_path, QString* error);

// The text of THIRD-PARTY-NOTICES: Qt under the LGPL (its text from
// licenses_dir/LGPL-3.0-only.txt) with its third-party code, then the
// packages, then the texts of the licenses Qt's third-party code names
// (licenses_dir/<id>.txt). Nothing, and a reason, when a text is missing.
std::optional<QString> MakeNotices(const QtNotices& qt, const QList<Notice>& packages,
                                   const QString& licenses_dir, QString* error);

}  // namespace tsuzuku
