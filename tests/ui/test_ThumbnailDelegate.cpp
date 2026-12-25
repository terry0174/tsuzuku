#include <QApplication>
#include <QFontMetrics>
#include <QIcon>
#include <QIconEngine>
#include <QImage>
#include <QMap>
#include <QPainter>
#include <QPixmap>
#include <QStandardItemModel>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QTest>

#include <utility>

#include "ui/Appearance.h"
#include "ui/Theme.h"
#include "ui/ThumbnailDelegate.h"
#include "ui/ThumbnailModel.h"

namespace tsuzuku {

namespace {

constexpr int kThumbnailSize = 64;

const ThemeColors& ThemeByName(const QByteArray& name)
{
    return name == "dark" ? DarkTheme() : LightTheme();
}

using State = ThumbnailModel::ThumbnailState;

// The square for the image in a cell of kThumbnailSize: the padding is 6.
const QRect kSquare(6, 6, kThumbnailSize, kThumbnailSize);

QImage Filled(QSize size, QColor color)
{
    QImage image(size, QImage::Format_RGB32);
    image.fill(color);
    return image;
}

QIcon RedIcon()
{
    QPixmap pixmap(64, 64);
    pixmap.fill(Qt::red);
    return QIcon(pixmap);
}

// The roles of an item with a thumbnail state.
QMap<int, QVariant> Roles(NodeKind kind, State state, const QImage& thumbnail = QImage())
{
    return {{ThumbnailModel::KindRole, int(kind)},
            {ThumbnailModel::ThumbnailStateRole, int(state)},
            {ThumbnailModel::ThumbnailRole, thumbnail},
            {Qt::DecorationRole, RedIcon()}};
}

// An item named "name" with roles.
QStandardItem* ItemWith(const QMap<int, QVariant>& roles)
{
    auto* item = new QStandardItem(QStringLiteral("name"));
    for (auto it = roles.cbegin(); it != roles.cend(); ++it) {
        item->setData(it.value(), it.key());
    }
    return item;
}

// The item at index drawn over the content colour by delegate, whose
// thumbnail size is thumbnail_size, on a screen of scale (device pixels per
// pixel).
QImage PaintIndex(const ThumbnailDelegate& delegate, const QModelIndex& index, qreal scale,
                  int thumbnail_size)
{
    QStyleOptionViewItem option;
    option.font = QApplication::font();
    option.fontMetrics = QFontMetrics(option.font);
    option.palette = QApplication::palette();
    option.state = QStyle::State_Enabled | QStyle::State_Active;
    const QSize cell = ThumbnailDelegate::ComputeLayout(thumbnail_size, option.fontMetrics).cell;
    option.rect = QRect(QPoint(0, 0), cell);

    QImage image(cell * scale, QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(scale);
    image.fill(CurrentTheme().content);
    QPainter painter(&image);
    delegate.paint(&painter, option, index);
    painter.end();
    return image;
}

// An icon whose image is red, counting how many times the image is made:
// QIcon::pixmap() and QIcon::paint() both come here.
class CountingIconEngine : public QIconEngine {
public:
    explicit CountingIconEngine(int* made) : made_(made) {}

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode /*mode*/,
               QIcon::State /*state*/) override
    {
        ++*made_;
        painter->fillRect(rect, Qt::red);
    }
    QIconEngine* clone() const override { return new CountingIconEngine(made_); }

private:
    int* made_;
};

// An icon with a large image only, which it gives for every size and scale
// to be scaled down as it is drawn, as Qt's engine for Windows' file icons
// does (QAbstractFileIconEngine).
class LargeImageEngine : public QIconEngine {
public:
    explicit LargeImageEngine(QPixmap image) : image_(std::move(image)) {}

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override
    {
        painter->drawPixmap(
            rect, scaledPixmap(rect.size(), mode, state, painter->device()->devicePixelRatio()));
    }
    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1.0);
    }
    QPixmap scaledPixmap(const QSize& /*size*/, QIcon::Mode /*mode*/, QIcon::State /*state*/,
                         qreal /*scale*/) override
    {
        return image_;
    }
    QList<QSize> availableSizes(QIcon::Mode /*mode*/, QIcon::State /*state*/) override
    {
        return {image_.size()};
    }
    QIconEngine* clone() const override { return new LargeImageEngine(image_); }

private:
    QPixmap image_;
};

// Whether every pixel of image in rect has the colour.
bool AllOf(const QImage& image, const QRect& rect, const QColor& color)
{
    for (int y = rect.top(); y <= rect.bottom(); ++y) {
        for (int x = rect.left(); x <= rect.right(); ++x) {
            if (image.pixelColor(x, y) != color) {
                return false;
            }
        }
    }
    return true;
}

// Whether a pixel of image in rect has the colour, as the lines of an icon
// drawn in it have (their edges mix with the background).
bool AnyOf(const QImage& image, const QRect& rect, const QColor& color)
{
    for (int y = rect.top(); y <= rect.bottom(); ++y) {
        for (int x = rect.left(); x <= rect.right(); ++x) {
            if (image.pixelColor(x, y) == color) {
                return true;
            }
        }
    }
    return false;
}

}  // namespace

