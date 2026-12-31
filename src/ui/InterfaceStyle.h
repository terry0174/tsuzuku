#pragma once

#include <QProxyStyle>

class QAbstractScrollArea;
class QTreeView;
class QEvent;
class QObject;
class QWidget;

namespace tsuzuku {

// Fusion, with what it draws at a fixed size grown with a larger font (M16,
// 待處理清單 M6-R4 and the owner): the check boxes and radio buttons, the
// check marks of the menus, the arrows of the lists, number boxes, tool
// buttons and the trees' branches (M18.5-04), the handles of the sliders,
// the icons beside text (M18.5-01) and the indentation of the trees
// (M18.5-04). The size of the interface comes with the style sheet
// (Appearance); a widget's own font against the system's gives how much
// larger. With a font not larger than the system's, Fusion's as it is. A
// check box's box dark or light as the palette is, not as the platform
// says the scheme is (M19-06).
class InterfaceStyle : public QProxyStyle {
public:
    InterfaceStyle();

    // How much larger widget's font is than the system's: at least 1, and 1
    // without a widget.
    static qreal Scale(const QWidget* widget);
    // tree draws the frame of its row where the keys are itself, as large as
    // its own selection (the reading history's, M30-10): not framed whole by
    // the style in the light theme (polish()).
    static void FrameRowsItself(QTreeView* tree);
    // area framed as the fields are: a line a pixel wide in their border
    // colour (the settings' lists, docs/milestones/
    // M32.5-interface-structure.md, M32.5-02): Fusion's frame, darker than the
    // page, hardly shows on the dark theme's. Its header as it was.
    static void FrameAsAField(QAbstractScrollArea* area);

    using QProxyStyle::polish;
    using QProxyStyle::unpolish;
    // The dialogs' buttons (Close, OK, Cancel) without icons, as on Windows,
    // whatever the platform's theme (Linux's gives them icons, M19).
    int styleHint(StyleHint hint, const QStyleOption* option = nullptr,
                  const QWidget* widget = nullptr, QStyleHintReturn* data = nullptr) const override;
    // A tree: its indentation for its font, again when that changes (M18.5-04);
    // in the light theme, its row where the keys are framed whole when it
    // chooses whole rows (M30-10). A scroll area: its scroll bars drawn over
    // it (DrawScrollBarsOver()).
    void polish(QWidget* widget) override;

    void unpolish(QWidget* widget) override;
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

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    // The scroll bars of area drawn over what it shows, the same everywhere
    // (docs/milestones/M30-startup-history.md, M30-05; the thumbnails', the
    // folder tree's and the modes' since M29.5, 設計重點 6): Qt's turned off
    // and followed. Not those turned off already (not to be scrolled that
    // way), nor again where it has its own (OverlayScrollBar) or had them
    // drawn so before. A list's popup (QComboBox's): down it whatever Qt
    // says, again each time it opens (Qt sets it as the popup is made and
    // styled).
    void DrawScrollBarsOver(QAbstractScrollArea* area);
    // drawComplexControl() as it was before the fields were filled
    // (M32.5-04): Fusion's, with what grows with a larger font.
    void DrawControls(ComplexControl control, const QStyleOptionComplex* option, QPainter* painter,
                      const QWidget* widget) const;
};

}  // namespace tsuzuku
