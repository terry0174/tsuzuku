#pragma once

#include <QProxyStyle>

class QWidget;

namespace tsuzuku {

// Fusion, with what it draws at a fixed size grown with a larger font (M16,
// 待處理清單 M6-R4 and the owner): the check boxes and radio buttons, the
// check marks of the menus, the arrows of the lists, number boxes and tool
// buttons, and the handles of the sliders. The size of the interface comes
// with the style sheet (Appearance); a widget's own font against the
// system's gives how much larger. With a font not larger than the system's,
// Fusion's as it is.
class InterfaceStyle : public QProxyStyle {
public:
    InterfaceStyle();

    // How much larger widget's font is than the system's: at least 1, and 1
    // without a widget.
    static qreal Scale(const QWidget* widget);

    int pixelMetric(PixelMetric metric, const QStyleOption* option = nullptr,
                    const QWidget* widget = nullptr) const override;
    QRect subControlRect(ComplexControl control, const QStyleOptionComplex* option, SubControl sub,
                         const QWidget* widget = nullptr) const override;
    QSize sizeFromContents(ContentsType type, const QStyleOption* option, const QSize& size,
                           const QWidget* widget = nullptr) const override;
    void drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                       const QWidget* widget = nullptr) const override;
    void drawComplexControl(ComplexControl control, const QStyleOptionComplex* option,
                            QPainter* painter, const QWidget* widget = nullptr) const override;
};

}  // namespace tsuzuku