class TestThumbnailDelegate : public QObject {
    Q_OBJECT

private slots:
    void colorsFor_state_followsVsCodeLists_data();
    void colorsFor_state_followsVsCodeLists();
    void paint_selectedWithFocus_drawsRoundedBoxWithOutline();
    void paint_selectedElsewhere_drawsBoxWithoutOutline();
    void paint_hovered_drawsHoverBox();
    void paint_normal_drawsNoBox();
    void paint_readyImage_isCentredInAFrame();
    void paint_readyImageOnHighDpiScreen_isDrawnPixelForPixel();
    void paint_smallImage_isNotEnlarged();
    void paint_loading_drawsAFaintPlaceholder();
    void paint_failed_drawsTheErrorIcon();
    void paint_folderWithCover_drawsTheCoverWithTheFolderIconInTheCorner();
    void paint_folderWithoutCover_drawsTheSystemIcon();
    void paint_archive_drawsTheSystemIcon();
    void paint_archiveWithCover_drawsTheArchiveMarkInTheCorner();
    void paint_archiveThatCannotBeOpened_drawsTheErrorIcon();
    void paint_failedOnWhatIsNotSupported_drawsTheUnsupportedIcon();
    void paint_failedOnALimit_drawsTheTooLargeIcon();
    void paint_largeIconWithOnlyASmallImageInTheCorner_drawsTheSmallImageCentred();
    void paint_largeIconFilled_isScaledToTheIconArea();
    void paint_systemIcon_isMadeOncePerIconSizeAndScale();
    void paint_systemIcon_looksAsTheIconDrawsItself();
    void paint_manySystemIcons_keepsTheirImagesWithinABound();
    void paint_cutItem_isFaint();
    void paint_hiddenItem_isFaintWithAMarkOnTheTopLeft();
    void paint_bookReadLast_drawsItsPageAtTheTopRightOfTheCover();
    void paint_bookReadToTheEnd_drawsACheckInADisc();
    void paint_bookReadLastOnASmallCover_drawsTheLabelAlone();
    void paint_bookReadLast_labelGrowsWithTheThumbnailsAsTheMarkDoes();
    void sizeHint_nameFontSize_setsTheHeightOfTheNames();
    void sizeHint_showFolders_aLineMoreUnderTheNames();

private:
    // One cell drawn over the content colour.
    QImage PaintCell(QStyle::State state) const;
    // An item with roles, drawn on a screen of scale (device pixels per pixel).
    QImage PaintItem(const QMap<int, QVariant>& roles, qreal scale = 1.0,
                     int thumbnail_size = kThumbnailSize) const;
};

void TestThumbnailDelegate::sizeHint_nameFontSize_setsTheHeightOfTheNames()
{
    ThumbnailDelegate delegate;
    delegate.SetThumbnailSize(kThumbnailSize);
    QStyleOptionViewItem option;
    option.font = QApplication::font();
    option.fontMetrics = QFontMetrics(option.font);
    const QSize interface_size = delegate.sizeHint(option, {});
    QCOMPARE(interface_size,
             ThumbnailDelegate::ComputeLayout(kThumbnailSize, option.fontMetrics).cell);
    // Larger names: taller cells; the width follows the thumbnail size only.
    delegate.SetNameFontSize(option.font.pointSize() * 3);
    const QSize larger = delegate.sizeHint(option, {});
    QVERIFY(larger.height() > interface_size.height());
    QCOMPARE(larger.width(), interface_size.width());
    delegate.SetNameFontSize(0);  // the interface's again
    QCOMPARE(delegate.sizeHint(option, {}), interface_size);
}

// docs/milestones/M29-search-covers-sort.md, 設計重點 2.4: the folder of a
// result of a search of the subfolders under its name.
void TestThumbnailDelegate::sizeHint_showFolders_aLineMoreUnderTheNames()
{
    ThumbnailDelegate delegate;
    delegate.SetThumbnailSize(kThumbnailSize);
    QStyleOptionViewItem option;
    option.font = QApplication::font();
    option.fontMetrics = QFontMetrics(option.font);
    const QSize names = delegate.sizeHint(option, {});
    delegate.SetShowFolders(true);
    const QSize folders = delegate.sizeHint(option, {});
    const QFontMetrics metrics(delegate.NameFont(option.font));
    QCOMPARE(folders.height(), names.height() + metrics.lineSpacing());
    QCOMPARE(folders.width(), names.width());
    QCOMPARE(ThumbnailDelegate::ComputeLayout(kThumbnailSize, metrics, true, true).name_height,
             3 * metrics.lineSpacing());
    // Without names, no folders either: they are in the tooltips.
    QCOMPARE(ThumbnailDelegate::ComputeLayout(kThumbnailSize, metrics, false, true).cell,
             ThumbnailDelegate::ComputeLayout(kThumbnailSize, metrics, false).cell);
    delegate.SetShowFolders(false);
    QCOMPARE(delegate.sizeHint(option, {}), names);
}

QImage TestThumbnailDelegate::PaintCell(QStyle::State state) const
{
    QStandardItemModel model;
    model.appendRow(new QStandardItem(QStringLiteral("name")));
    ThumbnailDelegate delegate;
    delegate.SetThumbnailSize(kThumbnailSize);

    QStyleOptionViewItem option;
    option.font = QApplication::font();
    option.fontMetrics = QFontMetrics(option.font);
    option.palette = QApplication::palette();
    option.state = state | QStyle::State_Enabled | QStyle::State_Active;
    const QSize cell = ThumbnailDelegate::ComputeLayout(kThumbnailSize, option.fontMetrics).cell;
    option.rect = QRect(QPoint(0, 0), cell);

    QImage image(cell, QImage::Format_ARGB32_Premultiplied);
    image.fill(CurrentTheme().content);
    QPainter painter(&image);
    delegate.paint(&painter, option, model.index(0, 0));
    painter.end();
    return image;
}

