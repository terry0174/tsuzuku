#include <QClipboard>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QLabel>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTest>
#include <QTextEdit>
#include <QTreeWidget>

#include <memory>

#include "diagnostics/ErrorCenter.h"
#include "ui/Appearance.h"
#include "ui/ErrorListDialog.h"

namespace tsuzuku {

namespace {

const QString kFolder = QStringLiteral("D:/漫畫/作品A");

VfsNode Item(const QString& name, NodeKind kind = NodeKind::Image)
{
    VfsNode node;
    node.path = VfsPath{kFolder + u'/' + name, QString()};
    node.name = name;
    node.kind = kind;
    return node;
}

LoadError DecodeError(const QString& name)
{
    LoadError error;
    error.path = Item(name).path;
    error.stage = LoadError::Stage::Decode;
    error.reason = LoadError::Reason::Corrupt;
    error.detected_format = QStringLiteral("JPEG");
    error.decoder = QStringLiteral("libjpeg-turbo 3.2.1");
    error.message = QStringLiteral("Premature end of JPEG file");
    return error;
}

LoadError ReadError(const QString& name, VfsError::Kind kind)
{
    LoadError error;
    error.path = Item(name).path;
    error.stage = LoadError::Stage::Read;
    error.reason = LoadError::Reason::ReadFailed;
    error.read_error = VfsError{kind, error.path, QStringLiteral("system detail")};
    return error;
}

}  // namespace

class TestErrorListDialog : public QObject {
    Q_OBJECT

private slots:
    void init();

    void setLocation_reportedErrors_areListedInTheOrderOfTheItems();
    void errorReported_whileShown_isAddedInItsPlace();
    void errorReported_keepsTheRowsListedAndTheirSelection();
    void errorReported_imageTwice_isListedOnce();
    void errorReported_anotherLocation_isNotListed();
    void setLocation_namesThatCannotBeDecoded_areListedWithTheirBytes();
    void setLocation_namesThatCannotBeRead_areListed();
    void setLocation_cannotBeListed_saysWhy();
    void setLocation_encryptedArchive_formatNotRepeated();
    void setLocation_another_startsAgain();
    void setLocation_itemGoneAfterItsError_isNotListed();
    void errorReported_ofAnItemNotListed_isNotListed();
    void setLocation_errorsOfTheResultsShown_listedAfterTheItems();
    void select_row_showsEverythingAboutIt();
    void copyAll_givesRowsWithTabs();
    void ctrlC_copiesTheSelectedRows();
    void doubleClick_row_asksForItsItem();
    void setProgress_whileChecking_saysHowFar();
    void showAndHide_areSignalled();
    void size_largerFont_larger();
    void enter_onARow_goesToItAndLeavesTheClipboard();
    void setLocation_manyRowsSelected_detailsShownOnce();

private:
    QTreeWidget* Tree() const { return dialog_->findChild<QTreeWidget*>(QStringLiteral("errors")); }
    QStringList Names() const;

