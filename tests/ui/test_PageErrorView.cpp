#include <QColor>
#include <QGuiApplication>
#include <QImage>
#include <QLabel>
#include <QPalette>
#include <QPixmap>
#include <QTest>

#include "archive/ArchiveFactory.h"
#include "ui/ErrorText.h"
#include "ui/PageErrorView.h"

namespace tsuzuku {

namespace {

// The colours of the icons (resources/icons): VS Code's error colour, and
// its warning colour for what is not supported (docs/milestones/
// M17-rar-7z.md, M17-02); a blue for what is larger than a limit
// (docs/milestones/M25-fixes-and-release.md, M25-02).
const QColor kErrorColour(0xF8, 0x51, 0x49);
const QColor kUnsupportedColour(0xBF, 0x88, 0x03);
const QColor kTooLargeColour(0x37, 0x94, 0xFF);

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
    void setListingError_nameLikeHtml_shownAsWritten();
    void setListingError_notSupported_drawsTheUnsupportedIcon_data();
    void setListingError_notSupported_drawsTheUnsupportedIcon();
    void setError_afterAListingError_saysItIsAnImage();
    void setError_overALimit_drawsTheIconOfTheLimit_data();
    void setError_overALimit_drawsTheIconOfTheLimit();
    void setListingError_overALimit_drawsTheIconOfTheLimit();
    void setListingError_heldOff_drawsTheIconOfAnImageBeingLoaded();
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

void TestPageErrorView::setListingError_nameLikeHtml_shownAsWritten()
{
    // A name inside an archive can look like rich text: the labels show it as
    // written (docs/milestones/M31-bug-fixes.md).
    PageErrorView view;
    const VfsPath archive{QStringLiteral("D:/漫畫/a.zip"), QStringLiteral("<b>連載</b>/001.jpg")};
    const VfsError error{VfsError::Kind::Corrupt, archive, QStringLiteral("<i>a detail</i>")};
    view.SetListingError(QStringLiteral("Cannot open this archive"), error, error.detail);
    for (const char* name : {"errorReason", "errorName", "errorPath", "errorDetail"}) {
        const auto* label = view.findChild<QLabel*>(QLatin1String(name));
        QVERIFY(label != nullptr);
        QVERIFY2(label->textFormat() == Qt::PlainText, name);
    }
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

void TestPageErrorView::setError_overALimit_drawsTheIconOfTheLimit_data()
{
    // Expected, not an error (docs/milestones/M25-fixes-and-release.md,
    // M25-02, the owner): an icon of its own, in a colour of its own.
    QTest::addColumn<LoadError>("error");
    QTest::newRow("pixel limit") << DecodeFailure(LoadError::Reason::TooLarge);
    QTest::newRow("entry too large")
        << ReadFailure(VfsError::Kind::TooLarge, QStringLiteral("more than 268435456 bytes"));
}

void TestPageErrorView::setError_overALimit_drawsTheIconOfTheLimit()
{
    QFETCH(LoadError, error);
    PageErrorView view;
    view.SetError(error);
    QVERIFY(IconHas(view, kTooLargeColour));
    QVERIFY(!IconHas(view, kErrorColour));
    QVERIFY(!IconHas(view, kUnsupportedColour));
}

void TestPageErrorView::setListingError_overALimit_drawsTheIconOfTheLimit()
{
    // Entering an archive of more entries than are read (M25-02).
    PageErrorView view;
    view.SetListingError(
        QStringLiteral("Cannot open this archive"),
        VfsError{VfsError::Kind::TooLarge, kArchive, QStringLiteral("more than 100000 entries")},
        QString());
    QVERIFY(IconHas(view, kTooLargeColour));
    QVERIFY(!IconHas(view, kErrorColour));
}

void TestPageErrorView::setListingError_heldOff_drawsTheIconOfAnImageBeingLoaded()
{
    // Held off by a file operation (M25), for a moment: not an error
    // (M25-02), the icon of an image being loaded, in the text colour.
    PageErrorView view;
    view.SetListingError(QStringLiteral("Cannot open this archive"),
                         VfsError{VfsError::Kind::Busy, kArchive, QString()}, QString());
    QVERIFY(!IconHas(view, kErrorColour));
    QVERIFY(
        IconHas(view, QGuiApplication::palette().color(QPalette::Active, QPalette::WindowText)));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestPageErrorView)
#include "test_PageErrorView.moc"