QImage TestThumbnailDelegate::PaintItem(const QMap<int, QVariant>& roles, qreal scale,
                                        int thumbnail_size) const
{
    QStandardItemModel model;
    model.appendRow(ItemWith(roles));
    ThumbnailDelegate delegate;
    delegate.SetThumbnailSize(thumbnail_size);
    return PaintIndex(delegate, model.index(0, 0), scale, thumbnail_size);
}

void TestThumbnailDelegate::colorsFor_state_followsVsCodeLists_data()
{
    QTest::addColumn<QByteArray>("theme");
    QTest::addColumn<int>("state");
    QTest::addColumn<QColor>("background");
    QTest::addColumn<QColor>("outline");
    QTest::addColumn<QColor>("text");

    const int enabled = QStyle::State_Enabled;
    const int selected = enabled | QStyle::State_Selected;
    const int focus = enabled | QStyle::State_HasFocus;
    const int hover = enabled | QStyle::State_MouseOver;
    for (const QByteArray& name : {QByteArray("dark"), QByteArray("light")}) {
        const ThemeColors& c = ThemeByName(name);
        const auto row = [&name](const char* what) -> QTestData& {
            return QTest::newRow(qPrintable(
                QStringLiteral("%1: %2").arg(QString::fromLatin1(name), QLatin1String(what))));
        };
        row("normal") << name << enabled << QColor() << QColor() << c.text;
        row("hovered") << name << hover << c.list_hover << QColor() << c.text;
        // The list has the focus: the selection colour and the accent outline.
        row("selected") << name << (selected | focus) << c.list_selection << c.accent
                        << c.list_selection_text;
        row("selected and hovered") << name << (selected | focus | hover) << c.list_selection
                                    << c.accent << c.list_selection_text;
        // The focus is elsewhere (the location field, another window): grey.
        row("selected elsewhere") << name << selected << c.list_inactive_selection << QColor()
                                  << c.list_inactive_selection_text;
        // The current item without a selection still shows where the focus is.
        row("current, not selected") << name << focus << QColor() << c.accent << c.text;
        // A disabled list dims the names, as the style did.
        row("disabled") << name << 0 << QColor() << QColor()
                        << BlendOver(c.text_disabled, c.content);
    }
}

void TestThumbnailDelegate::colorsFor_state_followsVsCodeLists()
{
    QFETCH(QByteArray, theme);
    QFETCH(int, state);
    QFETCH(QColor, background);
    QFETCH(QColor, outline);
    QFETCH(QColor, text);
    const ThumbnailDelegate::CellColors colors =
        ThumbnailDelegate::ColorsFor(QStyle::State(state), ThemeByName(theme));
    QCOMPARE(colors.background, background);
    QCOMPARE(colors.outline, outline);
    QCOMPARE(colors.text, text);
}

void TestThumbnailDelegate::paint_selectedWithFocus_drawsRoundedBoxWithOutline()
{
    ApplyTheme(ThemePreference::Dark);
    const ThemeColors& colors = DarkTheme();
    const QImage image = PaintCell(QStyle::State_Selected | QStyle::State_HasFocus);
    const int middle = image.width() / 2;

    // A gap of 2 pixels around the box, so that neighbouring cells do not touch.
    QCOMPARE(image.pixelColor(middle, 1), colors.content);
    QCOMPARE(image.pixelColor(1, image.height() / 2), colors.content);
    // A 1-pixel outline, then the selection colour.
    QCOMPARE(image.pixelColor(middle, 2), colors.accent);
    QCOMPARE(image.pixelColor(middle, 4), colors.list_selection);
    QCOMPARE(image.pixelColor(middle, image.height() - 3), colors.accent);
    // Rounded: the very corner of the box is not filled.
    QCOMPARE(image.pixelColor(2, 2), colors.content);
}

void TestThumbnailDelegate::paint_selectedElsewhere_drawsBoxWithoutOutline()
{
    ApplyTheme(ThemePreference::Light);
    const ThemeColors& colors = LightTheme();
    const QImage image = PaintCell(QStyle::State_Selected);
    const int middle = image.width() / 2;

    QCOMPARE(image.pixelColor(middle, 1), colors.content);
    QCOMPARE(image.pixelColor(middle, 2), colors.list_inactive_selection);
    QCOMPARE(image.pixelColor(middle, 4), colors.list_inactive_selection);
}

void TestThumbnailDelegate::paint_hovered_drawsHoverBox()
{
    ApplyTheme(ThemePreference::Dark);
    const ThemeColors& colors = DarkTheme();
    const QImage image = PaintCell(QStyle::State_MouseOver);
    const int middle = image.width() / 2;

    QCOMPARE(image.pixelColor(middle, 1), colors.content);
    QCOMPARE(image.pixelColor(middle, 2), colors.list_hover);
    QCOMPARE(image.pixelColor(middle, 4), colors.list_hover);
}

void TestThumbnailDelegate::paint_normal_drawsNoBox()
{
    ApplyTheme(ThemePreference::Dark);
    const QImage image = PaintCell(QStyle::State_None);
    QCOMPARE(image.pixelColor(image.width() / 2, 4), DarkTheme().content);
}