    std::unique_ptr<ErrorCenter> errors_;
    std::unique_ptr<ErrorListDialog> dialog_;
    const QList<VfsNode> items_{Item(QStringLiteral("第1話"), NodeKind::Folder),
                                Item(QStringLiteral("第2卷.zip"), NodeKind::Archive),
                                Item(QStringLiteral("001.jpg")), Item(QStringLiteral("002.jpg")),
                                Item(QStringLiteral("003.jpg"))};
};

void TestErrorListDialog::init()
{
    dialog_.reset();
    errors_ = std::make_unique<ErrorCenter>();
    dialog_ = std::make_unique<ErrorListDialog>(*errors_);
}

void TestErrorListDialog::size_largerFont_larger()
{
    // R3-U05 (M31.5): a fixed size in pixels, 760 × 460: at 32 points a
    // line or two showed. As many lines of its font as at the usual size
    // (within the screen), its columns too. The smaller within the 800 × 600
    // screen of the tests on every system: Linux's lines at 8 points made it
    // as wide as the larger, both at the most.
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    ApplyFontSize(6);
    ErrorListDialog small(*errors_);
    const auto* small_tree = small.findChild<QTreeWidget*>(QStringLiteral("errors"));
    const QSize small_size = small.size();
    const int small_column = small_tree->columnWidth(0);
    ApplyFontSize(11);
    ErrorListDialog large(*errors_);
    QVERIFY2(large.height() > small_size.height(),
             qPrintable(QStringLiteral("%1, %2").arg(small_size.height()).arg(large.height())));
    const auto* large_tree = large.findChild<QTreeWidget*>(QStringLiteral("errors"));
    QVERIFY(large_tree->columnWidth(0) > small_column);
    // Made before the font changed and not shown yet: sized by the font now.
    QCOMPARE(small.size(), large.size());
    QCOMPARE(small_tree->columnWidth(0), large_tree->columnWidth(0));
}

void TestErrorListDialog::enter_onARow_goesToItAndLeavesTheClipboard()
{
    // R3-U07 (M31.5): Copy All was the default button, so Enter on a row
    // put the whole list on the clipboard, over what was there, and
    // nothing showed it. Enter goes to the row's item, as a double click;
    // Close is the default button.
    errors_->Report(DecodeError(QStringLiteral("003.jpg")));
    dialog_->SetLocation(VfsPath{kFolder, QString()}, items_, std::nullopt);
    dialog_->show();
    QVERIFY(QTest::qWaitForWindowExposed(dialog_.get()));
    QGuiApplication::clipboard()->setText(QStringLiteral("before"));
    QSignalSpy activated(dialog_.get(), &ErrorListDialog::ItemActivated);
    Tree()->setCurrentItem(Tree()->topLevelItem(0));
    Tree()->setFocus();
    QTest::keyClick(Tree(), Qt::Key_Return);
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("before"));
    QCOMPARE(activated.count(), 1);
    QCOMPARE(activated.first().first().value<VfsPath>().GetName(), QStringLiteral("003.jpg"));
    QVERIFY(dialog_->isVisible());
    QVERIFY(dialog_->findChild<QPushButton*>(QStringLiteral("closeButton"))->isDefault());
    QVERIFY(!dialog_->findChild<QPushButton*>(QStringLiteral("copyAllButton"))->autoDefault());
}

void TestErrorListDialog::setLocation_manyRowsSelected_detailsShownOnce()
{
    // AP-02 (M31.5): listed again with many rows selected (the same location
    // listed again; since M31 every letter typed in the search), each row
    // selected again set the details again, each time with all the rows
    // selected before it: thousands of rows froze the window. 300 rows: the
    // count fails before the fix, not the time limit.
    QList<VfsNode> items;
    for (int i = 0; i < 300; ++i) {
        const QString name = QStringLiteral("%1.jpg").arg(i, 4, 10, QLatin1Char('0'));
        items << Item(name);
        errors_->Report(DecodeError(name));
    }
    dialog_->SetLocation(VfsPath{kFolder, QString()}, items, std::nullopt);
    Tree()->selectAll();
    const auto* details = dialog_->findChild<QTextEdit*>(QStringLiteral("details"));
    QSignalSpy changed(details, &QTextEdit::textChanged);
    dialog_->SetLocation(VfsPath{kFolder, QString()}, items, std::nullopt);
    QVERIFY2(changed.count() <= 2, qPrintable(QString::number(changed.count())));
    QCOMPARE(Tree()->selectedItems().size(), 300);
}

QStringList TestErrorListDialog::Names() const
{
    QStringList names;
    for (int i = 0; i < Tree()->topLevelItemCount(); ++i) {
        names << Tree()->topLevelItem(i)->text(0);
    }
    return names;
}

