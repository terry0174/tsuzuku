#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QTest>
#include <QWidget>

#include "ui/Screenshot.h"

namespace tsuzuku {

class TestScreenshot : public QObject {
    Q_OBJECT

private slots:
    void save_writesPngOfTheWidget();
    void save_createsMissingFolder();
    void save_unwritablePath_fails();
};

void TestScreenshot::save_writesPngOfTheWidget()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QWidget widget;
    widget.resize(320, 200);
    widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&widget));

    const QString path = dir.filePath(QStringLiteral("shot.png"));
    QString error;
    QVERIFY2(SaveScreenshot(widget, path, &error), qPrintable(error));
    const QImage image(path, "PNG");
    QVERIFY(!image.isNull());
    QCOMPARE(image.size(), widget.size() * widget.devicePixelRatio());
}

void TestScreenshot::save_createsMissingFolder()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QWidget widget;
    widget.resize(40, 30);
    const QString path = dir.filePath(QStringLiteral("a/b/shot.png"));
    QVERIFY(SaveScreenshot(widget, path));
    QVERIFY(QFile::exists(path));
}

void TestScreenshot::save_unwritablePath_fails()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    // A file where the folder should be.
    QFile blocker(dir.filePath(QStringLiteral("blocker")));
    QVERIFY(blocker.open(QIODevice::WriteOnly));
    blocker.close();

    QWidget widget;
    widget.resize(40, 30);
    QString error;
    QVERIFY(!SaveScreenshot(widget, dir.filePath(QStringLiteral("blocker/shot.png")), &error));
    QVERIFY(!error.isEmpty());
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestScreenshot)
#include "test_Screenshot.moc"