void TestThumbnailDelegate::paint_readyImage_isCentredInAFrame()
{
    // 64 x 48 in the 64 x 64 square: rows 14 to 61, with a 1-pixel frame
    // around it so that white pages stand apart from a white background.
    ApplyTheme(ThemePreference::Light);
    const ThemeColors& colors = LightTheme();
    const QImage image =
        PaintItem(Roles(NodeKind::Image, State::Ready, Filled(QSize(64, 48), Qt::white)));
    QVERIFY(AllOf(image, QRect(6, 14, 64, 48), Qt::white));
    QVERIFY(AllOf(image, QRect(6, 13, 64, 1), colors.thumbnail_border));
    QVERIFY(AllOf(image, QRect(6, 62, 64, 1), colors.thumbnail_border));
    QVERIFY(AllOf(image, QRect(5, 14, 1, 48), colors.thumbnail_border));
    QVERIFY(AllOf(image, QRect(70, 14, 1, 48), colors.thumbnail_border));
    QVERIFY(AllOf(image, QRect(6, 6, 64, 7), colors.content));  // above the frame
}

void TestThumbnailDelegate::paint_cutItem_isFaint()
{
    // Cut and not pasted yet: faint, as Explorer draws it.
    ApplyTheme(ThemePreference::Light);
    const QColor content = LightTheme().content;
    QMap<int, QVariant> roles =
        Roles(NodeKind::Image, State::Ready, Filled(QSize(64, 48), Qt::black));
    QVERIFY(AllOf(PaintItem(roles), QRect(6, 14, 64, 48), Qt::black));
    roles.insert(ThumbnailModel::CutRole, true);
    const QImage cut = PaintItem(roles);
    // Half way between the image and the background, all over the image.
    const QColor faint = cut.pixelColor(38, 38);
    QVERIFY2(qAbs(faint.red() - content.red() / 2) <= 2, qPrintable(faint.name()));
    QVERIFY2(qAbs(faint.green() - content.green() / 2) <= 2, qPrintable(faint.name()));
    QVERIFY2(qAbs(faint.blue() - content.blue() / 2) <= 2, qPrintable(faint.name()));
    QVERIFY(AllOf(cut, QRect(6, 14, 64, 48), faint));
}

// Shown (docs/milestones/M29-search-covers-sort.md, 設計重點 6): faint as a
// cut item is, and with a mark on the image's top left corner, which a cut
// item has not.
void TestThumbnailDelegate::paint_hiddenItem_isFaintWithAMarkOnTheTopLeft()
{
    ApplyTheme(ThemePreference::Light);
    const QMap<int, QVariant> image =
        Roles(NodeKind::Image, State::Ready, Filled(QSize(64, 48), Qt::black));
    QMap<int, QVariant> cut = image;
    cut.insert(ThumbnailModel::CutRole, true);
    QMap<int, QVariant> hidden = image;
    hidden.insert(ThumbnailModel::HiddenRole, true);
    const QImage cut_item = PaintItem(cut);
    const QImage hidden_item = PaintItem(hidden);
    QCOMPARE(hidden_item.size(), cut_item.size());
    const QRect corner(6, 14, 24, 24);  // the image's top left
    int different = 0;
    for (int y = 0; y < hidden_item.height(); ++y) {
        for (int x = 0; x < hidden_item.width(); ++x) {
            if (hidden_item.pixel(x, y) != cut_item.pixel(x, y)) {
                QVERIFY2(corner.contains(x, y), qPrintable(QStringLiteral("%1, %2").arg(x).arg(y)));
                ++different;
            }
        }
    }
    QVERIFY(different > 20);
}

void TestThumbnailDelegate::paint_readyImageOnHighDpiScreen_isDrawnPixelForPixel()
{
    // At a scale of 2 the thumbnail has twice the pixels and the same logical
    // size: drawn without scaling, with a frame of one device pixel.
    ApplyTheme(ThemePreference::Dark);
    QImage thumbnail = Filled(QSize(128, 96), Qt::red);
    for (int x = 0; x < thumbnail.width(); ++x) {
        thumbnail.setPixelColor(x, 0, Qt::blue);  // its first row
    }
    const QImage image = PaintItem(Roles(NodeKind::Image, State::Ready, thumbnail), 2.0);
    // The square is at 12, 12 in device pixels, 128 high: the image starts at 28.
    QVERIFY(AllOf(image, QRect(12, 28, 128, 1), Qt::blue));
    QVERIFY(AllOf(image, QRect(12, 29, 128, 95), Qt::red));
    QVERIFY(AllOf(image, QRect(12, 27, 128, 1), DarkTheme().thumbnail_border));
    QVERIFY(AllOf(image, QRect(12, 26, 128, 1), DarkTheme().content));
}

void TestThumbnailDelegate::paint_smallImage_isNotEnlarged()
{
    ApplyTheme(ThemePreference::Dark);
    const QImage image =
        PaintItem(Roles(NodeKind::Image, State::Ready, Filled(QSize(16, 12), Qt::green)));
    QVERIFY(AllOf(image, QRect(30, 32, 16, 12), Qt::green));
    QVERIFY(AllOf(image, QRect(28, 32, 1, 12), DarkTheme().content));
}

void TestThumbnailDelegate::paint_loading_drawsAFaintPlaceholder()
{
    // A small image icon in the faint text colour, in the middle of the square.
    ApplyTheme(ThemePreference::Dark);
    const ThemeColors& colors = DarkTheme();
    const QImage image = PaintItem(Roles(NodeKind::Image, State::Loading));
    const QRect icon(30, 30, 16, 16);
    int drawn = 0;
    for (int y = kSquare.top(); y <= kSquare.bottom(); ++y) {
        for (int x = kSquare.left(); x <= kSquare.right(); ++x) {
            if (image.pixelColor(x, y) != colors.content) {
                QVERIFY2(icon.contains(x, y), qPrintable(QStringLiteral("%1, %2").arg(x).arg(y)));
                ++drawn;
            }
        }
    }
    QVERIFY(drawn > 0);
    // Not the system icon of the item.
    QVERIFY(image.pixelColor(38, 38) != QColor(Qt::red));
}

