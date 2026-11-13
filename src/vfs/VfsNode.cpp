#include "vfs/VfsNode.h"

#include <array>

namespace tsuzuku {

namespace {

// The formats in docs/project_plan.md, 支援格式.
constexpr std::array kImageExtensions{
    u"jpg",  u"jpeg", u"jpe", u"jfif", u"png",  u"gif",
    u"webp", u"avif", u"jxl", u"tif",  u"tiff", u"bmp",
};
constexpr std::array kArchiveExtensions{
    u"zip", u"cbz", u"rar", u"cbr", u"7z", u"cb7", u"tar", u"cbt",
};

template <typename Extensions>
bool IsOneOf(QStringView extension, const Extensions& extensions)
{
    for (const char16_t* candidate : extensions) {
        if (extension.compare(QStringView(candidate), Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
    return false;
}

}  // namespace

NodeKind KindFromFileName(QStringView name)
{
    const qsizetype dot = name.lastIndexOf(u'.');
    // No extension, a name ending with '.', or a hidden file such as ".jpg"
    if (dot <= 0 || dot == name.size() - 1) {
        return NodeKind::Other;
    }
    const QStringView extension = name.mid(dot + 1);
    if (IsOneOf(extension, kImageExtensions)) {
        return NodeKind::Image;
    }
    if (IsOneOf(extension, kArchiveExtensions)) {
        return NodeKind::Archive;
    }
    return NodeKind::Other;
}

}  // namespace tsuzuku
