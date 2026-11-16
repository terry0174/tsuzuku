// Files that are not what their names say, or not images at all: the program
// must say why it cannot show them (docs/milestones/M4-image-decoding.md,
// 測試圖片集, 其他). other/png-named.jpg is written with the PNG images.

#include <QList>

#include "Generator.h"

namespace tsuzuku::test_images {

bool AddOtherCases(Generator& generator)
{
    struct Item {
        Case test_case;
        QByteArray bytes;
    };
    const QList<Item> items{
        {{"other/heic-header.heic",
          {},
          {},
          {},
          "unsupported_format",
          "only the file type box of a HEIC file: this version does not decode HEIC"},
         QByteArray("\x00\x00\x00\x18"
                    "ftypheic\x00\x00\x00\x00"
                    "mif1heic",
                    24)},
        {{"other/unknown.jpg", {}, {}, {}, "unknown_format", "text named .jpg"},
         QByteArray("This is not an image, only text with an image name.\n")},
        {{"other/empty.jpg", {}, {}, {}, "corrupt", "an empty file"}, QByteArray()},
    };
    for (const Item& item : items) {
        if (!generator.Add(item.test_case, item.bytes)) {
            return false;
        }
    }
    return true;
}

}  // namespace tsuzuku::test_images
