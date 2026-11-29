// tsuzuku-make-icons: makes the Windows .ico of the program's icon from its
// SVG (docs/milestones/M20-packaging-release.md, 程式的圖示). Run it after
// changing the SVG, and commit the .ico it writes:
//   tsuzuku-make-icons resources/icons/tsuzuku.svg resources/windows/tsuzuku.ico

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QList>
#include <QStringList>

#include <cstdio>

#include "MakeIcons.h"

namespace {

void Print(FILE* stream, const QString& line)
{
    std::fputs(qPrintable(line + QLatin1Char('\n')), stream);
}

}  // namespace

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    const QStringList args = QCoreApplication::arguments();
    if (args.size() != 3) {
        Print(stderr, QStringLiteral("usage: tsuzuku-make-icons <icon.svg> <icon.ico>"));
        return 2;
    }
    QFile svg_file(args[1]);
    if (!svg_file.open(QIODevice::ReadOnly)) {
        Print(stderr, QStringLiteral("cannot read %1").arg(QDir::toNativeSeparators(args[1])));
        return 1;
    }
    const QByteArray svg = svg_file.readAll();
    QList<QImage> images;
    for (const int side : tsuzuku::kIcoSizes) {
        images.append(tsuzuku::RenderIcon(svg, side));
        if (images.last().isNull()) {
            Print(stderr, QStringLiteral("not an SVG: %1").arg(QDir::toNativeSeparators(args[1])));
            return 1;
        }
    }
    const QByteArray ico = tsuzuku::MakeIco(images);
    QFile ico_file(args[2]);
    if (ico.isEmpty() || !ico_file.open(QIODevice::WriteOnly) ||
        ico_file.write(ico) != ico.size()) {
        Print(stderr, QStringLiteral("cannot write %1").arg(QDir::toNativeSeparators(args[2])));
        return 1;
    }
    Print(stdout, QStringLiteral("wrote %1 (%2 bytes, %3 sizes)")
                      .arg(QDir::toNativeSeparators(args[2]))
                      .arg(ico.size())
                      .arg(images.size()));
    return 0;
}
