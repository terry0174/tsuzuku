#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

#include <optional>

#include "core/ShortcutFile.h"

namespace tsuzuku {

// The file of keyboard shortcuts exported and imported (docs/milestones/
// M15-shortcuts-and-settings.md, 快速鍵).
class TestShortcutFile : public QObject {
    Q_OBJECT

private slots:
    void writeShortcutFile_shortcuts_withTheFormatAndVersion();
    void readShortcutFile_written_theSameShortcuts();
    void readShortcutFile_settingsFile_itsShortcuts();
    void readShortcutFile_byteOrderMark_isSkipped();
    void readShortcutFile_notJson_isAnError();
    void readShortcutFile_withoutShortcuts_isAnError();

private:
    const QJsonObject shortcuts_{
        {QStringLiteral("global"), QJsonObject{{QStringLiteral("refresh"), QStringLiteral("C")}}},
        {QStringLiteral("preview_mode"),
         QJsonObject{{QStringLiteral("next_image"), QStringLiteral("")}}}};
};

void TestShortcutFile::writeShortcutFile_shortcuts_withTheFormatAndVersion()
{
    const QJsonObject file = QJsonDocument::fromJson(WriteShortcutFile(shortcuts_)).object();
    QCOMPARE(file.value(QStringLiteral("format")).toString(),
             QStringLiteral("tsuzuku-keyboard-shortcuts"));
    QCOMPARE(file.value(QStringLiteral("version")).toInt(), 1);
    QCOMPARE(file.value(QStringLiteral("keyboard_shortcuts")).toObject(), shortcuts_);
}

void TestShortcutFile::readShortcutFile_written_theSameShortcuts()
{
    const std::optional<QJsonObject> read = ReadShortcutFile(WriteShortcutFile(shortcuts_));
    QVERIFY(read.has_value());
    QCOMPARE(*read, shortcuts_);
}

void TestShortcutFile::readShortcutFile_settingsFile_itsShortcuts()
{
    // settings.json itself: its keyboard_shortcuts.
    const QJsonObject settings{
        {QStringLiteral("ui"), QJsonObject{{QStringLiteral("theme"), QStringLiteral("dark")}}},
        {QStringLiteral("keyboard_shortcuts"), shortcuts_}};
    const std::optional<QJsonObject> read = ReadShortcutFile(QJsonDocument(settings).toJson());
    QVERIFY(read.has_value());
    QCOMPARE(*read, shortcuts_);
}

void TestShortcutFile::readShortcutFile_byteOrderMark_isSkipped()
{
    // Notepad and PowerShell's Set-Content -Encoding utf8 write one.
    const std::optional<QJsonObject> read =
        ReadShortcutFile(QByteArray("\xEF\xBB\xBF") + WriteShortcutFile(shortcuts_));
    QVERIFY(read.has_value());
    QCOMPARE(*read, shortcuts_);
}

void TestShortcutFile::readShortcutFile_notJson_isAnError()
{
    ShortcutFileError error = ShortcutFileError::NoShortcuts;
    QVERIFY(!ReadShortcutFile("keyboard_shortcuts: none", &error).has_value());
    QCOMPARE(error, ShortcutFileError::NotJson);
}

void TestShortcutFile::readShortcutFile_withoutShortcuts_isAnError()
{
    ShortcutFileError error = ShortcutFileError::NotJson;
    QVERIFY(!ReadShortcutFile(R"({"ui": {"theme": "dark"}})", &error).has_value());
    QCOMPARE(error, ShortcutFileError::NoShortcuts);
    error = ShortcutFileError::NotJson;
    QVERIFY(!ReadShortcutFile(R"({"keyboard_shortcuts": "Ctrl+Q"})", &error).has_value());
    QCOMPARE(error, ShortcutFileError::NoShortcuts);
    error = ShortcutFileError::NotJson;
    QVERIFY(!ReadShortcutFile("[1, 2]", &error).has_value());
    QCOMPARE(error, ShortcutFileError::NoShortcuts);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestShortcutFile)
#include "test_ShortcutFile.moc"
