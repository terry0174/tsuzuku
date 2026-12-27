#include <QFontMetrics>
#include <QImage>
#include <QTest>

#include "PlainTextCheck.h"
#include "ui/ElidedLabel.h"

namespace tsuzuku {

namespace {

constexpr QChar kEllipsis(0x2026);

// The padding of the status bar's labels: with it, a QLabel counts as having
// a frame, and indents its text unless told not to.
const QString kStyleSheet = QStringLiteral("QLabel { padding: 0px 4px; }");

// A label with that padding, shown but not on the screen: resizing it sends
// its resize event at once, as in a window.
void Show(ElidedLabel& label)
{
    label.setStyleSheet(kStyleSheet);
    label.setAttribute(Qt::WA_DontShowOnScreen);
    label.show();
}

}  // namespace

class TestElidedLabel : public QObject {
    Q_OBJECT

private slots:
    void setFullText_room_showsItWhole();
    void setFullText_narrow_shortensTheMiddleWithTheWholeTextAsTooltip();
    void setFullText_nameLikeHtml_tooltipShownAsWritten();
    void resize_wider_showsMoreAgain();
    void sizeHint_withPadding_drawsTheWholeText();
    void minimumSizeHint_isTheEllipsis();
    void setToolTipText_wholeOrShortened_isTheTooltip();
    void sizeHintFor_anotherText_theSizeItWouldAskFor();
};

void TestElidedLabel::setFullText_room_showsItWhole()
{
    ElidedLabel label;
    Show(label);
    label.SetFullText(QStringLiteral("rgb.png"));
    label.resize(label.sizeHint());
    QCOMPARE(label.text(), QStringLiteral("rgb.png"));
    QCOMPARE(label.GetFullText(), QStringLiteral("rgb.png"));
    QVERIFY(label.toolTip().isEmpty());  // nothing hidden to show
}

void TestElidedLabel::setFullText_nameLikeHtml_tooltipShownAsWritten()
{
    // A page's name, or a folder's, can look like rich text: the tooltip shows
    // it as written, as the label does (docs/milestones/M31-bug-fixes.md).
    ElidedLabel label;
    Show(label);
    const QString name = QStringLiteral("<b>a very long name</b> of an image_012.jpg");
    label.SetFullText(name);
    label.resize(label.sizeHint().width() / 2, label.sizeHint().height());
    QVERIFY(label.text().contains(kEllipsis));
    QVERIFY2(ShowsAsWritten(label.toolTip(), name), qPrintable(label.toolTip()));
}

void TestElidedLabel::setFullText_narrow_shortensTheMiddleWithTheWholeTextAsTooltip()
{
    ElidedLabel label;
    Show(label);
    const QString name = QStringLiteral("a very long name of an image_012.jpg");
    label.SetFullText(name);
    label.resize(label.sizeHint().width() / 2, label.sizeHint().height());
    QVERIFY(label.text().contains(kEllipsis));
    QVERIFY(label.text().startsWith(u'a'));
    QVERIFY(label.text().endsWith(QStringLiteral(".jpg")));
    QCOMPARE(label.toolTip(), name);
    QCOMPARE(label.GetFullText(), name);
}

void TestElidedLabel::resize_wider_showsMoreAgain()
{
    ElidedLabel label;
    Show(label);
    const QString name = QStringLiteral("a very long name of an image_012.jpg");
    label.SetFullText(name);
    label.resize(label.sizeHint().width() / 2, label.sizeHint().height());
    label.resize(label.sizeHint());
    QCOMPARE(label.text(), name);
    QVERIFY(label.toolTip().isEmpty());
}

void TestElidedLabel::sizeHint_withPadding_drawsTheWholeText()
{
    // At the size it asks for, the text is drawn as at a larger one: none of
    // it is cut off (the last letter was, by the indent of a QLabel that has
    // a frame).
    ElidedLabel label;
    Show(label);
    label.SetFullText(QStringLiteral("rgb.png"));
    const QSize hint = label.sizeHint();
    label.resize(hint);
    QCOMPARE(label.text(), QStringLiteral("rgb.png"));
    const QImage fitted = label.grab().toImage();
    label.resize(hint.width() + 100, hint.height());
    const QImage wide = label.grab().toImage();
    QCOMPARE(wide.copy(QRect(QPoint(0, 0), fitted.size())), fitted);
}

void TestElidedLabel::minimumSizeHint_isTheEllipsis()
{
    ElidedLabel label;
    Show(label);
    QCOMPARE(label.minimumSizeHint().width(), 8);  // the padding: no text, no ellipsis
    label.SetFullText(QStringLiteral("a very long name of an image_012.jpg"));
    const int ellipsis = label.fontMetrics().horizontalAdvance(kEllipsis);
    QVERIFY(label.minimumSizeHint().width() >= 8 + ellipsis);
    QVERIFY(label.minimumSizeHint().width() <= 8 + ellipsis + 1);
    QVERIFY(label.minimumSizeHint().width() < label.sizeHint().width());
    QCOMPARE(label.minimumSizeHint().height(), label.sizeHint().height());
}

void TestElidedLabel::setToolTipText_wholeOrShortened_isTheTooltip()
{
    // The folder panel's title (docs/milestones/M28.5-left-bar.md, 設計重點
    // 8.1): a path the tooltip of a name, whatever the room; none, the whole
    // text while it is shortened, as before.
    ElidedLabel label;
    Show(label);
    const QString name = QStringLiteral("a very long name of a folder");
    const QString path = QStringLiteral("D:/Comics/a very long name of a folder");
    label.SetFullText(name);
    label.SetToolTipText(path);
    label.resize(label.sizeHint());
    QCOMPARE(label.text(), name);
    QCOMPARE(label.toolTip(), path);
    label.resize(label.sizeHint().width() / 2, label.sizeHint().height());
    QVERIFY(label.text().contains(kEllipsis));
    QCOMPARE(label.toolTip(), path);
    label.SetToolTipText(QString());
    QCOMPARE(label.toolTip(), name);
}

void TestElidedLabel::sizeHintFor_anotherText_theSizeItWouldAskFor()
{
    // The folder panel's width by its own title, whatever it shows (設計重點
    // 3.5).
    ElidedLabel label;
    Show(label);
    label.SetFullText(QStringLiteral("rgb.png"));
    const QSize other = label.SizeHintFor(QStringLiteral("a longer name of an image.png"));
    label.SetFullText(QStringLiteral("a longer name of an image.png"));
    QCOMPARE(other, label.sizeHint());
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestElidedLabel)
#include "test_ElidedLabel.moc"