void TestErrorListDialog::setLocation_reportedErrors_areListedInTheOrderOfTheItems()
{
    // docs/milestones/M10-progress-diagnostics.md, 錯誤清單: images, an
    // archive that cannot be opened, a folder that cannot be listed.
    errors_->Report(DecodeError(QStringLiteral("003.jpg")));
    errors_->Report(ReadError(QStringLiteral("第2卷.zip"), VfsError::Kind::Corrupt));
    errors_->Report(ReadError(QStringLiteral("第1話"), VfsError::Kind::AccessDenied));
    QSignalSpy count(dialog_.get(), &ErrorListDialog::CountChanged);

    dialog_->SetLocation(VfsPath{kFolder, QString()}, items_, std::nullopt);

    QCOMPARE(Names(), (QStringList{QStringLiteral("第1話"), QStringLiteral("第2卷.zip"),
                                   QStringLiteral("003.jpg")}));
    QCOMPARE(dialog_->GetCount(), 3);
    QCOMPARE(count.last().first().toInt(), 3);
    const QTreeWidgetItem* image = Tree()->topLevelItem(2);
    QCOMPARE(image->text(1), QStringLiteral("Corrupt file"));
    QCOMPARE(image->text(2), QStringLiteral("JPEG · libjpeg-turbo 3.2.1"));
    QCOMPARE(image->text(3), QStringLiteral("Premature end of JPEG file"));
    QCOMPARE(Tree()->topLevelItem(1)->text(1), QStringLiteral("Corrupt archive"));
    QCOMPARE(Tree()->topLevelItem(0)->text(1), QStringLiteral("Access denied"));
    QCOMPARE(dialog_->findChild<QLabel*>(QStringLiteral("summary"))->text(),
             QStringLiteral("3 errors"));
    QCOMPARE(dialog_->windowTitle(), QStringLiteral("Error List - 作品A"));
}

void TestErrorListDialog::errorReported_whileShown_isAddedInItsPlace()
{
    dialog_->SetLocation(VfsPath{kFolder, QString()}, items_, std::nullopt);
    QCOMPARE(dialog_->findChild<QLabel*>(QStringLiteral("summary"))->text(),
             QStringLiteral("No errors"));
    QSignalSpy count(dialog_.get(), &ErrorListDialog::CountChanged);

    errors_->Report(DecodeError(QStringLiteral("003.jpg")));
    errors_->Report(DecodeError(QStringLiteral("001.jpg")));

    QTRY_COMPARE(dialog_->GetCount(), 2);
    QCOMPARE(Names(), (QStringList{QStringLiteral("001.jpg"), QStringLiteral("003.jpg")}));
    QCOMPARE(count.last().first().toInt(), 2);
}

void TestErrorListDialog::errorReported_keepsTheRowsListedAndTheirSelection()
{
    // Added in its place: the rows listed stay as they are (a folder may
    // have thousands of errors, each reported on its own).
    dialog_->SetLocation(VfsPath{kFolder, QString()}, items_, std::nullopt);
    errors_->Report(DecodeError(QStringLiteral("003.jpg")));
    QTRY_COMPARE(dialog_->GetCount(), 1);
    QTreeWidgetItem* listed = Tree()->topLevelItem(0);
    listed->setData(0, Qt::UserRole, QStringLiteral("listed"));
    listed->setSelected(true);

    errors_->Report(DecodeError(QStringLiteral("001.jpg")));

    QTRY_COMPARE(dialog_->GetCount(), 2);
    QCOMPARE(Tree()->topLevelItem(1)->data(0, Qt::UserRole).toString(), QStringLiteral("listed"));
    QVERIFY(Tree()->topLevelItem(1)->isSelected());
    QVERIFY(!Tree()->topLevelItem(0)->isSelected());
}

void TestErrorListDialog::errorReported_imageTwice_isListedOnce()
{
    // Its thumbnail failed, then its page in the preview mode.
    dialog_->SetLocation(VfsPath{kFolder, QString()}, items_, std::nullopt);
    errors_->Report(DecodeError(QStringLiteral("002.jpg")));
    QTRY_COMPARE(dialog_->GetCount(), 1);

    errors_->Report(DecodeError(QStringLiteral("002.jpg")));
    QSignalSpy reported(errors_.get(), &ErrorCenter::ErrorReported);
    QVERIFY(reported.wait());

    QCOMPARE(dialog_->GetCount(), 1);
}

