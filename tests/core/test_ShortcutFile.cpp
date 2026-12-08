#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include <optional>

#include "ShortcutKeys.h"
#include "core/KeyboardShortcutManager.h"
#include "core/ShortcutFile.h"

namespace tsuzuku {

// The file of keyboard shortcuts exported and imported (docs/milestones/
// M15-shortcuts-and-settings.md, 快速鍵).
class TestShortcutFile : public QObject {
    Q_OBJECT

private slots:
    void writeShortcutFile_shortcuts_withTheFormatAndVersion();
    void readShortcutFile_written_theSameShortcuts();
    void readShortcutFile_everyActionAndKindOfKey_readBackTheSame();
    void readShortcutFile_readAndWrittenAgain_theSameFile();
    void readShortcutFile_version1_convertedAndExportedAsVersion3();
    void readShortcutFile_version2_convertedAndExportedAsVersion3();
    void readShortcutFile_settingsFile_itsShortcuts();
    void readShortcutFile_byteOrderMark_isSkipped();
    void readShortcutFile_notJson_isAnError();
    void readShortcutFile_withoutShortcuts_isAnError();
    void readShortcutFileAt_file_itsShortcuts();
    void readShortcutFileAt_cannotBeRead_isAnErrorWithTheReason();
    void readShortcutFileAt_tooLarge_isRefusedUnread();

private:
    static bool WriteFile(const QString& path, const QByteArray& content)
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
    }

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
    // 2 since M26: a value can be an array of keys. 3 since M26.5: the
    // names of 1.2.0, the shortcuts with their version.
    QCOMPARE(file.value(QStringLiteral("version")).toInt(), 3);
    QCOMPARE(file.value(QStringLiteral("keyboard_shortcuts")).toObject(), shortcuts_);
}

void TestShortcutFile::readShortcutFile_written_theSameShortcuts()
{
    const std::optional<QJsonObject> read = ReadShortcutFile(WriteShortcutFile(shortcuts_));
    QVERIFY(read.has_value());
    QCOMPARE(*read, shortcuts_);
}

void TestShortcutFile::readShortcutFile_everyActionAndKindOfKey_readBackTheSame()
{
    // M26 (設計重點 1.6): exported, then imported, every action with keys of
    // every kind, none, one or more: the same keys.
    const ShortcutsOfEveryAction shortcuts = KeysForEveryAction();
    KeyboardShortcutManager exported;
    for (const auto& [where, sequences] : shortcuts) {
        QVERIFY(exported.SetShortcuts(where.first, where.second, {}));
    }
    for (const auto& [where, sequences] : shortcuts) {
        QVERIFY(exported.SetShortcuts(where.first, where.second, sequences));
    }

    const std::optional<QJsonObject> read =
        ReadShortcutFile(WriteShortcutFile(exported.SaveToSettings()));
    QVERIFY(read.has_value());
    KeyboardShortcutManager imported;
    QVERIFY(imported.Load(*read).isEmpty());
    for (const auto& [where, sequences] : shortcuts) {
        QVERIFY2(imported.GetShortcuts(where.first, where.second) == sequences,
                 qPrintable(KeyActionName(where.second)));
    }
}

void TestShortcutFile::readShortcutFile_readAndWrittenAgain_theSameFile()
{
    // M26 (設計重點 1.6): a file of this version, 3 (M26.5), imported and
    // exported again: the same, its format and version too.
    const QJsonObject file{
        {QStringLiteral("format"), QStringLiteral("tsuzuku-keyboard-shortcuts")},
        {QStringLiteral("version"), 3},
        {QStringLiteral("keyboard_shortcuts"), SettingsOf(KeysForEveryAction())},
    };
    const std::optional<QJsonObject> read = ReadShortcutFile(QJsonDocument(file).toJson());
    QVERIFY(read.has_value());
    KeyboardShortcutManager manager;
    QVERIFY(manager.Load(*read).isEmpty());
    QCOMPARE(QJsonDocument::fromJson(WriteShortcutFile(manager.SaveToSettings())).object(), file);
}

void TestShortcutFile::readShortcutFile_version1_convertedAndExportedAsVersion3()
{
    // As 1.0 exported it: a string for a key, an empty one for none, its
    // names. Converted as settings.json is (M26.5, 設計重點 4.7): only notes
    // of that; exported again, version 3 with this version's names.
    const QByteArray version1 = R"({
    "format": "tsuzuku-keyboard-shortcuts",
    "keyboard_shortcuts": {
        "global": {
            "go_up": "",
            "refresh": "Ctrl+R"
        },
        "preview_mode": {
            "next_image": "N",
            "zoom_in": "Z"
        }
    },
    "version": 1
}
)";
    const std::optional<QJsonObject> read = ReadShortcutFile(version1);
    QVERIFY(read.has_value());
    KeyboardShortcutManager manager;
    for (const ShortcutLoadIssue& issue : manager.Load(*read)) {
        QVERIFY2(issue.IsNote(), qPrintable(KeyboardShortcutManager::Describe(issue)));
    }
    QCOMPARE(manager.GetShortcuts(KeyContext::Global, KeyAction::Refresh),
             QList{QKeySequence(Qt::CTRL | Qt::Key_R)});
    QVERIFY(manager.GetShortcuts(KeyContext::Global, KeyAction::GoUp).isEmpty());
    QCOMPARE(manager.GetShortcuts(KeyContext::Global, KeyAction::ZoomIn),
             QList{QKeySequence(Qt::Key_Z)});
    QCOMPARE(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::NextImage),
             QList{QKeySequence(Qt::Key_N)});
    // Without →, which does what it did: nothing (設計重點 4.3).
    QVERIFY(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::TurnPageRight).isEmpty());

    QCOMPARE(QJsonDocument::fromJson(WriteShortcutFile(manager.SaveToSettings())).object(),
             QJsonDocument::fromJson(R"({
    "format": "tsuzuku-keyboard-shortcuts",
    "keyboard_shortcuts": {
        "version": 3,
        "global": {"go_up": "", "refresh": "Ctrl+R", "zoom_in": "Z"},
        "preview_mode": {"next_image": "N", "turn_page_right": ""}
    },
    "version": 3
})")
                 .object());
}

