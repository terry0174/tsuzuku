#pragma once

#include <QPainterPath>
#include <QPointF>
#include <QRectF>
#include <QWidget>

namespace tsuzuku {

// A small picture under the reading and the page turn directions on the
// settings' preview mode tab (docs/milestones/M26.5-shared-actions.md,
// M26.5-03, 圖 2): a book open at two pages, with the order they are read in
// (a line down the page read first, across the spine to the top of the
// other and down it: an N, or mirrored) or the way a page is turned to the
// next (the page turned lifted at its corner, an arc from it over the spine
// to the other side). Its colours follow the theme; its size, the font.
class DirectionPicture : public QWidget {
    Q_OBJECT

public:
    enum class Kind { Reading, PageTurn };

    explicit DirectionPicture(Kind kind, QWidget* parent = nullptr);

    Kind GetKind() const { return kind_; }
    // Left to right, as the settings name it: the left page read first, or
    // a left page turned over to the right. False, right to left.
    void SetLeftToRight(bool left_to_right);
    bool IsLeftToRight() const { return left_to_right_; }

    // Where it is drawn (the tests): a page; where the line or the arc
    // starts, and the point of its arrow.
    QRectF GetPage(bool left) const;
    QPointF GetStart() const;
    QPointF GetEnd() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    qreal GetLineWidth() const;
    qreal GetHeadLength() const;
    // The line or the arc, its end under the arrow's head.
    QPainterPath GetPath() const;

    Kind kind_;
    bool left_to_right_ = false;
};

}  // namespace tsuzuku
