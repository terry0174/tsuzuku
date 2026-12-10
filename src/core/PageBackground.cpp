#include "core/PageBackground.h"

namespace tsuzuku {

std::optional<QColor> PageBackground::GetColor() const
{
    switch (kind) {
        case Kind::Theme:
            break;
        case Kind::Black:
            return QColor(0x00, 0x00, 0x00);
        case Kind::White:
            return QColor(0xFF, 0xFF, 0xFF);
        case Kind::Gray:
            return QColor(0x80, 0x80, 0x80);
        case Kind::Custom:
            if (custom.isValid()) {
                return QColor(custom.rgb());  // without its alpha
            }
            break;
    }
    return std::nullopt;
}

}  // namespace tsuzuku
