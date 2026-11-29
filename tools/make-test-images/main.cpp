// Generates the test image set (docs/milestones/M4-image-decoding.md, 測試圖片集;
// tests/images/README.md): every image is drawn here and encoded with the
// libraries of the project, so the set has no third-party content. The output
// does not change between runs, so regenerating shows real changes in Git.
//
//   tsuzuku-make-test-images <tests/images folder> [--avifenc <avifenc>]
//   tsuzuku-make-test-images --animations <folder>
//   tsuzuku-make-test-images --measure-animations <folder>
//   tsuzuku-make-test-images --double-page <folder>
//   tsuzuku-make-test-images --memory <folder>
//   tsuzuku-make-test-images --demo <folder>
//
// The AVIF images need libavif's avifenc (the project's libavif only decodes):
// without --avifenc, the AVIF files already in the folder are kept.
//
// --animations writes the animations of the acceptance data of M12 (docs/
// milestones/M12-animation.md, 驗收清單; scripts/make-test-folders.ps1 calls
// it), --measure-animations those to time decoding with; --double-page the
// pages of the acceptance data of M13 (docs/milestones/M13-double-page.md);
// --memory the large images of the memory measurements (docs/milestones/
// M18.5-memory.md, 量測工具); --demo the pages of the README's screenshots
// (scripts/make-screenshots.sh).

#include <QCoreApplication>
#include <QDir>
#include <QStringList>
#include <QTextStream>

#include "Cases.h"
#include "Generator.h"

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QTextStream err(stderr);
    QStringList arguments = QCoreApplication::arguments().mid(1);
    using namespace tsuzuku::test_images;
    if (arguments.size() == 2 && (arguments.first() == QLatin1String("--animations") ||
                                  arguments.first() == QLatin1String("--measure-animations"))) {
        const bool measure = arguments.first() == QLatin1String("--measure-animations");
        const QString folder = QDir(arguments.at(1)).absolutePath();
        QString error;
        if (!QDir().mkpath(folder)) {
            error = QStringLiteral("cannot create %1").arg(folder);
        } else if (WriteGifAnimations(folder, measure, &error) &&
                   WriteWebpAnimations(folder, measure, &error) &&
                   (measure || WriteJxlAnimations(folder, &error))) {
            QTextStream(stdout) << "Animations written to " << QDir::toNativeSeparators(folder)
                                << '\n';
            return 0;
        }
        err << "Failed: " << error << '\n';
        return 1;
    }
    if (arguments.size() == 2 && arguments.first() == QLatin1String("--double-page")) {
        const QString folder = QDir(arguments.at(1)).absolutePath();
        QString error;
        if (!QDir().mkpath(folder)) {
            error = QStringLiteral("cannot create %1").arg(folder);
        } else if (WriteDoublePage(folder, &error)) {
            QTextStream(stdout) << "Pages written to " << QDir::toNativeSeparators(folder) << '\n';
            return 0;
        }
        err << "Failed: " << error << '\n';
        return 1;
    }
    if (arguments.size() == 2 && arguments.first() == QLatin1String("--demo")) {
        const QString folder = QDir(arguments.at(1)).absolutePath();
        QString error;
        if (WriteDemo(folder, &error)) {
            QTextStream(stdout) << "Demo pages written to " << QDir::toNativeSeparators(folder)
                                << '\n';
            return 0;
        }
        err << "Failed: " << error << '\n';
        return 1;
    }
    if (arguments.size() == 2 && arguments.first() == QLatin1String("--memory")) {
        const QString folder = QDir(arguments.at(1)).absolutePath();
        QString error;
        if (WriteMemoryImages(folder, &error)) {
            QTextStream(stdout) << "Large images written to " << QDir::toNativeSeparators(folder)
                                << '\n';
            return 0;
        }
        err << "Failed: " << error << '\n';
        return 1;
    }
    QString avifenc;
    const qsizetype option = arguments.indexOf(QStringLiteral("--avifenc"));
    if (option >= 0 && option + 1 < arguments.size()) {
        avifenc = arguments.at(option + 1);
        arguments.remove(option, 2);
    }
    if (arguments.size() != 1) {
        err << "Usage: tsuzuku-make-test-images <tests/images folder> [--avifenc <avifenc>]\n"
               "       tsuzuku-make-test-images --animations <folder>\n"
               "       tsuzuku-make-test-images --measure-animations <folder>\n"
               "       tsuzuku-make-test-images --double-page <folder>\n"
               "       tsuzuku-make-test-images --memory <folder>\n"
               "       tsuzuku-make-test-images --demo <folder>\n";
        return 2;
    }

    Generator generator(QDir(arguments.first()).absolutePath());
    generator.SetAvifenc(avifenc);
    // One function per format, in the order of manifest.json.
    using AddCases = bool (*)(Generator&);
    const AddCases formats[] = {AddJpegCases, AddPngCases, AddWebpCases, AddAvifCases,
                                AddJxlCases,  AddQtCases,  AddOtherCases};
    bool ok = generator.WriteReferences();
    for (const AddCases add : formats) {
        ok = ok && add(generator);
    }
    if (!ok || !generator.WriteManifest()) {
        err << "Failed: " << generator.GetError() << '\n';
        return 1;
    }
    QTextStream(stdout) << "Test images written to " << QDir::toNativeSeparators(arguments.first())
                        << '\n';
    return 0;
}
