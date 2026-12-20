#include "ui/Icons.h"

#include <algorithm>
#include <utility>

#include <QFile>
#include <QFont>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHash>
#include <QIconEngine>
#include <QImage>
#include <QPaintDevice>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QSvgRenderer>

#include "diagnostics/LogCategories.h"

namespace tsuzuku {

namespace {

// Draws an SVG in the colour the palette has for the mode: the SVG writes its
// colour as currentColor, and the accent of the theme as accentColor (the
// filled star of a bookmark, M18; the disabled colour when disabled). The
// palette is read each time, so the icon follows the theme; pixmaps are kept
// per size and colours. An SVG with neither keeps its own colours (the
// failure icons, the program's icon).
class ThemedIconEngine : public QIconEngine {
public:
    ThemedIconEngine(QString name, QByteArray svg, bool faint = false)
        : name_(std::move(name)), svg_(std::move(svg)), faint_(faint)
    {
    }

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override
    {
        const qreal scale =
            painter->device() != nullptr ? painter->device()->devicePixelRatio() : 1.0;
        painter->drawPixmap(rect, scaledPixmap(rect.size(), mode, state, scale));
    }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1.0);
    }

    // size is in logical pixels; the pixmap has size * scale physical pixels.
    QPixmap scaledPixmap(const QSize& size, QIcon::Mode asked, QIcon::State /*state*/,
                         qreal scale) override
    {
        // Faint: as disabled, unless selected.
        const QIcon::Mode mode = faint_ && asked != QIcon::Selected ? QIcon::Disabled : asked;
        const QColor color = ColorFor(mode);
        const QColor accent = mode == QIcon::Disabled ? color
                                                      : QGuiApplication::palette().color(
                                                            QPalette::Active, QPalette::Accent);
        const QSize pixels(qRound(size.width() * scale), qRound(size.height() * scale));
        if (pixels.isEmpty()) {
            return {};
        }
        const QString key = QStringLiteral("%1x%2 %3 %4")
                                .arg(pixels.width())
                                .arg(pixels.height())
                                .arg(color.rgba(), 8, 16, QLatin1Char('0'))
                                .arg(accent.rgba(), 8, 16, QLatin1Char('0'));
        if (const auto cached = pixmaps_.constFind(key); cached != pixmaps_.cend()) {
            return *cached;
        }

        QByteArray svg = svg_;
        svg.replace("currentColor", color.name(QColor::HexRgb).toLatin1());
        svg.replace("accentColor", accent.name(QColor::HexRgb).toLatin1());
        QSvgRenderer renderer(svg);
        QImage image(pixels, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        // The icons are square: centred when the space is not.
        const int side = std::min(pixels.width(), pixels.height());
        renderer.render(&painter, QRectF((pixels.width() - side) / 2.0,
                                         (pixels.height() - side) / 2.0, side, side));
        painter.end();

        QPixmap pixmap = QPixmap::fromImage(std::move(image));
        pixmap.setDevicePixelRatio(scale);
        pixmaps_.insert(key, pixmap);
        return pixmap;
    }

    QString iconName() override { return name_; }
    QString key() const override { return QStringLiteral("tsuzuku.themed"); }
    QIconEngine* clone() const override { return new ThemedIconEngine(name_, svg_, faint_); }
    bool isNull() override { return svg_.isEmpty(); }

private:
    static QColor ColorFor(QIcon::Mode mode)
    {
        const QPalette palette = QGuiApplication::palette();
        switch (mode) {
            case QIcon::Disabled:
                return palette.color(QPalette::Disabled, QPalette::WindowText);
            case QIcon::Selected:
                return palette.color(QPalette::Active, QPalette::HighlightedText);
            case QIcon::Normal:
            case QIcon::Active:
                break;
        }
        return palette.color(QPalette::Active, QPalette::WindowText);
    }

    QString name_;
    QByteArray svg_;
    bool faint_ = false;
    QHash<QString, QPixmap> pixmaps_;
};

QIcon MakeThemedIcon(const QString& name, bool faint)
{
    QFile file(QStringLiteral(":/icons/%1.svg").arg(name));
    if (!file.open(QIODevice::ReadOnly)) {
        qCWarning(lcUi).noquote() << "No icon named" << name;
        return {};
    }
    return QIcon(new ThemedIconEngine(name, file.readAll(), faint));
}

}  // namespace

QIcon ThemedIcon(const QString& name)
{
    return MakeThemedIcon(name, false);
}

QIcon FaintThemedIcon(const QString& name)
{
    return MakeThemedIcon(name, true);
}

QIcon AppIcon()
{
    return ThemedIcon(QStringLiteral("tsuzuku"));
}

int ToolBarIconSide(const QFont& font)
{
    constexpr int kSmallest = 16;
    constexpr int kStep = 8;
    const int line = QFontMetrics(font).height();
    return std::max(kSmallest, line / kStep * kStep);
}

}  // namespace tsuzuku
