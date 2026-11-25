#include <QColor>
#include <QImage>
#include <QLabel>
#include <QPixmap>
#include <QTest>

#include "archive/ArchiveFactory.h"
#include "ui/ErrorText.h"
#include "ui/PageErrorView.h"

namespace tsuzuku {

namespace {

// The colours of the icons (resources/icons): VS Code's error colour, and
// its warning colour for what is not supported (docs/milestones/
// M17-rar-7z.md, M17-02).
const QColor kErrorColour(0xF8, 0x51, 0x49);
const QColor kUnsupportedColour(0xBF, 0x88, 0x03);

const VfsPath kArchive{QStringLiteral("D:/漫畫/第01卷.cbr"), QString()};
const VfsPath kPage{QStringLiteral("D:/漫畫/第01卷.cbr"), QStringLiteral("001.jpg")};

LoadError ReadFailure(VfsError::Kind kind, const QString& detail)
{
    LoadError error;
    error.path = kPage;
    error.stage = LoadError::Stage::Read;
    error.reason = LoadError::Reason::ReadFailed;
    error.read_error = VfsError{kind, kPage, detail};
    return error;
}

LoadError DecodeFailure(LoadError::Reason reason)
{
    LoadError error;
    error.path = kPage;
    error.stage = LoadError::Stage::Decode;
    error.reason = reason;
    error.detected_format = QStringLiteral("JPEG");
    error.message = QStringLiteral("message");
    return error;
}

// Whether the icon shown has a pixel of colour, its lines' (the edges mix
// with the transparent background).
bool IconHas(const PageErrorView& view, const QColor& colour)
{
    const auto* icon = view.findChild<QLabel*>(QStringLiteral("errorIcon"));
    if (icon == nullptr) {
        return false;
    }
    const QImage image = icon->pixmap().toImage().convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (image.pixel(x, y) == colour.rgba()) {
                return true;
            }
        }
    }
    return false;
}

// The text of the label called name; empty when it is hidden (no line).
QString TextOf(const PageErrorView& view, const char* name)
{
    const auto* label = view.findChild<QLabel*>(QLatin1String(name));
    return label != nullptr && !label->isHidden() ? label->text() : QString();
}

}  // namespace

class TestPageErrorView : public QObject {
    Q_OBJECT

private slots:
    void setError_failure_drawsTheIconOfWhy_data();
    void setError_failure_drawsTheIconOfWhy();
    void setListingError_archive_saysWhyOnLinesOfTheirOwn();
    void setListingError_notSupported_drawsTheUnsupportedIcon_data();
    void setListingError_notSupported_drawsTheUnsupportedIcon();
    void setError_afterAListingError_saysItIsAnImage();
};

void TestPageErrorView::setError_failure_drawsTheIconOfWhy_data()
{
    // An error: the error icon. Not supported (an encrypted page, a format
    // or compression method this version cannot read): an icon of its own,
    // in another colour (M17-02).
    QTest::addColumn<LoadError>("error");
    QTest::addColumn<bool>("unsupported");
    QTest::newRow("corrupt") << DecodeFailure(LoadError::Reason::Corrupt) << false;
    QTest::newRow("corrupt data") << ReadFailure(VfsError::Kind::DataCorrupt,
                                                 QStringLiteral("CRC error"))
                                  << false;
    QTest::newRow("not found") << ReadFailure(VfsError::Kind::NotFound, QString()) << false;
    QTest::newRow("encrypted") << ReadFailure(VfsError::Kind::Encrypted, QStringLiteral("RAR"))
                               << true;
    QTest::newRow("compression method")
        << ReadFailure(VfsError::Kind::UnsupportedMethod, QStringLiteral("Deflate64 (method 9)"))
        << true;
    QTest::newRow("format without decoder")
        << DecodeFailure(LoadError::Reason::UnsupportedFormat) << true;
}

void TestPageErrorView::setError_failure_drawsTheIconOfWhy()
{
    QFETCH(LoadError, error);
    QFETCH(bool, unsupported);
    PageErrorView view;
    view.SetError(error);
    QCOMPARE(IconHas(view, kUnsupportedColour), unsupported);
    QCOMPARE(IconHas(view, kErrorColour), !unsupported);
}

