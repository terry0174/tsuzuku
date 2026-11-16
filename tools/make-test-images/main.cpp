// Generates the test image set (docs/milestones/M4-image-decoding.md, 測試圖片集;
// tests/images/README.md): every image is drawn here and encoded with the
// libraries of the project, so the set has no third-party content. The output
// does not change between runs, so regenerating shows real changes in Git.
//
//   tsuzuku-make-test-images <tests/images folder>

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
    const QStringList arguments = QCoreApplication::arguments().mid(1);
    if (arguments.size() != 1) {
        err << "Usage: tsuzuku-make-test-images <tests/images folder>\n";
        return 2;
    }

    using tsuzuku::test_images::Generator;
    Generator generator(QDir(arguments.first()).absolutePath());
    // One function per format, in the order of manifest.json.
    using AddCases = bool (*)(Generator&);
    const AddCases formats[] = {
        tsuzuku::test_images::AddJpegCases,
        tsuzuku::test_images::AddPngCases,
        tsuzuku::test_images::AddWebpCases,
    };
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