void TestThumbnailDelegate::paint_failed_drawsTheErrorIcon()
{
    // A cracked picture in VS Code's error colour (#F85149).
    ApplyTheme(ThemePreference::Dark);
    const QImage image = PaintItem(Roles(NodeKind::Image, State::Failed));
    bool error_colour = false;
    for (int y = 30; y < 46; ++y) {
        for (int x = 30; x < 46; ++x) {
            const QColor color = image.pixelColor(x, y);
            error_colour = error_colour || (color.red() > 200 && color.green() > 50 &&
                                            color.green() < 110 && color.blue() < 110);
        }
    }
    QVERIFY(error_colour);
}

void TestThumbnailDelegate::paint_folderWithCover_drawsTheCoverWithTheFolderIconInTheCorner()
{
    // A 48 x 64 cover fills the square's height (columns 14 to 61); the
    // folder icon, a quarter of the square, covers its bottom left corner and
    // stands out a little to the left.
    ApplyTheme(ThemePreference::Dark);
    const QImage image =
        PaintItem(Roles(NodeKind::Folder, State::Ready, Filled(QSize(48, 64), Qt::green)));
    QVERIFY(AllOf(image, QRect(14, 6, 48, 40), Qt::green));
    QVERIFY(AllOf(image, QRect(12, 54, 16, 16), Qt::red));    // the folder icon
    QVERIFY(AllOf(image, QRect(30, 54, 32, 16), Qt::green));  // the rest of the cover
}

void TestThumbnailDelegate::paint_folderWithoutCover_drawsTheSystemIcon()
{
    // Without a cover, or while it is looked for, or when it failed: the
    // folder's icon at its usual size, half of the square.
    ApplyTheme(ThemePreference::Dark);
    for (const State state : {State::Loading, State::NoCover, State::Failed}) {
        const QImage image = PaintItem(Roles(NodeKind::Folder, state));
        QVERIFY(AllOf(image, QRect(22, 22, 32, 32), Qt::red));
        QVERIFY(AllOf(image, QRect(6, 6, 64, 15), DarkTheme().content));
    }
}

void TestThumbnailDelegate::paint_archiveWithCover_drawsTheArchiveMarkInTheCorner()
{
    // As a folder's cover (paint_folderWithCover...), with the archive's mark
    // (resources/icons/archive.svg, amber #E8B03C) instead of the folder's icon.
    ApplyTheme(ThemePreference::Dark);
    const QImage image =
        PaintItem(Roles(NodeKind::Archive, State::Ready, Filled(QSize(48, 64), Qt::green)));
    QVERIFY(AllOf(image, QRect(30, 54, 32, 16), Qt::green));  // the rest of the cover
    bool amber = false;
    for (int y = 54; y < 70; ++y) {
        for (int x = 12; x < 28; ++x) {
            const QColor color = image.pixelColor(x, y);
            amber = amber || (color.red() > 200 && color.green() > 150 && color.green() < 200 &&
                              color.blue() < 90);
        }
    }
    QVERIFY(amber);
}

void TestThumbnailDelegate::paint_archiveThatCannotBeOpened_drawsTheErrorIcon()
{
    ApplyTheme(ThemePreference::Dark);
    const QImage image = PaintItem(Roles(NodeKind::Archive, State::CannotOpen));
    bool error_colour = false;
    for (int y = 30; y < 46; ++y) {
        for (int x = 30; x < 46; ++x) {
            const QColor color = image.pixelColor(x, y);
            error_colour = error_colour || (color.red() > 200 && color.green() > 50 &&
                                            color.green() < 110 && color.blue() < 110);
        }
    }
    QVERIFY(error_colour);
}

void TestThumbnailDelegate::paint_failedOnWhatIsNotSupported_drawsTheUnsupportedIcon()
{
    // Not the error icon (docs/milestones/M17-rar-7z.md, M17-02): a circle
    // crossed out in VS Code's warning colour (#BF8803), for an image of a
    // format without a decoder or encrypted, and for an archive encrypted.
    ApplyTheme(ThemePreference::Dark);
    const QColor unsupported(0xBF, 0x88, 0x03);
    const QColor error(0xF8, 0x51, 0x49);
    const QRect icon(30, 30, 16, 16);
    for (const auto& [kind, state] : {std::pair{NodeKind::Image, State::Failed},
                                      std::pair{NodeKind::Archive, State::CannotOpen}}) {
        QMap<int, QVariant> roles = Roles(kind, state);
        QVERIFY(AnyOf(PaintItem(roles), icon, error));
        roles.insert(ThumbnailModel::UnsupportedRole, true);
        const QImage image = PaintItem(roles);
        QVERIFY(AnyOf(image, icon, unsupported));
        QVERIFY(!AnyOf(image, kSquare, error));
    }
}

void TestThumbnailDelegate::paint_failedOnALimit_drawsTheTooLargeIcon()
{
    // Expected, not the error icon (docs/milestones/M25-fixes-and-release.md,
    // M25-02, the owner): a picture with an arrow across it in a blue
    // (#3794FF), for an image of more pixels than the limit and an archive
    // larger than is read.
    ApplyTheme(ThemePreference::Dark);
    const QColor too_large(0x37, 0x94, 0xFF);
    const QColor error(0xF8, 0x51, 0x49);
    const QRect icon(30, 30, 16, 16);
    for (const auto& [kind, state] : {std::pair{NodeKind::Image, State::Failed},
                                      std::pair{NodeKind::Archive, State::CannotOpen}}) {
        QMap<int, QVariant> roles = Roles(kind, state);
        roles.insert(ThumbnailModel::TooLargeRole, true);
        const QImage image = PaintItem(roles);
        QVERIFY(AnyOf(image, icon, too_large));
        QVERIFY(!AnyOf(image, kSquare, error));
    }
}

