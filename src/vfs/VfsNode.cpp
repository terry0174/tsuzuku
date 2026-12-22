#include "vfs/VfsNode.h"

#include <algorithm>
#include <array>

#include "utils/NaturalSort.h"

namespace tsuzuku {

namespace {

template <typename T>
int Compare(const T& a, const T& b)
{
    if (a < b) {
        return -1;
    }
    return b < a ? 1 : 0;
}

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

template <typename Extensions>
QStringList ToStringList(const Extensions& extensions)
{
    QStringList list;
    for (const char16_t* extension : extensions) {
        list << QString::fromUtf16(extension);
    }
    return list;
}

}  // namespace

QStringList ImageExtensions()
{
    return ToStringList(kImageExtensions);
}

QStringList ArchiveExtensions()
{
    return ToStringList(kArchiveExtensions);
}

bool HasBaseName(QStringView file_name, QLatin1StringView name)
{
    const qsizetype dot = file_name.lastIndexOf(u'.');
    return file_name.left(dot >= 0 ? dot : file_name.size()).compare(name, Qt::CaseInsensitive) ==
           0;
}

bool HasOwnImages(const QList<VfsNode>& items)
{
    return std::any_of(items.cbegin(), items.cend(), [](const VfsNode& item) {
        return item.kind == NodeKind::Image &&
               !HasBaseName(item.name, QLatin1StringView("cover")) &&
               !HasBaseName(item.name, QLatin1StringView("folder"));
    });
}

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

void SortNodes(QList<VfsNode>& nodes, const SortOptions& options)
{
    const NaturalCollator collator(options.natural);
    std::sort(nodes.begin(), nodes.end(), [&](const VfsNode& a, const VfsNode& b) {
        if (a.IsContainer() != b.IsContainer()) {
            return a.IsContainer();
        }
        int result = 0;
        switch (options.key) {
            case SortKey::Modified:
                result = Compare(a.modified, b.modified);
                break;
            case SortKey::Size:
                result = Compare(a.size, b.size);
                break;
            case SortKey::Name:
                break;
        }
        if (result == 0) {
            result = collator.Compare(a.name, b.name);
        }
        return options.descending ? result > 0 : result < 0;
    });
}

}  // namespace tsuzuku
