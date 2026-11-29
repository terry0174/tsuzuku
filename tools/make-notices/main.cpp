// tsuzuku-make-notices: writes THIRD-PARTY-NOTICES for the packages
// (docs/milestones/M20-packaging-release.md, 授權): Qt and the third-party
// code inside it (from Qt's SBOMs), vcpkg's ports (their copyright files) and
// the software listed in third_party/notices.json, with the license texts.

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QStringList>

#include <cstdio>

#include "MakeNotices.h"

namespace {

int Fail(const QString& message)
{
    std::fputs(qPrintable(message + QLatin1Char('\n')), stderr);
    return 1;
}

}  // namespace

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("Writes the third-party notices of Tsuzuku's packages."));
    parser.addHelpOption();
    const QCommandLineOption output(QStringLiteral("output"), QStringLiteral("The file to write."),
                                    QStringLiteral("file"));
    const QCommandLineOption vcpkg(
        QStringLiteral("vcpkg"),
        QStringLiteral("vcpkg's folder of the ports (vcpkg_installed/<triplet>)."),
        QStringLiteral("folder"));
    const QCommandLineOption qt_sbom(QStringLiteral("qt-sbom"),
                                     QStringLiteral("Qt's SBOM folder (<Qt prefix>/sbom)."),
                                     QStringLiteral("folder"));
    const QCommandLineOption qt_version(QStringLiteral("qt-version"),
                                        QStringLiteral("Qt's version."), QStringLiteral("version"));
    const QCommandLineOption qt_module(
        QStringLiteral("qt-module"),
        QStringLiteral("A Qt module the package holds; repeat it. Default: %1.")
            .arg(tsuzuku::ShippedQtModules().join(QStringLiteral(", "))),
        QStringLiteral("module"));
    const QCommandLineOption licenses(QStringLiteral("licenses"),
                                      QStringLiteral("The license texts (resources/licenses)."),
                                      QStringLiteral("folder"));
    const QCommandLineOption components(
        QStringLiteral("components"),
        QStringLiteral("A list of other software (third_party/notices.json); repeat it."),
        QStringLiteral("file"));
    parser.addOptions({output, vcpkg, qt_sbom, qt_version, qt_module, licenses, components});
    parser.process(app);
    for (const QCommandLineOption& required : {output, vcpkg, qt_sbom, qt_version, licenses}) {
        if (!parser.isSet(required)) {
            return Fail(QStringLiteral("missing --%1 (see --help)").arg(required.names().first()));
        }
    }

    QString error;
    const auto ports = tsuzuku::ReadVcpkgNotices(parser.value(vcpkg), &error);
    if (!ports) {
        return Fail(error);
    }
    QList<tsuzuku::Notice> packages = *ports;
    for (const QString& list : parser.values(components)) {
        const auto listed = tsuzuku::ReadComponents(list, &error);
        if (!listed) {
            return Fail(error);
        }
        packages += *listed;
    }
    const QStringList modules =
        parser.isSet(qt_module) ? parser.values(qt_module) : tsuzuku::ShippedQtModules();
    const auto qt =
        tsuzuku::ReadQtNotices(parser.value(qt_sbom), parser.value(qt_version), modules, &error);
    if (!qt) {
        return Fail(error);
    }
    const auto text = tsuzuku::MakeNotices(*qt, packages, parser.value(licenses), &error);
    if (!text) {
        return Fail(error);
    }
    QFile file(parser.value(output));
    const QByteArray bytes = text->toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) {
        return Fail(
            QStringLiteral("cannot write %1").arg(QDir::toNativeSeparators(parser.value(output))));
    }
    std::printf("wrote %s: Qt with %d pieces of its third-party code, %d packages\n",
                qPrintable(QDir::toNativeSeparators(parser.value(output))),
                static_cast<int>(qt->components.size()), static_cast<int>(packages.size()));
    return 0;
}