void TestThumbnailDelegate::paint_archive_drawsTheSystemIcon()
{
    ApplyTheme(ThemePreference::Dark);
    const QImage image = PaintItem(Roles(NodeKind::Archive, State::None));
    QVERIFY(AllOf(image, QRect(22, 22, 32, 32), Qt::red));
}

void TestThumbnailDelegate::
    paint_largeIconWithOnlyASmallImageInTheCorner_drawsTheSmallImageCentred()
{
    // Windows' 256-pixel image of an icon that has no large one: its small
    // image in the top-left corner, the rest transparent (M5-01, the .zip
    // icon of 7-Zip). Scaled down to the icon area it was a speck in the
    // corner; the small image is drawn instead, at its own size.
    ApplyTheme(ThemePreference::Dark);
    QPixmap small(32, 32);
    small.fill(Qt::red);
    QPixmap jumbo(256, 256);
    jumbo.fill(Qt::transparent);
    {
        QPainter painter(&jumbo);
        painter.drawPixmap(0, 0, small);
    }
    QIcon icon;
    icon.addPixmap(small);
    icon.addPixmap(jumbo);
    QMap<int, QVariant> roles = Roles(NodeKind::Archive, State::None);
    roles[Qt::DecorationRole] = icon;
    const QImage image = PaintItem(roles, 1.0, 200);
    // The square: 200 x 200 inside a padding of 6.
    const QRect square(6, 6, 200, 200);
    const QRect centre =
        QStyle::alignedRect(Qt::LeftToRight, Qt::AlignCenter, QSize(32, 32), square);
    QVERIFY(AllOf(image, centre, Qt::red));
    QVERIFY(image.pixelColor(square.topLeft() + QPoint(55, 55)) != QColor(Qt::red));
}

void TestThumbnailDelegate::paint_largeIconFilled_isScaledToTheIconArea()
{
    // A real large icon (a folder's) keeps filling the icon area: half the
    // square, here 100 x 100 in the middle.
    ApplyTheme(ThemePreference::Dark);
    QPixmap large(256, 256);
    large.fill(Qt::red);
    QMap<int, QVariant> roles = Roles(NodeKind::Archive, State::None);
    roles[Qt::DecorationRole] = QIcon(large);
    const QImage image = PaintItem(roles, 1.0, 200);
    QVERIFY(AllOf(image, QRect(56, 56, 100, 100), Qt::red));
}

void TestThumbnailDelegate::paint_systemIcon_isMadeOncePerIconSizeAndScale()
{
    // Making a system icon's image asks the system each time (on Windows, Qt
    // keeps no copy of the icon of a file name that does not exist, as the
    // model asks for: ThumbnailModel::IconFor()) and scales its largest image
    // down: about 5 ms a cell (M16.6-R1). Made once for every cell of the
    // same icon at the same size.
    ApplyTheme(ThemePreference::Dark);
    int made = 0;
    QMap<int, QVariant> roles = Roles(NodeKind::Other, State::None);
    roles[Qt::DecorationRole] = QIcon(new CountingIconEngine(&made));
    QStandardItemModel model;
    for (int row = 0; row < 3; ++row) {
        model.appendRow(ItemWith(roles));
    }
    ThumbnailDelegate delegate;
    constexpr int kSize = 200;  // the icon area: 100 x 100 in the middle of the square
    delegate.SetThumbnailSize(kSize);
    for (int row = 0; row < 3; ++row) {
        const QImage image = PaintIndex(delegate, model.index(row, 0), 1.0, kSize);
        QVERIFY(AllOf(image, QRect(56, 56, 100, 100), Qt::red));
    }
    QCOMPARE(made, 1);
    // Another size, and the same size on a screen of another scale: made
    // again for it, as sharp as before.
    delegate.SetThumbnailSize(kThumbnailSize);
    for (int row = 0; row < 3; ++row) {
        const QImage image = PaintIndex(delegate, model.index(row, 0), 1.0, kThumbnailSize);
        QVERIFY(AllOf(image, QRect(22, 22, 32, 32), Qt::red));
    }
    QCOMPARE(made, 2);
    for (int row = 0; row < 3; ++row) {
        const QImage image = PaintIndex(delegate, model.index(row, 0), 2.0, kThumbnailSize);
        QVERIFY(AllOf(image, QRect(44, 44, 64, 64), Qt::red));
    }
    QCOMPARE(made, 3);
}

