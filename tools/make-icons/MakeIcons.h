#pragma once

#include <QByteArray>
#include <QImage>
#include <QList>

namespace tsuzuku {

// The sizes of the program's icon in the Windows .ico (docs/milestones/
// M20-packaging-release.md, 程式的圖示): the small and large icons at 100–200%
// (16–64), and Explorer's largest view (256).
inline constexpr int kIcoSizes[] = {16, 20, 24, 32, 40, 48, 64, 256};

// The SVG drawn on side × side pixels, antialiased as QIcon draws it in the
// program, with straight (not premultiplied) alpha. Null when the SVG cannot
// be read.
QImage RenderIcon(const QByteArray& svg, int side);

// A Windows .ico holding images (square, 1 to 256 pixels): the smaller ones
// as 32-bit bitmaps, as the system's older ways to load icons expect; the
// 256-pixel one as PNG. Empty when an image cannot be stored.
QByteArray MakeIco(const QList<QImage>& images);

// The images of an .ico holding 32-bit bitmaps and PNG images, as MakeIco()
// writes; empty when it is not one.
QList<QImage> ReadIco(const QByteArray& ico);

}  // namespace tsuzuku