void TestShortcutFile::readShortcutFile_version2_convertedAndExportedAsVersion3()
{
    // As 1.1.0 exported it: an array for more keys than one (M26), its names.
    // Converted as settings.json is (M26.5, 設計重點 4.7); exported again,
    // version 3 with this version's names.
    const QByteArray version2 = R"({
    "format": "tsuzuku-keyboard-shortcuts",
    "keyboard_shortcuts": {
        "preview_mode": {
            "next_image": ["Right", "PgDown", "N"],
            "zoom_in": ["Ctrl+=", "Z"]
        },
        "reading_mode": {
            "toggle_animation": "O",
            "zoom_in": ["Ctrl+=", "X"]
        },
        "thumbnail_mode": {
            "next_folder": ["Ctrl+Right", "Ctrl+N"]
        }
    },
    "version": 2
}
)";
    const std::optional<QJsonObject> read = ReadShortcutFile(version2);
    QVERIFY(read.has_value());
    KeyboardShortcutManager manager;
    for (const ShortcutLoadIssue& issue : manager.Load(*read)) {
        QVERIFY2(issue.IsNote(), qPrintable(KeyboardShortcutManager::Describe(issue)));
    }
    const auto keys = [](const char* text) {
        return QKeySequence::listFromString(QLatin1String(text), QKeySequence::PortableText);
    };
    QCOMPARE(manager.GetShortcuts(KeyContext::Global, KeyAction::ZoomIn), keys("Ctrl+=; Z; X"));
    QCOMPARE(manager.GetShortcuts(KeyContext::Global, KeyAction::NextFolder),
             keys("Ctrl+Right; Ctrl+N"));
    QCOMPARE(manager.GetShortcuts(KeyContext::Animation, KeyAction::ToggleAnimation), keys("O"));
    QCOMPARE(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::NextImage),
             keys("PgDown; N"));
    QCOMPARE(manager.GetShortcuts(KeyContext::PreviewMode, KeyAction::TurnPageRight),
             keys("Right"));

    QCOMPARE(QJsonDocument::fromJson(WriteShortcutFile(manager.SaveToSettings())).object(),
             QJsonDocument::fromJson(R"({
    "format": "tsuzuku-keyboard-shortcuts",
    "keyboard_shortcuts": {
        "version": 3,
        "animation": {"toggle_animation": "O"},
        "global": {"next_folder": ["Ctrl+Right", "Ctrl+N"], "zoom_in": ["Ctrl+=", "Z", "X"]},
        "preview_mode": {"next_image": ["PgDown", "N"]}
    },
    "version": 3
})")
                 .object());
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

void TestShortcutFile::readShortcutFileAt_file_itsShortcuts()
{
    // What the settings' Import... reads: the file's content, checked as
    // above.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("快速鍵.json"));
    QVERIFY(WriteFile(path, WriteShortcutFile(shortcuts_)));
    const std::optional<QJsonObject> read = ReadShortcutFileAt(path);
    QVERIFY(read.has_value());
    QCOMPARE(*read, shortcuts_);
    QVERIFY(WriteFile(path, "not json"));
    ShortcutFileError error = ShortcutFileError::CannotRead;
    QVERIFY(!ReadShortcutFileAt(path, &error).has_value());
    QCOMPARE(error, ShortcutFileError::NotJson);
}

void TestShortcutFile::readShortcutFileAt_cannotBeRead_isAnErrorWithTheReason()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto cannot_read = [](const QString& path) {
        ShortcutFileError error = ShortcutFileError::NotJson;
        QString reason;
        return !ReadShortcutFileAt(path, &error, &reason).has_value() &&
               error == ShortcutFileError::CannotRead && !reason.isEmpty();
    };
    QVERIFY(cannot_read(dir.filePath(QStringLiteral("沒有.json"))));
    // A folder: an error of its own, for a message in the interface's
    // language (M18.5's review: the English reason was put in it).
    ShortcutFileError error = ShortcutFileError::NotJson;
    QVERIFY(!ReadShortcutFileAt(dir.path(), &error).has_value());
    QCOMPARE(error, ShortcutFileError::Folder);
}

void TestShortcutFile::readShortcutFileAt_tooLarge_isRefusedUnread()
{
    // A video chosen by mistake is not read into memory to be found no JSON
    // (M18-R1; the bookmarks' import since M18).
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("big.json"));
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.resize(kMaxShortcutFileSize + 1));
    }
    ShortcutFileError error = ShortcutFileError::NotJson;
    QString reason;
    QVERIFY(!ReadShortcutFileAt(path, &error, &reason).has_value());
    QCOMPARE(error, ShortcutFileError::TooLarge);
    QVERIFY(!reason.isEmpty());
    // As large as the limit, read: the shortcuts, and spaces after them.
    QByteArray content = WriteShortcutFile(shortcuts_);
    content.append(kMaxShortcutFileSize - content.size(), ' ');
    QVERIFY(WriteFile(path, content));
    const std::optional<QJsonObject> read = ReadShortcutFileAt(path);
    QVERIFY(read.has_value());
    QCOMPARE(*read, shortcuts_);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestShortcutFile)
#include "test_ShortcutFile.moc"