void TestPageErrorView::setListingError_archive_saysWhyOnLinesOfTheirOwn()
{
    // As a page that cannot be shown (M17-01): the icon, the title, then the
    // reason, the name, the path and the library's message each on its own
    // line, not "reason: path" on one.
    PageErrorView view;
    const VfsError error{VfsError::Kind::Corrupt, kArchive, QStringLiteral("Header CRC error")};
    view.SetListingError(QStringLiteral("Cannot open this archive"), error, error.detail);
    QCOMPARE(TextOf(view, "errorTitle"), QStringLiteral("Cannot open this archive"));
    QCOMPARE(TextOf(view, "errorReason"), ListingErrorText(error));
    QCOMPARE(TextOf(view, "errorName"), QStringLiteral("第01卷.cbr"));
    QCOMPARE(TextOf(view, "errorPath"), kArchive.ToDisplayString());
    QCOMPARE(TextOf(view, "errorFormat"), QString());  // no image format
    QCOMPARE(TextOf(view, "errorDetail"), QStringLiteral("Header CRC error"));
    QVERIFY(IconHas(view, kErrorColour));
    QVERIFY(!IconHas(view, kUnsupportedColour));
    for (const QLabel* label : view.findChildren<QLabel*>()) {
        if (label->objectName() != QLatin1String("errorIcon")) {
            QVERIFY2(label->textInteractionFlags().testFlag(Qt::TextSelectableByMouse),
                     qPrintable(label->objectName()));
        }
    }

    // Without a message: no line for it.
    view.SetListingError(QStringLiteral("Cannot open this archive"), error, QString());
    QCOMPARE(TextOf(view, "errorDetail"), QString());
    QCOMPARE(TextOf(view, "errorName"), QStringLiteral("第01卷.cbr"));
}

void TestPageErrorView::setListingError_notSupported_drawsTheUnsupportedIcon_data()
{
    // Entering an archive that is not supported (M17-02, the owner): its icon.
    QTest::addColumn<VfsError>("error");
    QTest::addColumn<bool>("unsupported");
    QTest::newRow("encrypted names")
        << VfsError{VfsError::Kind::Encrypted, kArchive, QStringLiteral("7z")} << true;
    QTest::newRow("solid rar 4") << VfsError{VfsError::Kind::Unsupported, kArchive,
                                             kRar4SolidDetail}
                                 << true;
    QTest::newRow("corrupt") << VfsError{VfsError::Kind::Corrupt, kArchive, QString()} << false;
    QTest::newRow("access denied")
        << VfsError{VfsError::Kind::AccessDenied, VfsPath{QStringLiteral("D:/漫畫"), QString()},
                    QString()}
        << false;
}

void TestPageErrorView::setListingError_notSupported_drawsTheUnsupportedIcon()
{
    QFETCH(VfsError, error);
    QFETCH(bool, unsupported);
    PageErrorView view;
    view.SetListingError(QStringLiteral("Cannot open this archive"), error, QString());
    QCOMPARE(TextOf(view, "errorReason"), ListingErrorText(error));
    QCOMPARE(IconHas(view, kUnsupportedColour), unsupported);
    QCOMPARE(IconHas(view, kErrorColour), !unsupported);
}

void TestPageErrorView::setError_afterAListingError_saysItIsAnImage()
{
    PageErrorView view;
    view.SetListingError(QStringLiteral("Cannot open this folder"),
                         VfsError{VfsError::Kind::NotFound, kArchive, QString()}, QString());
    const LoadError error = DecodeFailure(LoadError::Reason::Corrupt);
    view.SetError(error);
    QCOMPARE(TextOf(view, "errorTitle"), QStringLiteral("This image cannot be shown"));
    QCOMPARE(TextOf(view, "errorReason"), ReasonText(error));
    QCOMPARE(TextOf(view, "errorName"), QStringLiteral("001.jpg"));
    QVERIFY(TextOf(view, "errorFormat").contains(QLatin1String("JPEG")));
    QCOMPARE(TextOf(view, "errorDetail"), QStringLiteral("message"));
    QCOMPARE(view.GetError().path, kPage);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestPageErrorView)
#include "test_PageErrorView.moc"