void TestThumbnailDelegate::paint_systemIcon_looksAsTheIconDrawsItself()
{
    // Drawn from the image made once (paint_systemIcon_isMadeOnce...): the
    // same pixels as QIcon::paint() draws, also on a screen of a fractional
    // scale. Fine lines, which a smoother or shifted copy would change; in
    // an icon that scales its image itself (Qt's), and in one whose large
    // image is scaled down as it is drawn (Windows' file icons).
    ApplyTheme(ThemePreference::Dark);
    QImage lines(256, 256, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < lines.height(); ++y) {
        for (int x = 0; x < lines.width(); ++x) {
            lines.setPixelColor(x, y, (x + y) % 3 == 0 ? QColor(Qt::white) : QColor(x, y, 128));
        }
    }
    const QPixmap large = QPixmap::fromImage(lines);
    constexpr int kSize = 200;
    const QRect square(6, 6, kSize, kSize);
    for (const QIcon& icon : {QIcon(large), QIcon(new LargeImageEngine(large))}) {
        QMap<int, QVariant> roles = Roles(NodeKind::Other, State::None);
        roles[Qt::DecorationRole] = icon;
        for (const qreal scale : {1.0, 1.25, 1.5, 2.0}) {
            const QImage image = PaintItem(roles, scale, kSize);
            QImage expected(image.size(), image.format());
            expected.setDevicePixelRatio(scale);
            expected.fill(CurrentTheme().content);
            {
                QPainter painter(&expected);
                icon.paint(
                    &painter,
                    QStyle::alignedRect(Qt::LeftToRight, Qt::AlignCenter, QSize(100, 100), square),
                    Qt::AlignCenter, QIcon::Normal);
            }
            const QRect device(square.topLeft() * scale, square.size() * scale);
            QCOMPARE(image.copy(device), expected.copy(device));
        }
    }
}

void TestThumbnailDelegate::paint_manySystemIcons_keepsTheirImagesWithinABound()
{
    // A folder of programs or shortcuts: an icon of its own for each item
    // (ThumbnailModel::IconFor()). The images made are kept up to a bound;
    // past it, the one not drawn for the longest is let go, and made again
    // when it is drawn again.
    ApplyTheme(ThemePreference::Dark);
    int first_made = 0;
    int others_made = 0;
    QMap<int, QVariant> roles = Roles(NodeKind::Other, State::None);
    roles[Qt::DecorationRole] = QIcon(new CountingIconEngine(&first_made));
    QStandardItemModel model;
    model.appendRow(ItemWith(roles));
    // The largest icon area, 128 x 128, on a screen of scale 2: an image of
    // 256 x 256 pixels, 256 KiB.
    constexpr int kSize = 256;
    constexpr qreal kScale = 2.0;
    constexpr qint64 kImageBytes = 256 * 256 * 4;
    const int others = int(ThumbnailDelegate::kIconImagesBytes / kImageBytes) + 1;
    for (int i = 0; i < others; ++i) {
        roles[Qt::DecorationRole] = QIcon(new CountingIconEngine(&others_made));
        model.appendRow(ItemWith(roles));
    }
    ThumbnailDelegate delegate;
    delegate.SetThumbnailSize(kSize);
    PaintIndex(delegate, model.index(0, 0), kScale, kSize);
    PaintIndex(delegate, model.index(0, 0), kScale, kSize);
    QCOMPARE(first_made, 1);
    for (int row = 1; row < model.rowCount(); ++row) {
        PaintIndex(delegate, model.index(row, 0), kScale, kSize);
    }
    QCOMPARE(others_made, others);
    const QImage image = PaintIndex(delegate, model.index(0, 0), kScale, kSize);
    QCOMPARE(first_made, 2);
    QVERIFY(AllOf(image, QRect(QPoint(70, 70) * kScale, QSize(128, 128) * kScale), Qt::red));
}

void TestThumbnailDelegate::paint_bookReadLast_drawsItsPageAtTheTopRightOfTheCover()
{
    // docs/milestones/M10-progress-diagnostics.md, 圖 1: a label in the
    // colours of a button, with the page read to in them.
    ApplyTheme(ThemePreference::Dark);
    const ThemeColors& colors = DarkTheme();
    constexpr int kSize = 200;
    QMap<int, QVariant> roles =
        Roles(NodeKind::Archive, State::Ready, Filled(QSize(150, 200), Qt::green));
    const QImage plain = PaintItem(roles, 1.0, kSize);
    roles[ThumbnailModel::ReadingRole] = QStringLiteral("45 / 180");

    const QImage image = PaintItem(roles, 1.0, kSize);

    // Where the cover is, and what the label changed on it.
    QRect cover;
    QRect changed;
    for (int y = 0; y < plain.height(); ++y) {
        for (int x = 0; x < plain.width(); ++x) {
            if (plain.pixelColor(x, y) == QColor(Qt::green)) {
                cover |= QRect(x, y, 1, 1);
            }
            if (image.pixelColor(x, y) != plain.pixelColor(x, y)) {
                changed |= QRect(x, y, 1, 1);
            }
        }
    }
    QCOMPARE(cover.size(), QSize(150, 200));
    const auto describe = [](const QRect& rect) {
        return QStringLiteral("%1,%2 %3x%4")
            .arg(rect.x())
            .arg(rect.y())
            .arg(rect.width())
            .arg(rect.height());
    };
    // At the top right of the cover, inside it, not across it. How wide
    // depends on the font: the tests' (offscreen) has glyphs as wide as high.
    QVERIFY2(cover.contains(changed), qPrintable(describe(changed)));
    QVERIFY2(changed.right() >= cover.right() - 8 && changed.top() <= cover.top() + 8,
             qPrintable(describe(changed)));
    QVERIFY2(changed.width() < cover.width() && changed.height() < 40,
             qPrintable(describe(changed)));
    // The button's colour, and the text's.
    int label = 0;
    int text = 0;
    for (int y = changed.top(); y <= changed.bottom(); ++y) {
        for (int x = changed.left(); x <= changed.right(); ++x) {
            const QColor color = image.pixelColor(x, y);
            label += color == colors.button;
            text += color.lightness() > 200;
        }
    }
    QVERIFY2(label > 100, qPrintable(QString::number(label)));
    QVERIFY2(text > 10, qPrintable(QString::number(text)));
}