void TestErrorListDialog::errorReported_anotherLocation_isNotListed()
{
    dialog_->SetLocation(VfsPath{kFolder, QString()}, items_, std::nullopt);
    LoadError elsewhere = DecodeError(QStringLiteral("001.jpg"));
    elsewhere.path = VfsPath{QStringLiteral("D:/漫畫/作品B/001.jpg"), QString()};
    errors_->Report(elsewhere);
    QSignalSpy reported(errors_.get(), &ErrorCenter::ErrorReported);
    QVERIFY(reported.wait());

    QCOMPARE(dialog_->GetCount(), 0);
}

void TestErrorListDialog::setLocation_namesThatCannotBeDecoded_areListedWithTheirBytes()
{
    // In an archive (docs/milestones/M9-zip-cbz.md, 檔名的編碼).
    QList<VfsNode> items = items_;
    items[3].name = QStringLiteral("\uFFFD.jpg");
    items[3].undecoded_name = QByteArray("\x95\x5C.jpg");
    items[3].name_encoding = QStringLiteral("Big5");

    dialog_->SetLocation(VfsPath{kFolder, QString()}, items, std::nullopt);

    QCOMPARE(dialog_->GetCount(), 1);
    const QTreeWidgetItem* row = Tree()->topLevelItem(0);
    QCOMPARE(row->text(0), QStringLiteral("\uFFFD.jpg"));
    QCOMPARE(row->text(1), QStringLiteral("The name cannot be decoded as Big5"));
    QCOMPARE(row->text(3), QStringLiteral("95 5C 2E 6A 70 67"));
    // A load error of the same item is another row.
    errors_->Report(DecodeError(QStringLiteral("002.jpg")));
    QTRY_COMPARE(dialog_->GetCount(), 2);
}

void TestErrorListDialog::setLocation_namesThatCannotBeRead_areListed()
{
    // In an archive, a name that could not be read at all: listed by its
    // place (M31.5, ARC-06).
    QList<VfsNode> items = items_;
    items[3].name = QStringLiteral("\uFFFD 4");
    items[3].name_unreadable = true;

    dialog_->SetLocation(VfsPath{kFolder, QString()}, items, std::nullopt);

    QCOMPARE(dialog_->GetCount(), 1);
    const QTreeWidgetItem* row = Tree()->topLevelItem(0);
    QCOMPARE(row->text(0), QStringLiteral("\uFFFD 4"));
    QCOMPARE(row->text(1), QStringLiteral("The name cannot be read"));
    QCOMPARE(row->text(3), QStringLiteral("Listed by its place in the archive"));
}

void TestErrorListDialog::setLocation_cannotBeListed_saysWhy()
{
    const VfsPath location{kFolder, QString()};
    dialog_->SetLocation(location, {},
                         VfsError{VfsError::Kind::NotFound, location, QStringLiteral("detail")});

    QCOMPARE(dialog_->GetCount(), 1);
    QCOMPARE(Tree()->topLevelItem(0)->text(0), QStringLiteral("作品A"));
    QCOMPARE(Tree()->topLevelItem(0)->text(1), QStringLiteral("Not found"));
    QCOMPARE(Tree()->topLevelItem(0)->text(3), QStringLiteral("detail"));
}

void TestErrorListDialog::setLocation_encryptedArchive_formatNotRepeated()
{
    // The reason names the format already: not "7z" again as the message
    // (M17's review).
    const VfsPath location{QStringLiteral("D:/漫畫/作品A/第1卷.7z"), QString()};
    dialog_->SetLocation(location, {},
                         VfsError{VfsError::Kind::Encrypted, location, QStringLiteral("7z")});
    QCOMPARE(dialog_->GetCount(), 1);
    QCOMPARE(Tree()->topLevelItem(0)->text(1),
             QStringLiteral("Encrypted 7z archives are not supported"));
    QCOMPARE(Tree()->topLevelItem(0)->text(3), QString());
}

