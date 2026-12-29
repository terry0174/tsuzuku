#include "core/KeyboardShortcutManager.h"

#include <QAction>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <utility>

namespace tsuzuku {

namespace {

struct DefaultShortcut {
    KeyContext context;
    KeyAction action;
    // QKeySequence::PortableText, "; " between the keys as
    // QKeySequence::listToString() writes them; empty for none.
    const char* sequences;
};

// docs/project_plan.md, 設定項目 (keyboard_shortcuts). Every action listed in a
// context can be bound there, including those without a default. The keys the
// views had fixed are here since M26 (docs/milestones/M26-shortcuts-and-mouse.md,
// 表 1): Qt looks for a key of the keypad again without the keypad, so that
// "Ctrl++" is also Ctrl and the keypad's +; Return, the main Enter key, is
// both (M26-01, CreateAction()). Zooming in and out and the folders beside
// global, the animation's a context of the preview and the reading mode
// (M26.5, docs/milestones/M26.5-shared-actions.md, 表 1).
constexpr DefaultShortcut kDefaults[] = {
    // Alt+F4 first, the key the menu shows (M26.5). On Windows Qt leaves it
    // to the system, which closes the window as before; the action has it
    // where Qt gets it (the node's 實作時的決定).
    {KeyContext::Global, KeyAction::Quit, "Alt+F4; Ctrl+Q"},
    {KeyContext::Global, KeyAction::ToggleFullscreen, "F11; Alt+Return"},
    {KeyContext::Global, KeyAction::OpenFile, "Ctrl+O"},
    {KeyContext::Global, KeyAction::OpenFolder, "Ctrl+Shift+O"},
    {KeyContext::Global, KeyAction::Settings, "Ctrl+,"},
    // 1, 2, 3: the thumbnails, the preview, the reading mode (M14-09; 1 was
    // the preview mode, 2 the thumbnails).
    {KeyContext::Global, KeyAction::ToggleThumbnailMode, "1"},
    {KeyContext::Global, KeyAction::TogglePreviewMode, "2"},
    {KeyContext::Global, KeyAction::ToggleReadingMode, "3"},
    // The thumbnail size, the scale, the page width as the mode is (M26.5):
    // as the thumbnail size had them, not + and - alone, which typed in the
    // thumbnails' list go to the names starting with them. Ctrl++ is Ctrl,
    // Shift and = on a US keyboard, as Windows gives it.
    {KeyContext::Global, KeyAction::ZoomIn, "Ctrl+=; Ctrl++"},
    {KeyContext::Global, KeyAction::ZoomOut, "Ctrl+-"},
    {KeyContext::Global, KeyAction::GoBack, "Alt+Left"},
    {KeyContext::Global, KeyAction::GoForward, "Alt+Right"},
    {KeyContext::Global, KeyAction::GoUp, "Backspace"},
    // As a browser's and the file explorer's (docs/milestones/M28-layout.md,
    // 設計重點 8).
    {KeyContext::Global, KeyAction::FocusLocation, "Ctrl+L; Alt+D"},
    // The folders beside, of the three modes (M9.5 the thumbnail mode's too;
    // global since M26.5, with Alt+↓ and Alt+↑ as Back and Forward have Alt,
    // M26.5-02: Ctrl+→ and Ctrl+← before, which in the thumbnails are the
    // list's again, as Ctrl+↓ and Ctrl+↑ are).
    {KeyContext::Global, KeyAction::NextFolder, "Alt+Down"},
    {KeyContext::Global, KeyAction::PreviousFolder, "Alt+Up"},
    {KeyContext::Global, KeyAction::Refresh, "F5"},
    {KeyContext::Global, KeyAction::ShowImageInfo, "Ctrl+I"},
    {KeyContext::Global, KeyAction::ShowErrorList, "Ctrl+E"},
    {KeyContext::Global, KeyAction::AllReadingHistory, "Ctrl+H"},  // as the browsers' (M30)
    {KeyContext::Global, KeyAction::UserGuide, "F1"},              // as Windows programs' (M30-09)
    // None since M32 (R2-U90): F12 pressed by mistake showed it, kept on.
    {KeyContext::Global, KeyAction::ToggleDebugOverlay, ""},
    {KeyContext::Global, KeyAction::CopyImage, "Ctrl+Shift+C"},
    {KeyContext::Global, KeyAction::Cut, "Ctrl+X"},
    {KeyContext::Global, KeyAction::Copy, "Ctrl+C"},
    {KeyContext::Global, KeyAction::Paste, "Ctrl+V"},
    {KeyContext::Global, KeyAction::Undo, "Ctrl+Z"},
    // As File Explorer's and most editors' (M29.5); Ctrl+Y first, the one
    // menus show, File Explorer's (R3-U32, M31.5).
    {KeyContext::Global, KeyAction::Redo, "Ctrl+Y; Ctrl+Shift+Z"},
    {KeyContext::Global, KeyAction::ShowInExplorer, "Ctrl+Shift+E"},
    {KeyContext::Global, KeyAction::OpenExternally, ""},
    {KeyContext::Global, KeyAction::MoveToTrash, "Delete"},
    {KeyContext::Global, KeyAction::Rename, "F2"},
    {KeyContext::Global, KeyAction::NewFolder, "Ctrl+Shift+N"},           // as Explorer (M10-03)
    {KeyContext::Global, KeyAction::AddBookmark, "Ctrl+D"},               // as Chrome (M18)
    {KeyContext::Global, KeyAction::BookmarkManager, ""},                 // none (M18)
    {KeyContext::Global, KeyAction::ToggleBookmarksBar, "Ctrl+Shift+B"},  // as Chrome (M18)
    {KeyContext::Global, KeyAction::ToggleFolderTree, ""},                // none (M28.5)
    {KeyContext::Global, KeyAction::ToggleImmersiveMode, "Shift+F11"},    // beside F11 (M28.5)

    // Esc: out of full screen first, or else back to the thumbnails.
    {KeyContext::PreviewMode, KeyAction::LeaveMode, "Esc"},
    // → and ← turn the pages as viewer.arrow_keys says; the next and the
    // previous page, which the menus have, keep PageDown and PageUp (M26.5;
    // → and ← too before).
    {KeyContext::PreviewMode, KeyAction::TurnPageRight, "Right"},
    {KeyContext::PreviewMode, KeyAction::TurnPageLeft, "Left"},
    {KeyContext::PreviewMode, KeyAction::NextImage, "PgDown"},
    {KeyContext::PreviewMode, KeyAction::PreviousImage, "PgUp"},
    {KeyContext::PreviewMode, KeyAction::FirstImage, "Home"},
    {KeyContext::PreviewMode, KeyAction::LastImage, "End"},
    {KeyContext::PreviewMode, KeyAction::GoToPage, "Ctrl+G"},
    // As in the reading mode: a screen on (back), or a little.
    {KeyContext::PreviewMode, KeyAction::PageDown, "Space"},
    {KeyContext::PreviewMode, KeyAction::PageUp, "Shift+Space"},
    {KeyContext::PreviewMode, KeyAction::ScrollDown, "Down"},
    {KeyContext::PreviewMode, KeyAction::ScrollUp, "Up"},
    {KeyContext::PreviewMode, KeyAction::RotateClockwise, "R"},
    {KeyContext::PreviewMode, KeyAction::RotateCounterclockwise, "Shift+R"},
    {KeyContext::PreviewMode, KeyAction::FlipHorizontally, "H"},  // M27
    {KeyContext::PreviewMode, KeyAction::FlipVertically, "V"},
    {KeyContext::PreviewMode, KeyAction::ZoomFit, "Ctrl+0"},
    {KeyContext::PreviewMode, KeyAction::ZoomOriginal, "Ctrl+1"},
    {KeyContext::PreviewMode, KeyAction::InputZoom, ""},  // M14
    {KeyContext::PreviewMode, KeyAction::ToggleDoublePage, "D"},
    {KeyContext::PreviewMode, KeyAction::ShiftPagePairing, "Shift+D"},
    {KeyContext::PreviewMode, KeyAction::ShiftPagePairingAfter, "Ctrl+Shift+D"},  // M13-01
    // The cover and the wide pages (M13-02): free here and globally.
    {KeyContext::PreviewMode, KeyAction::ToggleFirstPageSingle, "C"},
    {KeyContext::PreviewMode, KeyAction::ToggleWidePageSingle, "W"},
    {KeyContext::PreviewMode, KeyAction::SwitchDisplayMode, "M"},
    {KeyContext::PreviewMode, KeyAction::SwitchInterpolation, "I"},
    {KeyContext::PreviewMode, KeyAction::ToggleControlBars, "Tab"},

    {KeyContext::ThumbnailMode, KeyAction::SelectNext, "Right"},
    {KeyContext::ThumbnailMode, KeyAction::SelectPrevious, "Left"},
    {KeyContext::ThumbnailMode, KeyAction::SelectUp, "Up"},
    {KeyContext::ThumbnailMode, KeyAction::SelectDown, "Down"},
    // Return: both Enter keys (M26-01).
    {KeyContext::ThumbnailMode, KeyAction::OpenSelected, "Return"},
    {KeyContext::ThumbnailMode, KeyAction::SelectAll, "Ctrl+A"},
    // The search bar, as a browser's find (M16.6).
    {KeyContext::ThumbnailMode, KeyAction::Search, "Ctrl+F"},
    {KeyContext::ThumbnailMode, KeyAction::ExpandAllGroups, ""},    // none (M29)
    {KeyContext::ThumbnailMode, KeyAction::CollapseAllGroups, ""},  // none (M29)

    {KeyContext::ReadingMode, KeyAction::ScrollDown, "Down"},
    {KeyContext::ReadingMode, KeyAction::ScrollUp, "Up"},
    {KeyContext::ReadingMode, KeyAction::PageDown, "Space; PgDown"},
    {KeyContext::ReadingMode, KeyAction::PageUp, "Shift+Space; PgUp"},
    {KeyContext::ReadingMode, KeyAction::ScrollToTop, "Home"},
    {KeyContext::ReadingMode, KeyAction::ScrollToBottom, "End"},
    {KeyContext::ReadingMode, KeyAction::GoToPage, "Ctrl+G"},
    {KeyContext::ReadingMode, KeyAction::SwitchInterpolation, "I"},
    // M14: the top of the next page and of this one, the page width, the
    // control bars, as in the preview mode.
    {KeyContext::ReadingMode, KeyAction::NextImage, "Right"},
    {KeyContext::ReadingMode, KeyAction::PreviousImage, "Left"},
    {KeyContext::ReadingMode, KeyAction::ZoomFit, "Ctrl+0"},
    // M14-01: the original size and back to the percent, as in the preview
    // mode.
    {KeyContext::ReadingMode, KeyAction::ZoomOriginal, "Ctrl+1"},
    {KeyContext::ReadingMode, KeyAction::SwitchDisplayMode, "M"},
    {KeyContext::ReadingMode, KeyAction::InputZoom, ""},
    {KeyContext::ReadingMode, KeyAction::ToggleControlBars, "Tab"},
    {KeyContext::ReadingMode, KeyAction::LeaveMode, "Esc"},  // as in the preview mode

    // The animation of the preview mode (M12) and the reading mode (M16.5),
    // set once for both (M26.5): keys free in both and globally.
    {KeyContext::Animation, KeyAction::ToggleAnimation, "P"},
    {KeyContext::Animation, KeyAction::NextFrame, "."},
    {KeyContext::Animation, KeyAction::PreviousFrame, ","},
    {KeyContext::Animation, KeyAction::SpeedUpAnimation, "]"},
    {KeyContext::Animation, KeyAction::SlowDownAnimation, "["},
    {KeyContext::Animation, KeyAction::ResetAnimationSpeed, "\\"},    // next to ] (M12-01)
    {KeyContext::Animation, KeyAction::ToggleAnimationAutoplay, ""},  // M13-03
    {KeyContext::Animation, KeyAction::ToggleAnimationLoop, ""},
};

QKeySequence FromText(const QString& text)
{
    return QKeySequence::fromString(text, QKeySequence::PortableText);
}

QString ToText(const QKeySequence& sequence)
{
    return sequence.toString(QKeySequence::PortableText);
}

// The keys of a list as QKeySequence::listToString() writes it; none for "".
QList<QKeySequence> ListFromText(const QString& text)
{
    return text.isEmpty() ? QList<QKeySequence>()
                          : QKeySequence::listFromString(text, QKeySequence::PortableText);
}

// A value of JSON that is not a string, as written.
QString JsonText(const QJsonValue& value)
{
    // Only arrays and objects are documents: in an array, without its brackets.
    const QByteArray json = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(json.mid(1, json.size() - 2));
}

// Whether every key of a parsed sequence is known: unknown key names become
// Qt::Key_unknown.
bool IsValid(const QKeySequence& sequence)
{
    if (sequence.isEmpty()) {
        return false;
    }
    for (int i = 0; i < sequence.count(); ++i) {
        if (sequence[i].key() == Qt::Key_unknown) {
            return false;
        }
    }
    return true;
}

// The keys of a sequence, as many as QKeySequence has; those after its
// count none.
using SequenceKeys = std::array<QKeyCombination, 4>;

SequenceKeys KeysOf(const QKeySequence& sequence)
{
    SequenceKeys keys;
    keys.fill(QKeyCombination::fromCombined(0));
    for (int i = 0; i < sequence.count(); ++i) {
        keys[i] = sequence[i];
    }
    return keys;
}

QKeySequence FromKeys(const SequenceKeys& keys)
{
    return QKeySequence(keys[0], keys[1], keys[2], keys[3]);
}

// The keys Qt is to trigger an action by (M26-01): sequences, then each of
// them with the keypad's Enter for Return, each Return of a chord either
// key. "Enter" without the keypad named: Qt looks again without it.
QList<QKeySequence> WithKeypadEnter(const QList<QKeySequence>& sequences)
{
    QList<QKeySequence> keys = sequences;
    for (const QKeySequence& sequence : sequences) {
        const SequenceKeys main = KeysOf(sequence);
        QList<int> returns;  // where Return is
        for (int i = 0; i < sequence.count(); ++i) {
            if (main[i].key() == Qt::Key_Return) {
                returns.append(i);
            }
        }
        const int count = static_cast<int>(returns.size());
        for (int keypad = 1; keypad < (1 << count); ++keypad) {  // which are the keypad's
            SequenceKeys pressed = main;
            for (int bit = 0; bit < count; ++bit) {
                if ((keypad & (1 << bit)) != 0) {
                    const QKeyCombination key = main[returns[bit]];
                    pressed[returns[bit]] = QKeyCombination(key.keyboardModifiers(), Qt::Key_Enter);
                }
            }
            keys.append(FromKeys(pressed));
        }
    }
    return keys;
}

// Whether one of sequences overlaps sequence.
bool AnyOverlaps(const QList<QKeySequence>& sequences, const QKeySequence& sequence)
{
    return std::any_of(sequences.cbegin(), sequences.cend(),
                       [&sequence](const QKeySequence& other) {
                           return KeyboardShortcutManager::Overlaps(other, sequence);
                       });
}

// In keyboard_shortcuts: "global.refresh".
QString SettingName(KeyContext context, KeyAction action)
{
    return QStringLiteral("%1.%2").arg(KeyContextName(context), KeyActionName(action));
}

QString SettingPath(KeyContext context, KeyAction action)
{
    return QStringLiteral("keyboard_shortcuts.") + SettingName(context, action);
}

std::map<KeyContext, std::map<KeyAction, QList<QKeySequence>>> DefaultBindings()
{
    std::map<KeyContext, std::map<KeyAction, QList<QKeySequence>>> bindings;
    for (const DefaultShortcut& shortcut : kDefaults) {
        bindings[shortcut.context][shortcut.action] =
            ListFromText(QString::fromLatin1(shortcut.sequences));
    }
    return bindings;
}

// keyboard_shortcuts.version (M26.5): not a context.
const QString kVersionName = QStringLiteral("version");

// At most kMaxIssues listed (CS-05, M31.5): the ones after are only
// counted, in a last MoreIssues; the issue returned for them is not kept.
ShortcutLoadIssue& AddIssue(QList<ShortcutLoadIssue>& issues, ShortcutLoadIssue::Kind kind,
                            const QString& name, const QString& value = {})
{
    if (issues.size() >= KeyboardShortcutManager::kMaxIssues) {
        if (issues.size() == KeyboardShortcutManager::kMaxIssues) {
            issues.emplace_back().kind = ShortcutLoadIssue::Kind::MoreIssues;
        }
        ++issues.last().more;
        static thread_local ShortcutLoadIssue not_listed;
        not_listed = ShortcutLoadIssue{};
        return not_listed;
    }
    ShortcutLoadIssue& issue = issues.emplace_back();
    issue.kind = kind;
    issue.name = name;
    issue.value = value;
    return issue;
}

// The keys of value, name's in keyboard_shortcuts, as Load() reads them: a
// key, an array of keys (M26), or an empty string for none; as Normalized()
// has them. Nothing for a value that changes nothing, the defaults kept: not
// a string or an array, not a key, an array of no key. What is left out goes
// to issues.
std::optional<QList<QKeySequence>> ReadKeys(const QJsonValue& value, const QString& name,
                                            QList<ShortcutLoadIssue>& issues)
{
    using Kind = ShortcutLoadIssue::Kind;
    QList<QKeySequence> sequences;
    if (value.isString()) {
        const QString text = value.toString();
        const QKeySequence sequence = KeyboardShortcutManager::Normalized(FromText(text));
        if (!text.isEmpty() && !IsValid(sequence)) {
            AddIssue(issues, Kind::NotAKeySequence, name, text);
            return std::nullopt;
        }
        if (!text.isEmpty()) {
            sequences.append(sequence);
        }
        return sequences;
    }
    if (!value.isArray()) {
        AddIssue(issues, Kind::NotAStringOrArray, name);
        return std::nullopt;
    }
    // Two keys or more (M26, 設計重點 1.4): those that can be used, of the
    // first kMaxKeysRead (CS-05, M31.5: each is compared with those before).
    const QJsonArray array = value.toArray();
    const qsizetype read = std::min(array.size(), KeyboardShortcutManager::kMaxKeysRead);
    QList<QKeySequence> left_out;  // after the first kMaxShortcuts
    for (qsizetype i = 0; i < read; ++i) {
        const QJsonValue entry = array.at(i);
        const QString text = entry.isString() ? entry.toString() : JsonText(entry);
        const QKeySequence sequence =
            entry.isString() ? KeyboardShortcutManager::Normalized(FromText(text)) : QKeySequence();
        if (!IsValid(sequence)) {
            AddIssue(issues, Kind::NotAKeySequence, name, text);
        } else if (AnyOverlaps(sequences, sequence) || AnyOverlaps(left_out, sequence)) {
            // Qt would trigger the action by neither.
            AddIssue(issues, Kind::Repeated, name, text);
        } else if (sequences.size() == KeyboardShortcutManager::kMaxShortcuts) {
            left_out.append(sequence);
        } else {
            sequences.append(sequence);
        }
    }
    if (!left_out.isEmpty() || read < array.size()) {
        AddIssue(issues, Kind::TooManyKeys, name,
                 QKeySequence::listToString(left_out, QKeySequence::PortableText))
            .more = array.size() - read;
    }
    // Nothing written there can be used: as a key that is not one.
    if (sequences.isEmpty() && !array.isEmpty()) {
        return std::nullopt;
    }
    return sequences;
}

// keys as keyboard_shortcuts has them: an empty string for none, a string for
// one key, an array only for more (M26): 1.0 reads the others.
QJsonValue ToJson(const QList<QKeySequence>& keys)
{
    if (keys.size() > 1) {
        QJsonArray texts;
        for (const QKeySequence& key : keys) {
            texts.append(ToText(key));
        }
        return texts;
    }
    return ToText(keys.value(0));
}

// The modes of 1.0 and 1.1.0 that had the actions set once since 1.2.0, in
// the order their keys go together (M26.5, 待確認問題 5).
constexpr KeyContext kModesBefore[] = {KeyContext::PreviewMode, KeyContext::ReadingMode,
                                       KeyContext::ThumbnailMode};

// An action set once since 1.2.0, global or the animation's (M26.5,
// docs/milestones/M26.5-shared-actions.md, 表 1), with its names in
// kModesBefore before; empty where a mode did not have it.
struct SharedAction {
    KeyContext context;
    KeyAction action;
    const char* names_before[std::size(kModesBefore)];
};

constexpr SharedAction kSharedActions[] = {
    {KeyContext::Global, KeyAction::ZoomIn, {"zoom_in", "zoom_in", "increase_size"}},
    {KeyContext::Global, KeyAction::ZoomOut, {"zoom_out", "zoom_out", "decrease_size"}},
    {KeyContext::Global, KeyAction::NextFolder, {"next_folder", "next_folder", "next_folder"}},
    {KeyContext::Global,
     KeyAction::PreviousFolder,
     {"previous_folder", "previous_folder", "previous_folder"}},
    {KeyContext::Animation,
     KeyAction::ToggleAnimation,
     {"toggle_animation", "toggle_animation", ""}},
    {KeyContext::Animation, KeyAction::NextFrame, {"next_frame", "next_frame", ""}},
    {KeyContext::Animation, KeyAction::PreviousFrame, {"previous_frame", "previous_frame", ""}},
    {KeyContext::Animation,
     KeyAction::SpeedUpAnimation,
     {"speed_up_animation", "speed_up_animation", ""}},
    {KeyContext::Animation,
     KeyAction::SlowDownAnimation,
     {"slow_down_animation", "slow_down_animation", ""}},
    {KeyContext::Animation,
     KeyAction::ResetAnimationSpeed,
     {"reset_animation_speed", "reset_animation_speed", ""}},
    {KeyContext::Animation,
     KeyAction::ToggleAnimationAutoplay,
     {"toggle_animation_autoplay", "toggle_animation_autoplay", ""}},
    {KeyContext::Animation,
     KeyAction::ToggleAnimationLoop,
     {"toggle_animation_loop", "toggle_animation_loop", ""}},
};

// Shortcuts of an earlier version (1.0, 1.1.0) as this one has them (M26.5,
// docs/milestones/M26.5-shared-actions.md, 設計重點 4, 表 2). An action set
// once since takes the keys the modes changed it to, each once, in the order
// of kModesBefore; changed by none, its defaults. → and ← of the preview
// mode turn the pages since, the next and the previous page keeping PageDown
// and PageUp (表 1): one of those changed with its arrow gives that to
// turning the page; changed without, turning the page has no key, and the
// arrow does what it did. What was converted goes to issues as notes, with
// what was left out of it as Load() says it.
void ConvertEarlier(QJsonObject& shortcuts, QList<ShortcutLoadIssue>& issues)
{
    using Kind = ShortcutLoadIssue::Kind;
    for (const SharedAction& shared : kSharedActions) {
        const QString context_name = KeyContextName(shared.context);
        const QString action_name = KeyActionName(shared.action);
        const QJsonValue now = shortcuts.value(context_name);
        // Written with this version's name too (by hand): that one read, the
        // earlier ones not known.
        if (now.isObject() && now.toObject().contains(action_name)) {
            continue;
        }
        std::optional<QList<QKeySequence>> together;  // none while no mode changed it
        for (std::size_t i = 0; i < std::size(kModesBefore); ++i) {
            const QString name_before = QString::fromLatin1(shared.names_before[i]);
            const QString mode_name = KeyContextName(kModesBefore[i]);
            QJsonObject mode = shortcuts.value(mode_name).toObject();
            if (name_before.isEmpty() || !mode.contains(name_before)) {
                continue;
            }
            const QString name = mode_name + u'.' + name_before;
            const std::optional<QList<QKeySequence>> keys =
                ReadKeys(mode.take(name_before), name, issues);
            if (mode.isEmpty()) {
                shortcuts.remove(mode_name);
            } else {
                shortcuts.insert(mode_name, mode);
            }
            ShortcutLoadIssue& converted = AddIssue(issues, Kind::Converted, name);
            converted.other_context = shared.context;
            converted.other_action = shared.action;
            if (!keys) {
                continue;
            }
            if (!together) {
                together.emplace();
            }
            for (const QKeySequence& key : *keys) {
                if (!together->contains(key)) {
                    together->append(key);
                }
            }
        }
        if (together) {
            const QJsonValue written = shortcuts.value(context_name);
            // Not an object (by hand): replaced, and said as Load() says it.
            if (!written.isUndefined() && !written.isObject()) {
                AddIssue(issues, Kind::NotAnObject, context_name);
            }
            QJsonObject context = written.toObject();
            context.insert(action_name, ToJson(*together));
            shortcuts.insert(context_name, context);
        }
    }

    const QString preview_name = KeyContextName(KeyContext::PreviewMode);
    if (!shortcuts.value(preview_name).isObject()) {
        return;
    }
    QJsonObject preview = shortcuts.value(preview_name).toObject();
    const struct {
        KeyAction page;
        KeyAction turn;
        Qt::Key arrow;
    } kArrows[] = {{KeyAction::NextImage, KeyAction::TurnPageRight, Qt::Key_Right},
                   {KeyAction::PreviousImage, KeyAction::TurnPageLeft, Qt::Key_Left}};
    for (const auto& [page, turn, arrow] : kArrows) {
        const QString page_name = KeyActionName(page);
        const QString turn_name = KeyActionName(turn);
        if (!preview.contains(page_name) || preview.contains(turn_name)) {
            continue;
        }
        const QString name = preview_name + u'.' + page_name;
        QList<ShortcutLoadIssue> left_out;  // Load() says them, of the value kept
        const std::optional<QList<QKeySequence>> keys =
            ReadKeys(preview.value(page_name), name, left_out);
        if (!keys) {
            continue;  // not changed: its defaults, the arrow turning the page
        }
        const QKeySequence key(arrow);
        if (keys->contains(key)) {
            issues << left_out;
            QList<QKeySequence> others = *keys;
            others.removeAll(key);
            preview.insert(page_name, ToJson(others));
            ShortcutLoadIssue& converted = AddIssue(issues, Kind::Converted, name, ToText(key));
            converted.context = KeyContext::PreviewMode;
            converted.action = page;
            converted.other_context = KeyContext::PreviewMode;
            converted.other_action = turn;
        } else {
            preview.insert(turn_name, QString());
            ShortcutLoadIssue& kept =
                AddIssue(issues, Kind::NotTakenOver, preview_name + u'.' + turn_name, ToText(key));
            kept.context = KeyContext::PreviewMode;
            kept.action = turn;
            kept.other_context = KeyContext::PreviewMode;
            kept.other_action = page;
        }
    }
    shortcuts.insert(preview_name, preview);
}

}  // namespace

KeyboardShortcutManager::KeyboardShortcutManager(QObject* parent) : QObject(parent)
{
    bindings_ = DefaultBindings();
}

QList<ShortcutLoadIssue> KeyboardShortcutManager::Load(const QJsonObject& shortcuts)
{
    QList<ShortcutLoadIssue> issues;
    QJsonObject current = shortcuts;  // as this version has them
    const QJsonValue version = current.take(kVersionName);
    if (!version.isUndefined() && !version.isDouble()) {
        AddIssue(issues, ShortcutLoadIssue::Kind::NotAVersion, kVersionName, JsonText(version));
    }
    if (IsEarlierVersion(shortcuts)) {
        ConvertEarlier(current, issues);
    }
    const Bindings defaults = DefaultBindings();
    Bindings result = defaults;
    QList<std::pair<KeyContext, KeyAction>> changes;  // by the user, in file order

    for (auto context_it = current.begin(); context_it != current.end(); ++context_it) {
        const std::optional<KeyContext> context = KeyContextFromName(context_it.key());
        if (!context) {
            AddIssue(issues, ShortcutLoadIssue::Kind::UnknownContext, context_it.key());
            continue;
        }
        if (!context_it.value().isObject()) {
            AddIssue(issues, ShortcutLoadIssue::Kind::NotAnObject, context_it.key());
            continue;
        }
        const QJsonObject actions = context_it.value().toObject();
        for (auto action_it = actions.begin(); action_it != actions.end(); ++action_it) {
            const QString name = context_it.key() + u'.' + action_it.key();
            const std::optional<KeyAction> action = KeyActionFromName(action_it.key());
            if (!action || !result[*context].contains(*action)) {
                AddIssue(issues, ShortcutLoadIssue::Kind::UnknownAction, name);
                continue;
            }
            const std::optional<QList<QKeySequence>> sequences =
                ReadKeys(action_it.value(), name, issues);
            if (!sequences) {
                continue;
            }
            result[*context][*action] = *sequences;
            changes.append({*context, *action});
        }
    }

    // Changes that conflict with each other go back to their defaults, until
    // none conflict: checked together, so that swapping two shortcuts works.
    // One gone back is still a change: another that wants one of its
    // defaults conflicts with a change, and does not take it. By each key
    // (M26); a change sharing one of its keys goes back to all its defaults.
    const auto is_change = [&changes](const ShortcutConflict& conflict) {
        return changes.contains(std::pair{conflict.context, conflict.action});
    };
    // The first key of a change that another change has, with that change.
    const auto conflicting_change = [&result, &is_change](KeyContext context, KeyAction action)
        -> std::optional<std::pair<QKeySequence, ShortcutConflict>> {
        for (const QKeySequence& sequence : std::as_const(result[context][action])) {
            const QList<ShortcutConflict> conflicts =
                FindConflicts(result, context, sequence, action);
            const auto change = std::find_if(conflicts.cbegin(), conflicts.cend(), is_change);
            if (change != conflicts.cend()) {
                return std::pair{sequence, *change};
            }
        }
        return std::nullopt;
    };
    QList<std::pair<KeyContext, KeyAction>> with_their_keys = changes;
    for (bool reverted = true; reverted;) {
        reverted = false;
        for (qsizetype i = 0; i < with_their_keys.size(); ++i) {
            const auto [context, action] = with_their_keys[i];
            const auto found = conflicting_change(context, action);
            if (!found) {
                continue;
            }
            ShortcutLoadIssue& conflict =
                AddIssue(issues, ShortcutLoadIssue::Kind::Conflict, SettingName(context, action),
                         ToText(found->first));
            conflict.context = context;
            conflict.action = action;
            conflict.other_context = found->second.context;
            conflict.other_action = found->second.action;
            result[context][action] = defaults.at(context).at(action);
            with_their_keys.removeAt(i);
            reverted = true;
            break;
        }
    }
    // Then the changes that kept their keys and conflict with the defaults of
    // actions not changed (a key a newer version gave to an action, or the
    // file edited): the user's stay, those actions lose those keys and keep
    // their others (M15, 待處理清單 M9.5-R3; M26). Only once those going back
    // are known (M23: one that took a default and then went back left that
    // action without a key).
    for (const auto& [context, action] : std::as_const(with_their_keys)) {
        const QList<QKeySequence> sequences = result[context][action];
        for (const QKeySequence& sequence : sequences) {
            for (const ShortcutConflict& conflict :
                 FindConflicts(result, context, sequence, action)) {
                ShortcutLoadIssue& taken =
                    AddIssue(issues, ShortcutLoadIssue::Kind::DefaultTaken,
                             SettingName(conflict.context, conflict.action), ToText(sequence));
                taken.context = conflict.context;
                taken.action = conflict.action;
                taken.other_context = context;
                taken.other_action = action;
                result[conflict.context][conflict.action].removeIf(
                    [&sequence](const QKeySequence& key) { return Overlaps(key, sequence); });
            }
        }
    }
    Apply(result);
    return issues;
}

QStringList KeyboardShortcutManager::LoadFromSettings(const QJsonObject& shortcuts,
                                                      QStringList* notes)
{
    QStringList warnings;
    if (notes != nullptr) {
        notes->clear();
    }
    for (const ShortcutLoadIssue& issue : Load(shortcuts)) {
        if (!issue.IsNote()) {
            warnings << Describe(issue);
        } else if (notes != nullptr) {
            *notes << Describe(issue);
        }
    }
    return warnings;
}

QString KeyboardShortcutManager::Describe(const ShortcutLoadIssue& issue)
{
    const QString path = QStringLiteral("keyboard_shortcuts.") + issue.name;
    switch (issue.kind) {
        case ShortcutLoadIssue::Kind::UnknownContext:
            return QStringLiteral("%1: unknown context; ignored").arg(path);
        case ShortcutLoadIssue::Kind::NotAnObject:
            return QStringLiteral("%1 is not an object; ignored").arg(path);
        case ShortcutLoadIssue::Kind::UnknownAction:
            return QStringLiteral("%1: no such action in this context; ignored").arg(path);
        case ShortcutLoadIssue::Kind::NotAStringOrArray:
            return QStringLiteral("%1 is not a string or an array; using the defaults").arg(path);
        case ShortcutLoadIssue::Kind::NotAKeySequence:
            return QStringLiteral("%1: \"%2\" is not a key sequence; left out")
                .arg(path, issue.value);
        case ShortcutLoadIssue::Kind::Repeated:
            return QStringLiteral(
                       "%1: \"%2\" repeats an earlier key, or starts as one does; "
                       "left out")
                .arg(path, issue.value);
        case ShortcutLoadIssue::Kind::MoreIssues:
            return QStringLiteral("%1 more not listed").arg(issue.more);
        case ShortcutLoadIssue::Kind::TooManyKeys:
            if (issue.more > 0) {
                return QStringLiteral("%1: more than %2 keys; \"%3\" left out, and %4 not read")
                    .arg(path, QString::number(kMaxShortcuts), issue.value)
                    .arg(issue.more);
            }
            return QStringLiteral("%1: more than %2 keys; \"%3\" left out")
                .arg(path, QString::number(kMaxShortcuts), issue.value);
        case ShortcutLoadIssue::Kind::Conflict:
            return QStringLiteral("%1: \"%2\" is already used by %3; using the defaults")
                .arg(path, issue.value, SettingPath(issue.other_context, issue.other_action));
        case ShortcutLoadIssue::Kind::DefaultTaken:
            return QStringLiteral("%1: its default \"%2\" is taken by %3; left out")
                .arg(path, issue.value, SettingPath(issue.other_context, issue.other_action));
        case ShortcutLoadIssue::Kind::NotAVersion:
            return QStringLiteral("%1: %2 is not a version number; read as this version's")
                .arg(path, issue.value);
        case ShortcutLoadIssue::Kind::Converted:
            if (issue.value.isEmpty()) {
                return QStringLiteral("%1 converted to %2")
                    .arg(path, SettingPath(issue.other_context, issue.other_action));
            }
            return QStringLiteral("%1: \"%2\" converted to %3")
                .arg(path, issue.value, SettingPath(issue.other_context, issue.other_action));
        case ShortcutLoadIssue::Kind::NotTakenOver:
            return QStringLiteral("%1: no key, as %2 was changed without \"%3\"")
                .arg(path, SettingPath(issue.other_context, issue.other_action), issue.value);
    }
    return path;
}

bool KeyboardShortcutManager::IsEarlierVersion(const QJsonObject& shortcuts)
{
    const QJsonValue version = shortcuts.value(kVersionName);
    if (version.isUndefined()) {
        return !shortcuts.isEmpty();
    }
    return version.isDouble() && version.toDouble() < kVersion;
}

QJsonObject KeyboardShortcutManager::SaveToSettings(const QJsonObject& previous) const
{
    const Bindings defaults = DefaultBindings();
    QJsonObject shortcuts = previous;
    if (IsEarlierVersion(previous)) {
        QList<ShortcutLoadIssue> said;  // when read
        ConvertEarlier(shortcuts, said);
    }
    const QJsonValue version = shortcuts.take(kVersionName);
    for (const auto& [context, actions] : bindings_) {
        const QString context_name = KeyContextName(context);
        // Not an object: nothing in it could be read.
        QJsonObject changed = shortcuts.value(context_name).toObject();
        for (const auto& [action, sequences] : actions) {
            if (sequences == defaults.at(context).at(action)) {
                changed.remove(KeyActionName(action));
            } else {
                changed.insert(KeyActionName(action), ToJson(sequences));
            }
        }
        if (changed.isEmpty()) {
            shortcuts.remove(context_name);
        } else {
            shortcuts.insert(context_name, changed);
        }
    }
    // A newer version's kept as written (not only a whole number, as
    // IsEarlierVersion() reads it), with the entries this one does not know.
    if (!shortcuts.isEmpty()) {
        const bool newer = version.isDouble() && version.toDouble() > kVersion;
        shortcuts.insert(kVersionName, newer ? version : QJsonValue(kVersion));
    }
    return shortcuts;
}

QList<QKeySequence> KeyboardShortcutManager::GetDefaultShortcuts(KeyContext context,
                                                                 KeyAction action)
{
    for (const DefaultShortcut& shortcut : kDefaults) {
        if (shortcut.context == context && shortcut.action == action) {
            return ListFromText(QString::fromLatin1(shortcut.sequences));
        }
    }
    return {};
}

bool KeyboardShortcutManager::HasAction(KeyContext context, KeyAction action)
{
    return std::any_of(std::cbegin(kDefaults), std::cend(kDefaults),
                       [context, action](const DefaultShortcut& shortcut) {
                           return shortcut.context == context && shortcut.action == action;
                       });
}

QList<KeyContext> KeyboardShortcutManager::ContextsIn(KeyContext context)
{
    switch (context) {
        case KeyContext::Global:
            return {KeyContext::Global};
        case KeyContext::PreviewMode:
        case KeyContext::ReadingMode:
            return {context, KeyContext::Global, KeyContext::Animation};
        case KeyContext::ThumbnailMode:
        case KeyContext::Animation:
            return {context, KeyContext::Global};
    }
    return {context};
}

std::optional<KeyContext> KeyboardShortcutManager::ContextOf(KeyContext context, KeyAction action)
{
    for (const KeyContext each : ContextsIn(context)) {
        if (HasAction(each, action)) {
            return each;
        }
    }
    return std::nullopt;
}

QAction* KeyboardShortcutManager::CreateAction(KeyContext context, KeyAction action,
                                               QObject* parent)
{
    // Its keys where they are; it works where it is made for (M26.5).
    const KeyContext keys_of = ContextOf(context, action).value_or(context);
    auto* qaction = new QAction(parent);
    qaction->setObjectName(
        QStringLiteral("action_%1_%2").arg(KeyContextName(context), KeyActionName(action)));
    qaction->setShortcuts(WithKeypadEnter(GetShortcuts(keys_of, action)));
    qaction->setShortcutContext(context == KeyContext::Global ? Qt::WindowShortcut
                                                              : Qt::WidgetWithChildrenShortcut);
    actions_[{keys_of, action}].append(qaction);
    return qaction;
}

bool KeyboardShortcutManager::SetShortcuts(KeyContext context, KeyAction action,
                                           const QList<QKeySequence>& sequences)
{
    const auto context_it = bindings_.find(context);
    if (context_it == bindings_.end() || !context_it->second.contains(action) ||
        sequences.size() > kMaxShortcuts) {
        return false;
    }
    QList<QKeySequence> keys;
    for (const QKeySequence& sequence : sequences) {
        keys.append(Normalized(sequence));
    }
    for (qsizetype i = 0; i < keys.size(); ++i) {
        // Empty, or with an earlier one Qt could not tell apart.
        if (keys[i].isEmpty() || AnyOverlaps(keys.first(i), keys[i]) ||
            !FindConflicts(bindings_, context, keys[i], action).isEmpty()) {
            return false;
        }
    }
    Bindings bindings = bindings_;
    bindings[context][action] = keys;
    Apply(bindings);
    return true;
}

void KeyboardShortcutManager::RemoveShortcut(KeyContext context, KeyAction action,
                                             const QKeySequence& sequence)
{
    QList<QKeySequence> sequences = GetShortcuts(context, action);
    if (sequences.removeIf(
            [&sequence](const QKeySequence& key) { return Overlaps(key, sequence); }) == 0) {
        return;
    }
    Bindings bindings = bindings_;
    bindings[context][action] = sequences;
    Apply(bindings);
}

QList<QKeySequence> KeyboardShortcutManager::GetShortcuts(KeyContext context,
                                                          KeyAction action) const
{
    const auto context_it = bindings_.find(context);
    if (context_it == bindings_.end()) {
        return {};
    }
    const auto action_it = context_it->second.find(action);
    return action_it == context_it->second.end() ? QList<QKeySequence>() : action_it->second;
}

QKeySequence KeyboardShortcutManager::GetShortcut(KeyContext context, KeyAction action) const
{
    return GetShortcuts(context, action).value(0);
}

std::optional<KeyAction> KeyboardShortcutManager::GetAction(KeyContext context,
                                                            const QKeySequence& sequence) const
{
    const auto context_it = bindings_.find(context);
    if (context_it == bindings_.end() || sequence.isEmpty()) {
        return std::nullopt;
    }
    const QKeySequence key = Normalized(sequence);
    for (const auto& [action, sequences] : context_it->second) {
        if (sequences.contains(key)) {
            return action;
        }
    }
    return std::nullopt;
}

bool KeyboardShortcutManager::Overlaps(const QKeySequence& a, const QKeySequence& b)
{
    if (a.isEmpty() || b.isEmpty()) {
        return false;
    }
    const QKeySequence first = Normalized(a);
    const QKeySequence second = Normalized(b);
    return first.matches(second) != QKeySequence::NoMatch ||
           second.matches(first) != QKeySequence::NoMatch;
}

QKeySequence KeyboardShortcutManager::Normalized(const QKeySequence& sequence)
{
    SequenceKeys keys = KeysOf(sequence);
    for (int i = 0; i < sequence.count(); ++i) {
        if (keys[i].key() == Qt::Key_Enter || keys[i].key() == Qt::Key_Return) {
            Qt::KeyboardModifiers modifiers = keys[i].keyboardModifiers();
            modifiers.setFlag(Qt::KeypadModifier, false);
            keys[i] = QKeyCombination(modifiers, Qt::Key_Return);
        }
    }
    return FromKeys(keys);
}

QList<ShortcutConflict> KeyboardShortcutManager::GetConflicts(
    KeyContext context, const QKeySequence& sequence, std::optional<KeyAction> exclude) const
{
    return FindConflicts(bindings_, context, sequence, exclude);
}

void KeyboardShortcutManager::ResetToDefaults()
{
    Apply(DefaultBindings());
}

void KeyboardShortcutManager::ResetContext(KeyContext context)
{
    Bindings bindings = bindings_;
    bindings[context] = DefaultBindings().at(context);
    Apply(bindings);
}

std::map<KeyAction, QList<QKeySequence>> KeyboardShortcutManager::GetAllShortcuts(
    KeyContext context) const
{
    const auto context_it = bindings_.find(context);
    return context_it == bindings_.end() ? std::map<KeyAction, QList<QKeySequence>>()
                                         : context_it->second;
}

QList<ShortcutConflict> KeyboardShortcutManager::FindConflicts(const Bindings& bindings,
                                                               KeyContext context,
                                                               const QKeySequence& sequence,
                                                               std::optional<KeyAction> exclude)
{
    QList<ShortcutConflict> conflicts;
    if (sequence.isEmpty()) {
        return conflicts;
    }
    for (const auto& [other_context, actions] : bindings) {
        // Where one works, the other does too: a global shortcut with every
        // mode's, the animation's with the preview and the reading mode's
        // (M26.5); modes never work together.
        const bool together = ContextsIn(context).contains(other_context) ||
                              ContextsIn(other_context).contains(context);
        if (!together) {
            continue;
        }
        for (const auto& [action, other_sequences] : actions) {
            if (other_context == context && exclude && action == *exclude) {
                continue;
            }
            if (AnyOverlaps(other_sequences, sequence)) {
                conflicts.append(ShortcutConflict{other_context, action});
            }
        }
    }
    return conflicts;
}

void KeyboardShortcutManager::Apply(const Bindings& bindings)
{
    const Bindings old = std::exchange(bindings_, bindings);
    for (const auto& [context, actions] : bindings_) {
        for (const auto& [action, sequences] : actions) {
            const auto old_context = old.find(context);
            if (old_context != old.end()) {
                const auto old_action = old_context->second.find(action);
                if (old_action != old_context->second.end() && old_action->second == sequences) {
                    continue;
                }
            }
            auto& live = actions_[{context, action}];
            live.removeAll(nullptr);
            for (const QPointer<QAction>& qaction : live) {
                qaction->setShortcuts(WithKeypadEnter(sequences));
            }
            emit ShortcutChanged(context, action);
        }
    }
}

}  // namespace tsuzuku