void TestThumbnailDelegate::paint_bookReadToTheEnd_drawsACheckInADisc()
{
    // docs/milestones/M30-startup-history.md, M30-15: read to the end, a disc
    // where the label of the page read to is, as high as it, in its colour,
    // with a check in the text's colour.
    ApplyTheme(ThemePreference::Dark);
    const ThemeColors& colors = DarkTheme();
    constexpr int kSize = 200;
    QMap<int, QVariant> roles =
        Roles(NodeKind::Archive, State::Ready, Filled(QSize(150, 200), Qt::green));
    const QImage plain = PaintItem(roles, 1.0, kSize);
    roles[ThumbnailModel::ReadToTheEndRole] = true;

    const QImage image = PaintItem(roles, 1.0, kSize);

    QRect cover;
    QRect changed;
    for (int y = 0; y < plain.height(); ++y) {
        for (int x = 0; x < plain.width(); ++x) {
            if (plain.pixelColor(x, y) == QColor(Qt::green)) {
                cover |= QRect(x, y, 1, 1);
            }
            if (image.pixelColor(x, y) != plain.pixelColor(x, y)) {
                changed |= QRect(x, y, 1, 1);
            }
        }
    }
    const QString where = QStringLiteral("%1,%2 %3x%4")
                              .arg(changed.x())
                              .arg(changed.y())
                              .arg(changed.width())
                              .arg(changed.height());
    QVERIFY2(!changed.isEmpty() && cover.contains(changed), qPrintable(where));
    QVERIFY2(changed.right() >= cover.right() - 8 && changed.top() <= cover.top() + 8,
             qPrintable(where));
    // As high as the label (half the archive's mark, 48 at this size), and
    // as wide: a disc.
    QVERIFY2(qAbs(changed.height() - 24) <= 2 && qAbs(changed.width() - changed.height()) <= 2,
             qPrintable(where));
    int disc = 0;
    int check = 0;
    for (int y = changed.top(); y <= changed.bottom(); ++y) {
        for (int x = changed.left(); x <= changed.right(); ++x) {
            const QColor color = image.pixelColor(x, y);
            disc += color == colors.button;
            check += color == colors.button_text;
        }
    }
    QVERIFY2(disc > 100, qPrintable(QString::number(disc)));
    QVERIFY2(check > 5, qPrintable(QString::number(check)));
}

void TestThumbnailDelegate::paint_bookReadLastOnASmallCover_drawsTheLabelAlone()
{
    // The page read to does not fit on a small thumbnail: the label alone,
    // small, at the same corner (the tooltip has the page).
    ApplyTheme(ThemePreference::Dark);
    const ThemeColors& colors = DarkTheme();
    QMap<int, QVariant> roles =
        Roles(NodeKind::Folder, State::Ready, Filled(QSize(48, 64), Qt::green));
    roles[ThumbnailModel::ReadingRole] = QStringLiteral("45 / 180");

    const QImage image = PaintItem(roles);

    // The cover: 48 x 64 in the middle of the square at (6, 6).
    const QRect cover(6 + 8, 6, 48, 64);
    QRect drawn;
    for (int y = cover.top(); y <= cover.bottom(); ++y) {
        for (int x = cover.left(); x <= cover.right(); ++x) {
            if (image.pixelColor(x, y) == colors.button) {
                drawn |= QRect(x, y, 1, 1);
            }
        }
    }
    QVERIFY(!drawn.isEmpty());
    QVERIFY2(drawn.right() >= cover.right() - 6 && drawn.top() <= cover.top() + 6,
             qPrintable(QStringLiteral("%1,%2 %3x%4")
                            .arg(drawn.x())
                            .arg(drawn.y())
                            .arg(drawn.width())
                            .arg(drawn.height())));
    QVERIFY(drawn.width() <= cover.width() / 2);
    QVERIFY(drawn.height() <= cover.height() / 4);
}

void TestThumbnailDelegate::paint_bookReadLast_labelGrowsWithTheThumbnailsAsTheMarkDoes()
{
    // M10-01: as large as half the mark at the bottom left (the archive's
    // icon, a quarter of the thumbnail up to 64 pixels), the text in
    // proportion. A short page, so that it fits also with the tests' font,
    // whose glyphs are as wide as high.
    ApplyTheme(ThemePreference::Dark);
    const ThemeColors& colors = DarkTheme();
    const auto label_height = [this, &colors](int size) {
        QMap<int, QVariant> roles =
            Roles(NodeKind::Archive, State::Ready, Filled(QSize(size * 3 / 4, size), Qt::green));
        roles[ThumbnailModel::ReadingRole] = QStringLiteral("1 / 2");
        const QImage image = PaintItem(roles, 1.0, size);
        // The label's rows: those with its colour in the top half.
        int rows = 0;
        for (int y = 0; y < image.height() / 2; ++y) {
            for (int x = 0; x < image.width(); ++x) {
                if (image.pixelColor(x, y) == colors.button) {
                    ++rows;
                    break;
                }
            }
        }
        return rows;
    };

    const int at_128 = label_height(128);  // the mark 32 pixels
    const int at_200 = label_height(200);  // 48
    const int at_320 = label_height(320);  // 64

    QVERIFY2(qAbs(at_128 - 16) <= 2, qPrintable(QString::number(at_128)));
    QVERIFY2(qAbs(at_200 - 24) <= 2, qPrintable(QString::number(at_200)));
    QVERIFY2(qAbs(at_320 - 32) <= 2, qPrintable(QString::number(at_320)));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestThumbnailDelegate)
#include "test_ThumbnailDelegate.moc"