void TestErrorListDialog::setLocation_another_startsAgain()
{
    dialog_->SetLocation(VfsPath{kFolder, QString()}, items_, std::nullopt);
    errors_->Report(DecodeError(QStringLiteral("001.jpg")));
    QTRY_COMPARE(dialog_->GetCount(), 1);
    errors_->Clear();  // as the window does when the location changes

    dialog_->SetLocation(VfsPath{QStringLiteral("D:/漫畫/作品B"), QString()}, {}, std::nullopt);

    QCOMPARE(dialog_->GetCount(), 0);
    QCOMPARE(dialog_->windowTitle(), QStringLiteral("Error List - 作品B"));
}

void TestErrorListDialog::select_row_showsEverythingAboutIt()
{
    errors_->Report(DecodeError(QStringLiteral("003.jpg")));
    dialog_->SetLocation(VfsPath{kFolder, QString()}, items_, std::nullopt);
    auto* details = dialog_->findChild<QTextEdit*>(QStringLiteral("details"));
    QVERIFY(details->toPlainText().isEmpty());

    Tree()->topLevelItem(0)->setSelected(true);

    const QString text = details->toPlainText();
    for (const QString& part :
         {QStringLiteral("Location: ") + Item(QStringLiteral("003.jpg")).path.ToDisplayString(),
          QStringLiteral("Reason: Corrupt file"), QStringLiteral("Stage: Decoding"),
          QStringLiteral("Format: JPEG"), QStringLiteral("Decoder: libjpeg-turbo 3.2.1"),
          QStringLiteral("Message: Premature end of JPEG file")}) {
        QVERIFY2(text.contains(part), qPrintable(text));
    }
}

void TestErrorListDialog::copyAll_givesRowsWithTabs()
{
    // The offscreen platform's clipboard, not the user's.
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
    errors_->Report(DecodeError(QStringLiteral("003.jpg")));
    errors_->Report(ReadError(QStringLiteral("第2卷.zip"), VfsError::Kind::Corrupt));
    dialog_->SetLocation(VfsPath{kFolder, QString()}, items_, std::nullopt);
    QGuiApplication::clipboard()->clear();

    dialog_->findChild<QPushButton*>(QStringLiteral("copyAllButton"))->click();

    const QStringList lines = QGuiApplication::clipboard()->text().split(u'\n');
    QCOMPARE(lines.size(), 3);
    QCOMPARE(lines[0], QStringLiteral("Name\tLocation\tReason\tFormat and decoder\tMessage"));
    QCOMPARE(lines[1], QStringLiteral("第2卷.zip\t%1\tCorrupt archive\t\tsystem detail")
                           .arg(Item(QStringLiteral("第2卷.zip")).path.ToDisplayString()));
    QCOMPARE(lines[2], QStringLiteral("003.jpg\t%1\tCorrupt file\tJPEG · libjpeg-turbo 3.2.1\t"
                                      "Premature end of JPEG file")
                           .arg(Item(QStringLiteral("003.jpg")).path.ToDisplayString()));
}

void TestErrorListDialog::ctrlC_copiesTheSelectedRows()
{
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("offscreen"));
    errors_->Report(DecodeError(QStringLiteral("001.jpg")));
    errors_->Report(DecodeError(QStringLiteral("003.jpg")));
    dialog_->SetLocation(VfsPath{kFolder, QString()}, items_, std::nullopt);
    dialog_->show();
    QVERIFY(QTest::qWaitForWindowActive(dialog_.get()));
    Tree()->setFocus();
    Tree()->topLevelItem(1)->setSelected(true);
    QGuiApplication::clipboard()->clear();

    QTest::keyClick(Tree(), Qt::Key_C, Qt::ControlModifier);

    const QStringList lines = QGuiApplication::clipboard()->text().split(u'\n');
    QCOMPARE(lines.size(), 2);
    QVERIFY(lines[1].startsWith(QStringLiteral("003.jpg\t")));
}

