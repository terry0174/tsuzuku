#pragma once

#include <QColor>
#include <QList>
#include <QString>
#include <QWidget>

#include <utility>

#include "core/MemoryEstimate.h"

class QLabel;

namespace tsuzuku {

// The expected use of memory at the top of the settings' Memory section
// (docs/milestones/M18.5-memory.md, 設定畫面, 圖 1): usually, at most and the
// computer's memory in large numbers; a bar of the parts, each as long as it
// is large, solid for the usual parts and hatched for those used only in
// some cases (hovered, a part says its name, size and what it is); their
// legend; and a warning when at most is more than the computer has
// (待確認問題 15). Its colours follow the theme.
class MemoryUsageView : public QWidget {
    Q_OBJECT

public:
    explicit MemoryUsageView(QWidget* parent = nullptr);

    void SetEstimate(const MemoryEstimate& estimate);
    const MemoryEstimate& GetEstimate() const { return estimate_; }
    // The computer's memory: MemoryEstimate::GetComputerMemory() unless set
    // (tests).
    void SetComputerMemory(qint64 bytes);

    // A size as the statistics show it, the number and the unit apart: MB
    // below 1 GB, then GB, with a decimal below 10 GB.
    static std::pair<QString, QString> SplitSize(qint64 bytes);
    static QString SizeText(qint64 bytes);
    // The computer's memory: whole GB, as installed.
    static QString ComputerText(qint64 bytes);
    static QString PartName(MemoryEstimate::Part part);
    static QString PartDescription(MemoryEstimate::Part part);
    // A part's colour in the theme: of the stripes when hatched; and the
    // tint between them.
    static QColor PartColor(MemoryEstimate::Part part, bool dark);
    static QColor HatchTint(MemoryEstimate::Part part, bool dark);
    // Fills rect as a part: its colour, or its tint with its stripes.
    static void PaintPart(QPainter& painter, const QRectF& rect, const MemoryEstimate::Item& item,
                          bool dark);

protected:
    void changeEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    class Bar;
    class Swatch;

    void Update();
    // The margins, the legend's spacing and the warning's icon in the font
    // (R2-U145, M31.5): when made, and again when the font changes (the
    // size of the interface comes with the showing).
    void ApplyFontSizes();

    MemoryEstimate estimate_;
    qint64 computer_ = 0;
    QList<QLabel*> numbers_;  // usually, at most, the computer's
    QList<QLabel*> units_;
    Bar* bar_ = nullptr;
    QList<Swatch*> swatches_;
    QList<QLabel*> legend_;
    QWidget* warning_ = nullptr;
    QLabel* warning_text_ = nullptr;
    QLayout* legend_layout_ = nullptr;  // a FlowLayout
    QLabel* warning_icon_ = nullptr;
};

}  // namespace tsuzuku