void TestErrorListDialog::doubleClick_row_asksForItsItem()
{
    errors_->Report(DecodeError(QStringLiteral("002.jpg")));
    dialog_->SetLocation(VfsPath{kFolder, QString()}, items_, std::nullopt);
    QSignalSpy activated(dialog_.get(), &ErrorListDialog::ItemActivated);

    emit Tree() -> itemDoubleClicked(Tree()->topLevelItem(0), 0);

    QCOMPARE(activated.count(), 1);
    QCOMPARE(activated.first().first().value<VfsPath>(), Item(QStringLiteral("002.jpg")).path);
}

void TestErrorListDialog::setProgress_whileChecking_saysHowFar()
{
    errors_->Report(DecodeError(QStringLiteral("003.jpg")));
    dialog_->SetLocation(VfsPath{kFolder, QString()}, items_, std::nullopt);
    auto* summary = dialog_->findChild<QLabel*>(QStringLiteral("summary"));

    dialog_->SetProgress(120, 1000);
    QCOMPARE(summary->text(), QStringLiteral("1 error (checked 120 of 1000 items)"));
    dialog_->SetProgress(1000, 1000);
    QCOMPARE(summary->text(), QStringLiteral("1 error"));
    dialog_->SetProgress(3, 5);
    dialog_->SetLocation(VfsPath{QStringLiteral("D:/漫畫/作品B"), QString()}, {}, std::nullopt);
    QCOMPARE(summary->text(), QStringLiteral("No errors"));  // another location starts again
}

void TestErrorListDialog::showAndHide_areSignalled()
{
    // The window checks the items while the list is shown.
    QSignalSpy shown(dialog_.get(), &ErrorListDialog::ShownChanged);
    dialog_->show();
    QCOMPARE(shown.count(), 1);
    QCOMPARE(shown.last().first().toBool(), true);
    dialog_->hide();
    QCOMPARE(shown.count(), 2);
    QCOMPARE(shown.last().first().toBool(), false);
}

void TestErrorListDialog::setLocation_itemGoneAfterItsError_isNotListed()
{
    // Deleted, moved away or renamed after its error (listed again without
    // it): not listed, not counted (docs/milestones/M31-bug-fixes.md).
    errors_->Report(DecodeError(QStringLiteral("004.jpg")));
    errors_->Report(DecodeError(QStringLiteral("003.jpg")));
    dialog_->SetLocation(VfsPath{kFolder, QString()}, items_, std::nullopt);
    QCOMPARE(Names(), QStringList{QStringLiteral("003.jpg")});
    QCOMPARE(dialog_->GetCount(), 1);
}

void TestErrorListDialog::errorReported_ofAnItemNotListed_isNotListed()
{
    // Of the location, but not among its items now.
    dialog_->SetLocation(VfsPath{kFolder, QString()}, items_, std::nullopt);
    errors_->Report(DecodeError(QStringLiteral("004.jpg")));
    QCoreApplication::processEvents();
    QCOMPARE(dialog_->GetCount(), 0);
}

void TestErrorListDialog::setLocation_errorsOfTheResultsShown_listedAfterTheItems()
{
    // The results of a search of the subfolders shown: their errors too,
    // after the items' (docs/milestones/M31-bug-fixes.md); not once the
    // search is closed (none given).
    VfsNode result = Item(QStringLiteral("第1話/005.jpg"));
    result.name = QStringLiteral("005.jpg");
    errors_->Report(DecodeError(QStringLiteral("第1話/005.jpg")));
    errors_->Report(DecodeError(QStringLiteral("001.jpg")));
    dialog_->SetLocation(VfsPath{kFolder, QString()}, items_, std::nullopt, {result});
    QCOMPARE(Names(), (QStringList{QStringLiteral("001.jpg"), QStringLiteral("005.jpg")}));
    dialog_->SetLocation(VfsPath{kFolder, QString()}, items_, std::nullopt);
    QCOMPARE(Names(), QStringList{QStringLiteral("001.jpg")});
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestErrorListDialog)
#include "test_ErrorListDialog.moc"
